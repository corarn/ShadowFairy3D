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
	static constexpr int MENU_LEFT = -1;
	static constexpr int MENU_NONE = 0;
	static constexpr int MENU_RIGHT = 1;

	PlayerInput players[2];

	// 強化の選択で、カーソルを動かしたい向き（MENU_LEFT / MENU_NONE / MENU_RIGHT）。
	// 「押している間ずっと」その値が入る。1回押すごとに1つ動かす処理は Game がやる
	int menuDirection = MENU_NONE;

	// 決定（Enter・Space・×）を押している間 true
	bool isConfirmDown = false;

	// 合体のボタン（Space・△）を押している間 true。1回押すごとに1回だけ効かせる処理は Game がやる
	bool isFuseDown = false;
	bool isRetryPressed = false;
};
