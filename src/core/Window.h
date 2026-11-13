#pragma once
#include <cstdint>
#include <Windows.h>

// ゲームを映すウィンドウ。撮影モードでは作らない。
class Window
{
public:
	// width / height は、枠を除いた中身（絵を映す部分）の大きさ
	bool Create(const wchar_t* title, uint32_t width, uint32_t height);

	// たまっている操作（閉じる・キー入力など）を処理する。閉じられたら false
	bool PumpMessages();

	HWND GetHandle() const;

private:
	HWND m_handle = nullptr;

	static LRESULT CALLBACK HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
};
