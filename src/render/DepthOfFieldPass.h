#pragma once
#include <cstdint>
#include <d3d11.h>
#include "render/FullscreenDrawer.h"
#include "render/PostPassInputs.h"
#include "render/RenderWorld.h"

// 被写界深度（ピントのぼけ）。ピントを合わせた所（RenderWorld::GetFocusPoint）はくっきり、そこから離れるほど、ぼかす。
// ぼかす強さは RenderWorld::GetCinematicAmount（0 = 遊んでいる最中、1 = タイトルやカットシーン）で変える。
// 遊んでいる最中は、猫・敵・予告が見づらくならないことが最優先。
// シェーダーは shaders/DepthOfField.hlsl。
class DepthOfFieldPass
{
public:
	// 途中で使う画像があれば、ここで作る。width・height は画面の大きさ（ピクセル）
	bool Initialize(ID3D11Device* device, uint32_t width, uint32_t height);

	// inputs.color（今の絵）を読んで、結果を target に描く。
	// target は、inputs.color とは別の、画面と同じ大きさの HDR の画像（R16G16B16A16_FLOAT）。必ず画面ぜんたいを描くこと
	void Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target);
};
