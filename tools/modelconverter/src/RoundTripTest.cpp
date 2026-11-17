#include "RoundTripTest.h"
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include "model/ModelBinary.h"

bool RoundTripTest::Run()
{
	int failureCount = 0;
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / "sf3d_gmdl_test";
	std::filesystem::create_directories(folder);
	const std::filesystem::path path = folder / "sample.gmdl";
	const std::filesystem::path brokenPath = folder / "broken.gmdl";

	// 1. 書いて読んで、同じになるか
	const ModelData original = MakeSampleModel();
	std::vector<std::string> problems;
	Check(ModelFormat::Validate(original, problems), "sample model passes validation", failureCount);
	std::string error;
	Check(ModelBinary::WriteToFile(original, path, error), "write sample", failureCount);
	ModelData loaded;
	Check(ModelBinary::ReadFromFile(path, loaded, error), "read sample back", failureCount);
	Check(IsSame(original, loaded), "read model is identical to the written one", failureCount);

	const std::vector<uint8_t> bytes = ReadBytes(path);

	// 2-1. 目印が違う
	{
		std::vector<uint8_t> broken = bytes;
		broken[0] = 'X';
		WriteBytes(brokenPath, broken);
		ModelData model;
		const bool isRead = ModelBinary::ReadFromFile(brokenPath, model, error);
		Check(!isRead, "bad magic is rejected (" + error + ")", failureCount);
	}

	// 2-2. 版が違う（目印の直後の uint32）
	{
		std::vector<uint8_t> broken = bytes;
		const uint32_t futureVersion = ModelFormat::VERSION + 1;
		std::memcpy(broken.data() + sizeof(ModelFormat::MAGIC), &futureVersion, sizeof(futureVersion));
		WriteBytes(brokenPath, broken);
		ModelData model;
		const bool isRead = ModelBinary::ReadFromFile(brokenPath, model, error);
		Check(!isRead, "unknown version is rejected (" + error + ")", failureCount);
	}

	// 2-3. 途中で切れた（どの長さで切っても断る）
	{
		int acceptedCount = 0;
		for (size_t length = 0; length < bytes.size(); ++length)
		{
			WriteBytes(brokenPath, std::vector<uint8_t>(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length)));
			ModelData model;
			if (ModelBinary::ReadFromFile(brokenPath, model, error))
			{
				++acceptedCount;
			}
		}
		Check(acceptedCount == 0, "every truncated length (" + std::to_string(bytes.size()) + " cases) is rejected", failureCount);
	}

	// 3. 知らないかたまりを足しても読める（かたまりの数を 1 増やし、最後に "XTRA" を足す）
	{
		constexpr size_t CHUNK_COUNT_OFFSET = 12;
		constexpr uint32_t EXTRA_PAYLOAD = 0x12345678;
		constexpr uint32_t RESERVED = 0;
		constexpr uint64_t EXTRA_BYTE_COUNT = sizeof(EXTRA_PAYLOAD);
		std::vector<uint8_t> extended = bytes;
		uint32_t chunkCount = 0;
		std::memcpy(&chunkCount, extended.data() + CHUNK_COUNT_OFFSET, sizeof(chunkCount));
		++chunkCount;
		std::memcpy(extended.data() + CHUNK_COUNT_OFFSET, &chunkCount, sizeof(chunkCount));
		const char id[4] = { 'X', 'T', 'R', 'A' };
		extended.insert(extended.end(), id, id + sizeof(id));
		extended.insert(extended.end(), reinterpret_cast<const uint8_t*>(&RESERVED), reinterpret_cast<const uint8_t*>(&RESERVED) + sizeof(RESERVED));
		extended.insert(extended.end(), reinterpret_cast<const uint8_t*>(&EXTRA_BYTE_COUNT), reinterpret_cast<const uint8_t*>(&EXTRA_BYTE_COUNT) + sizeof(EXTRA_BYTE_COUNT));
		extended.insert(extended.end(), reinterpret_cast<const uint8_t*>(&EXTRA_PAYLOAD), reinterpret_cast<const uint8_t*>(&EXTRA_PAYLOAD) + sizeof(EXTRA_PAYLOAD));
		WriteBytes(brokenPath, extended);
		ModelData model;
		const bool isRead = ModelBinary::ReadFromFile(brokenPath, model, error);
		Check(isRead && IsSame(original, model), "unknown chunk is skipped", failureCount);
	}

	// 4. 検査が、おかしな中身を見つける
	{
		ModelData outOfRange = original;
		outOfRange.indices[1] = static_cast<uint32_t>(outOfRange.vertices.size());
		problems.clear();
		Check(!ModelFormat::Validate(outOfRange, problems), "out-of-range index is found", failureCount);

		ModelData notANumber = original;
		notANumber.vertices[0].position[1] = std::numeric_limits<float>::quiet_NaN();
		problems.clear();
		Check(!ModelFormat::Validate(notANumber, problems), "NaN is found", failureCount);

		ModelData crossing = original;
		crossing.indices[0] = crossing.subsets[1].vertexOffset;
		problems.clear();
		Check(!ModelFormat::Validate(crossing, problems), "index crossing into another subset is found", failureCount);
	}

	std::filesystem::remove_all(folder);
	std::cout << (failureCount == 0 ? "all tests passed" : "tests FAILED: " + std::to_string(failureCount)) << std::endl;
	return failureCount == 0;
}

ModelData RoundTripTest::MakeSampleModel()
{
	ModelData model;

	// 部品ごとに三角形 1 つ。値は、読み書きで 1 ビットでも変われば分かるように、きりのよくない数にする
	constexpr int VERTEX_COUNT = 6;
	for (int i = 0; i < VERTEX_COUNT; ++i)
	{
		const float value = static_cast<float>(i);
		ModelVertex vertex;
		vertex.position[0] = 0.1f * value;
		vertex.position[1] = -0.37f * value;
		vertex.position[2] = 1.0f / (value + 3.0f);
		vertex.normal[0] = 0.0f;
		vertex.normal[1] = 1.0f;
		vertex.normal[2] = 0.0f;
		vertex.uv[0] = 0.25f * value;
		vertex.uv[1] = 0.75f - 0.1f * value;
		vertex.color[0] = 0.11f * value;
		vertex.color[1] = 0.5f;
		vertex.color[2] = 1.0f - 0.13f * value;
		vertex.color[3] = 0.3f;
		model.vertices.push_back(vertex);
	}
	model.indices = { 0, 1, 2, 3, 5, 4 };

	ModelSubset first;
	first.name = "first";
	first.vertexOffset = 0;
	first.vertexCount = 3;
	first.indexOffset = 0;
	first.indexCount = 3;
	ModelSubset second;
	second.name = "second_part";
	second.vertexOffset = 3;
	second.vertexCount = 3;
	second.indexOffset = 3;
	second.indexCount = 3;
	model.subsets = { first, second };
	return model;
}

bool RoundTripTest::IsSame(const ModelData& a, const ModelData& b)
{
	if (a.vertices.size() != b.vertices.size() || a.indices != b.indices || a.subsets.size() != b.subsets.size())
	{
		return false;
	}
	if (std::memcmp(a.vertices.data(), b.vertices.data(), a.vertices.size() * sizeof(ModelVertex)) != 0)
	{
		return false;
	}
	for (size_t i = 0; i < a.subsets.size(); ++i)
	{
		const ModelSubset& x = a.subsets[i];
		const ModelSubset& y = b.subsets[i];
		if (x.name != y.name || x.vertexOffset != y.vertexOffset || x.vertexCount != y.vertexCount || x.indexOffset != y.indexOffset
			|| x.indexCount != y.indexCount)
		{
			return false;
		}
	}
	return true;
}

std::vector<uint8_t> RoundTripTest::ReadBytes(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

void RoundTripTest::WriteBytes(const std::filesystem::path& path, const std::vector<uint8_t>& bytes)
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void RoundTripTest::Check(bool condition, const std::string& label, int& failureCount)
{
	std::cout << (condition ? "  ok   " : "  FAIL ") << label << std::endl;
	if (!condition)
	{
		++failureCount;
	}
}
