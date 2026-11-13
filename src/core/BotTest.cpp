#include "core/BotTest.h"
#include <algorithm>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>
#include "core/FrameTimer.h"

namespace
{
	// ログに出す名前（英数字。コンソールで文字化けしないように）。並び順は Difficulty と同じ
	const char* const DIFFICULTY_NAMES[static_cast<int>(Difficulty::Count)] = { "easy", "normal", "hard" };

	// 食らった原因の名前。最初の2つが敵、その後ろは BossAttack と同じ並び順
	const char* const CAUSE_NAMES[] =
	{
		"enemy_bullet", "enemy_aoe",
		"boss_none", "boss_punch", "boss_bite", "boss_tail_sweep", "boss_cleave_right", "boss_cleave_left", "boss_body_slam",
		"boss_roar_ring", "boss_charge", "boss_cheese_rain", "boss_stack", "boss_spread", "boss_towers", "boss_big_roar",
	};

	// 割合（0～1）を、パーセントの数にする
	float ToPercent(uint32_t count, uint32_t total)
	{
		return (total > 0) ? 100.0f * static_cast<float>(count) / static_cast<float>(total) : 0.0f;
	}

	float Average(float total, uint32_t count)
	{
		return (count > 0) ? total / static_cast<float>(count) : 0.0f;
	}

	// ステージの名前（s1～s5 と、最後は boss）を出す
	void PrintStageName(int index, int stageCount)
	{
		if (index == stageCount - 1)
		{
			std::cout << " boss ";
		}
		else
		{
			std::cout << " s" << (index + 1) << " ";
		}
	}
}

bool BotTest::Run(uint32_t gamesPerCell)
{
	constexpr int DIFFICULTY_COUNT = static_cast<int>(Difficulty::Count);
	constexpr int CELL_COUNT = DIFFICULTY_COUNT * BotPlayer::SKILL_COUNT;
	const uint64_t startUs = FrameTimer::GetNowUs();

	std::cout << "[bot] " << gamesPerCell << " games per cell (difficulty x skill), step 1/60 sec, time limit "
		<< static_cast<int>(TIME_LIMIT_SEC) << " sec" << std::endl;
	for (int i = 0; i < BotPlayer::SKILL_COUNT; i++)
	{
		const BotSkill& skill = BotPlayer::GetSkill(i);
		std::cout << "[bot] skill " << skill.name << ": reaction " << skill.reactionSec << " sec, decides one cat every "
			<< skill.decisionIntervalSec << " sec, misjudges by up to " << skill.judgeErrorM << " m, keeps moving against shooters "
			<< skill.strafeWeight << std::endl;
	}

	// 組み合わせどうしは何も共有しないので、1つずつ別のスレッドで同時に遊ばせる
	std::vector<CellResult> results(CELL_COUNT);
	std::vector<std::thread> threads;
	for (int cell = 0; cell < CELL_COUNT; cell++)
	{
		const Difficulty difficulty = static_cast<Difficulty>(cell / BotPlayer::SKILL_COUNT);
		const BotSkill& skill = BotPlayer::GetSkill(cell % BotPlayer::SKILL_COUNT);
		threads.emplace_back(PlayCell, difficulty, skill, gamesPerCell, &results[cell]);
	}
	for (std::thread& thread : threads)
	{
		thread.join();
	}

	for (int cell = 0; cell < CELL_COUNT; cell++)
	{
		PrintCell(static_cast<Difficulty>(cell / BotPlayer::SKILL_COUNT), BotPlayer::GetSkill(cell % BotPlayer::SKILL_COUNT), results[cell]);
	}

	const uint64_t elapsedUs = FrameTimer::GetNowUs() - startUs;
	std::cout << "[bot] finished " << CELL_COUNT * gamesPerCell << " games in " << elapsedUs / 1000000 << " sec" << std::endl;
	return true;
}

void BotTest::PlayCell(Difficulty difficulty, const BotSkill& skill, uint32_t gamesPerCell, CellResult* result)
{
	for (uint32_t i = 0; i < gamesPerCell; i++)
	{
		PlayOne(difficulty, skill, FIRST_SEED + i, *result);
	}
}

void BotTest::PlayOne(Difficulty difficulty, const BotSkill& skill, uint32_t seed, CellResult& result)
{
	// ボットの乱数は、ゲームの乱数とは別の並びにする（同じ種でも、違う数が出るように掛けてから足す）
	constexpr uint32_t BOT_SEED_SCALE = 7919;
	constexpr uint32_t BOT_SEED_OFFSET = 13;

	Game game;
	game.SetDifficulty(difficulty);
	game.SetRandomSeed(seed);
	game.Reset();
	BotPlayer bot(skill, seed * BOT_SEED_SCALE + BOT_SEED_OFFSET);

	result.gameCount++;
	result.reachedCountByStage[0]++;
	int stageIndex = 0;
	float stageStartSec = 0.0f;
	bool isFinished = false;
	const uint32_t maxStepCount = static_cast<uint32_t>(TIME_LIMIT_SEC / STEP_SEC);
	for (uint32_t step = 0; step < maxStepCount && !isFinished; step++)
	{
		const GameInput input = bot.MakeInput(game, STEP_SEC);
		game.Update(input, STEP_US);

		// 次のステージへ進んだら、数える先を変える
		const int currentIndex = std::min(game.GetStage(), STAGE_COUNT) - 1;
		if (currentIndex > stageIndex)
		{
			result.finishedSecByStage[stageIndex] += game.GetElapsedSec() - stageStartSec;
			result.finishedCountByStage[stageIndex]++;
			stageStartSec = game.GetElapsedSec();
			stageIndex = currentIndex;
			result.reachedCountByStage[stageIndex]++;
			if (game.IsBossStage())
			{
				result.bossReachedCount++;
			}
		}

		for (const GameEvent& event : game.GetEvents())
		{
			if (event.kind == GameEventKind::PlayerHurt)
			{
				// 原因の番号を、数える表の番号に直す（敵の弾 = 0、敵の範囲攻撃 = 1、その後ろにボスの攻撃）
				const int cause = (event.detail >= HurtDetail::BOSS_ATTACK_BASE)
					? ENEMY_CAUSE_COUNT + (event.detail - HurtDetail::BOSS_ATTACK_BASE) : event.detail;
				if (cause >= 0 && cause < CAUSE_COUNT)
				{
					result.hurtCountByCause[cause]++;
				}
				result.lostHpByStage[stageIndex] += static_cast<uint32_t>(event.value);
			}
			else if (event.kind == GameEventKind::Dodged)
			{
				result.dodgeCount++;
			}
		}

		if (game.GetState() == GameState::GameOver)
		{
			result.deathCountByStage[stageIndex]++;
			isFinished = true;
		}
		else if (game.GetState() == GameState::Cleared)
		{
			result.finishedSecByStage[stageIndex] += game.GetElapsedSec() - stageStartSec;
			result.finishedCountByStage[stageIndex]++;
			result.clearCount++;
			result.clearSecTotal += game.GetElapsedSec();
			result.clearHpTotal += static_cast<uint32_t>(game.GetPartyHp());
			isFinished = true;
		}
	}
	if (!isFinished)
	{
		result.timeoutCount++;
	}
}

void BotTest::PrintCell(Difficulty difficulty, const BotSkill& skill, const CellResult& result)
{
	std::cout << std::fixed << std::setprecision(1);
	std::cout << "[bot] " << DIFFICULTY_NAMES[static_cast<int>(difficulty)] << " / " << skill.name
		<< ": clear " << ToPercent(result.clearCount, result.gameCount) << "%"
		<< ", reached boss " << ToPercent(result.bossReachedCount, result.gameCount) << "%"
		<< ", timeout " << ToPercent(result.timeoutCount, result.gameCount) << "%"
		<< ", dodges/game " << Average(static_cast<float>(result.dodgeCount), result.gameCount)
		<< ", clear time " << Average(result.clearSecTotal, result.clearCount) << " sec"
		<< ", hp left on clear " << Average(static_cast<float>(result.clearHpTotal), result.clearCount) << std::endl;

	// どのステージで倒れたか（ボス戦は boss）
	std::cout << "[bot]   died at:";
	for (int i = 0; i < STAGE_COUNT; i++)
	{
		PrintStageName(i, STAGE_COUNT);
		std::cout << ToPercent(result.deathCountByStage[i], result.gameCount) << "%";
	}
	std::cout << std::endl;

	// そのステージまで来られた回の、失った HP の平均
	std::cout << "[bot]   hp lost per stage:";
	for (int i = 0; i < STAGE_COUNT; i++)
	{
		PrintStageName(i, STAGE_COUNT);
		std::cout << Average(static_cast<float>(result.lostHpByStage[i]), result.reachedCountByStage[i]);
	}
	std::cout << std::endl;

	// そのステージを終えた回の、かかった秒数の平均
	std::cout << "[bot]   sec per stage:";
	for (int i = 0; i < STAGE_COUNT; i++)
	{
		PrintStageName(i, STAGE_COUNT);
		std::cout << Average(result.finishedSecByStage[i], result.finishedCountByStage[i]);
	}
	std::cout << std::endl;

	// 何で食らったか（1回の遊びあたりの回数。0 のものは出さない）
	std::cout << "[bot]   hits per game:";
	for (int i = 0; i < CAUSE_COUNT; i++)
	{
		if (result.hurtCountByCause[i] > 0)
		{
			std::cout << " " << CAUSE_NAMES[i] << " " << std::setprecision(2)
				<< Average(static_cast<float>(result.hurtCountByCause[i]), result.gameCount) << std::setprecision(1);
		}
	}
	std::cout << std::endl;
}
