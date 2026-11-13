#pragma once
#include "game/Vec2.h"

// 1体ぶんの操作
struct PlayerInput
{
	// 動きたい向き。x は右、y は奥。長さは 1 でなくてよい
	Vec2 move;
	bool isFiring = false;
};

// 1フレームぶんの操作。キーボードから作る場合（Keyboard）と、自動操縦から作る場合（DemoPilot）がある。
// ゲームのルールはこれだけを見るので、誰が操作しているかを知らなくて済む。
struct GameInput
{
	static constexpr int NO_CHOICE = -1;

	PlayerInput players[2];

	// 強化の選択肢の番号（0～2）。選んでいなければ NO_CHOICE
	int upgradeChoice = NO_CHOICE;
	bool isRetryPressed = false;
};
