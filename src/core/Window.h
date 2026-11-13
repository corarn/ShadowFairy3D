#pragma once
#include <cstdint>
#include <Windows.h>

class GamepadInput;

// ゲームを映すウィンドウ。撮影モードでは作らない。
class Window
{
public:
	// width / height は、枠を除いた中身（絵を映す部分）の大きさ。isVisible が false なら、作るだけで画面には出さない
	bool Create(const wchar_t* title, uint32_t width, uint32_t height, bool isVisible);

	// たまっている操作（閉じる・キー入力など）を処理する。閉じられたら false
	bool PumpMessages();

	// コントローラーのデータが届いたら、ここで渡した相手に知らせる（持ち主は App。ここは借りるだけ）
	void SetGamepad(GamepadInput* gamepad);

	// ウィンドウを閉じる（次の PumpMessages が false を返して、アプリが終わる）
	void Close();

	HWND GetHandle() const;

private:
	HWND m_handle = nullptr;
	GamepadInput* m_gamepad = nullptr;

	static LRESULT CALLBACK HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
};
