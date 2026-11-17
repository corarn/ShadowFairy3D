#include "game/SpawnDirector.h"
#include <algorithm>

namespace
{
	constexpr int DIFFICULTY_COUNT = static_cast<int>(Difficulty::Count);

	// 段階ごとの決まり（ふつうの難しさ）。段階は「時間」で進む（ステージの区切りは無い）
	struct PhaseSpec
	{
		float startSec;		// 始まる時刻（ふつうの難しさ）
		int targetCount;	// 同時にいる数の目標。下回ったら出す
		int tankCap;		// 同時にいてよい数（0 なら、まだ出さない）
		int rangedCap;
		int turretCap;
	};
	const PhaseSpec PHASE_SPECS[SpawnDirector::PHASE_COUNT] =
	{
		//  始まり  目標  Tank Ranged Turret
		{   0.0f,  3,    0,   0,     0 },	// 1: Basic だけ
		{  40.0f,  4,    1,   0,     0 },	// 2: ＋Tank
		{  90.0f,  5,    1,   2,     0 },	// 3: ＋Ranged
		{ 140.0f,  6,    1,   2,     2 },	// 4: ＋Turret
		{ 190.0f,  7,    2,   3,     2 },	// 5: 全部混ぜる
	};

	// 難しさごとの数値。並び順は Difficulty と同じにすること
	struct DirectorSpec
	{
		float phaseShiftSec;	// 段階が始まる時刻をずらす秒数（やさしいは遅く、むずかしいは早く）
		float spawnIntervalSec;	// 敵を出す間隔の最短
		int maxAlive;			// 同時にいてよい数の上限（陣形で出すときも超えない）
		int extraRangedCap;		// 最初の段階から混ぜる Ranged の数（むずかしいだけ）
	};
	const DirectorSpec DIRECTOR_SPECS[DIFFICULTY_COUNT] =
	{
		{  15.0f, 1.9f,  6, 0 },	// Easy
		{   0.0f, 1.5f,  8, 0 },	// Normal
		{ -15.0f, 1.1f, 10, 1 },	// Hard
	};

	const DirectorSpec& GetSpec(Difficulty difficulty)
	{
		return DIRECTOR_SPECS[static_cast<int>(difficulty)];
	}

	// 最初の敵は、この割合だけ早く出す（始まってすぐ何もいない時間を短くする）
	constexpr float FIRST_SPAWN_DELAY_RATIO = 0.5f;
}

void SpawnDirector::Reset(Difficulty difficulty)
{
	m_difficulty = difficulty;
	m_phase = 1;
	m_spawnCooldownSec = GetSpec(difficulty).spawnIntervalSec * FIRST_SPAWN_DELAY_RATIO;
}

void SpawnDirector::Update(float deltaSec, float elapsedSec, const int livingByKind[], const Vec2& player1, const Vec2& player2,
	Random& random, std::vector<SpawnOrder>& orders)
{
	(void)player1;
	(void)player2;

	// 時間で段階を進める（戻ることはない）
	while (m_phase < PHASE_COUNT && elapsedSec >= GetPhaseStartSec(m_phase + 1))
	{
		m_phase++;
	}

	int livingCount = 0;
	for (int i = 0; i < FIELD_KIND_COUNT; i++)
	{
		livingCount += livingByKind[i];
	}

	// 目標を下回っていて、前に出してから間隔が空いていれば、1 体出す
	m_spawnCooldownSec = std::max(m_spawnCooldownSec - deltaSec, 0.0f);
	const int target = std::min(GetTargetCount(), GetMaxAlive());
	if (livingCount >= target || m_spawnCooldownSec > 0.0f)
	{
		return;
	}
	SpawnOrder order;
	order.kind = ChooseKind(livingByKind, random);
	orders.push_back(order);
	m_spawnCooldownSec = GetSpec(m_difficulty).spawnIntervalSec;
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

int SpawnDirector::GetKindCap(EnemyKind kind) const
{
	const PhaseSpec& phase = PHASE_SPECS[m_phase - 1];
	switch (kind)
	{
	case EnemyKind::Tank:
		return phase.tankCap;
	case EnemyKind::Ranged:
		// むずかしいは、最初の段階から Ranged を混ぜる（覚えたはずの相手を、新しい相手と同時にさばかせる）
		return std::max(phase.rangedCap, GetSpec(m_difficulty).extraRangedCap);
	case EnemyKind::Turret:
		return phase.turretCap;
	default:
		return 0;
	}
}

int SpawnDirector::GetTargetCount() const
{
	return PHASE_SPECS[m_phase - 1].targetCount;
}

int SpawnDirector::GetMaxAlive() const
{
	return GetSpec(m_difficulty).maxAlive;
}

float SpawnDirector::GetPhaseStartSec(int phase) const
{
	// 段階 1 は、難しさに関係なく最初から
	if (phase <= 1)
	{
		return 0.0f;
	}
	return PHASE_SPECS[phase - 1].startSec + GetSpec(m_difficulty).phaseShiftSec;
}

int SpawnDirector::GetPhase() const
{
	return m_phase;
}
