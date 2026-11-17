#include "model/ModelFormat.h"
#include <cmath>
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
	const size_t problemCountBefore = problems.size();
	const uint64_t vertexCount = model.vertices.size();
	const uint64_t indexCount = model.indices.size();

	if (vertexCount == 0 || vertexCount > MAX_VERTEX_COUNT)
	{
		problems.push_back("vertex count " + std::to_string(vertexCount) + " is out of range");
	}
	if (indexCount == 0 || indexCount > MAX_INDEX_COUNT || indexCount % INDICES_PER_TRIANGLE != 0)
	{
		problems.push_back("index count " + std::to_string(indexCount) + " is not a positive multiple of 3 within the limit");
	}

	// 無い頂点を指すインデックスがあると、GPU がでたらめな場所を読んでしまう
	for (size_t i = 0; i < model.indices.size(); ++i)
	{
		if (model.indices[i] >= vertexCount)
		{
			problems.push_back("index[" + std::to_string(i) + "] = " + std::to_string(model.indices[i]) + " is out of range");
			break;
		}
	}

	// NaN・無限大と、長さ 1 でない法線を探す（最初の 1 つだけ報告する）
	for (size_t i = 0; i < model.vertices.size(); ++i)
	{
		const ModelVertex& vertex = model.vertices[i];
		bool isFinite = true;
		for (const float value : vertex.position) { isFinite &= IsFinite(value); }
		for (const float value : vertex.normal) { isFinite &= IsFinite(value); }
		for (const float value : vertex.uv) { isFinite &= IsFinite(value); }
		for (const float value : vertex.color) { isFinite &= IsFinite(value); }
		if (!isFinite)
		{
			problems.push_back("vertex " + std::to_string(i) + " has NaN or infinity");
			break;
		}
		const float normalLength = std::sqrt(vertex.normal[0] * vertex.normal[0] + vertex.normal[1] * vertex.normal[1]
			+ vertex.normal[2] * vertex.normal[2]);
		if (std::fabs(normalLength - 1.0f) > NORMAL_LENGTH_TOLERANCE)
		{
			problems.push_back("vertex " + std::to_string(i) + " normal length is " + std::to_string(normalLength));
			break;
		}
	}

	// 部品は 1 つ以上。範囲が全体の中に収まり、部品のインデックスが自分の頂点の範囲だけを指していること
	if (model.subsets.empty() || model.subsets.size() > MAX_SUBSET_COUNT)
	{
		problems.push_back("subset count " + std::to_string(model.subsets.size()) + " is out of range");
	}
	for (size_t s = 0; s < model.subsets.size(); ++s)
	{
		const ModelSubset& subset = model.subsets[s];
		const std::string label = "subset " + std::to_string(s) + " (" + subset.name + ")";
		const uint64_t vertexEnd = static_cast<uint64_t>(subset.vertexOffset) + subset.vertexCount;
		const uint64_t indexEnd = static_cast<uint64_t>(subset.indexOffset) + subset.indexCount;
		if (subset.name.size() > MAX_NAME_LENGTH)
		{
			problems.push_back(label + ": name is too long");
		}
		if (subset.vertexCount == 0 || vertexEnd > vertexCount)
		{
			problems.push_back(label + ": vertex range is outside the model");
			continue;
		}
		if (subset.indexCount == 0 || subset.indexCount % INDICES_PER_TRIANGLE != 0 || subset.indexOffset % INDICES_PER_TRIANGLE != 0
			|| indexEnd > indexCount)
		{
			problems.push_back(label + ": index range is outside the model or not made of whole triangles");
			continue;
		}
		for (uint64_t i = subset.indexOffset; i < indexEnd; ++i)
		{
			const uint32_t index = model.indices[static_cast<size_t>(i)];
			if (index < subset.vertexOffset || index >= vertexEnd)
			{
				problems.push_back(label + ": index " + std::to_string(index) + " points outside the subset's vertices");
				break;
			}
		}
	}
	return problems.size() == problemCountBefore;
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
