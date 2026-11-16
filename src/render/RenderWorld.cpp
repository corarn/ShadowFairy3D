#include "render/RenderWorld.h"

using namespace DirectX;

void RenderWorld::Clear()
{
	m_drawItems.clear();
	m_pointLights.clear();
	m_particles.clear();
	m_isNight = false;
	m_isAddingDynamic = false;
}

void RenderWorld::SetAddingDynamic(bool isDynamic)
{
	m_isAddingDynamic = isDynamic;
}

void RenderWorld::SetNight(bool isNight)
{
	m_isNight = isNight;
}

bool RenderWorld::IsNight() const
{
	return m_isNight;
}

void RenderWorld::AddMesh(const Mesh* mesh, const XMMATRIX& world, const Material& material, bool castsShadow)
{
	if (mesh == nullptr || !mesh->IsValid())
	{
		return;
	}

	DrawItem item;
	item.mesh = mesh;
	XMStoreFloat4x4(&item.world, world);
	item.material = material;
	item.castsShadow = castsShadow;
	item.isDynamic = m_isAddingDynamic;
	m_drawItems.push_back(item);
}

void RenderWorld::AddGlow(const Mesh* mesh, const XMMATRIX& world, const XMFLOAT3& color, MaterialKind kind, float effectParam, float animationPhase)
{
	if (mesh == nullptr || !mesh->IsValid())
	{
		return;
	}

	DrawItem item;
	item.mesh = mesh;
	XMStoreFloat4x4(&item.world, world);
	item.material.kind = kind;
	item.material.emissive = color;
	item.material.effectParam = effectParam;
	item.material.animationPhase = animationPhase;
	item.castsShadow = false;
	item.isGlow = true;

	// 動くもの（GameView が足す予告・弾・線・目印・リングの光）には印を付ける。
	// 光るものは「金属っぽさ」を使わないので、その枠で印をシェーダー（Mesh.hlsl の PSGlow）へ渡す（定数の並びを変えないため）
	item.isDynamic = m_isAddingDynamic;
	item.material.metallic = m_isAddingDynamic ? 1.0f : 0.0f;
	m_drawItems.push_back(item);
}

void RenderWorld::AddPointLight(const XMFLOAT3& position, float radius, const XMFLOAT3& color)
{
	PointLight light;
	light.position = position;
	light.radius = radius;
	light.color = color;
	m_pointLights.push_back(light);
}

void RenderWorld::AddParticle(const XMFLOAT3& position, float size, const XMFLOAT3& color, const XMFLOAT3& tail)
{
	ParticleSprite particle;
	particle.position = position;
	particle.size = size;
	particle.color = color;
	particle.tail = tail;
	m_particles.push_back(particle);
}

const std::vector<ParticleSprite>& RenderWorld::GetParticles() const
{
	return m_particles;
}

void RenderWorld::SetSun(const XMFLOAT3& direction, const XMFLOAT3& color)
{
	XMStoreFloat3(&m_sunDirection, XMVector3Normalize(XMLoadFloat3(&direction)));
	m_sunColor = color;
}

void RenderWorld::SetFocus(const XMFLOAT3& point, float cinematicAmount)
{
	m_focusPoint = point;
	m_cinematicAmount = cinematicAmount;
}

XMFLOAT3 RenderWorld::GetFocusPoint() const
{
	return m_focusPoint;
}

float RenderWorld::GetCinematicAmount() const
{
	return m_cinematicAmount;
}

void RenderWorld::SetBackgroundBlurAmount(float amount)
{
	m_backgroundBlurAmount = amount;
}

float RenderWorld::GetBackgroundBlurAmount() const
{
	return m_backgroundBlurAmount;
}

void RenderWorld::SetTimeSec(float timeSec)
{
	m_timeSec = timeSec;
}

const std::vector<DrawItem>& RenderWorld::GetDrawItems() const
{
	return m_drawItems;
}

const std::vector<PointLight>& RenderWorld::GetPointLights() const
{
	return m_pointLights;
}

XMFLOAT3 RenderWorld::GetSunDirection() const
{
	return m_sunDirection;
}

XMFLOAT3 RenderWorld::GetSunColor() const
{
	return m_sunColor;
}

float RenderWorld::GetTimeSec() const
{
	return m_timeSec;
}
