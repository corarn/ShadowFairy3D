#pragma once
#include <string>
#include <vector>
#include <d3d11.h>
#include <DirectXMath.h>
#include "game/Game.h"
#include "game/Random.h"
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/RenderWorld.h"
#include "scene/ParticleSystem.h"

// ゲームの舞台「月の広場」。夜の、崖の上の石畳の広場。
// まわりは深い谷で、滝の落ちる浮き島・松・崩れた塔・アーチの壁・石の橋が広場を囲み、谷の向こうに城が見える。
// 広場のふちは石の手すりで、猫の顔のランタンと水晶が照らす。動かないものは全部ここが置く。
class ArenaScene
{
public:
	// modelDirectory は、Blender で作ったモデル（.sfm）の入っているフォルダ
	bool Initialize(ID3D11Device* device, const std::wstring& modelDirectory);

	// ただよう光の粒を進める
	void Update(float deltaSec);

	// 動かないものと、月・ランタン・水晶の光を world に足す。
	// 光の板をカメラへ向けるので、カメラを決めた後に呼ぶこと
	void AddToWorld(RenderWorld& world, const Camera& camera, float timeSec) const;

	// 手すりの内側の面を、ルールが決めている「動ける範囲」の端にぴったり合わせる
	static constexpr float HALF_WIDTH = Game::ARENA_HALF_WIDTH;
	static constexpr float HALF_DEPTH = Game::ARENA_HALF_DEPTH;

private:
	static constexpr int ISLAND_KIND_COUNT = 3;

	// 置く物1つ
	struct Prop
	{
		const Mesh* mesh;
		DirectX::XMFLOAT3 position;
		float yawRad;
		float scale;
	};

	// 光る水晶1つ。hasLight のものだけ、まわりを照らす（点光源の数には限りがあるため）
	struct Crystal
	{
		DirectX::XMFLOAT3 position;
		float scale;
		bool hasLight;
	};

	// ランタン1つ。hasLight のものだけ、まわりを照らす
	struct Lantern
	{
		DirectX::XMFLOAT3 position;
		float yawRad;
		bool hasLight;
	};

	// 滝1本。position は、落ち始める所（上のふちの真ん中）
	struct Waterfall
	{
		DirectX::XMFLOAT3 position;
		float yawRad;
		float width;
		float height;
	};

	Mesh m_floor;
	Mesh m_water;
	Mesh m_quad;

	// 舞台用のモデル（tools/blender/make_stage.py）。浮き島は、[0] = 大、[1] = 小、[2] = 細長い
	Mesh m_plazaCliff;
	Mesh m_islands[ISLAND_KIND_COUNT];
	Mesh m_pine;
	Mesh m_tower;
	Mesh m_archway;
	Mesh m_bridge;
	Mesh m_castle;
	Mesh m_castleGlow;
	Mesh m_moonStatue;

	// 控室と共通のモデル（tools/blender/make_lobby.py）
	Mesh m_balustrade;
	Mesh m_lantern;
	Mesh m_lanternGlow;
	Mesh m_crystal;

	std::vector<Prop> m_props;
	std::vector<Crystal> m_crystals;
	std::vector<Lantern> m_lanterns;
	std::vector<Waterfall> m_waterfalls;
	ParticleSystem m_motes;
	Random m_random;

	// 次の光の粒を出すまでの時間をためておく
	float m_moteTimerSec = 0.0f;

	void PlaceProps();
	void AddIsland(int kind, float x, float y, float z, float yawRad, float radius, int pineCount, Random& random);
	void AddGround(RenderWorld& world, float timeSec) const;
	void AddRailings(RenderWorld& world) const;
	void AddLights(RenderWorld& world, const Camera& camera, float timeSec) const;
	void AddWaterfalls(RenderWorld& world, float timeSec) const;
	void AddBackdrop(RenderWorld& world, const Camera& camera) const;

	static DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& color, float scale);

	// --- 広場 ---
	// 石畳は、手すりの外まで少し広く敷く（手すりの足元で床が切れて見えないように）
	static constexpr float FLOOR_MARGIN = 1.2f;
	static constexpr float FLOOR_TEXTURE_SCALE = 0.25f;

	// 手すりの厚み。内側の面を「動ける範囲」の端に合わせるので、中心線はこの半分だけ外に置く
	static constexpr float RAILING_THICKNESS = 0.3f;

	// 手すりのモデル1区切りの長さ
	static constexpr float RAILING_LENGTH = 2.0f;

	// 床の真ん中の、月の紋章
	static constexpr float EMBLEM_DIAMETER = 10.5f;
	static constexpr float DECAL_HEIGHT = 0.03f;

	// --- 谷 ---
	// 谷底の水面の高さと、広さ
	static constexpr float WATER_HEIGHT = -24.0f;
	static constexpr float WATER_SIZE = 420.0f;

	// --- 明かり ---
	static constexpr float LANTERN_LIGHT_HEIGHT = 1.25f;
	static constexpr float LANTERN_LIGHT_RADIUS = 10.0f;
	static constexpr float CRYSTAL_LIGHT_RADIUS = 10.0f;

	// --- ただよう光の粒 ---
	static constexpr float MOTE_INTERVAL_SEC = 0.035f;
	static constexpr uint32_t PROP_SEED = 11;
};
