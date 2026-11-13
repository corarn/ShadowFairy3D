#pragma once
#include <string>
#include <d3d11.h>
#include <DirectXMath.h>
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/RenderWorld.h"

// どこから見るか
enum class ModelTestView
{
	Overview,	// 全部が入る、斜め上から
	Cats,		// 猫とスライムに寄る
	Stones,		// 瓦礫・倒れた柱・壁の笠石に寄る
	Brazier,	// 柱の上のかがり火の器に寄る
};

// モデルの確認用の画面。Blender で作ったモデル（assets/models/*.sfm）を、床の上に材質付きで全部並べる。
// 形が裏返っていないか・大きさや原点が合っているか・影が落ちるかを、ゲームに組み込む前にこれで確かめる。
// 読めなかったモデルは、ログに理由を出して、その1つだけ描かずに続ける。
class ModelTestScene
{
public:
	// modelDirectory は .sfm のあるフォルダ（最後に / を付けない）
	bool Initialize(ID3D11Device* device, const std::wstring& modelDirectory);
	void Build(RenderWorld& world, Camera& camera, float aspectRatio, float timeSec, ModelTestView view) const;

private:
	Mesh m_floor;
	Mesh m_box;
	Mesh m_catBody;
	Mesh m_catEyes;
	Mesh m_slime;
	Mesh m_pillar;
	Mesh m_brazier;
	Mesh m_brazierCoals;
	Mesh m_rubbleA;
	Mesh m_rubbleB;
	Mesh m_rubbleC;
	Mesh m_brokenColumn;
	Mesh m_wallCap;

	// 読めたモデルだけを world に足す
	static void AddModel(RenderWorld& world, const Mesh& mesh, const DirectX::XMMATRIX& transform, const Material& material, bool castsShadow = true);

	void AddCat(RenderWorld& world, const DirectX::XMFLOAT3& position, float yawRad, const DirectX::XMFLOAT3& furColor, const DirectX::XMFLOAT3& eyeColor) const;
	void AddSlime(RenderWorld& world, const DirectX::XMFLOAT3& position, float radius, const DirectX::XMFLOAT3& color, float animationPhase) const;
	void AddPillarWithBrazier(RenderWorld& world, const DirectX::XMFLOAT3& position) const;
	void AddWallWithCaps(RenderWorld& world, const DirectX::XMFLOAT3& position) const;
	void AddStones(RenderWorld& world) const;
	static void SetupCamera(Camera& camera, float aspectRatio, ModelTestView view);

	static constexpr float FLOOR_SIZE = 40.0f;
	static constexpr float FLOOR_TEXTURE_SCALE = 0.25f;
	static constexpr float STONE_TEXTURE_SCALE = 0.5f;

	// ゲームと同じ、猫が浮いている高さ
	static constexpr float CAT_HOVER_HEIGHT = 0.78f;

	// モデルの大きさ（make_models.py で決めた値）。部品を積むときの高さに使う
	static constexpr float PILLAR_HEIGHT = 2.6f;
	static constexpr float WALL_CAP_WIDTH = 1.0f;

	// ArenaScene の壁と同じ大きさ
	static constexpr float WALL_HEIGHT = 1.1f;
	static constexpr float WALL_THICKNESS = 0.7f;
	static constexpr int WALL_CAP_COUNT = 3;
};
