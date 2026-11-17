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

XMFLOAT3 ParticleSystem::ComputeTurbulence(const Particle& particle) const
{
	// 向きの違う sin 波をいくつか重ねて、場所ごとにゆっくり向きの変わる風を作る（粒ごとに寿命の長さで少しずらす）
	const float seed = particle.lifeSec * 37.0f;
	const float time = m_timeSec * TURBULENCE_SPEED;
	const XMFLOAT3& p = particle.position;
	const float f = TURBULENCE_FREQUENCY;
	const float x = std::sin(p.z * f + time + seed) + 0.5f * std::sin(p.y * f * 1.4f - time * 0.8f);
	const float y = 0.6f * std::sin(p.x * f * 1.1f - time * 0.9f + seed * 0.7f);
	const float z = std::cos(p.x * f * 0.9f + time * 1.1f - seed) + 0.5f * std::cos(p.y * f * 1.3f + time * 0.7f);
	return XMFLOAT3(x * TURBULENCE_ACCEL, y * TURBULENCE_ACCEL, z * TURBULENCE_ACCEL);
}

void ParticleSystem::Update(float deltaSec)
{
	m_timeSec += deltaSec;
	const float keep = std::exp(-DRAG * deltaSec);
	for (Particle& particle : m_particles)
	{
		particle.ageSec += deltaSec;

		// 空気のうねりで、まっすぐ飛ばずに、ゆらゆらと流される
		const XMFLOAT3 turbulence = ComputeTurbulence(particle);
		particle.velocity.x = particle.velocity.x * keep + turbulence.x * deltaSec;
		particle.velocity.z = particle.velocity.z * keep + turbulence.z * deltaSec;
		particle.velocity.y = particle.velocity.y * keep + (turbulence.y - GRAVITY * particle.gravityScale) * deltaSec;
		particle.position.x += particle.velocity.x * deltaSec;
		particle.position.y += particle.velocity.y * deltaSec;
		particle.position.z += particle.velocity.z * deltaSec;

		// 地面で小さく跳ね返る
		if (m_hasGround && particle.position.y < GROUND_HEIGHT)
		{
			particle.position.y = GROUND_HEIGHT;
			particle.velocity.y *= -BOUNCE_RATIO;
		}
	}

	m_particles.erase(std::remove_if(m_particles.begin(), m_particles.end(),
		[](const Particle& particle) { return particle.ageSec >= particle.lifeSec; }), m_particles.end());
}

void ParticleSystem::SetHasGround(bool hasGround)
{
	m_hasGround = hasGround;
}

void ParticleSystem::AddToWorld(RenderWorld& world) const
{
	for (const Particle& particle : m_particles)
	{
		// 寿命が近づくほど小さく・暗くして、ふっと消えるように見せる。生まれた瞬間だけは、ぱっと大きく
		const float lifeFraction = std::min(particle.ageSec / particle.lifeSec, 1.0f);
		const float remaining = 1.0f - lifeFraction;
		const float birth = std::min(lifeFraction / HOT_FRACTION, 1.0f);
		const float size = particle.size * (BIRTH_SIZE_SCALE + (1.0f - BIRTH_SIZE_SCALE) * birth) * (0.4f + 0.6f * remaining);

		// 明るさを細かくゆらして、きらきらさせる（粒ごとにずらすため、寿命の長さをゆれの始まりに使う）
		const float twinkle = 0.78f + 0.22f * std::sin(particle.ageSec * 42.0f + particle.lifeSec * 97.0f);
		const float brightness = remaining * remaining * twinkle;

		// 色の移り変わり：生まれた直後は、粒の色を少し白へ寄せた熱い色 → 粒の色 → 後半は色を深くして、暗く消える
		const XMFLOAT3& base = particle.color;
		const float peak = std::max(base.x, std::max(base.y, base.z));
		const float hot = (1.0f - birth) * HOT_WHITEN_RATIO;
		XMFLOAT3 color(base.x + (peak - base.x) * hot, base.y + (peak - base.y) * hot, base.z + (peak - base.z) * hot);
		if (lifeFraction > COOL_START_FRACTION && peak > 0.0f)
		{
			// 成分を2乗して強い成分だけを残すと、同じ色みのまま濃く暗くなる（燃えさしの色）
			const float cool = (lifeFraction - COOL_START_FRACTION) / (1.0f - COOL_START_FRACTION);
			color.x += (color.x * color.x / peak - color.x) * cool;
			color.y += (color.y * color.y / peak - color.y) * cool;
			color.z += (color.z * color.z / peak - color.z) * cool;
		}

		// 速い粒は、進んできた道のりのぶんだけ後ろへ尾を引かせる
		XMFLOAT3 tail(0.0f, 0.0f, 0.0f);
		const float speed = std::sqrt(particle.velocity.x * particle.velocity.x + particle.velocity.y * particle.velocity.y + particle.velocity.z * particle.velocity.z);
		if (speed > TAIL_MIN_SPEED)
		{
			const float tailScale = std::min(speed * TAIL_SEC, MAX_TAIL_LENGTH) / speed;
			tail = XMFLOAT3(-particle.velocity.x * tailScale, -particle.velocity.y * tailScale, -particle.velocity.z * tailScale);
		}
		world.AddParticle(particle.position, size, XMFLOAT3(color.x * brightness, color.y * brightness, color.z * brightness), tail);
	}
}
