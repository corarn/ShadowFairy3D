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
	AoeStarted,
	AoeExploded,
	StageCleared,
	UpgradeCursorMoved,
	UpgradeChosen,
	LightningStruck,
	ShockwaveBurst,
	GameOver,
	GameCleared,
	EnemySpawned,		// 敵が出てきた（value に、敵の種類の番号が入る）
	Dodged,				// 予告の中にいたのに、攻撃が出る前に外へ逃げきった（value に、入った得点）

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

struct GameEvent
{
	GameEventKind kind;
	Vec2 position;

	// 広がりのある出来事（爆発・衝撃波）の半径。それ以外は 0
	float radius = 0.0f;

	// 出来事ごとに意味の変わる数。命中＝与えたダメージ、倒した＝入った得点、食らった＝受けたダメージ、出現＝敵の種類。それ以外は 0
	int value = 0;
};
