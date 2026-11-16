#include "render/VolumetricPass.h"

using namespace DirectX;

namespace
{
	const char* SHADER_FILE = "Volumetric.hlsl";

	// 霧を計算する画像を、画面の何分の1の大きさにするか
	constexpr uint32_t FOG_RESOLUTION_DIVISOR = 4;

	// 谷の霧を使うかどうか（1 = 使う）。今はどの場面でも使う
	constexpr float VALLEY_FOG_ENABLED = 1.0f;
}

bool VolumetricPass::Initialize(ID3D11Device* device, uint32_t width, uint32_t height)
{
	// 霧が受けた光は 1 より明るくなることがあるので、HDR の形式で持つ
	const uint32_t quarterWidth = (width + FOG_RESOLUTION_DIVISOR - 1) / FOG_RESOLUTION_DIVISOR;
	const uint32_t quarterHeight = (height + FOG_RESOLUTION_DIVISOR - 1) / FOG_RESOLUTION_DIVISOR;
	bool isCreated = m_fogQuarter.Create(device, quarterWidth, quarterHeight, DXGI_FORMAT_R16G16B16A16_FLOAT);
	isCreated &= m_fogBlur.Create(device, quarterWidth, quarterHeight, DXGI_FORMAT_R16G16B16A16_FLOAT);
	return isCreated;
}

void VolumetricPass::Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target)
{
	// シェーダーへ渡す数：1/4 の大きさの画像の 1 ピクセルの大きさ（uv）、映画っぽさ、谷の霧を使うか
	const float quarterTexelX = 1.0f / static_cast<float>(m_fogQuarter.GetWidth());
	const float quarterTexelY = 1.0f / static_cast<float>(m_fogQuarter.GetHeight());
	const XMFLOAT4 params0(quarterTexelX, quarterTexelY, world.GetCinematicAmount(), VALLEY_FOG_ENABLED);
	drawer.SetPassConstants(params0, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));

	// 1. 1/4 の大きさで、霧が受けた光を計算する（t1 = 奥行き, t2 = 影の画像）
	ID3D11ShaderResourceView* scatterSources[] = { nullptr, inputs.depth, inputs.shadowMap };
	drawer.Draw(SHADER_FILE, "PSScatter", m_fogQuarter.GetRenderTargetView(), m_fogQuarter.GetWidth(), m_fogQuarter.GetHeight(), scatterSources, 3);

	// 2. 1/4 の大きさのまま、横 → 縦にぼかす（t1 = 奥行き, t3 = 霧）。
	// 歩数が少なく、歩き始めをピクセルごとにずらしているので、そのままだと霧と光のすじに点々・影の境目に市松模様が出る
	ID3D11ShaderResourceView* horizontalSources[] = { nullptr, inputs.depth, nullptr, m_fogQuarter.GetShaderResourceView() };
	drawer.SetPassConstants(params0, XMFLOAT4(quarterTexelX, 0.0f, 0.0f, 0.0f));
	drawer.Draw(SHADER_FILE, "PSBlur", m_fogBlur.GetRenderTargetView(), m_fogBlur.GetWidth(), m_fogBlur.GetHeight(), horizontalSources, 4);

	ID3D11ShaderResourceView* verticalSources[] = { nullptr, inputs.depth, nullptr, m_fogBlur.GetShaderResourceView() };
	drawer.SetPassConstants(params0, XMFLOAT4(0.0f, quarterTexelY, 0.0f, 0.0f));
	drawer.Draw(SHADER_FILE, "PSBlur", m_fogQuarter.GetRenderTargetView(), m_fogQuarter.GetWidth(), m_fogQuarter.GetHeight(), verticalSources, 4);

	// 3. 画面の大きさで、奥行きを見ながら拡大して、今の絵に重ねる（t0 = 今の絵, t1 = 奥行き, t3 = 霧）
	ID3D11ShaderResourceView* compositeSources[] = { inputs.color, inputs.depth, nullptr, m_fogQuarter.GetShaderResourceView() };
	drawer.Draw(SHADER_FILE, "PSComposite", target, inputs.width, inputs.height, compositeSources, 4);
}
