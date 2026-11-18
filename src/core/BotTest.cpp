#include "core/BotTest.h"
#include <algorithm>
#include <cmath>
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

	// ダメージの出どころの名前。並び順は DamageSource と同じ
	const char* const SOURCE_NAMES[DamageSource::COUNT] =
	{
		"ring", "bullet", "shockwave", "lightning", "fusion_ring", "fusion_bullet", "thread",
	};

	// 強化の名前。並び順は UpgradeKind と同じ
	const char* const UPGRADE_NAMES[Game::UPGRADE_KIND_COUNT] =
	{
		"max_hp", "ring_speed", "ring_size", "shockwave", "pincer_lightning", "binding_thread", "second_ring", "tension",
	};

	// 割合（0～1）を、パーセントの数にする
	float ToPercent(float count, float total)
	{
		return (total > 0.0f) ? 100.0f * count / total : 0.0f;
	}

	float ToPercent(uint32_t count, uint32_t total)
	{
		return ToPercent(static_cast<float>(count), static_cast<float>(total));
	}

	float Average(float total, uint32_t count)
	{
		return (count > 0) ? total / static_cast<float>(count) : 0.0f;
	}

	// 食らった出来事の原因の番号を、数える表の番号に直す（敵の弾 = 0、敵の範囲攻撃 = 1、その後ろにボスの攻撃）
	int ToCauseIndex(int hurtDetail)
	{
		constexpr int ENEMY_CAUSE_COUNT = 2;
		return (hurtDetail >= HurtDetail::BOSS_ATTACK_BASE) ? ENEMY_CAUSE_COUNT + (hurtDetail - HurtDetail::BOSS_ATTACK_BASE) : hurtDetail;
	}

	// 生きている（倒れかけでない）敵の数
	int CountLivingEnemies(const Game& game)
	{
		int count = 0;
		for (const Enemy& enemy : game.GetEnemies())
		{
			if (!enemy.IsDying())
			{
				count++;
			}
		}
		return count;
	}
}

bool BotTest::Run(uint32_t gamesPerCell, const std::string& mode)
{
	constexpr int DIFFICULTY_COUNT = static_cast<int>(Difficulty::Count);
	constexpr int CELL_COUNT = DIFFICULTY_COUNT * BotPlayer::SKILL_COUNT;
	const uint64_t startUs = FrameTimer::GetNowUs();

	const bool isNoTiming = (mode == "no-timing");
	if (mode == "force-upgrade")
	{
		RunForcedUpgrades(gamesPerCell);
		const uint64_t forcedElapsedUs = FrameTimer::GetNowUs() - startUs;
		std::cout << "[force] finished in " << forcedElapsedUs / 1000000 << " sec" << std::endl;
		return true;
	}
	if (!mode.empty() && !isNoTiming)
	{
		std::cout << "[bot] unknown --bot-mode " << mode << " (use force-upgrade or no-timing)" << std::endl;
		return false;
	}

	std::cout << "[bot] " << gamesPerCell << " games per cell (difficulty x skill), step 1/60 sec, time limit "
		<< static_cast<int>(TIME_LIMIT_SEC) << " sec" << std::endl;
	if (isNoTiming)
	{
		std::cout << "[bot] mode no-timing: every skill lands 0% of timing hits (never presses)" << std::endl;
	}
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
		BotSkill skill = BotPlayer::GetSkill(cell % BotPlayer::SKILL_COUNT);
		if (isNoTiming)
		{
			skill.timingSuccessRate = 0.0f;
		}
		threads.emplace_back(PlayCell, difficulty, skill, -1, gamesPerCell, &results[cell]);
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

void BotTest::PlayCell(Difficulty difficulty, BotSkill skill, int forcedUpgrade, uint32_t gamesPerCell, CellResult* result)
{
	for (uint32_t i = 0; i < gamesPerCell; i++)
	{
		PlayOne(difficulty, skill, forcedUpgrade, FIRST_SEED + i, *result);
	}
}

void BotTest::RunForcedUpgrades(uint32_t gamesPerCell)
{
	constexpr int DIFFICULTY_COUNT = static_cast<int>(Difficulty::Count);
	constexpr int CELL_COUNT = DIFFICULTY_COUNT * BotPlayer::SKILL_COUNT * Game::UPGRADE_KIND_COUNT;
	constexpr float SEC_PER_MINUTE = 60.0f;
	std::cout << "[force] " << gamesPerCell << " games per cell (difficulty x skill x forced upgrade). "
		<< "The bot always takes the forced upgrade when offered; otherwise it picks as usual" << std::endl;

	std::vector<CellResult> results(CELL_COUNT);
	std::vector<std::thread> threads;
	for (int cell = 0; cell < CELL_COUNT; cell++)
	{
		const int upgrade = cell % Game::UPGRADE_KIND_COUNT;
		const int skillIndex = (cell / Game::UPGRADE_KIND_COUNT) % BotPlayer::SKILL_COUNT;
		const Difficulty difficulty = static_cast<Difficulty>(cell / (Game::UPGRADE_KIND_COUNT * BotPlayer::SKILL_COUNT));
		threads.emplace_back(PlayCell, difficulty, BotPlayer::GetSkill(skillIndex), upgrade, gamesPerCell, &results[cell]);
	}
	for (std::thread& thread : threads)
	{
		thread.join();
	}

	std::cout << std::fixed << std::setprecision(1);
	for (int group = 0; group < DIFFICULTY_COUNT * BotPlayer::SKILL_COUNT; group++)
	{
		const char* difficultyName = DIFFICULTY_NAMES[group / BotPlayer::SKILL_COUNT];
		const char* skillName = BotPlayer::GetSkill(group % BotPlayer::SKILL_COUNT).name;
		float bestClear = 0.0f;
		float worstClear = 100.0f;
		for (int upgrade = 0; upgrade < Game::UPGRADE_KIND_COUNT; upgrade++)
		{
			const CellResult& result = results[group * Game::UPGRADE_KIND_COUNT + upgrade];
			float fieldTotal = 0.0f;
			for (float damage : result.damageBySource[PHASE_FIELD])
			{
				fieldTotal += damage;
			}
			const int source = GetUpgradeDamageSource(upgrade);
			const float ownShare = (source >= 0) ? ToPercent(result.damageBySource[PHASE_FIELD][source], fieldTotal) : 0.0f;
			const float clear = ToPercent(result.clearCount, result.gameCount);
			bestClear = std::max(bestClear, clear);
			worstClear = std::min(worstClear, clear);

			std::cout << "[force] " << difficultyName << " / " << skillName << " / " << UPGRADE_NAMES[upgrade]
				<< ": clear " << clear << "%"
				<< ", boss at " << Average(result.bossStartSecSum, result.bossReachedCount) << " sec"
				<< ", field hp lost " << Average(static_cast<float>(result.lostHp[PHASE_FIELD]), result.gameCount)
				<< ", kills/min " << static_cast<float>(result.fieldKillCount) / std::max(result.fieldSec / SEC_PER_MINUTE, 0.001f)
				<< ", multi-kills/game " << Average(static_cast<float>(result.multiKillTwoCount), result.gameCount)
				<< ", taken " << ToPercent(result.gamesWithUpgrade[upgrade], result.gameCount) << "%"
				<< " (lv " << Average(static_cast<float>(result.chosenCount[upgrade]), result.gamesWithUpgrade[upgrade]) << ")"
				<< ", field ring " << ToPercent(result.damageBySource[PHASE_FIELD][DamageSource::RING], fieldTotal) << "%";
			if (source >= 0)
			{
				std::cout << ", own " << ownShare << "%";
			}
			std::cout << ", boss fight " << Average(result.bossFightSecSum, result.bossFightCount) << " sec" << std::endl;
		}
		std::cout << "[force] " << difficultyName << " / " << skillName << ": clear spread " << bestClear - worstClear
			<< " points (best " << bestClear << "%, worst " << worstClear << "%)" << std::endl;
	}
}

int BotTest::GetUpgradeDamageSource(int upgradeKind)
{
	switch (static_cast<UpgradeKind>(upgradeKind))
	{
	case UpgradeKind::Shockwave:		return DamageSource::SHOCKWAVE;
	case UpgradeKind::PincerLightning:	return DamageSource::LIGHTNING;
	case UpgradeKind::BindingThread:	return DamageSource::THREAD;
	default:							return -1;
	}
}

void BotTest::PlayOne(Difficulty difficulty, const BotSkill& skill, int forcedUpgrade, uint32_t seed, CellResult& result)
{
	// ボットの乱数は、ゲームの乱数とは別の並びにする（同じ種でも、違う数が出るように掛けてから足す）
	constexpr uint32_t BOT_SEED_SCALE = 7919;
	constexpr uint32_t BOT_SEED_OFFSET = 13;
	constexpr float SEC_PER_MINUTE = 60.0f;

	Game game;
	game.SetDifficulty(difficulty);
	game.SetRandomSeed(seed);
	game.Reset();
	BotPlayer bot(skill, seed * BOT_SEED_SCALE + BOT_SEED_OFFSET);
	bot.SetForcedUpgrade(forcedUpgrade);

	result.gameCount++;
	bool isFinished = false;
	bool isBoss = game.IsBossStage();
	bool wasChoosing = false;
	float bossStartSec = 0.0f;
	float lastUpgradeSec = 0.0f;
	bool hasUpgraded = false;
	int lastHurtCause = -1;
	bool tookUpgrade[Game::UPGRADE_KIND_COUNT] = {};

	const uint32_t maxStepCount = static_cast<uint32_t>(TIME_LIMIT_SEC / STEP_SEC);
	for (uint32_t step = 0; step < maxStepCount && !isFinished; step++)
	{
		const GameInput input = bot.MakeInput(game, STEP_SEC);
		const float beforeSec = game.GetElapsedSec();
		game.Update(input, STEP_US);
		const float playedSec = game.GetElapsedSec() - beforeSec;

		// ボス戦に入った
		if (!isBoss && game.IsBossStage())
		{
			isBoss = true;
			bossStartSec = game.GetElapsedSec();
			result.bossReachedCount++;
			result.bossStartSecSum += bossStartSec;

			// スキルがそろう前にボスに入った = 時間切れ
			if (game.GetLevel() < Game::MAX_LEVEL)
			{
				result.timeoutBossCount++;
				result.timeoutBossLevelSum += static_cast<uint32_t>(game.GetLevel());
			}
		}
		const int phase = isBoss ? PHASE_BOSS : PHASE_FIELD;

		// 強化を選ぶ画面に入った：出ている 3 つを数え、前に選んでからの間隔を足す
		const bool isChoosing = (game.GetState() == GameState::UpgradeChoice);
		if (isChoosing && !wasChoosing)
		{
			for (int i = 0; i < Game::UPGRADE_CHOICE_COUNT; i++)
			{
				result.offeredCount[static_cast<int>(game.GetUpgradeOffer(i))]++;
			}
			const float nowSec = game.GetElapsedSec();
			if (!hasUpgraded)
			{
				result.firstUpgradeCount++;
				result.firstUpgradeSecSum += nowSec;
			}
			result.upgradeIntervalSum += nowSec - lastUpgradeSec;
			result.upgradeIntervalCount++;
			lastUpgradeSec = nowSec;
			hasUpgraded = true;
		}
		wasChoosing = isChoosing;

		// 広場で遊んでいる間の、敵の数と 2 体の距離
		if (phase == PHASE_FIELD && game.GetState() == GameState::Playing && playedSec > 0.0f)
		{
			result.fieldSec += playedSec;
			const int living = CountLivingEnemies(game);
			result.aliveEnemySum += static_cast<float>(living);
			result.aliveSampleCount++;
			result.aliveEnemyMax = std::max(result.aliveEnemyMax, living);
			const int phaseIndex = std::clamp(game.GetPhase(), 1, SpawnDirector::PHASE_COUNT) - 1;
			result.aliveByPhaseSum[phaseIndex] += static_cast<float>(living);
			result.aliveByPhaseCount[phaseIndex]++;
			if (living == 0 && game.GetElapsedSec() > EMPTY_IGNORE_SEC)
			{
				result.emptySec += playedSec;
			}
			if (living <= 1 && game.GetElapsedSec() > EMPTY_IGNORE_SEC)
			{
				result.lowEnemySec += playedSec;
			}
			if (game.IsWaveBreather())
			{
				result.breatherSec += playedSec;
			}
			if (!game.IsFused())
			{
				const float separation = Vec2::Distance(game.GetPlayer(0).position, game.GetPlayer(1).position);
				result.separationSum += separation;
				result.separationSqSum += separation * separation;
				result.separationSampleCount++;
			}
		}

		for (const GameEvent& event : game.GetEvents())
		{
			switch (event.kind)
			{
			case GameEventKind::PlayerHurt:
			{
				const int cause = ToCauseIndex(event.detail);
				if (cause >= 0 && cause < CAUSE_COUNT)
				{
					result.hurtCountByCause[cause]++;
					lastHurtCause = cause;
				}
				result.lostHp[phase] += static_cast<uint32_t>(event.value);
				break;
			}
			case GameEventKind::RingHit:
			case GameEventKind::BulletHit:
			case GameEventKind::LightningStruck:
				if (event.detail >= 0 && event.detail < DamageSource::COUNT)
				{
					result.damageBySource[phase][event.detail] += static_cast<float>(event.value);
				}
				break;
			case GameEventKind::EnemyKilled:
				// 得点が 0 のものは、ボスの前に残った敵を消しただけ（倒していない）ので、数えない
				if (phase == PHASE_FIELD && event.value > 0)
				{
					result.fieldKillCount++;
				}
				break;
			case GameEventKind::UpgradeChosen:
				if (event.value >= 0 && event.value < Game::UPGRADE_KIND_COUNT)
				{
					result.chosenCount[event.value]++;
					tookUpgrade[event.value] = true;
				}
				break;
			case GameEventKind::Dodged:
				result.dodgeCount++;
				break;
			case GameEventKind::TimingHit:
				result.timingHitCount++;
				break;
			case GameEventKind::MultiKill:
				// 2 体目で 1 回・3 体目でもう 1 回出るので、「2 体目の出来事」= 串刺しの片道の数、「3 体目の出来事」= 3 体以上の片道の数
				if (phase == PHASE_FIELD && event.value == 2)
				{
					result.multiKillTwoCount++;
				}
				else if (phase == PHASE_FIELD && event.value == 3)
				{
					result.multiKillThreeCount++;
				}
				break;
			case GameEventKind::OrbDropped:
				(event.detail != 0) ? result.healOrbDropped++ : result.expOrbDropped++;
				break;
			case GameEventKind::OrbCollected:
				(event.detail != 0) ? result.healOrbCollected++ : result.expOrbCollected++;
				break;
			case GameEventKind::OrbExpired:
				if (event.detail == 0)
				{
					result.expOrbExpired++;
				}
				break;
			default:
				break;
			}
		}

		if (game.GetState() == GameState::GameOver)
		{
			if (isBoss)
			{
				result.bossDeathCount++;
			}
			else
			{
				const int minute = std::min(static_cast<int>(game.GetElapsedSec() / SEC_PER_MINUTE), DEATH_MINUTE_COUNT - 1);
				result.fieldDeathByMinute[minute]++;
			}
			if (lastHurtCause >= 0)
			{
				result.deathCountByCause[lastHurtCause]++;
			}
			isFinished = true;
		}
		else if (game.GetState() == GameState::Cleared)
		{
			result.clearCount++;
			result.clearSecTotal += game.GetElapsedSec();
			result.clearHpTotal += static_cast<uint32_t>(game.GetPartyHp());
			result.bossFightSecSum += game.GetElapsedSec() - bossStartSec;
			result.bossFightCount++;
			isFinished = true;
		}
	}
	if (!isFinished)
	{
		result.timeoutCount++;
	}

	const bool isCleared = (game.GetState() == GameState::Cleared);
	for (int i = 0; i < Game::UPGRADE_KIND_COUNT; i++)
	{
		if (tookUpgrade[i])
		{
			result.gamesWithUpgrade[i]++;
			if (isCleared)
			{
				result.clearsWithUpgrade[i]++;
			}
		}
	}
}

void BotTest::PrintCell(Difficulty difficulty, const BotSkill& skill, const CellResult& result)
{
	constexpr float SEC_PER_MINUTE = 60.0f;

	std::cout << std::fixed << std::setprecision(1);
	std::cout << "[bot] " << DIFFICULTY_NAMES[static_cast<int>(difficulty)] << " / " << skill.name
		<< ": clear " << ToPercent(result.clearCount, result.gameCount) << "%"
		<< ", reached boss " << ToPercent(result.bossReachedCount, result.gameCount) << "%"
		<< ", timeout " << ToPercent(result.timeoutCount, result.gameCount) << "%"
		<< ", dodges/game " << Average(static_cast<float>(result.dodgeCount), result.gameCount)
		<< ", timing hits/game " << Average(static_cast<float>(result.timingHitCount), result.gameCount)
		<< ", clear time " << Average(result.clearSecTotal, result.clearCount) << " sec"
		<< ", hp left on clear " << Average(static_cast<float>(result.clearHpTotal), result.clearCount) << std::endl;

	// ボスが出た時刻・ボス戦の秒数・強化の間隔
	std::cout << "[bot]   boss starts at " << Average(result.bossStartSecSum, result.bossReachedCount) << " sec"
		<< ", boss fight " << Average(result.bossFightSecSum, result.bossFightCount) << " sec (cleared runs)"
		<< ", first upgrade at " << Average(result.firstUpgradeSecSum, result.firstUpgradeCount) << " sec"
		<< ", upgrade interval " << Average(result.upgradeIntervalSum, result.upgradeIntervalCount) << " sec" << std::endl;

	// 串刺し（片道で 2 体以上）の回数・時間切れでボスに入った割合とそのときのレベル
	const float multiKillPerGame = Average(static_cast<float>(result.multiKillTwoCount), result.gameCount);
	const float multiKillThreePerGame = Average(static_cast<float>(result.multiKillThreeCount), result.gameCount);
	std::cout << "[bot]   multi-kills/game " << multiKillPerGame
		<< " (exactly 2: " << multiKillPerGame - multiKillThreePerGame << ", 3+: " << multiKillThreePerGame << ")"
		<< ", boss by time limit " << ToPercent(result.timeoutBossCount, result.bossReachedCount) << "% of boss runs"
		<< " (avg level " << Average(static_cast<float>(result.timeoutBossLevelSum), result.timeoutBossCount) << ")"
		<< ", 0-1 enemies " << ToPercent(result.lowEnemySec, result.fieldSec) << "% of field"
		<< ", wave breather " << ToPercent(result.breatherSec, result.fieldSec) << "% of field" << std::endl;

	// 広場の流れ：敵が 0 体の秒数（1 回の遊びあたり）・同時にいた敵・倒す速さ・2 体の距離
	const float separationMean = Average(result.separationSum, result.separationSampleCount);
	const float separationVar = std::max(Average(result.separationSqSum, result.separationSampleCount) - separationMean * separationMean, 0.0f);
	std::cout << "[bot]   field: " << Average(result.fieldSec, result.gameCount) << " sec/game"
		<< ", empty " << Average(result.emptySec, result.gameCount) << " sec/game (" << ToPercent(result.emptySec, result.fieldSec) << "%)"
		<< ", alive avg " << Average(result.aliveEnemySum, result.aliveSampleCount) << " max " << result.aliveEnemyMax
		<< ", kills/min " << static_cast<float>(result.fieldKillCount) / std::max(result.fieldSec / SEC_PER_MINUTE, 0.001f)
		<< ", cat distance " << separationMean << " +- " << std::sqrt(separationVar) << " m" << std::endl;

	// 同時にいた敵の平均を、段階ごとに（その段階まで進めた遊びだけ）
	std::cout << "[bot]   alive by phase:";
	for (int i = 0; i < SpawnDirector::PHASE_COUNT; i++)
	{
		std::cout << " p" << (i + 1) << " " << Average(result.aliveByPhaseSum[i], result.aliveByPhaseCount[i]);
	}
	std::cout << std::endl;

	// 玉：経験値の玉を拾った割合・消えた割合（残りは、ボス戦に入ったときや倒れたときに落ちていたもの）と、回復の玉を拾った割合
	std::cout << "[bot]   orbs: exp collected " << ToPercent(result.expOrbCollected, result.expOrbDropped) << "%"
		<< " expired " << ToPercent(result.expOrbExpired, result.expOrbDropped) << "%"
		<< " (" << Average(static_cast<float>(result.expOrbDropped), result.gameCount) << " dropped/game)"
		<< ", heal collected " << ToPercent(result.healOrbCollected, result.healOrbDropped) << "%"
		<< " (" << Average(static_cast<float>(result.healOrbDropped), result.gameCount) << " dropped/game)" << std::endl;

	// ダメージの出どころ（広場・ボス戦）
	for (int phase = 0; phase < PHASE_COUNT; phase++)
	{
		float total = 0.0f;
		for (float damage : result.damageBySource[phase])
		{
			total += damage;
		}
		std::cout << "[bot]   damage " << ((phase == PHASE_FIELD) ? "field" : "boss ") << ": ring "
			<< ToPercent(result.damageBySource[phase][DamageSource::RING], total) << "%";
		for (int source = 1; source < DamageSource::COUNT; source++)
		{
			if (result.damageBySource[phase][source] > 0.0f)
			{
				std::cout << " " << SOURCE_NAMES[source] << " " << ToPercent(result.damageBySource[phase][source], total) << "%";
			}
		}
		std::cout << std::endl;
	}

	// いつ倒れたか（広場は 1 分ごと。最後の欄はそれより後）
	std::cout << "[bot]   died at:";
	for (int i = 0; i < DEATH_MINUTE_COUNT; i++)
	{
		std::cout << " " << i << "m " << ToPercent(result.fieldDeathByMinute[i], result.gameCount) << "%";
	}
	std::cout << " boss " << ToPercent(result.bossDeathCount, result.gameCount) << "%" << std::endl;

	// 失った HP（広場・ボス戦）と、何で食らったか（1回の遊びあたりの回数。0 のものは出さない）
	std::cout << "[bot]   hp lost: field " << Average(static_cast<float>(result.lostHp[PHASE_FIELD]), result.gameCount)
		<< " boss " << Average(static_cast<float>(result.lostHp[PHASE_BOSS]), result.bossReachedCount) << std::endl;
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
	std::cout << "[bot]   death cause:";
	for (int i = 0; i < CAUSE_COUNT; i++)
	{
		if (result.deathCountByCause[i] > 0)
		{
			std::cout << " " << CAUSE_NAMES[i] << " " << result.deathCountByCause[i];
		}
	}
	std::cout << std::endl;

	// 強化ごと：出たうちの選ばれた割合 / 1 回でも取った遊びのクリア率
	std::cout << "[bot]   upgrades (picked when offered / clear rate when taken):";
	for (int i = 0; i < Game::UPGRADE_KIND_COUNT; i++)
	{
		std::cout << " " << UPGRADE_NAMES[i] << " " << ToPercent(result.chosenCount[i], result.offeredCount[i]) << "%/"
			<< ToPercent(result.clearsWithUpgrade[i], result.gamesWithUpgrade[i]) << "%";
	}
	std::cout << std::endl;
}
