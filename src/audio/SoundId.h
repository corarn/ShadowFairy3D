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
	Lightning,		// 強化の雷が落ちた。鋭い「バリッ」と、後に残る低いとどろき
	Shockwave,		// 強化の衝撃波が出た。低い「ドン」と、広がっていく風の音
	CursorMoved,	// 強化の選択でカーソルを動かした。ごく短い「コッ」
	BossWindup,		// ボスが予備動作を始めた。低くうなりながら上がっていく音
	BossSlam,		// ボスの重い攻撃・着地。地面に響く「ズシン」
	BossRoar,		// ボスがほえた。高さがゆれる長い声
	BossBreak,		// ため咆哮を止めた。ガラスが割れるような音と、明るい和音
	GimmickCleared,	// ギミックをこなした。短い2音の「ピロン」
	ShardCollected,	// 「合体のかけら」を拾った。高くて短い「チリン」
	FusionReady,	// かけらがそろった。上がっていく3音
	FusionStarted,	// 合体した。下から駆け上がる音と、明るい和音
	FusionEnded,	// 合体が解けた。下がっていく2音
	Dodged,			// 攻撃を、中から逃げきってよけた。風を切る音と、小さなきらめき
	// 経験値の玉を拾った。小さく短い「ポロン」。続けて拾うほど 1 段ずつ高くする（この型の定番）。
	// 何段目を鳴らすかは鳴らす側（App）が決める：1 つ目は OrbCollected、続けて拾ったら Step1 → Step2 → Step3（Step3 で止める）
	OrbCollected,
	OrbCollectedStep1,
	OrbCollectedStep2,
	OrbCollectedStep3,
	LevelUp,		// レベルが上がった。きらめきながら駆け上がる 5 音（ステージクリアの音より高く・速く）
	TimingHit,		// タイミング打ちが決まった。金属の澄んだ「キィン」に、短く上がる音を重ねる
	KillHeavy,		// よろいの敵・固定砲台を倒した。低く重い「ドゥン」に、よろいが割れる高い音を重ねる
	// リングの 1 回の片道で 2・3・4・5 体以上倒した。澄んだ金属の「キン」で、数が増えるほど 1 段ずつ高く・明るく・少し長くなる。
	// 高さは同じ和音（レ・ファ・ラ）の音だけを使うので、続けて鳴って前の音と重なっても濁らない。何段目を鳴らすかは App が決める
	MultiKill2,
	MultiKill3,
	MultiKill4,
	MultiKill5,
	TurretFire,		// 固定砲台が砲弾を撃った。筒から玉が飛び出す低い「ポン」と、短い風切り。敵の攻撃なので明るくしない

	Count,			// 音の種類の数。配列の大きさを決めるための印で、鳴らす音ではない
};
