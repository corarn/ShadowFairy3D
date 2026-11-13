#pragma once
#include <cstdint>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

// D3D11 のデバイスを作って持つ。
// 撮影モードではスワップチェーン（ウィンドウに映すための仕組み）を作らず、デバイスだけで描く。
// デバッグビルドではデバッグレイヤーを有効にして、D3D11 からの警告・エラーをログに出す。
class GraphicsDevice
{
public:
	bool Initialize();

	// ウィンドウに映すときだけ呼ぶ
	bool CreateSwapChain(HWND window, uint32_t width, uint32_t height);
	void Present();

	// デバッグレイヤーにたまった警告・エラーをログに出し、その数を返す（リリースビルドでは常に 0）
	int ReportDebugMessages();

	ID3D11Device* GetDevice() const;
	ID3D11DeviceContext* GetContext() const;
	ID3D11Texture2D* GetBackBuffer() const;

private:
	Microsoft::WRL::ComPtr<IDXGIFactory6> m_factory;
	Microsoft::WRL::ComPtr<ID3D11Device> m_device;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
	Microsoft::WRL::ComPtr<ID3D11InfoQueue> m_infoQueue;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> m_backBuffer;

	static constexpr uint32_t SWAP_CHAIN_BUFFER_COUNT = 2;
};
