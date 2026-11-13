#include "scene/ArenaScene.h"
#include <cmath>
#include "render/MeshFactory.h"

using namespace DirectX;

bool ArenaScene::Initialize(ID3D11Device* device)
{
	bool isCreated = true;
	isCreated &= MeshFactory::CreatePlane(device, m_ground, GROUND_SIZE, GROUND_SIZE);
	isCreated &= MeshFactory::CreatePlane(device, m_floor, (HALF_WIDTH + WALL_THICKNESS) * 2.0f, (HALF_DEPTH + WALL_THICKNESS) * 2.0f);
	isCreated &= MeshFactory::CreateBox(device, m_box, 1.0f, 1.0f, 1.0f);
	isCreated &= MeshFactory::CreateCylinder(device, m_pillar, PILLAR_RADIUS, PILLAR_HEIGHT, 32);
	isCreated &= MeshFactory::CreateCylinder(device, m_brazierBowl, BRAZIER_RADIUS, 0.3f, 32);
	isCreated &= MeshFactory::CreateSphere(device, m_ember, 0.34f, 24, 12);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);

	// 四隅と、長い辺の途中に柱を立てる。かがり火は1本おき
	const float edgeX = HALF_WIDTH + WALL_THICKNESS / 2.0f;
	const float edgeZ = HALF_DEPTH + WALL_THICKNESS / 2.0f;
	constexpr int LONG_SIDE_PILLAR_COUNT = 5;
	for (int i = 0; i < LONG_SIDE_PILLAR_COUNT; i++)
	{
		const float x = -edgeX + (edgeX * 2.0f) * static_cast<float>(i) / static_cast<float>(LONG_SIDE_PILLAR_COUNT - 1);
		const bool hasBrazier = (i % 2 == 0);
		m_pillars.push_back({ XMFLOAT3(x, 0.0f, edgeZ), hasBrazier });
		m_pillars.push_back({ XMFLOAT3(x, 0.0f, -edgeZ), hasBrazier });
	}
	return isCreated;
}

void ArenaScene::Update(float deltaSec)
{
	m_embers.Update(deltaSec);

	// 一定の間隔で、どれか1つのかがり火から火の粉を1つ出す
	m_emberTimerSec += deltaSec;
	while (m_emberTimerSec >= EMBER_INTERVAL_SEC && !m_pillars.empty())
	{
		m_emberTimerSec -= EMBER_INTERVAL_SEC;
		const Pillar& pillar = m_pillars[m_random.NextIndex(static_cast<uint32_t>(m_pillars.size()))];
		if (!pillar.hasBrazier)
		{
			continue;
		}

		// 熱で上へ昇りながら、風に流されて消える（重さを負にして、落ちる代わりに昇らせる）
		const XMFLOAT3 position(
			pillar.position.x + m_random.NextRange(-0.25f, 0.25f),
			PILLAR_HEIGHT + 0.5f,
			pillar.position.z + m_random.NextRange(-0.25f, 0.25f));
		const XMFLOAT3 velocity(m_random.NextRange(-0.5f, 0.9f), m_random.NextRange(1.2f, 2.6f), m_random.NextRange(-0.6f, 0.2f));
		m_embers.EmitOne(position, velocity, XMFLOAT3(7.0f, 2.4f, 0.4f), m_random.NextRange(0.9f, 1.8f), 0.07f, -0.12f);
	}
}

void ArenaScene::AddToWorld(RenderWorld& world, const Camera& camera, float timeSec) const
{
	// 太陽は低く、奥の左から差す。手前へ長い影が伸びて、ぬれた石畳が光る
	world.SetSun(XMFLOAT3(-0.50f, 0.36f, 0.62f), XMFLOAT3(11.5f, 7.4f, 4.2f));

	// 中庭の外まで続く地面。中庭の床より少し下げて、重なった面がちらつかないようにする
	Material groundMaterial;
	groundMaterial.kind = MaterialKind::Ground;
	groundMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	world.AddMesh(&m_ground, XMMatrixTranslation(0.0f, -0.05f, 0.0f), groundMaterial, false);

	Material floorMaterial;
	floorMaterial.kind = MaterialKind::StoneFloor;
	floorMaterial.textureScale = FLOOR_TEXTURE_SCALE;
	floorMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	world.AddMesh(&m_floor, XMMatrixIdentity(), floorMaterial, false);

	AddWalls(world);
	AddPillars(world, camera, timeSec);
	m_embers.AddToWorld(world, &m_quad, camera);
}

void ArenaScene::AddWalls(RenderWorld& world) const
{
	Material wallMaterial;
	wallMaterial.kind = MaterialKind::StoneWall;
	wallMaterial.textureScale = WALL_TEXTURE_SCALE;
	wallMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);

	// 内側の面が、動ける範囲の端とぴったり合うように、厚みの半分だけ外へずらして置く
	const float edgeX = HALF_WIDTH + WALL_THICKNESS / 2.0f;
	const float edgeZ = HALF_DEPTH + WALL_THICKNESS / 2.0f;
	const float longLength = (HALF_WIDTH + WALL_THICKNESS) * 2.0f;
	const float shortLength = HALF_DEPTH * 2.0f;
	const float centerY = WALL_HEIGHT / 2.0f;

	world.AddMesh(&m_box, XMMatrixScaling(longLength, WALL_HEIGHT, WALL_THICKNESS) * XMMatrixTranslation(0.0f, centerY, edgeZ), wallMaterial);
	world.AddMesh(&m_box, XMMatrixScaling(longLength, WALL_HEIGHT, WALL_THICKNESS) * XMMatrixTranslation(0.0f, centerY, -edgeZ), wallMaterial);
	world.AddMesh(&m_box, XMMatrixScaling(WALL_THICKNESS, WALL_HEIGHT, shortLength) * XMMatrixTranslation(-edgeX, centerY, 0.0f), wallMaterial);
	world.AddMesh(&m_box, XMMatrixScaling(WALL_THICKNESS, WALL_HEIGHT, shortLength) * XMMatrixTranslation(edgeX, centerY, 0.0f), wallMaterial);
}

void ArenaScene::AddPillars(RenderWorld& world, const Camera& camera, float timeSec) const
{
	Material pillarMaterial;
	pillarMaterial.kind = MaterialKind::StoneWall;
	pillarMaterial.textureScale = WALL_TEXTURE_SCALE;
	pillarMaterial.baseColor = XMFLOAT3(0.95f, 0.93f, 0.90f);

	Material bowlMaterial;
	bowlMaterial.baseColor = XMFLOAT3(0.30f, 0.22f, 0.14f);
	bowlMaterial.metallic = 1.0f;
	bowlMaterial.roughness = 0.45f;

	for (size_t i = 0; i < m_pillars.size(); i++)
	{
		const Pillar& pillar = m_pillars[i];
		world.AddMesh(&m_pillar, XMMatrixTranslation(pillar.position.x, PILLAR_HEIGHT / 2.0f, pillar.position.z), pillarMaterial);
		if (!pillar.hasBrazier)
		{
			continue;
		}

		const float bowlY = PILLAR_HEIGHT + 0.15f;
		world.AddMesh(&m_brazierBowl, XMMatrixTranslation(pillar.position.x, bowlY, pillar.position.z), bowlMaterial);

		// 火はゆらゆらと明るさが変わる。柱ごとに揺れ方をずらす
		const float phase = static_cast<float>(i) * 1.7f;
		const float flicker = 0.82f + 0.12f * std::sin(timeSec * 9.0f + phase) + 0.06f * std::sin(timeSec * 23.0f + phase * 2.3f);

		Material emberMaterial;
		emberMaterial.baseColor = XMFLOAT3(0.05f, 0.02f, 0.01f);
		emberMaterial.roughness = 1.0f;
		emberMaterial.emissive = XMFLOAT3(9.0f * flicker, 2.4f * flicker, 0.4f * flicker);
		const XMFLOAT3 firePosition(pillar.position.x, bowlY + 0.32f, pillar.position.z);

		// 器の中の赤く焼けた炭（平たくつぶした球）と、その上で揺れる炎（カメラを向く板）
		world.AddMesh(&m_ember, XMMatrixScaling(1.15f, 0.35f, 1.15f) * XMMatrixTranslation(firePosition.x, bowlY + 0.14f, firePosition.z), emberMaterial, false);
		constexpr float FLAME_WIDTH = 1.15f;
		constexpr float FLAME_HEIGHT = 1.7f;
		const XMFLOAT3 flameCenter(firePosition.x, bowlY + 0.10f + FLAME_HEIGHT / 2.0f, firePosition.z);
		world.AddGlow(&m_quad, camera.MakeBillboard(flameCenter, FLAME_WIDTH, FLAME_HEIGHT), XMFLOAT3(9.0f * flicker, 3.6f * flicker, 0.9f * flicker), MaterialKind::GlowFlame, 0.0f, phase);
		world.AddGlow(&m_quad, camera.MakeBillboard(flameCenter, 3.4f, 3.4f), XMFLOAT3(1.4f * flicker, 0.55f * flicker, 0.14f * flicker), MaterialKind::GlowSoft);
		world.AddPointLight(XMFLOAT3(firePosition.x, firePosition.y + 0.3f, firePosition.z), BRAZIER_LIGHT_RADIUS,
			XMFLOAT3(26.0f * flicker, 11.0f * flicker, 3.2f * flicker));
	}
}
