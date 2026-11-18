#pragma once
#include <cstdint>
#include <vector>
#include "game/Boss.h"
#include "game/Difficulty.h"
#include "game/Enemy.h"
#include "game/GameEvent.h"
#include "game/GameInput.h"
#include "game/Progression.h"
#include "game/Random.h"
#include "game/SpawnDirector.h"
#include "game/Vec2.h"

enum class GameState
{
	Playing,
	UpgradeChoice,	// レベルが上がった。強化を1つ選ぶまで時間を止める
	Cleared,
	GameOver,
};

// 強化（スキル）の種類。レベルが上がるたびに、この中からでたらめに選ばれた3つが出てくる（上限まで取ったものは出ない）。
// 足すのは「2 体の位置関係で効くもの」だけ。移動速度は、数字が増えるだけでよけが簡単になり緊張が減るので、やめた
enum class UpgradeKind
{
	MaxHp,				// 最大 HP を増やす（唯一の守りの選択肢）
	RingSpeed,			// リングが速く往復する
	RingSize,			// リングが大きくなる
	Shockwave,			// リングが猫に届くたびに、その猫のまわりへ衝撃波が出る（出る場所が、猫の立ち位置で決まる）
	PincerLightning,	// はさみ雷：2 体の真ん中の近くに敵がいると、そこへ雷が落ちる（敵を 2 体ではさむと落ちる）
	BindingThread,		// 結びの糸：2 体を結ぶ線が敵を横切ったら、切ってダメージ（線を振り回すこと自体が攻撃になる）
	SecondRing,			// ふたつ目の輪：逆向きに走る 2 本目のリング（1 本ずつは弱くなる。線の上に敵をそろえる価値が倍）。レベル 4 から出る
	Tension,			// 張りつめ：2 体が離れているほど、リングのダメージが増える（離れるほど強いが、守りにくく往復も遅い）

	Count,				// 種類の数。配列の大きさを決めるための印で、選べる強化ではない
};

struct PlayerState
{
	Vec2 position;

	// 最後に動いた向き（長さ1）。止まっている間もこの向きを保つ。体はこの向きを向く
	Vec2 facing = Vec2(0.0f, 1.0f);

	// 弾が飛ぶ向き（長さ1）。いちばん近い敵のほうを向く。敵がいなければ facing と同じ
	Vec2 aim = Vec2(0.0f, 1.0f);

	// 今の速度。体を進む向きへ傾ける演出に使う
	Vec2 velocity;
	float fireCooldownSec = 0.0f;

	// 最後に攻撃を食らってからの秒数。食らった動き（のけぞり・点滅）に使う。まだ食らっていなければ大きな値
	float hurtElapsedSec = NEVER_HURT_SEC;

	static constexpr float NEVER_HURT_SEC = 1000.0f;
};

struct Bullet
{
	Vec2 position;
	Vec2 direction;
	bool isEnemyBullet = false;

	// 当たったときに与えるダメージ
	int damage = 0;

	// 撃たれてからの秒数（ボットが「出てから気づくまでの遅れ」をまねるのに使う）
	float ageSec = 0.0f;

	// 合体中に撃った弾なら true（ダメージの出どころを数え分けるため）
	bool isFusionBullet = false;
};

// ボスが動けなくなったときに落とす「合体のかけら」1つ。猫が触れると拾える。しばらくすると消える
struct FusionShard
{
	Vec2 position;
	float ageSec = 0.0f;
};

// 倒した敵が落とす玉。猫が近づくと吸い寄せられて、触れたら拾う。しばらくすると消える。
// 経験値の玉（value の分だけ経験値が入る）と、回復の玉（HP が 1 回復する）がある
struct ExpOrb
{
	Vec2 position;
	int value = 0;
	bool isHeal = false;
	float ageSec = 0.0f;

	// 吸い寄せている猫の番号。まだ吸い寄せられていなければ -1
	int attractedPlayer = -1;
};

// 敵の範囲攻撃の予告。しばらく地面に円を見せてから、中にいるプレイヤーにダメージを与える
struct AoeWarning
{
	Vec2 center;
	float radius = 0.0f;
	float elapsedSec = 0.0f;

	// 予告が出ている間に、1度でも猫が中にいたら true（中にいたのに逃げきったら「よけた」ごほうびを出すため）
	bool hadPlayerInside = false;

	// この予告を出した敵の番号（Enemy::GetId）。その敵が倒れたら、予告も一緒に消す（倒したのに食らう、を無くす）。0 なら持ち主なし
	uint32_t ownerId = 0;

	// 予告を出した敵がいた場所。離れた所をねらう攻撃で、見た目の側が「どこから飛んで来るか」を描くのに使う
	Vec2 origin;

	// 離れた所から飛んで来る攻撃（置き物の敵の砲弾）なら true。自分の足元に出す攻撃なら false
	bool isLobbed = false;
};

// ゲームのルール全部。2体でリングを往復させて、月の広場に続けて出てくる敵を倒す。
// 倒して育ち（強化を選ぶ）、MAX_LEVEL 回育ったら（または GetFieldTimeLimitSec たったら）ボス戦。ボスを倒したらクリア、2体で共有する HP が尽きたらゲームオーバー。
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

	// でたらめな数の種を入れ替える。入れ替えなければ毎回同じ並びになる（撮影モードで同じ絵を撮るため）。
	// ふつうに遊ぶときは、起動した時刻を入れて、毎回違う展開にする
	void SetRandomSeed(uint32_t seed);

	// ステージを飛ばして、いきなりボス戦から始める（ボスだけ練習したいとき・撮影モード用）。
	// isInvincible が true なら HP が減らない（撮影モードで、自動操縦が倒されずに最後まで撮れるように）
	void StartBossFight(bool isInvincible);

	// true にすると HP が減らない（撮影モード・計測モードで、自動操縦が倒されずに広場の最後まで撮れるように）。Reset で false に戻る
	void SetInvincible(bool isInvincible);

	// 難しさを選ぶ。次に Reset・StartTutorial・StartBossFight したときから効く
	void SetDifficulty(Difficulty difficulty);
	Difficulty GetDifficulty() const;

	// 敵の範囲攻撃の予告が、出てから爆発するまでの秒数（難しさで変わる）
	float GetAoeWarningSec() const;

	// 猫が動ける範囲を、舞台の円の中の、さらに四角の中だけにする（控室用。中心は原点）。Reset・StartTutorial で、舞台いっぱいに戻る
	void SetPlayerBounds(float halfWidth, float halfDepth);

	// 2体を、指定した場所に置き直す
	void PlacePlayers(const Vec2& position1, const Vec2& position2);

	// 指定した場所に玉を 1 個落とす（チュートリアルの「玉を拾う」と、撮影モードで玉の見た目を確かめる用）
	void SpawnOrbAt(const Vec2& position, int value, bool isHeal);

	// 「合体のかけら」を、拾ったことにして増やす（撮影モードで、合体の見た目を確かめる用）
	void GrantShards(int count);

	// 強化を1段階、すぐに付ける（撮影モードで、雷や衝撃波の見た目を確かめる用）
	void GrantUpgrade(UpgradeKind kind);
	void Update(const GameInput& input, uint64_t deltaUs);

	GameState GetState() const;
	const PlayerState& GetPlayer(int index) const;

	// リングの場所。ringIndex は 0～GetRingCount()-1（「ふたつ目の輪」を持つと 2 本になる。2 本目は 1 本目と逆向きに走る）
	Vec2 GetRingPosition(int ringIndex = 0) const;
	int GetRingCount() const;

	// 猫が今、全速で動いたときの速さ（m/秒）。強化と合体で変わる
	float GetPlayerMoveSpeed() const;

	// リングの今の半径。強化で大きくなる
	float GetRingRadius() const;

	// 強化の選択画面に出ている選択肢（index は 0～UPGRADE_CHOICE_COUNT-1）と、今カーソルが合っている番号
	UpgradeKind GetUpgradeOffer(int index) const;
	int GetUpgradeCursor() const;

	// その強化を今まで何回選んだか
	int GetUpgradeLevel(UpgradeKind kind) const;

	// その強化を何回まで選べるか
	static int GetUpgradeCap(UpgradeKind kind);

	// --- タイミング打ち ---
	// 今、猫 playerIndex のボタンを押せば、タイミング打ちが決まるか（使える状態で、リングがその猫に着く少し前～着いた直後。
	// ふたつ目の輪を持っていれば、2 本目がその猫に着くときも）。合体中は false。
	// 画面に見えている「リングが猫に近づいている」と同じことなので、ボット・自動操縦が使ってよい
	bool IsTimingWindowOpen(int playerIndex) const;

	// タイミング打ちが使える状態か（2 体で共通）。決まってから、強くなった片道 1 回が終わり、さらに敵を 4 体倒す（ボス戦はボスにリングを 6 回当てる。
	// 練習中は TIMING_COOLDOWN_SEC たつ）までは false。合体中も false
	bool IsTimingReady() const;

	// タイミング打ちで強くなっている片道の、残りの数（0～TIMING_BOOST_TRIPS。0 なら強くなっていない）
	int GetBoostedTripsRemaining() const;

	// ためなおしの、残りの倒す数（0 = たまっている・強くなっている最中）。ボス戦ではボスにリングを当てるとたまる（6 回で満タン）ので、
	// そのときは「倒す数に直した値」になる（切り上げ）
	int GetTimingKillsToCharge() const;

	// 使ったあとの「たまり具合」（0 = ため始めた、1 = たまった。待っていなければ 1）。
	// 見た目の側が、ためる量の数字を写して持たなくて済むように公開している
	float GetTimingCooldownProgress() const;

	// 今走っているリングの片道が、タイミング打ちで強くなっているか
	bool IsRingBoosted() const;

	// --- 張りつめ ---
	// 張りつめの効き具合（0～1）。2 体が TENSION_NEAR_DISTANCE より近ければ 0、TENSION_FAR_DISTANCE より遠ければ 1。
	// 持っていないとき・合体中は 0。見た目の側が、距離の数字を写して持たなくて済むように公開している
	float GetTensionAmount() const;

	// --- はさみ雷 ---
	// 雷が落ちる場所（2 体の真ん中。合体中は猫の場所）と、たまり具合（0～1。1 で、近くに敵が来たらすぐ落ちる）
	Vec2 GetPincerCenter() const;
	float GetPincerCharge() const;
	const std::vector<Enemy>& GetEnemies() const;
	const std::vector<Bullet>& GetBullets() const;
	const std::vector<AoeWarning>& GetAoeWarnings() const;
	const std::vector<GameEvent>& GetEvents() const;

	// --- 合体 ---
	// 落ちているかけらと、今持っている数
	const std::vector<FusionShard>& GetShards() const;
	int GetShardCount() const;

	// かけらが足りていて、今すぐ合体できるか
	bool CanFuse() const;

	// 合体している間は true。この間、2体は同じ場所にいて1体として動き、リングはまわりを回り、攻撃を食らわない
	bool IsFused() const;
	float GetFusionElapsedSec() const;
	float GetFusionRemainingSec() const;

	// ボスの頭脳（今の攻撃・予告・向き）と、ボスの体（HP・位置）。体は、ボス戦でなければ nullptr
	const Boss& GetBoss() const;
	const Enemy* GetBossEnemy() const;
	// ボス戦の最中なら true（広場の戦いを終えた後）
	bool IsBossStage() const;

	// 「ボスが来る」の予告の最中なら true と、ボス戦になるまでの残り秒数（残っている敵が消える間も含む）
	bool IsBossIncoming() const;
	float GetBossIncomingRemainingSec() const;

	// --- 広場の時間切れ ---
	// この秒数たったら、スキルがそろっていなくてもボス戦になる。難しさで違う（やさしい・ふつう 300、むずかしい 150）
	float GetFieldTimeLimitSec() const;

	// 時間切れまでの残り秒数（広場で戦っている間だけ意味がある。ボス戦・練習中は 0）
	float GetFieldRemainingSec() const;

	// 残り時間を画面に出す難しさなら true（むずかしいだけ。ほかの難しさの時間切れは、
	// 進めなくなる人を出さないための保険なので、画面には出さない）
	bool IsFieldTimerShown() const;
	int GetPartyHp() const;
	int GetPartyMaxHp() const;

	// 今のレベル（0～MAX_LEVEL）。レベルが 1 上がるたびに、強化を 1 つ選ぶ
	int GetLevel() const;

	// 今のレベルで、たまっている経験値と、次のレベルまでに要る量（上がりきっていたら 0）
	int GetExp() const;
	int GetExpToNext() const;

	// 落ちている玉（経験値・回復）
	const std::vector<ExpOrb>& GetExpOrbs() const;

	// 玉が消えるまでの残り秒数（ORB_BLINK_SEC を下回ったら、見た目の側で点滅させる）
	static float GetOrbRemainingSec(const ExpOrb& orb);

	// 広場の、敵の出方の段階（1～SpawnDirector::PHASE_COUNT）
	int GetPhase() const;

	// 広場で、波と波の間の息つぎ（新しい敵が出ない 1～2 秒）の最中なら true。見た目の側が「次の波が来る」を見せたいとき用
	bool IsWaveBreather() const;
	int GetScore() const;

	// 今の状態（強化の選択・クリア・ゲームオーバー）になってからの秒数。画面の演出に使う
	float GetStateElapsedSec() const;
	float GetElapsedSec() const;

	// 舞台は円形。動ける範囲の半径（中心は原点、単位は m）。舞台の手すりもこれに合わせて置く。
	// 四角（26 × 15）だったときと、広さがほぼ同じになる半径にしてある（円は、どの向きへ逃げても壁までの距離が同じで、角に追い込まれない）
	static constexpr float ARENA_RADIUS = 11.0f;

	static constexpr int PLAYER_COUNT = 2;
	static constexpr int UPGRADE_CHOICE_COUNT = 3;
	static constexpr int UPGRADE_KIND_COUNT = static_cast<int>(UpgradeKind::Count);

	// 強化の選択画面が出てから、この秒数は操作を受け付けない。
	// 直前まで動かしていたスティックやボタンで、読む前に決まってしまうのを防ぐ
	static constexpr float UPGRADE_ACCEPT_DELAY_SEC = 0.5f;

	// この回数レベルが上がったら、ボス戦へ進む
	static constexpr int MAX_LEVEL = Progression::MAX_LEVEL;

	// --- 経験値の玉 ---
	// 玉の大きさ・消えるまでの秒数・点滅を始める残り秒数
	static constexpr float ORB_RADIUS = 0.22f;
	static constexpr float ORB_LIFE_SEC = 10.0f;
	static constexpr float ORB_BLINK_SEC = 3.0f;

	// 猫からこの距離に入ると、その猫へ吸い寄せられる（m）。吸い寄せる速さ（m/秒）
	// 1.5 → 2.2 m（9 回目。動いていれば自然に拾えるように。玉を拾いに行くのを作業にしない）
	static constexpr float ORB_ATTRACT_RADIUS = 2.2f;
	static constexpr float ORB_ATTRACT_SPEED = 9.0f;

	// 同時に落ちていてよい数。超えたら、いちばん古いものを自動で拾ったことにする
	static constexpr int ORB_MAX_COUNT = 60;

	// 「ボスが来る」の予告の秒数。予告が出た瞬間に、残っている敵は退き、予告円と弾も消える。
	// この間、新しい敵は出ず、落ちている玉は全部近いほうの猫へ吸い寄せられる。
	// 5.0 → 3.5 秒（敵を先に退かせるようにしたので、何も起きない時間が長すぎないように）
	static constexpr float BOSS_INCOMING_SEC = 3.5f;
	static constexpr float PLAYER_RADIUS = 0.50f;
	static constexpr float RING_RADIUS = 0.42f;
	static constexpr float BULLET_RADIUS = 0.22f;

	// はさみ雷が落ちる円の半径（2 体の真ん中から）
	static constexpr float PINCER_RADIUS = 2.4f;	// 1.8 → 2.4（10 回目。必ず取らせたときの自分のダメージの割合が 18% で、「真ん中に誘う型」として弱かった。2.4 で 24%）

	// 猫の弾（合体中の 3 方向の弾）の速さ（m/秒）
	static constexpr float BULLET_SPEED = 11.5f;

	// 敵の弾の速さ（m/秒）。猫の弾とは別にして遅くした（5.5 m 先から着くまで 約 0.69 秒。撃つ前の構えと合わせて、見てからよけられる）
	static constexpr float ENEMY_BULLET_SPEED = 8.0f;

	// その弾の速さ（m/秒）。敵の弾か猫の弾かで変わる
	static float GetBulletSpeed(const Bullet& bullet);

	// 合体に必要なかけらの数・合体していられる秒数・かけらが消えるまでの秒数
	static constexpr int   FUSION_SHARD_COST = 5;
	// 8 → 6 秒（11 回目）。合体は、8 秒 × 2 回（ボス戦の 18% の時間）で、ボスへのダメージの 31.5% を出していた（無敵で、弾は自動で狙う）。
	// 最後の山場でも「2 体ではさんでリングを当てる」を主役にするため、少し短くした。ごほうびの見せ場として残すので、半分にはしていない
	static constexpr float FUSION_SEC = 6.0f;
	static constexpr float SHARD_LIFE_SEC = 14.0f;

	// 攻撃を食らった後、この秒数は次の攻撃を食らわない（重なった攻撃で、一瞬に何度も HP が減るのを防ぐ）。
	// 見た目では、この間ずっと猫が点滅する
	static constexpr float INVINCIBLE_SEC = 0.8f;

private:
	GameState m_state = GameState::Playing;
	bool m_isTutorial = false;

	Difficulty m_difficulty = Difficulty::Normal;

	// true の間は HP が減らない（撮影モードのボス戦用）
	bool m_isInvincible = false;

	// true なら、次の Update で「ボスが現れた」を知らせる。
	// StartBossFight は Update の外から呼ばれるので、その場で知らせても、次の Update の頭で消されてしまうため
	bool m_isBossAppearancePending = false;
	Boss m_boss;
	PlayerState m_players[PLAYER_COUNT];
	std::vector<Enemy> m_enemies;
	std::vector<Bullet> m_bullets;
	std::vector<AoeWarning> m_aoeWarnings;

	// 次に出す敵に付ける番号（1 から順に）
	uint32_t m_nextEnemyId = 1;

	// その敵が出した予告を全部消す（敵が倒れたときに呼ぶ）
	void CancelAoeWarnings(uint32_t ownerId);
	std::vector<GameEvent> m_events;
	Random m_random;

	// 広場で敵を出す係と、その係が「出して」と言った敵（毎フレーム使い回す入れ物）
	SpawnDirector m_spawnDirector;
	std::vector<SpawnOrder> m_spawnOrders;

	// ボス戦の最中なら true
	bool m_isBossFight = false;

	// 「ボスが来る」の予告：始まっていれば true と、残り秒数。予告の時間が終わって、しぼんでいる途中の敵が消えるのを待っている間は m_isDismissingEnemies
	bool m_isBossIncoming = false;
	float m_bossIncomingRemainingSec = 0.0f;
	bool m_isDismissingEnemies = false;

	int m_partyHp = START_MAX_HP;
	int m_partyMaxHp = START_MAX_HP;

	// 経験値とレベル・落ちている玉・まだ選んでいない強化の数（1 回で 2 つ上がったときなど）
	Progression m_progression;
	std::vector<ExpOrb> m_orbs;
	int m_pendingLevelUps = 0;

	// 広場で倒したよろいの敵の数（回復の玉を「何体に 1 回」落とすかを数える）
	int m_tankKillCount = 0;

	// 強化を選んで戦いに戻った直後の、攻撃を食らわない残り時間（選ぶ画面から戻った瞬間に食らうのは理不尽なため）
	float m_graceRemainingSec = 0.0f;
	int m_score = 0;
	float m_ringSpeedMultiplier = 1.0f;

	// 食らった直後の、次を食らわない残り時間
	float m_invincibleRemainingSec = 0.0f;

	// 猫ごとの、食らった直後の「食らわない」残り秒数（上の m_invincibleRemainingSec は、合体が解けた直後など、2 体まとめての分）
	float m_playerInvincibleSec[PLAYER_COUNT] = {};

	// このフレームに食らった分（出来事を 1 つにまとめるため）。減った HP の合計・場所・原因
	int m_frameHurtAmount = 0;
	Vec2 m_frameHurtPosition;
	int m_frameHurtDetail = 0;

	// 猫が動ける四角の、半分の大きさ。ふだんは舞台の円より大きくしてあって、効かない（控室のときだけ狭める）
	float m_playerHalfWidth = ARENA_RADIUS;
	float m_playerHalfDepth = ARENA_RADIUS;

	// --- 合体 ---
	std::vector<FusionShard> m_shards;
	int m_shardCount = 0;
	float m_fusionRemainingSec = 0.0f;
	float m_fusionElapsedSec = 0.0f;

	// 合体している間、リングが猫のまわりのどこにいるか（角度）
	float m_fusionRingAngleRad = 0.0f;

	// 合体が解けたときに、2体を離す向き（合体する直前の、1P から 2P への向き）
	Vec2 m_fusionSplitDirection = Vec2(1.0f, 0.0f);
	bool m_wasFuseDown = false;

	// 強化ごとに、今まで選んだ回数。並び順は UpgradeKind と同じ
	int m_upgradeLevels[UPGRADE_KIND_COUNT] = {};

	// 強化の選択画面に出している3つと、カーソルの位置
	UpgradeKind m_upgradeOffers[UPGRADE_CHOICE_COUNT] = { UpgradeKind::MaxHp, UpgradeKind::RingSpeed, UpgradeKind::RingSize };
	int m_upgradeCursor = 0;

	// 前のフレームのメニュー操作。「押した瞬間」を見分けるために覚えておく
	int m_previousMenuDirection = GameInput::MENU_NONE;
	bool m_wasConfirmDown = false;

	// 次のはさみ雷が落とせるまでの秒数と、猫ごとの「次に衝撃波を出せるまで」の秒数
	float m_lightningRemainingSec = 0.0f;
	float m_shockwaveCooldownSec[PLAYER_COUNT] = {};

	// --- タイミング打ち ---
	// 前のフレームでボタンを押していたか（押した瞬間だけ数える。押しっぱなしは数えない）
	bool m_wasFiring[PLAYER_COUNT] = {};

	// 時間が止まっているフレーム（ヒットストップなど）の間に「押した瞬間」があったか。次に進むフレームで数えて、消す
	bool m_isFirePressQueued[PLAYER_COUNT] = {};
	bool m_isFusePressQueued = false;

	// 外したあとの、成功しない残り秒数（連打で当たらないように）
	float m_timingLockSec[PLAYER_COUNT] = {};

	// リング（1 本目）がその猫に最後に着いてからの秒数
	float m_sinceRingArrivedSec[PLAYER_COUNT] = { NEVER_ARRIVED_SEC, NEVER_ARRIVED_SEC };

	// 着く前に決まったタイミング打ち：次にリングが着いたら、折り返しから強くする
	bool m_isBoostQueued = false;

	// 強くなっている片道の残りの数と、使ったあとの待ちの残り秒数（練習中だけ使う。2 体で共通）
	int m_boostedTripsRemaining = 0;
	float m_timingCooldownSec = 0.0f;

	// 使ったあとの、ためなおしの残り（単位。敵 1 体 = TIMING_CHARGE_PER_KILL、ボスにリング 1 回 = TIMING_CHARGE_PER_BOSS_HIT）。0 なら たまっている
	int m_timingChargeRemaining = 0;

	// 串刺し：今走っているリングの片道で、そのリングが倒した数（リングごと）
	int m_tripKillCount[Enemy::MAX_RING_COUNT] = {};
	void ResetTripKills();

	// ためなおしを進める（ためなおしの最中でなければ何もしない）
	void AddTimingCharge(int amount);

	// リングが 1P からどれだけ進んだ所にいるか（m）と、どちらへ向かっているか
	float m_ringDistanceFromPlayer1 = 0.0f;
	bool m_isRingHeadingToPlayer2 = true;

	float m_stateElapsedSec = 0.0f;
	float m_elapsedSec = 0.0f;

	void UpdatePlaying(const GameInput& input, float deltaSec);
	void UpdatePlayers(const GameInput& input, float deltaSec);

	// 猫の場所を、舞台の円と控室の四角の内側（体の半径ぶん）に収める
	Vec2 ClampPlayerPosition(const Vec2& position) const;

	// 2 体が PLAYER_RADIUS × 2 より近ければ、同じだけ押し戻す（片方が壁ぎわなら、残りを相手に回す）
	void SeparatePlayers();
	void UpdateRing(float deltaSec);
	void UpdateSpawning(float deltaSec);
	void UpdateEnemies(float deltaSec);
	void UpdateRingHits();
	void UpdateEnemyAttacks();
	void UpdateShooting(const GameInput& input, float deltaSec);
	void UpdateBullets(float deltaSec);
	void UpdateAoeWarnings(float deltaSec);
	void UpdateBoss(float deltaSec);
	void UpdateFusion(const GameInput& input, float deltaSec);
	void UpdateShards(float deltaSec);
	void DropShards(const Vec2& center);
	void StartFusion();
	void EndFusion();
	void CollectBossEvents();
	void BeginBossFight();
	Enemy* FindBossEnemy();
	void UpdateAim();
	void UpdateLightning(float deltaSec);
	void UpdateBindingThread();

	// 今、リングが敵に当たったときのダメージ（合体・張りつめ・タイミング打ちで変わる）
	int GetRingDamage() const;

	// リングが猫 playerIndex に着いた（折り返した）
	void OnRingArrived(int playerIndex);

	// タイミング打ち：ボタンを押した瞬間を見て、決まったか・外したかを決める
	void UpdateTimingHits(const GameInput& input, float deltaSec);

	// タイミング打ちの状態（強くなっている片道・待ち・窓の覚え）を、最初に戻す
	void ResetTiming();

	// その場所が、2 体を結ぶ線にはさまれているか（弾を撃つ敵は、はさまれている間は撃てない）。合体中は false
	bool IsPinched(const Vec2& position) const;
	void UpdateUpgradeChoice(const GameInput& input);

	// 広場の進み（レベルが上がったら強化を選ばせる・ボス戦へ進む）と、ボス戦のクリア
	void UpdateFieldProgress(float deltaSec);

	// 「ボスが来る」の予告を始める・予告が終わったら残っている敵を消す
	void StartBossIncoming();
	void DismissEnemies();
	void CheckBossCleared();
	void SpawnEnemy(EnemyKind kind);

	// 決まった場所に敵を 1 体出す（出てきた出来事も出す）
	void SpawnEnemyAtWithEvent(EnemyKind kind, const Vec2& position);

	// 玉を落とす・動かす（吸い寄せる・拾う・消す）・拾ったことにする
	// orbBonus は、串刺しで大きくする経験値の分
	void DropOrbs(const Enemy& enemy, int orbBonus);
	void AddOrb(const Vec2& position, int value, bool isHeal);
	void UpdateOrbs(float deltaSec);
	void CollectOrb(const ExpOrb& orb);
	void RollUpgradeOffers();
	void ApplyUpgrade(UpgradeKind kind);
	void EmitShockwave(int playerIndex);
	// hurtDetail は、食らった原因（HurtDetail）
	// 攻撃を食らわせる。hitMask は、どの猫が食らったか（ビット 0 = 1P、ビット 1 = 2P）。HIT_PARTY なら、舞台ぜんたいへの攻撃（2 体まとめて 1 回ぶん）。
	// 猫ごとに「食らった直後は食らわない」を持つので、1 つの攻撃を 2 体とも食らったら、2 回ぶん減る（持ち主の決めたこと。2 体を固めておくと損になる）
	void DamageParty(int amount, const Vec2& position, int hurtDetail, int hitMask = HIT_PARTY);
	static constexpr int HIT_PARTY = 0;

	// このフレームに食らった分を、1 つの出来事（PlayerHurt。value = 減った HP の合計）にして出す
	void FlushHurtEvent();
	// source は、ダメージの出どころ（DamageSource）。orbBonus は、倒れたときに落とす経験値の玉に足す分（串刺し）
	void OnEnemyDamaged(const Enemy& enemy, GameEventKind hitKind, int damage, int source, int orbBonus = 0);
	void AddEvent(GameEventKind kind, const Vec2& position, float radius = 0.0f, int value = 0, int detail = 0);
	void ChangeState(GameState state);
	const Vec2& FindNearestPlayerPosition(const Vec2& from) const;

	// from にいちばん近い、生きている敵。maxDistance より遠い敵は数えない。いなければ nullptr
	Enemy* FindNearestEnemy(const Vec2& from, float maxDistance);

	// 攻撃を当てられる敵か。倒れかけの敵と、空中にいるボス（まだ落ちてきていない・跳んでいる）には当たらない
	bool IsTargetable(const Enemy& enemy) const;

	static Vec2 ClampInsideArena(const Vec2& position, float margin);
	static bool IsOutsideArena(const Vec2& position);

	// --- プレイヤー ---
	static constexpr int   START_MAX_HP = 10;
	static constexpr float PLAYER_MOVE_SPEED = 5.0f;
	static constexpr float PLAYER_SPAWN_OFFSET_X = 1.7f;

	// ボス戦を始めるときに立たせる場所
	static constexpr float BOSS_START_OFFSET_X = 3.5f;
	static constexpr float BOSS_START_Y = -4.5f;
	static constexpr float FACING_INPUT_THRESHOLD = 0.3f;

	// 2 体の押し戻しで、これより小さい重なりは無いものとみなす（m。浮動小数の誤差でくり返さないため）
	static constexpr float SEPARATION_EPSILON = 0.001f;

	// --- リング ---
	static constexpr int   RING_DAMAGE = 25;
	static constexpr float RING_SPEED = 10.0f;

	// --- 弾 ---
	// ふだんの猫の弾は無くした（自動で狙う弾は、リングと同じくらい強く、核を使わなくても勝ててしまったため）。
	// 猫が撃つのは、合体している間の 3 方向の弾だけ
	static constexpr int   ENEMY_BULLET_DAMAGE = 1;
	static constexpr float BULLET_SPAWN_OFFSET = 0.7f;

	// --- 敵 ---
	// 「はさまれている」とみなす範囲：線に下ろした点が、線の 10～90% の間（猫のすぐそばは数えない）で、線からの距離が 1.5 m 以内
	static constexpr float PINCH_RATIO_MIN = 0.1f;
	static constexpr float PINCH_RATIO_MAX = 0.9f;
	static constexpr float PINCH_DISTANCE = 1.5f;
	static constexpr int   AOE_DAMAGE = 1;
	static constexpr int   SCORE_PER_KILL = 100;

	// 予告の中から、攻撃が出る前に逃げきったときの得点
	static constexpr int   DODGE_SCORE = 50;
	static constexpr int   SCORE_PER_BOSS = 5000;

	// ボスの HP（遊ぶとき）。ボットのふつうの腕前で、ボス戦が 85～95 秒になるように合わせた
	// （19000 では、ふたつ目の輪とタイミング打ちを弱くした後 約 141 秒。仕様の出発点 16000 でも 120 秒ほどになるため、12500 まで下げた）。
	// 3 回目の合わせ直し: 合体中の弾を半分にした（FUSION_BULLET_DAMAGE）ぶん、ボス戦が長くならないよう 12500 → 10700。
	// 9 回目: スキルの数字と敵の数を変えたあと、ボス戦が 約 93 秒になるよう 10700 → 11500。
	// 10 回目: ふたつ目の輪・はさみ雷・タイミング打ちを強くしたあと、ボス戦が 82 秒まで縮んだので、約 91 秒に戻すため 11500 → 12500
	static constexpr int   BOSS_MAX_HP = 12500;
	static constexpr float MELEE_SPAWN_MIN_DISTANCE = 5.0f;
	static constexpr float MELEE_SPAWN_MAX_DISTANCE = 8.0f;
	static constexpr float RANGED_SPAWN_MIN_DISTANCE = 9.0f;
	static constexpr float RANGED_SPAWN_MAX_DISTANCE = 13.0f;
	static constexpr float ENEMY_SPAWN_WALL_MARGIN = 0.9f;

	// --- 強化 ---
	// 最大 HP の強化 1 回で増える量。3 → 2（スキルを 1 つ必ず取る比べで、最大 HP だけが飛び抜けて強かった: ふつう・初心者 86%・むずかしい・ふつう 76%。ほかは 34～57%）
	static constexpr int   UPGRADE_MAX_HP_AMOUNT = 2;
	static constexpr float UPGRADE_RING_SPEED_STEP = 0.25f;
	static constexpr float UPGRADE_RING_SIZE_STEP = 0.35f;

	// --- 合体 ---
	// ボスが1回動けなくなるたびに落とす数。必要な数より1つ多くして、1つ取りこぼしても合体できるようにしてある
	static constexpr int   SHARD_DROP_COUNT = 6;
	static constexpr int   SHARD_MAX_COUNT = FUSION_SHARD_COST * 2;
	static constexpr float SHARD_RADIUS = 0.5f;
	static constexpr float SHARD_DROP_MIN_DISTANCE = 3.2f;
	static constexpr float SHARD_DROP_MAX_DISTANCE = 5.2f;

	// 合体している間は、少し速く動き、リングが猫のまわりを速く回って、当たったときのダメージも大きい
	static constexpr float FUSION_SPEED_SCALE = 1.25f;
	static constexpr float FUSION_RING_ORBIT_RADIUS = 2.6f;
	static constexpr float FUSION_RING_ANGULAR_SPEED = 11.0f;	// ラジアン/秒（1秒に約 1.75 周）
	static constexpr float FUSION_RING_SIZE_SCALE = 1.5f;
	static constexpr int   FUSION_RING_DAMAGE_SCALE = 2;

	// 合体中の弾：3方向へ同時に撃つ。真ん中から左右へ開く角度（ラジアン）。
	// ダメージは 14 → 7（3 回目の合わせ直し）。ボスへのダメージの 29.5% が、無敵のまま自動で狙うこの弾から出ていて、
	// リング（37.5%）と並ぶ稼ぎ手になっていた。最後の山場でも「2 体ではさんでリングを当てる」を主役にするため、半分にした
	static constexpr int   FUSION_BULLET_DAMAGE = 7;
	static constexpr int   FUSION_BULLET_COUNT = 3;
	static constexpr float FUSION_BULLET_SPREAD_RAD = 0.22f;
	static constexpr float FUSION_FIRE_COOLDOWN_SEC = 0.18f;

	// 合体が解けたとき、2体をそれぞれこれだけ離して置く
	static constexpr float FUSION_SPLIT_OFFSET = 1.4f;

	// --- 自動で出る攻撃（強化で手に入る） ---
	// はさみ雷：2 体の真ん中の PINCER_RADIUS の中にいる敵全部へ落ちる。段階が上がると、間隔が短くなる（3.4 → 3.0 → 2.6 秒）。
	// 真ん中の近くに敵がいなければ、ためて待つ（敵が入った瞬間に落ちる）
	// 30 → 45（9 回目。Basic が 1 発で倒れる。「2 体の真ん中に敵を誘う」型の決め手にする）
	static constexpr int   LIGHTNING_DAMAGE = 45;
	static constexpr float LIGHTNING_INTERVAL_SEC = 3.4f;
	static constexpr float LIGHTNING_INTERVAL_STEP_SEC = 0.4f;

	// 衝撃波：リングが猫に届いた瞬間に、その猫のまわりの敵へダメージ。段階が上がると広くなる。
	// ダメージは 15 → 8。ふたつ目の輪とタイミング打ちを弱くした後、広場のリングの割合が 65% 前後に下がり（狙いは 70% 以上）、
	// スキルを 1 つ必ず取る比べで衝撃波のダメージの割合が 22～25% といちばん大きかったため（10 ではリングの割合が 69% だった）
	// 9 回目: 8 → 段階ごとに 15 / 22 / 30（8 では取っても何も変わらなかった。「猫を敵に寄せる」型の決め手にする。3 段目で Basic が 2 回で倒れる）
	static constexpr int   SHOCKWAVE_DAMAGES[3] = { 15, 22, 30 };
	static constexpr float SHOCKWAVE_BASE_RADIUS = 2.4f;
	static constexpr float SHOCKWAVE_RADIUS_STEP = 0.6f;

	// 2体が近いとリングがすぐ往復するので、続けて出すぎないように間を空ける
	static constexpr float SHOCKWAVE_COOLDOWN_SEC = 1.8f;

	// 合体中の弾は、この距離までにいる敵を自動で狙う
	static constexpr float AIM_RANGE = 30.0f;

	// 強化ごとの、選べる回数の上限（並び順は UpgradeKind と同じ）
	// リング拡大の上限は 3 → 2（10 回目。ボスは大きくて必ず当たるので、ボス戦では効かない。3 段まで取ると、ほかを取る枠をふさいで、
	// むずかしい・ふつうで必ず取らせたときのクリア率が 30% まで落ちていた。2 段で 44%）
	static constexpr int UPGRADE_CAPS[UPGRADE_KIND_COUNT] = { 3, 3, 2, 3, 3, 3, 1, 2 };

	// 張りつめ：2 体の距離がこれ以下なら倍率 1、これ以上なら段階ごとの最大の倍率。その間はまっすぐ増える。
	// 前は 9 m で ×1.4 / ×1.8 だったが、離れるとリングの往復が遅くなる分で損になっていた（9 m で ×1.8 より、4 m で無しのほうが速く倒せた）。
	// いちばん効く距離を 7 m に縮め、倍率を上げて、「遠くて重い」組み方が成り立つようにした
	// 3 → 5 m（11 回目）。3 m だと、ボス戦では「ボスに張りつく」のがどのスキルでもいちばん速く、張りつめ（離れる型）でも離れると損だった
	// （リングの往復が遅くなる分に、倍率の伸びが負けていた）。5 m からにして、張りつめを取ったら離れて立つのが得になるようにした
	static constexpr float TENSION_NEAR_DISTANCE = 5.0f;
	static constexpr float TENSION_FAR_DISTANCE = 7.0f;
	static constexpr float TENSION_MAX_SCALES[2] = { 1.5f, 2.0f };

	// 結びの糸：2 体を結ぶ線が敵を横切ったら、1 回切る。段階ごとのダメージと、同じ敵を続けて切れない秒数。
	// ダメージは仕様の出発点 40 / 60 / 80 だと、糸を必ず取るボットで広場のダメージの 25～28% になった（狙いは 8～15%）。
	// 20 / 30 / 40 で 14～16%（狙いの上の端）だったので、もう少し下げた
	static constexpr int   THREAD_DAMAGES[3] = { 15, 22, 30 };
	static constexpr float THREAD_COOLDOWN_SEC = 1.0f;

	// ふたつ目の輪：持っている間の、リング 1 本ずつのダメージ（2 本で 30 = ふだんの 約 1.2 倍。当たる回数は倍）。
	// 25 のままだと、取るだけで全体が 約 1.7 倍になり、取らない理由が無かった。
	// 選択肢に出すのは、このレベル（を選ぶとき）から（序盤から強い形が決まってしまわないように）
	// 15 → 20（10 回目。15 だと、タイミング打ち（×2）でも張りつめ（×2）でも Basic（45）が 1 回で倒れず、ほかのスキルと噛み合わなかった。20 なら ×2 = 40 で、まだ 2 回かかるが、
	// 取ったときの手数がはっきり増える。必ず取らせても、取らないときと数字がほぼ同じだった）
	static constexpr int   SECOND_RING_DAMAGE = 20;
	static constexpr int   SECOND_RING_MIN_LEVEL = 4;

	// --- 進行 ---
	// 処理落ちで時間が大きく飛んでも、物が壁や敵をすり抜けないようにする上限
	static constexpr float MAX_STEP_SEC = 1.0f / 20.0f;

	// クリア・ゲームオーバーの直後は、世界をゆっくり動かして余韻を見せる
	static constexpr float END_SLOW_TIME_SCALE = 0.25f;
	static constexpr float RETRY_ACCEPT_DELAY_SEC = 1.5f;

	// 強化を選んで戦いに戻った直後の、攻撃を食らわない秒数
	static constexpr float UPGRADE_GRACE_SEC = 1.0f;

	// --- タイミング打ち ---
	// リングが猫に着く TIMING_BEFORE_SEC 前から、着いた TIMING_AFTER_SEC 後までに押せば成功。
	// 成功すると、次の TIMING_BOOST_TRIPS 回の片道だけ、リングのダメージ × TIMING_DAMAGE_SCALE・大きさ × TIMING_SIZE_SCALE。
	// 強い 1 往復が終わったら、TIMING_COOLDOWN_SEC の間は 2 体とも使えない。使える状態で窓の外を押すと、その猫は TIMING_LOCK_SEC の間は成功しない。
	// 前は「決まれば次の片道 ×1.6・外しても罰 0.3 秒だけ」で、押さない理由が無く、上手なボットが 1 秒に 1.8 回押す作業になっていた。
	// 回数を絞って 1 回を重くし、「線の上に敵が並んだ時に打つ」という考えどころにした
	static constexpr float TIMING_BEFORE_SEC = 0.12f;
	static constexpr float TIMING_AFTER_SEC = 0.06f;
	static constexpr float TIMING_DAMAGE_SCALE = 2.0f;	// 1.8 → 2.0（10 回目。下の TIMING_BOOST_TRIPS と組）
	static constexpr float TIMING_SIZE_SCALE = 1.4f;
	// 2 → 1（10 回目。強くなるのを 1 往復から片道 1 回だけにした。Basic は、もともと 1 往復（2 回）で倒れるので、1 往復ぶん強くしても倒れる速さが変わらず、
	// 「たまったらすぐ押す」のと「敵が並ぶまで待つ」のとで結果が同じだった = 作業。片道 1 回・2 倍なら、並んだ敵をその 1 回で倒しきれるかどうかで差が付く）
	static constexpr int   TIMING_BOOST_TRIPS = 1;
	static constexpr float TIMING_COOLDOWN_SEC = 2.0f;	// 練習中だけ

	// 9 回目：使ったあとの待ちを、2 秒の時間から「敵を 4 体倒す」に変えた（窓が来るたびに押すのが最善 = 作業、だったため。
	// 倒してためて、「敵が並んだ今」に使う切り札にする）。ボス戦は倒す敵がいないので、ボスにリングを 6 回当ててもたまる
	static constexpr int   TIMING_CHARGE_FULL = 12;
	static constexpr int   TIMING_CHARGE_PER_KILL = 3;		// 12 / 3 = 4 体
	static constexpr int   TIMING_CHARGE_PER_BOSS_HIT = 2;	// 12 / 2 = 6 回

	// --- 串刺し ---
	// リングの 1 回の片道で、この数以上倒したら串刺し（出来事 MultiKill を出す）。経験値の玉に足す分の上限
	static constexpr int   MULTI_KILL_MIN_COUNT = 2;
	static constexpr int   MULTI_KILL_ORB_BONUS_MAX = 3;
	static constexpr float TIMING_LOCK_SEC = 0.3f;
	static constexpr float NEVER_ARRIVED_SEC = 1000.0f;

	// --- 経験値の玉 ---
	// 敵の種類ごとの経験値（Basic・Tank・Ranged・Turret の順）
	static constexpr int ORB_EXP_BASIC = 1;
	static constexpr int ORB_EXP_TANK = 3;
	static constexpr int ORB_EXP_RANGED = 1;
	static constexpr int ORB_EXP_TURRET = 2;

	// 回復の玉で戻る HP。経験値の玉と重ならないよう、少し離して落とす（m）
	static constexpr int   HEAL_ORB_AMOUNT = 1;
	static constexpr float HEAL_ORB_OFFSET = 0.6f;
};
