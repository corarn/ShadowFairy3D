#include "core/GamepadInput.h"
#include <cmath>
#include <cstring>
#include <vector>
#include "core/FrameTimer.h"

namespace
{
	// 「どんな機器のデータが欲しいか」を表す番号（USB の規格で決まっている）
	constexpr USHORT USAGE_PAGE_GENERIC_DESKTOP = 0x01;
	constexpr USHORT USAGE_JOYSTICK = 0x04;
	constexpr USHORT USAGE_GAMEPAD = 0x05;

	// ボタンのデータの、どのビットがどのボタンか
	constexpr uint8_t BUTTON_SQUARE = 0x10;
	constexpr uint8_t BUTTON_CROSS = 0x20;
	constexpr uint8_t BUTTON_CIRCLE = 0x40;
	constexpr uint8_t BUTTON_TRIANGLE = 0x80;
	constexpr uint8_t BUTTON_L1 = 0x01;
	constexpr uint8_t BUTTON_R1 = 0x02;
	constexpr uint8_t BUTTON_L2 = 0x04;
	constexpr uint8_t BUTTON_R2 = 0x08;
	constexpr uint8_t BUTTON_OPTIONS = 0x20;

	// 十字キーの向きの番号（時計回り）。右を含むのは 1～3、左を含むのは 5～7
	constexpr uint8_t DPAD_MASK = 0x0F;
	constexpr uint8_t DPAD_UP_RIGHT = 1;
	constexpr uint8_t DPAD_DOWN_RIGHT = 3;
	constexpr uint8_t DPAD_DOWN_LEFT = 5;
	constexpr uint8_t DPAD_UP_LEFT = 7;
}

bool GamepadInput::Register(HWND window)
{
	// RIDEV_INPUTSINK：ウィンドウが手前に無くてもデータを受け取る。
	// 受け取ったうえで「使うかどうか」は App が決める（他のウィンドウを触っている間は使わない）
	RAWINPUTDEVICE devices[2] = {};
	devices[0].usUsagePage = USAGE_PAGE_GENERIC_DESKTOP;
	devices[0].usUsage = USAGE_GAMEPAD;
	devices[0].dwFlags = RIDEV_INPUTSINK;
	devices[0].hwndTarget = window;
	devices[1] = devices[0];
	devices[1].usUsage = USAGE_JOYSTICK;
	return RegisterRawInputDevices(devices, 2, sizeof(RAWINPUTDEVICE)) != FALSE;
}

void GamepadInput::HandleRawInput(HRAWINPUT rawInput)
{
	// まず必要な大きさを聞いてから、その大きさの入れ物に受け取る（Windows の決まった手順）
	UINT size = 0;
	GetRawInputData(rawInput, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER));
	if (size == 0)
	{
		return;
	}
	std::vector<uint8_t> buffer(size);
	if (GetRawInputData(rawInput, RID_INPUT, buffer.data(), &size, sizeof(RAWINPUTHEADER)) != size)
	{
		return;
	}

	const RAWINPUT* input = reinterpret_cast<const RAWINPUT*>(buffer.data());
	if (input->header.dwType != RIM_TYPEHID || !IsDualSense(input->header.hDevice))
	{
		return;
	}

	// 1回に何個かまとめて届くことがある。いちばん新しい（最後の）1個だけ読めばよい
	const RAWHID& hid = input->data.hid;
	if (hid.dwCount == 0 || hid.dwSizeHid == 0)
	{
		return;
	}
	const uint8_t* latest = hid.bRawData + static_cast<size_t>(hid.dwSizeHid) * (hid.dwCount - 1);
	ParseReport(latest, hid.dwSizeHid);
}

bool GamepadInput::IsConnected() const
{
	return m_lastReportUs != 0 && FrameTimer::GetNowUs() - m_lastReportUs < DISCONNECT_TIMEOUT_US;
}

const GamepadState& GamepadInput::GetState() const
{
	return m_state;
}

void GamepadInput::AddTo(GameInput& input) const
{
	if (!IsConnected())
	{
		return;
	}

	// 1人で2体を動かすので、左手のスティックが 1P、右手のスティックが 2P
	input.players[0].move += m_state.leftStick;
	input.players[1].move += m_state.rightStick;
	input.players[0].isFiring = input.players[0].isFiring || m_state.isL1Down || m_state.isL2Down;
	input.players[1].isFiring = input.players[1].isFiring || m_state.isR1Down || m_state.isR2Down;

	// 強化の選択：十字キーかスティック（左右どちらでも）を横に倒して選び、× で決める。
	// スティックは、しっかり倒したときだけ反応させる（少し触れただけでカーソルが動かないように）
	const float stickX = (std::fabs(m_state.leftStick.x) >= std::fabs(m_state.rightStick.x)) ? m_state.leftStick.x : m_state.rightStick.x;
	if (m_state.isDpadLeftDown || stickX <= -MENU_STICK_THRESHOLD) { input.menuDirection = GameInput::MENU_LEFT; }
	if (m_state.isDpadRightDown || stickX >= MENU_STICK_THRESHOLD) { input.menuDirection = GameInput::MENU_RIGHT; }
	input.isConfirmDown = input.isConfirmDown || m_state.isCrossDown;
	input.isFuseDown = input.isFuseDown || m_state.isTriangleDown;
	input.isRetryPressed = input.isRetryPressed || m_state.isCrossDown;
}

void GamepadInput::AddTo(MenuInput& menu) const
{
	if (!IsConnected())
	{
		return;
	}
	menu.isConfirmDown = menu.isConfirmDown || m_state.isCrossDown;
	menu.isTutorialDown = menu.isTutorialDown || m_state.isTriangleDown;
	menu.isBackDown = menu.isBackDown || m_state.isOptionsDown;

	const float stickX = (std::fabs(m_state.leftStick.x) >= std::fabs(m_state.rightStick.x)) ? m_state.leftStick.x : m_state.rightStick.x;
	if (m_state.isDpadLeftDown || stickX <= -MENU_STICK_THRESHOLD) { menu.direction = -1; }
	if (m_state.isDpadRightDown || stickX >= MENU_STICK_THRESHOLD) { menu.direction = 1; }
}

uint32_t GamepadInput::GetLastReportId() const
{
	return m_lastReportId;
}

uint32_t GamepadInput::GetLastReportSize() const
{
	return m_lastReportSize;
}

const uint8_t* GamepadInput::GetLastReportBytes() const
{
	return m_lastReportBytes;
}

bool GamepadInput::IsDualSense(HANDLE device)
{
	if (device == m_knownDevice)
	{
		return m_isKnownDeviceDualSense;
	}

	// 機器のメーカーと製品の番号を聞いて、PS5 のコントローラーかどうかを見分ける
	RID_DEVICE_INFO info{};
	info.cbSize = sizeof(info);
	UINT infoSize = sizeof(info);
	const bool hasInfo = GetRawInputDeviceInfoW(device, RIDI_DEVICEINFO, &info, &infoSize) != static_cast<UINT>(-1);

	m_knownDevice = device;
	m_isKnownDeviceDualSense = hasInfo && info.dwType == RIM_TYPEHID && info.hid.dwVendorId == SONY_VENDOR_ID
		&& (info.hid.dwProductId == DUALSENSE_PRODUCT_ID || info.hid.dwProductId == DUALSENSE_EDGE_PRODUCT_ID);
	return m_isKnownDeviceDualSense;
}

void GamepadInput::ParseReport(const uint8_t* report, uint32_t size)
{
	// つなぎ方によって、スティックやボタンが何バイト目にあるかが違う
	//   USB              ：[1][2] 左スティック  [3][4] 右スティック  [5][6] L2・R2 の深さ  [8][9] ボタン
	//   Bluetooth くわしい：[2][3] 左スティック  [4][5] 右スティック  [6][7] L2・R2 の深さ  [9][10] ボタン
	//   Bluetooth かんたん：[1][2] 左スティック  [3][4] 右スティック  [5][6] ボタン           [8][9] L2・R2 の深さ
	constexpr uint32_t MIN_REPORT_SIZE = 11;
	if (size < MIN_REPORT_SIZE)
	{
		return;
	}

	const uint8_t reportId = report[0];
	const bool isUsb = (reportId == REPORT_ID_STANDARD && size == USB_REPORT_SIZE);
	const bool isBluetoothFull = (reportId == REPORT_ID_BLUETOOTH_FULL);
	const bool isBluetoothSimple = (reportId == REPORT_ID_STANDARD && size != USB_REPORT_SIZE);

	uint8_t leftTrigger = 0;
	uint8_t rightTrigger = 0;
	if (isUsb)
	{
		m_state.leftStick = DecodeStick(report[1], report[2]);
		m_state.rightStick = DecodeStick(report[3], report[4]);
		leftTrigger = report[5];
		rightTrigger = report[6];
		ParseButtons(report[8], report[9]);
	}
	else if (isBluetoothFull)
	{
		m_state.leftStick = DecodeStick(report[2], report[3]);
		m_state.rightStick = DecodeStick(report[4], report[5]);
		leftTrigger = report[6];
		rightTrigger = report[7];
		ParseButtons(report[9], report[10]);
	}
	else if (isBluetoothSimple)
	{
		m_state.leftStick = DecodeStick(report[1], report[2]);
		m_state.rightStick = DecodeStick(report[3], report[4]);
		ParseButtons(report[5], report[6]);
		leftTrigger = report[8];
		rightTrigger = report[9];
	}
	else
	{
		// 知らない形のデータは読まない（まちがった場所を読んで、勝手に動くのを防ぐ）
		return;
	}

	// L2・R2 は、ボタンとしての「押した」と、深さの両方を見る（どちらかで押していれば押している）
	m_state.isL2Down = m_state.isL2Down || leftTrigger > TRIGGER_THRESHOLD;
	m_state.isR2Down = m_state.isR2Down || rightTrigger > TRIGGER_THRESHOLD;

	m_lastReportUs = FrameTimer::GetNowUs();
	m_lastReportId = reportId;
	m_lastReportSize = size;
	std::memcpy(m_lastReportBytes, report, RAW_PREVIEW_SIZE);
}

void GamepadInput::ParseButtons(uint8_t buttons0, uint8_t buttons1)
{
	// 十字キーは、下 4 ビットに「向きの番号」で入っている（0 = 上、そこから時計回りに 1 ずつ増えて 7 = 左上、8 = 押していない）
	const uint8_t dpad = buttons0 & DPAD_MASK;
	m_state.isDpadRightDown = (dpad >= DPAD_UP_RIGHT && dpad <= DPAD_DOWN_RIGHT);
	m_state.isDpadLeftDown = (dpad >= DPAD_DOWN_LEFT && dpad <= DPAD_UP_LEFT);

	m_state.isSquareDown = (buttons0 & BUTTON_SQUARE) != 0;
	m_state.isCrossDown = (buttons0 & BUTTON_CROSS) != 0;
	m_state.isCircleDown = (buttons0 & BUTTON_CIRCLE) != 0;
	m_state.isTriangleDown = (buttons0 & BUTTON_TRIANGLE) != 0;
	m_state.isL1Down = (buttons1 & BUTTON_L1) != 0;
	m_state.isR1Down = (buttons1 & BUTTON_R1) != 0;
	m_state.isL2Down = (buttons1 & BUTTON_L2) != 0;
	m_state.isR2Down = (buttons1 & BUTTON_R2) != 0;
	m_state.isOptionsDown = (buttons1 & BUTTON_OPTIONS) != 0;
}

Vec2 GamepadInput::DecodeStick(uint8_t rawX, uint8_t rawY)
{
	// 0～255 で届く（127.5 が真ん中）。-1～1 に直す。縦は「上が 0」で届くので、上を＋にするために符号を逆にする
	constexpr float CENTER = 127.5f;
	Vec2 stick((static_cast<float>(rawX) - CENTER) / CENTER, -(static_cast<float>(rawY) - CENTER) / CENTER);

	const float length = stick.Length();
	if (length < STICK_DEAD_ZONE)
	{
		return Vec2(0.0f, 0.0f);
	}

	// 無視した範囲のすぐ外から 0 が始まるように引き伸ばす（急に動き出さないように）。長さは 1 までに抑える
	const float scaled = std::fmin((length - STICK_DEAD_ZONE) / (1.0f - STICK_DEAD_ZONE), 1.0f);
	return stick * (scaled / length);
}
