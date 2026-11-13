#pragma once
#include <cstdint>
#include "game/BotPlayer.h"
#include "game/Game.h"

// ボット（BotPlayer）に、ゲームを最初から最後まで何度も遊ばせて、結果を数える。
// ウィンドウも音も使わず、ルール（Game）だけを 1/60 秒ずつ進めるので、1回が 1 秒もかからない。
//
// 「難しさ 3 種 × 腕前 3 種」の 9 通りを、それぞれ同じ回数だけ遊ばせて、
//   ・クリアできた割合、ボスまで行けた割合、どのステージで倒れたか
//   ・何で食らったか（敵の弾・敵の範囲攻撃・ボスのどの攻撃か）
// を std::cout に出す。難しさの付け方が狙いどおりかを、数字で確かめるための道具。
class BotTest
{
public:
	// gamesPerCell は、9 通りの組み合わせ1つあたりの、遊ばせる回数。最後まで動いたら true
	static bool Run(uint32_t gamesPerCell);

private:
	// ステージの数（ふつうのステージ 5 つ + ボス戦）
	static constexpr int STAGE_COUNT = Game::BOSS_STAGE;

	// 食らった原因の種類の数：敵の弾・敵の範囲攻撃・ボスの攻撃（BossAttack の数だけ）
	static constexpr int ENEMY_CAUSE_COUNT = 2;
	static constexpr int CAUSE_COUNT = ENEMY_CAUSE_COUNT + static_cast<int>(BossAttack::Count);

	// 組み合わせ1つぶんの、数えた結果
	struct CellResult
	{
		uint32_t gameCount = 0;
		uint32_t clearCount = 0;
		uint32_t bossReachedCount = 0;
		uint32_t timeoutCount = 0;

		// 倒れたステージごとの回数（[0] がステージ 1。[STAGE_COUNT - 1] がボス戦）
		uint32_t deathCountByStage[STAGE_COUNT] = {};

		// 食らった回数（原因ごと）と、失った HP（ステージごと）
		uint32_t hurtCountByCause[CAUSE_COUNT] = {};
		uint32_t lostHpByStage[STAGE_COUNT] = {};

		// そのステージまで来られた回数（ステージごとの「失った HP の平均」を出すときの分母）
		uint32_t reachedCountByStage[STAGE_COUNT] = {};
		uint32_t dodgeCount = 0;

		// そのステージを終えた回の、かかった秒数の合計と、終えた回数
		float finishedSecByStage[STAGE_COUNT] = {};
		uint32_t finishedCountByStage[STAGE_COUNT] = {};

		// クリアできた回の、かかった秒数と残り HP の合計
		float clearSecTotal = 0.0f;
		uint32_t clearHpTotal = 0;
	};

	static void PlayCell(Difficulty difficulty, const BotSkill& skill, uint32_t gamesPerCell, CellResult* result);
	static void PlayOne(Difficulty difficulty, const BotSkill& skill, uint32_t seed, CellResult& result);
	static void PrintCell(Difficulty difficulty, const BotSkill& skill, const CellResult& result);

	// 1回の遊びを打ち切るまでの、ゲームの中の秒数（ボットが勝ても負けもせず、ずっと続くのを防ぐ）
	static constexpr float TIME_LIMIT_SEC = 900.0f;

	// ゲームを進める1回ぶんの時間（60fps と同じ）
	static constexpr uint64_t STEP_US = 16667;
	static constexpr float STEP_SEC = 1.0f / 60.0f;

	// 乱数の種の始まり。何回めの遊びかを足して使う。どの組み合わせでも同じ種を使うので、同じ並びの敵で比べられる
	static constexpr uint32_t FIRST_SEED = 1000;
};
