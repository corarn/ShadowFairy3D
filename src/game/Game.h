#pragma once
#include <cstdint>
#include <vector>
#include "game/Enemy.h"
#include "game/GameInput.h"
#include "game/Random.h"
#include "game/Vec2.h"

enum class GameState
{
	Playing,
	UpgradeChoice,	// ステージの合間。強化を1つ選ぶまで時間を止める
	Cleared,
	GameOver,
};

enum class UpgradeKind
{
	MaxHp,
	MoveSpeed,
	RingSpeed,
};

// そのフレームに起きた出来事。音と演出（光の粒・画面の揺れ）は、これを見て出す。
// ルールの側は「何が起きたか」だけを伝え、どう見せるか・どんな音にするかは知らない。
enum class GameEventKind
{
	RingHit,
	BulletHit,
	EnemyKilled,
	PlayerHurt,
	PlayerShot,
	EnemyShot,
	AoeStarted,
	AoeExploded,
	StageCleared,
	UpgradeChosen,
	GameOver,
	GameCleared,
};

struct GameEvent
{
	GameEventKind kind;
	Vec2 position;
};

struct PlayerState
{
	Vec2 position;

	// 最後に動いた向き（長さ1）。止まっている間もこの向きを保ち、弾はこの向きへ飛ぶ
	Vec2 facing = Vec2(0.0f, 1.0f);

	// 今の速度。体を進む向きへ傾ける演出に使う
	Vec2 velocity;
	float fireCooldownSec = 0.0f;
};

struct Bullet
{
	Vec2 position;
	Vec2 direction;
	bool isEnemyBullet = false;
};

// 敵の範囲攻撃の予告。しばらく地面に円を見せてから、中にいるプレイヤーにダメージを与える
struct AoeWarning
{
	Vec2 center;
	float radius = 0.0f;
	float elapsedSec = 0.0f;
};

// ゲームのルール全部。2体でリングを往復させて、ステージごとに出てくる敵を全部倒す。
// 5ステージ目を倒しきったらクリア、2体で共有する HP が尽きたらゲームオーバー。
// 描画・音・キーボードのことは一切知らない（操作は GameInput で受け取り、結果は状態と GameEvent で返す）。
class Game
{
public:
	Game();

	void Reset();

	// 練習用の状態で始める。敵は勝手に出てこない・HP は減らない・ステージは進まない。
	// チュートリアルと、タイトル画面の後ろで猫を飛ばしておくのに使う
	void StartTutorial();
	bool IsTutorial() const;

	// 指定した場所に敵を1体出す（チュートリアル用）。isPassive が true なら、動かず攻撃もしない練習台になる
	void SpawnEnemyAt(EnemyKind kind, const Vec2& position, bool isPassive);
	void Update(const GameInput& input, uint64_t deltaUs);

	GameState GetState() const;
	const PlayerState& GetPlayer(int index) const;
	Vec2 GetRingPosition() const;
	const std::vector<Enemy>& GetEnemies() const;
	const std::vector<Bullet>& GetBullets() const;
	const std::vector<AoeWarning>& GetAoeWarnings() const;
	const std::vector<GameEvent>& GetEvents() const;
	int GetPartyHp() const;
	int GetPartyMaxHp() const;
	int GetStage() const;
	int GetScore() const;

	// 今の状態（強化の選択・クリア・ゲームオーバー）になってからの秒数。画面の演出に使う
	float GetStateElapsedSec() const;
	float GetElapsedSec() const;

	// 動ける範囲の半分の大きさ（中心は原点、単位は m）。舞台の壁もこれに合わせて置く
	static constexpr float ARENA_HALF_WIDTH = 13.0f;
	static constexpr float ARENA_HALF_DEPTH = 7.5f;

	static constexpr int PLAYER_COUNT = 2;
	static constexpr int UPGRADE_CHOICE_COUNT = 3;
	static constexpr int CLEAR_STAGE = 5;
	static constexpr float PLAYER_RADIUS = 0.50f;
	static constexpr float RING_RADIUS = 0.42f;
	static constexpr float BULLET_RADIUS = 0.22f;
	static constexpr float AOE_WARNING_SEC = 1.0f;

private:
	GameState m_state = GameState::Playing;
	bool m_isTutorial = false;
	PlayerState m_players[PLAYER_COUNT];
	std::vector<Enemy> m_enemies;
	std::vector<Bullet> m_bullets;
	std::vector<AoeWarning> m_aoeWarnings;
	std::vector<GameEvent> m_events;
	std::vector<EnemyKind> m_spawnQueue;
	Random m_random;

	int m_partyHp = START_MAX_HP;
	int m_partyMaxHp = START_MAX_HP;
	int m_stage = FIRST_STAGE;
	int m_score = 0;
	float m_moveSpeedMultiplier = 1.0f;
	float m_ringSpeedMultiplier = 1.0f;

	// リングが 1P からどれだけ進んだ所にいるか（m）と、どちらへ向かっているか
	float m_ringDistanceFromPlayer1 = 0.0f;
	bool m_isRingHeadingToPlayer2 = true;

	float m_spawnRemainingSec = 0.0f;
	float m_stateElapsedSec = 0.0f;
	float m_elapsedSec = 0.0f;

	void UpdatePlaying(const GameInput& input, float deltaSec);
	void UpdatePlayers(const GameInput& input, float deltaSec);
	void UpdateRing(float deltaSec);
	void UpdateSpawning(float deltaSec);
	void UpdateEnemies(float deltaSec);
	void UpdateRingHits();
	void UpdateEnemyAttacks();
	void UpdateShooting(const GameInput& input, float deltaSec);
	void UpdateBullets(float deltaSec);
	void UpdateAoeWarnings(float deltaSec);
	void CheckStageClear();

	void BuildSpawnQueue();
	void SpawnEnemy(EnemyKind kind);
	void ApplyUpgrade(UpgradeKind kind);
	void DamageParty(int amount, const Vec2& position);
	void OnEnemyDamaged(const Enemy& enemy, GameEventKind hitKind);
	void AddEvent(GameEventKind kind, const Vec2& position);
	void ChangeState(GameState state);
	const Vec2& FindNearestPlayerPosition(const Vec2& from) const;
	int CountAliveEnemies() const;

	static Vec2 ClampInsideArena(const Vec2& position, float margin);
	static bool IsOutsideArena(const Vec2& position);

	// --- プレイヤー ---
	static constexpr int   START_MAX_HP = 10;
	static constexpr float PLAYER_MOVE_SPEED = 5.0f;
	static constexpr float PLAYER_SPAWN_OFFSET_X = 1.7f;
	static constexpr float FACING_INPUT_THRESHOLD = 0.3f;

	// --- リング ---
	static constexpr int   RING_DAMAGE = 25;
	static constexpr float RING_SPEED = 10.0f;

	// --- 弾 ---
	static constexpr int   PLAYER_BULLET_DAMAGE = 15;
	static constexpr int   ENEMY_BULLET_DAMAGE = 1;
	static constexpr float BULLET_SPEED = 11.5f;
	static constexpr float BULLET_FIRE_COOLDOWN_SEC = 0.3f;
	static constexpr float BULLET_SPAWN_OFFSET = 0.7f;

	// --- 敵 ---
	static constexpr int   FIRST_STAGE = 1;
	static constexpr int   STAGE_ENEMY_COUNT = 5;
	static constexpr int   MIXED_STAGE_BASIC_COUNT = 4;
	static constexpr int   MIXED_STAGE_OTHER_COUNT = 2;
	static constexpr int   ENEMY_MAX_ALIVE = 15;
	static constexpr int   AOE_DAMAGE = 1;
	static constexpr int   SCORE_PER_KILL = 100;
	static constexpr float ENEMY_SPAWN_INTERVAL_SEC = 1.5f;
	static constexpr float MELEE_SPAWN_MIN_DISTANCE = 5.0f;
	static constexpr float MELEE_SPAWN_MAX_DISTANCE = 8.0f;
	static constexpr float RANGED_SPAWN_MIN_DISTANCE = 9.0f;
	static constexpr float RANGED_SPAWN_MAX_DISTANCE = 13.0f;
	static constexpr float ENEMY_SPAWN_WALL_MARGIN = 0.9f;

	// --- 強化 ---
	static constexpr int   UPGRADE_MAX_HP_AMOUNT = 3;
	static constexpr float UPGRADE_MOVE_SPEED_STEP = 0.15f;
	static constexpr float UPGRADE_RING_SPEED_STEP = 0.25f;

	// --- 進行 ---
	// 処理落ちで時間が大きく飛んでも、物が壁や敵をすり抜けないようにする上限
	static constexpr float MAX_STEP_SEC = 1.0f / 20.0f;

	// クリア・ゲームオーバーの直後は、世界をゆっくり動かして余韻を見せる
	static constexpr float END_SLOW_TIME_SCALE = 0.25f;
	static constexpr float RETRY_ACCEPT_DELAY_SEC = 1.5f;
};
