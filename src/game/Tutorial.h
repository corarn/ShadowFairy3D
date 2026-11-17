#pragma once
#include "game/Game.h"
#include "game/Vec2.h"

// チュートリアルの手順。上から順に進む
enum class TutorialStep
{
	MovePlayer1,	// 1P だけを動かしてみる
	MovePlayer2,	// 2P だけを動かしてみる
	RingHit,		// 動かない敵をはさんで、リングを当てる
	DodgeAoe,		// 予告円を避けながら倒す
	TimingHit,		// リングが猫に着く瞬間にボタンを押す（タイミング打ち）を 2 回決める
	CollectOrbs,	// 倒した敵が落とす玉を、猫を近づけて拾う
	Finished,		// 全部終わった。本番へ進むのを待つ
};

// チュートリアルの進行役。「1つのことだけを、できるまで練習する」を6つ順番に並べる。
// いきなり全部を同時にやると難しいので、移動 → リング → 避ける → タイミング打ち → 玉を拾う と、1つずつ足していく。
// 敵を出す・手順を進めるといった決まりだけを持ち、説明の文や見た目は知らない（文は GameHud が出す）。
class Tutorial
{
public:
	// game を練習用の状態にして、最初の手順から始める
	void Start(Game& game);

	// game を1回進めた後に呼ぶ。今の手順ができたかを調べ、できていたら次へ進める
	void Update(Game& game, float deltaSec);

	TutorialStep GetStep() const;

	// 今の手順がどこまで進んだか（0～1）。移動なら進んだ距離、敵なら減らした HP の割合
	float GetProgress() const;

	// 手順をやり終えた直後の「できた！」を出している間だけ true
	bool IsShowingCleared() const;
	bool IsFinished() const;

	// 練習する手順の数（Finished は数えない）
	static constexpr int STEP_COUNT = 6;

private:
	TutorialStep m_step = TutorialStep::MovePlayer1;
	float m_progress = 0.0f;

	// 移動の手順で、動いた距離を数えるためのもの
	float m_movedDistance = 0.0f;
	Vec2 m_lastPosition;

	// 「できた！」を見せる残り時間。0 になったら次の手順へ進む
	float m_clearedRemainingSec = 0.0f;

	// 玉を拾う手順で、拾った数
	int m_collectedOrbCount = 0;

	// タイミング打ちの手順で、決めた回数
	int m_timingHitCount = 0;

	void BeginStep(Game& game);
	bool UpdateTimingStep(const Game& game);
	bool UpdateMoveStep(const Game& game, int playerIndex);
	bool UpdateEnemyStep(const Game& game);
	bool UpdateCollectStep(Game& game);

	// 玉を拾う手順で、玉を置き直す（拾い終える前に消えてしまったとき）
	void PlaceTutorialOrbs(Game& game, int count) const;

	// 移動の手順で、これだけ動いたら「できた」とする（m）
	static constexpr float REQUIRED_MOVE_DISTANCE = 6.0f;

	// 玉を拾う手順で、これだけ拾ったら「できた」とする（最初に置く玉 + 練習台を倒して落ちる玉）
	static constexpr int REQUIRED_ORB_COUNT = 3;

	// タイミング打ちの手順で、これだけ決めたら「できた」とする
	static constexpr int REQUIRED_TIMING_HIT_COUNT = 2;
	static constexpr float CLEARED_SHOW_SEC = 1.3f;
};
