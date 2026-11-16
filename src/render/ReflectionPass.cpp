#include "render/ReflectionPass.h"
#include <iterator>

using namespace DirectX;

namespace
{
	const char* SHADER_FILE = "Reflection.hlsl";

	// 映り込みの強さ（1 = 物理的に正しい強さ）。本物どおりだと、真上から見た水たまりはほとんど何も映さないので、少し強める。
	// 遊んでいる最中は、猫・敵・予告が見やすいことが最優先なので控えめにし、タイトルやカットシーンでは強くする
	const float TRACED_STRENGTH_GAMEPLAY = 2.5f;
	const float TRACED_STRENGTH_CINEMATIC = 4.0f;

	// 点光源（リング・弾・ランタンの火）の映り込みの強さ
	const float LIGHT_STRENGTH_GAMEPLAY = 3.0f;
	const float LIGHT_STRENGTH_CINEMATIC = 5.0f;

	// 光線をたどる画像を、画面の何分の 1 の大きさにするか
	constexpr uint32_t TRACE_RESOLUTION_DIVISOR = 2;
}

bool ReflectionPass::Initialize(ID3D11Device* device, uint32_t width, uint32_t height)
{
	// 半分の大きさで光線をたどった結果。ぶつかった物の色は 1 より明るいことがあり、信じる度合いの枠に「映さない」の印（-1）を入れるので、小数で持つ
	const uint32_t traceWidth = (width + TRACE_RESOLUTION_DIVISOR - 1) / TRACE_RESOLUTION_DIVISOR;
	const uint32_t traceHeight = (height + TRACE_RESOLUTION_DIVISOR - 1) / TRACE_RESOLUTION_DIVISOR;
	return m_traced.Create(device, traceWidth, traceHeight, DXGI_FORMAT_R16G16B16A16_FLOAT);
}

void ReflectionPass::Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target)
{
	// 映画らしさに合わせて、強さを決める
	const float cinematicAmount = world.GetCinematicAmount();
	const float tracedStrength = TRACED_STRENGTH_GAMEPLAY + (TRACED_STRENGTH_CINEMATIC - TRACED_STRENGTH_GAMEPLAY) * cinematicAmount;
	const float lightStrength = LIGHT_STRENGTH_GAMEPLAY + (LIGHT_STRENGTH_CINEMATIC - LIGHT_STRENGTH_GAMEPLAY) * cinematicAmount;
	const XMFLOAT2 traceTexel(1.0f / static_cast<float>(m_traced.GetWidth()), 1.0f / static_cast<float>(m_traced.GetHeight()));
	drawer.SetPassConstants(XMFLOAT4(tracedStrength, lightStrength, cinematicAmount, 0.0f), XMFLOAT4(traceTexel.x, traceTexel.y, 0.0f, 0.0f));

	// 1. 半分の大きさで光線をたどる（t0 = 今の絵、t1 = 奥行き、t2 = 面の向きとざらつき）
	ID3D11ShaderResourceView* traceSources[] = { inputs.color, inputs.depth, inputs.normalRoughness };
	drawer.Draw(SHADER_FILE, "PSTrace", m_traced.GetRenderTargetView(), m_traced.GetWidth(), m_traced.GetHeight(), traceSources,
		static_cast<uint32_t>(std::size(traceSources)));

	// 2. 画面の大きさで、拡大して足す。
	// t0 = 今の絵、t1 = 奥行き、t2 = 面の向きとざらつき、t3 = 表面の色と金属っぽさ、t4 = 空の画像、
	// t5 = 光の計算が出した「映り込みのくぼみの暗さ」、t6 = 予告で床を暗くする量（どちらも、空を引く量を、光の計算が足した量とそろえるため）、t7 = 半分の大きさで光線をたどった結果
	ID3D11ShaderResourceView* sources[] = { inputs.color, inputs.depth, inputs.normalRoughness, inputs.albedoMetallic, inputs.skyCube,
		inputs.specularOcclusion, inputs.zoneShade, m_traced.GetShaderResourceView() };
	drawer.Draw(SHADER_FILE, "PSMain", target, inputs.width, inputs.height, sources, static_cast<uint32_t>(std::size(sources)));
}
