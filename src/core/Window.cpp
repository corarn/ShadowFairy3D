#include "core/Window.h"

namespace
{
	const wchar_t* WINDOW_CLASS_NAME = L"ShadowFairy3DWindow";
}

bool Window::Create(const wchar_t* title, uint32_t width, uint32_t height, bool isVisible)
{
	const HINSTANCE instance = GetModuleHandleW(nullptr);

	WNDCLASSEXW windowClass{};
	windowClass.cbSize = sizeof(windowClass);
	windowClass.lpfnWndProc = HandleMessage;
	windowClass.hInstance = instance;
	windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	windowClass.lpszClassName = WINDOW_CLASS_NAME;
	if (RegisterClassExW(&windowClass) == 0)
	{
		return false;
	}

	// 大きさを変えられないウィンドウにする（描く大きさを固定にして、作りを簡単にするため）
	const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

	// 指定されたのは中身の大きさなので、枠の分を足したウィンドウ全体の大きさに直す
	RECT rect = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
	AdjustWindowRect(&rect, style, FALSE);

	m_handle = CreateWindowExW(0, WINDOW_CLASS_NAME, title, style, CW_USEDEFAULT, CW_USEDEFAULT,
		rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
	if (m_handle == nullptr)
	{
		return false;
	}
	if (isVisible)
	{
		ShowWindow(m_handle, SW_SHOW);
	}
	return true;
}

bool Window::PumpMessages()
{
	MSG message{};
	while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
	{
		if (message.message == WM_QUIT)
		{
			return false;
		}
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}
	return true;
}

void Window::Close()
{
	if (m_handle != nullptr)
	{
		DestroyWindow(m_handle);
		m_handle = nullptr;
	}
}

HWND Window::GetHandle() const
{
	return m_handle;
}

LRESULT CALLBACK Window::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_DESTROY)
	{
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(window, message, wParam, lParam);
}
