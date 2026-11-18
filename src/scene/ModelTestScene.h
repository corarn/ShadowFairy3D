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
	CatFront,	// 猫2体を正面から
	CatSide,	// 猫2体を真横から
	CatGame,	// 猫2体を、ゲームと同じ斜め上（約 51 度）から
	CatGameFar,	// 同じ角度で、ゲームの画面と同じくらい小さく映る距離から
};

// 猫1体ぶんの色。部品の形は 1P・2P で同じで、違うのはここだけ
struct CatPalette
{
	DirectX::XMFLOAT3 fur;		// 毛の色
	DirectX::XMFLOAT3 accent;	// 羽・宝石・胸の葉の飾り・目の色（光が当たったときの色）
	DirectX::XMFLOAT3 glow;		// 同じ部品が自分で光る色。部品ごとに強さを掛けて使う
};

// モデルの確認用の画面。Blender で作ったモデル（assets/models の下の .gmdl）を、床の上に材質付きで全部並べる。
// （今は、起動からも撮影からも呼ばれていない。モデルを近くで見るのは、撮影の model_cats・model_enemies・model_rat が代わりをしている。
//   柱・かがり火・がれきなど、この画面でしか使わないモデルは assets/models/test にある）
// 形が裏返っていないか・大きさや原点が合っているか・影が落ちるかを、ゲームに組み込む前にこれで確かめる。
// 読めなかったモデルは、ログに理由を出して、その1つだけ描かずに続ける。
//
// 猫は部品ごとにファイルが分かれている（エンジンは1つのメッシュに1つの材質しか付けられないため）。
// AddCat が「どの部品に、どの材質を付けて、どこに置くか」の見本になっている。
class ModelTestScene
{
public:
	// modelDirectory は .gmdl のあるフォルダ（assets/models。最後に / を付けない。中の cat・enemy/slime・test を読む）
	bool Initialize(ID3D11Device* device, const std::wstring& modelDirectory);
	void Build(RenderWorld& world, Camera& camera, float aspectRatio, float timeSec, ModelTestView view) const;

private:
	Mesh m_floor;
	Mesh m_box;
	Mesh m_catBody;
	Mesh m_catSkin;
	Mesh m_catWhiskers;
	Mesh m_catEyes;
	Mesh m_catGold;
	Mesh m_catGems;
	Mesh m_catRuff;
	Mesh m_catWing;
	Mesh m_catWingTrim;
	Mesh m_catWingLeft;
	Mesh m_catWingTrimLeft;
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

	void AddCat(RenderWorld& world, const DirectX::XMFLOAT3& position, float yawRad, const CatPalette& palette, float timeSec) const;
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

	// 羽の付け根を置く場所（猫の体の座標。左の羽は X の符号を逆にする）。make_models.py の ENGINE_WING_ROOT と同じ値。
	// 肩甲骨の後ろ・背中の上。前は肩の上（Z = 0.031）だったので、羽ばたいて上がった前の葉が耳・頭の後ろに刺さっていた
	static constexpr float WING_ROOT_X = 0.050f;
	static constexpr float WING_ROOT_Y = 0.165f;
	static constexpr float WING_ROOT_Z = -0.030f;

	// 羽の角度。水平から少し持ち上げた所を中心に、上下に羽ばたく
	static constexpr float WING_REST_ANGLE_RAD = 0.42f;
	static constexpr float WING_FLAP_ANGLE_RAD = 0.30f;
	static constexpr float WING_FLAP_SPEED = 16.0f;

	// 部品ごとの光の強さ（CatPalette::glow に掛ける）
	static constexpr float EYE_GLOW_SCALE = 0.8f;
	static constexpr float GEM_GLOW_SCALE = 0.35f;
	static constexpr float WING_GLOW_SCALE = 0.30f;
	static constexpr float RUFF_GLOW_SCALE = 0.15f;

	// CatGame のカメラ。角度は GameView の CAMERA_PITCH_RAD と同じ
	static constexpr float CAT_GAME_VIEW_PITCH_RAD = 0.89f;
	static constexpr float CAT_GAME_VIEW_DISTANCE = 4.4f;

	// CatGameFar の距離。猫の体が画面上で 70 ピクセルくらいになる（ゲームでの見え方に近い）
	static constexpr float CAT_GAME_FAR_VIEW_DISTANCE = 10.5f;

	// モデルの大きさ（make_models.py で決めた値）。部品を積むときの高さに使う
	static constexpr float PILLAR_HEIGHT = 2.6f;
	static constexpr float WALL_CAP_WIDTH = 1.0f;

	// ArenaScene の壁と同じ大きさ
	static constexpr float WALL_HEIGHT = 1.1f;
	static constexpr float WALL_THICKNESS = 0.7f;
	static constexpr int WALL_CAP_COUNT = 3;
};
