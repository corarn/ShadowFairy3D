#pragma once
#include <cstdint>
#include <vector>
#include "game/Game.h"
#include "game/GameInput.h"
#include "game/Random.h"

// ボットの腕前。人が遊ぶときの「見てから動くまでの遅れ」と「2体を同時には考えられないこと」をまねるための数値
struct BotSkill
{
	// ログに出す名前（英数字）
	const char* name;

	// 危ないもの（予告・敵の弾）が出てから、それに気づくまでの秒数
	float reactionSec;

	// 動きを決め直す間隔（秒）。1回に決め直せるのは、片方の猫だけ（危ない所にいる猫を先に、そうでなければ交互に）
	float decisionIntervalSec;

	// 予告の大きさの読み違い（m）。この幅の中で、決め直すたびに、でたらめに大きめ・小さめに見積もる
	float judgeErrorM;

	// 弾を撃つ敵に狙われているとき、撃たれる前から横へ動き続ける度合い（0 = 撃たれてからよける、1 = いつも動き続ける）。
	// 弾は「撃った瞬間に猫がいた場所」へ飛ぶので、動いていれば当たらない。慣れた人ほど、止まらずに動く
	float strafeWeight;

	// タイミング打ち（リングが猫に着く瞬間にボタンを押す）を決める割合（0～1）
	float timingSuccessRate;
};

// ゲームを最初から最後まで遊ぶボット。人の代わりに GameInput を作る。
// 撮影用の自動操縦（DemoPilot）は「決まった動きで演出を通す」だけだが、こちらは
//   ・予告と敵の弾を見て、当たらない場所へ逃げる
//   ・狙った敵を2体ではさんで、リングが敵の上を往復するように立つ
//   ・ボスのギミック（集合・散開・色あわせ）をこなし、かけらを拾って合体する
// ことで、クリアを目指す。難しさごとのクリア率を、たくさん遊ばせて数えるのに使う。
//
// 人ではないので、手ごたえや面白さは分からない。分かるのは「同じ腕前なら、難しさでどれだけ結果が変わるか」という比べ方だけ。
// ルールの中身（Game の private）には触らず、画面に見えているのと同じ情報（Game の公開されている関数）だけを使う。
class BotPlayer
{
public:
	BotPlayer(const BotSkill& skill, uint32_t seed);

	// 1フレームぶんの操作を作る。deltaSec は、ゲームを進める1回ぶんの秒数
	GameInput MakeInput(const Game& game, float deltaSec);

	// 「選択肢に出たら必ず取る」強化を決める（スキルの強さを比べる用。-1 なら決めない = ふだんの選び方）
	void SetForcedUpgrade(int upgradeKind);

	// 腕前の一覧（下手なほうから順）
	static constexpr int SKILL_COUNT = 3;
	static const BotSkill& GetSkill(int index);

private:
	// 気づいている危ないもの1つ。ボスの予告は形がいろいろあるので、中か外かは Boss::IsInside に任せる
	struct Hazard
	{
		// ボスの予告なら、その予告。敵の円の予告なら nullptr
		const BossZone* zone;

		// 敵の円の予告の、中心と半径（猫の体の大きさと、見積もりの余白を足してある）
		Vec2 center;
		float radius;

		// ボスの予告のまわりに取る余白（m）
		float margin;

		// 攻撃が出るまでの残り秒数
		float remainingSec;
	};

	BotSkill m_skill;
	Random m_random;

	// 2体それぞれが、今向かっている場所
	Vec2 m_goals[Game::PLAYER_COUNT];
	bool m_hasGoals = false;

	// 次に動きを決め直すまでの残り秒数と、次に決め直す猫（危ない猫がいなければ、交互に決め直す）
	float m_decisionRemainingSec = 0.0f;
	int m_nextCat = 0;

	// ボタンを「押す・離す」とくり返すための時計
	float m_timeSec = 0.0f;

	// 今気づいている危ないもの（決め直すたびに作り直す）
	std::vector<Hazard> m_hazards;

	// 強化の選ぶ画面に入ったときに、どれ（0～2）を選ぶかを決める
	int DecideUpgrade(const Game& game);
	void ChooseUpgrade(const Game& game, GameInput& input) const;

	// 選ぶ画面にいる間 true と、選ぶと決めた番号
	bool m_isChoosing = false;
	int m_wantedUpgradeIndex = 0;

	// 出たら必ず取る強化（UpgradeKind の番号）。-1 なら無し
	int m_forcedUpgrade = -1;

	// タイミング打ち：前のフレームで窓が開いていたかと、今の窓で押すと決めたか（猫ごと）
	bool m_wasWindowOpen[Game::PLAYER_COUNT] = {};
	bool m_willHitTiming[Game::PLAYER_COUNT] = {};
	void CollectHazards(const Game& game);
	bool IsInsideHazard(const Hazard& hazard, const Vec2& point) const;

	// その場所から goal へ歩いて、着いたらそこで待つとき、気づいている予告・弾のどれかに当たるか
	bool WillBeHit(const Game& game, const Vec2& from, const Vec2& goal, float speed) const;

	// 危ないもののうち、いちばん早く来るものまでの秒数（その猫が今の予定のままだと当たるものだけ）。当たらなければ負の数
	float GetUrgency(const Game& game, int cat, float speed) const;

	// 猫 cat の、次の行き先を決める
	Vec2 PlanGoal(const Game& game, int cat, float speed) const;

	// 行き先の候補1つの点数（大きいほど良い）
	float ScoreGoal(const Game& game, int cat, const Vec2& candidate, const Enemy* target, float speed) const;

	// その場所へ行くと、どれだけ玉を拾えそうか（加点）
	float ScoreOrbs(const Game& game, int cat, const Vec2& candidate, float speed) const;

	// 2 体を結ぶ線の近くに（強くなったリングが当たる所に）いる、生きている敵の数
	static int CountEnemiesNearLine(const Game& game);

	// 結びの糸：その場所へ動くと、2 体を結ぶ線が何体の敵を横切るか（加点）
	static float ScoreThreadSweep(const Game& game, int cat, const Vec2& candidate, const Vec2& other);

	// ギミック（集合・散開・色あわせ）を、その場所でこなせるか。こなせないほど大きい減点を返す
	float GetGimmickPenalty(const Game& game, int cat, const Vec2& candidate) const;

	static const Enemy* FindTarget(const Game& game);

	// 狙った敵から、どれだけ離れて立つか（m）
	static float GetFlankDistance(const Enemy& target);
	static float GetMoveSpeed(const Game& game);
	static float DistanceToSegment(const Vec2& point, const Vec2& a, const Vec2& b, float& outRatio);

	// --- 行き先の候補 ---
	// 今の場所のまわりに、いくつかの距離 × いくつかの向きで候補を並べる
	static constexpr int   CANDIDATE_DIRECTION_COUNT = 12;
	static constexpr int   CANDIDATE_RING_COUNT = 6;
	static constexpr float CANDIDATE_RING_STEP = 1.2f;

	// 行き先に、これより近づいたら止まる
	static constexpr float ARRIVE_DISTANCE = 0.12f;

	// 壁から、これだけ内側までを行き先にする
	static constexpr float WALL_MARGIN = 0.15f;

	// --- 危ないものの見積もり ---
	// 予告のふちから、これだけ余分に離れる（ぎりぎりを通らない）
	static constexpr float HAZARD_MARGIN = 0.30f;

	// 敵の弾を、この秒数先まで予想する。この刻みで、弾と猫の場所を比べる
	static constexpr float BULLET_LOOKAHEAD_SEC = 1.0f;
	static constexpr float BULLET_STEP_SEC = 0.05f;
	static constexpr float BULLET_MARGIN = 0.18f;

	// --- 点数 ---
	// 当たると分かっている場所は、ほかの何よりも避ける
	static constexpr float HIT_PENALTY = 2000.0f;

	// リングが狙った敵の上を通る並びになっているときの加点
	static constexpr float LINE_SCORE = 100.0f;

	// 敵から、ちょうどよい距離（敵の体 + 猫の体 + これ）に立つ。敵が自分の足元に出す範囲攻撃の外になる距離
	static constexpr float FLANK_GAP = 1.6f;

	// 弾を撃つ敵に狙われているとき、横へ動く行き先に付ける加点（1m あたり）と、加点が頭打ちになる距離
	static constexpr float STRAFE_SCORE = 12.0f;
	static constexpr float STRAFE_FULL_DISTANCE = 1.5f;

	// 弾を撃つ敵を狙うときは、この距離（m）だけ近いものとして扱う（先にはさみに行く。はさんでいる間は撃てないので、はさむことが守りになる）。
	// 「詰め寄ると撃てない」から「はさまれている間は撃てない」に変えたとき、2 → 4 m に上げた
	static constexpr float SHOOTER_PRIORITY_DISTANCE = 4.0f;

	// 弾を撃つ敵をはさむときに、敵から立つ距離（m）。近いほうがリングがすぐ往復して早く倒せるが、
	// 近すぎると、はさむ前に撃たれた弾が、気づく前に届く
	static constexpr float SHOOTER_FLANK_DISTANCE = 3.4f;

	// --- 玉 ---
	// 経験値 1 あたりの加点・回復の玉の加点（HP が減っているとき）・合計の上限（敵をはさむ線の加点 100 より小さくする）
	static constexpr float ORB_SCORE_PER_EXP = 18.0f;
	static constexpr float HEAL_ORB_SCORE = 45.0f;
	static constexpr float ORB_SCORE_CAP = 70.0f;

	// この距離より遠い玉は、点数にしない（m）。吸い寄せられる距離の、この割合まで近づけば取れたとみなす
	static constexpr float ORB_SEEK_DISTANCE = 5.0f;
	static constexpr float ORB_REACH_RATIO = 0.8f;

	// --- 結びの糸 ---
	// 線で横切れる敵 1 体あたりの加点と、数える上限（敵をはさむ線の加点 100 より小さくして、「少しだけ」選ぶようにする）
	static constexpr float THREAD_SWEEP_SCORE = 18.0f;
	static constexpr int   THREAD_SWEEP_MAX_COUNT = 2;

	// --- タイミング打ち ---
	// 強くなったリングが届くとみなす幅（リングの半径に掛ける。タイミング打ちで大きくなる分と、少しの余白）
	static constexpr float TIMING_RING_REACH_SCALE = 1.6f;

	// 広場では、線の近くに敵がこの数以上並んでいるときだけ使う（使うと敵を 4 体倒すまで使えない切り札なので）
	static constexpr int   TIMING_MIN_LINE_ENEMIES = 2;

	// --- 串刺し ---
	// 狙った敵のほかに、同じ線の上にいる敵 1 体あたりの加点と、数える上限（リングの 1 回の片道でまとめて倒せる並びを好む）
	static constexpr float EXTRA_LINE_SCORE = 30.0f;
	static constexpr int   EXTRA_LINE_MAX_COUNT = 3;

	// --- ボタン ---
	// 「押した瞬間」しか効かないボタンは、この周期で押す・離すをくり返す
	static constexpr float PRESS_CYCLE_SEC = 0.2f;
};
