#pragma once
#include <cstdint>
#include <string>
#include "game/BotPlayer.h"
#include "game/Game.h"

// ボット（BotPlayer）に、ゲームを最初から最後まで何度も遊ばせて、結果を数える。
// ウィンドウも音も使わず、ルール（Game）だけを 1/60 秒ずつ進めるので、1回が 1 秒もかからない。
//
// 「難しさ 3 種 × 腕前 3 種」の 9 通りを、それぞれ同じ回数だけ遊ばせて、
//   ・クリアできた割合、ボスまで行けた割合、いつ・何で倒れたか
//   ・与えたダメージのうち、リング（2 体ではさむ攻撃）からの割合
//   ・敵が 0 体だった秒数、同時にいた敵の数、1 分あたりに倒した数、2 体の距離
//   ・強化を選んだ間隔、強化ごとの選ばれた割合とクリア率
// を std::cout に出す。「核を使わないと勝てないか」「何もしない時間が減ったか」「難しさの順番が狙いどおりか」を、数字で確かめるための道具。
// 面白さは測れない。
class BotTest
{
public:
	// gamesPerCell は、9 通りの組み合わせ1つあたりの、遊ばせる回数。最後まで動いたら true。
	// mode は比べ方（空 = ふだんの出力）。
	//   "force-upgrade" = スキルを 1 つ決めて「選択肢に出たら必ず取る」ボットで、8 種類のクリア率・ボスが出る時刻・広場で減った HP を比べる
	//                     （ふだんの「選ばれた割合」は、ボットの好きな順番で決まるだけで、スキルの強さを表さないため）
	//   "no-timing"     = タイミング打ちの成功を 0% にしたボットで、ふだんと同じ出力を出す（押さなくても勝てるか = 押すのが必須になっていないか）
	static bool Run(uint32_t gamesPerCell, const std::string& mode);

private:
	// 食らった原因の種類の数：敵の弾・敵の範囲攻撃・ボスの攻撃（BossAttack の数だけ）
	static constexpr int ENEMY_CAUSE_COUNT = 2;
	static constexpr int CAUSE_COUNT = ENEMY_CAUSE_COUNT + static_cast<int>(BossAttack::Count);

	// 広場（ボスの前）とボス戦を、別々に数える
	static constexpr int PHASE_FIELD = 0;
	static constexpr int PHASE_BOSS = 1;
	static constexpr int PHASE_COUNT = 2;

	// 倒れた時刻を、1 分ごとに数える（最後の欄は「それより後」）
	static constexpr int DEATH_MINUTE_COUNT = 7;

	// 敵が 0 体の秒数は、始まってからこの秒数の後だけ数える（最初の敵が出るまでの間は数えない）
	static constexpr float EMPTY_IGNORE_SEC = 10.0f;

	// 組み合わせ1つぶんの、数えた結果
	struct CellResult
	{
		uint32_t gameCount = 0;
		uint32_t clearCount = 0;
		uint32_t bossReachedCount = 0;
		uint32_t timeoutCount = 0;
		uint32_t dodgeCount = 0;
		uint32_t timingHitCount = 0;

		// 串刺し（リングの 1 回の片道で 2 体以上倒した）の回数：ちょうど 2 体の片道・3 体以上の片道
		uint32_t multiKillTwoCount = 0;
		uint32_t multiKillThreeCount = 0;

		// 時間切れでボスに入った回数と、そのときのレベルの合計
		uint32_t timeoutBossCount = 0;
		uint32_t timeoutBossLevelSum = 0;

		// 広場で、生きている敵が 1 体以下だった秒数（波と波の間の息つぎの長さを見る。最初の EMPTY_IGNORE_SEC を除く）
		float lowEnemySec = 0.0f;

		// 広場で、波と波の間の息つぎだった秒数
		float breatherSec = 0.0f;

		// 倒れた回数（広場で、時刻の 1 分ごと）と、ボス戦で倒れた回数
		uint32_t fieldDeathByMinute[DEATH_MINUTE_COUNT] = {};
		uint32_t bossDeathCount = 0;

		// 食らった回数（原因ごと）と、倒れる決め手になった原因（最後に食らったもの）
		uint32_t hurtCountByCause[CAUSE_COUNT] = {};
		uint32_t deathCountByCause[CAUSE_COUNT] = {};

		// 失った HP（広場・ボス戦）
		uint32_t lostHp[PHASE_COUNT] = {};

		// 敵に与えたダメージ（広場・ボス戦 × 出どころ）
		float damageBySource[PHASE_COUNT][DamageSource::COUNT] = {};

		// 広場で遊んだ秒数・敵が 0 体だった秒数（最初の EMPTY_IGNORE_SEC を除く）・倒した数
		float fieldSec = 0.0f;
		float emptySec = 0.0f;
		uint32_t fieldKillCount = 0;

		// 同時にいた敵の数（広場。1 フレームごとに足す）と、いちばん多かったとき
		float aliveEnemySum = 0.0f;
		uint32_t aliveSampleCount = 0;
		int aliveEnemyMax = 0;

		// 同時にいた敵の数を、広場の段階ごとに（段階 1～SpawnDirector::PHASE_COUNT）
		float aliveByPhaseSum[SpawnDirector::PHASE_COUNT] = {};
		uint32_t aliveByPhaseCount[SpawnDirector::PHASE_COUNT] = {};

		// 2 体の距離（広場。合体していない間）。平均とばらつき（標準偏差）を出すため、合計と 2 乗の合計を持つ
		float separationSum = 0.0f;
		float separationSqSum = 0.0f;
		uint32_t separationSampleCount = 0;

		// 玉の数（経験値の玉・回復の玉）：落ちた・拾った・消えた
		uint32_t expOrbDropped = 0;
		uint32_t expOrbCollected = 0;
		uint32_t expOrbExpired = 0;
		uint32_t healOrbDropped = 0;
		uint32_t healOrbCollected = 0;

		// 強化を選んだ間隔（前の選択、または始まりから）の合計と回数
		float upgradeIntervalSum = 0.0f;
		uint32_t upgradeIntervalCount = 0;
		uint32_t firstUpgradeCount = 0;
		float firstUpgradeSecSum = 0.0f;

		// ボスが出た時刻と、ボス戦にかかった秒数（倒せた回だけ）
		float bossStartSecSum = 0.0f;
		float bossFightSecSum = 0.0f;
		uint32_t bossFightCount = 0;

		// クリアできた回の、かかった秒数と残り HP の合計
		float clearSecTotal = 0.0f;
		uint32_t clearHpTotal = 0;

		// 強化ごと：選択肢に出た回数・選ばれた回数・1 回でも取った遊びの数・そのうちクリアした数
		uint32_t offeredCount[Game::UPGRADE_KIND_COUNT] = {};
		uint32_t chosenCount[Game::UPGRADE_KIND_COUNT] = {};
		uint32_t gamesWithUpgrade[Game::UPGRADE_KIND_COUNT] = {};
		uint32_t clearsWithUpgrade[Game::UPGRADE_KIND_COUNT] = {};
	};

	// forcedUpgrade は「出たら必ず取る」強化の番号（-1 なら無し）
	static void PlayCell(Difficulty difficulty, BotSkill skill, int forcedUpgrade, uint32_t gamesPerCell, CellResult* result);
	static void PlayOne(Difficulty difficulty, const BotSkill& skill, int forcedUpgrade, uint32_t seed, CellResult& result);
	static void PrintCell(Difficulty difficulty, const BotSkill& skill, const CellResult& result);

	// 「必ず取る」比べ：難しさ × 腕前 × 強化 8 種を遊ばせて、強化ごとに 1 行ずつ出す
	static void RunForcedUpgrades(uint32_t gamesPerCell);

	// その強化で出るダメージの出どころ（無ければ -1）。「必ず取る」比べで、広場のダメージの何割がその強化からかを出す
	static int GetUpgradeDamageSource(int upgradeKind);

	// 1回の遊びを打ち切るまでの、ゲームの中の秒数（ボットが勝ても負けもせず、ずっと続くのを防ぐ）
	static constexpr float TIME_LIMIT_SEC = 900.0f;

	// ゲームを進める1回ぶんの時間（60fps と同じ）
	static constexpr uint64_t STEP_US = 16667;
	static constexpr float STEP_SEC = 1.0f / 60.0f;

	// 乱数の種の始まり。何回めの遊びかを足して使う。どの組み合わせでも同じ種を使うので、同じ並びの敵で比べられる
	static constexpr uint32_t FIRST_SEED = 1000;
};
