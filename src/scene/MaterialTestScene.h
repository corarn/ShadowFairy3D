#pragma once
#include <d3d11.h>
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/RenderWorld.h"

// 描画の確認用の画面。床の上に、ざらつきと金属っぽさを少しずつ変えた球を並べる。
// 光・影・映り込みが正しく計算できているかを、ゲームを作る前にこれで確かめる。
class MaterialTestScene
{
public:
	bool Initialize(ID3D11Device* device);
	void Build(RenderWorld& world, Camera& camera, float aspectRatio, float timeSec) const;

private:
	Mesh m_floor;
	Mesh m_sphere;
	Mesh m_box;
	Mesh m_torus;
	Mesh m_cylinder;

	static constexpr int SPHERE_COLUMN_COUNT = 6;
	static constexpr float SPHERE_RADIUS = 0.5f;
	static constexpr float SPHERE_SPACING = 1.3f;
	static constexpr float FLOOR_SIZE = 40.0f;
};
