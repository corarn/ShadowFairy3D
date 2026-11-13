#include "core/KeyboardInput.h"
#include <Windows.h>

GameInput KeyboardInput::Read()
{
	GameInput input;

	// 奥（画面の上）が +y
	PlayerInput& player1 = input.players[0];
	if (IsKeyDown('W')) { player1.move.y += 1.0f; }
	if (IsKeyDown('S')) { player1.move.y -= 1.0f; }
	if (IsKeyDown('A')) { player1.move.x -= 1.0f; }
	if (IsKeyDown('D')) { player1.move.x += 1.0f; }
	player1.isFiring = IsKeyDown(VK_LSHIFT);

	PlayerInput& player2 = input.players[1];
	if (IsKeyDown(VK_UP)) { player2.move.y += 1.0f; }
	if (IsKeyDown(VK_DOWN)) { player2.move.y -= 1.0f; }
	if (IsKeyDown(VK_LEFT)) { player2.move.x -= 1.0f; }
	if (IsKeyDown(VK_RIGHT)) { player2.move.x += 1.0f; }
	player2.isFiring = IsKeyDown(VK_RSHIFT);

	const int choiceKeys[] = { '1', '2', '3' };
	for (int i = 0; i < static_cast<int>(sizeof(choiceKeys) / sizeof(choiceKeys[0])); i++)
	{
		if (IsKeyDown(choiceKeys[i]))
		{
			input.upgradeChoice = i;
		}
	}
	input.isRetryPressed = IsKeyDown('R') || IsKeyDown(VK_RETURN);
	return input;
}

MenuInput KeyboardInput::ReadMenu()
{
	MenuInput input;
	input.isConfirmDown = IsKeyDown(VK_RETURN) || IsKeyDown(VK_SPACE);
	input.isTutorialDown = IsKeyDown('T');
	input.isBackDown = IsKeyDown(VK_ESCAPE);
	input.isQuitDown = IsKeyDown(VK_ESCAPE);
	return input;
}

bool KeyboardInput::IsKeyDown(int virtualKey)
{
	// いちばん上のビットが立っていれば、今押されている
	return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}
