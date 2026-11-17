#include "render/TextRenderer.h"
#include <algorithm>
#include <vector>
#include <Windows.h>

namespace
{
	// 本文：Windows 10 / 11 に標準で入っている、日本語も出せるゴシック
	const wchar_t* BODY_FONT_NAME = L"Yu Gothic UI";
	// 見出し：Windows 10 / 11 に標準で入っている、太い明朝。英字の飾り書体（ひげのある書体）と、格と雰囲気をそろえる
	const wchar_t* HEADING_FONT_NAME = L"Yu Mincho Demibold";

	// EnumFontFamiliesExW から呼ばれる。1 つでも見つかれば「入っている」
	int CALLBACK OnFontFound(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM found)
	{
		*reinterpret_cast<bool*>(found) = true;
		return 0;
	}

	// その名前の書体が、このパソコンに入っているか
	bool IsFontInstalled(HDC deviceContext, const wchar_t* fontName)
	{
		LOGFONTW query{};
		query.lfCharSet = DEFAULT_CHARSET;
		wcsncpy_s(query.lfFaceName, fontName, LF_FACESIZE - 1);
		bool isFound = false;
		EnumFontFamiliesExW(deviceContext, &query, OnFontFound, reinterpret_cast<LPARAM>(&isFound), 0);
		return isFound;
	}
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
	m_hasHeadingFont = (m_deviceContext != nullptr) && IsFontInstalled(m_deviceContext, HEADING_FONT_NAME);
}

HFONT TextRenderer::GetFont(int fontHeightPx, TextStyle style)
{
	// 見出しの書体が無いパソコンでは、本文の書体で描く
	if (!m_hasHeadingFont)
	{
		style = TextStyle::Body;
	}
	const std::pair<int, TextStyle> key(fontHeightPx, style);
	auto found = m_fonts.find(key);
	if (found != m_fonts.end())
	{
		return found->second;
	}

	// 高さを負の数で渡すと「文字そのものの高さ」の指定になる（正の数だと行の高さ）
	const wchar_t* fontName = (style == TextStyle::Heading) ? HEADING_FONT_NAME : BODY_FONT_NAME;
	// 見出しの書体は、もともと Demibold（やや太い）の字形。そこへ太字（FW_BOLD）を頼むと、GDI が線を太らせた字を作って重ねるので、にじんで見える。
	// 字形と同じ太さ（FW_SEMIBOLD）を頼んで、書体そのままの線で描く。本文のゴシックは、太字の字形を持っているので FW_BOLD のまま
	const int fontWeight = (style == TextStyle::Heading) ? FW_SEMIBOLD : FW_BOLD;
	const HFONT font = CreateFontW(-fontHeightPx, 0, 0, 0, fontWeight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, fontName);
	m_fonts[key] = font;
	return font;
}

const TextImage* TextRenderer::GetText(std::wstring_view text, int fontHeightPx, TextStyle style)
{
	if (text.empty())
	{
		return nullptr;
	}

	// 探すだけのときは、文字列を写さない。
	// 鍵を作ってから探すと、長い文字列（7 文字を超えるもの）では、文字を描くたびにメモリを確保していた（画面の文字は毎フレーム 20〜40 個ある）
	auto found = m_cache.find(CacheKeyView(text, fontHeightPx, style));
	if (found != m_cache.end())
	{
		found->second.lastUsedFrame = m_frame;
		return &found->second.image;
	}

	if (m_cache.size() >= MAX_CACHE_COUNT)
	{
		EvictOldest();
	}

	CacheEntry entry;
	if (!CreateImage(text, fontHeightPx, style, entry.image))
	{
		return nullptr;
	}
	entry.lastUsedFrame = m_frame;
	m_createdThisFrame++;
	m_createdTotal++;
	// 新しく作ったときだけ、文字列を写して鍵にする
	return &m_cache.emplace(CacheKey(std::wstring(text), fontHeightPx, style), entry).first->second.image;
}

void TextRenderer::EvictOldest()
{
	// 256 個を見るだけなので、新しく作るときに 1 回なめても軽い
	auto oldest = m_cache.end();
	for (auto it = m_cache.begin(); it != m_cache.end(); ++it)
	{
		if (it->second.lastUsedFrame >= m_frame)
		{
			continue;
		}
		if (oldest == m_cache.end() || it->second.lastUsedFrame < oldest->second.lastUsedFrame)
		{
			oldest = it;
		}
	}
	// 全部このフレームで使っているなら、捨てない（描く前に捨てると、描くときに画像が無くなる）
	if (oldest != m_cache.end())
	{
		m_cache.erase(oldest);
	}
}

void TextRenderer::EndFrame()
{
	m_maxCreatedPerFrame = std::max(m_maxCreatedPerFrame, m_createdThisFrame);
	m_createdThisFrame = 0;
	m_frame++;
}

uint32_t TextRenderer::GetCreatedTotal() const
{
	return m_createdTotal;
}

uint32_t TextRenderer::GetMaxCreatedPerFrame() const
{
	return std::max(m_maxCreatedPerFrame, m_createdThisFrame);
}

void TextRenderer::ResetStats()
{
	m_createdThisFrame = 0;
	m_createdTotal = 0;
	m_maxCreatedPerFrame = 0;
}

bool TextRenderer::CreateImage(std::wstring_view text, int fontHeightPx, TextStyle style, TextImage& image)
{
	const HDC deviceContext = m_deviceContext;
	const HFONT font = GetFont(fontHeightPx, style);
	if (deviceContext == nullptr || font == nullptr)
	{
		return false;
	}
	const HGDIOBJ previousFont = SelectObject(deviceContext, font);

	SIZE textSize{};
	// 文字数を渡すので、終わりの 0 は要らない（std::wstring_view は 0 で終わっているとは限らない）
	GetTextExtentPoint32W(deviceContext, text.data(), static_cast<int>(text.size()), &textSize);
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
		TextOutW(deviceContext, PADDING_PX, PADDING_PX, text.data(), static_cast<int>(text.size()));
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
