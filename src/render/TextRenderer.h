#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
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

// 文字の書体の役割。本文はゴシック、見出し（ボスの名前・画面の題・強化の名前など）は、英字の飾り書体と格をそろえた明朝の太字
enum class TextStyle
{
	Body,
	Heading,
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
	// 文字列は見るだけ（覚えておくのは、作った画像と、鍵にする写しだけ）
	const TextImage* GetText(std::wstring_view text, int fontHeightPx, TextStyle style = TextStyle::Body);

	// 1 フレームの終わりに呼ぶ（HudRenderer::Render が呼ぶ）。古い画像を見分ける時計と、作った数の記録を進める
	void EndFrame();

	// 計測用：これまでに新しく作った文字の画像の合計と、1 フレームでいちばん多く作った数。ResetStats で 0 に戻す
	uint32_t GetCreatedTotal() const;
	uint32_t GetMaxCreatedPerFrame() const;
	void ResetStats();

	// 文字のふちと、ふち取り（HudRenderer が付ける暗い線）が、画像の端で切れないように付ける余白（ピクセル）
	static constexpr int PADDING_PX = 4;

private:
	// 作った画像と、最後に使ったフレームの番号（古いものから捨てるのに使う）
	struct CacheEntry
	{
		TextImage image;
		uint64_t lastUsedFrame = 0;
	};
	using CacheKey = std::tuple<std::wstring, int, TextStyle>;
	// 探すときに使う、文字列を写さない鍵
	using CacheKeyView = std::tuple<std::wstring_view, int, TextStyle>;

	ID3D11Device* m_device = nullptr;
	// 比べ方を std::less<> にしておくと、鍵そのもの（文字列の写し）を作らずに、CacheKeyView で探せる
	std::map<CacheKey, CacheEntry, std::less<>> m_cache;
	uint64_t m_frame = 0;

	// 計測用の数
	uint32_t m_createdThisFrame = 0;
	uint32_t m_createdTotal = 0;
	uint32_t m_maxCreatedPerFrame = 0;

	// フォントを作るのは時間がかかる（数ミリ秒）。文字の大きさ・書体ごとに1回だけ作って使い回す。
	// スコアが変わるたびに作り直していると、そのフレームだけ遅くなって画面がカクつく
	std::map<std::pair<int, TextStyle>, HFONT> m_fonts;
	HDC m_deviceContext = nullptr;

	// 見出しの書体がこのパソコンに入っているか（入っていなければ、本文の書体で描く）
	bool m_hasHeadingFont = false;

	HFONT GetFont(int fontHeightPx, TextStyle style);
	bool CreateImage(std::wstring_view text, int fontHeightPx, TextStyle style, TextImage& image);

	// このフレームで使っていない、いちばん長く使われていない画像を 1 つ捨てる（使っている画像は、描くまで捨てられない）
	void EvictOldest();

	// ためておく画像の数の上限。超えたら、古いものから 1 つずつ捨てる（前は全部捨てて、次のフレームで全部作り直していた）
	static constexpr size_t MAX_CACHE_COUNT = 256;
};
