#include "render/ModelLoader.h"
#include <cstddef>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "core/FrameTimer.h"
#include "model/ModelBinary.h"

// ファイルの頂点をそのまま MeshVertex の配列へ読み込むので、大きさや並びが変わったらすぐ気づけるようにする
static_assert(sizeof(MeshVertex) == 48, "MeshVertex must match the .sfm vertex layout (48 bytes)");
static_assert(sizeof(MeshVertex) == sizeof(ModelVertex), "MeshVertex must match the .gmdl vertex layout");
static_assert(offsetof(MeshVertex, position) == offsetof(ModelVertex, position), "position offset differs");
static_assert(offsetof(MeshVertex, normal) == offsetof(ModelVertex, normal), "normal offset differs");
static_assert(offsetof(MeshVertex, uv) == offsetof(ModelVertex, uv), "uv offset differs");
static_assert(offsetof(MeshVertex, color) == offsetof(ModelVertex, color), "color offset differs");

bool ModelLoader::Load(ID3D11Device* device, const std::wstring& path, Mesh& mesh)
{
	// 読む時間を測ってログに出す（形式を変えたとき、起動が遅くなっていないかを比べるため）
	const uint64_t startUs = FrameTimer::GetNowUs();
	std::vector<MeshVertex> vertices;
	std::vector<uint32_t> indices;
	const bool isRead = IsGmdlPath(path) ? ReadGmdlFile(path, vertices, indices) : ReadFile(path, vertices, indices);
	if (!isRead)
	{
		return false;
	}
	const uint64_t readUs = FrameTimer::GetNowUs() - startUs;

	// いったん別の Mesh に作ってから渡す。途中で失敗しても、元の mesh は壊れない
	Mesh loaded;
	if (!loaded.Create(device, vertices, indices))
	{
		std::cout << "[model] " << GetFileNameForLog(path) << ": failed to create GPU buffers" << std::endl;
		return false;
	}
	mesh = loaded;

	std::cout << "[model] loaded " << GetFileNameForLog(path) << " (" << vertices.size() << " vertices, "
		<< indices.size() / INDICES_PER_TRIANGLE << " triangles, read " << readUs << " us, total "
		<< FrameTimer::GetNowUs() - startUs << " us)" << std::endl;
	return true;
}

bool ModelLoader::ReadFile(const std::wstring& path, std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices)
{
	const std::string name = GetFileNameForLog(path);

	// 最初から末尾に置いて開くと、今の位置がそのままファイルの大きさになる
	std::ifstream file(std::filesystem::path(path), std::ios::binary | std::ios::ate);
	if (!file)
	{
		std::cout << "[model] " << name << ": cannot open file" << std::endl;
		return false;
	}
	const uint64_t fileByteCount = static_cast<uint64_t>(file.tellg());
	file.seekg(0);

	if (fileByteCount < HEADER_BYTE_COUNT)
	{
		std::cout << "[model] " << name << ": file is too small (" << fileByteCount << " bytes)" << std::endl;
		return false;
	}

	char magic[sizeof(MAGIC)] = {};
	uint32_t vertexCount = 0;
	uint32_t indexCount = 0;
	file.read(magic, sizeof(magic));
	file.read(reinterpret_cast<char*>(&vertexCount), sizeof(vertexCount));
	file.read(reinterpret_cast<char*>(&indexCount), sizeof(indexCount));

	if (std::memcmp(magic, MAGIC, sizeof(MAGIC)) != 0)
	{
		std::cout << "[model] " << name << ": not an SFM1 file (bad magic)" << std::endl;
		return false;
	}
	if (vertexCount == 0 || vertexCount > MAX_VERTEX_COUNT || indexCount == 0 || indexCount > MAX_INDEX_COUNT
		|| indexCount % INDICES_PER_TRIANGLE != 0)
	{
		std::cout << "[model] " << name << ": bad counts (vertices " << vertexCount << ", indices " << indexCount << ")" << std::endl;
		return false;
	}

	// ヘッダーに書いてある数のぶんだけ、本当に中身があるか（途中で切れたファイルを読み進めないように）
	const uint64_t expectedByteCount = HEADER_BYTE_COUNT
		+ static_cast<uint64_t>(vertexCount) * sizeof(MeshVertex)
		+ static_cast<uint64_t>(indexCount) * sizeof(uint32_t);
	if (fileByteCount < expectedByteCount)
	{
		std::cout << "[model] " << name << ": file is truncated (" << fileByteCount << " bytes, expected " << expectedByteCount << ")" << std::endl;
		return false;
	}

	vertices.resize(vertexCount);
	indices.resize(indexCount);
	file.read(reinterpret_cast<char*>(vertices.data()), static_cast<std::streamsize>(vertexCount * sizeof(MeshVertex)));
	file.read(reinterpret_cast<char*>(indices.data()), static_cast<std::streamsize>(indexCount * sizeof(uint32_t)));
	if (!file)
	{
		std::cout << "[model] " << name << ": read failed" << std::endl;
		return false;
	}

	// 無い頂点を指すインデックスがあると、GPU がでたらめな場所を読んでしまう
	for (const uint32_t index : indices)
	{
		if (index >= vertexCount)
		{
			std::cout << "[model] " << name << ": index " << index << " is out of range (vertices " << vertexCount << ")" << std::endl;
			return false;
		}
	}
	return true;
}

bool ModelLoader::ReadGmdlFile(const std::wstring& path, std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices)
{
	const std::string name = GetFileNameForLog(path);

	// 頂点は MeshVertex と同じ並びなので、ファイルから MeshVertex の配列へ直接読む（作り変えも、写し直しもしない）
	const ModelBinary::VertexDestination toMeshVertices = [&vertices](uint32_t vertexCount) -> void*
	{
		vertices.resize(vertexCount);
		return vertices.data();
	};
	std::vector<ModelSubset> subsets;
	std::string error;
	if (!ModelBinary::ReadFromFile(std::filesystem::path(path), toMeshVertices, indices, subsets, error))
	{
		// error にはフルパスが入るので、ログには英数字のファイル名だけを出す
		std::cout << "[model] " << name << ": cannot read .gmdl" << std::endl;
		return false;
	}

	// 入口の検査（NaN・法線の長さ・範囲の外を指すインデックス・部品の範囲）。壊れたモデルは GPU に渡さない
	std::vector<std::string> problems;
	if (!ModelFormat::ValidateVertices(vertices.data(), vertices.size(), problems)
		|| !ModelFormat::ValidateTopology(vertices.size(), indices, subsets, problems))
	{
		std::cout << "[model] " << name << ": invalid .gmdl (" << problems.front() << ")" << std::endl;
		return false;
	}
	return true;
}

bool ModelLoader::IsGmdlPath(const std::wstring& path)
{
	std::wstring extension = std::filesystem::path(path).extension().wstring();
	for (wchar_t& character : extension)
	{
		character = static_cast<wchar_t>(std::towlower(character));
	}
	return extension == L".gmdl";
}

std::string ModelLoader::GetFileNameForLog(const std::wstring& path)
{
	const size_t separator = path.find_last_of(L"\\/");
	const std::wstring fileName = (separator == std::wstring::npos) ? path : path.substr(separator + 1);

	constexpr wchar_t LAST_ASCII = 0x7E;
	std::string result;
	for (const wchar_t character : fileName)
	{
		// 英数字で表せない文字は ? に置きかえる
		result.push_back((character <= LAST_ASCII) ? static_cast<char>(character) : '?');
	}
	return result;
}
