#pragma once
#include "game/GameInput.h"

// キーボードの今の状態から、1フレームぶんの操作を作る。
//   1P：W A S D で移動、左 Shift で弾
//   2P：矢印キーで移動、右 Shift で弾
//   1 / 2 / 3：強化を選ぶ　　R か Enter：もう一度
class KeyboardInput
{
public:
	KeyboardInput() = delete;

	static GameInput Read();

private:
	static bool IsKeyDown(int virtualKey);
};
