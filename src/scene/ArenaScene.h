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

// ゲームの舞台。夕方の、石畳の小さな中庭。
// 低い石の壁で囲まれていて、柱の上のかがり火がまわりを照らす。動かないものは全部ここが置く。
class ArenaScene
{
public:
	// modelDirectory は、Blender で作ったモデル（.sfm）の入っているフォルダ
	bool Initialize(ID3D11Device* device, const std::wstring& modelDirectory);

	// かがり火から舞い上がる火の粉を進める
	void Update(float deltaSec);

	// 動かないもの（床・壁・柱・かがり火）と、太陽・かがり火の光を world に足す。
	// 炎の板をカメラへ向けるので、カメラを決めた後に呼ぶこと
	void AddToWorld(RenderWorld& world, const Camera& camera, float timeSec) const;

	// 壁の内側の面を、ルールが決めている「動ける範囲」の端にぴったり合わせる
	static constexpr float HALF_WIDTH = Game::ARENA_HALF_WIDTH;
	static constexpr float HALF_DEPTH = Game::ARENA_HALF_DEPTH;

private:
	static constexpr int RUBBLE_KIND_COUNT = 3;

	struct Pillar
	{
		DirectX::XMFLOAT3 position;
		bool hasBrazier;
	};

	Mesh m_ground;
	Mesh m_floor;
	Mesh m_box;
	Mesh m_quad;

	// Blender で作ったモデル
	Mesh m_pillar;
	Mesh m_brazier;
	Mesh m_coals;
	Mesh m_wallCap;
	Mesh m_brokenColumn;
	Mesh m_rubble[RUBBLE_KIND_COUNT];

	// 壁の外に散らす飾り（崩れた石・倒れた柱）。ルールには関係しないので、動ける範囲の中には置かない
	struct Decoration
	{
		const Mesh* mesh;
		DirectX::XMFLOAT3 position;
		float yawRad;
		float scale;
	};
	std::vector<Decoration> m_decorations;
	std::vector<Pillar> m_pillars;
	ParticleSystem m_embers;
	Random m_random;

	// 次の火の粉を出すまでの時間をためておく
	float m_emberTimerSec = 0.0f;

	void AddWalls(RenderWorld& world) const;
	void AddPillars(RenderWorld& world, const Camera& camera, float timeSec) const;
	void AddDecorations(RenderWorld& world) const;
	void PlaceDecorations();

	static constexpr float GROUND_SIZE = 160.0f;
	static constexpr float WALL_HEIGHT = 1.1f;
	static constexpr float WALL_THICKNESS = 0.7f;
	static constexpr float PILLAR_HEIGHT = 2.6f;
	static constexpr float BRAZIER_LIGHT_RADIUS = 9.0f;
	static constexpr float FLOOR_TEXTURE_SCALE = 0.25f;
	static constexpr float EMBER_INTERVAL_SEC = 0.05f;
	static constexpr float WALL_TEXTURE_SCALE = 0.5f;

	// 柱は石を積んだ形がモデルに入っているので、模様の目地が目立たないよう細かくする
	static constexpr float PILLAR_TEXTURE_SCALE = 0.85f;
	static constexpr float WALL_CAP_LENGTH = 1.0f;

	// 器の底から、炎の根元（炭の上面）までの高さ
	static constexpr float FLAME_ROOT_HEIGHT = 0.36f;
	static constexpr uint32_t DECORATION_SEED = 7;
};
