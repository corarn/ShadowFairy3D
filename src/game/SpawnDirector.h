#pragma once
#include <vector>
#include "game/Difficulty.h"
#include "game/Enemy.h"
#include "game/Random.h"
#include "game/Vec2.h"

// 敵を出す係（広場）。「いつ・何を・何体」出すかだけを決め、敵そのものは Game が作る。
// Game に書くと、「レベルで進む段階」と「波（陣形）」と「息つぎ」の決まりが、ほかのルールと混ざって読みにくくなるので分けた。
// 決めるのに使うのは、今のレベル・今いる敵の数（種類ごと）・2 体の位置・Game の乱数だけ（毎回同じに進むように、乱数は自分で持たない）。
//
// 敵は「1 体ずつちょろちょろ」ではなく、波で来る：
//   波（陣形で、まとめて出る）→ 倒す → 残りが少なくなったら、短い息つぎ（何も出ない 1～2 秒。むずかしいは 0.8 秒）→ 次の波。
// 波の形（はさみ・包囲・列・砲台の向かい合わせ）を毎回でたらめに選び、段階が上がるほど 2 つの形が重なる。
// 毎回ちがう形の状況を「解く」遊びにするため（持ち主の言葉「ただの作業げーにならないように」）。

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
	Pincer,		// 挟み：2 体を結ぶ線の延長の両側に（線を回さないと、両側から寄られる）
	Encircle,	// 包囲：2 体のまわりに、円に（広がると 1 体ずつ、寄ると予告が重なる）
	Column,		// 列：2 体の横に、一列に並べる（2 体を列の両端へ回せば、リングの 1 回の片道でまとめて倒せる = 串刺し）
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
	// level は今のレベル（段階を決める）。livingByKind は、今いる（倒れかけでない）敵の数を、EnemyKind の番号ごとに数えたもの（FIELD_KIND_COUNT 個）
	void Update(float deltaSec, int level, const int livingByKind[], const Vec2& player1, const Vec2& player2,
		Random& random, std::vector<SpawnOrder>& orders);

	// 今の段階（1～PHASE_COUNT）
	int GetPhase() const;

	// 波と波の間の息つぎの最中なら true（見た目の側が「次の波が来る」を見せたいとき用。読むだけ）
	bool IsBreather() const;

	// これまでに出した波の数
	int GetWaveCount() const;

	// そのレベルのときの段階（1～PHASE_COUNT）
	static int GetPhaseForLevel(int level);

	// 段階の数と、広場に出る敵の種類の数（Basic・Tank・Ranged・Turret）
	static constexpr int PHASE_COUNT = 5;
	static constexpr int FIELD_KIND_COUNT = 4;

private:
	Difficulty m_difficulty = Difficulty::Normal;
	int m_phase = 1;
	float m_arenaRadius = 0.0f;
	bool m_isStopped = false;

	// 息つぎの残り秒数（0 より大きい間は、何も出さない。0 になった瞬間に次の波を出す）
	float m_breatherRemainingSec = 0.0f;

	// 前の波を出してからの秒数（倒すのが遅くても、これが長くなったら次の波を出す）
	float m_waveElapsedSec = 0.0f;
	int m_waveCount = 0;

	// 波を 1 つ出す（段階が上がると、2 つの形を重ねる）
	void SpawnWave(int livingCount, const int livingByKind[], const Vec2& player1, const Vec2& player2, Random& random, std::vector<SpawnOrder>& orders);

	// 混ぜられる種類（Tank・Ranged・Turret）が上限に達していなければ、ある割合でそれを、そうでなければ Basic を返す
	EnemyKind ChooseKind(const int livingByKind[], Random& random) const;

	// 陣形を 1 つ、count 体ぶん並べて、出す敵を orders に足す。counted は種類ごとの数（出すと決めた分も足していく）
	void AddFormation(Formation formation, int count, int counted[], const Vec2& player1, const Vec2& player2, Random& random,
		std::vector<SpawnOrder>& orders) const;

	// その場所に陣形の敵を置いてよければ、場所付きで orders に足す。だめなら（猫のすぐそば）、場所は Game に任せて足す
	void AddFormationOrder(EnemyKind kind, const Vec2& position, const Vec2& player1, const Vec2& player2, std::vector<SpawnOrder>& orders) const;
	int GetKindCap(EnemyKind kind) const;
	int GetWaveSize() const;
	int GetMaxAlive() const;

	// 残りの敵がこの数以下になったら、息つぎに入る（段階が上がると、前の波が残っているうちに次が来る = 重なる）
	int GetWaveTriggerLeft() const;

	// 混ぜられる種類が上限に達していないとき、Basic の代わりにそれを出す割合
	static constexpr float SPECIAL_KIND_CHANCE = 0.5f;

	// 始まってから最初の波までの秒数
	static constexpr float FIRST_WAVE_DELAY_SEC = 1.0f;

	// 息つぎの最中に敵が 1 体もいなくなったら、残りの息つぎをこの秒数までに縮める
	static constexpr float EMPTY_BREATHER_SEC = 1.0f;

	// この段階から、波が 2 つの形の重なりになる。そのときの、1 つ目の形に回す割合
	static constexpr int LAYERED_WAVE_FIRST_PHASE = 4;
	static constexpr float LAYERED_MAIN_RATIO = 0.6f;

	// 砲台の向かい合わせを出せる段階
	static constexpr int TURRET_FORMATION_FIRST_PHASE = 5;

	// 挟み：猫から線の延長へ離す距離と、横に並べる間隔（m）
	static constexpr float PINCER_DISTANCE = 3.6f;
	static constexpr float PINCER_SPACING = 1.3f;

	// 包囲：2 体の真ん中からの半径
	static constexpr float ENCIRCLE_RADIUS = 5.2f;

	// 列：2 体の真ん中から横へ離す距離と、並べる間隔（m）
	static constexpr float COLUMN_OFFSET = 4.6f;
	static constexpr float COLUMN_SPACING = 1.3f;

	// 砲台の向かい合わせ：舞台の真ん中からの距離
	static constexpr float TURRET_FACE_DISTANCE = 8.0f;

	// 陣形の敵は、猫からこれより近くには置かない（出た瞬間に重なって、よけようがないのを防ぐ）。舞台のふちからの余白
	static constexpr float FORMATION_MIN_CAT_DISTANCE = 2.4f;
	static constexpr float FORMATION_WALL_MARGIN = 1.0f;
};
