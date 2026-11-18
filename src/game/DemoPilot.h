#pragma once
#include "game/Game.h"
#include "game/GameInput.h"

// 人の代わりに2体を動かす自動操縦。撮影モードと計測モードで、戦っている場面を作るために使う。
// いちばん近い敵をはさむ位置へ2体を動かして、往復するリングが敵を通るようにする。
class DemoPilot
{
public:
	GameInput Update(const Game& game) const;

private:
	// 敵から、2体それぞれをどれだけ離して立たせるか
	static constexpr float FLANK_DISTANCE = 3.2f;

	// はさむ向きを回す速さ（ラジアン/秒）。同じ場所に立ち続けると、予告円を避けられないため
	static constexpr float ORBIT_SPEED = 0.55f;
	static constexpr float ARRIVE_DISTANCE = 0.15f;

	// 白猫が拾いに行く、経験値の玉までの距離の上限（m）
	static constexpr float ORB_SEEK_DISTANCE = 4.0f;

	// 2 体の体がふれる距離に足す余白（m）。黒猫の行き先がこれより近い玉は、白猫が取りに行かない
	static constexpr float CAT_GAP_MARGIN = 0.3f;

	// 強化の選択で、ボタンを「押す → 離す」1回ぶんにかける秒数
	static constexpr float PRESS_CYCLE_SEC = 0.2f;
};
