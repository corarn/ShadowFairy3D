#include "game/Enemy.h"
#include <algorithm>
#include <cmath>

namespace
{
	// EnemyKind の並び順と同じ順に書くこと
	const EnemySpec ENEMY_SPECS[] =
	{
		// HP は 9 回目に下げた（100/300/75/200 → 45/150/45/100。持ち主の言葉「敵の体力は少な目で」）。
		// リング 1 回 25 で Basic は 2 回。タイミング打ち（×2.0 = 50）・張りつめの 2 段目（×2.0 = 50）なら 1 回で倒れる（上手い動きの見返りが、目に見える）
		// 速さ  半径   HP   攻撃                                 間隔  範囲   保つ距離
		{ 1.0f, 0.42f, 45,  EnemyAttack::AoeAtSelf,              1.6f, 0.95f, 0.0f },	// Basic
		{ 0.6f, 0.62f, 150, EnemyAttack::AoeAtSelf,              2.2f, 1.45f, 0.0f },	// Tank
		{ 1.3f, 0.42f, 45,  EnemyAttack::BulletAtNearestPlayer,  1.8f, 0.0f,  5.5f },	// Ranged
		// Turret の範囲は 1.1 → 1.8 m（2 体の真ん中をねらう。1.1 だと 2 体が 3.2 m より近いときしか当たらず、ほぼ罰にならなかった。1.8 なら 4.6 m より近いと当たる）
		{ 0.0f, 0.50f, 100, EnemyAttack::AoeAtPlayersMiddle,     2.0f, 1.80f, 0.0f },	// Turret

		// ボス。攻撃は Boss クラスが出すので、ここの攻撃の欄は使わない（いつも SetPassive(true) にして使う）。
		// HP は、リングと弾を当て続けて 2 分くらいで倒せる量
		{ 0.0f, 2.00f, 9000,  EnemyAttack::AoeAtSelf,            0.0f, 0.0f,  0.0f },	// Boss
	};
}

Enemy::Enemy(EnemyKind kind, const Vec2& position)
	: m_kind(kind)
	, m_position(position)
{
	m_maxHp = GetSpec().maxHp;
	m_hp = m_maxHp;
	m_castRemainingSec = GetSpec().castIntervalSec;

	// 出てきた場所から決める。乱数を持たなくても、個体ごとにばらける
	m_animationPhase = position.x * 1.7f + position.y * 2.3f;
}

void Enemy::Update(float deltaSec, const Vec2& target, float targetRadius)
{
	m_hurtElapsedSec += deltaSec;
	m_ageSec += deltaSec;
	if (m_isDying)
	{
		m_deathElapsedSec += deltaSec;
		return;
	}
	if (m_isPassive)
	{
		return;
	}

	const EnemySpec& spec = GetSpec();
	const Vec2 toTarget = target - m_position;
	const float distance = toTarget.Length();

	// 弾を撃つ敵（Ranged）は、2 体を結ぶ線にはさまれている間（Game が SetPinched で教える）は、撃つ準備が止まり、撃てない。
	// 前は「どちらか 1 匹が詰め寄ったら撃てない」だったが、1 匹だけで成り立ち、2 体の位置関係を使っていなかった。
	// はさむ動き（リングを当てる並び）が、そのまま守りになるように変えた
	m_isPressed = (spec.attack == EnemyAttack::BulletAtNearestPlayer) && m_isPinched;
	if (!m_isPressed)
	{
		m_castRemainingSec -= deltaSec;
	}

	// 弾を撃つ敵は、撃つ AIM_SEC 前から「構え」に入る：その間は動かず、構えに入った瞬間に向きを決める（その向きへ撃つ）。
	// 予告が無いと、2 体を同時に見ている人には避けようがなかったため（倒れる原因の大半が、この弾だった）。
	// 撃てない間（m_isPressed）になったら、構えをやめる。撃てるようになったら、構えを最初からやり直す
	if (spec.attack == EnemyAttack::BulletAtNearestPlayer)
	{
		const bool wasAiming = m_isAiming;
		if (m_isPressed)
		{
			m_isAiming = false;
			m_castRemainingSec = std::max(m_castRemainingSec, AIM_SEC);
		}
		else
		{
			m_isAiming = (m_castRemainingSec <= AIM_SEC);
		}
		if (m_isAiming && !wasAiming && distance > 0.0f)
		{
			m_aimDirection = toTarget / distance;
		}
		if (m_isAiming)
		{
			return;
		}
	}

	if (spec.moveSpeed <= 0.0f || distance <= 0.0f)
	{
		return;
	}
	const Vec2 direction = toTarget / distance;
	const float speed = spec.moveSpeed;

	if (spec.preferredDistance > 0.0f)
	{
		// 遠すぎれば近づき、近すぎれば離れる。ちょうどよい距離なら動かない
		const float gap = distance - spec.preferredDistance;
		if (std::abs(gap) > DISTANCE_TOLERANCE)
		{
			m_position += direction * ((gap > 0.0f) ? speed : -speed) * deltaSec;
		}
		return;
	}

	// 体どうしが触れる距離まで来たら止まる。それ以上詰めると重なって見えるため
	if (distance > spec.radius + targetRadius)
	{
		m_position += direction * speed * deltaSec;
	}
}

bool Enemy::NotifyRingTouch(int ringIndex, bool isTouchingNow, int damage)
{
	const bool justTouched = isTouchingNow && !m_wasTouchingRing[ringIndex];
	m_wasTouchingRing[ringIndex] = isTouchingNow;
	if (!justTouched || m_isDying)
	{
		return false;
	}
	TakeDamage(damage);
	return true;
}

void Enemy::TakeDamage(int damage)
{
	m_hp = std::max(m_hp - damage, 0);
	m_hurtElapsedSec = 0.0f;
	if (m_hp == 0)
	{
		// すぐには消さない。しぼむ演出を見せてから Game が消す
		m_isDying = true;
		m_deathElapsedSec = 0.0f;
	}
}

void Enemy::SetPinched(bool isPinched)
{
	m_isPinched = isPinched;
}

bool Enemy::NotifyLineSide(int side)
{
	const bool hasCrossed = (side != 0) && (m_lineSide != 0) && (side != m_lineSide);
	m_lineSide = side;
	return hasCrossed;
}

float Enemy::GetThreadReadySec() const
{
	return m_threadReadySec;
}

void Enemy::SetThreadReadySec(float readySec)
{
	m_threadReadySec = readySec;
}

void Enemy::SetPassive(bool isPassive)
{
	m_isPassive = isPassive;
}

bool Enemy::WantsToCast() const
{
	return !m_isDying && !m_isPassive && !m_isPressed && m_castRemainingSec <= 0.0f;
}

bool Enemy::IsPressed() const
{
	return m_isPressed;
}

void Enemy::ResetCastTimer()
{
	m_castRemainingSec = GetSpec().castIntervalSec;
	m_isAiming = false;
}

float Enemy::GetAimProgress() const
{
	if (!m_isAiming || m_isDying)
	{
		return 0.0f;
	}
	return std::clamp(1.0f - m_castRemainingSec / AIM_SEC, 0.0f, 1.0f);
}

float Enemy::GetCastRemainingSec() const
{
	return m_castRemainingSec;
}

const Vec2& Enemy::GetAimDirection() const
{
	return m_aimDirection;
}

uint32_t Enemy::GetId() const
{
	return m_id;
}

void Enemy::SetId(uint32_t id)
{
	m_id = id;
}

EnemyKind Enemy::GetKind() const
{
	return m_kind;
}

const EnemySpec& Enemy::GetSpec() const
{
	return GetSpec(m_kind);
}

const Vec2& Enemy::GetPosition() const
{
	return m_position;
}

void Enemy::SetPosition(const Vec2& position)
{
	m_position = position;
}

int Enemy::GetHp() const
{
	return m_hp;
}

bool Enemy::IsDying() const
{
	return m_isDying;
}

bool Enemy::IsGone() const
{
	return m_isDying && m_deathElapsedSec >= GetDeathDurationSec();
}

float Enemy::GetHurtProgress() const
{
	return std::min(m_hurtElapsedSec / HURT_DURATION_SEC, 1.0f);
}

float Enemy::GetDeathProgress() const
{
	return m_isDying ? std::min(m_deathElapsedSec / GetDeathDurationSec(), 1.0f) : 0.0f;
}

float Enemy::GetSpawnProgress() const
{
	return std::min(m_ageSec / SPAWN_DURATION_SEC, 1.0f);
}

int Enemy::GetMaxHp() const
{
	return m_maxHp;
}

void Enemy::SetMaxHp(int maxHp)
{
	m_maxHp = maxHp;
	m_hp = maxHp;
}

float Enemy::GetDeathDurationSec() const
{
	return (m_kind == EnemyKind::Boss) ? BOSS_DEATH_DURATION_SEC : DEATH_DURATION_SEC;
}

float Enemy::GetAnimationPhase() const
{
	return m_animationPhase;
}

const EnemySpec& Enemy::GetSpec(EnemyKind kind)
{
	return ENEMY_SPECS[static_cast<int>(kind)];
}
