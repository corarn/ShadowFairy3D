#include "scene/ModelTestScene.h"
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

bool ModelTestScene::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= MeshFactory::CreatePlane(device, m_floor, FLOOR_SIZE, FLOOR_SIZE);
	isCreated &= MeshFactory::CreateBox(device, m_box, 1.0f, 1.0f, 1.0f);

	// モデルが1つ読めなくても、ゲーム全体は止めない（確認用の画面なので、読めた分だけ見せる）。
	// 読めなかった理由は ModelLoader がログに出す
	ModelLoader::Load(device, modelDirectory + L"/cat_body.sfm", m_catBody);
	ModelLoader::Load(device, modelDirectory + L"/cat_eyes.sfm", m_catEyes);
	ModelLoader::Load(device, modelDirectory + L"/slime.sfm", m_slime);
	ModelLoader::Load(device, modelDirectory + L"/pillar.sfm", m_pillar);
	ModelLoader::Load(device, modelDirectory + L"/brazier.sfm", m_brazier);
	ModelLoader::Load(device, modelDirectory + L"/brazier_coals.sfm", m_brazierCoals);
	ModelLoader::Load(device, modelDirectory + L"/rubble_a.sfm", m_rubbleA);
	ModelLoader::Load(device, modelDirectory + L"/rubble_b.sfm", m_rubbleB);
	ModelLoader::Load(device, modelDirectory + L"/rubble_c.sfm", m_rubbleC);
	ModelLoader::Load(device, modelDirectory + L"/broken_column.sfm", m_brokenColumn);
	ModelLoader::Load(device, modelDirectory + L"/wall_cap.sfm", m_wallCap);
	return isCreated;
}

void ModelTestScene::Build(RenderWorld& world, Camera& camera, float aspectRatio, float /*timeSec*/, ModelTestView view) const
{
	// 太陽は手前の左上から。形の凹凸と影の落ち方が見やすい向きにしてある
	world.SetSun(XMFLOAT3(-0.55f, 0.42f, -0.45f), XMFLOAT3(5.2f, 3.9f, 2.6f));

	Material floorMaterial;
	floorMaterial.kind = MaterialKind::StoneFloor;
	floorMaterial.textureScale = FLOOR_TEXTURE_SCALE;
	floorMaterial.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	world.AddMesh(&m_floor, XMMatrixIdentity(), floorMaterial, false);

	// 手前の列：黒猫・白猫・スライム（緑は小さい、赤は大きい）。猫は顔が見えるように、こちらへ向ける
	AddCat(world, XMFLOAT3(-2.7f, CAT_HOVER_HEIGHT, -1.6f), XMConvertToRadians(140.0f), XMFLOAT3(0.035f, 0.030f, 0.045f), XMFLOAT3(6.0f, 4.2f, 0.6f));
	AddCat(world, XMFLOAT3(-1.3f, CAT_HOVER_HEIGHT, -1.6f), XMConvertToRadians(215.0f), XMFLOAT3(0.80f, 0.76f, 0.70f), XMFLOAT3(0.6f, 3.0f, 6.0f));
	AddSlime(world, XMFLOAT3(0.5f, 0.0f, -1.4f), 0.6f, XMFLOAT3(0.10f, 0.70f, 0.14f), 0.0f);
	AddSlime(world, XMFLOAT3(2.5f, 0.0f, -1.2f), 0.9f, XMFLOAT3(0.80f, 0.07f, 0.05f), 2.0f);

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

void ModelTestScene::AddCat(RenderWorld& world, const XMFLOAT3& position, float yawRad, const XMFLOAT3& furColor, const XMFLOAT3& eyeColor) const
{
	// 体と目は同じ座標で作ってあるので、同じ行列で置けばぴったり重なる
	const XMMATRIX transform = XMMatrixRotationY(yawRad) * XMMatrixTranslation(position.x, position.y, position.z);

	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = furColor;
	fur.roughness = 0.62f;
	AddModel(world, m_catBody, transform, fur);

	// 目は自分で光る。影を作る必要はない
	Material eye;
	eye.baseColor = XMFLOAT3(0.02f, 0.02f, 0.02f);
	eye.roughness = 0.1f;
	eye.emissive = eyeColor;
	AddModel(world, m_catEyes, transform, eye, false);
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
	default:
		break;
	}
	camera.SetLookAt(position, target);
	camera.SetPerspective(XMConvertToRadians(fovYDeg), aspectRatio, 0.1f, 200.0f);
}
