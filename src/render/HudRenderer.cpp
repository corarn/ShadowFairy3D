#include "render/HudRenderer.h"
#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace
{
	const char* HUD_SHADER_FILE = "Hud.hlsl";

	// 表示の位置を決めたときの、文字の画像の余白（ピクセル）。今の余白（TextRenderer::PADDING_PX）との差だけ、位置をずらしてそろえる
	constexpr float LAYOUT_TEXT_PADDING_PX = 2.0f;
}

bool HudRenderer::Initialize(ID3D11Device* device, ShaderLibrary* shaders)
{
	m_shaders = shaders;
	m_textRenderer.Initialize(device);
	if (!m_constantBuffer.Create(device, sizeof(HudConstants)))
	{
		return false;
	}

	// 濃さ（a）に応じて、下の絵と混ぜる
	D3D11_BLEND_DESC blend{};
	blend.RenderTarget[0].BlendEnable = TRUE;
	blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
	blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	if (FAILED(device->CreateBlendState(&blend, &m_alphaBlendState)))
	{
		return false;
	}

	D3D11_DEPTH_STENCIL_DESC depth{};
	depth.DepthEnable = FALSE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
	if (FAILED(device->CreateDepthStencilState(&depth, &m_depthDisabledState)))
	{
		return false;
	}

	D3D11_RASTERIZER_DESC rasterizer{};
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_NONE;
	rasterizer.DepthClipEnable = TRUE;
	if (FAILED(device->CreateRasterizerState(&rasterizer, &m_rasterizerState)))
	{
		return false;
	}

	D3D11_SAMPLER_DESC sampler{};
	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	return SUCCEEDED(device->CreateSamplerState(&sampler, &m_sampler));
}

void HudRenderer::AddRect(float x, float y, float width, float height, const XMFLOAT4& color, float cornerRadius)
{
	m_quads.push_back({ XMFLOAT4(x, y, width, height), color, cornerRadius, QuadKind::RoundedRect, nullptr,
		XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f), XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f) });
}

void HudRenderer::PrepareText(const std::wstring& text, int fontHeightPx, TextStyle style)
{
	m_textRenderer.GetText(text, fontHeightPx, style);
}

uint32_t HudRenderer::GetCreatedTextImageTotal() const
{
	return m_textRenderer.GetCreatedTotal();
}

uint32_t HudRenderer::GetMaxCreatedTextImagesPerFrame() const
{
	return m_textRenderer.GetMaxCreatedPerFrame();
}

void HudRenderer::ResetTextStats()
{
	m_textRenderer.ResetStats();
}

void HudRenderer::AddText(const std::wstring& text, float x, float y, int fontHeightPx, const XMFLOAT4& color, TextAlign align, TextStyle style)
{
	const TextImage* image = m_textRenderer.GetText(text, fontHeightPx, style);
	if (image == nullptr)
	{
		return;
	}

	const float width = static_cast<float>(image->width);
	const float height = static_cast<float>(image->height);
	float left = x;
	if (align == TextAlign::Center) { left = x - width / 2.0f; }
	if (align == TextAlign::Right) { left = x - width; }

	// 文字がにじまないよう、ちょうどピクセルの位置に置く
	// 文字の画像の余白は、ふち取りのために広げてある。表示の位置は、もとの余白で決めてあるので、広げたぶんだけ左上へずらす
	const float extraPadding = static_cast<float>(TextRenderer::PADDING_PX) - LAYOUT_TEXT_PADDING_PX;
	if (align == TextAlign::Left) { left -= extraPadding; }
	if (align == TextAlign::Right) { left += extraPadding; }
	left = std::floor(left);
	const float top = std::floor(y - extraPadding);

	const XMFLOAT4 noOutline(0.0f, 0.0f, 0.0f, 0.0f);
	const XMFLOAT4 noParams(0.0f, 0.0f, 0.0f, 0.0f);
	const float outlinePx = std::clamp(static_cast<float>(fontHeightPx) * TEXT_OUTLINE_RATIO, TEXT_OUTLINE_MIN_PX, TEXT_OUTLINE_MAX_PX);
	m_quads.push_back({ XMFLOAT4(left + TEXT_SHADOW_OFFSET_PX, top + TEXT_SHADOW_OFFSET_PX, width, height),
		XMFLOAT4(0.0f, 0.0f, 0.0f, color.w * TEXT_SHADOW_ALPHA), 0.0f, QuadKind::Glyphs, image->view.Get(), noOutline, noParams });
	m_quads.push_back({ XMFLOAT4(left, top, width, height), color, 0.0f, QuadKind::Glyphs, image->view.Get(),
		TEXT_OUTLINE_COLOR, XMFLOAT4(outlinePx, 0.0f, 0.0f, 0.0f) });
}

void HudRenderer::AddImage(const ImageTexture& image, float x, float y, float width, float height, const XMFLOAT4& tint)
{
	if (image.view == nullptr)
	{
		return;
	}
	m_quads.push_back({ XMFLOAT4(x, y, width, height), tint, 0.0f, QuadKind::Image, image.view.Get(),
		m_imageOutlineColor, XMFLOAT4(m_imageOutlinePx, 0.0f, 0.0f, 0.0f) });
}

void HudRenderer::SetImageOutline(float outlinePx, const XMFLOAT4& outlineColor)
{
	m_imageOutlinePx = outlinePx;
	m_imageOutlineColor = outlineColor;
}

void HudRenderer::AddPanel(float x, float y, float width, float height, const XMFLOAT4& fill, const XMFLOAT4& border,
	float cornerRadius, float borderPx, float shadowPx)
{
	// 影はシェーダーの中で描くので、影の広がりぶん大きい四角形を渡す
	m_quads.push_back({ XMFLOAT4(x - shadowPx, y - shadowPx, width + shadowPx * 2.0f, height + shadowPx * 2.0f), fill, cornerRadius,
		QuadKind::Panel, nullptr, border, XMFLOAT4(borderPx, shadowPx, PANEL_GRADIENT, 0.0f) });
}

void HudRenderer::AddBar(float x, float y, float width, float height, const XMFLOAT4& color, float cornerRadius)
{
	if (width <= 0.0f)
	{
		return;
	}
	m_quads.push_back({ XMFLOAT4(x, y, width, height), color, cornerRadius, QuadKind::Bar, nullptr,
		XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f), XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f) });
}

void HudRenderer::AddDiamond(float centerX, float centerY, float width, float height, const XMFLOAT4& fill, const XMFLOAT4& border, float borderPx)
{
	m_quads.push_back({ XMFLOAT4(centerX - width / 2.0f, centerY - height / 2.0f, width, height), fill, 0.0f, QuadKind::Diamond, nullptr,
		border, XMFLOAT4(borderPx, 0.0f, 0.0f, 0.0f) });
}

void HudRenderer::AddIcon(int icon, float centerX, float centerY, float size, const XMFLOAT4& color, const XMFLOAT4& outline, float glowStrength)
{
	m_quads.push_back({ XMFLOAT4(centerX - size / 2.0f, centerY - size / 2.0f, size, size), color, 0.0f, QuadKind::Icon, nullptr,
		outline, XMFLOAT4(static_cast<float>(icon), ICON_OUTLINE_WIDTH, glowStrength, 0.0f) });
}

void HudRenderer::AddEdgeGlow(float x, float y, float width, float height, const XMFLOAT4& color, float depthPx)
{
	m_quads.push_back({ XMFLOAT4(x, y, width, height), color, 0.0f, QuadKind::EdgeGlow, nullptr,
		XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f), XMFLOAT4(depthPx, 0.0f, 0.0f, 0.0f) });
}

void HudRenderer::Render(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, uint32_t screenWidth, uint32_t screenHeight)
{
	context->OMSetRenderTargets(1, &target, nullptr);

	D3D11_VIEWPORT viewport{};
	viewport.Width = static_cast<float>(screenWidth);
	viewport.Height = static_cast<float>(screenHeight);
	viewport.MaxDepth = 1.0f;
	context->RSSetViewports(1, &viewport);
	context->RSSetState(m_rasterizerState.Get());
	context->OMSetDepthStencilState(m_depthDisabledState.Get(), 0);
	context->OMSetBlendState(m_alphaBlendState.Get(), nullptr, 0xFFFFFFFF);

	// 四隅は頂点の番号から作るので、頂点データは付けない。4つの頂点を帯のようにつないで四角形にする
	context->IASetInputLayout(nullptr);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	context->VSSetShader(m_shaders->GetVertexShader(HUD_SHADER_FILE, "VSMain"), nullptr, 0);
	context->PSSetShader(m_shaders->GetPixelShader(HUD_SHADER_FILE, "PSMain"), nullptr, 0);

	ID3D11Buffer* buffer = m_constantBuffer.GetBuffer();
	context->VSSetConstantBuffers(0, 1, &buffer);
	context->PSSetConstantBuffers(0, 1, &buffer);
	context->PSSetSamplers(0, 1, m_sampler.GetAddressOf());

	for (const Quad& quad : m_quads)
	{
		HudConstants constants{};
		constants.rect = quad.rect;
		constants.color = quad.color;
		constants.params = XMFLOAT4(quad.cornerRadius, static_cast<float>(quad.kind),
			static_cast<float>(screenWidth), static_cast<float>(screenHeight));
		constants.color2 = quad.color2;
		constants.params2 = quad.params2;
		m_constantBuffer.Update(context, &constants, sizeof(constants));
		context->PSSetShaderResources(0, 1, &quad.texture);

		constexpr UINT QUAD_VERTEX_COUNT = 4;
		context->Draw(QUAD_VERTEX_COUNT, 0);
	}
	m_quads.clear();
	// 描き終わったので、このフレームで使った文字の画像は、もう捨ててよい
	m_textRenderer.EndFrame();

	ID3D11ShaderResourceView* empty = nullptr;
	context->PSSetShaderResources(0, 1, &empty);
	context->OMSetRenderTargets(0, nullptr, nullptr);
	context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
}
