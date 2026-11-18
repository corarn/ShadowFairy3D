#include "scene/ArenaScene.h"
#include <cmath>
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

namespace
{
	// 月は高い所から、広場ぜんたいを青白く照らす。影が短いので、敵や予告の形が影に埋もれない
	// （高さ 0.66 では影が短く、月がどちらから差しているかが絵から読めなかった。少し低くして、手すり・柱の影を長くする）
	const XMFLOAT3 MOON_DIRECTION(-0.42f, 0.55f, 0.72f);
	// （月の光・床の色・仕上げの「影を青緑へ」が 3 重に青を足して、床が青紫一色になっていた。月の青みを少し抜く）
	// （床を 0.8 倍に暗くしたぶん、月の光を少し強くして、光の当たる面と影の差を広げた。3.4, 3.4, 4.3 から）
	const XMFLOAT3 MOON_COLOR(3.9f, 3.85f, 4.6f);

	// 石畳に掛ける色（月明かりの下の、少し青い灰色。0.62, 0.67, 0.86 は青すぎ、0.70, 0.70, 0.80 は灰色すぎて夜の広場らしさが消えた）
	// （0.66, 0.68, 0.84 では、床が猫・敵と同じくらい明るく、画面の 6 割が同じ明るさで埋まっていた。0.8 倍にして、主役との明暗の差を広げた）
	// （手前が暗く見えたので 0.9 倍に戻すことも試したが、床ぜんたいが明るくなるぶん、ちらつき（--flicker）の数字が増えた。
	//   0.8 倍のままにして、手前の明るさは、Mesh.hlsl の「真ん中を明るく・ふちを暗くする傾き」で取り戻した）
	const XMFLOAT3 FLOOR_TINT(0.53f, 0.545f, 0.67f);

	// 光の色（明るさ込み）
	const XMFLOAT3 LANTERN_COLOR(10.0f, 5.2f, 1.8f);
	const XMFLOAT3 CRYSTAL_COLOR(2.6f, 1.4f, 5.4f);
	const XMFLOAT3 WATERFALL_COLOR(0.45f, 0.95f, 1.70f);
	const XMFLOAT3 MIST_COLOR(0.20f, 0.50f, 1.00f);
	const XMFLOAT3 VEIL_COLOR(1.5f, 1.1f, 3.4f);
	const XMFLOAT3 SKY_MOON_COLOR(1.9f, 1.8f, 1.5f);

	// 手すりの外の物（花・水晶・ランタン・光の幕）が、自分で光る強さに掛ける数。
	// （1.0 では、背景の桃色・紫の光が、遊ぶ範囲と同じくらい目を引いていた。色は変えず、強さだけ落として、目線を真ん中へ集める）
	constexpr float OUTSIDE_GLOW_SCALE = 0.6f;

	// 地面に落ちる明かりの色。ランタンは暖かい色、水晶は紫
	const XMFLOAT3 WARM_POOL_COLOR(0.50f, 0.27f, 0.09f);
	const XMFLOAT3 PURPLE_POOL_COLOR(0.26f, 0.13f, 0.52f);

	// 谷の向こうの城と、空の月。タイトル画面のカメラ（手前 = -Z の側を向く）から見える向きに置く
	const XMFLOAT3 CASTLE_POSITION(-16.0f, -12.0f, -118.0f);
	const XMFLOAT3 SKY_MOON_POSITION(46.0f, 44.0f, -210.0f);
	const float SKY_MOON_SIZE = 46.0f;

	// 中心から見た向き（角度）と距離から、点を出す。角度は +X が 0 で、+Z（奥）のほうへ増える
	XMFLOAT3 Polar(float angleRad, float distance, float height)
	{
		return XMFLOAT3(std::cos(angleRad) * distance, height, std::sin(angleRad) * distance);
	}

	// その向きに置いた物の正面（モデルの +Z）を、広場の中心へ向ける回転角。
	// 横長のモデル（左右が X）は、これで円のふちに沿う向きになる
	float FaceCenter(float angleRad)
	{
		return std::atan2(-std::cos(angleRad), -std::sin(angleRad));
	}

	// 正面を、広場の外へ向ける回転角
	float FaceOutward(float angleRad)
	{
		return std::atan2(std::cos(angleRad), std::sin(angleRad));
	}
}

bool ArenaScene::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;

	// 床は四角い板で作り、円の外はシェーダーが切り落とす
	isCreated &= MeshFactory::CreatePlane(device, m_floor, FLOOR_RADIUS * 2.0f, FLOOR_RADIUS * 2.0f);
	isCreated &= MeshFactory::CreatePlane(device, m_water, WATER_SIZE, WATER_SIZE);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);

	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/ground/stage_plaza.gmdl", m_plaza);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/ground/stage_garden.gmdl", m_garden);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/ground/stage_island_a.gmdl", m_islands[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/ground/stage_island_b.gmdl", m_islands[1]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/ground/stage_island_c.gmdl", m_islands[2]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/plant/stage_pine.gmdl", m_pine);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_tower.gmdl", m_tower);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_archway.gmdl", m_archway);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/ground/stage_bridge.gmdl", m_bridge);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/ground/stage_stairs.gmdl", m_stairs);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_gatepost.gmdl", m_gatepost);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_gatepost_glow.gmdl", m_gatepostGlow);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/crystal/stage_pedestal.gmdl", m_pedestal);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/plant/stage_flowers.gmdl", m_flowers);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/plant/stage_flowers_glow.gmdl", m_flowersGlow);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_gazebo.gmdl", m_gazebo);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_gazebo_glow.gmdl", m_gazeboGlow);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_castle.gmdl", m_castle);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_castle_glow.gmdl", m_castleGlow);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_moon.gmdl", m_moonStatue);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/plant/stage_pine_tall.gmdl", m_pineTall);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_ruin.gmdl", m_ruin);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/building/stage_rubble.gmdl", m_rubble);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/crystal/stage_crystal_big.gmdl", m_crystalBig);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/stage/crystal/stage_crystal_base.gmdl", m_crystalBase);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_balustrade.sfm", m_balustrade);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_lantern.sfm", m_lantern);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_lantern_glow.sfm", m_lanternGlow);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_crystal.sfm", m_crystal);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/lobby_banner.sfm", m_banner);

	// ただよう光の粒は、広場より低い庭や島からも出す。地面（高さ 0）で跳ね返らせない
	m_motes.SetHasGround(false);

	PlaceProps();
	return isCreated;
}

void ArenaScene::AddProp(const Mesh* mesh, const XMFLOAT3& position, float yawRad, float scale, float glow)
{
	m_props.push_back({ mesh, position, yawRad, scale, glow });
}

MaterialKind ArenaScene::GetPropKind(const Mesh* mesh) const
{
	// 岩：広場の下の崖・庭・浮き島・大きな水晶の根元の岩
	if (mesh == &m_plaza || mesh == &m_garden || mesh == &m_islands[0] || mesh == &m_islands[1] || mesh == &m_islands[2]
		|| mesh == &m_crystalBase)
	{
		return MaterialKind::Rock;
	}

	// 葉：松（2種類）と、花の株
	if (mesh == &m_pine || mesh == &m_pineTall || mesh == &m_flowers)
	{
		return MaterialKind::Foliage;
	}

	// 積んだ石：塔・アーチ・橋・石段・門の柱・水晶の台・あずまや・三日月の像・遺跡・がれき
	if (mesh == &m_tower || mesh == &m_archway || mesh == &m_bridge || mesh == &m_stairs || mesh == &m_gatepost
		|| mesh == &m_pedestal || mesh == &m_gazebo || mesh == &m_moonStatue || mesh == &m_ruin || mesh == &m_rubble)
	{
		return MaterialKind::Masonry;
	}
	return MaterialKind::Plain;
}

// 花の株を1つ置く（葉と茎のモデルに、光る花びらのモデルを重ねる）
void ArenaScene::AddFlowers(const XMFLOAT3& position, Random& random)
{
	const float yawRad = random.NextRange(0.0f, XM_2PI);
	const float scale = random.NextRange(0.8f, 1.25f);
	AddProp(&m_flowers, position, yawRad, scale);
	AddProp(&m_flowersGlow, position, yawRad, scale, FLOWER_GLOW);
}

// 松を1本置く。3本に1本くらいを、細くて背の高い松にする（同じ形が並ぶと、作り物っぽく見えるため）
void ArenaScene::AddPine(const XMFLOAT3& position, float minScale, float maxScale, Random& random)
{
	const bool isTall = random.NextFloat() < TALL_PINE_RATIO;
	const float yawRad = random.NextRange(0.0f, XM_2PI);
	const float scale = random.NextRange(minScale, maxScale);
	AddProp(isTall ? &m_pineTall : &m_pine, position, yawRad, isTall ? scale * TALL_PINE_SCALE : scale);
}

// 大きな水晶の群れを1つ置く。根元の岩はふつうの置く物、水晶は AddLights で光らせて描く。
// 点光源は使わず、まわりのぼんやりした光と、足元の紫の明かりで、光って見せる
void ArenaScene::AddBigCrystal(const XMFLOAT3& position, float yawRad, float scale)
{
	AddProp(&m_crystalBase, position, yawRad, scale);
	m_bigCrystals.push_back({ position, yawRad, scale });
	m_halos.push_back({ XMFLOAT3(position.x, position.y + BIG_CRYSTAL_HEIGHT * 0.55f * scale, position.z), 7.0f * scale, Scale(CRYSTAL_COLOR, 0.07f) });
	m_pools.push_back({ XMFLOAT3(position.x, position.y + POOL_HEIGHT + 0.2f, position.z), 4.2f * scale, PURPLE_POOL_COLOR });
}

// 橋の手すりの壁の上と、石段の両わきの壁の上に、ランタンを並べる（お手本の「灯りの列が道を示す」に寄せる）。
// 点光源は使わない（地面の暖かい明かりと、ぼんやりした光だけ）
void ArenaScene::PlacePathLanterns()
{
	// 橋：手すりの壁（中心から ±1.08・高さ 0.54）の上に、左右で互い違いに2つずつ
	constexpr float BRIDGE_CENTER = 17.6f;
	constexpr float BRIDGE_WALL_SIDE = 1.08f;
	constexpr float BRIDGE_WALL_TOP = 0.54f;
	const float bridgeAlong[] = { -1.4f, 1.4f };
	for (float side = -1.0f; side <= 1.0f; side += 2.0f)
	{
		for (int i = 0; i < 2; i++)
		{
			const float wallSide = (i == 0) ? BRIDGE_WALL_SIDE : -BRIDGE_WALL_SIDE;
			const XMFLOAT3 position(side * (BRIDGE_CENTER + bridgeAlong[i]), BRIDGE_WALL_TOP, wallSide);
			m_lanterns.push_back({ position, (side > 0.0f) ? -XM_PIDIV2 : XM_PIDIV2, false, PATH_LANTERN_SCALE });
			m_pools.push_back({ XMFLOAT3(position.x, POOL_HEIGHT + 0.05f, wallSide * 0.5f), 1.8f, Scale(WARM_POOL_COLOR, 0.8f) });
		}
	}

	// 石段：両わきの壁の、半分ほど下りた所（壁の上の面の高さ -0.4）
	constexpr float STAIR_WALL_SIDE = 1.75f;
	constexpr float STAIR_MIDDLE = 14.75f;
	constexpr float STAIR_WALL_TOP = -0.4f;
	for (float side = -1.0f; side <= 1.0f; side += 2.0f)
	{
		for (float x = -1.0f; x <= 1.0f; x += 2.0f)
		{
			const XMFLOAT3 position(x * STAIR_WALL_SIDE, STAIR_WALL_TOP, side * STAIR_MIDDLE);
			m_lanterns.push_back({ position, (side > 0.0f) ? XM_PI : 0.0f, false, PATH_LANTERN_SCALE });
		}
		m_pools.push_back({ XMFLOAT3(0.0f, -1.0f + POOL_HEIGHT, side * STAIR_MIDDLE), 2.6f, Scale(WARM_POOL_COLOR, 0.8f) });
	}
}

// 浮き島を1つ置く。上に松を生やし、広場の側の崖から滝を落とす。
// radius は島の上の面のおおよその半径（松を生やす範囲と、滝を落とす場所を決めるのに使う）
void ArenaScene::AddIsland(int kind, float x, float y, float z, float yawRad, float radius, int pineCount, Random& random)
{
	AddProp(&m_islands[kind], XMFLOAT3(x, y, z), yawRad);

	for (int i = 0; i < pineCount; i++)
	{
		// ふちから落ちないよう、真ん中寄りに生やす
		const float angle = random.NextRange(0.0f, XM_2PI);
		const float distance = radius * random.NextRange(0.1f, 0.62f);
		AddPine(XMFLOAT3(x + std::cos(angle) * distance, y, z + std::sin(angle) * distance), 0.75f, 1.35f, random);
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
	AddProp(&m_plaza, XMFLOAT3(0.0f, 0.0f, 0.0f), 0.0f);

	PlaceRim(random);

	// 斜めの4方向に、一段低い庭
	for (int i = 0; i < GATE_COUNT; i++)
	{
		PlaceGarden(XM_PIDIV4 + XM_PIDIV2 * static_cast<float>(i), i, random);
	}

	// 東西の門の先は、石の橋と島。南北の門の先は、石段と島（奥はあずまや、手前は三日月の像）。
	// タイトル画面は手前（-Z）の側を映す。あずまやは大きくて、谷の向こうの城を隠してしまうので、奥に置く
	PlaceBridgeIsland(1.0f, random);
	PlaceBridgeIsland(-1.0f, random);
	PlaceStairTerrace(1.0f, true, random);
	PlaceStairTerrace(-1.0f, false, random);

	PlaceFarIslands(random);
	PlacePathLanterns();

	// 広場の崖から、滝を 8 本（門と庭の間の、崖が見えている所から）。
	// 崖はでこぼこしているので、岩に埋もれないよう、いちばん出っぱった所より外から落とす
	constexpr int PLAZA_FALL_COUNT = 8;
	constexpr float PLAZA_FALL_DISTANCE = 15.3f;
	constexpr float PLAZA_FALL_TOP = -1.2f;
	constexpr float PLAZA_FALL_ANGLE_RAD = 0.30f;
	for (int i = 0; i < PLAZA_FALL_COUNT; i++)
	{
		// 門（90 度ごと）の、左右 約 17 度の所
		const float gateAngle = XM_PIDIV2 * static_cast<float>(i / 2);
		const float angle = gateAngle + ((i % 2 == 0) ? PLAZA_FALL_ANGLE_RAD : -PLAZA_FALL_ANGLE_RAD);
		m_waterfalls.push_back({ Polar(angle, PLAZA_FALL_DISTANCE, PLAZA_FALL_TOP), FaceOutward(angle),
			random.NextRange(2.2f, 3.0f), PLAZA_FALL_TOP - WATER_HEIGHT });
	}
}

// 広場のふち：門・手すり・ランタン・花・小さな水晶
void ArenaScene::PlaceRim(Random& random)
{
	// 門：東西南北の4か所。柱を2本立てて、その間は光の幕でふさぐ（戦いの間は出られない、と見て分かるように）
	for (int gate = 0; gate < GATE_COUNT; gate++)
	{
		const float angle = XM_PIDIV2 * static_cast<float>(gate);
		for (float side = -1.0f; side <= 1.0f; side += 2.0f)
		{
			const float postAngle = angle + side * GATE_POST_ANGLE_RAD;
			const XMFLOAT3 position = Polar(postAngle, GATE_POST_DISTANCE, 0.0f);
			AddProp(&m_gatepost, position, FaceCenter(postAngle));
			AddProp(&m_gatepostGlow, position, FaceCenter(postAngle), 1.0f, GATE_LAMP_GLOW);
			m_halos.push_back({ XMFLOAT3(position.x, GATE_LAMP_HEIGHT, position.z), 1.5f, Scale(LANTERN_COLOR, 0.06f) });
		}
		m_veils.push_back({ Polar(angle, GATE_POST_DISTANCE, 0.0f), FaceCenter(angle) });
		m_pools.push_back({ Polar(angle, RADIUS - 0.6f, POOL_HEIGHT), 3.2f, Scale(WARM_POOL_COLOR, 0.7f) });
	}

	// 手すり：門と門の間を、7 区切りずつ、円に沿わせて並べる。
	// まっすぐな手すりを円に沿わせるので、両端を円の上に置くと、真ん中は円より少しだけ内側に来る
	const float span = XM_PIDIV2 - RAIL_START_ANGLE_RAD * 2.0f;
	const float step = span / static_cast<float>(RAILS_PER_QUARTER);
	for (int quarter = 0; quarter < GATE_COUNT; quarter++)
	{
		for (int i = 0; i < RAILS_PER_QUARTER; i++)
		{
			const float angle = XM_PIDIV2 * static_cast<float>(quarter) + RAIL_START_ANGLE_RAD + step * (static_cast<float>(i) + 0.5f);
			m_rails.push_back({ Polar(angle, RAIL_DISTANCE * std::cos(step / 2.0f), 0.0f), FaceCenter(angle) });
		}
	}
	m_railScale = 2.0f * RAIL_DISTANCE * std::sin(step / 2.0f) / RAILING_LENGTH;

	// ランタン：門と門の真ん中（斜めの4か所）の、手すりのすぐ外。この4つが、広場を照らす
	for (int quarter = 0; quarter < GATE_COUNT; quarter++)
	{
		const float angle = XM_PIDIV4 + XM_PIDIV2 * static_cast<float>(quarter);
		m_lanterns.push_back({ Polar(angle, RADIUS + 0.85f, 0.0f), FaceCenter(angle), true });
		m_pools.push_back({ Polar(angle, RADIUS - 0.3f, POOL_HEIGHT), 4.4f, WARM_POOL_COLOR });
	}

	// 手すりの外の草の輪に、花と、小さな水晶を、ぐるりと並べる
	constexpr int RIM_FLOWER_COUNT = 16;
	for (int i = 0; i < RIM_FLOWER_COUNT; i++)
	{
		const float angle = XM_2PI * (static_cast<float>(i) + 0.5f) / static_cast<float>(RIM_FLOWER_COUNT) + random.NextRange(-0.07f, 0.07f);
		AddFlowers(Polar(angle, random.NextRange(12.75f, 13.05f), 0.0f), random);
	}
	constexpr int RIM_CRYSTAL_COUNT = 8;
	for (int i = 0; i < RIM_CRYSTAL_COUNT; i++)
	{
		const float angle = XM_2PI * (static_cast<float>(i) + 0.5f) / static_cast<float>(RIM_CRYSTAL_COUNT);
		m_crystals.push_back({ Polar(angle, 12.9f, 0.0f), random.NextRange(0.34f, 0.46f), false, false });
	}
}

// 広場の斜め外に張り出す、一段低い庭。広場に近い側に、台に浮かぶ大きな水晶と旗。奥に、崩れた塔と松
void ArenaScene::PlaceGarden(float angleRad, int index, Random& random)
{
	const XMFLOAT3 center = Polar(angleRad, GARDEN_DISTANCE, GARDEN_HEIGHT);
	const float yawRad = FaceCenter(angleRad);
	AddProp(&m_garden, center, yawRad);

	// 庭の中の場所を、「外へ何 m・ふちに沿って何 m・庭の地面から何 m 上」で指定する
	const float outX = std::cos(angleRad);
	const float outZ = std::sin(angleRad);
	const auto at = [&](float outward, float along, float height)
	{
		return XMFLOAT3(center.x + outX * outward - outZ * along, GARDEN_HEIGHT + height, center.z + outZ * outward + outX * along);
	};

	// 台と、その上に浮かぶ大きな水晶。対角の2つの庭の水晶だけ、まわりを照らす
	AddProp(&m_pedestal, at(-1.9f, 0.0f, 0.0f), yawRad);
	m_crystals.push_back({ at(-1.9f, 0.0f, PEDESTAL_TOP + 0.35f), 1.35f, index % 2 == 0, true });
	m_pools.push_back({ at(-1.9f, 0.0f, POOL_HEIGHT + 0.14f), 6.0f, PURPLE_POOL_COLOR });

	// 旗（台の両わき）
	AddProp(&m_banner, at(-1.3f, 2.6f, 0.0f), yawRad);
	AddProp(&m_banner, at(-1.3f, -2.6f, 0.0f), yawRad);

	// 崩れた塔（奥の両わき。片方は低い）と、松
	AddProp(&m_tower, at(1.6f, 3.6f, 0.0f), yawRad + 0.3f);
	AddProp(&m_tower, at(2.0f, -3.5f, 0.0f), yawRad - 0.2f, 0.78f);
	AddPine(at(3.0f, 1.5f, 0.0f), 0.95f, 1.25f, random);
	AddPine(at(3.3f, -1.2f, 0.0f), 0.85f, 1.10f, random);
	AddPine(at(1.4f, 0.4f, 0.0f), 0.70f, 0.90f, random);

	// がれき（広場に近い側。低いので、広場の中を隠さない）
	AddProp(&m_rubble, at(-2.6f, -3.6f, 0.0f), yawRad + 0.7f, 0.9f);
	AddProp(&m_rubble, at(0.4f, 3.2f, 0.0f), yawRad - 1.1f, 0.75f);

	// 花と、小さな水晶
	constexpr int FLOWER_COUNT = 6;
	for (int i = 0; i < FLOWER_COUNT; i++)
	{
		AddFlowers(at(random.NextRange(-3.3f, 0.6f), random.NextRange(-4.4f, 4.4f), 0.05f), random);
	}
	m_crystals.push_back({ at(-0.4f, 1.5f, 0.0f), 0.55f, false, false });
	m_crystals.push_back({ at(-0.2f, -1.7f, 0.0f), 0.42f, false, false });

	// ランタン（広場に近い側のはし）
	m_lanterns.push_back({ at(-3.2f, 3.4f, 0.0f), yawRad, false });
}

// 東（side = 1）か西（side = -1）の門の先：石の橋と、その先の島。島の奥に、アーチの並んだ崩れた壁
void ArenaScene::PlaceBridgeIsland(float side, Random& random)
{
	const float angleRad = (side > 0.0f) ? 0.0f : XM_PI;
	const float yawRad = FaceCenter(angleRad);

	// 橋（長さ 8）は、広場の崖のふちから島まで。歩く面と、島の上の面の高さをそろえる
	AddProp(&m_bridge, XMFLOAT3(side * 17.6f, 0.0f, 0.0f), 0.0f);
	AddIsland(0, side * 27.0f, 0.0f, 0.0f, angleRad + 0.3f, 5.0f, 0, random);
	AddProp(&m_archway, XMFLOAT3(side * 30.6f, 0.0f, 0.0f), XM_PIDIV2);

	// 橋を渡りきった所の両わきに、旗とランタン
	for (float z = -1.0f; z <= 1.0f; z += 2.0f)
	{
		AddProp(&m_banner, XMFLOAT3(side * 23.4f, 0.0f, z * 2.4f), yawRad);
		m_lanterns.push_back({ XMFLOAT3(side * 22.5f, 0.0f, z * 1.8f), yawRad, false });
		AddPine(XMFLOAT3(side * 28.4f, 0.0f, z * 3.5f), 0.9f, 1.25f, random);
		AddFlowers(XMFLOAT3(side * 25.0f, 0.05f, z * 3.3f), random);
		AddFlowers(XMFLOAT3(side * 27.2f, 0.05f, z * 1.6f), random);
	}
	m_pools.push_back({ XMFLOAT3(side * 22.8f, POOL_HEIGHT + 0.1f, 0.0f), 4.5f, WARM_POOL_COLOR });

	// 島の片側に大きな水晶の群れ、反対側に崩れた柱の遺跡（お手本の「紫の水晶」と「ツタのからんだ遺跡」）
	AddBigCrystal(XMFLOAT3(side * 26.0f, 0.0f, 3.1f), side * 0.6f, 0.95f);
	AddProp(&m_ruin, XMFLOAT3(side * 26.6f, 0.0f, -3.0f), FaceCenter(angleRad) + 0.4f);
	m_crystals.push_back({ XMFLOAT3(side * 24.6f, 0.0f, -1.9f), 0.50f, false, false });
}

// 奥（side = 1）か手前（side = -1）の門の先：下りの石段と、その先の一段低い島。
// 島には、三日月の像（くぼみに水晶が浮かぶ）か、あずまやを置く
void ArenaScene::PlaceStairTerrace(float side, bool hasGazebo, Random& random)
{
	constexpr float STAIRS_DISTANCE = 12.5f;
	constexpr float ISLAND_DISTANCE = 20.9f;
	const float angleRad = (side > 0.0f) ? XM_PIDIV2 : -XM_PIDIV2;

	// 石段のモデルは、正面（+Z）へ下りていく。外へ下りる向きに置く
	AddProp(&m_stairs, XMFLOAT3(0.0f, 0.0f, side * STAIRS_DISTANCE), FaceOutward(angleRad));
	AddIsland(2, 0.0f, TERRACE_HEIGHT, side * ISLAND_DISTANCE, FaceOutward(angleRad), 4.0f, 0, random);

	// 石段を下りた所の両わきに、ランタンと松
	for (float x = -1.0f; x <= 1.0f; x += 2.0f)
	{
		m_lanterns.push_back({ XMFLOAT3(x * 2.5f, TERRACE_HEIGHT, side * 17.5f), FaceCenter(angleRad), false });
		AddPine(XMFLOAT3(x * 6.4f, TERRACE_HEIGHT, side * 21.6f), 0.95f, 1.3f, random);
		AddPine(XMFLOAT3(x * 7.7f, TERRACE_HEIGHT, side * 20.0f), 0.7f, 0.95f, random);
		AddFlowers(XMFLOAT3(x * 3.6f, TERRACE_HEIGHT + 0.05f, side * 19.2f), random);
		AddFlowers(XMFLOAT3(x * 4.6f, TERRACE_HEIGHT + 0.05f, side * 22.6f), random);
		m_crystals.push_back({ XMFLOAT3(x * 4.4f, TERRACE_HEIGHT, side * 20.6f), random.NextRange(0.45f, 0.65f), false, false });
	}
	m_pools.push_back({ XMFLOAT3(0.0f, TERRACE_HEIGHT + POOL_HEIGHT + 0.14f, side * 17.8f), 4.5f, WARM_POOL_COLOR });

	const XMFLOAT3 center(0.0f, TERRACE_HEIGHT, side * (ISLAND_DISTANCE + 0.6f));
	if (hasGazebo)
	{
		// あずまや。中の灯りが、まわりを暖かく照らしているように見せる
		constexpr float LAMP_HEIGHT = 1.5f;
		AddProp(&m_gazebo, center, 0.0f);
		AddProp(&m_gazeboGlow, center, 0.0f, 1.0f, GAZEBO_GLOW);
		m_halos.push_back({ XMFLOAT3(center.x, center.y + LAMP_HEIGHT, center.z), 5.5f, Scale(LANTERN_COLOR, 0.10f) });
		m_pools.push_back({ XMFLOAT3(center.x, center.y + POOL_HEIGHT + 0.42f, center.z), 5.4f, Scale(WARM_POOL_COLOR, 1.4f) });
	}
	else
	{
		// 三日月の像。くぼみの中に、水晶が浮かんでいる
		constexpr float CRESCENT_HEIGHT = 2.0f;
		AddProp(&m_moonStatue, center, FaceCenter(angleRad));
		m_crystals.push_back({ XMFLOAT3(center.x, center.y + CRESCENT_HEIGHT, center.z), 0.8f, false, true });
		m_pools.push_back({ XMFLOAT3(center.x, center.y + POOL_HEIGHT + 0.14f, center.z - side * 1.2f), 6.0f, PURPLE_POOL_COLOR });

		// 像の奥の両わきに、大きな水晶の群れ（お手本の、三日月の像を囲む水晶）。
		// タイトル画面で谷の向こうの城を隠さないよう、像より外側の、低めの所に置く
		constexpr float STATUE_CRYSTAL_SIDE = 4.4f;
		constexpr float STATUE_CRYSTAL_BACK = 2.0f;
		for (float x = -1.0f; x <= 1.0f; x += 2.0f)
		{
			AddBigCrystal(XMFLOAT3(x * STATUE_CRYSTAL_SIDE, TERRACE_HEIGHT, center.z + side * STATUE_CRYSTAL_BACK), x * 0.9f, 0.75f);
		}
	}
}

// 遠くの島。谷の広がりを見せる（広場を囲む輪に、高さと大きさを変えて置く）
void ArenaScene::PlaceFarIslands(Random& random)
{
	struct FarIsland
	{
		int kind;
		float angleDeg;
		float distance;
		float height;
		float radius;
		int pineCount;
	};
	const FarIsland FAR_ISLANDS[] =
	{
		{ 2, 22.0f, 34.0f, -3.0f, 4.2f, 5 },
		{ 0, 68.0f, 37.0f, -2.2f, 5.0f, 4 },
		{ 1, 112.0f, 33.0f, -3.6f, 3.2f, 3 },
		{ 2, 158.0f, 36.0f, -2.6f, 4.2f, 5 },
		{ 0, 202.0f, 35.0f, -3.2f, 5.0f, 4 },
		{ 1, 248.0f, 33.0f, -2.0f, 3.2f, 3 },
		{ 2, 292.0f, 37.0f, -3.4f, 4.2f, 5 },
		{ 0, 338.0f, 34.0f, -2.4f, 5.0f, 4 },
	};
	int index = 0;
	for (const FarIsland& island : FAR_ISLANDS)
	{
		const float angleRad = XMConvertToRadians(island.angleDeg);
		const XMFLOAT3 position = Polar(angleRad, island.distance, island.height);
		AddIsland(island.kind, position.x, position.y, position.z, FaceCenter(angleRad), island.radius, island.pineCount, random);

		// 大きい島には、崩れた塔と大きな水晶の群れを足す。小さい島には、遺跡。細長い島には、アーチの壁とがれき
		if (island.kind == 0)
		{
			AddProp(&m_tower, XMFLOAT3(position.x + 1.6f, position.y, position.z - 1.2f), static_cast<float>(index), 1.2f);
			AddBigCrystal(XMFLOAT3(position.x - 1.4f, position.y, position.z + 1.0f), static_cast<float>(index) * 1.3f, 1.1f);
		}
		else if (island.kind == 1)
		{
			AddProp(&m_ruin, XMFLOAT3(position.x, position.y, position.z), FaceCenter(angleRad) + 0.5f, 0.9f);
		}
		else
		{
			AddProp(&m_archway, position, FaceCenter(angleRad));
			AddProp(&m_rubble, XMFLOAT3(position.x + 1.5f, position.y, position.z - 1.0f), static_cast<float>(index));
		}
		index++;
	}
}

void ArenaScene::Update(float deltaSec)
{
	m_motes.Update(deltaSec);

	// 光の粒を、ゆっくり昇らせる（重さを負にして、落ちる代わりに昇らせる）。
	// 半分は水晶のまわりから（紫）、残りは広場とまわりのあちこちから（青白い・水色）
	m_moteTimerSec += deltaSec;
	while (m_moteTimerSec >= MOTE_INTERVAL_SEC)
	{
		m_moteTimerSec -= MOTE_INTERVAL_SEC;
		if (m_random.NextIndex(2) == 0 && !m_crystals.empty())
		{
			const Crystal& crystal = m_crystals[m_random.NextIndex(static_cast<uint32_t>(m_crystals.size()))];
			const float spread = 0.4f + crystal.scale * 0.6f;
			const XMFLOAT3 position(crystal.position.x + m_random.NextRange(-spread, spread), crystal.position.y + m_random.NextRange(0.1f, 1.6f) * crystal.scale,
				crystal.position.z + m_random.NextRange(-spread, spread));
			const XMFLOAT3 velocity(m_random.NextRange(-0.15f, 0.15f), m_random.NextRange(0.25f, 0.7f), m_random.NextRange(-0.15f, 0.15f));
			m_motes.EmitOne(position, velocity, XMFLOAT3(3.4f, 1.8f, 6.0f), m_random.NextRange(1.6f, 3.2f), 0.08f, -0.03f);
			continue;
		}

		// 円の中に、かたよりなく散らす（半径に平方根を掛けないと、真ん中に集まってしまう）
		const float angle = m_random.NextRange(0.0f, XM_2PI);
		const float distance = MOTE_SPREAD_RADIUS * std::sqrt(m_random.NextFloat());
		const XMFLOAT3 position(std::cos(angle) * distance, m_random.NextRange(-1.0f, 2.6f), std::sin(angle) * distance);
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

	AddGround(world);

	// 岩・石の建物・松・花。色はモデルの頂点の色に入っているので、材質の色は白のままにする
	Material plain;
	plain.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	plain.roughness = 0.86f;
	for (const Prop& prop : m_props)
	{
		const XMMATRIX matrix = XMMatrixScaling(prop.scale, prop.scale, prop.scale) * XMMatrixRotationY(prop.yawRad)
			* XMMatrixTranslation(prop.position.x, prop.position.y, prop.position.z);
		if (prop.glow > 0.0f)
		{
			// 光る部分は、頂点の色がそのまま光の色になる（材質には白い光を入れる）。影は落とさない
			Material glowing = plain;
			const float glow = prop.glow * OUTSIDE_GLOW_SCALE;
			glowing.emissive = XMFLOAT3(glow, glow, glow);
			world.AddMesh(prop.mesh, matrix, glowing, false);
		}
		else
		{
			Material material = plain;
			material.kind = GetPropKind(prop.mesh);
			world.AddMesh(prop.mesh, matrix, material);
		}
	}

	AddRailings(world);
	AddLights(world, camera, timeSec);
	AddWaterfalls(world, timeSec);
	AddBackdrop(world, camera);
	m_motes.AddToWorld(world);
}

void ArenaScene::AddGround(RenderWorld& world) const
{
	// 谷底の水面。つるつるで暗く、夜空を映す。青く光らせて、滝つぼの水が光っているように見せる
	Material water;
	water.baseColor = XMFLOAT3(0.010f, 0.022f, 0.050f);
	water.roughness = 0.07f;
	water.emissive = XMFLOAT3(0.014f, 0.055f, 0.105f);
	water.kind = MaterialKind::Water;
	world.AddMesh(&m_water, XMMatrixTranslation(0.0f, WATER_HEIGHT, 0.0f), water, false);

	// 石畳。崖の上の面より、ほんの少し上に敷く（重なった面がちらつかないように）。
	// animationPhase に円の半径を入れると、シェーダーが、円の外を切り落として、真ん中の暗い石の盤・ふちのこけを描く
	Material floorMaterial;
	floorMaterial.kind = MaterialKind::StoneFloor;
	floorMaterial.textureScale = FLOOR_TEXTURE_SCALE;
	floorMaterial.baseColor = FLOOR_TINT;
	floorMaterial.animationPhase = FLOOR_RADIUS;
	world.AddMesh(&m_floor, XMMatrixIdentity(), floorMaterial, false);

	// 真ん中の月の紋章は、床の模様（Mesh.hlsl の ShadeStoneFloor）の中で、石に彫った溝と、銀青の石のはめ込みとして描く。
	// （前は足し算で光る板だったので、猫の足元の輪と同じ「白く光る細い線」に見え、照明も受けず、床から浮いて見えた。
	//   光る白い線は、猫の輪と予告だけに使う）
}

void ArenaScene::AddRailings(RenderWorld& world) const
{
	Material stone;
	stone.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	stone.roughness = 0.82f;
	stone.kind = MaterialKind::Masonry;

	// 手すりのモデルは左右（X）に長い。長さを少しだけ伸ばして、となりとすき間なくつなぐ
	const XMMATRIX stretch = XMMatrixScaling(m_railScale, 1.0f, 1.0f);
	for (const Rail& rail : m_rails)
	{
		world.AddMesh(&m_balustrade, stretch * XMMatrixRotationY(rail.yawRad) * XMMatrixTranslation(rail.position.x, rail.position.y, rail.position.z), stone);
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
	lanternGlow.emissive = Scale(XMFLOAT3(5.0f, 5.0f, 5.0f), OUTSIDE_GLOW_SCALE);

	for (size_t i = 0; i < m_lanterns.size(); i++)
	{
		const Lantern& lantern = m_lanterns[i];
		const XMMATRIX matrix = XMMatrixScaling(lantern.scale, lantern.scale, lantern.scale) * XMMatrixRotationY(lantern.yawRad)
			* XMMatrixTranslation(lantern.position.x, lantern.position.y, lantern.position.z);
		world.AddMesh(&m_lantern, matrix, iron);
		world.AddMesh(&m_lanternGlow, matrix, lanternGlow, false);

		// ろうそくの火のように、明るさをほんの少しゆらす
		const float flicker = 0.92f + 0.08f * std::sin(timeSec * 9.0f + static_cast<float>(i) * 2.3f);
		const XMFLOAT3 lightPosition(lantern.position.x, lantern.position.y + LANTERN_LIGHT_HEIGHT * lantern.scale, lantern.position.z);
		const float haloSize = 1.8f * lantern.scale;
		world.AddGlow(&m_quad, camera.MakeBillboard(lightPosition, haloSize, haloSize), Scale(LANTERN_COLOR, 0.08f * flicker * OUTSIDE_GLOW_SCALE), MaterialKind::GlowSoft);
		if (lantern.hasLight)
		{
			world.AddPointLight(lightPosition, LANTERN_LIGHT_RADIUS, Scale(LANTERN_COLOR, flicker));
		}
	}

	// 水晶。台の上のものは、ゆっくり上下に浮き沈みしながら回る。どれも、明るさが脈打つ
	Material crystalMaterial;
	crystalMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	crystalMaterial.roughness = 0.15f;
	for (size_t i = 0; i < m_crystals.size(); i++)
	{
		const Crystal& crystal = m_crystals[i];
		const float phase = static_cast<float>(i) * 1.9f;
		const float pulse = 0.85f + 0.15f * std::sin(timeSec * 1.8f + phase);
		const float bob = crystal.isFloating ? std::sin(timeSec * 1.1f + phase) * 0.10f : 0.0f;
		const float yawRad = crystal.isFloating ? timeSec * 0.3f + phase : phase;
		crystalMaterial.emissive = Scale(XMFLOAT3(2.8f, 2.8f, 2.8f), pulse * OUTSIDE_GLOW_SCALE);
		world.AddMesh(&m_crystal, XMMatrixScaling(crystal.scale, crystal.scale, crystal.scale) * XMMatrixRotationY(yawRad)
			* XMMatrixTranslation(crystal.position.x, crystal.position.y + bob, crystal.position.z), crystalMaterial);

		const XMFLOAT3 center(crystal.position.x, crystal.position.y + crystal.scale * 0.9f, crystal.position.z);
		const float glowSize = 4.5f * crystal.scale;
		world.AddGlow(&m_quad, camera.MakeBillboard(center, glowSize, glowSize), Scale(CRYSTAL_COLOR, 0.10f * pulse * OUTSIDE_GLOW_SCALE), MaterialKind::GlowSoft);
		if (crystal.hasLight)
		{
			world.AddPointLight(center, CRYSTAL_LIGHT_RADIUS, Scale(CRYSTAL_COLOR, 1.5f * pulse));
		}
	}

	// 大きな水晶の群れ。地面に生えているので動かさず、明るさだけ、ゆっくり脈打たせる
	for (size_t i = 0; i < m_bigCrystals.size(); i++)
	{
		const BigCrystal& crystal = m_bigCrystals[i];
		const float pulse = 0.85f + 0.15f * std::sin(timeSec * 1.4f + static_cast<float>(i) * 2.7f);
		crystalMaterial.emissive = Scale(XMFLOAT3(BIG_CRYSTAL_GLOW, BIG_CRYSTAL_GLOW, BIG_CRYSTAL_GLOW), pulse * OUTSIDE_GLOW_SCALE);
		world.AddMesh(&m_crystalBig, XMMatrixScaling(crystal.scale, crystal.scale, crystal.scale) * XMMatrixRotationY(crystal.yawRad)
			* XMMatrixTranslation(crystal.position.x, crystal.position.y, crystal.position.z), crystalMaterial);
	}

	// 灯りのまわりの、ぼんやりした光
	for (const Halo& halo : m_halos)
	{
		world.AddGlow(&m_quad, camera.MakeBillboard(halo.position, halo.size, halo.size), Scale(halo.color, OUTSIDE_GLOW_SCALE), MaterialKind::GlowSoft);
	}

	// 地面に落ちる明かり（丸い光を、地面に寝かせる）
	for (const LightPool& pool : m_pools)
	{
		const float diameter = pool.radius * 2.0f;
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(pool.position.x, pool.position.y, pool.position.z),
			pool.color, MaterialKind::GlowSoft);
	}

	// 門をふさぐ光の幕。板を縦に立てる（板の X を左右、Z を上に向けて、下のふちが地面に来るように上げる）
	const XMMATRIX stand(
		XMVectorSet(VEIL_WIDTH, 0.0f, 0.0f, 0.0f),
		XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f),
		XMVectorSet(0.0f, VEIL_HEIGHT, 0.0f, 0.0f),
		XMVectorSet(0.0f, VEIL_HEIGHT / 2.0f, 0.0f, 1.0f));
	for (size_t i = 0; i < m_veils.size(); i++)
	{
		const Veil& veil = m_veils[i];
		world.AddGlow(&m_quad, stand * XMMatrixRotationY(veil.yawRad) * XMMatrixTranslation(veil.position.x, veil.position.y, veil.position.z),
			Scale(VEIL_COLOR, 0.55f * OUTSIDE_GLOW_SCALE), MaterialKind::GlowVeil, 0.0f, static_cast<float>(i) * 2.1f);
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
				Scale(MIST_COLOR, 0.22f), MaterialKind::GlowSoft);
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
		world.AddGlow(&m_quad, matrix, Scale(WATERFALL_COLOR, 0.55f), MaterialKind::GlowWaterfall, fall.height, static_cast<float>(i) * 1.37f);

		// 滝つぼの水けむり。お手本の「水色に光る水」に寄せて、大きく、明るくする
		const float pulse = 0.85f + 0.15f * std::sin(timeSec * 2.0f + static_cast<float>(i));
		world.AddGlow(&m_quad, XMMatrixScaling(14.0f, 1.0f, 14.0f) * XMMatrixTranslation(fall.position.x, WATER_HEIGHT + 2.5f, fall.position.z),
			Scale(WATERFALL_COLOR, 0.36f * pulse), MaterialKind::GlowSoft);
	}
}

void ArenaScene::AddBackdrop(RenderWorld& world, const Camera& camera) const
{
	// 谷の向こうの城。正面（明かりの見える側 = モデルの +Z）を広場へ向ける。窓と月の紋章だけ光らせる
	Material castleMaterial;
	castleMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	castleMaterial.roughness = 0.9f;
	castleMaterial.kind = MaterialKind::Masonry;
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
