#include "model/ModelBinary.h"
#include <cstring>
#include <fstream>

bool ModelBinary::WriteToFile(const ModelData& model, const std::filesystem::path& path, std::string& error)
{
	// 中身をすべてメモリに並べてから、1 回で書く
	std::vector<uint8_t> vertexPayload;
	AppendUint32(vertexPayload, static_cast<uint32_t>(model.vertices.size()));
	AppendUint32(vertexPayload, ModelFormat::VERTEX_STRIDE);
	AppendBytes(vertexPayload, model.vertices.data(), model.vertices.size() * sizeof(ModelVertex));

	std::vector<uint8_t> indexPayload;
	AppendUint32(indexPayload, static_cast<uint32_t>(model.indices.size()));
	AppendUint32(indexPayload, ModelFormat::INDEX_STRIDE);
	AppendBytes(indexPayload, model.indices.data(), model.indices.size() * sizeof(uint32_t));

	std::vector<uint8_t> subsetPayload;
	AppendUint32(subsetPayload, static_cast<uint32_t>(model.subsets.size()));
	for (const ModelSubset& subset : model.subsets)
	{
		AppendUint32(subsetPayload, subset.vertexOffset);
		AppendUint32(subsetPayload, subset.vertexCount);
		AppendUint32(subsetPayload, subset.indexOffset);
		AppendUint32(subsetPayload, subset.indexCount);
		AppendUint32(subsetPayload, static_cast<uint32_t>(subset.name.size()));
		AppendBytes(subsetPayload, subset.name.data(), subset.name.size());
	}

	constexpr uint32_t CHUNK_COUNT = 3;
	std::vector<uint8_t> bytes;
	AppendBytes(bytes, ModelFormat::MAGIC, sizeof(ModelFormat::MAGIC));
	AppendUint32(bytes, ModelFormat::VERSION);
	AppendUint32(bytes, CHUNK_COUNT);
	AppendChunk(bytes, CHUNK_VERTICES, vertexPayload);
	AppendChunk(bytes, CHUNK_INDICES, indexPayload);
	AppendChunk(bytes, CHUNK_SUBSETS, subsetPayload);

	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if (!file)
	{
		error = ToUtf8(path) + ": cannot open for writing";
		return false;
	}
	file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	if (!file)
	{
		error = ToUtf8(path) + ": write failed";
		return false;
	}
	return true;
}

bool ModelBinary::ReadFromFile(const std::filesystem::path& path, ModelData& model, std::string& error)
{
	const VertexDestination toModel = [&model](uint32_t vertexCount) -> void*
	{
		model.vertices.resize(vertexCount);
		return model.vertices.data();
	};
	return ReadFromFile(path, toModel, model.indices, model.subsets, error);
}

bool ModelBinary::ReadFromFile(const std::filesystem::path& path, const VertexDestination& vertexDestination,
	std::vector<uint32_t>& indices, std::vector<ModelSubset>& subsets, std::string& error)
{
	const std::string name = ToUtf8(path);

	// 末尾に置いて開くと、今の位置がそのままファイルの大きさになる
	std::ifstream file(path, std::ios::binary | std::ios::ate);
	if (!file)
	{
		error = name + ": cannot open file";
		return false;
	}
	const uint64_t fileByteCount = static_cast<uint64_t>(file.tellg());
	file.seekg(0);
	if (fileByteCount < HEADER_BYTE_COUNT)
	{
		error = name + ": file is too small (" + std::to_string(fileByteCount) + " bytes)";
		return false;
	}

	char magic[sizeof(ModelFormat::MAGIC)] = {};
	uint32_t version = 0;
	uint32_t chunkCount = 0;
	file.read(magic, sizeof(magic));
	file.read(reinterpret_cast<char*>(&version), sizeof(version));
	file.read(reinterpret_cast<char*>(&chunkCount), sizeof(chunkCount));
	if (std::memcmp(magic, ModelFormat::MAGIC, sizeof(magic)) != 0)
	{
		error = name + ": not an SF3DGMDL file (bad magic)";
		return false;
	}
	if (version != ModelFormat::VERSION)
	{
		error = name + ": unsupported version " + std::to_string(version) + " (expected " + std::to_string(ModelFormat::VERSION) + ")";
		return false;
	}

	bool hasVertices = false;
	bool hasIndices = false;
	bool hasSubsets = false;
	uint64_t position = HEADER_BYTE_COUNT;
	for (uint32_t chunk = 0; chunk < chunkCount; ++chunk)
	{
		// かたまりの頭が、ファイルの中に収まっているか
		if (fileByteCount - position < CHUNK_HEADER_BYTE_COUNT)
		{
			error = name + ": chunk " + std::to_string(chunk) + " header is truncated";
			return false;
		}
		char id[CHUNK_ID_LENGTH] = {};
		uint32_t reserved = 0;
		uint64_t payloadByteCount = 0;
		file.read(id, sizeof(id));
		file.read(reinterpret_cast<char*>(&reserved), sizeof(reserved));
		file.read(reinterpret_cast<char*>(&payloadByteCount), sizeof(payloadByteCount));
		position += CHUNK_HEADER_BYTE_COUNT;
		const std::string idText(id, sizeof(id));

		// 中身が、ファイルの残りに収まっているか（途中で切れたファイルを読み進めない）
		if (payloadByteCount > fileByteCount - position)
		{
			error = name + ": chunk " + idText + " is truncated (" + std::to_string(payloadByteCount) + " bytes, "
				+ std::to_string(fileByteCount - position) + " left)";
			return false;
		}

		const bool isVertices = std::memcmp(id, CHUNK_VERTICES, sizeof(id)) == 0;
		const bool isIndices = std::memcmp(id, CHUNK_INDICES, sizeof(id)) == 0;
		if (isVertices || isIndices)
		{
			if ((isVertices && hasVertices) || (isIndices && hasIndices))
			{
				error = name + ": chunk " + idText + " appears twice";
				return false;
			}
			uint32_t count = 0;
			uint32_t stride = 0;
			if (payloadByteCount < ARRAY_PREFIX_BYTE_COUNT)
			{
				error = name + ": chunk " + idText + " is too small";
				return false;
			}
			file.read(reinterpret_cast<char*>(&count), sizeof(count));
			file.read(reinterpret_cast<char*>(&stride), sizeof(stride));
			const uint32_t expectedStride = isVertices ? ModelFormat::VERTEX_STRIDE : ModelFormat::INDEX_STRIDE;
			const uint32_t maxCount = isVertices ? ModelFormat::MAX_VERTEX_COUNT : ModelFormat::MAX_INDEX_COUNT;
			if (stride != expectedStride || count > maxCount
				|| payloadByteCount != ARRAY_PREFIX_BYTE_COUNT + static_cast<uint64_t>(count) * stride)
			{
				error = name + ": chunk " + idText + " has bad count " + std::to_string(count) + " or stride " + std::to_string(stride);
				return false;
			}

			// 頂点・インデックスは、ファイルの並びのまま配列へ 1 回で読む（作り変えない）
			const std::streamsize byteCount = static_cast<std::streamsize>(static_cast<uint64_t>(count) * stride);
			if (isVertices)
			{
				void* destination = vertexDestination(count);
				if (destination == nullptr && count > 0)
				{
					error = name + ": no place to read vertices";
					return false;
				}
				file.read(static_cast<char*>(destination), byteCount);
				hasVertices = true;
			}
			else
			{
				indices.resize(count);
				file.read(reinterpret_cast<char*>(indices.data()), byteCount);
				hasIndices = true;
			}
		}
		else if (std::memcmp(id, CHUNK_SUBSETS, sizeof(id)) == 0)
		{
			if (hasSubsets)
			{
				error = name + ": chunk SUBS appears twice";
				return false;
			}
			std::vector<uint8_t> payload(static_cast<size_t>(payloadByteCount));
			file.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payloadByteCount));
			if (!file || !ParseSubsets(payload, subsets, error))
			{
				error = name + ": chunk SUBS: " + (error.empty() ? std::string("read failed") : error);
				return false;
			}
			hasSubsets = true;
		}
		else
		{
			// 知らないかたまり（後の版で足したもの）は読み飛ばす
			file.seekg(static_cast<std::streamoff>(payloadByteCount), std::ios::cur);
		}
		if (!file)
		{
			error = name + ": read failed in chunk " + idText;
			return false;
		}
		position += payloadByteCount;
	}

	if (!hasVertices || !hasIndices || !hasSubsets)
	{
		error = name + ": missing chunk (VERT " + (hasVertices ? "ok" : "missing") + ", INDX " + (hasIndices ? "ok" : "missing")
			+ ", SUBS " + (hasSubsets ? "ok" : "missing") + ")";
		return false;
	}
	return true;
}

bool ModelBinary::ParseSubsets(const std::vector<uint8_t>& payload, std::vector<ModelSubset>& subsets, std::string& error)
{
	uint64_t position = 0;
	const uint64_t size = payload.size();

	// position から uint32 を 1 つ読む。残りが足りなければ false
	const auto readUint32 = [&](uint32_t& value) -> bool
	{
		if (size - position < sizeof(uint32_t))
		{
			return false;
		}
		std::memcpy(&value, payload.data() + position, sizeof(uint32_t));
		position += sizeof(uint32_t);
		return true;
	};

	uint32_t count = 0;
	if (!readUint32(count) || count > ModelFormat::MAX_SUBSET_COUNT)
	{
		error = "bad subset count";
		return false;
	}
	subsets.resize(count);
	for (ModelSubset& subset : subsets)
	{
		uint32_t nameLength = 0;
		if (!readUint32(subset.vertexOffset) || !readUint32(subset.vertexCount) || !readUint32(subset.indexOffset)
			|| !readUint32(subset.indexCount) || !readUint32(nameLength))
		{
			error = "subset is truncated";
			return false;
		}
		if (nameLength > ModelFormat::MAX_NAME_LENGTH || size - position < nameLength)
		{
			error = "subset name is too long or truncated";
			return false;
		}
		subset.name.assign(reinterpret_cast<const char*>(payload.data() + position), nameLength);
		position += nameLength;
	}
	if (position != size)
	{
		error = "extra bytes after subsets";
		return false;
	}
	return true;
}

void ModelBinary::AppendUint32(std::vector<uint8_t>& bytes, uint32_t value)
{
	AppendBytes(bytes, &value, sizeof(value));
}

void ModelBinary::AppendUint64(std::vector<uint8_t>& bytes, uint64_t value)
{
	AppendBytes(bytes, &value, sizeof(value));
}

void ModelBinary::AppendBytes(std::vector<uint8_t>& bytes, const void* data, size_t byteCount)
{
	const uint8_t* begin = static_cast<const uint8_t*>(data);
	bytes.insert(bytes.end(), begin, begin + byteCount);
}

void ModelBinary::AppendChunk(std::vector<uint8_t>& bytes, const char (&id)[CHUNK_ID_LENGTH], const std::vector<uint8_t>& payload)
{
	constexpr uint32_t RESERVED = 0;
	AppendBytes(bytes, id, CHUNK_ID_LENGTH);
	AppendUint32(bytes, RESERVED);
	AppendUint64(bytes, payload.size());
	AppendBytes(bytes, payload.data(), payload.size());
}

std::string ModelBinary::ToUtf8(const std::filesystem::path& path)
{
	// C++17 の u8string() は std::string を返す。C++20 では std::u8string になるので、どちらでも通る形で写す
	const auto utf8 = path.u8string();
	return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}
