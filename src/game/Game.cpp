#include "game/Game.h"
#include <algorithm>
#include <cmath>

namespace
{
	constexpr float US_PER_SEC = 1000000.0f;
	constexpr float TWO_PI = 6.2831853f;

	// 難しさごとの数値。並び順は Difficulty と同じにすること。
	// 敵の HP は変えない。変えるのは「何体・どう混ざって出るか」「予告を見てから動ける時間」「受けられるダメージ」
	// 敵の出し方（何体・どう混ざって出るか・出す間隔）は、SpawnDirector が持つ
	struct DifficultySpec
	{
		int startMaxHp;				// 最初の最大 HP
		float aoeWarningSec;		// 範囲攻撃の予告の長さ
		float bossCastScale;		// ボスの予備動作の長さの倍率
		int bossBarrierHitCount;	// ボスの「ため咆哮」を止めるのに必要な、リングを当てる回数

		// Reset のたびに、乱数を空回しする回数。前の作り（ステージ 1 の敵の順番を、乱数で混ぜていた）と同じ数だけ回す。
		// ボス戦の撮影（game_boss）は、ボスの動きの検査に使っていて、ボスの乱数の並びが前と同じでないと、同じ時刻で同じ絵にならないため
		int legacyResetDrawCount;

		// よろいの敵（Tank）を何体倒すごとに、回復の玉を 1 個落とすか（1 = 毎回）
		int tankHealEvery;

		// 広場の時間切れ（秒）。この秒数たったら、スキルがそろっていなくてもボス戦になる。
		// やさしい・ふつうは、進めなくなる人を出さないための保険（画面に出さない）。
		// むずかしいは 2:30 で、画面に残り時間を出す（持ち主の案「時間制限で敵をいっぱい倒して経験値を取得、時間切れでボス戦」。
		// 「時間内にどれだけ整えられるか」の遊びにする）
		float fieldTimeLimitSec;

		// 次のレベルまでに要る経験値の割合（100 = Progression の表のとおり）。
		// むずかしいは多めにして、2:30 の時間切れまでに 8 個そろうかどうかを、平均的な腕前でちょうど五分五分にする
		int expPercent;
	};
	// 2 回目の合わせ直し: ふつうの予告 1.0 → 1.3 秒（回復の玉を減らし、レベルアップのボムを無くした後、初心者のクリア率が 12% まで下がった。
	// 予告を長くすると、見てから動くのが遅い人ほど助かる）。むずかしいの予告 0.78 → 0.72 秒・ボスの予備動作の倍率 0.85 → 0.70
	// （むずかしいの上手が 96% で、狙いの 70～90% より高かった。ふつうのボスは撮影 game_boss の検査に使っているので変えない）
	// 3 回目の合わせ直しで、ふつうの回復の玉を「Tank 2 体ごと」→「3 体ごと」に減らして測ったが、元の 2 体ごとに戻した。
	// ふつうの腕前のボットは、どちらでも HP がほとんど減らず（減る 5.0・戻る 5.7）、緊張は変わらなかった。
	// いっぽう初心者は、3 分台に倒れる割合が 21% → 27% に増えた（3 分遊んでから最初へ戻されるのが、いちばんつらい）。
	// むずかしいの最初の最大 HP は 8 → 7（結びの糸を外し、段階 4 の Turret を 1 体にした後、ふつうの腕前 62%・上手 95% で、
	// 狙いの 30～55%・70～90% よりやさしかった。7 にして 47%・86%）
	const DifficultySpec DIFFICULTY_SPECS[static_cast<int>(Difficulty::Count)] =
	{
		{ 12, 1.35f, 1.25f, 3, 3, 1, 300.0f, 100 },	// Easy
		// ふつうの最初の最大 HP は 8 → 10 に戻した（10 回目）。8 は、予告を全部よけるボットのクリア率に合わせて下げた数字で、人には厳しすぎるおそれがある
		// （人は、見ていない側の猫が食らう。初心者のボットでも、弾を 1 試合 5.5 回食らっている）。予告 1.1 秒・回復はよろい 3 体に 1 回は、そのまま
		{ 10, 1.10f, 1.00f, 4, 4, 3, 300.0f, 100 },	// Normal
		{  7, 0.72f, 0.65f, 5, 5, 3, 150.0f, 120 },	// Hard
	};

	const DifficultySpec& GetSpec(Difficulty difficulty)
	{
		return DIFFICULTY_SPECS[static_cast<int>(difficulty)];
	}

	bool IsRangedAttacker(EnemyKind kind)
	{
		return kind == EnemyKind::Ranged || kind == EnemyKind::Turret;
	}

	bool AreCirclesTouching(const Vec2& centerA, float radiusA, const Vec2& centerB, float radiusB)
	{
		// 平方根を取らずに、2乗どうしで比べる（結果は同じで、計算が軽い）
		const float radiusSum = radiusA + radiusB;
		return (centerA - centerB).LengthSquared() <= radiusSum * radiusSum;
	}
}

Game::Game()
{
	Reset();
}

void Game::Reset()
{
	m_state = GameState::Playing;
	m_isTutorial = false;
	m_isInvincible = false;
	m_boss.Stop();
	m_enemies.clear();
	m_bullets.clear();
	m_aoeWarnings.clear();
	m_events.clear();

	// 乱数はここで巻き戻さない。巻き戻すと、遊び直すたびに敵の出方も強化の選択肢もまったく同じになってしまう

	m_partyMaxHp = GetSpec(m_difficulty).startMaxHp;
	m_partyHp = m_partyMaxHp;
	m_isBossFight = false;
	m_isBossIncoming = false;
	m_bossIncomingRemainingSec = 0.0f;
	m_isDismissingEnemies = false;
	m_progression.Reset(GetSpec(m_difficulty).expPercent);
	m_orbs.clear();
	m_pendingLevelUps = 0;
	m_tankKillCount = 0;
	m_graceRemainingSec = 0.0f;
	m_score = 0;
	m_ringSpeedMultiplier = 1.0f;
	m_invincibleRemainingSec = 0.0f;
	for (float& invincibleSec : m_playerInvincibleSec)
	{
		invincibleSec = 0.0f;
	}
	m_frameHurtAmount = 0;
	m_playerHalfWidth = ARENA_RADIUS;
	m_playerHalfDepth = ARENA_RADIUS;
	for (int& level : m_upgradeLevels)
	{
		level = 0;
	}
	m_upgradeCursor = 0;
	m_lightningRemainingSec = 0.0f;
	m_shards.clear();
	m_shardCount = 0;
	m_fusionRemainingSec = 0.0f;
	m_fusionElapsedSec = 0.0f;
	for (float& cooldownSec : m_shockwaveCooldownSec)
	{
		cooldownSec = 0.0f;
	}
	m_ringDistanceFromPlayer1 = 0.0f;
	m_isRingHeadingToPlayer2 = true;
	m_stateElapsedSec = 0.0f;
	m_elapsedSec = 0.0f;
	ResetTiming();

	// 重なって出てくると2体を結ぶ線の向きが決まらないので、左右に離して置く
	m_players[0] = PlayerState();
	m_players[1] = PlayerState();
	m_players[0].position = Vec2(-PLAYER_SPAWN_OFFSET_X, 0.0f);
	m_players[1].position = Vec2(PLAYER_SPAWN_OFFSET_X, 0.0f);

	m_spawnDirector.Reset(m_difficulty, ARENA_RADIUS);
	for (int i = 0; i < GetSpec(m_difficulty).legacyResetDrawCount; i++)
	{
		m_random.NextIndex(1);
	}
}

void Game::StartTutorial()
{
	// 敵は Tutorial が1体ずつ出す（広場の敵を出す係は、練習中は動かさない）
	Reset();
	m_isTutorial = true;
}

bool Game::IsTutorial() const
{
	return m_isTutorial;
}

void Game::SpawnEnemyAt(EnemyKind kind, const Vec2& position, bool isPassive)
{
	m_enemies.emplace_back(kind, ClampInsideArena(position, ENEMY_SPAWN_WALL_MARGIN));
	m_enemies.back().SetId(m_nextEnemyId++);
	m_enemies.back().SetPassive(isPassive);
}

void Game::SetRandomSeed(uint32_t seed)
{
	m_random = Random(seed);
}

void Game::GrantUpgrade(UpgradeKind kind)
{
	ApplyUpgrade(kind);
}

void Game::SetInvincible(bool isInvincible)
{
	m_isInvincible = isInvincible;
}

void Game::SetDifficulty(Difficulty difficulty)
{
	m_difficulty = difficulty;
}

Difficulty Game::GetDifficulty() const
{
	return m_difficulty;
}

float Game::GetAoeWarningSec() const
{
	return GetSpec(m_difficulty).aoeWarningSec;
}

void Game::SetPlayerBounds(float halfWidth, float halfDepth)
{
	m_playerHalfWidth = std::min(halfWidth, ARENA_RADIUS);
	m_playerHalfDepth = std::min(halfDepth, ARENA_RADIUS);
}

void Game::PlacePlayers(const Vec2& position1, const Vec2& position2)
{
	m_players[0].position = ClampInsideArena(position1, PLAYER_RADIUS);
	m_players[1].position = ClampInsideArena(position2, PLAYER_RADIUS);
	m_ringDistanceFromPlayer1 = 0.0f;
	ResetTripKills();
	m_isRingHeadingToPlayer2 = true;
}

void Game::SpawnOrbAt(const Vec2& position, int value, bool isHeal)
{
	AddOrb(position, value, isHeal);
}

void Game::GrantShards(int count)
{
	m_shardCount = std::min(m_shardCount + count, SHARD_MAX_COUNT);
}

void Game::StartBossFight(bool isInvincible)
{
	Reset();
	m_isInvincible = isInvincible;
	BeginBossFight();
	m_isBossAppearancePending = true;
}

void Game::Update(const GameInput& input, uint64_t deltaUs)
{
	m_events.clear();
	if (m_isBossAppearancePending)
	{
		m_isBossAppearancePending = false;
		AddEvent(GameEventKind::BossAppeared, m_boss.GetPosition());
	}

	// 時間が進まないフレームでは、何もしない（ヒットストップや、敵の紹介で一瞬止めるときに、App が 0 を渡してくる）。
	// 出来事だけは消しておく。残したままだと、止まっている間じゅう同じ音と演出がくり返されてしまう
	if (deltaUs == 0)
	{
		// 止まっている間に「押した瞬間」があったら、覚えておいて、次に進むフレームで数える。
		// 覚えておかないと、敵を倒した瞬間の止まりと重なった短い押し（タイミング打ち・合体）が、無かったことになる
		m_isFusePressQueued = m_isFusePressQueued || (input.isFuseDown && !m_wasFuseDown);
		for (int i = 0; i < PLAYER_COUNT; i++)
		{
			m_isFirePressQueued[i] = m_isFirePressQueued[i] || (input.players[i].isFiring && !m_wasFiring[i]);
		}
		return;
	}
	const float deltaSec = std::min(static_cast<float>(deltaUs) / US_PER_SEC, MAX_STEP_SEC);
	m_stateElapsedSec += deltaSec;

	switch (m_state)
	{
	case GameState::Playing:
		UpdatePlaying(input, deltaSec);
		break;

	case GameState::UpgradeChoice:
		// 選んでいる間はゲームを止めておく
		UpdateUpgradeChoice(input);
		break;

	case GameState::Cleared:
	case GameState::GameOver:
	{
		// 操作は受け付けず、残っている弾や演出だけをゆっくり動かす
		const float slowDeltaSec = deltaSec * END_SLOW_TIME_SCALE;
		m_elapsedSec += slowDeltaSec;
		UpdateEnemies(slowDeltaSec);
		UpdateBullets(slowDeltaSec);
		if (input.isRetryPressed && m_stateElapsedSec >= RETRY_ACCEPT_DELAY_SEC)
		{
			// ボス戦で倒れたときは、広場まで戻さずに、ボス戦の最初からやり直す（強化もそのまま）。
			// 何度も挑んで攻撃を覚える戦いなので、毎回 広場の 4 分をやり直させない
			if (m_state == GameState::GameOver && IsBossStage())
			{
				ChangeState(GameState::Playing);
				BeginBossFight();
			}
			else
			{
				Reset();
			}
		}
		break;
	}
	}

	// 「押した瞬間」を見分けるために、今回の操作を覚えておく。どの状態でも毎回覚える
	// （遊んでいる最中から押しっぱなしだったボタンを、選択画面で「今押した」と数えないため）
	m_previousMenuDirection = input.menuDirection;
	m_wasConfirmDown = input.isConfirmDown;
	m_wasFuseDown = input.isFuseDown;
	m_isFusePressQueued = false;
	for (int i = 0; i < PLAYER_COUNT; i++)
	{
		m_wasFiring[i] = input.players[i].isFiring;
		m_isFirePressQueued[i] = false;
	}
}

void Game::UpdateUpgradeChoice(const GameInput& input)
{
	if (m_stateElapsedSec < UPGRADE_ACCEPT_DELAY_SEC)
	{
		return;
	}

	// 左右は、倒した瞬間（押した瞬間）に1つだけ動かす。端では止まる
	const bool isMovePressed = (input.menuDirection != GameInput::MENU_NONE) && (input.menuDirection != m_previousMenuDirection);
	if (isMovePressed)
	{
		const int nextCursor = std::clamp(m_upgradeCursor + input.menuDirection, 0, UPGRADE_CHOICE_COUNT - 1);
		if (nextCursor != m_upgradeCursor)
		{
			m_upgradeCursor = nextCursor;
			AddEvent(GameEventKind::UpgradeCursorMoved, Vec2());
		}
	}

	// 決定は、カーソルが合っているものに対してだけ効く（選ぶ → 確かめる → 決める、の順になる）
	const bool isConfirmPressed = input.isConfirmDown && !m_wasConfirmDown;
	if (isConfirmPressed)
	{
		const UpgradeKind chosen = m_upgradeOffers[m_upgradeCursor];
		ApplyUpgrade(chosen);
		m_pendingLevelUps = std::max(m_pendingLevelUps - 1, 0);
		ChangeState(GameState::Playing);
		m_graceRemainingSec = UPGRADE_GRACE_SEC;
		AddEvent(GameEventKind::UpgradeChosen, Vec2(), 0.0f, static_cast<int>(chosen));
	}
}

void Game::UpdatePlaying(const GameInput& input, float deltaSec)
{
	m_elapsedSec += deltaSec;
	m_invincibleRemainingSec = std::max(m_invincibleRemainingSec - deltaSec, 0.0f);
	for (float& invincibleSec : m_playerInvincibleSec)
	{
		invincibleSec = std::max(invincibleSec - deltaSec, 0.0f);
	}
	m_graceRemainingSec = std::max(m_graceRemainingSec - deltaSec, 0.0f);
	UpdateFusion(input, deltaSec);
	UpdatePlayers(input, deltaSec);
	UpdateOrbs(deltaSec);
	UpdateShards(deltaSec);
	UpdateRing(deltaSec);
	UpdateTimingHits(input, deltaSec);
	UpdateSpawning(deltaSec);
	UpdateEnemies(deltaSec);
	UpdateBindingThread();
	UpdateBoss(deltaSec);
	UpdateRingHits();
	UpdateEnemyAttacks();
	UpdateAim();
	UpdateShooting(input, deltaSec);
	UpdateLightning(deltaSec);
	UpdateBullets(deltaSec);
	UpdateAoeWarnings(deltaSec);
	CollectBossEvents();

	// このフレームに食らった分を、1 つの出来事にして出す（2 体が同時に食らったら、2 回ぶんの 1 つの出来事になる）
	FlushHurtEvent();

	// しぼむ演出が終わった敵を消す
	m_enemies.erase(std::remove_if(m_enemies.begin(), m_enemies.end(),
		[](const Enemy& enemy) { return enemy.IsGone(); }), m_enemies.end());

	// 練習中は、レベルもクリアもゲームオーバーも起こさない
	if (m_isTutorial)
	{
		return;
	}

	if (m_isBossFight)
	{
		CheckBossCleared();
	}
	else
	{
		UpdateFieldProgress(deltaSec);
	}

	if (m_partyHp <= 0 && m_state == GameState::Playing)
	{
		ChangeState(GameState::GameOver);
		AddEvent(GameEventKind::GameOver, Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f));
	}
}

void Game::UpdatePlayers(const GameInput& input, float deltaSec)
{
	// 合体している間は、左右どちらの操作でも動かせる（2体ぶんの操作を足したものを、2体に同じように渡す）。
	// 2体は同じ場所から同じ動きをするので、ずっと重なったまま1体として動く
	const bool isFused = IsFused();
	const Vec2 fusedMove = input.players[0].move + input.players[1].move;

	for (int i = 0; i < PLAYER_COUNT; i++)
	{
		PlayerState& player = m_players[i];

		player.hurtElapsedSec += deltaSec;

		// 向きと強さに分ける。強さは 1 までに抑える（キーを斜めに押しても速くならないように）。
		// スティックを少しだけ倒したときは、そのぶんゆっくり動く
		const Vec2 move = isFused ? fusedMove : input.players[i].move;
		const Vec2 direction = move.Normalized();
		const float strength = std::min(move.Length(), 1.0f);
		player.velocity = direction * (GetPlayerMoveSpeed() * strength);

		// ほんの少しの入力では向きを変えない（スティックを戻す途中で、猫が逆を向いてしまうのを防ぐ）
		if (strength > FACING_INPUT_THRESHOLD)
		{
			player.facing = direction;
		}

		// 体が壁にめり込まないよう、半径ぶん内側で止める
		player.position = ClampPlayerPosition(player.position + player.velocity * deltaSec);

		// 敵の体に入り込めないよう、重なっているぶんだけ敵の中心から外へ押し出す
		for (const Enemy& enemy : m_enemies)
		{
			// 倒れかけの敵と、空中にいるボス（真下を通り抜けられる）には押されない
			const bool isAirborneBoss = (enemy.GetKind() == EnemyKind::Boss && m_boss.IsAirborne());
			if (enemy.IsDying() || isAirborneBoss)
			{
				continue;
			}
			const Vec2 fromEnemy = player.position - enemy.GetPosition();
			const float distance = fromEnemy.Length();
			const float radiusSum = PLAYER_RADIUS + enemy.GetSpec().radius;
			if (distance < radiusSum && distance > 0.0f)
			{
				player.position += fromEnemy / distance * (radiusSum - distance);
			}
		}
	}

	// 2 体どうしも重ならない（合体中は 1 体なので、何もしない）
	if (!isFused)
	{
		SeparatePlayers();
	}
}

Vec2 Game::ClampPlayerPosition(const Vec2& position) const
{
	// 舞台の円の内側（体の半径ぶん）と、控室の四角の内側の両方に収める
	Vec2 clamped = ClampInsideArena(position, PLAYER_RADIUS);
	clamped.x = std::clamp(clamped.x, -m_playerHalfWidth + PLAYER_RADIUS, m_playerHalfWidth - PLAYER_RADIUS);
	clamped.y = std::clamp(clamped.y, -m_playerHalfDepth + PLAYER_RADIUS, m_playerHalfDepth - PLAYER_RADIUS);
	return clamped;
}

void Game::SeparatePlayers()
{
	// 中心の距離が PLAYER_RADIUS × 2 より近ければ、重なった分の半分ずつ、反対向きへ押し戻す
	const float minDistance = PLAYER_RADIUS * 2.0f;
	Vec2 fromFirst = m_players[1].position - m_players[0].position;
	float distance = fromFirst.Length();
	if (distance >= minDistance)
	{
		return;
	}

	// ぴったり重なっていると向きが決まらないので、1P が左・2P が右になる向きで分ける
	const Vec2 direction = (distance > 0.0f) ? fromFirst / distance : Vec2(1.0f, 0.0f);
	const float halfOverlap = (minDistance - distance) * 0.5f;
	m_players[0].position = ClampPlayerPosition(m_players[0].position - direction * halfOverlap);
	m_players[1].position = ClampPlayerPosition(m_players[1].position + direction * halfOverlap);

	// 片方が壁ぎわで押し戻しきれなかったら、残りを相手に回す（壁の内側に収めたまま、重なりを無くす）
	for (int i = 0; i < PLAYER_COUNT; i++)
	{
		fromFirst = m_players[1].position - m_players[0].position;
		distance = fromFirst.Length();
		if (distance >= minDistance - SEPARATION_EPSILON)
		{
			return;
		}
		const Vec2 pushDirection = (distance > 0.0f) ? fromFirst / distance : direction;
		const float remaining = minDistance - distance;
		const int mover = (i == 0) ? 1 : 0;
		const float sign = (mover == 1) ? 1.0f : -1.0f;
		m_players[mover].position = ClampPlayerPosition(m_players[mover].position + pushDirection * (remaining * sign));
	}
}

void Game::UpdateRing(float deltaSec)
{
	// 合体している間は、往復する相手がいないので、猫のまわりを回る
	if (IsFused())
	{
		m_fusionRingAngleRad += FUSION_RING_ANGULAR_SPEED * deltaSec;
		if (m_fusionRingAngleRad >= TWO_PI)
		{
			// 1周するごとに、衝撃波の強化を持っていれば出す（ふだんの「猫に届いたとき」の代わり）
			m_fusionRingAngleRad -= TWO_PI;
			ResetTripKills();
			m_shockwaveCooldownSec[0] = 0.0f;
			EmitShockwave(0);
		}
		return;
	}

	const float lineLength = Vec2::Distance(m_players[0].position, m_players[1].position);
	const float step = RING_SPEED * m_ringSpeedMultiplier * deltaSec;
	m_ringDistanceFromPlayer1 += m_isRingHeadingToPlayer2 ? step : -step;

	for (float& cooldownSec : m_shockwaveCooldownSec)
	{
		cooldownSec = std::max(cooldownSec - deltaSec, 0.0f);
	}

	// 端（猫の所）に届いたら折り返す。衝撃波の強化を持っていれば、届いた猫のまわりに出す。
	// 2 本目のリングは 1 本目と逆向きに走るので、同じ瞬間に反対の猫に届く
	const bool hasSecondRing = (GetRingCount() > 1);
	for (float& sinceSec : m_sinceRingArrivedSec)
	{
		sinceSec += deltaSec;
	}
	if (m_isRingHeadingToPlayer2 && m_ringDistanceFromPlayer1 >= lineLength)
	{
		m_isRingHeadingToPlayer2 = false;
		OnRingArrived(1);
		if (hasSecondRing)
		{
			EmitShockwave(0);
		}
	}
	else if (!m_isRingHeadingToPlayer2 && m_ringDistanceFromPlayer1 <= 0.0f)
	{
		m_isRingHeadingToPlayer2 = true;
		OnRingArrived(0);
		if (hasSecondRing)
		{
			EmitShockwave(1);
		}
	}

	// 端での行き過ぎに加えて、2体が急に近づいて線が縮んだときも、線からはみ出さないように収める
	m_ringDistanceFromPlayer1 = std::clamp(m_ringDistanceFromPlayer1, 0.0f, lineLength);
}

void Game::OnRingArrived(int playerIndex)
{
	EmitShockwave(playerIndex);
	m_sinceRingArrivedSec[playerIndex] = 0.0f;

	// 片道が 1 つ終わった（2 本目のリングも、同じ瞬間に反対の猫に着く）。串刺しの数え直し
	ResetTripKills();

	// 強くなっている片道が残っていれば 1 つ減らし、使い切ったら、ためなおし（敵を TIMING_CHARGE_FULL / TIMING_CHARGE_PER_KILL 体倒すまで使えない）。
	// 練習中は倒す敵がいないので、今までどおり TIMING_COOLDOWN_SEC で戻す（練習の手順「2 回決める」が止まらないように）
	if (m_boostedTripsRemaining > 0)
	{
		m_boostedTripsRemaining--;
		if (m_boostedTripsRemaining == 0)
		{
			if (m_isTutorial)
			{
				m_timingCooldownSec = TIMING_COOLDOWN_SEC;
			}
			else
			{
				m_timingChargeRemaining = TIMING_CHARGE_FULL;
			}
		}
	}

	// 着く前にタイミング打ちが決まっていれば、折り返しから TIMING_BOOST_TRIPS 回の片道（1 往復）を強くする
	if (m_isBoostQueued)
	{
		m_isBoostQueued = false;
		m_boostedTripsRemaining = TIMING_BOOST_TRIPS;
	}
}

void Game::ResetTiming()
{
	for (int i = 0; i < PLAYER_COUNT; i++)
	{
		m_timingLockSec[i] = 0.0f;
		m_sinceRingArrivedSec[i] = NEVER_ARRIVED_SEC;
	}
	m_isBoostQueued = false;
	m_boostedTripsRemaining = 0;
	m_timingCooldownSec = 0.0f;
	m_timingChargeRemaining = 0;
	ResetTripKills();
}

void Game::ResetTripKills()
{
	for (int& count : m_tripKillCount)
	{
		count = 0;
	}
}

void Game::AddTimingCharge(int amount)
{
	// ためなおしの最中だけたまる（強くなっている最中・使える状態のときに倒した分は、持ち越さない）
	m_timingChargeRemaining = std::max(m_timingChargeRemaining - amount, 0);
}

void Game::UpdateTimingHits(const GameInput& input, float deltaSec)
{
	m_timingCooldownSec = std::max(m_timingCooldownSec - deltaSec, 0.0f);
	for (int i = 0; i < PLAYER_COUNT; i++)
	{
		m_timingLockSec[i] = std::max(m_timingLockSec[i] - deltaSec, 0.0f);

		// 押した瞬間だけ数える（押しっぱなしは数えない）。使えない間（合体中・強くなっている最中・使ったあとの待ち）は、押しても何も起きない
		const bool isPressed = (input.players[i].isFiring && !m_wasFiring[i]) || m_isFirePressQueued[i];
		if (!isPressed || !IsTimingReady() || m_timingLockSec[i] > 0.0f)
		{
			continue;
		}
		if (!IsTimingWindowOpen(i))
		{
			// 外した：罰は無いが、少しの間は成功しない（連打で当てられないように）
			m_timingLockSec[i] = TIMING_LOCK_SEC;
			continue;
		}

		// 決まった。もう着いた直後なら、今走り出した片道から強くする。着く前なら、着いたときから強くする
		const bool hasJustArrived = (m_sinceRingArrivedSec[0] <= TIMING_AFTER_SEC) || (m_sinceRingArrivedSec[1] <= TIMING_AFTER_SEC);
		if (hasJustArrived)
		{
			m_boostedTripsRemaining = TIMING_BOOST_TRIPS;
		}
		else
		{
			m_isBoostQueued = true;
		}
		AddEvent(GameEventKind::TimingHit, m_players[i].position, 0.0f, i);
	}
}

bool Game::IsTimingWindowOpen(int playerIndex) const
{
	if (!IsTimingReady())
	{
		return false;
	}

	// ふたつ目の輪を持っていると、1 本目が片方の猫に着く瞬間に、2 本目が反対の猫に着く。
	// どちらの猫にとっても「自分にリングが着く瞬間」なので、両方の窓を開ける（前は 1 本目だけで決めていて、2 本目に合わせて押すと外れ扱いになった）
	const int lastCat = (GetRingCount() > 1) ? PLAYER_COUNT - 1 : playerIndex;
	const int firstCat = (GetRingCount() > 1) ? 0 : playerIndex;
	const float lineLength = Vec2::Distance(m_players[0].position, m_players[1].position);
	const float speed = RING_SPEED * m_ringSpeedMultiplier;
	for (int cat = firstCat; cat <= lastCat; cat++)
	{
		// 1 本目が、その猫に着いた直後
		if (m_sinceRingArrivedSec[cat] <= TIMING_AFTER_SEC)
		{
			return true;
		}

		// 1 本目が、その猫へ向かっていて、着くまでの時間が短い
		const bool isHeadingHere = (cat == 1) ? m_isRingHeadingToPlayer2 : !m_isRingHeadingToPlayer2;
		const float remaining = (cat == 1) ? lineLength - m_ringDistanceFromPlayer1 : m_ringDistanceFromPlayer1;
		if (isHeadingHere && std::max(remaining, 0.0f) / speed <= TIMING_BEFORE_SEC)
		{
			return true;
		}
	}
	return false;
}

bool Game::IsTimingReady() const
{
	return !IsFused() && m_boostedTripsRemaining == 0 && !m_isBoostQueued && m_timingCooldownSec <= 0.0f && m_timingChargeRemaining <= 0;
}

int Game::GetBoostedTripsRemaining() const
{
	return IsFused() ? 0 : m_boostedTripsRemaining;
}

int Game::GetTimingKillsToCharge() const
{
	// 残りのため（単位）を、倒す数に直す（切り上げ）
	return (m_timingChargeRemaining + TIMING_CHARGE_PER_KILL - 1) / TIMING_CHARGE_PER_KILL;
}

float Game::GetTimingCooldownProgress() const
{
	if (m_timingChargeRemaining > 0)
	{
		return 1.0f - std::clamp(static_cast<float>(m_timingChargeRemaining) / static_cast<float>(TIMING_CHARGE_FULL), 0.0f, 1.0f);
	}
	return 1.0f - std::clamp(m_timingCooldownSec / TIMING_COOLDOWN_SEC, 0.0f, 1.0f);
}

bool Game::IsRingBoosted() const
{
	return m_boostedTripsRemaining > 0 && !IsFused();
}

void Game::UpdateSpawning(float deltaSec)
{
	// 練習中（敵は Tutorial が出す）と、ボス戦では、広場の敵を出さない
	if (m_isTutorial || m_isBossFight)
	{
		return;
	}

	// 今いる敵の数を、種類ごとに数えて、出す係に渡す
	int livingByKind[SpawnDirector::FIELD_KIND_COUNT] = {};
	for (const Enemy& enemy : m_enemies)
	{
		const int kind = static_cast<int>(enemy.GetKind());
		if (!enemy.IsDying() && kind < SpawnDirector::FIELD_KIND_COUNT)
		{
			livingByKind[kind]++;
		}
	}
	m_spawnOrders.clear();
	m_spawnDirector.Update(deltaSec, m_progression.GetLevel(), livingByKind, m_players[0].position, m_players[1].position, m_random, m_spawnOrders);
	for (const SpawnOrder& order : m_spawnOrders)
	{
		if (order.hasPosition)
		{
			SpawnEnemyAtWithEvent(order.kind, order.position);
		}
		else
		{
			SpawnEnemy(order.kind);
		}
	}
}

void Game::UpdateEnemies(float deltaSec)
{
	for (Enemy& enemy : m_enemies)
	{
		// 2 体を結ぶ線にはさまれているかを教えてから動かす（弾を撃つ敵は、はさまれている間は撃てない）
		enemy.SetPinched(IsPinched(enemy.GetPosition()));
		enemy.Update(deltaSec, FindNearestPlayerPosition(enemy.GetPosition()), PLAYER_RADIUS);

		// 距離を取る敵が、離れ続けて外まで逃げないようにする
		enemy.SetPosition(ClampInsideArena(enemy.GetPosition(), enemy.GetSpec().radius));
	}
}

void Game::UpdateRingHits()
{
	const int damage = GetRingDamage();
	for (int ring = 0; ring < Enemy::MAX_RING_COUNT; ring++)
	{
		// 持っていないリング（2 本目）は「触れていない」と伝えて、触れた瞬間の覚えを消しておく
		const bool isActive = (ring < GetRingCount());
		const Vec2 ringPosition = GetRingPosition(isActive ? ring : 0);
		for (Enemy& enemy : m_enemies)
		{
			const bool isTouching = isActive && IsTargetable(enemy) && AreCirclesTouching(ringPosition, GetRingRadius(), enemy.GetPosition(), enemy.GetSpec().radius);
			if (!enemy.NotifyRingTouch(ring, isTouching, damage))
			{
				continue;
			}

			// ボスの「ため咆哮」は、リングを当てた回数で止める。ボスにリングを当てると、タイミング打ちもたまる（ボス戦には倒す敵がいないので）
			if (enemy.GetKind() == EnemyKind::Boss)
			{
				m_boss.NotifyRingHit();
				AddTimingCharge(TIMING_CHARGE_PER_BOSS_HIT);
			}

			// 串刺し：この片道で倒した数を数える。2 体目から、落とす経験値の玉を大きくする（2 体目 +1、3 体目 +2…上限 +MULTI_KILL_ORB_BONUS_MAX）
			int orbBonus = 0;
			const bool isKill = enemy.IsDying() && enemy.GetKind() != EnemyKind::Boss;
			if (isKill)
			{
				m_tripKillCount[ring]++;
				orbBonus = std::min(m_tripKillCount[ring] - 1, MULTI_KILL_ORB_BONUS_MAX);
			}
			OnEnemyDamaged(enemy, GameEventKind::RingHit, damage, IsFused() ? DamageSource::FUSION_RING : DamageSource::RING, orbBonus);
			if (isKill && m_tripKillCount[ring] >= MULTI_KILL_MIN_COUNT)
			{
				AddEvent(GameEventKind::MultiKill, enemy.GetPosition(), enemy.GetSpec().radius, m_tripKillCount[ring]);
			}
		}
	}
}

int Game::GetRingDamage() const
{
	// ふたつ目の輪を持っている間は、1 本ずつが弱い（2 本で当たる回数が倍になるため）
	const int baseDamage = (GetRingCount() > 1) ? SECOND_RING_DAMAGE : RING_DAMAGE;
	if (IsFused())
	{
		return baseDamage * FUSION_RING_DAMAGE_SCALE;
	}

	// 張りつめ：2 体が離れているほど強い（合体中は距離が無いので、効かない）
	float scale = 1.0f;
	const int tensionLevel = m_upgradeLevels[static_cast<int>(UpgradeKind::Tension)];
	if (tensionLevel > 0)
	{
		scale = 1.0f + (TENSION_MAX_SCALES[tensionLevel - 1] - 1.0f) * GetTensionAmount();
	}

	// タイミング打ちが決まった片道は強い
	if (IsRingBoosted())
	{
		scale *= TIMING_DAMAGE_SCALE;
	}
	return static_cast<int>(std::lround(static_cast<float>(baseDamage) * scale));
}

// 敵は自分では攻撃を出さない。「出したい」と言っている敵を見て、ここが代わりに出す
void Game::UpdateEnemyAttacks()
{
	for (Enemy& enemy : m_enemies)
	{
		if (!enemy.WantsToCast())
		{
			continue;
		}
		enemy.ResetCastTimer();

		const EnemySpec& spec = enemy.GetSpec();
		if (spec.attack == EnemyAttack::BulletAtNearestPlayer)
		{
			// 構えに入った瞬間に決めた向きへ撃つ（構えを見てから、横へよけられるように）
			m_bullets.push_back({ enemy.GetPosition(), enemy.GetAimDirection(), true, ENEMY_BULLET_DAMAGE });
			AddEvent(GameEventKind::EnemyShot, enemy.GetPosition());
			continue;
		}

		// 置き物の敵（Turret）は、2 体の真ん中をねらう（合体中は 2 体が同じ場所にいるので、猫の場所になる）
		const bool isLobbed = (spec.attack != EnemyAttack::AoeAtSelf);
		const Vec2 center = isLobbed ? Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f) : enemy.GetPosition();

		// だれが・どこから出したかも覚える（持ち主が倒れたら予告を消すため。離れた所へ飛ばす攻撃は、見た目の側が砲弾を描くため）
		AoeWarning warning;
		warning.center = center;
		warning.radius = spec.castRadius;
		warning.ownerId = enemy.GetId();
		warning.origin = enemy.GetPosition();
		warning.isLobbed = isLobbed;
		m_aoeWarnings.push_back(warning);

		// だれの予告かも出来事に入れる（同じ場所をねらう予告が 2 つ同時に出ても、見た目・音の側が取り違えないように）
		AddEvent(GameEventKind::AoeStarted, center, spec.castRadius, isLobbed ? 1 : 0, static_cast<int>(enemy.GetId()));
	}
}

void Game::UpdateShooting(const GameInput& input, float deltaSec)
{
	// 合体している間は、どちらの弾ボタンでも撃てて、3方向へ同時に強い弾が出る
	if (IsFused())
	{
		PlayerState& player = m_players[0];
		player.fireCooldownSec -= deltaSec;
		const bool isFiring = input.players[0].isFiring || input.players[1].isFiring;
		if (player.fireCooldownSec > 0.0f || !isFiring)
		{
			return;
		}
		for (int i = 0; i < FUSION_BULLET_COUNT; i++)
		{
			// 真ん中の1発を狙った向きへ、残りを左右へ同じ角度ずつ開いて撃つ。
			// 向き（x, y）を角度 a だけ回すと（x cos a − y sin a, x sin a + y cos a）
			const float angle = FUSION_BULLET_SPREAD_RAD * static_cast<float>(i - FUSION_BULLET_COUNT / 2);
			const Vec2 direction(
				player.aim.x * std::cos(angle) - player.aim.y * std::sin(angle),
				player.aim.x * std::sin(angle) + player.aim.y * std::cos(angle));
			m_bullets.push_back({ player.position + direction * BULLET_SPAWN_OFFSET, direction, false, FUSION_BULLET_DAMAGE, 0.0f, true });
		}
		player.fireCooldownSec = FUSION_FIRE_COOLDOWN_SEC;
		AddEvent(GameEventKind::PlayerShot, player.position);
		return;
	}

	// ふだん（2 体に分かれている間）は、猫は弾を撃たない。
	// 自動で狙う弾があると、2 体ではさんでリングを当てなくても同じ速さで倒せてしまい、核（2 体の位置関係）を使わなくなるため。
	// 弾のボタンは、リングのタイミング打ちに使う
	for (PlayerState& player : m_players)
	{
		player.fireCooldownSec = 0.0f;
	}
}

// 弾の向きを決める。いちばん近い敵をまっすぐ狙うので、8方向に限らずどの角度へも飛ぶ。
// 1体につきスティックは1本（移動用）しかなく、狙う向きを別に入力する手が残っていないため、狙いは自動にしてある
void Game::UpdateAim()
{
	for (PlayerState& player : m_players)
	{
		player.aim = player.facing;

		const Enemy* target = FindNearestEnemy(player.position, AIM_RANGE);
		if (target == nullptr)
		{
			continue;
		}

		// 重なっていると向きが決まらないので、そのときは体の向きのままにする
		const Vec2 direction = (target->GetPosition() - player.position).Normalized();
		if (direction.LengthSquared() > 0.0f)
		{
			player.aim = direction;
		}
	}
}

// はさみ雷：2 体の真ん中（3 つ目の点）の近くにいる敵全部へ落ちる。敵を 2 体ではさむと、ちょうど真ん中に来る
void Game::UpdateLightning(float deltaSec)
{
	const int level = m_upgradeLevels[static_cast<int>(UpgradeKind::PincerLightning)];
	if (level <= 0)
	{
		return;
	}

	m_lightningRemainingSec = std::max(m_lightningRemainingSec - deltaSec, 0.0f);
	if (m_lightningRemainingSec > 0.0f)
	{
		return;
	}

	// 真ん中の円にかかっている敵全部に落とす。1 体もいなければ、時間を巻き戻さずに待つ（敵が入った瞬間に落ちる）
	const Vec2 center = GetPincerCenter();
	bool hasStruck = false;
	for (Enemy& enemy : m_enemies)
	{
		if (IsTargetable(enemy) && AreCirclesTouching(center, PINCER_RADIUS, enemy.GetPosition(), enemy.GetSpec().radius))
		{
			enemy.TakeDamage(LIGHTNING_DAMAGE);
			OnEnemyDamaged(enemy, GameEventKind::LightningStruck, LIGHTNING_DAMAGE, DamageSource::LIGHTNING);
			hasStruck = true;
		}
	}
	if (hasStruck)
	{
		m_lightningRemainingSec = LIGHTNING_INTERVAL_SEC - LIGHTNING_INTERVAL_STEP_SEC * static_cast<float>(level - 1);
	}
}

// 結びの糸：2 体を結ぶ線が敵を横切ったら（敵が線の片側から反対側へ移った瞬間）、1 回切る。
// 前は「線に触れている敵を遅くし、少しずつダメージ」だったが、ダメージの 0.6% しか出ず、効く場所もリングとかぶっていた。
// 線を振り回すこと（猫を動かして、線で敵を横切らせること）そのものが攻撃になるように作り直した
void Game::UpdateBindingThread()
{
	const int level = m_upgradeLevels[static_cast<int>(UpgradeKind::BindingThread)];
	const Vec2 line = m_players[1].position - m_players[0].position;
	const float lengthSq = line.LengthSquared();

	// 合体中・線が無いときは、どちら側かを忘れる（解けた直後に、置き直しで横切ったことにしないため）
	const bool hasLine = (level > 0) && !IsFused() && (lengthSq > 0.0f);
	for (Enemy& enemy : m_enemies)
	{
		if (!hasLine || !IsTargetable(enemy))
		{
			enemy.NotifyLineSide(0);
			continue;
		}

		// どちら側か：線の向きと、1P から敵への向きの外積の符号
		const Vec2 toEnemy = enemy.GetPosition() - m_players[0].position;
		const float cross = line.x * toEnemy.y - line.y * toEnemy.x;
		const int side = (cross >= 0.0f) ? 1 : -1;
		const bool hasCrossed = enemy.NotifyLineSide(side);

		// 線の端より外（延長の上）で反対側へ移ったのは、線が横切ったのではないので数えない
		const float ratio = toEnemy.Dot(line) / lengthSq;
		if (!hasCrossed || ratio < 0.0f || ratio > 1.0f || m_elapsedSec < enemy.GetThreadReadySec())
		{
			continue;
		}
		const int damage = THREAD_DAMAGES[level - 1];
		enemy.SetThreadReadySec(m_elapsedSec + THREAD_COOLDOWN_SEC);
		enemy.TakeDamage(damage);
		OnEnemyDamaged(enemy, GameEventKind::BulletHit, damage, DamageSource::THREAD);
	}
}

float Game::GetTensionAmount() const
{
	if (m_upgradeLevels[static_cast<int>(UpgradeKind::Tension)] <= 0 || IsFused())
	{
		return 0.0f;
	}
	const float distance = Vec2::Distance(m_players[0].position, m_players[1].position);
	return std::clamp((distance - TENSION_NEAR_DISTANCE) / (TENSION_FAR_DISTANCE - TENSION_NEAR_DISTANCE), 0.0f, 1.0f);
}

bool Game::IsPinched(const Vec2& position) const
{
	// 合体中は線が無いので、はさめない
	if (IsFused())
	{
		return false;
	}

	// 線に下ろした点が、線の PINCH_RATIO_MIN～PINCH_RATIO_MAX の間にあり、線からの距離が PINCH_DISTANCE 以内
	const Vec2 line = m_players[1].position - m_players[0].position;
	const float lengthSq = line.LengthSquared();
	if (lengthSq <= 0.0f)
	{
		return false;
	}
	const float ratio = (position - m_players[0].position).Dot(line) / lengthSq;
	if (ratio < PINCH_RATIO_MIN || ratio > PINCH_RATIO_MAX)
	{
		return false;
	}
	return Vec2::Distance(position, m_players[0].position + line * ratio) <= PINCH_DISTANCE;
}

Vec2 Game::GetPincerCenter() const
{
	return IsFused() ? m_players[0].position : Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f);
}

float Game::GetPincerCharge() const
{
	const int level = m_upgradeLevels[static_cast<int>(UpgradeKind::PincerLightning)];
	if (level <= 0)
	{
		return 0.0f;
	}
	const float intervalSec = LIGHTNING_INTERVAL_SEC - LIGHTNING_INTERVAL_STEP_SEC * static_cast<float>(level - 1);
	return std::clamp(1.0f - m_lightningRemainingSec / intervalSec, 0.0f, 1.0f);
}

void Game::EmitShockwave(int playerIndex)
{
	const int level = m_upgradeLevels[static_cast<int>(UpgradeKind::Shockwave)];
	if (level <= 0 || m_shockwaveCooldownSec[playerIndex] > 0.0f)
	{
		return;
	}

	const Vec2 center = m_players[playerIndex].position;
	const float radius = SHOCKWAVE_BASE_RADIUS + SHOCKWAVE_RADIUS_STEP * static_cast<float>(level - 1);
	const int damage = SHOCKWAVE_DAMAGES[level - 1];

	bool hasHit = false;
	for (Enemy& enemy : m_enemies)
	{
		if (IsTargetable(enemy) && AreCirclesTouching(center, radius, enemy.GetPosition(), enemy.GetSpec().radius))
		{
			enemy.TakeDamage(damage);
			OnEnemyDamaged(enemy, GameEventKind::BulletHit, damage, DamageSource::SHOCKWAVE);
			hasHit = true;
		}
	}

	// 当たる敵がいないときは出さない（何もない所で光り続けると、画面がうるさくなるため）
	if (hasHit)
	{
		m_shockwaveCooldownSec[playerIndex] = SHOCKWAVE_COOLDOWN_SEC;
		AddEvent(GameEventKind::ShockwaveBurst, center, radius);
	}
}

void Game::UpdateBullets(float deltaSec)
{
	for (size_t i = 0; i < m_bullets.size(); )
	{
		Bullet& bullet = m_bullets[i];
		bullet.position += bullet.direction * GetBulletSpeed(bullet) * deltaSec;
		bullet.ageSec += deltaSec;
		bool isSpent = IsOutsideArena(bullet.position);

		if (!isSpent && bullet.isEnemyBullet)
		{
			// 1発が2体に同時に当たっても、減らすのは1回ぶん
			for (const PlayerState& player : m_players)
			{
				if (AreCirclesTouching(bullet.position, BULLET_RADIUS, player.position, PLAYER_RADIUS))
				{
					DamageParty(ENEMY_BULLET_DAMAGE, player.position, HurtDetail::ENEMY_BULLET, 1 << static_cast<int>(&player - &m_players[0]));
					isSpent = true;
					break;
				}
			}
		}
		else if (!isSpent)
		{
			// 貫通しない。1体に当たったら消える
			for (Enemy& enemy : m_enemies)
			{
				if (IsTargetable(enemy) && AreCirclesTouching(bullet.position, BULLET_RADIUS, enemy.GetPosition(), enemy.GetSpec().radius))
				{
					enemy.TakeDamage(bullet.damage);
					OnEnemyDamaged(enemy, GameEventKind::BulletHit, bullet.damage,
						bullet.isFusionBullet ? DamageSource::FUSION_BULLET : DamageSource::PLAYER_BULLET);
					isSpent = true;
					break;
				}
			}
		}

		if (isSpent)
		{
			// 順番は関係ないので、最後の1つを持ってきて穴を埋める（後ろを全部ずらすより速い）
			m_bullets[i] = m_bullets.back();
			m_bullets.pop_back();
		}
		else
		{
			i++;
		}
	}
}

void Game::UpdateAoeWarnings(float deltaSec)
{
	for (size_t i = 0; i < m_aoeWarnings.size(); )
	{
		AoeWarning& warning = m_aoeWarnings[i];
		warning.elapsedSec += deltaSec;

		// 今、予告の中にいる猫（いなければ nullptr）。1度でも入っていたら、覚えておく
		const PlayerState* inside = nullptr;
		int insideMask = 0;	// 中にいる猫（ビット 0 = 1P、ビット 1 = 2P）
		for (int player = 0; player < PLAYER_COUNT; player++)
		{
			if (AreCirclesTouching(warning.center, warning.radius, m_players[player].position, PLAYER_RADIUS))
			{
				insideMask |= (1 << player);
				inside = (inside == nullptr) ? &m_players[player] : inside;
			}
		}
		warning.hadPlayerInside = warning.hadPlayerInside || (inside != nullptr);
		if (warning.elapsedSec < GetAoeWarningSec())
		{
			i++;
			continue;
		}

		AddEvent(GameEventKind::AoeExploded, warning.center, warning.radius);
		if (inside != nullptr)
		{
			// 2 体とも中にいたら、2 回ぶん減る（前は 1 回ぶんだった。持ち主の決めたこと：2 体が同時に食らったら 2 回分）
			DamageParty(AOE_DAMAGE, inside->position, HurtDetail::ENEMY_AOE, insideMask);
		}
		else if (warning.hadPlayerInside)
		{
			// 中にいたのに、爆発の前に逃げきった。近いほうの猫の所で、ごほうび（得点と演出）を出す
			m_score += DODGE_SCORE;
			AddEvent(GameEventKind::Dodged, FindNearestPlayerPosition(warning.center), 0.0f, DODGE_SCORE);
		}
		m_aoeWarnings[i] = m_aoeWarnings.back();
		m_aoeWarnings.pop_back();
	}
}

// ボスの頭脳（Boss）を1回進めて、その結果をゲームに写す。
// 位置は体（Enemy）へ、与えたダメージは HP へ。出来事は、リングの判定の後で CollectBossEvents がまとめて拾う
void Game::UpdateBoss(float deltaSec)
{
	if (!m_boss.IsActive())
	{
		return;
	}

	Enemy* bossEnemy = FindBossEnemy();
	const float hpRatio = (bossEnemy != nullptr) ? static_cast<float>(bossEnemy->GetHp()) / static_cast<float>(bossEnemy->GetMaxHp()) : 0.0f;
	const Vec2 playerPositions[PLAYER_COUNT] = { m_players[0].position, m_players[1].position };
	m_boss.Update(deltaSec, playerPositions, hpRatio, m_random);

	if (bossEnemy != nullptr && !bossEnemy->IsDying())
	{
		bossEnemy->SetPosition(m_boss.GetPosition());
	}
	for (const BossHit& hit : m_boss.GetHits())
	{
		// ボスは、当たった猫の場所を入れてくる。どの猫かを場所で見分ける（どちらの場所でもなければ、舞台ぜんたいへの攻撃 = 2 体まとめて 1 回ぶん）。
		// 1 つの攻撃に 2 体とも当たっていれば、当たりが 2 つ届くので、2 回ぶん減る
		constexpr float SAME_POSITION_DISTANCE = 0.001f;
		int hitMask = HIT_PARTY;
		for (int player = 0; player < PLAYER_COUNT; player++)
		{
			if (Vec2::Distance(hit.position, m_players[player].position) <= SAME_POSITION_DISTANCE)
			{
				hitMask |= (1 << player);
			}
		}
		DamageParty(hit.damage, hit.position, HurtDetail::BOSS_ATTACK_BASE + static_cast<int>(hit.attack), hitMask);
	}
}

void Game::CollectBossEvents()
{
	if (!m_boss.IsActive())
	{
		return;
	}
	const std::vector<GameEvent>& bossEvents = m_boss.GetEvents();
	m_events.insert(m_events.end(), bossEvents.begin(), bossEvents.end());

	// ボスの攻撃を、中から逃げきってよけたら、得点を入れる（得点はルールのものなので、Boss ではなくここで付ける）
	for (GameEvent& event : m_events)
	{
		if (event.kind == GameEventKind::Dodged && event.value == 0)
		{
			event.value = DODGE_SCORE;
			m_score += DODGE_SCORE;
		}
	}

	// ため咆哮を止められて動けなくなったら、「合体のかけら」をばらまく（うまく止めたごほうび）
	for (const GameEvent& event : bossEvents)
	{
		if (event.kind == GameEventKind::BossBroken)
		{
			DropShards(event.position);
		}
	}
}

void Game::DropShards(const Vec2& center)
{
	// ボスのまわりに、ぐるりと輪になるように落とす。角度を等分してから少しずらすと、かたよらずに散らばる
	const float startAngle = m_random.NextRange(0.0f, TWO_PI);
	for (int i = 0; i < SHARD_DROP_COUNT; i++)
	{
		const float angle = startAngle + TWO_PI * static_cast<float>(i) / static_cast<float>(SHARD_DROP_COUNT) + m_random.NextRange(-0.25f, 0.25f);
		const float distance = m_random.NextRange(SHARD_DROP_MIN_DISTANCE, SHARD_DROP_MAX_DISTANCE);
		const Vec2 offset(std::cos(angle) * distance, std::sin(angle) * distance);
		m_shards.push_back({ ClampInsideArena(center + offset, SHARD_RADIUS + 0.3f), 0.0f });
	}
	AddEvent(GameEventKind::ShardsDropped, center);
}

void Game::UpdateShards(float deltaSec)
{
	for (size_t i = 0; i < m_shards.size(); )
	{
		FusionShard& shard = m_shards[i];
		shard.ageSec += deltaSec;

		// どちらかの猫が触れたら拾う
		bool isCollected = false;
		for (const PlayerState& player : m_players)
		{
			if (AreCirclesTouching(shard.position, SHARD_RADIUS, player.position, PLAYER_RADIUS))
			{
				isCollected = true;
			}
		}
		if (isCollected)
		{
			const bool wasReady = CanFuse();
			m_shardCount = std::min(m_shardCount + 1, SHARD_MAX_COUNT);
			AddEvent(GameEventKind::ShardCollected, shard.position, 0.0f, m_shardCount);
			if (!wasReady && CanFuse())
			{
				AddEvent(GameEventKind::FusionReady, shard.position);
			}
		}

		if (isCollected || shard.ageSec >= SHARD_LIFE_SEC)
		{
			m_shards[i] = m_shards.back();
			m_shards.pop_back();
		}
		else
		{
			i++;
		}
	}
}

void Game::UpdateFusion(const GameInput& input, float deltaSec)
{
	if (IsFused())
	{
		m_fusionElapsedSec += deltaSec;
		m_fusionRemainingSec -= deltaSec;
		if (m_fusionRemainingSec <= 0.0f)
		{
			EndFusion();
		}
		return;
	}

	// ボタンを押した瞬間に、かけらが足りていれば合体する
	const bool isFusePressed = (input.isFuseDown && !m_wasFuseDown) || m_isFusePressQueued;
	if (isFusePressed && CanFuse())
	{
		StartFusion();
	}
}

void Game::StartFusion()
{
	m_shardCount -= FUSION_SHARD_COST;
	m_fusionRemainingSec = FUSION_SEC;
	m_fusionElapsedSec = 0.0f;
	m_fusionRingAngleRad = 0.0f;

	// 合体中はタイミング打ちを使わないので、強くなっていた片道は消す。
	// ただし、ため直しの残り（敵を倒してためる分）は消さない（消すと、合体するだけで「4 体倒すまで使えない」を飛ばせた）
	// 強くなっている片道の最中・決めてからリングが着くまでの間に合体したときは、まだ ため直しが始まっていない（残りが 0）ので、
	// 使ったものとして、ため直しを最初から始める（練習中は、敵を倒してためないので、そのまま）
	const bool wasBoosting = (m_boostedTripsRemaining > 0) || m_isBoostQueued;
	const int chargeRemaining = m_timingChargeRemaining;
	ResetTiming();
	m_timingChargeRemaining = (wasBoosting && !m_isTutorial) ? TIMING_CHARGE_FULL : chargeRemaining;

	// 解けたときに元の並び（1P が左、2P が右）へ戻せるよう、今の並びの向きを覚えておく
	const Vec2 line = m_players[1].position - m_players[0].position;
	if (line.LengthSquared() > 0.0f)
	{
		m_fusionSplitDirection = line.Normalized();
	}

	// 2体の真ん中で1つになる
	const Vec2 middle = Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f);
	for (PlayerState& player : m_players)
	{
		player.position = middle;
		player.facing = m_players[0].facing;
		player.fireCooldownSec = 0.0f;
	}
	AddEvent(GameEventKind::FusionStarted, middle);
}

void Game::EndFusion()
{
	m_fusionRemainingSec = 0.0f;

	// 合体する前の並びの向きへ、左右に離して置く。解けた直後に攻撃を食らわないよう、少しの間だけ無敵にする
	const Vec2 center = m_players[0].position;
	m_players[0].position = ClampInsideArena(center - m_fusionSplitDirection * FUSION_SPLIT_OFFSET, PLAYER_RADIUS);
	m_players[1].position = ClampInsideArena(center + m_fusionSplitDirection * FUSION_SPLIT_OFFSET, PLAYER_RADIUS);
	m_ringDistanceFromPlayer1 = 0.0f;
	m_isRingHeadingToPlayer2 = true;

	// リングを走らせ直すので、合体中の周で倒した数は持ち越さない（残すと、解けた後の 1 体目から「2 体目」と数えた）
	ResetTripKills();
	m_invincibleRemainingSec = INVINCIBLE_SEC;
	AddEvent(GameEventKind::FusionEnded, center);
}

void Game::BeginBossFight()
{
	m_enemies.clear();
	m_bullets.clear();
	m_aoeWarnings.clear();
	m_shards.clear();
	m_shardCount = 0;
	m_fusionRemainingSec = 0.0f;
	m_isBossFight = true;
	m_isBossIncoming = false;
	m_isDismissingEnemies = false;
	m_orbs.clear();

	// 長い戦いになるので、HP を満タンに戻してから始める
	m_partyHp = m_partyMaxHp;

	// ボスが落ちてくる真ん中を空けて、手前の左右に立たせる
	m_players[0].position = Vec2(-BOSS_START_OFFSET_X, BOSS_START_Y);
	m_players[1].position = Vec2(BOSS_START_OFFSET_X, BOSS_START_Y);
	m_ringDistanceFromPlayer1 = 0.0f;
	m_isRingHeadingToPlayer2 = true;
	ResetTiming();

	// 体（HP と当たり判定）は、ほかの敵と同じ仕組みに乗せる。動きと攻撃は Boss が決めるので、自分では何もさせない
	m_boss.Start(ARENA_RADIUS, GetSpec(m_difficulty).bossCastScale, GetSpec(m_difficulty).bossBarrierHitCount);
	m_enemies.emplace_back(EnemyKind::Boss, m_boss.GetPosition());
	m_enemies.back().SetId(m_nextEnemyId++);
	m_enemies.back().SetPassive(true);

	// ボスの HP は、ふだんの猫の弾が無くなった分を合わせ直した値にする。
	// ただし撮影モード（HP が減らない設定）は、前の HP（種類の表の値）のまま：ボスの攻撃の順番は HP の割合で変わるので、
	// HP を変えると、ボスの動きの検査に使っている撮影（game_boss）の時刻と絵が、前と変わってしまうため
	if (!m_isInvincible)
	{
		m_enemies.back().SetMaxHp(BOSS_MAX_HP);
	}
	AddEvent(GameEventKind::BossAppeared, m_boss.GetPosition());
}

Enemy* Game::FindBossEnemy()
{
	for (Enemy& enemy : m_enemies)
	{
		if (enemy.GetKind() == EnemyKind::Boss)
		{
			return &enemy;
		}
	}
	return nullptr;
}

void Game::CheckBossCleared()
{
	// ボスが倒れきったら（倒れる演出が終わって消えたら）クリア
	if (!m_enemies.empty())
	{
		return;
	}
	const Vec2 center = Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f);
	ChangeState(GameState::Cleared);
	AddEvent(GameEventKind::GameCleared, center);
}

void Game::UpdateFieldProgress(float deltaSec)
{
	if (m_state != GameState::Playing)
	{
		return;
	}

	// HP が 0 なら、何も進めない（このあと UpdatePlaying がゲームオーバーにする）。
	// これが無いと、玉を拾ってレベルが上がったのと同じフレームに倒れたとき、強化の選択画面に入ってしまい、
	// 「最大HP」を選ぶと HP が増えて生き返れた
	if (m_partyHp <= 0)
	{
		return;
	}

	// レベルが上がった分だけ、1 つずつ強化を選ばせる（選んだら、UpdateUpgradeChoice が 1 つ減らす）。
	// ボスに入る直前（予告・残りの敵を消している間）でも、先に選ばせる（5:00 の保険でボスに入るとき、たまっていたレベルアップを消さない）。
	// 選ぶ画面に入っても、敵の弾と予告は消さない（前は 8 回ぶんのボムになっていた）。戻った直後の UPGRADE_GRACE_SEC は食らわないので、それで足りる
	if (m_pendingLevelUps > 0)
	{
		RollUpgradeOffers();
		ChangeState(GameState::UpgradeChoice);
		AddEvent(GameEventKind::LevelUp, Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f), 0.0f,
			m_progression.GetLevel() - m_pendingLevelUps + 1);
		return;
	}

	// 予告が終わって、残っている敵を消している最中：しぼみ終えて全部消えたら、ボス戦
	if (m_isDismissingEnemies)
	{
		if (m_enemies.empty())
		{
			BeginBossFight();
		}
		return;
	}

	// 「ボスが来る」の予告の最中：時間が来たら、ボス戦へ進む（残っていた敵は、予告が出た瞬間に退かせてある。
	// まだしぼんでいる途中の敵がいたら、消えるのを待つ）
	if (m_isBossIncoming)
	{
		m_bossIncomingRemainingSec -= deltaSec;
		if (m_bossIncomingRemainingSec <= 0.0f)
		{
			m_isBossIncoming = false;
			m_isDismissingEnemies = true;
		}
		return;
	}

	// 育ちきって全部選び終えたか、時間切れなら、ボスが来る予告を始める
	if (m_progression.IsMaxLevel() || m_elapsedSec >= GetFieldTimeLimitSec())
	{
		StartBossIncoming();
	}
}

void Game::StartBossIncoming()
{
	m_isBossIncoming = true;
	m_bossIncomingRemainingSec = BOSS_INCOMING_SEC;
	m_spawnDirector.Stop();
	AddEvent(GameEventKind::BossIncoming, Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f));

	// 予告が出た瞬間に、残っている敵を退かせ、予告円と弾も消す。
	// 前は、予告の間じゅう敵がふつうに攻撃してきて、「残った敵は退いていく」という画面の文と食い違っていた。
	// 予告の間は、玉を集めて、ボスに向けて息を整える時間にする
	DismissEnemies();
}

void Game::DismissEnemies()
{
	// 残っている敵を、倒したときと同じ演出で消す（経験値と得点は入らない。倒したのではないので）
	for (Enemy& enemy : m_enemies)
	{
		if (!enemy.IsDying())
		{
			enemy.TakeDamage(enemy.GetHp());
			AddEvent(GameEventKind::EnemyKilled, enemy.GetPosition(), enemy.GetSpec().radius, 0);
		}
	}
	m_aoeWarnings.clear();
	m_bullets.clear();
}

void Game::DropOrbs(const Enemy& enemy, int orbBonus)
{
	int value = ORB_EXP_BASIC;
	switch (enemy.GetKind())
	{
	case EnemyKind::Tank:	value = ORB_EXP_TANK; break;
	case EnemyKind::Ranged:	value = ORB_EXP_RANGED; break;
	case EnemyKind::Turret:	value = ORB_EXP_TURRET; break;
	default:				break;
	}

	// 串刺し（リングの 1 回の片道で 2 体目以降）なら、そのぶん大きな玉にする
	AddOrb(enemy.GetPosition(), value + orbBonus, false);

	// よろいの敵は、回復の玉も落とす（回復の手段を「倒すこと」につなげる）。経験値の玉と重ならないよう、少しずらす。
	// 毎回落とすと多すぎた（ふつう・ふつうで、広場で減った HP 7.6 に対して回復が 約 +16.7）ので、難しさごとに「何体に 1 回」にした（1 体目は必ず落とす）
	if (enemy.GetKind() == EnemyKind::Tank)
	{
		m_tankKillCount++;
		if ((m_tankKillCount - 1) % GetSpec(m_difficulty).tankHealEvery != 0)
		{
			return;
		}
		const float angle = m_random.NextRange(0.0f, TWO_PI);
		AddOrb(enemy.GetPosition() + Vec2(std::cos(angle), std::sin(angle)) * HEAL_ORB_OFFSET, HEAL_ORB_AMOUNT, true);
	}
}

void Game::AddOrb(const Vec2& position, int value, bool isHeal)
{
	// 多すぎたら、いちばん古いもの（先頭）を拾ったことにして空ける（取りこぼしで損をさせない）
	if (static_cast<int>(m_orbs.size()) >= ORB_MAX_COUNT)
	{
		const ExpOrb oldest = m_orbs.front();
		m_orbs.erase(m_orbs.begin());
		CollectOrb(oldest);
	}
	ExpOrb orb;
	orb.position = ClampInsideArena(position, ORB_RADIUS);
	orb.value = value;
	orb.isHeal = isHeal;
	m_orbs.push_back(orb);
	AddEvent(GameEventKind::OrbDropped, orb.position, 0.0f, value, isHeal ? 1 : 0);
}

void Game::UpdateOrbs(float deltaSec)
{
	const float collectDistance = PLAYER_RADIUS + ORB_RADIUS;
	for (size_t i = 0; i < m_orbs.size(); )
	{
		ExpOrb& orb = m_orbs[i];
		orb.ageSec += deltaSec;

		// まだ吸い寄せられていなければ、近い猫を探す（合体中は 2 体が同じ場所にいるので、1P だけ見ればよい）。
		// ボスが来る予告の間は、距離に関係なく、全部を近いほうの猫へ吸い寄せる（ボス戦の前に、取りこぼしを無くす）
		if (orb.attractedPlayer < 0)
		{
			const int playerCount = IsFused() ? 1 : PLAYER_COUNT;
			float nearestDistance = m_isBossIncoming ? ARENA_RADIUS * 2.0f : ORB_ATTRACT_RADIUS;
			for (int player = 0; player < playerCount; player++)
			{
				const float distance = Vec2::Distance(orb.position, m_players[player].position);
				if (distance <= nearestDistance)
				{
					nearestDistance = distance;
					orb.attractedPlayer = player;
				}
			}
		}

		bool isCollected = false;
		if (orb.attractedPlayer >= 0)
		{
			// 猫へまっすぐ飛ぶ。触れたら拾う
			const Vec2 toPlayer = m_players[orb.attractedPlayer].position - orb.position;
			const float distance = toPlayer.Length();
			const float step = ORB_ATTRACT_SPEED * deltaSec;
			if (distance <= collectDistance + step)
			{
				isCollected = true;
			}
			else
			{
				orb.position += toPlayer / distance * step;
			}
		}

		// 吸い寄せられている途中の玉は消さない（取ったはずの玉が、目の前で消えるのは理不尽）
		const bool isExpired = !isCollected && orb.attractedPlayer < 0 && orb.ageSec >= ORB_LIFE_SEC;
		if (isCollected)
		{
			const ExpOrb collected = orb;
			m_orbs.erase(m_orbs.begin() + static_cast<std::ptrdiff_t>(i));
			CollectOrb(collected);
		}
		else if (isExpired)
		{
			AddEvent(GameEventKind::OrbExpired, orb.position, 0.0f, orb.value, orb.isHeal ? 1 : 0);
			m_orbs.erase(m_orbs.begin() + static_cast<std::ptrdiff_t>(i));
		}
		else
		{
			i++;
		}
	}
}

void Game::CollectOrb(const ExpOrb& orb)
{
	AddEvent(GameEventKind::OrbCollected, orb.position, 0.0f, orb.value, orb.isHeal ? 1 : 0);
	if (orb.isHeal)
	{
		m_partyHp = std::min(m_partyHp + orb.value, m_partyMaxHp);
		return;
	}
	m_pendingLevelUps += m_progression.AddExp(orb.value);
}

void Game::SpawnEnemy(EnemyKind kind)
{
	const bool isRanged = IsRangedAttacker(kind);
	const float minDistance = isRanged ? RANGED_SPAWN_MIN_DISTANCE : MELEE_SPAWN_MIN_DISTANCE;
	const float maxDistance = isRanged ? RANGED_SPAWN_MAX_DISTANCE : MELEE_SPAWN_MAX_DISTANCE;

	// 2体の真ん中から、でたらめな向きに、でたらめな距離だけ離した所に出す
	const float angle = m_random.NextRange(0.0f, TWO_PI);
	const float distance = m_random.NextRange(minDistance, maxDistance);
	const Vec2 center = Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f);
	const Vec2 offset(std::cos(angle) * distance, std::sin(angle) * distance);
	SpawnEnemyAtWithEvent(kind, center + offset);
}

void Game::SpawnEnemyAtWithEvent(EnemyKind kind, const Vec2& position)
{
	// 壁ぎわに埋まると、リングの線が届きにくくなるので、少し内側に出す
	m_enemies.emplace_back(kind, ClampInsideArena(position, ENEMY_SPAWN_WALL_MARGIN));
	m_enemies.back().SetId(m_nextEnemyId++);
	const Enemy& spawned = m_enemies.back();
	AddEvent(GameEventKind::EnemySpawned, spawned.GetPosition(), spawned.GetSpec().radius, static_cast<int>(kind));
}

void Game::RollUpgradeOffers()
{
	// まだ上限まで取っていない種類を並べて、前から順に「残りの中からでたらめに1つ」と入れ替えていく。
	// 先頭の3つを使えば、同じものが2つ出ることのない3つが選べる。
	// （8 回選んでも、上限に達する種類は多くて 3～4 つなので、ふつうは 3 つ以上残る。足りないときだけ、上限に達したものも混ぜる）
	// ふたつ目の輪は、SECOND_RING_MIN_LEVEL を選ぶときから出す（今選ぶのは、何レベル目の強化か）
	//
	// 結びの糸は、選択肢に出さない（3 回目の合わせ直しで外した）。スキルを 1 つ必ず取らせるボットの比べで、
	// 取るといちばんクリアしにくかった（むずかしい・ふつうで 32%。ほかは 48～76%）。線を敵に横切らせる動きが、
	// 敵を線の上に並べてリングを当てる動き（この遊びの核）と取り合いになり、リングの当たる割合が下がるため。
	// 仕組みは残してあるので、戻すときはこの 1 行を消す
	const int choosingLevel = m_progression.GetLevel() - m_pendingLevelUps + 1;
	const auto isTooEarly = [&](int kind)
	{
		const UpgradeKind upgrade = static_cast<UpgradeKind>(kind);
		if (upgrade == UpgradeKind::BindingThread)
		{
			return true;
		}
		return upgrade == UpgradeKind::SecondRing && choosingLevel < SECOND_RING_MIN_LEVEL;
	};

	UpgradeKind pool[UPGRADE_KIND_COUNT];
	int poolCount = 0;
	for (int i = 0; i < UPGRADE_KIND_COUNT; i++)
	{
		if (m_upgradeLevels[i] < UPGRADE_CAPS[i] && !isTooEarly(i))
		{
			pool[poolCount] = static_cast<UpgradeKind>(i);
			poolCount++;
		}
	}
	for (int i = 0; i < UPGRADE_KIND_COUNT && poolCount < UPGRADE_CHOICE_COUNT; i++)
	{
		if (m_upgradeLevels[i] >= UPGRADE_CAPS[i] && !isTooEarly(i))
		{
			pool[poolCount] = static_cast<UpgradeKind>(i);
			poolCount++;
		}
	}
	for (int i = 0; i < UPGRADE_CHOICE_COUNT; i++)
	{
		const int pick = i + static_cast<int>(m_random.NextIndex(static_cast<uint32_t>(poolCount - i)));
		std::swap(pool[i], pool[pick]);
		m_upgradeOffers[i] = pool[i];
	}

	// カーソルは真ん中から。左右どちらへも1回で届く
	m_upgradeCursor = UPGRADE_CHOICE_COUNT / 2;
}

void Game::ApplyUpgrade(UpgradeKind kind)
{
	// 上限まで取ってある強化は、もう上げない（段階ごとの数字の表を、外まで読まないため。
	// 選択肢が 3 つに足りないときだけ、上限に達した物が選択肢に混ざる）
	if (m_upgradeLevels[static_cast<int>(kind)] >= UPGRADE_CAPS[static_cast<int>(kind)])
	{
		return;
	}
	m_upgradeLevels[static_cast<int>(kind)]++;

	switch (kind)
	{
	case UpgradeKind::MaxHp:
		// 最大HPを増やし、増えたぶんだけ回復もする
		m_partyMaxHp += UPGRADE_MAX_HP_AMOUNT;
		m_partyHp += UPGRADE_MAX_HP_AMOUNT;
		break;
	case UpgradeKind::RingSpeed:
		m_ringSpeedMultiplier += UPGRADE_RING_SPEED_STEP;
		break;
	default:
		// リングの大きさ・雷・衝撃波は、段階の数（m_upgradeLevels）を使う側が見るので、ここでは何もしない
		break;
	}
}

void Game::DamageParty(int amount, const Vec2& position, int hurtDetail, int hitMask)
{
	// 合体している間・合体が解けた直後・強化を選んで戻った直後は、食らわない
	// （強化を選んで戻った直後：選ぶ画面から戻った瞬間に食らうのは理不尽なため）
	if (IsFused() || m_invincibleRemainingSec > 0.0f || m_graceRemainingSec > 0.0f)
	{
		return;
	}

	// 猫ごとに、食らった直後は食らわない（同じ瞬間に重なった攻撃で、同じ猫が何度も減るのを防ぐ）。
	// 食らった猫の数だけ HP が減る：1 つの攻撃を 2 体とも食らったら、2 回ぶん
	int hitCount = 0;
	if (hitMask == HIT_PARTY)
	{
		// 舞台ぜんたいへの攻撃：2 体まとめて 1 回ぶん。どちらかが食らえる状態なら当たり、2 体とも のけぞる
		bool canHit = false;
		for (float invincibleSec : m_playerInvincibleSec)
		{
			canHit = canHit || (invincibleSec <= 0.0f);
		}
		if (!canHit)
		{
			return;
		}
		for (int player = 0; player < PLAYER_COUNT; player++)
		{
			m_playerInvincibleSec[player] = INVINCIBLE_SEC;
			m_players[player].hurtElapsedSec = 0.0f;
		}
		hitCount = 1;
	}
	else
	{
		for (int player = 0; player < PLAYER_COUNT; player++)
		{
			if ((hitMask & (1 << player)) != 0 && m_playerInvincibleSec[player] <= 0.0f)
			{
				m_playerInvincibleSec[player] = INVINCIBLE_SEC;
				m_players[player].hurtElapsedSec = 0.0f;
				hitCount++;
			}
		}
		if (hitCount == 0)
		{
			return;
		}
	}
	const int total = amount * hitCount;

	// 練習中は HP を減らさない。ただし「当たった」ことは伝える（音と画面の揺れで、失敗したと分かるように）
	if (!m_isTutorial && !m_isInvincible)
	{
		m_partyHp = std::max(m_partyHp - total, 0);
	}

	// 出来事は、フレームの最後に 1 つにまとめて出す（FlushHurtEvent）。場所は、2 つ目からは真ん中へ寄せる
	if (m_frameHurtAmount == 0)
	{
		m_frameHurtPosition = position;
		m_frameHurtDetail = hurtDetail;
	}
	else
	{
		m_frameHurtPosition = Vec2::Lerp(m_frameHurtPosition, position, 0.5f);
	}
	m_frameHurtAmount += total;
}

void Game::FlushHurtEvent()
{
	if (m_frameHurtAmount <= 0)
	{
		return;
	}
	AddEvent(GameEventKind::PlayerHurt, m_frameHurtPosition, 0.0f, m_frameHurtAmount, m_frameHurtDetail);
	m_frameHurtAmount = 0;
}

void Game::CancelAoeWarnings(uint32_t ownerId)
{
	if (ownerId == 0)
	{
		return;
	}
	for (size_t i = 0; i < m_aoeWarnings.size(); )
	{
		if (m_aoeWarnings[i].ownerId != ownerId)
		{
			i++;
			continue;
		}
		AddEvent(GameEventKind::AoeCancelled, m_aoeWarnings[i].center, m_aoeWarnings[i].radius, m_aoeWarnings[i].isLobbed ? 1 : 0,
			static_cast<int>(ownerId));
		m_aoeWarnings[i] = m_aoeWarnings.back();
		m_aoeWarnings.pop_back();
	}
}

void Game::OnEnemyDamaged(const Enemy& enemy, GameEventKind hitKind, int damage, int source, int orbBonus)
{
	AddEvent(hitKind, enemy.GetPosition(), 0.0f, damage, source);
	if (!enemy.IsDying())
	{
		return;
	}

	// 倒れた敵が出していた予告は、一緒に消す（倒したのに、残っていた予告で食らうことがあった）
	CancelAoeWarnings(enemy.GetId());

	if (enemy.GetKind() == EnemyKind::Boss)
	{
		// 出ている予告をすぐ消す（倒した後に、残っていた攻撃でやられるのを防ぐ）
		m_score += SCORE_PER_BOSS;
		m_boss.NotifyDefeated();
		AddEvent(GameEventKind::BossDefeated, enemy.GetPosition(), 0.0f, SCORE_PER_BOSS);
		return;
	}
	m_score += SCORE_PER_KILL;
	AddEvent(GameEventKind::EnemyKilled, enemy.GetPosition(), enemy.GetSpec().radius, SCORE_PER_KILL);

	// タイミング打ちは、倒すとたまる（倒し方は問わない）
	AddTimingCharge(TIMING_CHARGE_PER_KILL);

	// 広場（と練習）では、倒した場所に玉を落とす。ボス戦では落とさない（ボス戦では、もう育たない）
	if (!m_isBossFight)
	{
		DropOrbs(enemy, orbBonus);
	}
}

void Game::AddEvent(GameEventKind kind, const Vec2& position, float radius, int value, int detail)
{
	m_events.push_back({ kind, position, radius, value, detail });
}

void Game::ChangeState(GameState state)
{
	m_state = state;
	m_stateElapsedSec = 0.0f;
}

const Vec2& Game::FindNearestPlayerPosition(const Vec2& from) const
{
	const float distanceSq0 = (m_players[0].position - from).LengthSquared();
	const float distanceSq1 = (m_players[1].position - from).LengthSquared();
	return (distanceSq0 <= distanceSq1) ? m_players[0].position : m_players[1].position;
}

Enemy* Game::FindNearestEnemy(const Vec2& from, float maxDistance)
{
	Enemy* nearest = nullptr;
	float nearestDistanceSq = maxDistance * maxDistance;
	for (Enemy& enemy : m_enemies)
	{
		if (!IsTargetable(enemy))
		{
			continue;
		}
		const float distanceSq = (enemy.GetPosition() - from).LengthSquared();
		if (distanceSq <= nearestDistanceSq)
		{
			nearestDistanceSq = distanceSq;
			nearest = &enemy;
		}
	}
	return nearest;
}

bool Game::IsTargetable(const Enemy& enemy) const
{
	const bool isAirborneBoss = (enemy.GetKind() == EnemyKind::Boss && m_boss.IsAirborne());
	return !enemy.IsDying() && !isAirborneBoss;
}

Vec2 Game::ClampInsideArena(const Vec2& position, float margin)
{
	// 円の外に出ていたら、中心からの向きはそのままで、円の上（margin ぶん内側）まで引き戻す
	const float limit = ARENA_RADIUS - margin;
	const float distance = position.Length();
	return (distance > limit) ? position * (limit / distance) : position;
}

bool Game::IsOutsideArena(const Vec2& position)
{
	return position.LengthSquared() > ARENA_RADIUS * ARENA_RADIUS;
}

float Game::GetBulletSpeed(const Bullet& bullet)
{
	return bullet.isEnemyBullet ? ENEMY_BULLET_SPEED : BULLET_SPEED;
}

float Game::GetPlayerMoveSpeed() const
{
	return PLAYER_MOVE_SPEED * (IsFused() ? FUSION_SPEED_SCALE : 1.0f);
}

GameState Game::GetState() const
{
	return m_state;
}

const PlayerState& Game::GetPlayer(int index) const
{
	return m_players[index];
}

Vec2 Game::GetRingPosition(int ringIndex) const
{
	// 2 本目のリングは、1 本目と逆向きに走る（合体中は、猫をはさんで反対側を回る）
	const bool isSecond = (ringIndex == 1);

	// 合体している間は、猫のまわりを回っている
	if (IsFused())
	{
		constexpr float HALF_TURN_RAD = TWO_PI / 2.0f;
		const float angle = m_fusionRingAngleRad + (isSecond ? HALF_TURN_RAD : 0.0f);
		const Vec2 orbit(std::cos(angle) * FUSION_RING_ORBIT_RADIUS, std::sin(angle) * FUSION_RING_ORBIT_RADIUS);
		return m_players[0].position + orbit;
	}

	// 2体が重なっていると割合が出せない（0 で割る）ので、1P の位置に置く
	const float lineLength = Vec2::Distance(m_players[0].position, m_players[1].position);
	if (lineLength <= 0.0f)
	{
		return m_players[0].position;
	}
	const float ratio = m_ringDistanceFromPlayer1 / lineLength;
	return Vec2::Lerp(m_players[0].position, m_players[1].position, isSecond ? 1.0f - ratio : ratio);
}

int Game::GetRingCount() const
{
	return (m_upgradeLevels[static_cast<int>(UpgradeKind::SecondRing)] > 0) ? 2 : 1;
}

float Game::GetRingRadius() const
{
	const float upgraded = RING_RADIUS * (1.0f + UPGRADE_RING_SIZE_STEP * static_cast<float>(m_upgradeLevels[static_cast<int>(UpgradeKind::RingSize)]));
	if (IsFused())
	{
		return upgraded * FUSION_RING_SIZE_SCALE;
	}
	return IsRingBoosted() ? upgraded * TIMING_SIZE_SCALE : upgraded;
}

const std::vector<FusionShard>& Game::GetShards() const
{
	return m_shards;
}

int Game::GetShardCount() const
{
	return m_shardCount;
}

bool Game::CanFuse() const
{
	return !IsFused() && m_shardCount >= FUSION_SHARD_COST;
}

bool Game::IsFused() const
{
	return m_fusionRemainingSec > 0.0f;
}

float Game::GetFusionElapsedSec() const
{
	return m_fusionElapsedSec;
}

float Game::GetFusionRemainingSec() const
{
	return m_fusionRemainingSec;
}

UpgradeKind Game::GetUpgradeOffer(int index) const
{
	return m_upgradeOffers[index];
}

int Game::GetUpgradeCursor() const
{
	return m_upgradeCursor;
}

int Game::GetUpgradeLevel(UpgradeKind kind) const
{
	return m_upgradeLevels[static_cast<int>(kind)];
}

int Game::GetUpgradeCap(UpgradeKind kind)
{
	return UPGRADE_CAPS[static_cast<int>(kind)];
}

const std::vector<Enemy>& Game::GetEnemies() const
{
	return m_enemies;
}

const std::vector<Bullet>& Game::GetBullets() const
{
	return m_bullets;
}

const std::vector<AoeWarning>& Game::GetAoeWarnings() const
{
	return m_aoeWarnings;
}

const std::vector<GameEvent>& Game::GetEvents() const
{
	return m_events;
}

const Boss& Game::GetBoss() const
{
	return m_boss;
}

const Enemy* Game::GetBossEnemy() const
{
	for (const Enemy& enemy : m_enemies)
	{
		if (enemy.GetKind() == EnemyKind::Boss)
		{
			return &enemy;
		}
	}
	return nullptr;
}

bool Game::IsBossStage() const
{
	return m_isBossFight;
}

bool Game::IsBossIncoming() const
{
	return m_isBossIncoming || m_isDismissingEnemies;
}

float Game::GetBossIncomingRemainingSec() const
{
	return m_isBossIncoming ? m_bossIncomingRemainingSec : 0.0f;
}

int Game::GetPartyHp() const
{
	return m_partyHp;
}

int Game::GetPartyMaxHp() const
{
	return m_partyMaxHp;
}

int Game::GetLevel() const
{
	return m_progression.GetLevel();
}

int Game::GetExp() const
{
	return m_progression.GetExp();
}

int Game::GetExpToNext() const
{
	return m_progression.GetExpToNext();
}

const std::vector<ExpOrb>& Game::GetExpOrbs() const
{
	return m_orbs;
}

float Game::GetOrbRemainingSec(const ExpOrb& orb)
{
	return std::max(ORB_LIFE_SEC - orb.ageSec, 0.0f);
}

int Game::GetPhase() const
{
	return m_spawnDirector.GetPhase();
}

bool Game::IsWaveBreather() const
{
	return !m_isTutorial && !m_isBossFight && m_spawnDirector.IsBreather();
}

int Game::GetScore() const
{
	return m_score;
}

float Game::GetStateElapsedSec() const
{
	return m_stateElapsedSec;
}

float Game::GetFieldTimeLimitSec() const
{
	return GetSpec(m_difficulty).fieldTimeLimitSec;
}

float Game::GetFieldRemainingSec() const
{
	if (m_isTutorial || m_isBossFight)
	{
		return 0.0f;
	}
	return std::max(GetFieldTimeLimitSec() - m_elapsedSec, 0.0f);
}

bool Game::IsFieldTimerShown() const
{
	return m_difficulty == Difficulty::Hard;
}

float Game::GetElapsedSec() const
{
	return m_elapsedSec;
}
