#include "scene/ArenaScene.h"
#include <cmath>
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

namespace
{
	// 月は高い所から、広場ぜんたいを青白く照らす。影が短いので、敵や予告の形が影に埋もれない
	const XMFLOAT3 MOON_DIRECTION(-0.38f, 0.66f, 0.64f);
	const XMFLOAT3 MOON_COLOR(3.2f, 3.2f, 4.9f);

	// 石畳に掛ける色（模様は前の中庭と同じものを、月明かりの青紫に寄せて使う）
	const XMFLOAT3 FLOOR_TINT(0.60f, 0.62f, 0.88f);

	// 光の色（明るさ込み）
	const XMFLOAT3 LANTERN_COLOR(10.0f, 5.2f, 1.8f);
	const XMFLOAT3 CRYSTAL_COLOR(2.6f, 1.4f, 5.4f);
	const XMFLOAT3 EMBLEM_COLOR(0.42f, 0.46f, 0.85f);
	const XMFLOAT3 WATERFALL_COLOR(0.45f, 0.95f, 1.70f);
	const XMFLOAT3 MIST_COLOR(0.20f, 0.50f, 1.00f);
	const XMFLOAT3 SKY_MOON_COLOR(1.9f, 1.8f, 1.5f);

	// 谷の向こうの城と、空の月。タイトル画面のカメラ（手前 = -Z の側を向く）から見える向きに置く
	const XMFLOAT3 CASTLE_POSITION(-16.0f, -12.0f, -118.0f);
	const XMFLOAT3 SKY_MOON_POSITION(46.0f, 44.0f, -210.0f);
	const float SKY_MOON_SIZE = 46.0f;
}

bool ArenaScene::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= MeshFactory::CreatePlane(device, m_floor, (HALF_WIDTH + FLOOR_MARGIN) * 2.0f, (HALF_DEPTH + FLOOR_MARGIN) * 2.0f);
	isCreated &= MeshFactory::CreatePlane(device, m_water, WATER_SIZE, WATER_SIZE);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);

	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_plaza_cliff.sfm", m_plazaCliff);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_island_a.sfm", m_islands[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_island_b.sfm", m_islands[1]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_island_c.sfm", m_islands[2]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_pine.sfm", m_pine);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_tower.sfm", m_tower);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_archway.sfm", m_archway);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_bridge.sfm", m_bridge);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_castle.sfm", m_castle);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_castle_glow.sfm", m_castleGlow);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage_moon.sfm", m_moonStatue);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_balustrade.sfm", m_balustrade);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_lantern.sfm", m_lantern);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_lantern_glow.sfm", m_lanternGlow);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_crystal.sfm", m_crystal);

	PlaceProps();
	return isCreated;
}

// 浮き島を1つ置く。上に松を生やし、広場の側の崖から滝を落とす。
// radius は島の上の面のおおよその半径（松を生やす範囲と、滝を落とす場所を決めるのに使う）
void ArenaScene::AddIsland(int kind, float x, float y, float z, float yawRad, float radius, int pineCount, Random& random)
{
	m_props.push_back({ &m_islands[kind], XMFLOAT3(x, y, z), yawRad, 1.0f });

	for (int i = 0; i < pineCount; i++)
	{
		// ふちから落ちないよう、真ん中寄りに生やす
		const float angle = random.NextRange(0.0f, XM_2PI);
		const float distance = radius * random.NextRange(0.1f, 0.62f);
		m_props.push_back({ &m_pine, XMFLOAT3(x + std::cos(angle) * distance, y, z + std::sin(angle) * distance),
			random.NextRange(0.0f, XM_2PI), random.NextRange(0.75f, 1.35f) });
	}

	// 広場（原点）の側の崖に、滝を1本。滝の板は、広場のほうを向ける
	const float toCenterLength = std::sqrt(x * x + z * z);
	const float directionX = -x / toCenterLength;
	const float directionZ = -z / toCenterLength;
	const float edge = radius * 0.92f;
	m_waterfalls.push_back({ XMFLOAT3(x + directionX * edge, y - 0.5f, z + directionZ * edge), std::atan2(directionX, directionZ),
		random.NextRange(1.6f, 2.6f), y - WATER_HEIGHT });
}

void ArenaScene::PlaceProps()
{
	Random random(PROP_SEED);

	// 広場の下の崖
	m_props.push_back({ &m_plazaCliff, XMFLOAT3(0.0f, 0.0f, 0.0f), 0.0f, 1.0f });

	// まわりの浮き島。広場を囲むように、高さを少しずつ変えて置く（種類 0 = 大、1 = 小、2 = 細長い）
	AddIsland(2, -9.0f, -0.9f, 18.6f, 0.10f, 4.2f, 4, random);
	AddIsland(0, 9.5f, 0.7f, 19.4f, 0.80f, 5.0f, 3, random);
	AddIsland(1, 21.5f, -1.6f, 15.0f, 2.10f, 3.2f, 2, random);
	AddIsland(2, 8.0f, -0.7f, -18.6f, 3.30f, 4.2f, 4, random);
	AddIsland(0, -10.5f, 0.9f, -19.6f, 4.00f, 5.0f, 4, random);
	AddIsland(1, -21.5f, -1.8f, -14.6f, 5.20f, 3.2f, 2, random);
	AddIsland(1, -24.0f, 1.4f, 12.0f, 0.60f, 3.2f, 2, random);
	AddIsland(1, 24.5f, 1.2f, -11.8f, 1.50f, 3.2f, 2, random);

	// 左右の島は、石の橋で広場とつながっている（橋の歩く面と、島の上の面の高さをそろえる）
	AddIsland(0, -27.5f, 0.0f, 2.5f, 1.30f, 5.0f, 3, random);
	AddIsland(0, 27.5f, 0.0f, -2.5f, -1.20f, 5.0f, 3, random);
	m_props.push_back({ &m_bridge, XMFLOAT3(-19.4f, 0.0f, 2.5f), 0.0f, 1.0f });
	m_props.push_back({ &m_bridge, XMFLOAT3(19.4f, 0.0f, -2.5f), 0.0f, 1.0f });

	// 遠くの島。谷の広がりを見せる
	AddIsland(2, -34.0f, -3.0f, -30.0f, 0.70f, 4.2f, 5, random);
	AddIsland(0, 30.0f, -2.4f, -34.0f, 2.40f, 5.0f, 4, random);
	AddIsland(2, 36.0f, -2.0f, 26.0f, 1.90f, 4.2f, 5, random);
	AddIsland(0, -33.0f, -3.5f, 30.0f, 3.10f, 5.0f, 4, random);

	// 奥と手前の細長い島に、アーチの並んだ崩れた壁。大きな島に、三日月の像と水晶
	m_props.push_back({ &m_archway, XMFLOAT3(-9.0f, -0.9f, 19.4f), 0.10f, 1.0f });
	m_props.push_back({ &m_archway, XMFLOAT3(8.0f, -0.7f, -19.4f), 3.30f, 1.0f });
	m_props.push_back({ &m_moonStatue, XMFLOAT3(9.5f, 0.7f, 18.2f), XM_PI, 1.0f });
	m_props.push_back({ &m_moonStatue, XMFLOAT3(-10.5f, 0.9f, -18.6f), 0.0f, 1.0f });
	m_crystals.push_back({ XMFLOAT3(9.5f, 0.7f, 16.6f), 0.9f, false });
	m_crystals.push_back({ XMFLOAT3(-10.5f, 0.9f, -17.0f), 0.9f, false });

	// 広場の四隅に、崩れかけた塔。てっぺんの上に、水晶が浮かんでいる。対角の2つだけ、まわりを照らす
	const float cornerX = HALF_WIDTH + 0.55f;
	const float cornerZ = HALF_DEPTH + 0.55f;
	constexpr float TOWER_TOP = 4.0f;
	int cornerIndex = 0;
	for (float signX = -1.0f; signX <= 1.0f; signX += 2.0f)
	{
		for (float signZ = -1.0f; signZ <= 1.0f; signZ += 2.0f)
		{
			m_props.push_back({ &m_tower, XMFLOAT3(signX * cornerX, 0.0f, signZ * cornerZ), static_cast<float>(cornerIndex) * XM_PIDIV2, 1.0f });
			m_crystals.push_back({ XMFLOAT3(signX * cornerX, TOWER_TOP, signZ * cornerZ), 0.55f, signX * signZ > 0.0f });
			cornerIndex++;
		}
	}

	// 橋のたもとと、浮き島の上にも水晶
	m_crystals.push_back({ XMFLOAT3(-27.5f, 0.0f, 4.6f), 1.5f, false });
	m_crystals.push_back({ XMFLOAT3(27.5f, 0.0f, -4.6f), 1.5f, false });
	m_crystals.push_back({ XMFLOAT3(21.5f, -1.6f, 15.0f), 1.2f, false });
	m_crystals.push_back({ XMFLOAT3(-21.5f, -1.8f, -14.6f), 1.2f, false });

	// ランタン：手すりのすぐ外に、間を空けて並べる。長い辺の4つだけ、まわりを照らす
	const float railZ = HALF_DEPTH + RAILING_THICKNESS / 2.0f;
	const float railX = HALF_WIDTH + RAILING_THICKNESS / 2.0f;
	constexpr float LANTERN_OFFSET = 0.35f;
	for (float signZ = -1.0f; signZ <= 1.0f; signZ += 2.0f)
	{
		const float yaw = (signZ > 0.0f) ? XM_PI : 0.0f;
		m_lanterns.push_back({ XMFLOAT3(-6.5f, 0.0f, signZ * (railZ + LANTERN_OFFSET)), yaw, true });
		m_lanterns.push_back({ XMFLOAT3(6.5f, 0.0f, signZ * (railZ + LANTERN_OFFSET)), yaw, true });
		m_lanterns.push_back({ XMFLOAT3(0.0f, 0.0f, signZ * (railZ + LANTERN_OFFSET)), yaw, false });
	}
	m_lanterns.push_back({ XMFLOAT3(-(railX + LANTERN_OFFSET), 0.0f, 0.0f), XM_PIDIV2, false });
	m_lanterns.push_back({ XMFLOAT3(railX + LANTERN_OFFSET, 0.0f, 0.0f), -XM_PIDIV2, false });

	// 橋の先の島の入口にも
	for (float signX = -1.0f; signX <= 1.0f; signX += 2.0f)
	{
		const float bridgeZ = (signX < 0.0f) ? 2.5f : -2.5f;
		m_lanterns.push_back({ XMFLOAT3(signX * 23.8f, 0.0f, bridgeZ + 1.8f), 0.0f, false });
		m_lanterns.push_back({ XMFLOAT3(signX * 23.8f, 0.0f, bridgeZ - 1.8f), 0.0f, false });
	}

	// 広場の崖からも、滝を4本
	constexpr float PLAZA_FALL_TOP = -0.6f;
	const float fallHeight = PLAZA_FALL_TOP - WATER_HEIGHT;
	m_waterfalls.push_back({ XMFLOAT3(-6.0f, PLAZA_FALL_TOP, 12.2f), 0.0f, 3.0f, fallHeight });
	m_waterfalls.push_back({ XMFLOAT3(5.0f, PLAZA_FALL_TOP, -12.2f), XM_PI, 3.0f, fallHeight });
	m_waterfalls.push_back({ XMFLOAT3(17.6f, PLAZA_FALL_TOP, 5.0f), XM_PIDIV2, 2.6f, fallHeight });
	m_waterfalls.push_back({ XMFLOAT3(-17.6f, PLAZA_FALL_TOP, -5.0f), -XM_PIDIV2, 2.6f, fallHeight });
}

void ArenaScene::Update(float deltaSec)
{
	m_motes.Update(deltaSec);

	// 光の粒を、ゆっくり昇らせる（重さを負にして、落ちる代わりに昇らせる）。
	// 半分は水晶のまわりから（紫）、残りは広場とまわりの島のあちこちから（青白い・水色）
	m_moteTimerSec += deltaSec;
	while (m_moteTimerSec >= MOTE_INTERVAL_SEC)
	{
		m_moteTimerSec -= MOTE_INTERVAL_SEC;
		if (m_random.NextIndex(2) == 0 && !m_crystals.empty())
		{
			const Crystal& crystal = m_crystals[m_random.NextIndex(static_cast<uint32_t>(m_crystals.size()))];
			const XMFLOAT3 position(crystal.position.x + m_random.NextRange(-0.9f, 0.9f), crystal.position.y + m_random.NextRange(0.1f, 1.6f),
				crystal.position.z + m_random.NextRange(-0.9f, 0.9f));
			const XMFLOAT3 velocity(m_random.NextRange(-0.15f, 0.15f), m_random.NextRange(0.25f, 0.7f), m_random.NextRange(-0.15f, 0.15f));
			m_motes.EmitOne(position, velocity, XMFLOAT3(3.4f, 1.8f, 6.0f), m_random.NextRange(1.6f, 3.2f), 0.08f, -0.03f);
			continue;
		}

		constexpr float SPREAD_X = 30.0f;
		constexpr float SPREAD_Z = 22.0f;
		const XMFLOAT3 position(m_random.NextRange(-SPREAD_X, SPREAD_X), m_random.NextRange(0.2f, 2.4f), m_random.NextRange(-SPREAD_Z, SPREAD_Z));
		const XMFLOAT3 velocity(m_random.NextRange(-0.3f, 0.3f), m_random.NextRange(0.05f, 0.3f), m_random.NextRange(-0.3f, 0.3f));
		const bool isBlue = (m_random.NextIndex(3) == 0);
		const XMFLOAT3 color = isBlue ? XMFLOAT3(1.0f, 2.6f, 4.2f) : XMFLOAT3(2.2f, 2.2f, 4.0f);
		m_motes.EmitOne(position, velocity, color, m_random.NextRange(3.0f, 5.5f), 0.07f, -0.015f);
	}
}

void ArenaScene::AddToWorld(RenderWorld& world, const Camera& camera, float timeSec) const
{
	world.SetNight(true);
	world.SetSun(MOON_DIRECTION, MOON_COLOR);

	AddGround(world, timeSec);

	// 岩・石の建物・松。色はモデルの頂点の色に入っているので、材質の色は白のままにする
	Material plain;
	plain.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	plain.roughness = 0.86f;
	for (const Prop& prop : m_props)
	{
		world.AddMesh(prop.mesh, XMMatrixScaling(prop.scale, prop.scale, prop.scale) * XMMatrixRotationY(prop.yawRad)
			* XMMatrixTranslation(prop.position.x, prop.position.y, prop.position.z), plain);
	}

	AddRailings(world);
	AddLights(world, camera, timeSec);
	AddWaterfalls(world, timeSec);
	AddBackdrop(world, camera);
	m_motes.AddToWorld(world);
}

void ArenaScene::AddGround(RenderWorld& world, float timeSec) const
{
	// 谷底の水面。つるつるで暗く、夜空を映す。ほんのり青く光らせて、深さを感じさせる
	Material water;
	water.baseColor = XMFLOAT3(0.010f, 0.022f, 0.050f);
	water.roughness = 0.07f;
	water.emissive = XMFLOAT3(0.010f, 0.035f, 0.070f);
	world.AddMesh(&m_water, XMMatrixTranslation(0.0f, WATER_HEIGHT, 0.0f), water, false);

	// 石畳。崖の上の面より、ほんの少し上に敷く（重なった面がちらつかないように）
	Material floorMaterial;
	floorMaterial.kind = MaterialKind::StoneFloor;
	floorMaterial.textureScale = FLOOR_TEXTURE_SCALE;
	floorMaterial.baseColor = FLOOR_TINT;
	world.AddMesh(&m_floor, XMMatrixIdentity(), floorMaterial, false);

	// 真ん中の、月の紋章（三日月と、8方向の光）。敵の予告（赤）と見まちがえないよう、青白く、うすく光らせる
	const float pulse = 0.9f + 0.1f * std::sin(timeSec * 1.2f);
	world.AddGlow(&m_quad, XMMatrixScaling(EMBLEM_DIAMETER, 1.0f, EMBLEM_DIAMETER) * XMMatrixTranslation(0.0f, DECAL_HEIGHT, 0.0f),
		Scale(EMBLEM_COLOR, 0.42f * pulse), MaterialKind::GlowCircle, 1.0f);
}

void ArenaScene::AddRailings(RenderWorld& world) const
{
	Material stone;
	stone.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	stone.roughness = 0.82f;

	// 長い辺：1区切り 2m を、すき間なく並べる（幅 26m ÷ 2m = 13 個）
	const float railZ = HALF_DEPTH + RAILING_THICKNESS / 2.0f;
	const int longCount = static_cast<int>(HALF_WIDTH * 2.0f / RAILING_LENGTH);
	for (int i = 0; i < longCount; i++)
	{
		const float x = -HALF_WIDTH + RAILING_LENGTH * (static_cast<float>(i) + 0.5f);
		world.AddMesh(&m_balustrade, XMMatrixTranslation(x, 0.0f, railZ), stone);
		world.AddMesh(&m_balustrade, XMMatrixTranslation(x, 0.0f, -railZ), stone);
	}

	// 短い辺：奥行き 15m は 2m で割り切れないので、8 個に分けて、1つを少しだけ縮めて並べる
	constexpr int SHORT_COUNT = 8;
	const float railX = HALF_WIDTH + RAILING_THICKNESS / 2.0f;
	const float shortLength = HALF_DEPTH * 2.0f / static_cast<float>(SHORT_COUNT);
	const XMMATRIX shrinkAndTurn = XMMatrixScaling(shortLength / RAILING_LENGTH, 1.0f, 1.0f) * XMMatrixRotationY(XM_PIDIV2);
	for (int i = 0; i < SHORT_COUNT; i++)
	{
		const float z = -HALF_DEPTH + shortLength * (static_cast<float>(i) + 0.5f);
		world.AddMesh(&m_balustrade, shrinkAndTurn * XMMatrixTranslation(railX, 0.0f, z), stone);
		world.AddMesh(&m_balustrade, shrinkAndTurn * XMMatrixTranslation(-railX, 0.0f, z), stone);
	}
}

void ArenaScene::AddLights(RenderWorld& world, const Camera& camera, float timeSec) const
{
	Material iron;
	iron.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	iron.roughness = 0.7f;

	// 光る部分は、頂点の色がそのまま光の色になる（材質には白い光を入れる）
	Material lanternGlow;
	lanternGlow.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	lanternGlow.emissive = XMFLOAT3(5.0f, 5.0f, 5.0f);

	for (size_t i = 0; i < m_lanterns.size(); i++)
	{
		const Lantern& lantern = m_lanterns[i];
		const XMMATRIX matrix = XMMatrixRotationY(lantern.yawRad) * XMMatrixTranslation(lantern.position.x, lantern.position.y, lantern.position.z);
		world.AddMesh(&m_lantern, matrix, iron);
		world.AddMesh(&m_lanternGlow, matrix, lanternGlow, false);

		// ろうそくの火のように、明るさをほんの少しゆらす
		const float flicker = 0.92f + 0.08f * std::sin(timeSec * 9.0f + static_cast<float>(i) * 2.3f);
		const XMFLOAT3 lightPosition(lantern.position.x, lantern.position.y + LANTERN_LIGHT_HEIGHT, lantern.position.z);
		world.AddGlow(&m_quad, camera.MakeBillboard(lightPosition, 1.6f, 1.6f), Scale(LANTERN_COLOR, 0.07f * flicker), MaterialKind::GlowSoft);
		if (lantern.hasLight)
		{
			world.AddPointLight(lightPosition, LANTERN_LIGHT_RADIUS, Scale(LANTERN_COLOR, flicker));
		}
	}

	// 水晶。ゆっくり上下に浮き沈みしながら回り、明るさも脈打つ
	Material crystalMaterial;
	crystalMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	crystalMaterial.roughness = 0.15f;
	for (size_t i = 0; i < m_crystals.size(); i++)
	{
		const Crystal& crystal = m_crystals[i];
		const float phase = static_cast<float>(i) * 1.9f;
		const float pulse = 0.85f + 0.15f * std::sin(timeSec * 1.8f + phase);
		const float bob = std::sin(timeSec * 1.1f + phase) * 0.10f;
		crystalMaterial.emissive = XMFLOAT3(2.8f * pulse, 2.8f * pulse, 2.8f * pulse);
		world.AddMesh(&m_crystal, XMMatrixScaling(crystal.scale, crystal.scale, crystal.scale) * XMMatrixRotationY(timeSec * 0.3f + phase)
			* XMMatrixTranslation(crystal.position.x, crystal.position.y + bob, crystal.position.z), crystalMaterial);

		const XMFLOAT3 center(crystal.position.x, crystal.position.y + crystal.scale * 0.9f, crystal.position.z);
		const float glowSize = 4.5f * crystal.scale;
		world.AddGlow(&m_quad, camera.MakeBillboard(center, glowSize, glowSize), Scale(CRYSTAL_COLOR, 0.10f * pulse), MaterialKind::GlowSoft);
		if (crystal.hasLight)
		{
			world.AddPointLight(center, CRYSTAL_LIGHT_RADIUS, Scale(CRYSTAL_COLOR, 1.5f * pulse));
		}
	}
}

void ArenaScene::AddWaterfalls(RenderWorld& world, float timeSec) const
{
	// 谷底の水面の上に、青いもやを何枚か寝かせる（滝つぼから上がる水けむり。谷が青く光って見える）
	const float mistHeight = WATER_HEIGHT + 1.5f;
	constexpr float MIST_SIZE = 70.0f;
	for (float x = -40.0f; x <= 40.0f; x += 40.0f)
	{
		for (float z = -32.0f; z <= 32.0f; z += 32.0f)
		{
			world.AddGlow(&m_quad, XMMatrixScaling(MIST_SIZE, 1.0f, MIST_SIZE) * XMMatrixTranslation(x, mistHeight, z),
				Scale(MIST_COLOR, 0.16f), MaterialKind::GlowSoft);
		}
	}

	for (size_t i = 0; i < m_waterfalls.size(); i++)
	{
		const Waterfall& fall = m_waterfalls[i];

		// 板を縦に立てる。板の X を左右、Z を上に向けて、落ち始める所が板の上のふちに来るように下げる。
		// それから yawRad の向き（滝が見える側）へ回す
		const XMMATRIX stand(
			XMVectorSet(fall.width, 0.0f, 0.0f, 0.0f),
			XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f),
			XMVectorSet(0.0f, fall.height, 0.0f, 0.0f),
			XMVectorSet(0.0f, -fall.height / 2.0f, 0.0f, 1.0f));
		const XMMATRIX matrix = stand * XMMatrixRotationY(fall.yawRad) * XMMatrixTranslation(fall.position.x, fall.position.y, fall.position.z);

		// effectParam には高さを入れる（水のすじの細かさを、滝の長さに関係なくそろえるため）
		world.AddGlow(&m_quad, matrix, Scale(WATERFALL_COLOR, 0.50f), MaterialKind::GlowWaterfall, fall.height, static_cast<float>(i) * 1.37f);

		// 滝つぼの水けむり
		const float pulse = 0.85f + 0.15f * std::sin(timeSec * 2.0f + static_cast<float>(i));
		world.AddGlow(&m_quad, XMMatrixScaling(11.0f, 1.0f, 11.0f) * XMMatrixTranslation(fall.position.x, WATER_HEIGHT + 2.5f, fall.position.z),
			Scale(WATERFALL_COLOR, 0.28f * pulse), MaterialKind::GlowSoft);
	}
}

void ArenaScene::AddBackdrop(RenderWorld& world, const Camera& camera) const
{
	// 谷の向こうの城。正面（明かりの見える側 = モデルの +Z）を広場へ向ける。窓と月の紋章だけ光らせる
	Material castleMaterial;
	castleMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	castleMaterial.roughness = 0.9f;
	const XMMATRIX castleMatrix = XMMatrixTranslation(CASTLE_POSITION.x, CASTLE_POSITION.y, CASTLE_POSITION.z);
	world.AddMesh(&m_castle, castleMatrix, castleMaterial, false);

	Material windowMaterial;
	windowMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	windowMaterial.emissive = XMFLOAT3(4.0f, 4.0f, 4.0f);
	world.AddMesh(&m_castleGlow, castleMatrix, windowMaterial, false);

	// 空の月。遊ぶときのカメラは見下ろしているので映らないが、タイトル画面で城の上に見える。
	// 床を照らす月明かりの向き（高い所から）とは別に、見せるための月を低い空に置いてある
	world.AddGlow(&m_quad, camera.MakeBillboard(SKY_MOON_POSITION, SKY_MOON_SIZE, SKY_MOON_SIZE), SKY_MOON_COLOR, MaterialKind::GlowMoon);
}

XMFLOAT3 ArenaScene::Scale(const XMFLOAT3& color, float scale)
{
	return XMFLOAT3(color.x * scale, color.y * scale, color.z * scale);
}
