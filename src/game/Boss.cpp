#include "game/Boss.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
	// 攻撃の順番。決まった順でくり返すので、何度も挑めば次に来るものを覚えられる。
	// 段階 1 は「ボスのどちら側が危ないか」を見る攻撃だけ。段階 2 からは、2体の位置関係を問うギミックが混ざる
	const BossAttack PHASE_1_TIMELINE[] =
	{
		BossAttack::Punch, BossAttack::Bite, BossAttack::CleaveRight, BossAttack::TailSweep,
		BossAttack::BodySlam, BossAttack::Punch, BossAttack::CleaveLeft, BossAttack::RoarRing,
	};
	const BossAttack PHASE_2_TIMELINE[] =
	{
		BossAttack::Charge, BossAttack::CheeseRain, BossAttack::Stack, BossAttack::Spread,
		BossAttack::Bite, BossAttack::Towers, BossAttack::TailSweep, BossAttack::BodySlam,
		BossAttack::RoarRing, BossAttack::CleaveRight, BossAttack::Charge, BossAttack::CheeseRain,
		BossAttack::Punch, BossAttack::CleaveLeft,
	};

	// 予備動作の秒数（段階 1 のとき）。並び順は BossAttack と同じにすること。
	// 見てから動けば間に合う長さにしてある。ギミック（集合・色あわせ）は、移動に時間がかかるぶん長い
	const float CAST_SECONDS[static_cast<int>(BossAttack::Count)] =
	{
		0.0f,	// None
		1.6f,	// Punch
		1.9f,	// Bite
		2.1f,	// TailSweep
		2.2f,	// CleaveRight
		2.2f,	// CleaveLeft
		2.4f,	// BodySlam
		2.3f,	// RoarRing
		2.1f,	// Charge
		1.4f,	// CheeseRain
		3.6f,	// Stack
		2.2f,	// Spread
		5.0f,	// Towers（4.2 → 5.0。むずかしいの最後の段階では 2.2 秒まで縮み、ボスの体をよけて反対側へ回るのに 2 秒かかるので、気づいてから間に合わなかった）
		7.0f,	// BigRoar
	};

	// 0→1 へ、最初と最後がゆるやかな S 字で進むカーブ
	float SmoothStep(float t)
	{
		const float clamped = std::clamp(t, 0.0f, 1.0f);
		return clamped * clamped * (3.0f - 2.0f * clamped);
	}
}

void Boss::Start(float arenaRadius, float castScale, int barrierHitCount)
{
	m_arenaRadius = arenaRadius;
	m_castScale = castScale;
	m_barrierHitCount = barrierHitCount;
	m_attack = BossAttack::None;
	m_position = Vec2(0.0f, 1.5f);
	m_facing = Vec2(0.0f, -1.0f);
	m_phase = 0;
	m_timelineIndex = 0;
	m_targetPlayer = 0;
	m_barrierRemaining = 0;
	m_hasLanded = false;
	m_moveFrom = m_position;
	m_moveTo = m_position;
	m_zones.clear();
	m_resolvedZones.clear();
	m_hits.clear();
	m_events.clear();
	ChangeState(BossState::Intro, INTRO_SEC);
}

void Boss::Stop()
{
	m_state = BossState::Inactive;
	m_attack = BossAttack::None;
	m_zones.clear();
	m_resolvedZones.clear();
	m_hits.clear();
	m_events.clear();
}

void Boss::Update(float deltaSec, const Vec2 playerPositions[PLAYER_COUNT], float hpRatio, Random& random)
{
	m_resolvedZones.clear();
	m_hits.clear();
	m_events.clear();
	if (m_state == BossState::Inactive || m_state == BossState::Defeated)
	{
		return;
	}

	m_stateElapsedSec += deltaSec;
	const bool isStateOver = (m_stateElapsedSec >= m_stateDurationSec);

	switch (m_state)
	{
	case BossState::Intro:
		// 落ちてきて、着地した瞬間にほえる
		if (!m_hasLanded && GetStateProgress() >= INTRO_LANDING_RATIO)
		{
			m_hasLanded = true;
			AddEvent(GameEventKind::BossLanded, m_position, SLAM_RADIUS);
			AddEvent(GameEventKind::BossRoared, m_position);
		}
		if (isStateOver)
		{
			ChangeState(BossState::Idle, IDLE_SEC);
		}
		break;

	case BossState::Idle:
		// 攻撃の合間は、近いほうの猫を向く
		m_facing = DirectionTo(playerPositions[FindNearestPlayer(playerPositions)]);
		if (isStateOver)
		{
			BeginNextAttack(playerPositions, hpRatio, random);
		}
		break;

	case BossState::Casting:
		// のしかかりは、しゃがんだ後、空中にいる間に舞台の真ん中へ移る
		if (m_attack == BossAttack::BodySlam)
		{
			const float air = (GetStateProgress() - SLAM_CROUCH_RATIO) / (1.0f - SLAM_CROUCH_RATIO);
			m_position = Vec2::Lerp(m_moveFrom, m_moveTo, SmoothStep(air));
		}
		if (isStateOver)
		{
			FinishCast(playerPositions, random);
		}
		break;

	case BossState::Recovering:
		// とっしんは、予告が埋まった直後に一気に走り抜ける
		if (m_attack == BossAttack::Charge)
		{
			constexpr float DASH_RATIO = 0.4f;
			m_position = Vec2::Lerp(m_moveFrom, m_moveTo, SmoothStep(GetStateProgress() / DASH_RATIO));
		}
		if (isStateOver)
		{
			m_attack = BossAttack::None;
			ChangeState(BossState::Idle, IDLE_SEC * GetSpeedScale());
		}
		break;

	case BossState::Stunned:
		if (isStateOver)
		{
			m_attack = BossAttack::None;
			ChangeState(BossState::Idle, IDLE_SEC * GetSpeedScale());
		}
		break;

	default:
		break;
	}

	UpdateZones(deltaSec, playerPositions);
}

void Boss::NotifyRingHit()
{
	if (m_state != BossState::Casting || m_attack != BossAttack::BigRoar || m_barrierRemaining <= 0)
	{
		return;
	}

	m_barrierRemaining--;
	if (m_barrierRemaining == 0)
	{
		// 止めた。ボスはしばらく動けなくなり、そのまま次の段階へ進む
		AddEvent(GameEventKind::BossBroken, m_position);
		m_phase = std::min(m_phase + 1, PHASE_COUNT - 1);

		// 攻撃の順番を最初に戻すのは、2 つ目の段階に入るときだけ。3 つ目の段階は、2 つ目の続きから出す
		// （毎回戻すと、3 つ目の段階が 2 つ目と同じ出だしのくり返しになり、表の後ろ半分の攻撃がほとんど出なかった）
		if (m_phase == 1)
		{
			m_timelineIndex = 0;
		}
		ChangeState(BossState::Stunned, STUN_SEC);
	}
}

void Boss::NotifyDefeated()
{
	if (m_state == BossState::Inactive || m_state == BossState::Defeated)
	{
		return;
	}
	m_zones.clear();
	m_attack = BossAttack::None;
	ChangeState(BossState::Defeated, 0.0f);
}

bool Boss::IsActive() const
{
	return m_state != BossState::Inactive;
}

bool Boss::IsAirborne() const
{
	if (m_state == BossState::Intro)
	{
		return !m_hasLanded;
	}
	return m_state == BossState::Casting && m_attack == BossAttack::BodySlam && GetStateProgress() > SLAM_CROUCH_RATIO;
}

BossState Boss::GetState() const
{
	return m_state;
}

BossAttack Boss::GetAttack() const
{
	return m_attack;
}

const Vec2& Boss::GetPosition() const
{
	return m_position;
}

const Vec2& Boss::GetFacing() const
{
	return m_facing;
}

int Boss::GetPhase() const
{
	return m_phase;
}

float Boss::GetStateProgress() const
{
	if (m_stateDurationSec <= 0.0f)
	{
		return 1.0f;
	}
	return std::min(m_stateElapsedSec / m_stateDurationSec, 1.0f);
}

int Boss::GetBarrierRemaining() const
{
	return m_barrierRemaining;
}

const std::vector<BossZone>& Boss::GetZones() const
{
	return m_zones;
}

const std::vector<BossZone>& Boss::GetResolvedZones() const
{
	return m_resolvedZones;
}

const std::vector<BossHit>& Boss::GetHits() const
{
	return m_hits;
}

const std::vector<GameEvent>& Boss::GetEvents() const
{
	return m_events;
}

bool Boss::IsInside(const BossZone& zone, const Vec2& point)
{
	const Vec2 offset = point - zone.center;
	const float distance = offset.Length();

	switch (zone.shape)
	{
	case ZoneShape::Circle:
		return distance <= zone.radius;

	case ZoneShape::Donut:
		return distance >= zone.innerRadius && distance <= zone.radius;

	case ZoneShape::Sector:
	{
		if (distance > zone.radius)
		{
			return false;
		}
		// 中心そのものにいるときは、向きが決まらないので「中」とする
		if (distance <= 0.0f)
		{
			return true;
		}
		// 内積は「2つの向きがどれだけ同じか」。開きの角度の cos より大きければ、扇の中にいる
		return zone.direction.Dot(offset / distance) >= std::cos(zone.halfAngleRad);
	}

	case ZoneShape::Rect:
	{
		// 長い辺の方向にどれだけ進んだ所か（along）と、そこから横にどれだけずれているか（across）に分ける
		const float along = offset.Dot(zone.direction);
		const float across = offset.x * zone.direction.y - offset.y * zone.direction.x;
		return along >= 0.0f && along <= zone.radius && std::abs(across) <= zone.halfWidth;
	}
	}
	return false;
}

float Boss::GetCastSec(BossAttack attack)
{
	return CAST_SECONDS[static_cast<int>(attack)];
}

void Boss::ChangeState(BossState state, float durationSec)
{
	m_state = state;
	m_stateElapsedSec = 0.0f;
	m_stateDurationSec = durationSec;
}

void Boss::BeginNextAttack(const Vec2 playerPositions[PLAYER_COUNT], float hpRatio, Random& random)
{
	// HP が決まった割合まで減っていたら、順番を止めて「ため咆哮」をはさむ（段階の変わり目）
	if (m_phase < PHASE_COUNT - 1 && hpRatio <= PHASE_HP_RATIOS[m_phase])
	{
		// ため咆哮は、2体でボスをはさんでリングを当てて止める。壁ぎわにいると後ろへ回り込めないので、
		// 真ん中から離れていたら、先に「のしかかり」で真ん中へ戻らせてから始める
		const bool isNearCenter = (m_position.Length() <= BIG_ROAR_MAX_DISTANCE_FROM_CENTER);
		BeginAttack(isNearCenter ? BossAttack::BigRoar : BossAttack::BodySlam, playerPositions, random);
		return;
	}

	const bool isFirstPhase = (m_phase == 0);
	const BossAttack* timeline = isFirstPhase ? PHASE_1_TIMELINE : PHASE_2_TIMELINE;
	const int timelineCount = static_cast<int>(isFirstPhase ? std::size(PHASE_1_TIMELINE) : std::size(PHASE_2_TIMELINE));
	BeginAttack(timeline[m_timelineIndex % timelineCount], playerPositions, random);
	m_timelineIndex++;
}

void Boss::BeginAttack(BossAttack attack, const Vec2 playerPositions[PLAYER_COUNT], Random& random)
{
	m_attack = attack;
	m_targetPlayer = 1 - m_targetPlayer;

	const int nearestPlayer = FindNearestPlayer(playerPositions);
	const int farthestPlayer = 1 - nearestPlayer;
	const Vec2& target = playerPositions[m_targetPlayer];

	// ため咆哮だけは、段階が進んでも短くしない（リングを当てる時間が足りなくなるため）
	const float castSec = GetCastSec(attack) * ((attack == BossAttack::BigRoar) ? 1.0f : GetSpeedScale() * m_castScale);

	// ここから下で足した予告に、後で「どの攻撃のものか」を書き込むため、今の数を覚えておく
	const size_t firstNewZone = m_zones.size();

	switch (attack)
	{
	case BossAttack::Punch:
		// 近いほうの猫の「今いる場所」を狙う。段階 2 からは、もう片方も少し遅れてなぐる
		m_facing = DirectionTo(playerPositions[nearestPlayer]);
		AddDangerCircle(playerPositions[nearestPlayer], PUNCH_RADIUS, castSec, LIGHT_DAMAGE);
		if (m_phase >= 1)
		{
			constexpr float SECOND_PUNCH_DELAY_SEC = 0.45f;
			AddDangerCircle(playerPositions[farthestPlayer], PUNCH_RADIUS, castSec + SECOND_PUNCH_DELAY_SEC, LIGHT_DAMAGE);
		}
		break;

	case BossAttack::Bite:
		m_facing = DirectionTo(target);
		AddDangerSector(m_facing, BITE_HALF_ANGLE_RAD, BITE_RADIUS, castSec, LIGHT_DAMAGE);
		break;

	case BossAttack::TailSweep:
		// 尻尾は後ろにあるので、向いている方の反対側が危ない
		m_facing = DirectionTo(target);
		AddDangerSector(m_facing * -1.0f, TAIL_HALF_ANGLE_RAD, TAIL_RADIUS, castSec, LIGHT_DAMAGE);
		break;

	case BossAttack::CleaveRight:
	case BossAttack::CleaveLeft:
	{
		// 向いている方（x, y）を右へ 90 度回すと（y, -x）。これがボスから見た「右」
		m_facing = DirectionTo(target);
		const Vec2 right(m_facing.y, -m_facing.x);
		const Vec2 side = (attack == BossAttack::CleaveRight) ? right : right * -1.0f;
		AddDangerSector(side, CLEAVE_HALF_ANGLE_RAD, WHOLE_ARENA_RADIUS, castSec, LIGHT_DAMAGE);
		break;
	}

	case BossAttack::BodySlam:
		// 舞台の真ん中へ跳ぶ。とっしんで端へ行っても、これで真ん中へ戻ってくる
		m_moveFrom = m_position;
		m_moveTo = Vec2(0.0f, 0.0f);
		AddDangerCircle(m_moveTo, SLAM_RADIUS, castSec, HEAVY_DAMAGE);
		break;

	case BossAttack::RoarRing:
	{
		BossZone zone;
		zone.shape = ZoneShape::Donut;
		zone.center = m_position;
		zone.innerRadius = ROAR_RING_INNER_RADIUS;
		zone.radius = WHOLE_ARENA_RADIUS;
		zone.durationSec = castSec;
		zone.damage = LIGHT_DAMAGE;
		m_zones.push_back(zone);
		break;
	}

	case BossAttack::Charge:
	{
		// 遠いほうの猫へ向かって走る。壁の手前で止まる
		m_facing = DirectionTo(playerPositions[farthestPlayer]);
		m_moveFrom = m_position;

		// 壁（の少し手前の円）に着くまでの距離を出す。
		// 今の場所 p から、向き d へ t だけ進んだ点が、半径 limit の円の上に来る t を解く（|p + t d| = limit の二次方程式）
		const float limit = m_arenaRadius - CHARGE_STOP_MARGIN;
		const float along = m_position.x * m_facing.x + m_position.y * m_facing.y;
		const float discriminant = along * along - (m_position.LengthSquared() - limit * limit);
		const float travel = (discriminant > 0.0f) ? (-along + std::sqrt(discriminant)) : 0.0f;
		m_moveTo = ClampInsideArena(m_position + m_facing * std::max(travel, 0.0f), CHARGE_STOP_MARGIN);

		BossZone zone;
		zone.shape = ZoneShape::Rect;
		zone.center = m_position;
		zone.direction = m_facing;
		zone.radius = WHOLE_ARENA_RADIUS;
		zone.halfWidth = CHARGE_HALF_WIDTH;
		zone.durationSec = castSec;
		zone.damage = HEAVY_DAMAGE;
		m_zones.push_back(zone);
		break;
	}

	case BossAttack::CheeseRain:
		// 投げ終わってから落ちてくるので、予告は予備動作が終わったときに出す
		m_facing = DirectionTo(target);
		break;

	case BossAttack::Stack:
	{
		// 遠いほうの猫に付ける。近いほうが、そこまで行かないといけない
		BossZone zone;
		zone.rule = ZoneRule::Stack;
		zone.ownerPlayer = farthestPlayer;
		zone.center = playerPositions[farthestPlayer];
		zone.radius = STACK_RADIUS;
		zone.durationSec = castSec;
		zone.damage = HEAVY_DAMAGE;
		m_zones.push_back(zone);
		break;
	}

	case BossAttack::Spread:
		for (int i = 0; i < PLAYER_COUNT; i++)
		{
			BossZone zone;
			zone.rule = ZoneRule::Spread;
			zone.ownerPlayer = i;
			zone.center = playerPositions[i];
			zone.radius = SPREAD_RADIUS;
			zone.durationSec = castSec;
			zone.damage = HEAVY_DAMAGE;
			m_zones.push_back(zone);
		}
		break;

	case BossAttack::Towers:
	{
		// それぞれの円を「相手のいる辺り」に置く。2体が場所を入れ替えないと入れない
		Vec2 centers[PLAYER_COUNT];
		for (int i = 0; i < PLAYER_COUNT; i++)
		{
			constexpr float SCATTER = 1.5f;
			const Vec2 scatter(random.NextRange(-SCATTER, SCATTER), random.NextRange(-SCATTER, SCATTER));
			centers[i] = ClampInsideArena(playerPositions[1 - i] + scatter, TOWER_RADIUS);

			// ボスの体の中に出ると入れないので、近すぎたら外へ押し出す
			const Vec2 fromBoss = centers[i] - m_position;
			if (fromBoss.Length() < TOWER_MIN_DISTANCE_FROM_BOSS)
			{
				const Vec2 outward = (fromBoss.LengthSquared() > 0.0f) ? fromBoss.Normalized() : Vec2(1.0f, 0.0f);
				centers[i] = ClampInsideArena(m_position + outward * TOWER_MIN_DISTANCE_FROM_BOSS, TOWER_RADIUS);
			}
		}

		// 2つの円が重なると、どちらに入ればよいか分からない。重なっていたら横へ離す
		const float minSeparation = TOWER_RADIUS * 2.0f + 0.6f;
		if (Vec2::Distance(centers[0], centers[1]) < minSeparation)
		{
			const float shift = (centers[1].x >= centers[0].x) ? minSeparation : -minSeparation;
			centers[1] = ClampInsideArena(Vec2(centers[0].x + shift, centers[1].y), TOWER_RADIUS);
		}

		for (int i = 0; i < PLAYER_COUNT; i++)
		{
			BossZone zone;
			zone.rule = ZoneRule::Tower;
			zone.ownerPlayer = i;
			zone.center = centers[i];
			zone.radius = TOWER_RADIUS;
			zone.durationSec = castSec;
			zone.damage = HEAVY_DAMAGE;
			m_zones.push_back(zone);
		}
		break;
	}

	case BossAttack::BigRoar:
		m_barrierRemaining = m_barrierHitCount;
		AddEvent(GameEventKind::BossRoared, m_position);
		break;

	default:
		break;
	}

	for (size_t i = firstNewZone; i < m_zones.size(); i++)
	{
		m_zones[i].attack = attack;
	}

	ChangeState(BossState::Casting, castSec);
	AddEvent(GameEventKind::BossCastStarted, m_position);
}

void Boss::FinishCast(const Vec2 playerPositions[PLAYER_COUNT], Random& random)
{
	switch (m_attack)
	{
	case BossAttack::BodySlam:
		m_position = m_moveTo;
		AddEvent(GameEventKind::BossLanded, m_position, SLAM_RADIUS);
		break;

	case BossAttack::CheeseRain:
		AddCheeseRain(playerPositions, random);
		break;

	case BossAttack::BigRoar:
		// ここまで来たということは、リングで止められなかった。舞台のどこにいても当たる
		m_hits.push_back({ BIG_ROAR_DAMAGE, Vec2::Lerp(playerPositions[0], playerPositions[1], 0.5f), BossAttack::BigRoar });
		AddEvent(GameEventKind::BossStruck, m_position, WHOLE_ARENA_RADIUS);
		m_barrierRemaining = 0;
		m_phase = std::min(m_phase + 1, PHASE_COUNT - 1);

		// 攻撃の順番を最初に戻すのは、2 つ目の段階に入るときだけ。3 つ目の段階は、2 つ目の続きから出す
		// （毎回戻すと、3 つ目の段階が 2 つ目と同じ出だしのくり返しになり、表の後ろ半分の攻撃がほとんど出なかった）
		if (m_phase == 1)
		{
			m_timelineIndex = 0;
		}
		break;

	default:
		break;
	}

	ChangeState(BossState::Recovering, RECOVER_SEC * GetSpeedScale());
}

void Boss::UpdateZones(float deltaSec, const Vec2 playerPositions[PLAYER_COUNT])
{
	for (size_t i = 0; i < m_zones.size(); )
	{
		BossZone& zone = m_zones[i];
		const bool wasWaiting = (zone.elapsedSec < 0.0f);
		zone.elapsedSec += deltaSec;

		// 持ち主のいる予告は、猫に付いて動く。
		// ・集合と散開：埋まるまでずっと付いていく
		// ・チーズ（Danger で持ち主あり）：出てきた瞬間の居場所に落ちる。その後は動かない
		if (zone.ownerPlayer != BossZone::NO_OWNER)
		{
			const bool followsOwner = (zone.rule == ZoneRule::Stack || zone.rule == ZoneRule::Spread);
			const bool hasJustAppeared = (zone.rule == ZoneRule::Danger && wasWaiting && zone.elapsedSec >= 0.0f);
			if (followsOwner || hasJustAppeared)
			{
				zone.center = playerPositions[zone.ownerPlayer];
			}
		}

		// 危ない所に、1度でも猫が入っていたかを覚えておく。
		// 場所を動かした「後」で調べること（猫を狙うチーズは、出てきた瞬間に猫の足元へ動く。動かす前に調べると、入っていたことを見落とす）
		if (zone.rule == ZoneRule::Danger && zone.elapsedSec >= 0.0f && !zone.hadPlayerInside)
		{
			zone.hadPlayerInside = IsInside(zone, playerPositions[0]) || IsInside(zone, playerPositions[1]);
		}

		if (zone.elapsedSec < zone.durationSec)
		{
			i++;
			continue;
		}

		ResolveZone(zone, playerPositions);
		m_resolvedZones.push_back(zone);
		m_zones.erase(m_zones.begin() + static_cast<std::ptrdiff_t>(i));
	}
}

void Boss::ResolveZone(BossZone& zone, const Vec2 playerPositions[PLAYER_COUNT])
{
	switch (zone.rule)
	{
	case ZoneRule::Danger:
		// 2体とも入っていても、減らすのは1回ぶん（ほかの敵の範囲攻撃と同じ決まり）
		zone.wasAvoided = true;
		for (int i = 0; i < PLAYER_COUNT; i++)
		{
			if (IsInside(zone, playerPositions[i]))
			{
				zone.wasAvoided = false;
				m_hits.push_back({ zone.damage, playerPositions[i], zone.attack });
				break;
			}
		}
		AddEvent(GameEventKind::BossStruck, zone.center, zone.radius);

		// 中にいたのに、攻撃が出る前に逃げきった。予告の真ん中に近かったほうの猫の所で、ごほうびを出す
		if (zone.wasAvoided && zone.hadPlayerInside)
		{
			const float distanceSq0 = (playerPositions[0] - zone.center).LengthSquared();
			const float distanceSq1 = (playerPositions[1] - zone.center).LengthSquared();
			AddEvent(GameEventKind::Dodged, playerPositions[(distanceSq0 <= distanceSq1) ? 0 : 1]);
		}
		break;

	case ZoneRule::Stack:
		// もう片方の猫が同じ円に入っていれば、2体で受け止めたことになってダメージなし
		zone.wasAvoided = IsInside(zone, playerPositions[1 - zone.ownerPlayer]);
		if (!zone.wasAvoided)
		{
			m_hits.push_back({ zone.damage, playerPositions[zone.ownerPlayer], zone.attack });
		}
		AddEvent(zone.wasAvoided ? GameEventKind::BossGimmickCleared : GameEventKind::BossStruck, zone.center, zone.radius);
		break;

	case ZoneRule::Spread:
		// 円は2体ぶん出ているが、結果はどちらも同じ（近すぎたかどうか）。ダメージと音は、片方の円でだけ出す
		zone.wasAvoided = !IsInside(zone, playerPositions[1 - zone.ownerPlayer]);
		if (zone.ownerPlayer == 0)
		{
			if (!zone.wasAvoided)
			{
				m_hits.push_back({ zone.damage, playerPositions[0], zone.attack });
			}
			AddEvent(zone.wasAvoided ? GameEventKind::BossGimmickCleared : GameEventKind::BossStruck, zone.center, zone.radius);
		}
		break;

	case ZoneRule::Tower:
		zone.wasAvoided = IsInside(zone, playerPositions[zone.ownerPlayer]);
		if (!zone.wasAvoided)
		{
			m_hits.push_back({ zone.damage, playerPositions[zone.ownerPlayer], zone.attack });
		}
		AddEvent(zone.wasAvoided ? GameEventKind::BossGimmickCleared : GameEventKind::BossStruck, zone.center, zone.radius);
		break;
	}
}

void Boss::AddDangerCircle(const Vec2& center, float radius, float durationSec, int damage)
{
	BossZone zone;
	zone.center = center;
	zone.radius = radius;
	zone.durationSec = durationSec;
	zone.damage = damage;
	m_zones.push_back(zone);
}

void Boss::AddDangerSector(const Vec2& direction, float halfAngleRad, float radius, float durationSec, int damage)
{
	BossZone zone;
	zone.shape = ZoneShape::Sector;
	zone.center = m_position;
	zone.direction = direction;
	zone.halfAngleRad = halfAngleRad;
	zone.radius = radius;
	zone.durationSec = durationSec;
	zone.damage = damage;
	m_zones.push_back(zone);
}

void Boss::AddCheeseRain(const Vec2 playerPositions[PLAYER_COUNT], Random& random)
{
	for (int i = 0; i < CHEESE_COUNT; i++)
	{
		BossZone zone;
		zone.radius = CHEESE_RADIUS;
		zone.durationSec = CHEESE_FALL_SEC;
		zone.damage = LIGHT_DAMAGE;
		zone.hasFallingCheese = true;
		zone.attack = BossAttack::CheeseRain;

		// 少しずつ時間をずらして落とす
		zone.elapsedSec = -CHEESE_INTERVAL_SEC * static_cast<float>(i);

		// 3個に1個は猫を狙い（黒猫・白猫を交互に）、残りはでたらめな場所に落とす。
		// 狙うものは「出てきた瞬間に猫がいた場所」に落ちるので、止まっていると当たり、動き続ければ当たらない
		constexpr int TARGETED_EVERY = 3;
		if (i % TARGETED_EVERY == 0)
		{
			zone.ownerPlayer = (i / TARGETED_EVERY) % PLAYER_COUNT;
			zone.center = playerPositions[zone.ownerPlayer];
		}
		else
		{
			// 円の中に、かたよりなく落とす（半径に平方根を掛けないと、真ん中に集まってしまう）
			constexpr float TWO_PI = 6.2831853f;
			const float angle = random.NextRange(0.0f, TWO_PI);
			const float distance = (m_arenaRadius - CHEESE_RADIUS) * std::sqrt(random.NextFloat());
			zone.center = Vec2(std::cos(angle) * distance, std::sin(angle) * distance);
		}
		m_zones.push_back(zone);
	}
}

void Boss::AddEvent(GameEventKind kind, const Vec2& position, float radius)
{
	m_events.push_back({ kind, position, radius });
}

int Boss::FindNearestPlayer(const Vec2 playerPositions[PLAYER_COUNT]) const
{
	const float distanceSq0 = (playerPositions[0] - m_position).LengthSquared();
	const float distanceSq1 = (playerPositions[1] - m_position).LengthSquared();
	return (distanceSq0 <= distanceSq1) ? 0 : 1;
}

Vec2 Boss::DirectionTo(const Vec2& target) const
{
	// 真上に重なっていると向きが決まらないので、今の向きのままにする
	const Vec2 direction = (target - m_position).Normalized();
	return (direction.LengthSquared() > 0.0f) ? direction : m_facing;
}

Vec2 Boss::ClampInsideArena(const Vec2& position, float margin) const
{
	const float limit = m_arenaRadius - margin;
	const float distance = position.Length();
	return (distance > limit) ? position * (limit / distance) : position;
}

float Boss::GetSpeedScale() const
{
	return 1.0f - PHASE_SPEED_STEP * static_cast<float>(m_phase);
}
