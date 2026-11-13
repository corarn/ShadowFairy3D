#pragma once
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
	bool Initialize(ID3D11Device* device);

	// かがり火から舞い上がる火の粉を進める
	void Update(float deltaSec);

	// 動かないもの（床・壁・柱・かがり火）と、太陽・かがり火の光を world に足す。
	// 炎の板をカメラへ向けるので、カメラを決めた後に呼ぶこと
	void AddToWorld(RenderWorld& world, const Camera& camera, float timeSec) const;

	// 壁の内側の面を、ルールが決めている「動ける範囲」の端にぴったり合わせる
	static constexpr float HALF_WIDTH = Game::ARENA_HALF_WIDTH;
	static constexpr float HALF_DEPTH = Game::ARENA_HALF_DEPTH;

private:
	struct Pillar
	{
		DirectX::XMFLOAT3 position;
		bool hasBrazier;
	};

	Mesh m_ground;
	Mesh m_floor;
	Mesh m_box;
	Mesh m_pillar;
	Mesh m_brazierBowl;
	Mesh m_ember;
	Mesh m_quad;
	std::vector<Pillar> m_pillars;
	ParticleSystem m_embers;
	Random m_random;

	// 次の火の粉を出すまでの時間をためておく
	float m_emberTimerSec = 0.0f;

	void AddWalls(RenderWorld& world) const;
	void AddPillars(RenderWorld& world, const Camera& camera, float timeSec) const;

	static constexpr float GROUND_SIZE = 160.0f;
	static constexpr float WALL_HEIGHT = 1.1f;
	static constexpr float WALL_THICKNESS = 0.7f;
	static constexpr float PILLAR_RADIUS = 0.55f;
	static constexpr float PILLAR_HEIGHT = 2.6f;
	static constexpr float BRAZIER_RADIUS = 0.5f;
	static constexpr float BRAZIER_LIGHT_RADIUS = 9.0f;
	static constexpr float FLOOR_TEXTURE_SCALE = 0.25f;
	static constexpr float EMBER_INTERVAL_SEC = 0.05f;
	static constexpr float WALL_TEXTURE_SCALE = 0.5f;
};
