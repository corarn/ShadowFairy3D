#include "scene/LobbyScene.h"
#include <cmath>
#include "game/Lobby.h"
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

namespace
{
	// 月は奥の高い所にある。月明かりの色と床の色は、戦う舞台（ArenaScene）とそろえる。
	// （前は紫の月明かり・紫の床で、控室から戦いへ移ると、別のゲームのように色が変わった。控室らしさは、ポータルの紫と飾りで出す）
	const XMFLOAT3 MOON_DIRECTION(-0.22f, 0.62f, 0.75f);
	const XMFLOAT3 MOON_COLOR(3.4f, 3.4f, 4.3f);

	// 石畳と、まわりの地面に掛ける色（戦う舞台と同じ、月明かりの下の少し青い灰色）
	const XMFLOAT3 FLOOR_TINT(0.66f, 0.68f, 0.84f);
	const XMFLOAT3 GROUND_TINT(0.32f, 0.32f, 0.44f);

	// 光の色（明るさ込み）
	const XMFLOAT3 LANTERN_COLOR(9.0f, 4.8f, 1.7f);
	const XMFLOAT3 PORTAL_COLOR(2.6f, 1.0f, 5.5f);
	const XMFLOAT3 CRYSTAL_COLOR(2.2f, 1.3f, 4.6f);
	const XMFLOAT3 MUSHROOM_COLOR(1.0f, 1.6f, 3.6f);
	const XMFLOAT3 ORB_COLOR(2.6f, 1.6f, 5.0f);
	// 床の魔法陣は、戦う舞台の紋章と同じ銀青（前の紫 0.50, 0.36, 0.95 は、床全体を紫に見せていた）
	const XMFLOAT3 CIRCLE_COLOR(0.40f, 0.46f, 0.70f);
	const XMFLOAT3 GOLD_COLOR(1.00f, 0.72f, 0.28f);
	const XMFLOAT3 GOLD_GLOW(0.16f, 0.10f, 0.02f);

	// 家具を置く場所
	const XMFLOAT3 FOUNTAIN_POSITION(-5.6f, 0.0f, 7.4f);
	const XMFLOAT3 BOOKSHELF_POSITION(-10.1f, 0.0f, 2.6f);
	const XMFLOAT3 TABLE_POSITION(-9.9f, 0.0f, -0.8f);
	const float TABLE_TOP_HEIGHT = 0.93f;

	// 机の上の、光る玉の中心の高さ（台の底から）と半径。make_lobby.py の天球儀の台に合わせてある
	const float ORB_CENTER_HEIGHT = 0.55f;
	const float ORB_RADIUS = 0.2f;

	// 水晶を、台座のくぼみの底に立てる高さ
	const float CRYSTAL_BASE_HEIGHT = 0.6f;
}

bool LobbyScene::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	// 床と地面は必ず要る。小物のモデルは、見つからなければその小物を置かないだけにする（Mesh が空のままなら、描かれない）
	bool isCreated = true;
	isCreated &= MeshFactory::CreatePlane(device, m_floor, FLOOR_HALF_WIDTH * 2.0f, FLOOR_BACK_Z - FLOOR_FRONT_Z);
	isCreated &= MeshFactory::CreatePlane(device, m_ground, GROUND_SIZE, GROUND_SIZE);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);
	isCreated &= MeshFactory::CreateSphere(device, m_sphere, 1.0f, 32, 16);

	ModelLoader::Load(device, modelDirectory + L"/lobby_arch.sfm", m_arch);
	ModelLoader::Load(device, modelDirectory + L"/lobby_lantern.sfm", m_lantern);
	ModelLoader::Load(device, modelDirectory + L"/lobby_lantern_glow.sfm", m_lanternGlow);
	ModelLoader::Load(device, modelDirectory + L"/lobby_fountain.sfm", m_fountain);
	ModelLoader::Load(device, modelDirectory + L"/lobby_crystal.sfm", m_crystal);
	ModelLoader::Load(device, modelDirectory + L"/lobby_bookshelf.sfm", m_bookshelf);
	ModelLoader::Load(device, modelDirectory + L"/lobby_bottles_glow.sfm", m_bottlesGlow);
	ModelLoader::Load(device, modelDirectory + L"/lobby_table.sfm", m_table);
	ModelLoader::Load(device, modelDirectory + L"/lobby_orb_stand.sfm", m_orbStand);
	ModelLoader::Load(device, modelDirectory + L"/lobby_cushions.sfm", m_cushions);
	ModelLoader::Load(device, modelDirectory + L"/lobby_mushroom.sfm", m_mushroom);
	ModelLoader::Load(device, modelDirectory + L"/lobby_mushroom_glow.sfm", m_mushroomGlow);
	ModelLoader::Load(device, modelDirectory + L"/lobby_banner.sfm", m_banner);
	ModelLoader::Load(device, modelDirectory + L"/lobby_chest.sfm", m_chest);
	ModelLoader::Load(device, modelDirectory + L"/lobby_weapon_rack.sfm", m_weaponRack);
	ModelLoader::Load(device, modelDirectory + L"/lobby_balustrade.sfm", m_balustrade);
	ModelLoader::Load(device, modelDirectory + L"/lobby_tree.sfm", m_tree);
	ModelLoader::Load(device, modelDirectory + L"/lobby_wisteria.sfm", m_wisteria);
	ModelLoader::Load(device, modelDirectory + L"/lobby_cat_statue.sfm", m_catStatue);

	PlaceProps();
	return isCreated;
}

// 小物を並べる。どのモデルも「正面 = +Z」で作ってあるので、部屋の内側を向くように回す。
// 向き（yaw）：0 = 奥（+Z）向き、π = 手前向き、π/2 = 右（+X）向き、-π/2 = 左向き
void LobbyScene::PlaceProps()
{
	const float faceFront = XM_PI;
	const float faceRight = XM_PIDIV2;
	const float faceLeft = -XM_PIDIV2;

	// 奥：ポータルのアーチ、その両わきの旗、左に水晶の台座
	m_props.push_back({ &m_arch, XMFLOAT3(0.0f, 0.0f, ARCH_Z), faceFront, 1.0f });
	m_props.push_back({ &m_banner, XMFLOAT3(-3.6f, 0.0f, 7.9f), faceFront, 1.0f });
	m_props.push_back({ &m_banner, XMFLOAT3(3.6f, 0.0f, 7.9f), faceFront, 1.0f });
	m_props.push_back({ &m_fountain, FOUNTAIN_POSITION, 0.0f, 1.0f });

	// 左の壁ぎわ：本棚、机、クッションの山
	m_props.push_back({ &m_bookshelf, BOOKSHELF_POSITION, faceRight, 1.0f });
	m_props.push_back({ &m_table, TABLE_POSITION, faceRight, 1.0f });
	m_props.push_back({ &m_cushions, XMFLOAT3(-9.3f, 0.0f, -4.6f), 0.9f, 1.0f });

	// 右の壁ぎわ：武器立て、宝箱、旗
	m_props.push_back({ &m_weaponRack, XMFLOAT3(10.1f, 0.0f, 2.4f), faceLeft, 1.0f });
	m_props.push_back({ &m_chest, XMFLOAT3(9.8f, 0.0f, -0.4f), faceLeft, 1.0f });
	m_props.push_back({ &m_banner, XMFLOAT3(10.3f, 0.0f, 5.4f), faceLeft, 1.0f });
	m_props.push_back({ &m_fountain, XMFLOAT3(6.0f, 0.0f, 7.6f), 0.0f, 0.55f });

	// 奥の左右の角に、大きな木
	m_props.push_back({ &m_tree, XMFLOAT3(-11.6f, 0.0f, 9.2f), 0.6f, 1.0f });
	m_props.push_back({ &m_tree, XMFLOAT3(11.6f, 0.0f, 9.0f), -2.2f, 1.0f });

	// 手すり。1区切りが長さ 2m。手前は、真ん中（入口）を空けて並べる。左右は、家具の後ろに並べる
	constexpr float SEGMENT_LENGTH = 2.0f;
	constexpr float FRONT_RAIL_Z = -6.6f;
	constexpr float SIDE_RAIL_X = 10.8f;
	for (float x = 3.0f; x <= 9.0f; x += SEGMENT_LENGTH)
	{
		m_props.push_back({ &m_balustrade, XMFLOAT3(x, 0.0f, FRONT_RAIL_Z), 0.0f, 1.0f });
		m_props.push_back({ &m_balustrade, XMFLOAT3(-x, 0.0f, FRONT_RAIL_Z), 0.0f, 1.0f });
	}
	for (float z = -5.4f; z <= 6.6f; z += SEGMENT_LENGTH)
	{
		m_props.push_back({ &m_balustrade, XMFLOAT3(SIDE_RAIL_X, 0.0f, z), faceRight, 1.0f });
		m_props.push_back({ &m_balustrade, XMFLOAT3(-SIDE_RAIL_X, 0.0f, z), faceRight, 1.0f });
	}

	// 金の小物：机の上の天球儀の台と、猫の像。水晶の台座のわきにも、猫の像を1つ
	m_goldProps.push_back({ &m_orbStand, XMFLOAT3(TABLE_POSITION.x, TABLE_TOP_HEIGHT, TABLE_POSITION.z + 0.55f), faceRight, 1.0f });
	m_goldProps.push_back({ &m_catStatue, XMFLOAT3(TABLE_POSITION.x, TABLE_TOP_HEIGHT, TABLE_POSITION.z - 0.65f), faceRight + 0.3f, 0.7f });
	m_goldProps.push_back({ &m_catStatue, XMFLOAT3(-7.6f, 0.0f, 7.6f), faceFront + 0.4f, 1.0f });

	// ランタン。先頭の LIT_LANTERN_COUNT 個にだけ明かりを付ける（手前の入口の両わき・手前の角・アーチの両わき）
	m_lanterns.push_back({ &m_lantern, XMFLOAT3(-1.7f, 0.0f, FRONT_RAIL_Z), faceFront, 1.0f });
	m_lanterns.push_back({ &m_lantern, XMFLOAT3(1.7f, 0.0f, FRONT_RAIL_Z), faceFront, 1.0f });
	m_lanterns.push_back({ &m_lantern, XMFLOAT3(-10.4f, 0.0f, FRONT_RAIL_Z), faceFront, 1.0f });
	m_lanterns.push_back({ &m_lantern, XMFLOAT3(10.4f, 0.0f, FRONT_RAIL_Z), faceFront, 1.0f });
	m_lanterns.push_back({ &m_lantern, XMFLOAT3(-2.9f, 0.0f, 6.2f), faceFront, 1.0f });
	m_lanterns.push_back({ &m_lantern, XMFLOAT3(2.9f, 0.0f, 6.2f), faceFront, 1.0f });
	m_lanterns.push_back({ &m_lantern, XMFLOAT3(-10.2f, 0.0f, 5.0f), faceRight, 1.0f });
	m_lanterns.push_back({ &m_lantern, XMFLOAT3(10.2f, 0.0f, -3.2f), faceLeft, 1.0f });

	// 光るキノコ。先頭の2つにだけ明かりを付ける（右の壁ぎわと、左の手前）。残りは手すりの外に、大きく
	m_mushrooms.push_back({ &m_mushroom, XMFLOAT3(9.5f, 0.0f, -5.0f), 0.4f, 1.5f });
	m_mushrooms.push_back({ &m_mushroom, XMFLOAT3(-9.0f, 0.0f, 6.4f), 2.0f, 1.3f });
	m_mushrooms.push_back({ &m_mushroom, XMFLOAT3(-12.4f, 0.0f, -8.2f), 1.1f, 2.4f });
	m_mushrooms.push_back({ &m_mushroom, XMFLOAT3(12.6f, 0.0f, -8.0f), -0.7f, 2.2f });
	m_mushrooms.push_back({ &m_mushroom, XMFLOAT3(-12.8f, 0.0f, 3.0f), 0.2f, 1.8f });

	// 藤の花。木の枝から下がっている体で、奥の左右と、左右の壁ぎわの頭上につり下げる
	Random random(31);
	const XMFLOAT3 clusters[] =
	{
		XMFLOAT3(-10.2f, 4.6f, 7.6f), XMFLOAT3(-8.6f, 4.9f, 8.4f), XMFLOAT3(-11.2f, 4.3f, 5.6f), XMFLOAT3(-9.4f, 5.2f, 6.2f),
		XMFLOAT3(-7.0f, 5.3f, 8.8f), XMFLOAT3(-11.4f, 4.8f, 3.2f), XMFLOAT3(-10.6f, 5.0f, 0.4f),
		XMFLOAT3(10.2f, 4.6f, 7.6f), XMFLOAT3(8.6f, 4.9f, 8.4f), XMFLOAT3(11.2f, 4.3f, 5.6f), XMFLOAT3(9.4f, 5.2f, 6.2f),
		XMFLOAT3(7.0f, 5.3f, 8.8f), XMFLOAT3(11.4f, 4.8f, 3.2f), XMFLOAT3(10.8f, 5.0f, 0.2f),
	};
	for (const XMFLOAT3& cluster : clusters)
	{
		// 1か所に、長さの違う房を3本ずつ
		for (int i = 0; i < 3; i++)
		{
			const XMFLOAT3 position(cluster.x + random.NextRange(-0.5f, 0.5f), cluster.y + random.NextRange(-0.4f, 0.4f), cluster.z + random.NextRange(-0.5f, 0.5f));
			m_wisterias.push_back({ position, random.NextRange(0.9f, 1.5f), random.NextRange(0.0f, XM_2PI) });
		}
	}

	// 床の肉球のあと。入口からポータルへ、ゆるく曲がりながら続く足あと
	m_pawPrints =
	{
		{ -0.5f, -5.4f, 0.10f }, { 0.4f, -4.5f, 0.25f }, { -0.2f, -3.5f, 0.05f }, { 2.6f, -2.0f, 0.9f }, { 3.6f, -1.1f, 0.7f },
		{ 4.9f, 0.8f, -0.3f }, { 4.4f, 2.0f, -0.6f }, { -4.6f, 1.6f, 0.4f }, { -5.2f, 2.8f, 0.2f }, { -3.8f, -3.2f, -1.0f },
		{ -5.0f, -2.6f, -0.8f }, { 1.6f, 4.6f, -0.4f }, { -1.5f, 4.9f, 0.3f },
	};
}

void LobbyScene::Update(float deltaSec)
{
	m_fireflies.Update(deltaSec);

	// 光の粒を、部屋のあちこちから、ゆっくり昇らせる（重さを負にして、落ちる代わりに昇らせる）
	m_fireflyTimerSec += deltaSec;
	while (m_fireflyTimerSec >= FIREFLY_INTERVAL_SEC)
	{
		m_fireflyTimerSec -= FIREFLY_INTERVAL_SEC;
		const XMFLOAT3 position(m_random.NextRange(-FLOOR_HALF_WIDTH, FLOOR_HALF_WIDTH), m_random.NextRange(0.2f, 1.6f), m_random.NextRange(FLOOR_FRONT_Z, FLOOR_BACK_Z));
		const XMFLOAT3 velocity(m_random.NextRange(-0.25f, 0.25f), m_random.NextRange(0.1f, 0.35f), m_random.NextRange(-0.25f, 0.25f));

		// 3回に1回は水色、あとは薄紫
		const bool isBlue = (m_random.NextIndex(3) == 0);
		const XMFLOAT3 color = isBlue ? XMFLOAT3(1.2f, 2.6f, 4.0f) : XMFLOAT3(2.6f, 1.5f, 4.2f);
		m_fireflies.EmitOne(position, velocity, color, m_random.NextRange(2.5f, 4.5f), 0.07f, -0.02f);
	}
}

void LobbyScene::AddToWorld(RenderWorld& world, const Camera& camera, float timeSec, float portalProgress) const
{
	world.SetNight(true);
	world.SetSun(MOON_DIRECTION, MOON_COLOR);

	AddFloor(world);
	AddProps(world, timeSec);
	AddLights(world, camera, timeSec);
	AddPortal(world, camera, timeSec, portalProgress);
	m_fireflies.AddToWorld(world);
}

void LobbyScene::AddFloor(RenderWorld& world) const
{
	// まわりの地面。石畳より少し下げて、重なった面がちらつかないようにする
	Material groundMaterial;
	groundMaterial.kind = MaterialKind::Ground;
	groundMaterial.baseColor = GROUND_TINT;
	world.AddMesh(&m_ground, XMMatrixTranslation(0.0f, -0.05f, 0.0f), groundMaterial, false);

	Material floorMaterial;
	floorMaterial.kind = MaterialKind::StoneFloor;
	floorMaterial.textureScale = FLOOR_TEXTURE_SCALE;
	floorMaterial.baseColor = FLOOR_TINT;
	world.AddMesh(&m_floor, XMMatrixTranslation(0.0f, 0.0f, (FLOOR_FRONT_Z + FLOOR_BACK_Z) / 2.0f), floorMaterial, false);

	// 真ん中の魔法陣と、肉球のあと
	world.AddGlow(&m_quad, XMMatrixScaling(CIRCLE_DIAMETER, 1.0f, CIRCLE_DIAMETER) * XMMatrixTranslation(0.0f, DECAL_HEIGHT, 0.0f),
		CIRCLE_COLOR, MaterialKind::GlowCircle);
	for (const PawPrint& paw : m_pawPrints)
	{
		world.AddGlow(&m_quad, XMMatrixScaling(PAW_SIZE, 1.0f, PAW_SIZE) * XMMatrixRotationY(paw.yawRad) * XMMatrixTranslation(paw.x, DECAL_HEIGHT, paw.z),
			Scale(CIRCLE_COLOR, 0.80f), MaterialKind::GlowPaw);
	}
}

void LobbyScene::AddProps(RenderWorld& world, float timeSec) const
{
	// 石・木・布。色はモデルの頂点の色に入っているので、材質の色は白のままにする
	Material plain;
	plain.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	plain.roughness = 0.82f;
	for (const Prop& prop : m_props)
	{
		world.AddMesh(prop.mesh, MakeMatrix(prop), plain);
	}

	Material gold;
	gold.baseColor = GOLD_COLOR;
	gold.metallic = 1.0f;
	gold.roughness = 0.32f;
	gold.emissive = GOLD_GLOW;
	for (const Prop& prop : m_goldProps)
	{
		world.AddMesh(prop.mesh, MakeMatrix(prop), gold);
	}

	// 光る部分は、頂点の色がそのまま光の色になる（材質には白い光を入れる）
	Material lanternGlow;
	lanternGlow.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	lanternGlow.emissive = XMFLOAT3(5.0f, 5.0f, 5.0f);
	for (const Prop& lantern : m_lanterns)
	{
		world.AddMesh(lantern.mesh, MakeMatrix(lantern), plain);
		world.AddMesh(&m_lanternGlow, MakeMatrix(lantern), lanternGlow, false);
	}

	// キノコのかさは、ゆっくり明るくなったり暗くなったりする
	Material softGlow;
	softGlow.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	softGlow.roughness = 0.4f;
	float phase = 0.0f;
	for (const Prop& mushroom : m_mushrooms)
	{
		phase += 1.3f;
		const float pulse = 2.2f + 0.6f * std::sin(timeSec * 1.4f + phase);
		softGlow.emissive = XMFLOAT3(pulse, pulse, pulse);
		world.AddMesh(mushroom.mesh, MakeMatrix(mushroom), plain);
		world.AddMesh(&m_mushroomGlow, MakeMatrix(mushroom), softGlow, false);
	}

	// 水晶（大きい台座と、小さい台座の上）・本棚の薬びん・机の上の玉
	softGlow.emissive = XMFLOAT3(2.6f, 2.6f, 2.6f);
	softGlow.roughness = 0.15f;
	world.AddMesh(&m_crystal, XMMatrixTranslation(FOUNTAIN_POSITION.x, CRYSTAL_BASE_HEIGHT, FOUNTAIN_POSITION.z), softGlow);
	world.AddMesh(&m_crystal, XMMatrixScaling(0.55f, 0.55f, 0.55f) * XMMatrixRotationY(1.2f) * XMMatrixTranslation(6.0f, CRYSTAL_BASE_HEIGHT * 0.55f, 7.6f), softGlow);
	world.AddMesh(&m_bottlesGlow, XMMatrixRotationY(XM_PIDIV2) * XMMatrixTranslation(BOOKSHELF_POSITION.x, BOOKSHELF_POSITION.y, BOOKSHELF_POSITION.z), softGlow, false);

	Material orb;
	orb.baseColor = XMFLOAT3(0.2f, 0.1f, 0.4f);
	orb.roughness = 0.1f;
	orb.emissive = Scale(ORB_COLOR, 0.9f + 0.2f * std::sin(timeSec * 2.0f));
	world.AddMesh(&m_sphere, XMMatrixScaling(ORB_RADIUS, ORB_RADIUS, ORB_RADIUS)
		* XMMatrixTranslation(TABLE_POSITION.x, TABLE_TOP_HEIGHT + ORB_CENTER_HEIGHT, TABLE_POSITION.z + 0.55f), orb, false);

	// 藤の花。つり下げた点を中心に、風でゆっくりゆれる
	Material flower;
	flower.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	flower.roughness = 0.7f;
	flower.emissive = XMFLOAT3(0.22f, 0.22f, 0.22f);
	for (const Wisteria& wisteria : m_wisterias)
	{
		const float sway = std::sin(timeSec * 0.9f + wisteria.swayPhase) * 0.07f;
		world.AddMesh(&m_wisteria, XMMatrixScaling(wisteria.scale, wisteria.scale, wisteria.scale)
			* XMMatrixRotationZ(sway) * XMMatrixRotationY(wisteria.swayPhase)
			* XMMatrixTranslation(wisteria.position.x, wisteria.position.y, wisteria.position.z), flower, false);
	}
}

void LobbyScene::AddLights(RenderWorld& world, const Camera& camera, float timeSec) const
{
	// ランタン。ろうそくの火のように、明るさをほんの少しゆらす
	for (size_t i = 0; i < m_lanterns.size(); i++)
	{
		const XMFLOAT3 position(m_lanterns[i].position.x, LANTERN_LIGHT_HEIGHT, m_lanterns[i].position.z);
		const float flicker = 0.92f + 0.08f * std::sin(timeSec * 9.0f + static_cast<float>(i) * 2.3f);
		world.AddGlow(&m_quad, camera.MakeBillboard(position, 1.5f, 1.5f), Scale(LANTERN_COLOR, 0.07f * flicker), MaterialKind::GlowSoft);
		if (i < LIT_LANTERN_COUNT)
		{
			world.AddPointLight(position, LANTERN_LIGHT_RADIUS, Scale(LANTERN_COLOR, flicker));
		}
	}

	// 水晶・机の上の玉・本棚の薬びん
	const XMFLOAT3 crystalLight(FOUNTAIN_POSITION.x, 1.6f, FOUNTAIN_POSITION.z - 0.4f);
	world.AddGlow(&m_quad, camera.MakeBillboard(crystalLight, 4.0f, 4.0f), Scale(CRYSTAL_COLOR, 0.10f), MaterialKind::GlowSoft);
	world.AddPointLight(crystalLight, 7.5f, CRYSTAL_COLOR);
	world.AddPointLight(XMFLOAT3(TABLE_POSITION.x + 0.6f, TABLE_TOP_HEIGHT + ORB_CENTER_HEIGHT, TABLE_POSITION.z + 0.55f), 5.0f, Scale(ORB_COLOR, 0.8f));
	world.AddPointLight(XMFLOAT3(BOOKSHELF_POSITION.x + 1.0f, 1.6f, BOOKSHELF_POSITION.z), 4.5f, Scale(ORB_COLOR, 0.5f));

	// キノコ（先頭の2つだけ）
	constexpr size_t LIT_MUSHROOM_COUNT = 2;
	for (size_t i = 0; i < m_mushrooms.size() && i < LIT_MUSHROOM_COUNT; i++)
	{
		world.AddPointLight(XMFLOAT3(m_mushrooms[i].position.x, 0.9f, m_mushrooms[i].position.z), 4.5f, MUSHROOM_COLOR);
	}
}

void LobbyScene::AddPortal(RenderWorld& world, const Camera& camera, float timeSec, float portalProgress) const
{
	// アーチの中に、うずを描いた板を縦に立てる。板の X を左右、Z を上に向ける。
	// 部屋の内側（-Z）から見えるように、板の表（Y）を -Z へ向ける
	const XMFLOAT3 center(0.0f, PORTAL_HEIGHT / 2.0f, ARCH_Z);
	XMMATRIX swirl;
	swirl.r[0] = XMVectorSet(-PORTAL_WIDTH, 0.0f, 0.0f, 0.0f);
	swirl.r[1] = XMVectorSet(0.0f, 0.0f, -1.0f, 0.0f);
	swirl.r[2] = XMVectorSet(0.0f, PORTAL_HEIGHT, 0.0f, 0.0f);
	swirl.r[3] = XMVectorSet(center.x, center.y, center.z, 1.0f);
	world.AddGlow(&m_quad, swirl, Scale(PORTAL_COLOR, 0.55f), MaterialKind::GlowPortal, portalProgress);

	// ポータルからあふれる光。2体がそろって出発が近づくほど、強くなる
	const float strength = 1.0f + 1.6f * portalProgress;
	world.AddGlow(&m_quad, camera.MakeBillboard(center, 6.0f, 6.0f), Scale(PORTAL_COLOR, 0.07f * strength), MaterialKind::GlowSoft);
	world.AddPointLight(XMFLOAT3(center.x, 1.8f, ARCH_Z - 1.2f), 9.0f, Scale(PORTAL_COLOR, 0.9f * strength));

	// ポータルの前の、2体が入る円。出発までの進み具合のぶんだけ、内側が埋まる
	const float diameter = Lobby::PORTAL_RADIUS * 2.0f;
	const float pulse = 0.85f + 0.15f * std::sin(timeSec * 3.0f);
	world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(Lobby::PORTAL_X, DECAL_HEIGHT + 0.01f, Lobby::PORTAL_Z),
		Scale(PORTAL_COLOR, (0.30f + 0.30f * portalProgress) * pulse), MaterialKind::GlowAoe, portalProgress);
}

XMMATRIX LobbyScene::MakeMatrix(const Prop& prop)
{
	return XMMatrixScaling(prop.scale, prop.scale, prop.scale) * XMMatrixRotationY(prop.yawRad)
		* XMMatrixTranslation(prop.position.x, prop.position.y, prop.position.z);
}

XMFLOAT3 LobbyScene::Scale(const XMFLOAT3& color, float scale)
{
	return XMFLOAT3(color.x * scale, color.y * scale, color.z * scale);
}
