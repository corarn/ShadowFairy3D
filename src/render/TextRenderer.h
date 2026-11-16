#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <d3d11.h>
#include <Windows.h>
#include <wrl/client.h>

// 文字列1つぶんの画像
struct TextImage
{
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
	uint32_t width = 0;
	uint32_t height = 0;
};

// 文字列を画像にする。Windows の文字描画（GDI）に、パソコンに入っているフォントで描いてもらい、
// それをテクスチャにして持っておく。同じ文字列・同じ大きさなら、2回目からは作ったものを返す。
// 日本語もそのまま出せる。フォントのファイルは同梱していない。
class TextRenderer
{
public:
	TextRenderer() = default;
	~TextRenderer();

	// フォントなど Windows から借りているものを持つので、コピーさせない（二重に返してしまうため）
	TextRenderer(const TextRenderer&) = delete;
	TextRenderer& operator=(const TextRenderer&) = delete;

	void Initialize(ID3D11Device* device);

	// 作れなかったら nullptr
	const TextImage* GetText(const std::wstring& text, int fontHeightPx);

	// 文字のふちと、ふち取り（HudRenderer が付ける暗い線）が、画像の端で切れないように付ける余白（ピクセル）
	static constexpr int PADDING_PX = 4;

private:
	ID3D11Device* m_device = nullptr;
	std::map<std::pair<std::wstring, int>, TextImage> m_cache;

	// フォントを作るのは時間がかかる（数ミリ秒）。文字の大きさごとに1回だけ作って使い回す。
	// スコアが変わるたびに作り直していると、そのフレームだけ遅くなって画面がカクつく
	std::map<int, HFONT> m_fonts;
	HDC m_deviceContext = nullptr;

	HFONT GetFont(int fontHeightPx);
	bool CreateImage(const std::wstring& text, int fontHeightPx, TextImage& image);

	// スコアのように次々変わる文字列でたまりすぎないよう、これを超えたら全部捨てて作り直す
	static constexpr size_t MAX_CACHE_COUNT = 256;

};
