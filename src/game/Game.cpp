#include "game/Game.h"
#include <algorithm>
#include <cmath>

namespace
{
	constexpr float US_PER_SEC = 1000000.0f;
	constexpr float TWO_PI = 6.2831853f;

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
	m_enemies.clear();
	m_bullets.clear();
	m_aoeWarnings.clear();
	m_events.clear();
	m_random = Random();

	m_partyMaxHp = START_MAX_HP;
	m_partyHp = m_partyMaxHp;
	m_stage = FIRST_STAGE;
	m_score = 0;
	m_moveSpeedMultiplier = 1.0f;
	m_ringSpeedMultiplier = 1.0f;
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

void Game::Update(const GameInput& input, uint64_t deltaUs)
{
	m_events.clear();
	const float deltaSec = std::min(static_cast<float>(deltaUs) / US_PER_SEC, MAX_STEP_SEC);
	m_stateElapsedSec += deltaSec;

	switch (m_state)
	{
	case GameState::Playing:
		UpdatePlaying(input, deltaSec);
		break;

	case GameState::UpgradeChoice:
		// 選んでいる間はゲームを止めておく
		if (input.upgradeChoice >= 0 && input.upgradeChoice < UPGRADE_CHOICE_COUNT)
		{
			ApplyUpgrade(static_cast<UpgradeKind>(input.upgradeChoice));
			BuildSpawnQueue();
			ChangeState(GameState::Playing);
			AddEvent(GameEventKind::UpgradeChosen, Vec2());
		}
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
			Reset();
		}
		break;
	}
	}
}

void Game::UpdatePlaying(const GameInput& input, float deltaSec)
{
	m_elapsedSec += deltaSec;
	UpdatePlayers(input, deltaSec);
	UpdateRing(deltaSec);
	UpdateSpawning(deltaSec);
	UpdateEnemies(deltaSec);
	UpdateRingHits();
	UpdateEnemyAttacks();
	UpdateShooting(input, deltaSec);
	UpdateBullets(deltaSec);
	UpdateAoeWarnings(deltaSec);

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
	for (int i = 0; i < PLAYER_COUNT; i++)
	{
		PlayerState& player = m_players[i];

		// 向きと強さに分ける。強さは 1 までに抑える（キーを斜めに押しても速くならないように）。
		// スティックを少しだけ倒したときは、そのぶんゆっくり動く
		const Vec2 move = input.players[i].move;
		const Vec2 direction = move.Normalized();
		const float strength = std::min(move.Length(), 1.0f);
		player.velocity = direction * (PLAYER_MOVE_SPEED * m_moveSpeedMultiplier * strength);

		// ほんの少しの入力では向きを変えない（スティックを戻す途中で、猫が逆を向いてしまうのを防ぐ）
		if (strength > FACING_INPUT_THRESHOLD)
		{
			player.facing = direction;
		}

		// 体が壁にめり込まないよう、半径ぶん内側で止める
		player.position = ClampInsideArena(player.position + player.velocity * deltaSec, PLAYER_RADIUS);

		// 敵の体に入り込めないよう、重なっているぶんだけ敵の中心から外へ押し出す
		for (const Enemy& enemy : m_enemies)
		{
			if (enemy.IsDying())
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
	const float lineLength = Vec2::Distance(m_players[0].position, m_players[1].position);
	const float step = RING_SPEED * m_ringSpeedMultiplier * deltaSec;
	m_ringDistanceFromPlayer1 += m_isRingHeadingToPlayer2 ? step : -step;

	if (m_isRingHeadingToPlayer2 && m_ringDistanceFromPlayer1 >= lineLength)
	{
		m_isRingHeadingToPlayer2 = false;
	}
	else if (!m_isRingHeadingToPlayer2 && m_ringDistanceFromPlayer1 <= 0.0f)
	{
		m_isRingHeadingToPlayer2 = true;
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
	m_spawnRemainingSec = ENEMY_SPAWN_INTERVAL_SEC;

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
		const bool isTouching = AreCirclesTouching(ringPosition, RING_RADIUS, enemy.GetPosition(), enemy.GetSpec().radius);
		if (enemy.NotifyRingTouch(isTouching, RING_DAMAGE))
		{
			OnEnemyDamaged(enemy, GameEventKind::RingHit);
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
				m_bullets.push_back({ enemy.GetPosition(), direction, true });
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
	for (int i = 0; i < PLAYER_COUNT; i++)
	{
		PlayerState& player = m_players[i];
		player.fireCooldownSec -= deltaSec;
		if (player.fireCooldownSec > 0.0f || !input.players[i].isFiring)
		{
			continue;
		}

		// 自分の体と重ならないよう、向いている方へ少し離した所から撃つ
		m_bullets.push_back({ player.position + player.facing * BULLET_SPAWN_OFFSET, player.facing, false });
		player.fireCooldownSec = BULLET_FIRE_COOLDOWN_SEC;
		AddEvent(GameEventKind::PlayerShot, player.position);
	}
}

void Game::UpdateBullets(float deltaSec)
{
	for (size_t i = 0; i < m_bullets.size(); )
	{
		Bullet& bullet = m_bullets[i];
		bullet.position += bullet.direction * BULLET_SPEED * deltaSec;
		bool isSpent = IsOutsideArena(bullet.position);

		if (!isSpent && bullet.isEnemyBullet)
		{
			// 1発が2体に同時に当たっても、減らすのは1回ぶん
			for (const PlayerState& player : m_players)
			{
				if (AreCirclesTouching(bullet.position, BULLET_RADIUS, player.position, PLAYER_RADIUS))
				{
					DamageParty(ENEMY_BULLET_DAMAGE, player.position);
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
				if (!enemy.IsDying() && AreCirclesTouching(bullet.position, BULLET_RADIUS, enemy.GetPosition(), enemy.GetSpec().radius))
				{
					enemy.TakeDamage(PLAYER_BULLET_DAMAGE);
					OnEnemyDamaged(enemy, GameEventKind::BulletHit);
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
		if (warning.elapsedSec < AOE_WARNING_SEC)
		{
			i++;
			continue;
		}

		// 2体とも入っていても1回ぶんしか減らさない。避けるのが楽しさなので、厳しくしすぎないため
		AddEvent(GameEventKind::AoeExploded, warning.center);
		for (const PlayerState& player : m_players)
		{
			if (AreCirclesTouching(warning.center, warning.radius, player.position, PLAYER_RADIUS))
			{
				DamageParty(AOE_DAMAGE, player.position);
				break;
			}
		}
		m_aoeWarnings[i] = m_aoeWarnings.back();
		m_aoeWarnings.pop_back();
	}
}

void Game::CheckStageClear()
{
	// しぼんでいる最中の敵も数える。消えきるまで次へ進まない
	if (!m_spawnQueue.empty() || !m_enemies.empty())
	{
		return;
	}

	const Vec2 center = Vec2::Lerp(m_players[0].position, m_players[1].position, 0.5f);
	if (m_stage >= CLEAR_STAGE)
	{
		ChangeState(GameState::Cleared);
		AddEvent(GameEventKind::GameCleared, center);
		return;
	}

	// 次のステージの前に、強化を1つ選ばせる
	m_stage++;
	m_aoeWarnings.clear();
	m_bullets.clear();
	ChangeState(GameState::UpgradeChoice);
	AddEvent(GameEventKind::StageCleared, center);
}

void Game::BuildSpawnQueue()
{
	m_spawnQueue.clear();

	// ステージ2～4は、その敵の倒し方を覚えてもらうためのステージなので、主役の1種類だけを出す。
	// 5からは、今まで出てきた全種類を混ぜる
	switch (m_stage)
	{
	case 1:
		m_spawnQueue.assign(STAGE_ENEMY_COUNT, EnemyKind::Basic);
		break;
	case 2:
		m_spawnQueue.assign(STAGE_ENEMY_COUNT, EnemyKind::Tank);
		break;
	case 3:
		m_spawnQueue.assign(STAGE_ENEMY_COUNT, EnemyKind::Ranged);
		break;
	case 4:
		m_spawnQueue.assign(STAGE_ENEMY_COUNT, EnemyKind::Turret);
		break;
	default:
		m_spawnQueue.insert(m_spawnQueue.end(), MIXED_STAGE_BASIC_COUNT, EnemyKind::Basic);
		m_spawnQueue.insert(m_spawnQueue.end(), MIXED_STAGE_OTHER_COUNT, EnemyKind::Tank);
		m_spawnQueue.insert(m_spawnQueue.end(), MIXED_STAGE_OTHER_COUNT, EnemyKind::Ranged);
		m_spawnQueue.insert(m_spawnQueue.end(), MIXED_STAGE_OTHER_COUNT, EnemyKind::Turret);
		break;
	}

	// 同じ種類が固まって出てこないよう、順番を混ぜる（後ろから順に、でたらめに選んだ相手と入れ替える）
	for (size_t i = m_spawnQueue.size(); i > 1; i--)
	{
		std::swap(m_spawnQueue[i - 1], m_spawnQueue[m_random.NextIndex(static_cast<uint32_t>(i))]);
	}
	m_spawnRemainingSec = ENEMY_SPAWN_INTERVAL_SEC * 0.5f;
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
}

void Game::ApplyUpgrade(UpgradeKind kind)
{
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
	}
}

void Game::DamageParty(int amount, const Vec2& position)
{
	// 練習中は HP を減らさない。ただし「当たった」ことは伝える（音と画面の揺れで、失敗したと分かるように）
	if (!m_isTutorial)
	{
		m_partyHp = std::max(m_partyHp - amount, 0);
	}
	AddEvent(GameEventKind::PlayerHurt, position);
}

void Game::OnEnemyDamaged(const Enemy& enemy, GameEventKind hitKind)
{
	AddEvent(hitKind, enemy.GetPosition());
	if (enemy.IsDying())
	{
		m_score += SCORE_PER_KILL;
		AddEvent(GameEventKind::EnemyKilled, enemy.GetPosition());
	}
}

void Game::AddEvent(GameEventKind kind, const Vec2& position)
{
	m_events.push_back({ kind, position });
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

int Game::CountAliveEnemies() const
{
	return static_cast<int>(m_enemies.size());
}

Vec2 Game::ClampInsideArena(const Vec2& position, float margin)
{
	return Vec2(
		std::clamp(position.x, -ARENA_HALF_WIDTH + margin, ARENA_HALF_WIDTH - margin),
		std::clamp(position.y, -ARENA_HALF_DEPTH + margin, ARENA_HALF_DEPTH - margin));
}

bool Game::IsOutsideArena(const Vec2& position)
{
	return std::abs(position.x) > ARENA_HALF_WIDTH || std::abs(position.y) > ARENA_HALF_DEPTH;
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
	// 2体が重なっていると割合が出せない（0 で割る）ので、1P の位置に置く
	const float lineLength = Vec2::Distance(m_players[0].position, m_players[1].position);
	if (lineLength <= 0.0f)
	{
		return m_players[0].position;
	}
	return Vec2::Lerp(m_players[0].position, m_players[1].position, m_ringDistanceFromPlayer1 / lineLength);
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
