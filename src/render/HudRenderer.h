#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <d3d11.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include "render/ConstantBuffer.h"
#include "render/ImageLoader.h"
#include "render/ShaderLibrary.h"
#include "render/TextRenderer.h"

enum class TextAlign
{
	Left,
	Center,
	Right,
};

// 画面の上に重ねる表示（ゲージ・文字・暗い幕・飾りの板）を描く。
// 使い方：AddRect / AddText などで描きたいものを順番にためて、最後に Render で一気に描く。後からためたものほど手前に出る。
// 位置と大きさはピクセルで、画面の左上が (0, 0)。
class HudRenderer
{
public:
	bool Initialize(ID3D11Device* device, ShaderLibrary* shaders);

	// color は rgb が色、a が濃さ（0 = 見えない、1 = くっきり）
	void AddRect(float x, float y, float width, float height, const DirectX::XMFLOAT4& color, float cornerRadius = 0.0f);

	// 文字の画像を、描かずに作るだけ作っておく（後で初めて出すフレームが遅くならないように）
	// 文字列は、写さずに見るだけ（std::wstring_view）。L"…" をそのまま渡しても、std::wstring を作らない
	void PrepareText(std::wstring_view text, int fontHeightPx, TextStyle style = TextStyle::Body);

	// x は、Left なら左端、Center なら真ん中、Right なら右端の位置。y は上端。
	// 文字には、暗いふち取りと、少しずらした影が自動で付く
	// style を Heading にすると、見出しの書体（太い明朝）で描く。本文はそのまま Body
	void AddText(std::wstring_view text, float x, float y, int fontHeightPx, const DirectX::XMFLOAT4& color, TextAlign align = TextAlign::Left,
		TextStyle style = TextStyle::Body);

	// 色つきの画像（文字の画像など）を描く。tint は画像の色に掛ける色（白ならそのまま）。a は濃さ
	void AddImage(const ImageTexture& image, float x, float y, float width, float height, const DirectX::XMFLOAT4& tint);

	// これから後の AddImage に、ふち取りを付ける（outlinePx = 0 で、付けない状態にもどす）。
	// 画像を並べて数を作る HudImages の関数を、そのまま使えるように、引数ではなく「設定」にしてある
	void SetImageOutline(float outlinePx, const DirectX::XMFLOAT4& outlineColor);

	// 飾りの板：影を下に落とし、上が少し明るい板に、細いふちの線を付ける（ステージ・スコア・カードなど、板はすべてこれでそろえる）。
	// x, y, width, height は板の本体の位置と大きさ。影はこの外側に shadowPx だけ広がる
	void AddPanel(float x, float y, float width, float height, const DirectX::XMFLOAT4& fill, const DirectX::XMFLOAT4& border,
		float cornerRadius, float borderPx, float shadowPx);

	// ゲージの中身：上が明るく下が暗い、つやのある棒
	void AddBar(float x, float y, float width, float height, const DirectX::XMFLOAT4& color, float cornerRadius);

	// ひし形（段階の目印・かけらの印・飾り）。centerX, centerY は中心。border の a が 0 なら、ふちの線は付けない
	void AddDiamond(float centerX, float centerY, float width, float height, const DirectX::XMFLOAT4& fill,
		const DirectX::XMFLOAT4& border, float borderPx);

	// 強化の記号（Hud.hlsl の式で描く。番号は UpgradeKind と同じ）。centerX, centerY は中心、size は一辺。
	// outline は縁取りの色、glowStrength は記号のまわりのやわらかい光の強さ（0 = 光らせない）
	void AddIcon(int icon, float centerX, float centerY, float size, const DirectX::XMFLOAT4& color, const DirectX::XMFLOAT4& outline, float glowStrength);

	// 四角形のふちから内側へ、なめらかに薄くなる色（食らったときの画面の赤いふち）。depthPx は色が届く深さ。真ん中は塗らない
	void AddEdgeGlow(float x, float y, float width, float height, const DirectX::XMFLOAT4& color, float depthPx);

	// 計測用：新しく作った文字の画像の合計と、1 フレームでいちばん多く作った数（--benchmark のログに出す）。ResetTextStats で 0 に戻す
	uint32_t GetCreatedTextImageTotal() const;
	uint32_t GetMaxCreatedTextImagesPerFrame() const;
	void ResetTextStats();

	// ためたものを target に描いて、ためたものを空にする
	void Render(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, uint32_t screenWidth, uint32_t screenHeight);

private:
	// Hud.hlsl の HudConstants と同じ並びにすること
	struct HudConstants
	{
		DirectX::XMFLOAT4 rect;
		DirectX::XMFLOAT4 color;
		DirectX::XMFLOAT4 params;
		DirectX::XMFLOAT4 color2;
		DirectX::XMFLOAT4 params2;
	};

	// 四角形の塗り方。Hud.hlsl の番号と合わせること
	enum class QuadKind
	{
		RoundedRect = 0,	// 角の丸い、1色の四角形
		Glyphs = 1,			// 文字の画像（塗る濃さだけを持つ）。色は color で決める
		Image = 2,			// 色つきの画像。color を掛けて描く
		Panel = 3,			// 影とふちの線の付いた板
		Bar = 4,			// つやのあるゲージの中身
		Diamond = 5,		// ひし形
		Icon = 6,			// 強化の記号
		EdgeGlow = 7,		// ふちから内側へ薄くなる色
	};

	// 記号の縁取りの太さ（記号の半分の大きさを 1 とした長さ）
	static constexpr float ICON_OUTLINE_WIDTH = 0.10f;

	struct Quad
	{
		DirectX::XMFLOAT4 rect;
		DirectX::XMFLOAT4 color;
		float cornerRadius;
		QuadKind kind;
		ID3D11ShaderResourceView* texture;
		DirectX::XMFLOAT4 color2;	// ふちの線・ふち取りの色
		DirectX::XMFLOAT4 params2;	// x = ふちの太さ, y = 影の広がり, z = 上下の明るさの差
	};

	ShaderLibrary* m_shaders = nullptr;
	TextRenderer m_textRenderer;
	ConstantBuffer m_constantBuffer;
	Microsoft::WRL::ComPtr<ID3D11BlendState> m_alphaBlendState;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthDisabledState;
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_rasterizerState;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> m_sampler;
	std::vector<Quad> m_quads;

	// SetImageOutline で決めた、画像のふち取り
	float m_imageOutlinePx = 0.0f;
	DirectX::XMFLOAT4 m_imageOutlineColor = DirectX::XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);

	// 文字の下に、少しずらして黒い影を敷く（明るい床の上でも読めるように）
	static constexpr float TEXT_SHADOW_OFFSET_PX = 2.0f;
	static constexpr float TEXT_SHADOW_ALPHA = 0.5f;

	// 文字のまわりに付ける、暗いふち取り（文字の高さに対する割合と、細さ・太さの限度）。
	// 光るリングや明るい床の上でも、文字の形がくずれずに読める
	static constexpr float TEXT_OUTLINE_RATIO = 0.06f;
	static constexpr float TEXT_OUTLINE_MIN_PX = 1.2f;
	static constexpr float TEXT_OUTLINE_MAX_PX = 3.0f;
	static constexpr float TEXT_OUTLINE_ALPHA = 0.8f;
	static constexpr DirectX::XMFLOAT4 TEXT_OUTLINE_COLOR = DirectX::XMFLOAT4(0.02f, 0.015f, 0.04f, TEXT_OUTLINE_ALPHA);

	// 板の上下の明るさの差（0 = 差なし）
	static constexpr float PANEL_GRADIENT = 0.6f;
};
