#include "render/TemporalPass.h"

using namespace DirectX;

namespace
{
	const char* SHADER_FILE = "Temporal.hlsl";

	// 止まっているときに、新しい絵を混ぜる割合。小さいほどよく平均されてざらつきが消えるが、変化への追いつきが遅くなる
	const float BLEND_STILL = 0.1f;

	// 動いているとき・履歴を大きく押し込んだときの割合。大きいほど、ぼやけと尾引きが出にくい
	const float BLEND_MOVING = 0.25f;

	// 割合を BLEND_MOVING へ近づけきる動きの大きさ（1フレームに何ピクセル動いたか）
	const float MOTION_PIXELS_FOR_MOVING = 6.0f;

	// 履歴の明るさを、これだけ以上押し込んだ所は、BLEND_MOVING まで新しい絵を強める（明るさを押さえた空間での差）
	const float CLIPPED_LUMA_FOR_MOVING = 0.15f;

	// 履歴を押し込む色の範囲の広さ（まわり 3×3 の標準偏差の何倍か）。小さいほど尾引きは減るが、ちらつきが残る
	const float COLOR_BOX_SCALE = 1.25f;

	// 動くキャラクター（猫・敵・ボス・リング）が写っている所で、新しい絵を混ぜる割合。
	// 大きいほど動いたときにぼやけないが、毎フレーム変わるノイズ（影のふち・SSAO）がそのまま出てちらつく
	const float BLEND_DYNAMIC = 0.9f;

	// 動くキャラクターの所で、履歴を押し込む色の範囲の広さ（標準偏差の何倍か）。狭くして、前の位置の色（残像）を残さない
	const float DYNAMIC_BOX_SCALE = 1.0f;

	const uint32_t SOURCE_COUNT = 6;
}

bool TemporalPass::Initialize(ID3D11Device* device, uint32_t width, uint32_t height)
{
	m_hasHistory = false;
	m_writeIndex = 0;

	// 光るものを描くときのブレンド。色は足し算（重なるほど明るい）、印は大きいほう（どの光の印も消さない）
	D3D11_BLEND_DESC blend{};
	blend.IndependentBlendEnable = TRUE;
	blend.RenderTarget[0].BlendEnable = TRUE;
	blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
	blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	blend.RenderTarget[1] = blend.RenderTarget[0];
	blend.RenderTarget[1].BlendOp = D3D11_BLEND_OP_MAX;
	blend.RenderTarget[1].BlendOpAlpha = D3D11_BLEND_OP_MAX;
	blend.RenderTarget[2] = blend.RenderTarget[1];
	if (FAILED(device->CreateBlendState(&blend, &m_glowBlendState)))
	{
		return false;
	}

	return m_history[0].Create(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT)
		&& m_history[1].Create(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT)
		&& m_glowMask.Create(device, width, height, DXGI_FORMAT_R16_FLOAT)
		&& m_staticGlowMask.Create(device, width, height, DXGI_FORMAT_R16_FLOAT);
}

ID3D11RenderTargetView* TemporalPass::GetGlowMaskTarget() const
{
	return m_glowMask.GetRenderTargetView();
}

ID3D11RenderTargetView* TemporalPass::GetStaticGlowMaskTarget() const
{
	return m_staticGlowMask.GetRenderTargetView();
}

const RenderTexture& TemporalPass::GetGlowMask() const
{
	return m_glowMask;
}

ID3D11BlendState* TemporalPass::GetGlowBlendState() const
{
	return m_glowBlendState.Get();
}

ID3D11ShaderResourceView* TemporalPass::Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world)
{
	(void)world;
	const uint32_t readIndex = 1 - m_writeIndex;
	RenderTexture& writeTexture = m_history[m_writeIndex];

	drawer.SetPassConstants(
		XMFLOAT4(BLEND_STILL, BLEND_MOVING, m_hasHistory ? 1.0f : 0.0f, COLOR_BOX_SCALE),
		XMFLOAT4(MOTION_PIXELS_FOR_MOVING, CLIPPED_LUMA_FOR_MOVING, BLEND_DYNAMIC, DYNAMIC_BOX_SCALE));

	// t0 = 今の絵、t1 = 奥行き、t2 = 前のフレームまでの履歴、t3 = 動くキャラクターの印、t4 = 動く光るものの印、t5 = 舞台の光るものの印
	ID3D11ShaderResourceView* sources[SOURCE_COUNT] = { inputs.color, inputs.depth, m_history[readIndex].GetShaderResourceView(), inputs.dynamicMask,
		m_glowMask.GetShaderResourceView(), m_staticGlowMask.GetShaderResourceView() };
	drawer.Draw(SHADER_FILE, "PSMain", writeTexture.GetRenderTargetView(), inputs.width, inputs.height, sources, SOURCE_COUNT);

	// 結果は履歴として残し、後のパス（ブルーム・トーンマップ）も同じ画像を読む
	m_writeIndex = readIndex;
	m_hasHistory = true;
	return writeTexture.GetShaderResourceView();
}

void TemporalPass::ResetHistory()
{
	m_hasHistory = false;
}
