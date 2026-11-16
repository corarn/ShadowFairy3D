#include "render/VolumetricPass.h"

using namespace DirectX;

namespace
{
	const char* SHADER_FILE = "Volumetric.hlsl";

	// 霧を計算する画像を、画面の何分の1の大きさにするか
	constexpr uint32_t FOG_RESOLUTION_DIVISOR = 2;

	// 谷の霧を使うかどうか（1 = 使う）。今はどの場面でも使う
	constexpr float VALLEY_FOG_ENABLED = 1.0f;
}

bool VolumetricPass::Initialize(ID3D11Device* device, uint32_t width, uint32_t height)
{
	// 霧が受けた光は 1 より明るくなることがあるので、HDR の形式で持つ
	const uint32_t halfWidth = (width + FOG_RESOLUTION_DIVISOR - 1) / FOG_RESOLUTION_DIVISOR;
	const uint32_t halfHeight = (height + FOG_RESOLUTION_DIVISOR - 1) / FOG_RESOLUTION_DIVISOR;
	return m_fogHalf.Create(device, halfWidth, halfHeight, DXGI_FORMAT_R16G16B16A16_FLOAT);
}

void VolumetricPass::Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target)
{
	// シェーダーへ渡す数：半分の大きさの画像の 1 ピクセルの大きさ（uv）、映画っぽさ、谷の霧を使うか
	const float halfTexelX = 1.0f / static_cast<float>(m_fogHalf.GetWidth());
	const float halfTexelY = 1.0f / static_cast<float>(m_fogHalf.GetHeight());
	drawer.SetPassConstants(XMFLOAT4(halfTexelX, halfTexelY, world.GetCinematicAmount(), VALLEY_FOG_ENABLED), XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));

	// 1. 半分の大きさで、霧が受けた光を計算する（t1 = 奥行き, t2 = 影の画像）
	ID3D11ShaderResourceView* scatterSources[] = { nullptr, inputs.depth, inputs.shadowMap };
	drawer.Draw(SHADER_FILE, "PSScatter", m_fogHalf.GetRenderTargetView(), m_fogHalf.GetWidth(), m_fogHalf.GetHeight(), scatterSources, 3);

	// 2. 画面の大きさで、奥行きを見ながら拡大して、今の絵に重ねる（t0 = 今の絵, t1 = 奥行き, t3 = 霧）
	ID3D11ShaderResourceView* compositeSources[] = { inputs.color, inputs.depth, nullptr, m_fogHalf.GetShaderResourceView() };
	drawer.Draw(SHADER_FILE, "PSComposite", target, inputs.width, inputs.height, compositeSources, 4);
}
