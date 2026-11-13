#pragma once
#include <string>
#include <vector>
#include <d3d11.h>
#include <DirectXMath.h>
#include "game/Random.h"
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/RenderWorld.h"
#include "scene/ParticleSystem.h"

// 戦いの前の控室。夜の、紫色の魔法の庭。
// 石畳の広場のまわりに、猫の顔のランタン・光る水晶・本棚・クッション・光るキノコなどが並び、奥にポータルのアーチが立つ。
// 床の真ん中には、月と猫の紋章の魔法陣が光っている。動かないものと明かりは、全部ここが置く。
class LobbyScene
{
public:
	// modelDirectory は、Blender で作ったモデル（.sfm）の入っているフォルダ。
	// 小物のモデルが一部見つからなくても、その小物を置かないだけで、部屋は作る
	bool Initialize(ID3D11Device* device, const std::wstring& modelDirectory);

	// ただよう光の粒を進める
	void Update(float deltaSec);

	// 部屋と明かりを world に足す。portalProgress（0～1）は、出発までの進み具合（ポータルの光り方に使う）。
	// 光の板をカメラへ向けるので、カメラを決めた後に呼ぶこと
	void AddToWorld(RenderWorld& world, const Camera& camera, float timeSec, float portalProgress) const;

private:
	// 置く小物1つ
	struct Prop
	{
		const Mesh* mesh;
		DirectX::XMFLOAT3 position;
		float yawRad;
		float scale;
	};

	// つり下げる藤の花1房
	struct Wisteria
	{
		DirectX::XMFLOAT3 position;
		float scale;
		float swayPhase;
	};

	// 床の肉球のあと1つ
	struct PawPrint
	{
		float x;
		float z;
		float yawRad;
	};

	Mesh m_floor;
	Mesh m_ground;
	Mesh m_quad;
	Mesh m_sphere;

	// Blender で作ったモデル（tools/blender/make_lobby.py）。「_glow」は、そのモデルの光る部分
	Mesh m_arch;
	Mesh m_lantern;
	Mesh m_lanternGlow;
	Mesh m_fountain;
	Mesh m_crystal;
	Mesh m_bookshelf;
	Mesh m_bottlesGlow;
	Mesh m_table;
	Mesh m_orbStand;
	Mesh m_cushions;
	Mesh m_mushroom;
	Mesh m_mushroomGlow;
	Mesh m_banner;
	Mesh m_chest;
	Mesh m_weaponRack;
	Mesh m_balustrade;
	Mesh m_tree;
	Mesh m_wisteria;
	Mesh m_catStatue;

	// 色を付けずに置く小物（石・木・布。色はモデルの頂点の色に入っている）と、金の小物
	std::vector<Prop> m_props;
	std::vector<Prop> m_goldProps;
	std::vector<Prop> m_lanterns;
	std::vector<Prop> m_mushrooms;
	std::vector<Wisteria> m_wisterias;
	std::vector<PawPrint> m_pawPrints;
	ParticleSystem m_fireflies;
	Random m_random;
	float m_fireflyTimerSec = 0.0f;

	void PlaceProps();
	void AddFloor(RenderWorld& world) const;
	void AddProps(RenderWorld& world, float timeSec) const;
	void AddLights(RenderWorld& world, const Camera& camera, float timeSec) const;
	void AddPortal(RenderWorld& world, const Camera& camera, float timeSec, float portalProgress) const;

	static DirectX::XMMATRIX MakeMatrix(const Prop& prop);
	static DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& color, float scale);

	// --- 部屋の大きさ（m） ---
	// 石畳は、猫が動ける範囲（Lobby::HALF_WIDTH × HALF_DEPTH）より広く敷いて、その外側に家具を並べる
	static constexpr float FLOOR_HALF_WIDTH = 11.0f;
	static constexpr float FLOOR_FRONT_Z = -7.0f;
	static constexpr float FLOOR_BACK_Z = 9.0f;
	static constexpr float GROUND_SIZE = 160.0f;
	static constexpr float FLOOR_TEXTURE_SCALE = 0.25f;

	// 床の飾り（魔法陣・肉球）を置く高さ。床と重なってちらつかないよう、少し浮かせる
	static constexpr float DECAL_HEIGHT = 0.03f;
	static constexpr float CIRCLE_DIAMETER = 8.6f;
	static constexpr float PAW_SIZE = 0.85f;

	// --- ポータル ---
	// アーチを置く場所（開口部の真下）。開口部は幅 2.4・高さ 3.2
	static constexpr float ARCH_Z = 7.2f;
	static constexpr float PORTAL_WIDTH = 2.4f;
	static constexpr float PORTAL_HEIGHT = 3.2f;

	// --- 明かり ---
	static constexpr float LANTERN_LIGHT_HEIGHT = 1.25f;
	static constexpr float LANTERN_LIGHT_RADIUS = 8.0f;

	// 明かりを付けるランタンの数。点光源は全部で 16 個までなので、手前の 4 つと、アーチの両わきの 2 つだけにする
	static constexpr size_t LIT_LANTERN_COUNT = 6;

	// --- ただよう光の粒 ---
	static constexpr float FIREFLY_INTERVAL_SEC = 0.12f;
};
