#include "game/SpawnDirector.h"
#include <algorithm>
#include <cmath>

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
		{   0.0f,  4,    0,   0,     0 },	// 1: Basic だけ
		{  40.0f,  5,    1,   0,     0 },	// 2: ＋Tank
		// Ranged の上限は、仕様（2 / 2 / 3）より 1 体ずつ少ない。撃つ前の構えと遅い弾を入れた後に仕様の数へ戻して測ったが、
		// ふつう・初心者で倒れる原因の 83%・ふつう・ふつうで食らう原因の 73% が敵の弾になった（狙いは 6 割以下）ため、戻さなかった
		{  90.0f,  6,    1,   1,     0 },	// 3: ＋Ranged（初めて出る段階は 1 体ずつ覚えさせる）
		// 同時にいる数の目標は、段階 4・5 で仕様の 6・7 → 5・6。目標との差で 2 体まとめて出すようにしてから、
		// 同時にいる数が目標どおりに近づき、ふつうの段階 4・5 で 5.9・6.7 体になった（狙いは 5 体前後）ため
		// Turret の上限は、段階 4 では 2 → 1（3 回目の合わせ直し）。ふつう・初心者の 21% が、Turret が初めて出る 3 分台に倒れていた。
		// 3 分遊んでから最初へ戻されるのがいちばんつらいので、初めて出る段階は 1 体ずつ覚えさせる（Ranged と同じ考え方）
		{ 140.0f,  7,    1,   1,     1 },	// 4: ＋Turret（新しい Turret と同時に、弾の敵を 2 体にしない）
		{ 190.0f,  8,    2,   2,     2 },	// 5: 全部混ぜる（9 回目: 目標を 3/4/5/5/6 → 4/5/6/7/8。敵の HP を下げて早く倒れるぶん、倒す回数を増やす）
	};

	// 難しさごとの数値。並び順は Difficulty と同じにすること
	struct DirectorSpec
	{
		float phaseShiftSec;	// 段階が始まる時刻をずらす秒数（やさしいは遅く、むずかしいは早く）
		float spawnIntervalSec;	// 敵を出す間隔の最短
		int maxAlive;			// 同時にいてよい数の上限（陣形で出すときも超えない）
		int extraRangedCap;		// Ranged が出る段階（3 から）で、Ranged の上限に足す数（最低 1 体）。段階 1・2 には、どの難しさでも出さない
		float formationIntervalSec;	// 陣形を出す間隔（0 なら出さない）

		// 同時にいる数の目標に足す数。2 回目の合わせ直しで、どの難しさも 0 にした
		// （むずかしいで足すと、敵が増えた分だけ経験値も早くたまり、ボスが早く来て、かえってクリアしやすくなったため）
		int targetBonus;
	};

	// 2 回目の合わせ直し（ボットの狙い: やさしい 95% 以上・ふつう 60～85 / 85～97 / ほぼ 100・むずかしい 15 以下 / 30～55 / 70～90）:
	// ・ふつう: 出す間隔 1.5 → 1.3 秒（ふつうの腕前でボスが 3:20～4:00 に出るように）。Ranged −1（段階 5 で 2 → 1。初心者の倒れる原因の 6 割以上が敵の弾だったため）
	// ・むずかしい: 段階の始まりのずれ −15 → 0 秒・Ranged を段階 1・2 に出さない（入口が急すぎて、初心者が 0～1 分台に 9 割倒れていたため）。
	//   陣形は仕様の 20 秒 → 15 秒（後半で押す）
	// 3 回目の合わせ直し: むずかしいの陣形 15 → 12 秒（段階 4 の Turret を 1 体にしたぶん、ふつうの腕前が 49% → 60% にやさしくなったため、陣形で押し戻す）
	const DirectorSpec DIRECTOR_SPECS[DIFFICULTY_COUNT] =
	{
		{  15.0f, 1.9f,  7, -1,  0.0f, 0 },	// Easy
		{   0.0f, 1.3f, 10, -1, 35.0f, 0 },	// Normal
		{   0.0f, 1.1f, 12,  1, 12.0f, 0 },	// Hard
	};

	constexpr float TWO_PI = 6.2831853f;

	const DirectorSpec& GetSpec(Difficulty difficulty)
	{
		return DIRECTOR_SPECS[static_cast<int>(difficulty)];
	}

	// 最初の敵は、この割合だけ早く出す（始まってすぐ何もいない時間を短くする）
	constexpr float FIRST_SPAWN_DELAY_RATIO = 0.5f;

	// 出す間隔に、段階ごとに掛ける倍率（段階が進むほど、速く出す）
	constexpr float PHASE_INTERVAL_SCALES[SpawnDirector::PHASE_COUNT] = { 1.0f, 0.9f, 0.8f, 0.7f, 0.6f };
}

void SpawnDirector::Reset(Difficulty difficulty, float arenaRadius)
{
	m_difficulty = difficulty;
	m_arenaRadius = arenaRadius;
	m_phase = 1;
	m_isStopped = false;
	m_spawnCooldownSec = GetSpec(difficulty).spawnIntervalSec * FIRST_SPAWN_DELAY_RATIO;
	m_formationRemainingSec = GetSpec(difficulty).formationIntervalSec;
}

void SpawnDirector::Stop()
{
	m_isStopped = true;
}

void SpawnDirector::Update(float deltaSec, float elapsedSec, const int livingByKind[], const Vec2& player1, const Vec2& player2,
	Random& random, std::vector<SpawnOrder>& orders)
{
	if (m_isStopped)
	{
		return;
	}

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

	// 陣形：段階 2 から、決まった間隔で出す（同時の上限は超えない）。出したら、ふだんの出し方は少し待つ
	const float formationIntervalSec = GetSpec(m_difficulty).formationIntervalSec;
	if (formationIntervalSec > 0.0f && m_phase >= FORMATION_FIRST_PHASE)
	{
		m_formationRemainingSec -= deltaSec;
		if (m_formationRemainingSec <= 0.0f)
		{
			m_formationRemainingSec += formationIntervalSec;
			const size_t before = orders.size();
			SpawnFormation(GetMaxAlive() - livingCount, livingByKind, player1, player2, random, orders);
			if (orders.size() > before)
			{
				m_spawnCooldownSec = GetSpawnIntervalSec();
				return;
			}
		}
	}

	// 目標を下回っていて、前に出してから間隔が空いていれば、出す。
	// 目標との差が BURST_GAP 体以上なら、BURST_COUNT 体まとめて出す（倒すのが速い人ほど、敵が多く来る。
	// 1 体ずつだと、1 分に倒す数が「60 ÷ 出す間隔」で頭打ちになり、上手なほど同時にいる敵が減って、後半がだれたため）
	m_spawnCooldownSec = std::max(m_spawnCooldownSec - deltaSec, 0.0f);
	const int target = std::min(GetTargetCount(), GetMaxAlive());
	if (livingCount >= target || m_spawnCooldownSec > 0.0f)
	{
		return;
	}
	const int count = (target - livingCount >= BURST_GAP) ? BURST_COUNT : 1;

	// 同じ回に出す敵も、種類ごとの上限を守るよう、出すと決めた分を数えに足しながら選ぶ
	int counted[FIELD_KIND_COUNT] = {};
	for (int i = 0; i < FIELD_KIND_COUNT; i++)
	{
		counted[i] = livingByKind[i];
	}
	for (int i = 0; i < count; i++)
	{
		SpawnOrder order;
		order.kind = ChooseKind(counted, random);
		counted[static_cast<int>(order.kind)]++;
		orders.push_back(order);
	}
	m_spawnCooldownSec = GetSpawnIntervalSec();
}

float SpawnDirector::GetSpawnIntervalSec() const
{
	return GetSpec(m_difficulty).spawnIntervalSec * PHASE_INTERVAL_SCALES[m_phase - 1];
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

void SpawnDirector::SpawnFormation(int free, const int livingByKind[], const Vec2& player1, const Vec2& player2, Random& random,
	std::vector<SpawnOrder>& orders) const
{
	if (free <= 0)
	{
		return;
	}

	// 出せる陣形を並べて、でたらめに 1 つ選ぶ。砲台の向かい合わせは、Turret を出す段階で、Turret がいないときだけ
	Formation candidates[static_cast<int>(Formation::Count)];
	uint32_t candidateCount = 0;
	candidates[candidateCount++] = Formation::Pincer;
	candidates[candidateCount++] = Formation::Encircle;
	if (m_phase >= TURRET_FORMATION_FIRST_PHASE && livingByKind[static_cast<int>(EnemyKind::Turret)] == 0)
	{
		candidates[candidateCount++] = Formation::TurretFace;
	}
	const Formation formation = candidates[random.NextIndex(candidateCount)];

	// 2 体を結ぶ線の向きと、それに直角な向き（2 体が重なっていたら、横向きにする）
	const Vec2 line = player2 - player1;
	const Vec2 along = (line.LengthSquared() > 0.0f) ? line.Normalized() : Vec2(1.0f, 0.0f);
	const Vec2 side(-along.y, along.x);
	const Vec2 middle = Vec2::Lerp(player1, player2, 0.5f);
	const size_t limit = orders.size() + static_cast<size_t>(free);

	switch (formation)
	{
	case Formation::Pincer:
		// 1P の外側と 2P の外側に、2 体ずつ（線の延長の上に、左右へ少し開いて）
		for (const float sign : { -1.0f, 1.0f })
		{
			const Vec2 anchor = (sign < 0.0f) ? player1 : player2;
			for (const float spread : { -PINCER_SPREAD, PINCER_SPREAD })
			{
				if (orders.size() < limit)
				{
					TryAddFormationOrder(EnemyKind::Basic, anchor + along * (sign * PINCER_DISTANCE) + side * spread, player1, player2, orders);
				}
			}
		}
		break;

	case Formation::Encircle:
	{
		// 2 体の真ん中を中心に、等しい角度で円に並べる（始まりの角度だけ、でたらめ）
		const float startAngle = random.NextRange(0.0f, TWO_PI);
		for (int i = 0; i < ENCIRCLE_COUNT && orders.size() < limit; i++)
		{
			const float angle = startAngle + TWO_PI * static_cast<float>(i) / static_cast<float>(ENCIRCLE_COUNT);
			TryAddFormationOrder(EnemyKind::Basic, middle + Vec2(std::cos(angle), std::sin(angle)) * ENCIRCLE_RADIUS, player1, player2, orders);
		}
		break;
	}

	case Formation::TurretFace:
	{
		// 舞台の真ん中をはさんで反対どうしに置く。猫のそばに来てしまう向きなら、90 度ずつ回して置き直す
		const float startAngle = random.NextRange(0.0f, TWO_PI);
		constexpr int TRY_COUNT = 4;
		for (int attempt = 0; attempt < TRY_COUNT; attempt++)
		{
			const float angle = startAngle + TWO_PI * static_cast<float>(attempt) / static_cast<float>(TRY_COUNT);
			const Vec2 direction(std::cos(angle), std::sin(angle));
			std::vector<SpawnOrder> pair;
			if (TryAddFormationOrder(EnemyKind::Turret, direction * TURRET_FACE_DISTANCE, player1, player2, pair)
				&& TryAddFormationOrder(EnemyKind::Turret, direction * -TURRET_FACE_DISTANCE, player1, player2, pair)
				&& free >= 2)
			{
				orders.insert(orders.end(), pair.begin(), pair.end());
				break;
			}
		}
		break;
	}

	default:
		break;
	}
}

bool SpawnDirector::TryAddFormationOrder(EnemyKind kind, const Vec2& position, const Vec2& player1, const Vec2& player2, std::vector<SpawnOrder>& orders) const
{
	// 舞台の外なら、中心からの向きのまま内側へ寄せる
	const float limit = m_arenaRadius - FORMATION_WALL_MARGIN;
	const float distance = position.Length();
	const Vec2 placed = (distance > limit) ? position * (limit / distance) : position;
	if (Vec2::Distance(placed, player1) < FORMATION_MIN_CAT_DISTANCE || Vec2::Distance(placed, player2) < FORMATION_MIN_CAT_DISTANCE)
	{
		return false;
	}
	SpawnOrder order;
	order.kind = kind;
	order.hasPosition = true;
	order.position = placed;
	orders.push_back(order);
	return true;
}

int SpawnDirector::GetKindCap(EnemyKind kind) const
{
	const PhaseSpec& phase = PHASE_SPECS[m_phase - 1];
	switch (kind)
	{
	case EnemyKind::Tank:
		return phase.tankCap;
	case EnemyKind::Ranged:
		// どの難しさでも、段階 1 には出さない（むずかしいの入口が急すぎて、初心者が 0 分台に 38%・1 分台に 52% 倒れていたため）
		if (m_phase <= 1)
		{
			return 0;
		}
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

int SpawnDirector::GetTargetCount() const
{
	return PHASE_SPECS[m_phase - 1].targetCount + GetSpec(m_difficulty).targetBonus;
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
