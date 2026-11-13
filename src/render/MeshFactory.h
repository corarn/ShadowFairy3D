#pragma once
#include <cstdint>
#include <d3d11.h>
#include "render/Mesh.h"

// 計算で作れる基本の形（板・箱・球・円柱・輪）のメッシュを作る。
// どれも原点が中心で、表の面が外を向く（時計回りが表）。
class MeshFactory
{
public:
	MeshFactory() = delete;

	// 上向き（+Y）の板。XZ 平面に広がる
	static bool CreatePlane(ID3D11Device* device, Mesh& mesh, float sizeX, float sizeZ);

	static bool CreateBox(ID3D11Device* device, Mesh& mesh, float sizeX, float sizeY, float sizeZ);
	static bool CreateSphere(ID3D11Device* device, Mesh& mesh, float radius, uint32_t sliceCount, uint32_t stackCount);

	// Y 軸に沿って立つ円柱。上下のふた付き
	static bool CreateCylinder(ID3D11Device* device, Mesh& mesh, float radius, float height, uint32_t sliceCount);

	// XZ 平面に寝ている輪。ringRadius は輪の中心線までの半径、tubeRadius は管の太さの半径
	static bool CreateTorus(ID3D11Device* device, Mesh& mesh, float ringRadius, float tubeRadius, uint32_t ringSegmentCount, uint32_t tubeSegmentCount);
};
