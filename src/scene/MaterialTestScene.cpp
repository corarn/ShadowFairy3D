#include "scene/MaterialTestScene.h"
#include "render/MeshFactory.h"

using namespace DirectX;

bool MaterialTestScene::Initialize(ID3D11Device* device)
{
	bool isCreated = true;
	isCreated &= MeshFactory::CreatePlane(device, m_floor, FLOOR_SIZE, FLOOR_SIZE);
	isCreated &= MeshFactory::CreateSphere(device, m_sphere, SPHERE_RADIUS, 48, 24);
	isCreated &= MeshFactory::CreateBox(device, m_box, 1.0f, 1.0f, 1.0f);
	isCreated &= MeshFactory::CreateTorus(device, m_torus, 0.6f, 0.12f, 48, 16);
	isCreated &= MeshFactory::CreateCylinder(device, m_cylinder, 0.4f, 2.0f, 32);
	return isCreated;
}

void MaterialTestScene::Build(RenderWorld& world, Camera& camera, float aspectRatio, float /*timeSec*/) const
{
	world.SetSun(XMFLOAT3(-0.55f, 0.42f, -0.45f), XMFLOAT3(5.2f, 3.9f, 2.6f));

	Material floorMaterial;
	floorMaterial.kind = MaterialKind::StoneFloor;
	floorMaterial.textureScale = 0.25f;
	world.AddMesh(&m_floor, XMMatrixIdentity(), floorMaterial);

	// 手前の列は金属でないもの、奥の列は金属。左から右へ、つるつる → ざらざら
	const float rowWidth = SPHERE_SPACING * static_cast<float>(SPHERE_COLUMN_COUNT - 1);
	for (int row = 0; row < 2; row++)
	{
		for (int column = 0; column < SPHERE_COLUMN_COUNT; column++)
		{
			Material material;
			material.baseColor = (row == 0) ? XMFLOAT3(0.75f, 0.12f, 0.10f) : XMFLOAT3(1.0f, 0.77f, 0.34f);
			material.metallic = static_cast<float>(row);
			material.roughness = 0.05f + 0.9f * static_cast<float>(column) / static_cast<float>(SPHERE_COLUMN_COUNT - 1);
			const float x = -rowWidth / 2.0f + SPHERE_SPACING * static_cast<float>(column);
			const float z = static_cast<float>(row) * SPHERE_SPACING;
			world.AddMesh(&m_sphere, XMMatrixTranslation(x, SPHERE_RADIUS, z), material);
		}
	}

	Material wallMaterial;
	wallMaterial.kind = MaterialKind::StoneWall;
	wallMaterial.textureScale = 0.5f;
	world.AddMesh(&m_box, XMMatrixScaling(9.0f, 2.0f, 1.0f) * XMMatrixTranslation(0.0f, 1.0f, 3.6f), wallMaterial);
	world.AddMesh(&m_cylinder, XMMatrixTranslation(-4.6f, 1.0f, 1.2f), wallMaterial);

	Material ringMaterial;
	ringMaterial.baseColor = XMFLOAT3(1.0f, 0.8f, 0.4f);
	ringMaterial.metallic = 1.0f;
	ringMaterial.roughness = 0.25f;
	ringMaterial.emissive = XMFLOAT3(6.0f, 3.4f, 1.0f);
	const XMFLOAT3 ringPosition(4.4f, 0.9f, 0.4f);
	world.AddMesh(&m_torus, XMMatrixRotationX(XM_PIDIV2 * 0.8f) * XMMatrixTranslation(ringPosition.x, ringPosition.y, ringPosition.z), ringMaterial);
	world.AddPointLight(ringPosition, 5.0f, XMFLOAT3(6.0f, 3.2f, 1.0f));

	camera.SetLookAt(XMFLOAT3(0.0f, 3.2f, -7.5f), XMFLOAT3(0.0f, 0.6f, 0.8f));
	camera.SetPerspective(XMConvertToRadians(42.0f), aspectRatio, 0.1f, 200.0f);
}
