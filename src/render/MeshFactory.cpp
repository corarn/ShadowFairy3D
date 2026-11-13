#include "render/MeshFactory.h"
#include <cmath>
#include <vector>

using DirectX::XMFLOAT2;
using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4;

namespace
{
	constexpr float PI = 3.14159265f;
	const XMFLOAT4 WHITE(1.0f, 1.0f, 1.0f, 1.0f);

	// 4つの角（時計回り）から四角形1枚を足す
	void AppendQuad(std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices,
		const XMFLOAT3& corner0, const XMFLOAT3& corner1, const XMFLOAT3& corner2, const XMFLOAT3& corner3, const XMFLOAT3& normal)
	{
		const uint32_t base = static_cast<uint32_t>(vertices.size());
		vertices.push_back({ corner0, normal, XMFLOAT2(0.0f, 0.0f), WHITE });
		vertices.push_back({ corner1, normal, XMFLOAT2(1.0f, 0.0f), WHITE });
		vertices.push_back({ corner2, normal, XMFLOAT2(1.0f, 1.0f), WHITE });
		vertices.push_back({ corner3, normal, XMFLOAT2(0.0f, 1.0f), WHITE });
		indices.insert(indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
	}
}

bool MeshFactory::CreatePlane(ID3D11Device* device, Mesh& mesh, float sizeX, float sizeZ)
{
	const float halfX = sizeX / 2.0f;
	const float halfZ = sizeZ / 2.0f;
	std::vector<MeshVertex> vertices;
	std::vector<uint32_t> indices;
	AppendQuad(vertices, indices,
		XMFLOAT3(-halfX, 0.0f, halfZ), XMFLOAT3(halfX, 0.0f, halfZ),
		XMFLOAT3(halfX, 0.0f, -halfZ), XMFLOAT3(-halfX, 0.0f, -halfZ), XMFLOAT3(0.0f, 1.0f, 0.0f));
	return mesh.Create(device, vertices, indices);
}

bool MeshFactory::CreateBox(ID3D11Device* device, Mesh& mesh, float sizeX, float sizeY, float sizeZ)
{
	const float x = sizeX / 2.0f;
	const float y = sizeY / 2.0f;
	const float z = sizeZ / 2.0f;
	std::vector<MeshVertex> vertices;
	std::vector<uint32_t> indices;

	// 上・下・手前(-Z)・奥(+Z)・右(+X)・左(-X)。それぞれ外から見て時計回りに角を並べる
	AppendQuad(vertices, indices, XMFLOAT3(-x, y, z), XMFLOAT3(x, y, z), XMFLOAT3(x, y, -z), XMFLOAT3(-x, y, -z), XMFLOAT3(0.0f, 1.0f, 0.0f));
	AppendQuad(vertices, indices, XMFLOAT3(-x, -y, -z), XMFLOAT3(x, -y, -z), XMFLOAT3(x, -y, z), XMFLOAT3(-x, -y, z), XMFLOAT3(0.0f, -1.0f, 0.0f));
	AppendQuad(vertices, indices, XMFLOAT3(-x, y, -z), XMFLOAT3(x, y, -z), XMFLOAT3(x, -y, -z), XMFLOAT3(-x, -y, -z), XMFLOAT3(0.0f, 0.0f, -1.0f));
	AppendQuad(vertices, indices, XMFLOAT3(x, y, z), XMFLOAT3(-x, y, z), XMFLOAT3(-x, -y, z), XMFLOAT3(x, -y, z), XMFLOAT3(0.0f, 0.0f, 1.0f));
	AppendQuad(vertices, indices, XMFLOAT3(x, y, -z), XMFLOAT3(x, y, z), XMFLOAT3(x, -y, z), XMFLOAT3(x, -y, -z), XMFLOAT3(1.0f, 0.0f, 0.0f));
	AppendQuad(vertices, indices, XMFLOAT3(-x, y, z), XMFLOAT3(-x, y, -z), XMFLOAT3(-x, -y, -z), XMFLOAT3(-x, -y, z), XMFLOAT3(-1.0f, 0.0f, 0.0f));
	return mesh.Create(device, vertices, indices);
}

bool MeshFactory::CreateSphere(ID3D11Device* device, Mesh& mesh, float radius, uint32_t sliceCount, uint32_t stackCount)
{
	std::vector<MeshVertex> vertices;
	std::vector<uint32_t> indices;

	// 緯度（上から下）と経度（ぐるり1周）で格子状に頂点を置く
	for (uint32_t stack = 0; stack <= stackCount; stack++)
	{
		const float v = static_cast<float>(stack) / static_cast<float>(stackCount);
		const float polar = v * PI;
		for (uint32_t slice = 0; slice <= sliceCount; slice++)
		{
			const float u = static_cast<float>(slice) / static_cast<float>(sliceCount);
			const float azimuth = u * 2.0f * PI;
			const XMFLOAT3 normal(std::sin(polar) * std::cos(azimuth), std::cos(polar), std::sin(polar) * std::sin(azimuth));
			const XMFLOAT3 position(normal.x * radius, normal.y * radius, normal.z * radius);
			vertices.push_back({ position, normal, XMFLOAT2(u, v), WHITE });
		}
	}

	const uint32_t rowVertexCount = sliceCount + 1;
	for (uint32_t stack = 0; stack < stackCount; stack++)
	{
		for (uint32_t slice = 0; slice < sliceCount; slice++)
		{
			const uint32_t topLeft = stack * rowVertexCount + slice;
			const uint32_t bottomLeft = topLeft + rowVertexCount;
			indices.insert(indices.end(), { topLeft, topLeft + 1, bottomLeft, topLeft + 1, bottomLeft + 1, bottomLeft });
		}
	}
	return mesh.Create(device, vertices, indices);
}

bool MeshFactory::CreateCylinder(ID3D11Device* device, Mesh& mesh, float radius, float height, uint32_t sliceCount)
{
	std::vector<MeshVertex> vertices;
	std::vector<uint32_t> indices;
	const float halfHeight = height / 2.0f;

	// 側面
	for (uint32_t slice = 0; slice <= sliceCount; slice++)
	{
		const float u = static_cast<float>(slice) / static_cast<float>(sliceCount);
		const float azimuth = u * 2.0f * PI;
		const XMFLOAT3 normal(std::cos(azimuth), 0.0f, std::sin(azimuth));
		vertices.push_back({ XMFLOAT3(normal.x * radius, halfHeight, normal.z * radius), normal, XMFLOAT2(u, 0.0f), WHITE });
		vertices.push_back({ XMFLOAT3(normal.x * radius, -halfHeight, normal.z * radius), normal, XMFLOAT2(u, 1.0f), WHITE });
	}
	for (uint32_t slice = 0; slice < sliceCount; slice++)
	{
		const uint32_t top = slice * 2;
		indices.insert(indices.end(), { top, top + 2, top + 1, top + 2, top + 3, top + 1 });
	}

	// 上下のふた。中心の点から扇形に三角形を並べる
	for (int side = 0; side < 2; side++)
	{
		const float y = (side == 0) ? halfHeight : -halfHeight;
		const XMFLOAT3 normal(0.0f, (side == 0) ? 1.0f : -1.0f, 0.0f);
		const uint32_t center = static_cast<uint32_t>(vertices.size());
		vertices.push_back({ XMFLOAT3(0.0f, y, 0.0f), normal, XMFLOAT2(0.5f, 0.5f), WHITE });
		for (uint32_t slice = 0; slice <= sliceCount; slice++)
		{
			const float azimuth = static_cast<float>(slice) / static_cast<float>(sliceCount) * 2.0f * PI;
			const float cosine = std::cos(azimuth);
			const float sine = std::sin(azimuth);
			vertices.push_back({ XMFLOAT3(cosine * radius, y, sine * radius), normal, XMFLOAT2(cosine * 0.5f + 0.5f, sine * 0.5f + 0.5f), WHITE });
		}
		for (uint32_t slice = 0; slice < sliceCount; slice++)
		{
			const uint32_t rim = center + 1 + slice;
			if (side == 0)
			{
				indices.insert(indices.end(), { center, rim + 1, rim });
			}
			else
			{
				indices.insert(indices.end(), { center, rim, rim + 1 });
			}
		}
	}
	return mesh.Create(device, vertices, indices);
}

bool MeshFactory::CreateTorus(ID3D11Device* device, Mesh& mesh, float ringRadius, float tubeRadius, uint32_t ringSegmentCount, uint32_t tubeSegmentCount)
{
	std::vector<MeshVertex> vertices;
	std::vector<uint32_t> indices;

	for (uint32_t ring = 0; ring <= ringSegmentCount; ring++)
	{
		const float u = static_cast<float>(ring) / static_cast<float>(ringSegmentCount);
		const float ringAngle = u * 2.0f * PI;
		const float ringCos = std::cos(ringAngle);
		const float ringSin = std::sin(ringAngle);
		for (uint32_t tube = 0; tube <= tubeSegmentCount; tube++)
		{
			const float v = static_cast<float>(tube) / static_cast<float>(tubeSegmentCount);
			const float tubeAngle = v * 2.0f * PI;
			const float tubeCos = std::cos(tubeAngle);
			const float tubeSin = std::sin(tubeAngle);

			// 管の断面の円を、輪の中心線に沿ってぐるりと回す
			const XMFLOAT3 normal(tubeCos * ringCos, tubeSin, tubeCos * ringSin);
			const XMFLOAT3 position(
				(ringRadius + tubeRadius * tubeCos) * ringCos,
				tubeRadius * tubeSin,
				(ringRadius + tubeRadius * tubeCos) * ringSin);
			vertices.push_back({ position, normal, XMFLOAT2(u, v), WHITE });
		}
	}

	const uint32_t rowVertexCount = tubeSegmentCount + 1;
	for (uint32_t ring = 0; ring < ringSegmentCount; ring++)
	{
		for (uint32_t tube = 0; tube < tubeSegmentCount; tube++)
		{
			const uint32_t current = ring * rowVertexCount + tube;
			const uint32_t next = current + rowVertexCount;
			indices.insert(indices.end(), { current, current + 1, next, current + 1, next + 1, next });
		}
	}
	return mesh.Create(device, vertices, indices);
}
