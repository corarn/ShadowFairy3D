#pragma once
#include "game/Vec2.h"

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
	AoeStarted,			// 予告円が出た（radius に半径、value が 1 なら離れた所から飛んで来る攻撃 = 置き物の敵の砲弾、detail に出した敵の番号）
	AoeExploded,
	AoeCancelled,		// 予告を出した敵が倒れたので、予告が攻撃にならずに消えた（radius に予告の半径、value が 1 なら砲弾、detail に出した敵の番号）
	MultiKill,			// リングの 1 回の片道で、2 体以上倒した（value に、その片道で倒した数。2 体目から、倒すたびに出る）
	StageCleared,
	UpgradeCursorMoved,
	UpgradeChosen,
	LightningStruck,
	ShockwaveBurst,
	GameOver,
	GameCleared,
	EnemySpawned,		// 敵が出てきた（value に、敵の種類の番号が入る）
	Dodged,				// 予告の中にいたのに、攻撃が出る前に外へ逃げきった（value に、入った得点）

	// --- 広場（経験値の玉とレベル） ---
	OrbDropped,			// 倒した敵が玉を落とした（value に経験値。detail が 1 なら回復の玉）
	OrbCollected,		// 玉を拾った（value に経験値。detail が 1 なら回復の玉）
	OrbExpired,			// 玉を拾わないうちに消えた（value に経験値。detail が 1 なら回復の玉）
	LevelUp,			// レベルが上がった（value に、新しいレベル）。この後、強化を選ぶ画面になる
	BossIncoming,		// ボスが来る予告が始まった（残っている敵はこの瞬間に退く。この後 Game::BOSS_INCOMING_SEC 秒で、ボス戦になる）
	TimingHit,			// タイミング打ちが決まった（リングが猫に着く瞬間に、その猫のボタンを押した）。value に猫の番号。次の片道のリングが強くなる

	// --- 合体 ---
	ShardsDropped,		// ボスが動けなくなって、「合体のかけら」をばらまいた
	ShardCollected,		// かけらを1つ拾った（value に、今持っている数が入る）
	FusionReady,		// かけらが必要な数そろって、合体できるようになった
	FusionStarted,		// 合体した
	FusionEnded,		// 合体が解けて、2体に戻った

	// --- ボス戦 ---
	BossAppeared,		// ボス戦が始まった（空から落ちてくる所）
	BossLanded,			// 地面に着地した・とびかかりで着地した
	BossRoared,			// ほえた（登場の直後・ため咆哮の始まり）
	BossCastStarted,	// 攻撃の予備動作を始めた
	BossStruck,			// 攻撃が出た（予告が埋まった瞬間）
	BossGimmickCleared,	// ギミックを正しくこなした（集合・散開・色あわせ）
	BossBroken,			// ため咆哮を、リングを当てて止めた
	BossDefeated,		// ボスを倒した
};

// 猫がダメージを受けた原因。PlayerHurt の出来事の detail に、この数が入る。
// ボスの攻撃のときは、BOSS_ATTACK_BASE に BossAttack の番号を足した数が入る（どの攻撃で食らったかまで分かるように）
struct HurtDetail
{
	static constexpr int ENEMY_BULLET = 0;
	static constexpr int ENEMY_AOE = 1;
	static constexpr int BOSS_ATTACK_BASE = 100;
};

// 敵に与えたダメージの出どころ。命中の出来事（RingHit・BulletHit・LightningStruck）の detail に、この数が入る。
// ボットの通しプレイで「ダメージのうち、何割がリング（2 体ではさむ攻撃）からか」を数えるのに使う
struct DamageSource
{
	static constexpr int RING = 0;			// 2 体の間を往復するリング
	static constexpr int PLAYER_BULLET = 1;	// ふだんの猫の弾
	static constexpr int SHOCKWAVE = 2;		// 衝撃波（強化）
	static constexpr int LIGHTNING = 3;		// 雷（強化）
	static constexpr int FUSION_RING = 4;	// 合体中に、猫のまわりを回るリング
	static constexpr int FUSION_BULLET = 5;	// 合体中の 3 方向の弾
	static constexpr int THREAD = 6;		// 結びの糸（2 体を結ぶ線が敵を横切った瞬間に、切りつける）
	static constexpr int COUNT = 7;
};

struct GameEvent
{
	GameEventKind kind;
	Vec2 position;

	// 広がりのある出来事（爆発・衝撃波）の半径。それ以外は 0
	float radius = 0.0f;

	// 出来事ごとに意味の変わる数。命中＝与えたダメージ、倒した＝入った得点、食らった＝受けたダメージ、出現＝敵の種類。それ以外は 0
	int value = 0;

	// もう1つの数。食らった＝原因（HurtDetail）。それ以外は 0。
	// 遊びの記録を取る道具（ボットでの通しプレイ）が、「何で食らったか」を数えるのに使う
	int detail = 0;
};
