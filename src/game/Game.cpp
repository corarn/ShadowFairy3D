#include "game/Game.h"
#include <algorithm>
#include <cmath>

namespace
{
	constexpr float US_PER_SEC = 1000000.0f;
	constexpr float TWO_PI = 6.2831853f;

	// 難しさごとの数値。並び順は Difficulty と同じにすること。
	// 敵の HP は変えない。変えるのは「何体・どう混ざって出るか」「予告を見てから動ける時間」「受けられるダメージ」
	struct DifficultySpec
	{
		int startMaxHp;				// 最初の最大 HP
		int stageEnemyCount;		// ステージ 1～4 で出す、主役の敵の数
		int extraEnemyCount;		// ステージ 2～4 で、主役に混ぜる「1つ前のステージの敵」の数
		int mixedBasicCount;		// ステージ 5 の Basic の数
		int mixedOtherCount;		// ステージ 5 の、ほかの3種類それぞれの数
		float spawnIntervalSec;		// 敵が出てくる間隔
		float aoeWarningSec;		// 範囲攻撃の予告の長さ
		float bossCastScale;		// ボスの予備動作の長さの倍率
		int bossBarrierHitCount;	// ボスの「ため咆哮」を止めるのに必要な、リングを当てる回数
	};
	const DifficultySpec DIFFICULTY_SPECS[static_cast<int>(Difficulty::Count)] =
	{
		{ 12, 4, 0, 3, 1, 1.9f, 1.35f, 1.25f, 3 },	// Easy
		{ 10, 5, 0, 4, 2, 1.5f, 1.00f, 1.00f, 4 },	// Normal
		{  8, 6, 2, 5, 3, 1.1f, 0.78f, 0.85f, 5 },	// Hard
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
	m_stage = FIRST_STAGE;
	m_score = 0;
	m_moveSpeedMultiplier = 1.0f;
	m_ringSpeedMultiplier = 1.0f;
	m_invincibleRemainingSec = 0.0f;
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
	m_spawnRemainingSec = 0.0f;
	m_stateElapsedSec = 0.0f;
	m_elapsedSec = 0.0f;

	// 重なって出てくると2体を結ぶ線の向きが決まらないので、左右に離して置く
	m_players[0] = PlayerState();
	m_players[1] = PlayerState();
	m_players[0].position = Vec2(-PLAYER_SPAWN_OFFSET_X, 0.0f);
	m_players[1].position = Vec2(PLAYER_SPAWN_OFFSET_X, 0.0f);

	BuildSpawnQueue();
}

void Game::StartTutorial()
{
	Reset();
	m_isTutorial = true;

	// 敵は Tutorial が1体ずつ出すので、ステージ用の出現の予定は空にしておく
	m_spawnQueue.clear();
}

bool Game::IsTutorial() const
{
	return m_isTutorial;
}

void Game::SpawnEnemyAt(EnemyKind kind, const Vec2& position, bool isPassive)
{
	m_enemies.emplace_back(kind, ClampInsideArena(position, ENEMY_SPAWN_WALL_MARGIN));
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
	m_isRingHeadingToPlayer2 = true;
}

void Game::GrantShards(int count)
{
	m_shardCount = std::min(m_shardCount + count, SHARD_MAX_COUNT);
}

void Game::StartBossFight(bool isInvincible)
{
	Reset();
	m_isInvincible = isInvincible;
	m_stage = BOSS_STAGE;
	BuildSpawnQueue();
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
			// ボス戦で倒れたときは、ステージ 1 まで戻さずに、ボス戦の最初からやり直す（強化もそのまま）。
			// 何度も挑んで攻撃を覚える戦いなので、毎回 5 ステージをやり直させない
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
		BuildSpawnQueue();
		ChangeState(GameState::Playing);
		AddEvent(GameEventKind::UpgradeChosen, Vec2(), 0.0f, static_cast<int>(chosen));
	}
}

void Game::UpdatePlaying(const GameInput& input, float deltaSec)
{
	m_elapsedSec += deltaSec;
	m_invincibleRemainingSec = std::max(m_invincibleRemainingSec - deltaSec, 0.0f);
	UpdateFusion(input, deltaSec);
	UpdatePlayers(input, deltaSec);
	UpdateShards(deltaSec);
	UpdateRing(deltaSec);
	UpdateSpawning(deltaSec);
	UpdateEnemies(deltaSec);
	UpdateBoss(deltaSec);
	UpdateRingHits();
	UpdateEnemyAttacks();
	UpdateAim();
	UpdateShooting(input, deltaSec);
	UpdateLightning(deltaSec);
	UpdateBullets(deltaSec);
	UpdateAoeWarnings(deltaSec);
	CollectBossEvents();

	// しぼむ演出が終わった敵を消す
	m_enemies.erase(std::remove_if(m_enemies.begin(), m_enemies.end(),
		[](const Enemy& enemy) { return enemy.IsGone(); }), m_enemies.end());

	// 練習中は、ステージクリアもゲームオーバーも起こさない
	if (m_isTutorial)
	{
		return;
	}

	CheckStageClear();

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
		player.position = ClampInsideArena(player.position + player.velocity * deltaSec, PLAYER_RADIUS);
		player.position.x = std::clamp(player.position.x, -m_playerHalfWidth + PLAYER_RADIUS, m_playerHalfWidth - PLAYER_RADIUS);
		player.position.y = std::clamp(player.position.y, -m_playerHalfDepth + PLAYER_RADIUS, m_playerHalfDepth - PLAYER_RADIUS);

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

	// 端（猫の所）に届いたら折り返す。衝撃波の強化を持っていれば、届いた猫のまわりに出す
	if (m_isRingHeadingToPlayer2 && m_ringDistanceFromPlayer1 >= lineLength)
	{
		m_isRingHeadingToPlayer2 = false;
		EmitShockwave(1);
	}
	else if (!m_isRingHeadingToPlayer2 && m_ringDistanceFromPlayer1 <= 0.0f)
	{
		m_isRingHeadingToPlayer2 = true;
		EmitShockwave(0);
	}

	// 端での行き過ぎに加えて、2体が急に近づいて線が縮んだときも、線からはみ出さないように収める
	m_ringDistanceFromPlayer1 = std::clamp(m_ringDistanceFromPlayer1, 0.0f, lineLength);
}

void Game::UpdateSpawning(float deltaSec)
{
	if (m_spawnQueue.empty())
	{
		return;
	}

	m_spawnRemainingSec -= deltaSec;
	if (m_spawnRemainingSec > 0.0f)
	{
		return;
	}
	m_spawnRemainingSec = GetSpec(m_difficulty).spawnIntervalSec;

	// 多すぎると画面が埋まるので、上限に達していたら今回は見送る
	if (CountAliveEnemies() >= ENEMY_MAX_ALIVE)
	{
		return;
	}
	SpawnEnemy(m_spawnQueue.back());
	m_spawnQueue.pop_back();
}

void Game::UpdateEnemies(float deltaSec)
{
	for (Enemy& enemy : m_enemies)
	{
		enemy.Update(deltaSec, FindNearestPlayerPosition(enemy.GetPosition()), PLAYER_RADIUS);

		// 距離を取る敵が、離れ続けて外まで逃げないようにする
		enemy.SetPosition(ClampInsideArena(enemy.GetPosition(), enemy.GetSpec().radius));
	}
}

void Game::UpdateRingHits()
{
	const Vec2 ringPosition = GetRingPosition();
	for (Enemy& enemy : m_enemies)
	{
		const bool isTouching = IsTargetable(enemy) && AreCirclesTouching(ringPosition, GetRingRadius(), enemy.GetPosition(), enemy.GetSpec().radius);
		if (enemy.NotifyRingTouch(isTouching, IsFused() ? RING_DAMAGE * FUSION_RING_DAMAGE_SCALE : RING_DAMAGE))
		{
			// ボスの「ため咆哮」は、リングを当てた回数で止める
			if (enemy.GetKind() == EnemyKind::Boss)
			{
				m_boss.NotifyRingHit();
			}
			OnEnemyDamaged(enemy, GameEventKind::RingHit, IsFused() ? RING_DAMAGE * FUSION_RING_DAMAGE_SCALE : RING_DAMAGE,
				IsFused() ? DamageSource::FUSION_RING : DamageSource::RING);
		}
	}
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
		const Vec2 target = FindNearestPlayerPosition(enemy.GetPosition());
		if (spec.attack == EnemyAttack::BulletAtNearestPlayer)
		{
			// 重なっていると撃つ向きが決まらない
			const Vec2 direction = (target - enemy.GetPosition()).Normalized();
			if (direction.LengthSquared() > 0.0f)
			{
				m_bullets.push_back({ enemy.GetPosition(), direction, true, ENEMY_BULLET_DAMAGE });
				AddEvent(GameEventKind::EnemyShot, enemy.GetPosition());
			}
			continue;
		}

		const Vec2 center = (spec.attack == EnemyAttack::AoeAtSelf) ? enemy.GetPosition() : target;
		m_aoeWarnings.push_back({ center, spec.castRadius, 0.0f });
		AddEvent(GameEventKind::AoeStarted, center);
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

	for (int i = 0; i < PLAYER_COUNT; i++)
	{
		PlayerState& player = m_players[i];
		player.fireCooldownSec -= deltaSec;
		if (player.fireCooldownSec > 0.0f || !input.players[i].isFiring)
		{
			continue;
		}

		// 自分の体と重ならないよう、狙っている方へ少し離した所から撃つ
		m_bullets.push_back({ player.position + player.aim * BULLET_SPAWN_OFFSET, player.aim, false, PLAYER_BULLET_DAMAGE });
		player.fireCooldownSec = BULLET_FIRE_COOLDOWN_SEC;
		AddEvent(GameEventKind::PlayerShot, player.position);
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

void Game::UpdateLightning(float deltaSec)
{
	const int level = m_upgradeLevels[static_cast<int>(UpgradeKind::Lightning)];
	if (level <= 0)
	{
		return;
	}

	m_lightningRemainingSec -= deltaSec;
	if (m_lightningRemainingSec > 0.0f)
	{
		return;
	}

	// どちらかの猫の近くにいる敵を、近い順に並べる
	struct Candidate
	{
		float distanceSq;
		Enemy* enemy;
	};
	std::vector<Candidate> candidates;
	for (Enemy& enemy : m_enemies)
	{
		if (!IsTargetable(enemy))
		{
			continue;
		}
		const float distanceSq = (FindNearestPlayerPosition(enemy.GetPosition()) - enemy.GetPosition()).LengthSquared();
		if (distanceSq <= LIGHTNING_RANGE * LIGHTNING_RANGE)
		{
			candidates.push_back({ distanceSq, &enemy });
		}
	}

	// 近くに敵がいなければ、時間を巻き戻さずに待つ（敵が近づいた瞬間に落ちる）
	if (candidates.empty())
	{
		return;
	}
	std::sort(candidates.begin(), candidates.end(),
		[](const Candidate& a, const Candidate& b) { return a.distanceSq < b.distanceSq; });

	// 段階の数だけ、別々の敵に落とす
	const size_t strikeCount = std::min(candidates.size(), static_cast<size_t>(level));
	for (size_t i = 0; i < strikeCount; i++)
	{
		candidates[i].enemy->TakeDamage(LIGHTNING_DAMAGE);
		OnEnemyDamaged(*candidates[i].enemy, GameEventKind::LightningStruck, LIGHTNING_DAMAGE, DamageSource::LIGHTNING);
	}
	m_lightningRemainingSec = LIGHTNING_INTERVAL_SEC;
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

	bool hasHit = false;
	for (Enemy& enemy : m_enemies)
	{
		if (IsTargetable(enemy) && AreCirclesTouching(center, radius, enemy.GetPosition(), enemy.GetSpec().radius))
		{
			enemy.TakeDamage(SHOCKWAVE_DAMAGE);
			OnEnemyDamaged(enemy, GameEventKind::BulletHit, SHOCKWAVE_DAMAGE, DamageSource::SHOCKWAVE);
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
		bullet.position += bullet.direction * BULLET_SPEED * deltaSec;
		bullet.ageSec += deltaSec;
		bool isSpent = IsOutsideArena(bullet.position);

		if (!isSpent && bullet.isEnemyBullet)
		{
			// 1発が2体に同時に当たっても、減らすのは1回ぶん
			for (const PlayerState& player : m_players)
			{
				if (AreCirclesTouching(bullet.position, BULLET_RADIUS, player.position, PLAYER_RADIUS))
				{
					DamageParty(ENEMY_BULLET_DAMAGE, player.position, HurtDetail::ENEMY_BULLET);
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
		for (const PlayerState& player : m_players)
		{
			if (inside == nullptr && AreCirclesTouching(warning.center, warning.radius, player.position, PLAYER_RADIUS))
			{
				inside = &player;
			}
		}
		warning.hadPlayerInside = warning.hadPlayerInside || (inside != nullptr);
		if (warning.elapsedSec < GetAoeWarningSec())
		{
			i++;
			continue;
		}

		// 2体とも入っていても1回ぶんしか減らさない。避けるのが楽しさなので、厳しくしすぎないため
		AddEvent(GameEventKind::AoeExploded, warning.center, warning.radius);
		if (inside != nullptr)
		{
			DamageParty(AOE_DAMAGE, inside->position, HurtDetail::ENEMY_AOE);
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
		DamageParty(hit.damage, hit.position, HurtDetail::BOSS_ATTACK_BASE + static_cast<int>(hit.attack));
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
	const bool isFusePressed = input.isFuseDown && !m_wasFuseDown;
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
	m_invincibleRemainingSec = INVINCIBLE_SEC;
	AddEvent(GameEventKind::FusionEnded, center);
}

void Game::BeginBossFight()
{
	m_enemies.clear();
	m_bullets.clear();
	m_aoeWarnings.clear();
	m_spawnQueue.clear();
	m_shards.clear();
	m_shardCount = 0;
	m_fusionRemainingSec = 0.0f;

	// 長い戦いになるので、HP を満タンに戻してから始める
	m_partyHp = m_partyMaxHp;

	// ボスが落ちてくる真ん中を空けて、手前の左右に立たせる
	m_players[0].position = Vec2(-BOSS_START_OFFSET_X, BOSS_START_Y);
	m_players[1].position = Vec2(BOSS_START_OFFSET_X, BOSS_START_Y);
	m_ringDistanceFromPlayer1 = 0.0f;
	m_isRingHeadingToPlayer2 = true;

	// 体（HP と当たり判定）は、ほかの敵と同じ仕組みに乗せる。動きと攻撃は Boss が決めるので、自分では何もさせない
	m_boss.Start(ARENA_RADIUS, GetSpec(m_difficulty).bossCastScale, GetSpec(m_difficulty).bossBarrierHitCount);
	m_enemies.emplace_back(EnemyKind::Boss, m_boss.GetPosition());
	m_enemies.back().SetPassive(true);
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

void Game::CheckStageClear()
{
	// しぼんでいる最中の敵も数える。消えきるまで次へ進まない
	if (!m_spawnQueue.empty() || !m_enemies.empty())
	{
		return;
	}

	const Vec2 center = Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f);
	// 最後はボス戦。ボスが倒れきったら（倒れる演出が終わって消えたら）クリア
	if (m_stage >= BOSS_STAGE)
	{
		ChangeState(GameState::Cleared);
		AddEvent(GameEventKind::GameCleared, center);
		return;
	}

	// 次のステージの前に、強化を1つ選ばせる
	m_stage++;
	m_aoeWarnings.clear();
	m_bullets.clear();
	RollUpgradeOffers();
	ChangeState(GameState::UpgradeChoice);
	AddEvent(GameEventKind::StageCleared, center);
}

void Game::BuildSpawnQueue()
{
	m_spawnQueue.clear();

	// ふつうのステージを全部終えたら、ボス戦
	if (m_stage >= BOSS_STAGE)
	{
		BeginBossFight();
		return;
	}

	// ステージ1～4は、その敵の倒し方を覚えてもらうためのステージなので、主役の1種類を出す（順に Basic・Tank・Ranged・Turret）。
	// 「むずかしい」では、そこへ1つ前のステージの敵を少し混ぜる（覚えたはずの相手を、新しい相手と同時にさばかせる）。
	// 5 は、今まで出てきた全種類を混ぜる
	const DifficultySpec& spec = GetSpec(m_difficulty);
	const EnemyKind stageKinds[] = { EnemyKind::Basic, EnemyKind::Tank, EnemyKind::Ranged, EnemyKind::Turret };
	constexpr int SINGLE_KIND_STAGE_COUNT = 4;
	if (m_stage <= SINGLE_KIND_STAGE_COUNT)
	{
		m_spawnQueue.assign(static_cast<size_t>(spec.stageEnemyCount), stageKinds[m_stage - 1]);
		if (m_stage >= 2)
		{
			m_spawnQueue.insert(m_spawnQueue.end(), static_cast<size_t>(spec.extraEnemyCount), stageKinds[m_stage - 2]);
		}
	}
	else
	{
		m_spawnQueue.insert(m_spawnQueue.end(), static_cast<size_t>(spec.mixedBasicCount), EnemyKind::Basic);
		m_spawnQueue.insert(m_spawnQueue.end(), static_cast<size_t>(spec.mixedOtherCount), EnemyKind::Tank);
		m_spawnQueue.insert(m_spawnQueue.end(), static_cast<size_t>(spec.mixedOtherCount), EnemyKind::Ranged);
		m_spawnQueue.insert(m_spawnQueue.end(), static_cast<size_t>(spec.mixedOtherCount), EnemyKind::Turret);
	}

	// 同じ種類が固まって出てこないよう、順番を混ぜる（後ろから順に、でたらめに選んだ相手と入れ替える）
	for (size_t i = m_spawnQueue.size(); i > 1; i--)
	{
		std::swap(m_spawnQueue[i - 1], m_spawnQueue[m_random.NextIndex(static_cast<uint32_t>(i))]);
	}
	m_spawnRemainingSec = spec.spawnIntervalSec * 0.5f;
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

	// 壁ぎわに埋まると弾が届かなくなるので、少し内側に出す
	m_enemies.emplace_back(kind, ClampInsideArena(center + offset, ENEMY_SPAWN_WALL_MARGIN));
	const Enemy& spawned = m_enemies.back();
	AddEvent(GameEventKind::EnemySpawned, spawned.GetPosition(), spawned.GetSpec().radius, static_cast<int>(kind));
}

void Game::RollUpgradeOffers()
{
	// 全部の種類を並べて、前から順に「残りの中からでたらめに1つ」と入れ替えていく。
	// 先頭の3つを使えば、同じものが2つ出ることのない3つが選べる
	UpgradeKind pool[UPGRADE_KIND_COUNT];
	for (int i = 0; i < UPGRADE_KIND_COUNT; i++)
	{
		pool[i] = static_cast<UpgradeKind>(i);
	}
	for (int i = 0; i < UPGRADE_CHOICE_COUNT; i++)
	{
		const int pick = i + static_cast<int>(m_random.NextIndex(static_cast<uint32_t>(UPGRADE_KIND_COUNT - i)));
		std::swap(pool[i], pool[pick]);
		m_upgradeOffers[i] = pool[i];
	}

	// カーソルは真ん中から。左右どちらへも1回で届く
	m_upgradeCursor = UPGRADE_CHOICE_COUNT / 2;
}

void Game::ApplyUpgrade(UpgradeKind kind)
{
	m_upgradeLevels[static_cast<int>(kind)]++;

	switch (kind)
	{
	case UpgradeKind::MaxHp:
		// 最大HPを増やし、増えたぶんだけ回復もする
		m_partyMaxHp += UPGRADE_MAX_HP_AMOUNT;
		m_partyHp += UPGRADE_MAX_HP_AMOUNT;
		break;
	case UpgradeKind::MoveSpeed:
		m_moveSpeedMultiplier += UPGRADE_MOVE_SPEED_STEP;
		break;
	case UpgradeKind::RingSpeed:
		m_ringSpeedMultiplier += UPGRADE_RING_SPEED_STEP;
		break;
	default:
		// リングの大きさ・雷・衝撃波は、段階の数（m_upgradeLevels）を使う側が見るので、ここでは何もしない
		break;
	}
}

void Game::DamageParty(int amount, const Vec2& position, int hurtDetail)
{
	// 合体している間と、食らった直後は、食らわない。
	// （食らった直後：同じ瞬間に重なった攻撃（チーズが2つ落ちてきた、など）で何度も減るのを防ぐ）
	if (IsFused() || m_invincibleRemainingSec > 0.0f)
	{
		return;
	}
	m_invincibleRemainingSec = INVINCIBLE_SEC;

	// 練習中は HP を減らさない。ただし「当たった」ことは伝える（音と画面の揺れで、失敗したと分かるように）
	if (!m_isTutorial && !m_isInvincible)
	{
		m_partyHp = std::max(m_partyHp - amount, 0);
	}

	// どちらの猫が食らったかを覚える（その猫だけ、のけぞらせる）。当たった場所がその猫の体の中なら、その猫。
	// どちらの体の中でもなければ、舞台ぜんたいへの攻撃なので、2体とも
	bool isAnyoneHit = false;
	for (PlayerState& player : m_players)
	{
		if (Vec2::Distance(player.position, position) <= PLAYER_RADIUS)
		{
			player.hurtElapsedSec = 0.0f;
			isAnyoneHit = true;
		}
	}
	if (!isAnyoneHit)
	{
		for (PlayerState& player : m_players)
		{
			player.hurtElapsedSec = 0.0f;
		}
	}
	AddEvent(GameEventKind::PlayerHurt, position, 0.0f, amount, hurtDetail);
}

void Game::OnEnemyDamaged(const Enemy& enemy, GameEventKind hitKind, int damage, int source)
{
	AddEvent(hitKind, enemy.GetPosition(), 0.0f, damage, source);
	if (!enemy.IsDying())
	{
		return;
	}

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

int Game::CountAliveEnemies() const
{
	return static_cast<int>(m_enemies.size());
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

float Game::GetPlayerMoveSpeed() const
{
	return PLAYER_MOVE_SPEED * m_moveSpeedMultiplier * (IsFused() ? FUSION_SPEED_SCALE : 1.0f);
}

GameState Game::GetState() const
{
	return m_state;
}

const PlayerState& Game::GetPlayer(int index) const
{
	return m_players[index];
}

Vec2 Game::GetRingPosition() const
{
	// 合体している間は、猫のまわりを回っている
	if (IsFused())
	{
		const Vec2 orbit(std::cos(m_fusionRingAngleRad) * FUSION_RING_ORBIT_RADIUS, std::sin(m_fusionRingAngleRad) * FUSION_RING_ORBIT_RADIUS);
		return m_players[0].position + orbit;
	}

	// 2体が重なっていると割合が出せない（0 で割る）ので、1P の位置に置く
	const float lineLength = Vec2::Distance(m_players[0].position, m_players[1].position);
	if (lineLength <= 0.0f)
	{
		return m_players[0].position;
	}
	return Vec2::Lerp(m_players[0].position, m_players[1].position, m_ringDistanceFromPlayer1 / lineLength);
}

float Game::GetRingRadius() const
{
	const float upgraded = RING_RADIUS * (1.0f + UPGRADE_RING_SIZE_STEP * static_cast<float>(m_upgradeLevels[static_cast<int>(UpgradeKind::RingSize)]));
	return IsFused() ? upgraded * FUSION_RING_SIZE_SCALE : upgraded;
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
	return m_stage >= BOSS_STAGE;
}

int Game::GetPartyHp() const
{
	return m_partyHp;
}

int Game::GetPartyMaxHp() const
{
	return m_partyMaxHp;
}

int Game::GetStage() const
{
	return m_stage;
}

int Game::GetScore() const
{
	return m_score;
}

float Game::GetStateElapsedSec() const
{
	return m_stateElapsedSec;
}

float Game::GetElapsedSec() const
{
	return m_elapsedSec;
}
