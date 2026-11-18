#include "game/SpawnDirector.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
	constexpr int DIFFICULTY_COUNT = static_cast<int>(Difficulty::Count);

	// 段階ごとの決まり。段階は「時間」ではなく「レベル」で進む（持ち主の言葉「時間ではなくスキルで決めてほしい」）。
	// 速く倒す人ほど早く次の敵に会い（待たされて飽きない）、倒すのが遅い人は、スキルが整う前に敵だけ強くなることが無い
	struct PhaseSpec
	{
		int waveSize;		// 1 つの波で出す数
		int tankCap;		// 同時にいてよい数（0 なら、まだ出さない）
		int rangedCap;
		int turretCap;
	};
	const PhaseSpec PHASE_SPECS[SpawnDirector::PHASE_COUNT] =
	{
		//  波   Tank Ranged Turret
		// 波の大きさは 4/5/6/7/8 → 5/6/8/9/10（敵が 0～1 体の時間が広場の 14%、息つぎが 34% あり、
		// 「画面がさびしい・待たされる」時間が長すぎた。ふつうの腕前のボットが広場で減らす HP は 1.9 しか無く、余裕があった）
		{   5,   0,   0,     0 },	// 1: Basic だけ（Lv 0～1）
		{   6,   1,   0,     0 },	// 2: ＋Tank（Lv 2）
		{   8,   1,   1,     0 },	// 3: ＋Ranged（Lv 3～4。初めて出る段階は 1 体ずつ覚えさせる）
		{   9,   1,   1,     1 },	// 4: ＋Turret（Lv 5～6。新しい Turret と同時に、弾の敵を 2 体にしない）
		{  10,   2,   2,     2 },	// 5: 全部混ぜる（Lv 7）
	};

	// レベル（0～8）ごとの段階
	constexpr int PHASE_BY_LEVEL[] = { 1, 1, 2, 3, 3, 4, 4, 5, 5 };

	// 難しさごとの数値。並び順は Difficulty と同じにすること
	struct DirectorSpec
	{
		float breatherSec;		// 波と波の間の息つぎ（何も出さない秒数）
		float waveMaxSec;		// 前の波を倒しきれなくても、これだけたったら次の波を出す
		int maxAlive;			// 同時にいてよい数の上限（波で出すときも超えない）
		int extraRangedCap;		// Ranged が出る段階（3 から）で、Ranged の上限に足す数（最低 1 体）
		int waveSizeBonus;		// 波の大きさに足す数
	};
	const DirectorSpec DIRECTOR_SPECS[DIFFICULTY_COUNT] =
	{
		// 息つぎは 2.8 / 2.2 / 2.0 → 1.8 / 1.0 / 0.8 秒、同時にいてよい数は 7 / 10 / 12 → 9 / 12 / 14（上と同じ理由）
		{ 1.8f, 16.0f,  9, -1, -1 },	// Easy
		{ 1.0f, 13.0f, 12, -1,  0 },	// Normal
		{ 0.8f, 10.0f, 14,  1,  1 },	// Hard
	};

	constexpr float TWO_PI = 6.2831853f;

	const DirectorSpec& GetSpec(Difficulty difficulty)
	{
		return DIRECTOR_SPECS[static_cast<int>(difficulty)];
	}
}

void SpawnDirector::Reset(Difficulty difficulty, float arenaRadius)
{
	m_difficulty = difficulty;
	m_arenaRadius = arenaRadius;
	m_phase = 1;
	m_isStopped = false;
	m_breatherRemainingSec = FIRST_WAVE_DELAY_SEC;
	m_waveElapsedSec = 0.0f;
	m_waveCount = 0;
}

void SpawnDirector::Stop()
{
	m_isStopped = true;
}

int SpawnDirector::GetPhaseForLevel(int level)
{
	const int last = static_cast<int>(std::size(PHASE_BY_LEVEL)) - 1;
	return PHASE_BY_LEVEL[std::clamp(level, 0, last)];
}

void SpawnDirector::Update(float deltaSec, int level, const int livingByKind[], const Vec2& player1, const Vec2& player2,
	Random& random, std::vector<SpawnOrder>& orders)
{
	if (m_isStopped)
	{
		return;
	}

	// レベルで段階を進める（戻ることはない）
	m_phase = std::max(m_phase, GetPhaseForLevel(level));

	int livingCount = 0;
	for (int i = 0; i < FIELD_KIND_COUNT; i++)
	{
		livingCount += livingByKind[i];
	}

	// 息つぎの最中：何も出さない。終わった瞬間に、次の波
	if (m_breatherRemainingSec > 0.0f)
	{
		// 1 体も残っていなければ、息つぎを短くする（何もいない時間を、待たされる時間にしない）
		if (livingCount == 0)
		{
			m_breatherRemainingSec = std::min(m_breatherRemainingSec, EMPTY_BREATHER_SEC);
		}
		m_breatherRemainingSec -= deltaSec;
		if (m_breatherRemainingSec <= 0.0f)
		{
			m_breatherRemainingSec = 0.0f;
			SpawnWave(livingCount, livingByKind, player1, player2, random, orders);
			m_waveElapsedSec = 0.0f;
		}
		return;
	}

	// 波の最中：残りが少なくなったか、長くかかりすぎたら、息つぎに入る
	m_waveElapsedSec += deltaSec;
	if (livingCount <= GetWaveTriggerLeft() || m_waveElapsedSec >= GetSpec(m_difficulty).waveMaxSec)
	{
		m_breatherRemainingSec = GetSpec(m_difficulty).breatherSec;
	}
}

void SpawnDirector::SpawnWave(int livingCount, const int livingByKind[], const Vec2& player1, const Vec2& player2, Random& random,
	std::vector<SpawnOrder>& orders)
{
	const int size = std::min(GetWaveSize(), GetMaxAlive() - livingCount);
	if (size <= 0)
	{
		return;
	}
	m_waveCount++;

	// 同じ波の中でも、種類ごとの上限を守るよう、出すと決めた分を数えに足しながら選ぶ
	int counted[FIELD_KIND_COUNT] = {};
	for (int i = 0; i < FIELD_KIND_COUNT; i++)
	{
		counted[i] = livingByKind[i];
	}

	// 形の候補。砲台の向かい合わせは、出せる段階で、Turret がいないときだけ
	Formation candidates[static_cast<int>(Formation::Count)];
	uint32_t candidateCount = 0;
	candidates[candidateCount++] = Formation::Pincer;
	candidates[candidateCount++] = Formation::Encircle;
	candidates[candidateCount++] = Formation::Column;
	const bool canTurretFace = (m_phase >= TURRET_FORMATION_FIRST_PHASE) && (counted[static_cast<int>(EnemyKind::Turret)] == 0);

	// 段階が上がると、2 つの形を重ねる（1 つ目は 6 割、残りを 2 つ目）。2 つ目は 1 つ目と違う形にする
	const bool isLayered = (m_phase >= LAYERED_WAVE_FIRST_PHASE) && (size >= 4);
	const int mainCount = isLayered ? static_cast<int>(std::lround(static_cast<float>(size) * LAYERED_MAIN_RATIO)) : size;
	const uint32_t mainIndex = random.NextIndex(candidateCount);
	AddFormation(candidates[mainIndex], mainCount, counted, player1, player2, random, orders);
	if (!isLayered)
	{
		return;
	}
	const int restCount = size - mainCount;

	// 1 つ目の形の中で Turret が選ばれていたら、向かい合わせは足さない（1 つ目を置く前の数だけで決めると、
	// 1 つ目の Turret に向かい合わせの 2 体が足されて、上限 2 体のはずが 3～4 体になった）
	if (canTurretFace && counted[static_cast<int>(EnemyKind::Turret)] == 0 && restCount >= 2)
	{
		AddFormation(Formation::TurretFace, 2, counted, player1, player2, random, orders);
		if (restCount > 2)
		{
			AddFormation(Formation::Pincer, restCount - 2, counted, player1, player2, random, orders);
		}
		return;
	}
	const uint32_t secondIndex = (mainIndex + 1 + random.NextIndex(candidateCount - 1)) % candidateCount;
	AddFormation(candidates[secondIndex], restCount, counted, player1, player2, random, orders);
}

EnemyKind SpawnDirector::ChooseKind(const int livingByKind[], Random& random) const
{
	// 混ぜられる種類のうち、上限に達していないものを並べる。半分くらいの割合でその中から 1 つ、残りは Basic
	EnemyKind candidates[FIELD_KIND_COUNT];
	uint32_t candidateCount = 0;
	for (const EnemyKind kind : { EnemyKind::Tank, EnemyKind::Ranged, EnemyKind::Turret })
	{
		if (livingByKind[static_cast<int>(kind)] < GetKindCap(kind))
		{
			candidates[candidateCount] = kind;
			candidateCount++;
		}
	}
	if (candidateCount == 0 || random.NextFloat() >= SPECIAL_KIND_CHANCE)
	{
		return EnemyKind::Basic;
	}
	return candidates[random.NextIndex(candidateCount)];
}

void SpawnDirector::AddFormation(Formation formation, int count, int counted[], const Vec2& player1, const Vec2& player2, Random& random,
	std::vector<SpawnOrder>& orders) const
{
	if (count <= 0)
	{
		return;
	}

	// 2 体を結ぶ線の向きと、それに直角な向き（2 体が重なっていたら、横向きにする）
	const Vec2 line = player2 - player1;
	const Vec2 along = (line.LengthSquared() > 0.0f) ? line.Normalized() : Vec2(1.0f, 0.0f);
	const Vec2 side(-along.y, along.x);
	const Vec2 middle = Vec2::Lerp(player1, player2, 0.5f);

	// 1 体ずつ、種類を決めて置く（砲台の向かい合わせは、いつも Turret）
	const auto place = [&](const Vec2& position, bool isTurret)
	{
		const EnemyKind kind = isTurret ? EnemyKind::Turret : ChooseKind(counted, random);
		counted[static_cast<int>(kind)]++;
		AddFormationOrder(kind, position, player1, player2, orders);
	};

	switch (formation)
	{
	case Formation::Pincer:
		// 1P の外側と 2P の外側に、交互に（線の延長の上に、横へ間隔を空けて）
		for (int i = 0; i < count; i++)
		{
			const float sign = (i % 2 == 0) ? -1.0f : 1.0f;
			const Vec2 anchor = (sign < 0.0f) ? player1 : player2;
			const int perSide = (count + 1 - (i % 2)) / 2;
			const int slot = i / 2;
			const float offset = (static_cast<float>(slot) - static_cast<float>(perSide - 1) * 0.5f) * PINCER_SPACING;
			place(anchor + along * (sign * PINCER_DISTANCE) + side * offset, false);
		}
		break;

	case Formation::Encircle:
	{
		// 2 体の真ん中を中心に、等しい角度で円に並べる（始まりの角度だけ、でたらめ）
		const float startAngle = random.NextRange(0.0f, TWO_PI);
		for (int i = 0; i < count; i++)
		{
			const float angle = startAngle + TWO_PI * static_cast<float>(i) / static_cast<float>(count);
			place(middle + Vec2(std::cos(angle), std::sin(angle)) * ENCIRCLE_RADIUS, false);
		}
		break;
	}

	case Formation::Column:
	{
		// 2 体の横（どちら側かはでたらめ）に、2 体を結ぶ線と平行な一列に並べる
		const float sideSign = (random.NextFloat() < 0.5f) ? -1.0f : 1.0f;
		const Vec2 center = middle + side * (sideSign * COLUMN_OFFSET);
		for (int i = 0; i < count; i++)
		{
			const float offset = (static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f) * COLUMN_SPACING;
			place(center + along * offset, false);
		}
		break;
	}

	case Formation::TurretFace:
	{
		// 舞台の真ん中をはさんで反対どうしに置く
		const float angle = random.NextRange(0.0f, TWO_PI);
		const Vec2 direction(std::cos(angle), std::sin(angle));
		place(direction * TURRET_FACE_DISTANCE, true);
		place(direction * -TURRET_FACE_DISTANCE, true);
		break;
	}

	default:
		break;
	}
}

void SpawnDirector::AddFormationOrder(EnemyKind kind, const Vec2& position, const Vec2& player1, const Vec2& player2, std::vector<SpawnOrder>& orders) const
{
	// 舞台の外なら、中心からの向きのまま内側へ寄せる
	const float limit = m_arenaRadius - FORMATION_WALL_MARGIN;
	const float distance = position.Length();
	const Vec2 placed = (distance > limit) ? position * (limit / distance) : position;

	SpawnOrder order;
	order.kind = kind;

	// 猫のすぐそばなら、場所は Game に任せる（2 体の真ん中から離れた所）。数は減らさない
	const bool isTooClose = Vec2::Distance(placed, player1) < FORMATION_MIN_CAT_DISTANCE || Vec2::Distance(placed, player2) < FORMATION_MIN_CAT_DISTANCE;
	order.hasPosition = !isTooClose;
	order.position = placed;
	orders.push_back(order);
}

int SpawnDirector::GetKindCap(EnemyKind kind) const
{
	const PhaseSpec& phase = PHASE_SPECS[m_phase - 1];
	switch (kind)
	{
	case EnemyKind::Tank:
		return phase.tankCap;
	case EnemyKind::Ranged:
		// Ranged が出る段階では、難しさごとに足し引きする（むずかしいは 1 体多い。やさしい・ふつうは 1 体少ない。最低 1 体）
		if (phase.rangedCap <= 0)
		{
			return 0;
		}
		return std::max(phase.rangedCap + GetSpec(m_difficulty).extraRangedCap, 1);
	case EnemyKind::Turret:
		return phase.turretCap;
	default:
		return 0;
	}
}

int SpawnDirector::GetWaveSize() const
{
	return std::max(PHASE_SPECS[m_phase - 1].waveSize + GetSpec(m_difficulty).waveSizeBonus, 1);
}

int SpawnDirector::GetMaxAlive() const
{
	return GetSpec(m_difficulty).maxAlive;
}

int SpawnDirector::GetWaveTriggerLeft() const
{
	// 段階 1 は、前の波をほぼ倒しきってから。段階が上がるほど、前の波が残っているうちに次が来る（重なる）
	constexpr int TRIGGER_LEFT_BY_PHASE[PHASE_COUNT] = { 2, 3, 4, 4, 5 };
	return TRIGGER_LEFT_BY_PHASE[m_phase - 1];
}

int SpawnDirector::GetPhase() const
{
	return m_phase;
}

bool SpawnDirector::IsBreather() const
{
	return !m_isStopped && m_breatherRemainingSec > 0.0f;
}

int SpawnDirector::GetWaveCount() const
{
	return m_waveCount;
}
