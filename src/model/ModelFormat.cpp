#include "model/ModelFormat.h"
#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>

// ゲームの MeshVertex と同じ大きさでないと、そのまま頂点バッファにできない
static_assert(sizeof(ModelVertex) == ModelFormat::VERTEX_STRIDE, "ModelVertex must be 48 bytes (same as MeshVertex)");
static_assert(sizeof(uint32_t) == ModelFormat::INDEX_STRIDE, "indices are 32-bit");

bool ModelFormat::IsFinite(float value)
{
	return std::isfinite(value);
}

bool ModelFormat::Validate(const ModelData& model, std::vector<std::string>& problems)
{
	const bool isVerticesValid = ValidateVertices(model.vertices.data(), model.vertices.size(), problems);
	const bool isTopologyValid = ValidateTopology(model.vertices.size(), model.indices, model.subsets, problems);
	return isVerticesValid && isTopologyValid;
}

bool ModelFormat::ValidateVertices(const void* vertices, size_t vertexCount, std::vector<std::string>& problems)
{
	if (vertexCount == 0 || vertexCount > MAX_VERTEX_COUNT)
	{
		problems.push_back("vertex count " + std::to_string(vertexCount) + " is out of range");
		return false;
	}

	// 長さの 2 乗で比べる（平方根を取らずに済む）。(1 ± 許容差)² の範囲に入っていればよい
	const float minLengthSq = (1.0f - NORMAL_LENGTH_TOLERANCE) * (1.0f - NORMAL_LENGTH_TOLERANCE);
	const float maxLengthSq = (1.0f + NORMAL_LENGTH_TOLERANCE) * (1.0f + NORMAL_LENGTH_TOLERANCE);
	const unsigned char* bytes = static_cast<const unsigned char*>(vertices);

	// NaN・無限大と、長さ 1 でない法線を探す（最初の 1 つだけ報告する）
	for (size_t i = 0; i < vertexCount; ++i)
	{
		// 呼ぶ側の頂点の型（ゲームでは MeshVertex）に左右されないよう、同じ並びの ModelVertex に写して調べる
		ModelVertex vertex;
		std::memcpy(&vertex, bytes + i * sizeof(ModelVertex), sizeof(ModelVertex));
		bool isFinite = true;
		for (const float value : vertex.position) { isFinite &= IsFinite(value); }
		for (const float value : vertex.normal) { isFinite &= IsFinite(value); }
		for (const float value : vertex.uv) { isFinite &= IsFinite(value); }
		for (const float value : vertex.color) { isFinite &= IsFinite(value); }
		if (!isFinite)
		{
			problems.push_back("vertex " + std::to_string(i) + " has NaN or infinity");
			return false;
		}
		const float normalLengthSq = vertex.normal[0] * vertex.normal[0] + vertex.normal[1] * vertex.normal[1]
			+ vertex.normal[2] * vertex.normal[2];
		if (normalLengthSq < minLengthSq || normalLengthSq > maxLengthSq)
		{
			problems.push_back("vertex " + std::to_string(i) + " normal length is " + std::to_string(std::sqrt(normalLengthSq)));
			return false;
		}
	}
	return true;
}

bool ModelFormat::ValidateTopology(size_t vertexCount, const std::vector<uint32_t>& indices, const std::vector<ModelSubset>& subsets,
	std::vector<std::string>& problems)
{
	const uint64_t indexCount = indices.size();
	if (indexCount == 0 || indexCount > MAX_INDEX_COUNT || indexCount % INDICES_PER_TRIANGLE != 0)
	{
		problems.push_back("index count " + std::to_string(indexCount) + " is not a positive multiple of 3 within the limit");
		return false;
	}
	if (subsets.empty() || subsets.size() > MAX_SUBSET_COUNT)
	{
		problems.push_back("subset count " + std::to_string(subsets.size()) + " is out of range");
		return false;
	}

	// 部品は、頂点とインデックスを前から順にすき間なく分け合う（ゲームは全部をまとめて 1 回で描くので、
	// どの部品にも入らないインデックスがあってはいけない）。
	// 部品のインデックスは自分の頂点の範囲だけを指す。これで「無い頂点を指すインデックス」も全部見つかる
	uint64_t vertexEnd = 0;
	uint64_t indexEnd = 0;
	for (size_t s = 0; s < subsets.size(); ++s)
	{
		const ModelSubset& subset = subsets[s];
		const std::string label = "subset " + std::to_string(s) + " (" + subset.name + ")";
		if (subset.name.size() > MAX_NAME_LENGTH)
		{
			problems.push_back(label + ": name is too long");
			return false;
		}
		if (subset.vertexOffset != vertexEnd || subset.indexOffset != indexEnd)
		{
			problems.push_back(label + ": does not start where the previous subset ended");
			return false;
		}
		vertexEnd += subset.vertexCount;
		indexEnd += subset.indexCount;
		if (subset.vertexCount == 0 || vertexEnd > vertexCount)
		{
			problems.push_back(label + ": vertex range is outside the model");
			return false;
		}
		if (subset.indexCount == 0 || subset.indexCount % INDICES_PER_TRIANGLE != 0 || indexEnd > indexCount)
		{
			problems.push_back(label + ": index range is outside the model or not made of whole triangles");
			return false;
		}
		for (uint64_t i = subset.indexOffset; i < indexEnd; ++i)
		{
			const uint32_t index = indices[static_cast<size_t>(i)];
			if (index < subset.vertexOffset || index >= vertexEnd)
			{
				problems.push_back(label + ": index[" + std::to_string(i) + "] = " + std::to_string(index)
					+ " points outside the subset's vertices");
				return false;
			}
		}
	}
	if (vertexEnd != vertexCount || indexEnd != indexCount)
	{
		problems.push_back("subsets do not cover all vertices and indices");
		return false;
	}
	return true;
}

ModelBounds ModelFormat::ComputeBounds(const ModelData& model)
{
	ModelBounds bounds;
	if (model.vertices.empty())
	{
		return bounds;
	}
	for (int axis = 0; axis < 3; ++axis)
	{
		bounds.min[axis] = model.vertices[0].position[axis];
		bounds.max[axis] = model.vertices[0].position[axis];
	}
	for (const ModelVertex& vertex : model.vertices)
	{
		for (int axis = 0; axis < 3; ++axis)
		{
			bounds.min[axis] = (vertex.position[axis] < bounds.min[axis]) ? vertex.position[axis] : bounds.min[axis];
			bounds.max[axis] = (vertex.position[axis] > bounds.max[axis]) ? vertex.position[axis] : bounds.max[axis];
		}
	}
	return bounds;
}

std::string ModelFormat::Describe(const ModelData& model)
{
	constexpr int DECIMALS = 4;
	const ModelBounds bounds = ComputeBounds(model);
	std::ostringstream text;
	text << std::fixed << std::setprecision(DECIMALS);
	text << "format    : SF3DGMDL version " << VERSION << std::endl;
	text << "vertices  : " << model.vertices.size() << " (" << VERTEX_STRIDE << " bytes each: position 3, normal 3, uv 2, color 4 floats)" << std::endl;
	text << "indices   : " << model.indices.size() << " (" << model.indices.size() / INDICES_PER_TRIANGLE << " triangles, uint32)" << std::endl;
	text << "bounds    : min (" << bounds.min[0] << ", " << bounds.min[1] << ", " << bounds.min[2] << ")  max ("
		<< bounds.max[0] << ", " << bounds.max[1] << ", " << bounds.max[2] << ")" << std::endl;
	text << "subsets   : " << model.subsets.size() << std::endl;
	for (const ModelSubset& subset : model.subsets)
	{
		text << "  - " << subset.name << ": vertices " << subset.vertexOffset << " + " << subset.vertexCount
			<< ", indices " << subset.indexOffset << " + " << subset.indexCount << std::endl;
	}
	return text.str();
}
