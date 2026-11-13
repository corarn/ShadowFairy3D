#include "render/TextRenderer.h"
#include <vector>
#include <Windows.h>

namespace
{
	// Windows 10 / 11 に標準で入っている、日本語も出せるフォント
	const wchar_t* FONT_NAME = L"Yu Gothic UI";
}

TextRenderer::~TextRenderer()
{
	// GDI で作ったものは、自分で片付ける決まり
	for (const auto& entry : m_fonts)
	{
		DeleteObject(entry.second);
	}
	if (m_deviceContext != nullptr)
	{
		DeleteDC(m_deviceContext);
	}
}

void TextRenderer::Initialize(ID3D11Device* device)
{
	m_device = device;

	// 画面ではなく、メモリの上の絵に描いてもらうための入れ物
	m_deviceContext = CreateCompatibleDC(nullptr);
}

HFONT TextRenderer::GetFont(int fontHeightPx)
{
	auto found = m_fonts.find(fontHeightPx);
	if (found != m_fonts.end())
	{
		return found->second;
	}

	// 高さを負の数で渡すと「文字そのものの高さ」の指定になる（正の数だと行の高さ）
	const HFONT font = CreateFontW(-fontHeightPx, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, FONT_NAME);
	m_fonts[fontHeightPx] = font;
	return font;
}

const TextImage* TextRenderer::GetText(const std::wstring& text, int fontHeightPx)
{
	if (text.empty())
	{
		return nullptr;
	}

	const std::pair<std::wstring, int> key(text, fontHeightPx);
	auto found = m_cache.find(key);
	if (found != m_cache.end())
	{
		return &found->second;
	}

	if (m_cache.size() >= MAX_CACHE_COUNT)
	{
		m_cache.clear();
	}

	TextImage image;
	if (!CreateImage(text, fontHeightPx, image))
	{
		return nullptr;
	}
	return &m_cache.emplace(key, image).first->second;
}

bool TextRenderer::CreateImage(const std::wstring& text, int fontHeightPx, TextImage& image)
{
	const HDC deviceContext = m_deviceContext;
	const HFONT font = GetFont(fontHeightPx);
	if (deviceContext == nullptr || font == nullptr)
	{
		return false;
	}
	const HGDIOBJ previousFont = SelectObject(deviceContext, font);

	SIZE textSize{};
	GetTextExtentPoint32W(deviceContext, text.c_str(), static_cast<int>(text.size()), &textSize);
	const int width = textSize.cx + PADDING_PX * 2;
	const int height = textSize.cy + PADDING_PX * 2;

	// 高さを負の数にすると、上の行から順に並んだ絵になる
	BITMAPINFO bitmapInfo{};
	bitmapInfo.bmiHeader.biSize = sizeof(bitmapInfo.bmiHeader);
	bitmapInfo.bmiHeader.biWidth = width;
	bitmapInfo.bmiHeader.biHeight = -height;
	bitmapInfo.bmiHeader.biPlanes = 1;
	bitmapInfo.bmiHeader.biBitCount = 32;
	bitmapInfo.bmiHeader.biCompression = BI_RGB;

	void* bits = nullptr;
	const HBITMAP bitmap = CreateDIBSection(deviceContext, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
	bool isCreated = false;
	if (bitmap != nullptr && bits != nullptr)
	{
		const HGDIOBJ previousBitmap = SelectObject(deviceContext, bitmap);

		// 黒い地に白い文字で描く。白さが、そのまま「どれだけ塗るか」になる
		SetBkMode(deviceContext, TRANSPARENT);
		SetTextColor(deviceContext, RGB(255, 255, 255));
		TextOutW(deviceContext, PADDING_PX, PADDING_PX, text.c_str(), static_cast<int>(text.size()));
		GdiFlush();

		// 1ピクセル 4バイト（青・緑・赤・空き）から、緑だけを取り出して 1バイトにする
		constexpr int BYTES_PER_PIXEL = 4;
		constexpr int GREEN_OFFSET = 1;
		const uint8_t* source = static_cast<const uint8_t*>(bits);
		std::vector<uint8_t> coverage(static_cast<size_t>(width) * height);
		for (size_t i = 0; i < coverage.size(); i++)
		{
			coverage[i] = source[i * BYTES_PER_PIXEL + GREEN_OFFSET];
		}

		D3D11_TEXTURE2D_DESC description{};
		description.Width = static_cast<UINT>(width);
		description.Height = static_cast<UINT>(height);
		description.MipLevels = 1;
		description.ArraySize = 1;
		description.Format = DXGI_FORMAT_R8_UNORM;
		description.SampleDesc.Count = 1;
		description.Usage = D3D11_USAGE_IMMUTABLE;
		description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		D3D11_SUBRESOURCE_DATA data{};
		data.pSysMem = coverage.data();
		data.SysMemPitch = static_cast<UINT>(width);

		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		if (SUCCEEDED(m_device->CreateTexture2D(&description, &data, &texture))
			&& SUCCEEDED(m_device->CreateShaderResourceView(texture.Get(), nullptr, &image.view)))
		{
			image.width = static_cast<uint32_t>(width);
			image.height = static_cast<uint32_t>(height);
			isCreated = true;
		}
		SelectObject(deviceContext, previousBitmap);
	}

	// この文字列のためだけに作った絵は、ここで片付ける（フォントと入れ物は使い回すので残す）
	if (bitmap != nullptr)
	{
		DeleteObject(bitmap);
	}
	SelectObject(deviceContext, previousFont);
	return isCreated;
}
