#include "render/GraphicsDevice.h"
#include <iostream>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

bool GraphicsDevice::Initialize()
{
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&m_factory))))
	{
		std::cout << "[gfx] CreateDXGIFactory1 failed" << std::endl;
		return false;
	}

	// ノートPCには内蔵と外付けの GPU があるので、性能の高いほうを選ぶ
	ComPtr<IDXGIAdapter1> adapter;
	m_factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
	if (adapter != nullptr)
	{
		DXGI_ADAPTER_DESC1 description{};
		adapter->GetDesc1(&description);
		// GPU の名前は英数字なので、1文字ずつそのまま写せばログに出せる形になる（英数字以外は ? にする）
		std::string name;
		for (const wchar_t* character = description.Description; *character != L'\0'; character++)
		{
			constexpr wchar_t ASCII_END = 128;
			name.push_back((*character < ASCII_END) ? static_cast<char>(*character) : '?');
		}
		std::cout << "[gfx] adapter: " << name << std::endl;
	}

	UINT flags = 0;
#if defined(_DEBUG)
	flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
	const D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_11_0 };

	// アダプターを自分で指定するときは、ドライバーの種類を UNKNOWN にする決まり
	const D3D_DRIVER_TYPE driverType = (adapter != nullptr) ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
	HRESULT result = D3D11CreateDevice(adapter.Get(), driverType, nullptr, flags, featureLevels, 1,
		D3D11_SDK_VERSION, &m_device, nullptr, &m_context);

	if (FAILED(result) && (flags & D3D11_CREATE_DEVICE_DEBUG) != 0)
	{
		// デバッグレイヤーが入っていない PC でも動くよう、外してもう一度試す
		std::cout << "[gfx] debug layer is not available, continuing without it" << std::endl;
		flags &= ~static_cast<UINT>(D3D11_CREATE_DEVICE_DEBUG);
		result = D3D11CreateDevice(adapter.Get(), driverType, nullptr, flags, featureLevels, 1,
			D3D11_SDK_VERSION, &m_device, nullptr, &m_context);
	}
	if (FAILED(result))
	{
		std::cout << "[gfx] D3D11CreateDevice failed" << std::endl;
		return false;
	}

	if ((flags & D3D11_CREATE_DEVICE_DEBUG) != 0)
	{
		m_device.As(&m_infoQueue);
		std::cout << "[gfx] debug layer enabled" << std::endl;
	}
	return true;
}

bool GraphicsDevice::CreateSwapChain(HWND window, uint32_t width, uint32_t height)
{
	DXGI_SWAP_CHAIN_DESC1 description{};
	description.Width = width;
	description.Height = height;
	description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	description.SampleDesc.Count = 1;
	description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	description.BufferCount = SWAP_CHAIN_BUFFER_COUNT;
	description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

	if (FAILED(m_factory->CreateSwapChainForHwnd(m_device.Get(), window, &description, nullptr, nullptr, &m_swapChain)))
	{
		std::cout << "[gfx] CreateSwapChainForHwnd failed" << std::endl;
		return false;
	}

	// Alt+Enter で勝手に全画面へ切り替わらないようにする
	m_factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
	return SUCCEEDED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&m_backBuffer)));
}

void GraphicsDevice::Present()
{
	if (m_swapChain != nullptr)
	{
		// 1 = 画面の書き換えに合わせて待つ（60Hz の画面なら 60fps）
		m_swapChain->Present(1, 0);
	}
}

int GraphicsDevice::ReportDebugMessages()
{
	if (m_infoQueue == nullptr)
	{
		return 0;
	}

	int reportedCount = 0;
	const UINT64 messageCount = m_infoQueue->GetNumStoredMessages();
	for (UINT64 i = 0; i < messageCount; i++)
	{
		SIZE_T messageBytes = 0;
		m_infoQueue->GetMessage(i, nullptr, &messageBytes);
		std::vector<uint8_t> buffer(messageBytes);
		D3D11_MESSAGE* message = reinterpret_cast<D3D11_MESSAGE*>(buffer.data());
		if (FAILED(m_infoQueue->GetMessage(i, message, &messageBytes)))
		{
			continue;
		}

		// 「オブジェクトを作った・消した」などのお知らせは数に入れない
		if (message->Severity == D3D11_MESSAGE_SEVERITY_INFO || message->Severity == D3D11_MESSAGE_SEVERITY_MESSAGE)
		{
			continue;
		}

		const char* severity = (message->Severity == D3D11_MESSAGE_SEVERITY_WARNING) ? "WARNING" : "ERROR";
		std::cout << "[d3d11 " << severity << "] " << message->pDescription << std::endl;
		reportedCount++;
	}
	m_infoQueue->ClearStoredMessages();
	return reportedCount;
}

ID3D11Device* GraphicsDevice::GetDevice() const
{
	return m_device.Get();
}

ID3D11DeviceContext* GraphicsDevice::GetContext() const
{
	return m_context.Get();
}

ID3D11Texture2D* GraphicsDevice::GetBackBuffer() const
{
	return m_backBuffer.Get();
}
