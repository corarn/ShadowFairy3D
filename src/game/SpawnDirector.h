#pragma once
#include <vector>
#include "game/Difficulty.h"
#include "game/Enemy.h"
#include "game/Random.h"
#include "game/Vec2.h"

// 敵を出す係（広場）。「いつ・何を・何体」出すかだけを決め、敵そのものは Game が作る。
// Game に書くと、ステージの代わりの「時間で進む段階」と「同時にいる数の目標」と「陣形」の決まりが、ほかのルールと混ざって読みにくくなるので分けた。
// 決めるのに使うのは、遊んだ秒数・今いる敵の数（種類ごと）・2 体の位置・Game の乱数だけ（毎回同じに進むように、乱数は自分で持たない）。

// 出してほしい敵 1 体。hasPosition が false なら、場所は Game が決める（2 体の真ん中から離れた所）
struct SpawnOrder
{
	EnemyKind kind = EnemyKind::Basic;
	bool hasPosition = false;
	Vec2 position;
};

class SpawnDirector
{
public:
	// 最初の段階から始め直す
	void Reset(Difficulty difficulty);

	// 1 回ぶん進める。出してほしい敵を orders に足す。
	// livingByKind は、今いる（倒れかけでない）敵の数を、EnemyKind の番号ごとに数えたもの（FIELD_KIND_COUNT 個）
	void Update(float deltaSec, float elapsedSec, const int livingByKind[], const Vec2& player1, const Vec2& player2,
		Random& random, std::vector<SpawnOrder>& orders);

	// 今の段階（1～PHASE_COUNT）
	int GetPhase() const;

	// 段階の数と、広場に出る敵の種類の数（Basic・Tank・Ranged・Turret）
	static constexpr int PHASE_COUNT = 5;
	static constexpr int FIELD_KIND_COUNT = 4;

private:
	Difficulty m_difficulty = Difficulty::Normal;
	int m_phase = 1;

	// 次の敵を出せるまでの秒数（続けて出しすぎないための、出す間隔の最短）
	float m_spawnCooldownSec = 0.0f;

	EnemyKind ChooseKind(const int livingByKind[], Random& random) const;
	int GetKindCap(EnemyKind kind) const;
	int GetTargetCount() const;
	int GetMaxAlive() const;
	float GetPhaseStartSec(int phase) const;

	// 混ぜられる種類（Tank・Ranged・Turret）が上限に達していないとき、Basic の代わりにそれを出す割合
	static constexpr float SPECIAL_KIND_CHANCE = 0.5f;
};
