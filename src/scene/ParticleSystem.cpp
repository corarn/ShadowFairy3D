#include "scene/ParticleSystem.h"
#include <algorithm>
#include <cmath>

using namespace DirectX;

void ParticleSystem::EmitBurst(const XMFLOAT3& position, const XMFLOAT3& color, int count, float speed, float lifeSec, float size, Random& random)
{
	constexpr float TWO_PI = 6.2831853f;
	for (int i = 0; i < count && m_particles.size() < MAX_PARTICLE_COUNT; i++)
	{
		// 球の表面にまんべんなく向きを取る（高さを均等に選び、その高さの輪の上で角度を選ぶ）
		const float height = random.NextRange(-0.3f, 1.0f);
		const float ringRadius = std::sqrt(std::max(1.0f - height * height, 0.0f));
		const float angle = random.NextRange(0.0f, TWO_PI);
		const float particleSpeed = speed * random.NextRange(0.35f, 1.0f);

		Particle particle;
		particle.position = position;
		particle.velocity = XMFLOAT3(std::cos(angle) * ringRadius * particleSpeed, height * particleSpeed, std::sin(angle) * ringRadius * particleSpeed);
		particle.color = color;
		particle.ageSec = 0.0f;
		particle.lifeSec = lifeSec * random.NextRange(0.6f, 1.0f);
		particle.size = size * random.NextRange(0.6f, 1.2f);
		particle.gravityScale = 1.0f;
		m_particles.push_back(particle);
	}
}

void ParticleSystem::EmitOne(const XMFLOAT3& position, const XMFLOAT3& velocity, const XMFLOAT3& color, float lifeSec, float size, float gravityScale)
{
	if (m_particles.size() >= MAX_PARTICLE_COUNT)
	{
		return;
	}
	m_particles.push_back({ position, velocity, color, 0.0f, lifeSec, size, gravityScale });
}

void ParticleSystem::Update(float deltaSec)
{
	const float keep = std::exp(-DRAG * deltaSec);
	for (Particle& particle : m_particles)
	{
		particle.ageSec += deltaSec;
		particle.velocity.x *= keep;
		particle.velocity.z *= keep;
		particle.velocity.y = particle.velocity.y * keep - GRAVITY * particle.gravityScale * deltaSec;
		particle.position.x += particle.velocity.x * deltaSec;
		particle.position.y += particle.velocity.y * deltaSec;
		particle.position.z += particle.velocity.z * deltaSec;

		// 地面で小さく跳ね返る
		if (particle.position.y < 0.03f)
		{
			particle.position.y = 0.03f;
			particle.velocity.y *= -0.35f;
		}
	}

	m_particles.erase(std::remove_if(m_particles.begin(), m_particles.end(),
		[](const Particle& particle) { return particle.ageSec >= particle.lifeSec; }), m_particles.end());
}

void ParticleSystem::AddToWorld(RenderWorld& world, const Mesh* quad, const Camera& camera) const
{
	for (const Particle& particle : m_particles)
	{
		// 寿命が近づくほど小さく・暗くして、ふっと消えるように見せる
		const float remaining = 1.0f - particle.ageSec / particle.lifeSec;
		const float size = particle.size * (0.4f + 0.6f * remaining);

		const XMMATRIX matrix = camera.MakeBillboard(particle.position, size, size);

		const float brightness = remaining * remaining;
		world.AddGlow(quad, matrix, XMFLOAT3(particle.color.x * brightness, particle.color.y * brightness, particle.color.z * brightness), MaterialKind::GlowSoft);
	}
}
