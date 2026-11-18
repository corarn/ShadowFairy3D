#include "scene/ModelTestScene.h"
#include <cmath>
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

namespace
{
	// 1P は黒い毛に紫、2P は白い毛に水色。離れていても、どちらがどちらか分かるようにする
	const CatPalette PALETTE_1P = { XMFLOAT3(0.035f, 0.030f, 0.045f), XMFLOAT3(0.36f, 0.08f, 0.85f), XMFLOAT3(1.9f, 0.55f, 4.2f) };
	const CatPalette PALETTE_2P = { XMFLOAT3(0.80f, 0.76f, 0.70f), XMFLOAT3(0.06f, 0.46f, 0.92f), XMFLOAT3(0.45f, 2.3f, 4.0f) };

	// 冠・首飾り・羽の縁取りの金と、ほんの少しの自発光（影の中でも金だと分かるように）
	const XMFLOAT3 GOLD_COLOR(1.00f, 0.72f, 0.28f);
	const XMFLOAT3 GOLD_GLOW(0.16f, 0.10f, 0.02f);

	// ひげの自発光
	const XMFLOAT3 WHISKER_GLOW(0.35f, 0.35f, 0.35f);

	XMFLOAT3 Scale(const XMFLOAT3& color, float scale)
	{
		return XMFLOAT3(color.x * scale, color.y * scale, color.z * scale);
	}
}

bool ModelTestScene::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= MeshFactory::CreatePlane(device, m_floor, FLOOR_SIZE, FLOOR_SIZE);
	isCreated &= MeshFactory::CreateBox(device, m_box, 1.0f, 1.0f, 1.0f);

	// モデルが1つ読めなくても、ゲーム全体は止めない（確認用の画面なので、読めた分だけ見せる）。
	// 読めなかった理由は ModelLoader がログに出す
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_body.gmdl", m_catBody);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_skin.gmdl", m_catSkin);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_whiskers.gmdl", m_catWhiskers);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_eyes.gmdl", m_catEyes);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_gold.gmdl", m_catGold);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_gems.gmdl", m_catGems);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_ruff.gmdl", m_catRuff);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_wing.gmdl", m_catWing);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_wing_trim.gmdl", m_catWingTrim);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_wing_left.gmdl", m_catWingLeft);
	ModelLoader::Load(device, modelDirectory + L"/cat/cat_wing_trim_left.gmdl", m_catWingTrimLeft);
	ModelLoader::Load(device, modelDirectory + L"/enemy/slime/slime.gmdl", m_slime);
	ModelLoader::Load(device, modelDirectory + L"/test/pillar.gmdl", m_pillar);
	ModelLoader::Load(device, modelDirectory + L"/test/brazier.gmdl", m_brazier);
	ModelLoader::Load(device, modelDirectory + L"/test/brazier_coals.gmdl", m_brazierCoals);
	ModelLoader::Load(device, modelDirectory + L"/test/rubble_a.gmdl", m_rubbleA);
	ModelLoader::Load(device, modelDirectory + L"/test/rubble_b.gmdl", m_rubbleB);
	ModelLoader::Load(device, modelDirectory + L"/test/rubble_c.gmdl", m_rubbleC);
	ModelLoader::Load(device, modelDirectory + L"/test/broken_column.gmdl", m_brokenColumn);
	ModelLoader::Load(device, modelDirectory + L"/test/wall_cap.gmdl", m_wallCap);
	return isCreated;
}

void ModelTestScene::Build(RenderWorld& world, Camera& camera, float aspectRatio, float timeSec, ModelTestView view) const
{
	// 太陽は手前の左上から。形の凹凸と影の落ち方が見やすい向きにしてある
	world.SetSun(XMFLOAT3(-0.55f, 0.42f, -0.45f), XMFLOAT3(5.2f, 3.9f, 2.6f));

	Material floorMaterial;
	floorMaterial.kind = MaterialKind::StoneFloor;
	floorMaterial.textureScale = FLOOR_TEXTURE_SCALE;
	floorMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	world.AddMesh(&m_floor, XMMatrixIdentity(), floorMaterial, false);

	// 手前の列：1P の猫・2P の猫・スライム（緑は小さい、赤は大きい）。
	// 猫の向きは、見る方向に合わせて変える（0 度で奥、180 度でこちらを向く）
	float yaw1Deg = 140.0f;
	float yaw2Deg = 215.0f;
	if (view == ModelTestView::CatFront) { yaw1Deg = 180.0f; yaw2Deg = 180.0f; }
	if (view == ModelTestView::CatSide) { yaw1Deg = 90.0f; yaw2Deg = 90.0f; }
	if (view == ModelTestView::CatGame || view == ModelTestView::CatGameFar) { yaw1Deg = 205.0f; yaw2Deg = 40.0f; }
	AddCat(world, XMFLOAT3(-2.7f, CAT_HOVER_HEIGHT, -1.6f), XMConvertToRadians(yaw1Deg), PALETTE_1P, timeSec);
	AddCat(world, XMFLOAT3(-1.3f, CAT_HOVER_HEIGHT, -1.6f), XMConvertToRadians(yaw2Deg), PALETTE_2P, timeSec + 0.1f);
	AddSlime(world, XMFLOAT3(0.5f, 0.0f, -1.4f), 0.6f, XMFLOAT3(0.10f, 0.70f, 0.14f), 0.0f);
	// 赤い敵（Tank）の体は焦げ茶（GameView の ENEMY_LOOKS と同じ色。赤は、攻撃の予告と、背中のトゲだけに使う）
	AddSlime(world, XMFLOAT3(2.5f, 0.0f, -1.2f), 0.9f, XMFLOAT3(0.30f, 0.11f, 0.07f), 2.0f);

	// 奥の列：柱とかがり火・笠石を載せた壁・瓦礫・倒れた柱
	AddPillarWithBrazier(world, XMFLOAT3(-4.2f, 0.0f, 2.0f));
	AddWallWithCaps(world, XMFLOAT3(-1.4f, 0.0f, 2.4f));
	AddStones(world);

	SetupCamera(camera, aspectRatio, view);
}

void ModelTestScene::AddModel(RenderWorld& world, const Mesh& mesh, const XMMATRIX& transform, const Material& material, bool castsShadow)
{
	if (mesh.IsValid())
	{
		world.AddMesh(&mesh, transform, material, castsShadow);
	}
}

void ModelTestScene::AddCat(RenderWorld& world, const XMFLOAT3& position, float yawRad, const CatPalette& palette, float timeSec) const
{
	// 羽以外の部品は、どれも体と同じ座標で作ってある。同じ行列で置けばぴったり重なる
	const XMMATRIX body = XMMatrixRotationY(yawRad) * XMMatrixTranslation(position.x, position.y, position.z);

	// 毛。色はここで決める（モデルの頂点色は、くぼみの暗さだけ）
	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = palette.fur;
	fur.roughness = 0.62f;
	AddModel(world, m_catBody, body, fur);

	// 耳の内側・鼻・肉球。ピンクはモデルの頂点色に入っているので、材質の色は白のまま
	Material skin;
	skin.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	skin.roughness = 0.55f;
	AddModel(world, m_catSkin, body, skin, false);

	// ひげ。白い細い管。黒い毛の上でも見えるように、少しだけ自分で光らせる
	Material whiskers;
	whiskers.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	whiskers.roughness = 0.5f;
	whiskers.emissive = WHISKER_GLOW;
	AddModel(world, m_catWhiskers, body, whiskers, false);

	// 目。色も光も頂点色が掛かるので、虹彩はプレイヤーの色で光り、ひとみは黒いまま残る
	Material eye;
	eye.baseColor = palette.accent;
	eye.roughness = 0.08f;
	eye.emissive = Scale(palette.glow, EYE_GLOW_SCALE);
	AddModel(world, m_catEyes, body, eye, false);

	// 冠と首飾りの金
	Material gold;
	gold.baseColor = GOLD_COLOR;
	gold.metallic = 1.0f;
	gold.roughness = 0.30f;
	gold.emissive = GOLD_GLOW;
	AddModel(world, m_catGold, body, gold);

	// 宝石。つるつるにして、強めに光らせる
	Material gem;
	gem.baseColor = palette.accent;
	gem.roughness = 0.08f;
	gem.emissive = Scale(palette.glow, GEM_GLOW_SCALE);
	AddModel(world, m_catGems, body, gem, false);

	// 胸の葉の飾り
	Material ruff;
	ruff.baseColor = palette.accent;
	ruff.roughness = 0.45f;
	ruff.emissive = Scale(palette.glow, RUFF_GLOW_SCALE);
	AddModel(world, m_catRuff, body, ruff);

	// 羽。付け根が原点になっているので、Z 軸（前後の軸）まわりに回して先を上下させてから、背中の付け根へ運ぶ。
	// 左の羽は、右の羽を鏡に映した別のモデルを使う（X を -1 倍して使い回すと、面の裏表が逆になって光がおかしくなる）
	Material wing;
	wing.baseColor = palette.accent;
	wing.roughness = 0.40f;
	wing.emissive = Scale(palette.glow, WING_GLOW_SCALE);
	const float angle = WING_REST_ANGLE_RAD + std::sin(timeSec * WING_FLAP_SPEED) * WING_FLAP_ANGLE_RAD;
	const XMMATRIX rightWing = XMMatrixRotationZ(angle) * XMMatrixTranslation(WING_ROOT_X, WING_ROOT_Y, WING_ROOT_Z) * body;
	const XMMATRIX leftWing = XMMatrixRotationZ(-angle) * XMMatrixTranslation(-WING_ROOT_X, WING_ROOT_Y, WING_ROOT_Z) * body;
	AddModel(world, m_catWing, rightWing, wing);
	AddModel(world, m_catWingLeft, leftWing, wing);
	AddModel(world, m_catWingTrim, rightWing, gold);
	AddModel(world, m_catWingTrimLeft, leftWing, gold);
}

void ModelTestScene::AddSlime(RenderWorld& world, const XMFLOAT3& position, float radius, const XMFLOAT3& color, float animationPhase) const
{
	// モデルは「半径 1・底が原点」なので、半径を掛けて地面に置くだけでよい
	Material slime;
	slime.kind = MaterialKind::Slime;
	slime.baseColor = color;
	slime.roughness = 0.14f;
	slime.animationPhase = animationPhase;
	AddModel(world, m_slime, XMMatrixScaling(radius, radius, radius) * XMMatrixTranslation(position.x, position.y, position.z), slime);
}

void ModelTestScene::AddPillarWithBrazier(RenderWorld& world, const XMFLOAT3& position) const
{
	Material stone;
	stone.kind = MaterialKind::StoneWall;
	stone.textureScale = STONE_TEXTURE_SCALE;
	stone.baseColor = XMFLOAT3(0.95f, 0.93f, 0.90f);
	AddModel(world, m_pillar, XMMatrixTranslation(position.x, position.y, position.z), stone);

	// 器と炭は、原点が「底の中心」。柱のてっぺん（高さ PILLAR_HEIGHT）にそのまま載せる
	const XMMATRIX onTop = XMMatrixTranslation(position.x, position.y + PILLAR_HEIGHT, position.z);
	Material iron;
	iron.baseColor = XMFLOAT3(0.30f, 0.22f, 0.14f);
	iron.metallic = 1.0f;
	iron.roughness = 0.45f;
	AddModel(world, m_brazier, onTop, iron);

	// 炭は赤く光らせる。まわりも照らす
	Material coals;
	coals.baseColor = XMFLOAT3(0.05f, 0.02f, 0.01f);
	coals.roughness = 1.0f;
	coals.emissive = XMFLOAT3(2.6f, 0.55f, 0.06f);
	AddModel(world, m_brazierCoals, onTop, coals, false);
	world.AddPointLight(XMFLOAT3(position.x, position.y + PILLAR_HEIGHT + 0.9f, position.z), 7.0f, XMFLOAT3(16.0f, 7.0f, 2.0f));
}

void ModelTestScene::AddWallWithCaps(RenderWorld& world, const XMFLOAT3& position) const
{
	Material stone;
	stone.kind = MaterialKind::StoneWall;
	stone.textureScale = STONE_TEXTURE_SCALE;
	stone.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);

	const float wallLength = WALL_CAP_WIDTH * static_cast<float>(WALL_CAP_COUNT);
	world.AddMesh(&m_box, XMMatrixScaling(wallLength, WALL_HEIGHT, WALL_THICKNESS)
		* XMMatrixTranslation(position.x, position.y + WALL_HEIGHT / 2.0f, position.z), stone);

	// 笠石は壁の上に、幅 1m ずつ X 方向へ並べる。1つおきに半回転させると、同じ欠け方が並んで見えない
	for (int i = 0; i < WALL_CAP_COUNT; i++)
	{
		const float x = position.x - wallLength / 2.0f + WALL_CAP_WIDTH * (static_cast<float>(i) + 0.5f);
		const float yaw = (i % 2 == 0) ? 0.0f : XM_PI;
		AddModel(world, m_wallCap, XMMatrixRotationY(yaw) * XMMatrixTranslation(x, position.y + WALL_HEIGHT, position.z), stone);
	}
}

void ModelTestScene::AddStones(RenderWorld& world) const
{
	Material stone;
	stone.kind = MaterialKind::StoneWall;
	stone.textureScale = STONE_TEXTURE_SCALE;
	stone.baseColor = XMFLOAT3(0.95f, 0.93f, 0.90f);

	// どれも原点が「接地面の中心」なので、高さ 0 に置けば地面に載る
	AddModel(world, m_rubbleA, XMMatrixRotationY(XMConvertToRadians(20.0f)) * XMMatrixTranslation(1.3f, 0.0f, 1.9f), stone);
	AddModel(world, m_rubbleB, XMMatrixRotationY(XMConvertToRadians(-35.0f)) * XMMatrixTranslation(2.7f, 0.0f, 2.5f), stone);
	AddModel(world, m_rubbleC, XMMatrixRotationY(XMConvertToRadians(70.0f)) * XMMatrixTranslation(2.2f, 0.0f, 1.0f), stone);
	AddModel(world, m_brokenColumn, XMMatrixRotationY(XMConvertToRadians(-15.0f)) * XMMatrixTranslation(4.4f, 0.0f, 1.6f), stone);
}

void ModelTestScene::SetupCamera(Camera& camera, float aspectRatio, ModelTestView view)
{
	XMFLOAT3 position(0.0f, 4.4f, -8.6f);
	XMFLOAT3 target(0.0f, 0.9f, 0.6f);
	float fovYDeg = 40.0f;

	switch (view)
	{
	case ModelTestView::Cats:
		position = XMFLOAT3(-2.0f, 1.5f, -4.3f);
		target = XMFLOAT3(-2.0f, 0.70f, -1.6f);
		fovYDeg = 34.0f;
		break;
	case ModelTestView::Stones:
		position = XMFLOAT3(2.9f, 2.1f, -0.3f);
		target = XMFLOAT3(2.9f, 0.25f, 1.9f);
		fovYDeg = 52.0f;
		break;
	case ModelTestView::Brazier:
		position = XMFLOAT3(-3.2f, 3.9f, -1.6f);
		target = XMFLOAT3(-3.5f, 1.9f, 2.2f);
		fovYDeg = 36.0f;
		break;
	case ModelTestView::CatFront:
	case ModelTestView::CatSide:
		// 猫と同じ高さから、まっすぐ見る
		position = XMFLOAT3(-2.0f, 0.90f, -5.0f);
		target = XMFLOAT3(-2.0f, 0.82f, -1.6f);
		fovYDeg = 22.0f;
		break;
	case ModelTestView::CatGame:
	case ModelTestView::CatGameFar:
	{
		// ゲームのカメラと同じ角度（水平から約 51 度の見下ろし）。近くから形を確かめる画面と、
		// ゲームと同じくらい小さく映して「遠目に猫と分かるか」を確かめる画面がある
		const float distance = (view == ModelTestView::CatGameFar) ? CAT_GAME_FAR_VIEW_DISTANCE : CAT_GAME_VIEW_DISTANCE;
		position = XMFLOAT3(-2.0f, 0.70f + distance * std::sin(CAT_GAME_VIEW_PITCH_RAD), -1.6f - distance * std::cos(CAT_GAME_VIEW_PITCH_RAD));
		target = XMFLOAT3(-2.0f, 0.70f, -1.6f);
		fovYDeg = 40.0f;
		break;
	}
	default:
		break;
	}
	camera.SetLookAt(position, target);
	camera.SetPerspective(XMConvertToRadians(fovYDeg), aspectRatio, 0.1f, 200.0f);
}
