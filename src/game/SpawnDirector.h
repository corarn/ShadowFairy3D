#pragma once
#include <vector>
#include "game/Difficulty.h"
#include "game/Enemy.h"
#include "game/Random.h"
#include "game/Vec2.h"

// 敵を出す係（広場）。「いつ・何を・何体」出すかだけを決め、敵そのものは Game が作る。
// Game に書くと、ステージの代わりの「レベルで進む段階」と「同時にいる数の目標」と「陣形」の決まりが、ほかのルールと混ざって読みにくくなるので分けた。
// 決めるのに使うのは、今のレベル・今いる敵の数（種類ごと）・2 体の位置・Game の乱数だけ（毎回同じに進むように、乱数は自分で持たない）。

// 出してほしい敵 1 体。hasPosition が false なら、場所は Game が決める（2 体の真ん中から離れた所）
struct SpawnOrder
{
	EnemyKind kind = EnemyKind::Basic;
	bool hasPosition = false;
	Vec2 position;
};

// 陣形の種類。2 体の位置関係を問う出し方
enum class Formation
{
	Pincer,		// 挟み：2 体を結ぶ線の延長の両側に、Basic を 2 体ずつ（線を回さないと、両側から寄られる）
	Encircle,	// 包囲：2 体のまわりに、Basic を 6 体、円に（広がると 1 体ずつ、寄ると予告が重なる）
	TurretFace,	// 砲台の向かい合わせ：Turret 2 体を、舞台の反対どうしに（2 体の真ん中をねらうので、固まれない）

	Count,
};

class SpawnDirector
{
public:
	// 最初の段階から始め直す。arenaRadius は、敵を置いてよい円の半径（中心は原点）
	void Reset(Difficulty difficulty, float arenaRadius);

	// 新しい敵を出すのをやめる（ボスが来る予告の間）
	void Stop();

	// 1 回ぶん進める。出してほしい敵を orders に足す。
	// livingByKind は、今いる（倒れかけでない）敵の数を、EnemyKind の番号ごとに数えたもの（FIELD_KIND_COUNT 個）
	// level は今のレベル（段階を決める。時間では進まない）
	void Update(float deltaSec, int level, const int livingByKind[], const Vec2& player1, const Vec2& player2,
		Random& random, std::vector<SpawnOrder>& orders);

	// 今の段階（1～PHASE_COUNT）
	int GetPhase() const;

	// そのレベルのときの段階（1～PHASE_COUNT）。Lv 0～1 → 1、2 → 2、3～4 → 3、5～6 → 4、7 → 5
	static int GetPhaseForLevel(int level);

	// 段階の数と、広場に出る敵の種類の数（Basic・Tank・Ranged・Turret）
	static constexpr int PHASE_COUNT = 5;
	static constexpr int FIELD_KIND_COUNT = 4;

private:
	Difficulty m_difficulty = Difficulty::Normal;
	int m_phase = 1;
	float m_arenaRadius = 0.0f;
	bool m_isStopped = false;

	// 次の敵を出せるまでの秒数（続けて出しすぎないための、出す間隔の最短）
	float m_spawnCooldownSec = 0.0f;

	// 次の陣形までの秒数（陣形を出す段階に入ってから数える）
	float m_formationRemainingSec = 0.0f;

	EnemyKind ChooseKind(const int livingByKind[], Random& random) const;

	// 陣形を 1 つ選んで、出す敵を orders に足す。free は、同時の上限までの残り
	void SpawnFormation(int free, const int livingByKind[], const Vec2& player1, const Vec2& player2, Random& random, std::vector<SpawnOrder>& orders) const;

	// その場所に陣形の敵を置いてよければ、orders に足す（舞台の外・猫のすぐそばには置かない）
	bool TryAddFormationOrder(EnemyKind kind, const Vec2& position, const Vec2& player1, const Vec2& player2, std::vector<SpawnOrder>& orders) const;
	int GetKindCap(EnemyKind kind) const;
	int GetTargetCount() const;
	int GetMaxAlive() const;

	// 今の段階での、出す間隔の最短（難しさごとの基本の間隔 × 段階ごとの倍率）
	float GetSpawnIntervalSec() const;

	// 目標との差がこの数以上なら、1 回に BURST_COUNT 体まとめて出す
	static constexpr int BURST_GAP = 2;
	static constexpr int BURST_COUNT = 2;

	// 混ぜられる種類（Tank・Ranged・Turret）が上限に達していないとき、Basic の代わりにそれを出す割合
	static constexpr float SPECIAL_KIND_CHANCE = 0.5f;

	// --- 陣形 ---
	// 陣形を出し始める段階と、砲台の向かい合わせを出せる段階
	static constexpr int FORMATION_FIRST_PHASE = 2;
	static constexpr int TURRET_FORMATION_FIRST_PHASE = 5;

	// 挟み：猫から線の延長へ離す距離と、2 体を左右に開く幅（m）
	static constexpr float PINCER_DISTANCE = 3.6f;
	static constexpr float PINCER_SPREAD = 0.75f;

	// 包囲：2 体の真ん中からの半径と、体の数
	static constexpr float ENCIRCLE_RADIUS = 5.2f;
	static constexpr int ENCIRCLE_COUNT = 6;

	// 砲台の向かい合わせ：舞台の真ん中からの距離
	static constexpr float TURRET_FACE_DISTANCE = 8.0f;

	// 陣形の敵は、猫からこれより近くには置かない（出た瞬間に重なって、よけようがないのを防ぐ）。舞台のふちからの余白
	static constexpr float FORMATION_MIN_CAT_DISTANCE = 2.4f;
	static constexpr float FORMATION_WALL_MARGIN = 1.0f;
};
