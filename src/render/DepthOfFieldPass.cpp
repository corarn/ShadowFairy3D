#include "render/DepthOfFieldPass.h"
#include <algorithm>
#include <DirectXMath.h>

using namespace DirectX;

namespace
{
	const char* SHADER_FILE = "DepthOfField.hlsl";

	// 途中の画像は、画面の半分の大きさ（ぼかす計算の重さを 1/4 にするため）
	const uint32_t HALF_DIVISOR = 2;

	// --- タイトル・カットシーン（GetCinematicAmount = 1）のぼけ。大きさは、半分の画像のピクセル数で表した「ぼけの円の半径」 ---
	// 遠くの、いちばん大きいぼけ。720p の元の絵に直すと約 22 ピクセル。明るい点が、はっきり丸い玉に見える大きさ
	const float CINEMATIC_MAX_FAR_COC = 11.0f;
	// 手前の、いちばん大きいぼけ（奥より小さめ。手前の猫が溶けて見えないように）
	const float CINEMATIC_MAX_NEAR_COC = 6.0f;

	// --- 遊んでいる最中（GetCinematicAmount = 0）のぼけ ---
	// 広場の外の遠い背景だけを、控えめにぼかす
	const float GAMEPLAY_MAX_FAR_COC = 2.5f;
	// 広場の中心（原点）から、横にこの距離（m）までは、まったくぼかさない。
	// 広場の半径 11 m と、手すりの上に乗る敵（手すりの際）の余裕を足した。
	// （17 m だと、手すりのすぐ外の花・水晶・ランタンが、遊ぶカメラから 20～30 m しか離れておらず、くっきりのまま遊ぶ場所と競っていた）
	const float GAMEPLAY_SHARP_RADIUS = 12.5f;
}

bool DepthOfFieldPass::Initialize(ID3D11Device* device, uint32_t width, uint32_t height)
{
	// 半分の大きさ（奇数のときは切り上げ）の HDR 画像を 2 枚作る
	const uint32_t halfWidth = std::max((width + 1) / HALF_DIVISOR, 1u);
	const uint32_t halfHeight = std::max((height + 1) / HALF_DIVISOR, 1u);
	return m_halfColorCoc.Create(device, halfWidth, halfHeight, DXGI_FORMAT_R16G16B16A16_FLOAT)
		&& m_halfBlurred.Create(device, halfWidth, halfHeight, DXGI_FORMAT_R16G16B16A16_FLOAT)
		&& m_halfFilled.Create(device, halfWidth, halfHeight, DXGI_FORMAT_R16G16B16A16_FLOAT);
}

void DepthOfFieldPass::Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target)
{
	// シェーダーへ渡す数値。3 回の描画で同じものを使う
	// params0: xyz = ピントを合わせる 3D の点, w = 映画らしさ（0～1）
	// params1: x = 遠くのぼけの最大（映画）, y = 手前のぼけの最大（映画）, z = 遠くのぼけの最大（遊び）, w = 遊びでくっきりのまま残す半径（m）
	const XMFLOAT3 focusPoint = world.GetFocusPoint();
	const float cinematicAmount = std::min(std::max(world.GetCinematicAmount(), 0.0f), 1.0f);
	const XMFLOAT4 params0(focusPoint.x, focusPoint.y, focusPoint.z, cinematicAmount);
	// 遊んでいる最中の背景のぼけは、場面が「ぼかさない」と言っていれば 0 にする（舞台ぜんたいを遠くから見るカメラ）
	const float backgroundBlurAmount = std::min(std::max(world.GetBackgroundBlurAmount(), 0.0f), 1.0f);
	const XMFLOAT4 params1(CINEMATIC_MAX_FAR_COC, CINEMATIC_MAX_NEAR_COC, GAMEPLAY_MAX_FAR_COC * backgroundBlurAmount, GAMEPLAY_SHARP_RADIUS);
	drawer.SetPassConstants(params0, params1);

	const uint32_t halfWidth = m_halfColorCoc.GetWidth();
	const uint32_t halfHeight = m_halfColorCoc.GetHeight();

	// 1. 半分の大きさへ縮めながら、ぼけの大きさ（CoC）を計算する
	ID3D11ShaderResourceView* downsampleSources[] = { inputs.color, inputs.depth };
	drawer.Draw(SHADER_FILE, "PSDownsample", m_halfColorCoc.GetRenderTargetView(), halfWidth, halfHeight, downsampleSources, 2);

	// 2. 半分の大きさのまま、円の形にサンプルを集めてぼかす
	ID3D11ShaderResourceView* gatherSources[] = { m_halfColorCoc.GetShaderResourceView() };
	drawer.Draw(SHADER_FILE, "PSGather", m_halfBlurred.GetRenderTargetView(), halfWidth, halfHeight, gatherSources, 1);

	// 2.5. ぼかした絵に残るざらつきを、となりのピクセルとならして消す（t0 = 1. の絵、t1 は使わない、t2 = 2. の絵）
	ID3D11ShaderResourceView* fillSources[] = { m_halfColorCoc.GetShaderResourceView(), nullptr, m_halfBlurred.GetShaderResourceView() };
	drawer.Draw(SHADER_FILE, "PSFill", m_halfFilled.GetRenderTargetView(), halfWidth, halfHeight, fillSources, 3);

	// 3. 元の大きさの絵と、ぼかした絵を混ぜる（ピントの合った所は元の絵のまま）
	ID3D11ShaderResourceView* compositeSources[] = { inputs.color, inputs.depth, m_halfFilled.GetShaderResourceView() };
	drawer.Draw(SHADER_FILE, "PSComposite", target, inputs.width, inputs.height, compositeSources, 3);
}
