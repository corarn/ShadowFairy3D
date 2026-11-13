#pragma once
#include <cstdint>
#include <Windows.h>
#include "core/KeyboardInput.h"
#include "game/GameInput.h"
#include "game/Vec2.h"

// コントローラーの今の状態
struct GamepadState
{
	// スティックの倒し具合。x は右が＋、y は上が＋。長さは 0～1
	Vec2 leftStick;
	Vec2 rightStick;

	bool isL1Down = false;
	bool isL2Down = false;
	bool isR1Down = false;
	bool isR2Down = false;
	bool isCrossDown = false;		// ×
	bool isCircleDown = false;		// ○
	bool isSquareDown = false;		// □
	bool isTriangleDown = false;	// △
	bool isOptionsDown = false;		// OPTIONS（右上の小さいボタン）
	bool isDpadLeftDown = false;	// 十字キーの左（斜めも含む）
	bool isDpadRightDown = false;	// 十字キーの右（斜めも含む）
};

// PS5 のコントローラー（DualSense）を読む。USB でも Bluetooth でもよい。
//
// 外部ライブラリを使わない決まりなので、Windows の「Raw Input」という仕組みで、コントローラーが送ってくる
// 生のデータ（何バイト目がどのスティック・どのボタンか）を自分で読み解いている。
// Windows 標準の XInput は Xbox のコントローラー用で、PS5 のものは読めないため。
//
// 割り当て（1人で2体を動かすゲームなので、左手が 1P・右手が 2P）
//   左スティック：1P の移動　　L1 か L2：1P の弾
//   右スティック：2P の移動　　R1 か R2：2P の弾
//   ×：決定・もう一度　　△：チュートリアル（タイトルで）　　OPTIONS：タイトルへ戻る
//   強化の選択：十字キーかスティックの左右で選んで、× で決める
//   △：合体（かけらが集まっているとき）
class GamepadInput
{
public:
	// コントローラーのデータを window に届けてもらうよう、Windows に頼む
	bool Register(HWND window);

	// Window が WM_INPUT（生のデータが届いた）を受け取ったときに呼ぶ
	void HandleRawInput(HRAWINPUT rawInput);

	// しばらくデータが来ていなければ「つながっていない」とみなす
	bool IsConnected() const;
	const GamepadState& GetState() const;

	// コントローラーの操作を、キーボードの操作に足し込む（どちらで操作してもよいように）
	void AddTo(GameInput& input) const;
	void AddTo(MenuInput& menu) const;

	// 確認用：最後に届いたデータの種類（先頭のバイト）と大きさ。まだ届いていなければ 0
	uint32_t GetLastReportId() const;
	uint32_t GetLastReportSize() const;

	// 確認用：最後に届いたデータの先頭 RAW_PREVIEW_SIZE バイト。読み方が合っているかを目で確かめるのに使う
	const uint8_t* GetLastReportBytes() const;
	static constexpr uint32_t RAW_PREVIEW_SIZE = 11;

private:
	GamepadState m_state;
	uint64_t m_lastReportUs = 0;
	uint32_t m_lastReportId = 0;
	uint32_t m_lastReportSize = 0;
	uint8_t m_lastReportBytes[RAW_PREVIEW_SIZE] = {};

	// 前に調べた機器。同じ機器かどうかを毎回 Windows に問い合わせると遅いので、結果を覚えておく
	HANDLE m_knownDevice = nullptr;
	bool m_isKnownDeviceDualSense = false;

	bool IsDualSense(HANDLE device);
	void ParseReport(const uint8_t* report, uint32_t size);
	void ParseButtons(uint8_t buttons0, uint8_t buttons1);

	static Vec2 DecodeStick(uint8_t rawX, uint8_t rawY);

	// --- 機器の見分け ---
	static constexpr uint32_t SONY_VENDOR_ID = 0x054C;
	static constexpr uint32_t DUALSENSE_PRODUCT_ID = 0x0CE6;
	static constexpr uint32_t DUALSENSE_EDGE_PRODUCT_ID = 0x0DF2;

	// --- データの形（つなぎ方で変わる）---
	// USB：64 バイト。先頭が 0x01 で、その次からスティックが並ぶ
	// Bluetooth：78 バイト。先頭が 0x31 の「くわしい形」と、0x01 の「かんたんな形」の2種類がある
	static constexpr uint32_t USB_REPORT_SIZE = 64;
	static constexpr uint8_t REPORT_ID_STANDARD = 0x01;
	static constexpr uint8_t REPORT_ID_BLUETOOTH_FULL = 0x31;

	// --- 読み方 ---
	// スティックの真ん中あたりの小さな揺れは、無いものとして扱う（触っていないのに猫が動くのを防ぐ）
	static constexpr float STICK_DEAD_ZONE = 0.16f;

	// メニューでは、スティックをこれより大きく倒したときだけ「左右を押した」とみなす
	static constexpr float MENU_STICK_THRESHOLD = 0.6f;

	// L2・R2 は押し込みの深さ（0～255）で届く。これより深ければ「押している」とする
	static constexpr uint8_t TRIGGER_THRESHOLD = 64;

	// これだけ長くデータが来なければ、切れたとみなす
	static constexpr uint64_t DISCONNECT_TIMEOUT_US = 1000000;
};
