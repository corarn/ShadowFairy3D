#pragma once

// 鳴らせる効果音の一覧。Game が返す出来事（GameEventKind）と同じ名前にしてある。
// どんな波形にするかは SoundSynth、実際に鳴らすのは AudioPlayer が受け持つ。
enum class SoundId
{
	RingHit,		// リングが敵に当たった。澄んだ金属の「キン」
	BulletHit,		// 弾が敵に当たった。短い「パッ」
	EnemyKilled,	// スライムがはじけた。「ポン」と、後に続く泡
	PlayerHurt,		// プレイヤーがダメージを受けた。低い衝撃
	PlayerShot,		// プレイヤーが魔法弾を撃った。何度も鳴るので、やわらかく短く
	EnemyShot,		// 敵が弾を撃った。プレイヤーの弾より低く、にごった音
	AoeStarted,		// 地面に予告円が出た。上がっていく警告音
	AoeExploded,	// 予告円が爆発した
	StageCleared,	// ステージの敵を全部倒した。上がっていく短いアルペジオ（和音を1音ずつ順に鳴らすこと）
	UpgradeChosen,	// 強化を選んだ。チャイム
	GameOver,		// ゲームオーバー。下がっていく暗い音
	GameCleared,	// 全ステージクリア。短いファンファーレ

	Count,			// 音の種類の数。配列の大きさを決めるための印で、鳴らす音ではない
};
