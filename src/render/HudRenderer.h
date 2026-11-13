#pragma once
#include <cstdint>
#include <string>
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

// 画面の上に重ねる表示（ゲージ・文字・暗い幕）を描く。
// 使い方：AddRect / AddText で描きたいものを順番にためて、最後に Render で一気に描く。後からためたものほど手前に出る。
// 位置と大きさはピクセルで、画面の左上が (0, 0)。
class HudRenderer
{
public:
	bool Initialize(ID3D11Device* device, ShaderLibrary* shaders);

	// color は rgb が色、a が濃さ（0 = 見えない、1 = くっきり）
	void AddRect(float x, float y, float width, float height, const DirectX::XMFLOAT4& color, float cornerRadius = 0.0f);

	// 文字の画像を、描かずに作るだけ作っておく（後で初めて出すフレームが遅くならないように）
	void PrepareText(const std::wstring& text, int fontHeightPx);

	// x は、Left なら左端、Center なら真ん中、Right なら右端の位置。y は上端
	void AddText(const std::wstring& text, float x, float y, int fontHeightPx, const DirectX::XMFLOAT4& color, TextAlign align = TextAlign::Left);

	// 色つきの画像（文字の画像など）を描く。tint は画像の色に掛ける色（白ならそのまま）。a は濃さ
	void AddImage(const ImageTexture& image, float x, float y, float width, float height, const DirectX::XMFLOAT4& tint);

	// ためたものを target に描いて、ためたものを空にする
	void Render(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, uint32_t screenWidth, uint32_t screenHeight);

private:
	// Hud.hlsl の HudConstants と同じ並びにすること
	struct HudConstants
	{
		DirectX::XMFLOAT4 rect;
		DirectX::XMFLOAT4 color;
		DirectX::XMFLOAT4 params;
	};

	// 四角形の塗り方。Hud.hlsl の番号と合わせること
	enum class QuadKind
	{
		RoundedRect = 0,	// 角の丸い、1色の四角形
		Glyphs = 1,			// 文字の画像（塗る濃さだけを持つ）。色は color で決める
		Image = 2,			// 色つきの画像。color を掛けて描く
	};

	struct Quad
	{
		DirectX::XMFLOAT4 rect;
		DirectX::XMFLOAT4 color;
		float cornerRadius;
		QuadKind kind;
		ID3D11ShaderResourceView* texture;
	};

	ShaderLibrary* m_shaders = nullptr;
	TextRenderer m_textRenderer;
	ConstantBuffer m_constantBuffer;
	Microsoft::WRL::ComPtr<ID3D11BlendState> m_alphaBlendState;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthDisabledState;
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_rasterizerState;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> m_sampler;
	std::vector<Quad> m_quads;

	// 文字の下に、少しずらして黒い影を敷く（明るい床の上でも読めるように）
	static constexpr float TEXT_SHADOW_OFFSET_PX = 2.0f;
	static constexpr float TEXT_SHADOW_ALPHA = 0.75f;
};
