#pragma once
#include "game/GameInput.h"

// 画面の切り替えに使うキーが、今押されているか。
// 「押した瞬間」だけ反応させたいので、前のフレームと比べるのは使う側（App）で行う
struct MenuInput
{
	bool isConfirmDown = false;		// Enter か Space
	bool isTutorialDown = false;	// T
	bool isBackDown = false;		// Esc（コントローラーでは OPTIONS）

	// 左右（-1 = 左、1 = 右、0 = 押していない）。タイトルで難しさを選ぶのに使う
	int direction = 0;

	// キーボードの Esc だけ。タイトルでゲームを終わらせるのに使う。
	// コントローラーの OPTIONS では終わらせない（タイトルへ戻ろうとして2回押したら、ゲームごと閉じてしまうのを防ぐ）
	bool isQuitDown = false;
};

// キーボードの今の状態から、1フレームぶんの操作を作る。
//   1P：W A S D で移動、左 Shift で弾
//   2P：矢印キーで移動、右 Shift で弾
//   1 / 2 / 3：強化を選ぶ　　R か Enter：もう一度
class KeyboardInput
{
public:
	KeyboardInput() = delete;

	static GameInput Read();
	static MenuInput ReadMenu();

private:
	static bool IsKeyDown(int virtualKey);
};
