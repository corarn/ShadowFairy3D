#include "scene/ArenaScene.h"
#include <cmath>
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

bool ArenaScene::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= MeshFactory::CreatePlane(device, m_ground, GROUND_SIZE, GROUND_SIZE);
	isCreated &= MeshFactory::CreatePlane(device, m_floor, (HALF_WIDTH + WALL_THICKNESS) * 2.0f, (HALF_DEPTH + WALL_THICKNESS) * 2.0f);
	isCreated &= MeshFactory::CreateBox(device, m_box, 1.0f, 1.0f, 1.0f);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);

	isCreated &= ModelLoader::Load(device, modelDirectory + L"/pillar.sfm", m_pillar);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/brazier.sfm", m_brazier);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/brazier_coals.sfm", m_coals);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/wall_cap.sfm", m_wallCap);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/broken_column.sfm", m_brokenColumn);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rubble_a.sfm", m_rubble[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rubble_b.sfm", m_rubble[1]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rubble_c.sfm", m_rubble[2]);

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

	PlaceDecorations();
	return isCreated;
}

void ArenaScene::PlaceDecorations()
{
	// 壁の外側の帯（壁から 1～4.5m）に、でたらめな位置・向き・大きさで散らす。種を固定しているので毎回同じ配置になる
	constexpr int RUBBLE_COUNT = 34;
	constexpr float BAND_NEAR = 1.0f;
	constexpr float BAND_FAR = 4.5f;
	constexpr uint32_t SIDE_COUNT = 4;
	Random random(DECORATION_SEED);
	const float outerX = HALF_WIDTH + WALL_THICKNESS;
	const float outerZ = HALF_DEPTH + WALL_THICKNESS;

	for (int i = 0; i < RUBBLE_COUNT; i++)
	{
		// 4つの辺のどれかを選び、その辺に沿った位置と、壁からの距離を決める
		const uint32_t side = random.NextIndex(SIDE_COUNT);
		const float away = random.NextRange(BAND_NEAR, BAND_FAR);
		XMFLOAT3 position(0.0f, 0.0f, 0.0f);
		if (side < 2)
		{
			position.x = random.NextRange(-outerX - BAND_FAR, outerX + BAND_FAR);
			position.z = (side == 0) ? (outerZ + away) : (-outerZ - away);
		}
		else
		{
			position.x = (side == 2) ? (outerX + away) : (-outerX - away);
			position.z = random.NextRange(-outerZ, outerZ);
		}
		const Mesh* mesh = &m_rubble[random.NextIndex(RUBBLE_KIND_COUNT)];
		m_decorations.push_back({ mesh, position, random.NextRange(0.0f, XM_2PI), random.NextRange(0.7f, 1.5f) });
	}

	// 倒れた柱は目立つので、場所を決めて置く（奥の左・右の外・手前の右）
	m_decorations.push_back({ &m_brokenColumn, XMFLOAT3(-7.5f, 0.0f, outerZ + 2.4f), 0.5f, 1.0f });
	m_decorations.push_back({ &m_brokenColumn, XMFLOAT3(outerX + 2.8f, 0.0f, 2.0f), 1.9f, 1.0f });
	m_decorations.push_back({ &m_brokenColumn, XMFLOAT3(8.5f, 0.0f, -outerZ - 2.2f), -0.4f, 1.0f });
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
	AddDecorations(world);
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

	// 壁の上に笠石を 1m おきに並べる。1つおきに前後を逆にして、同じ欠け方が続いて見えないようにする
	Material capMaterial = wallMaterial;
	capMaterial.baseColor = XMFLOAT3(1.05f, 1.02f, 0.96f);
	const int longCount = static_cast<int>(longLength / WALL_CAP_LENGTH);
	for (int i = 0; i < longCount; i++)
	{
		const float x = (static_cast<float>(i) - static_cast<float>(longCount - 1) / 2.0f) * WALL_CAP_LENGTH;
		const XMMATRIX flip = XMMatrixRotationY((i % 2 == 0) ? 0.0f : XM_PI);
		world.AddMesh(&m_wallCap, flip * XMMatrixTranslation(x, WALL_HEIGHT, edgeZ), capMaterial);
		world.AddMesh(&m_wallCap, flip * XMMatrixTranslation(x, WALL_HEIGHT, -edgeZ), capMaterial);
	}
	const int shortCount = static_cast<int>(shortLength / WALL_CAP_LENGTH);
	for (int i = 0; i < shortCount; i++)
	{
		// 左右の壁は奥行きの向きに伸びているので、笠石を 90 度回して並べる
		const float z = (static_cast<float>(i) - static_cast<float>(shortCount - 1) / 2.0f) * WALL_CAP_LENGTH;
		const XMMATRIX turn = XMMatrixRotationY((i % 2 == 0) ? XM_PIDIV2 : -XM_PIDIV2);
		world.AddMesh(&m_wallCap, turn * XMMatrixTranslation(-edgeX, WALL_HEIGHT, z), capMaterial);
		world.AddMesh(&m_wallCap, turn * XMMatrixTranslation(edgeX, WALL_HEIGHT, z), capMaterial);
	}
}

void ArenaScene::AddPillars(RenderWorld& world, const Camera& camera, float timeSec) const
{
	Material pillarMaterial;
	pillarMaterial.kind = MaterialKind::StoneWall;
	pillarMaterial.textureScale = PILLAR_TEXTURE_SCALE;
	pillarMaterial.baseColor = XMFLOAT3(0.95f, 0.93f, 0.90f);

	Material bowlMaterial;
	bowlMaterial.baseColor = XMFLOAT3(0.30f, 0.22f, 0.14f);
	bowlMaterial.metallic = 1.0f;
	bowlMaterial.roughness = 0.45f;

	for (size_t i = 0; i < m_pillars.size(); i++)
	{
		// 柱も器も、原点が底にあるモデル。柱は地面に、器は柱のてっぺんに置く。
		// 柱ごとに向きを変えて、同じ欠け方が並んで見えないようにする
		const Pillar& pillar = m_pillars[i];
		world.AddMesh(&m_pillar, XMMatrixRotationY(static_cast<float>(i) * 1.3f) * XMMatrixTranslation(pillar.position.x, 0.0f, pillar.position.z), pillarMaterial);
		if (!pillar.hasBrazier)
		{
			continue;
		}
		const XMMATRIX onPillar = XMMatrixTranslation(pillar.position.x, PILLAR_HEIGHT, pillar.position.z);
		world.AddMesh(&m_brazier, onPillar, bowlMaterial);

		// 火はゆらゆらと明るさが変わる。柱ごとに揺れ方をずらす
		const float phase = static_cast<float>(i) * 1.7f;
		const float flicker = 0.82f + 0.12f * std::sin(timeSec * 9.0f + phase) + 0.06f * std::sin(timeSec * 23.0f + phase * 2.3f);

		// 赤く焼けた炭。光らせすぎると塊の形が白く飛んでしまうので、控えめにする
		Material coalMaterial;
		coalMaterial.baseColor = XMFLOAT3(0.03f, 0.02f, 0.015f);
		coalMaterial.roughness = 1.0f;
		coalMaterial.emissive = XMFLOAT3(3.4f * flicker, 0.75f * flicker, 0.08f * flicker);
		world.AddMesh(&m_coals, onPillar, coalMaterial, false);

		// 炭の上で揺れる炎（カメラを向く板）と、まわりのぼんやりした光
		constexpr float FLAME_WIDTH = 1.05f;
		constexpr float FLAME_HEIGHT = 1.6f;
		const XMFLOAT3 flameCenter(pillar.position.x, PILLAR_HEIGHT + FLAME_ROOT_HEIGHT + FLAME_HEIGHT / 2.0f, pillar.position.z);
		world.AddGlow(&m_quad, camera.MakeBillboard(flameCenter, FLAME_WIDTH, FLAME_HEIGHT), XMFLOAT3(9.0f * flicker, 3.6f * flicker, 0.9f * flicker), MaterialKind::GlowFlame, 0.0f, phase);
		world.AddGlow(&m_quad, camera.MakeBillboard(flameCenter, 3.4f, 3.4f), XMFLOAT3(1.4f * flicker, 0.55f * flicker, 0.14f * flicker), MaterialKind::GlowSoft);
		world.AddPointLight(XMFLOAT3(pillar.position.x, PILLAR_HEIGHT + 0.9f, pillar.position.z), BRAZIER_LIGHT_RADIUS,
			XMFLOAT3(26.0f * flicker, 11.0f * flicker, 3.2f * flicker));
	}
}

void ArenaScene::AddDecorations(RenderWorld& world) const
{
	Material stoneMaterial;
	stoneMaterial.kind = MaterialKind::StoneWall;
	stoneMaterial.textureScale = WALL_TEXTURE_SCALE;
	stoneMaterial.baseColor = XMFLOAT3(0.90f, 0.88f, 0.84f);

	for (const Decoration& decoration : m_decorations)
	{
		world.AddMesh(decoration.mesh, XMMatrixScaling(decoration.scale, decoration.scale, decoration.scale)
			* XMMatrixRotationY(decoration.yawRad)
			* XMMatrixTranslation(decoration.position.x, decoration.position.y, decoration.position.z), stoneMaterial);
	}
}
