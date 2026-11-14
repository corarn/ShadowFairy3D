#pragma once
#include <cstdint>
#include <d3d11.h>
#include "render/FullscreenDrawer.h"
#include "render/PostPassInputs.h"
#include "render/RenderWorld.h"

// ボリュームフォグ。空気の中の霧が光を受けて見える「光のすじ」（月の光・ランタン・水晶）と、谷にたまる霧を足す。
// シェーダーは shaders/Volumetric.hlsl。
class VolumetricPass
{
public:
	// 途中で使う画像があれば、ここで作る。width・height は画面の大きさ（ピクセル）
	bool Initialize(ID3D11Device* device, uint32_t width, uint32_t height);

	// inputs.color（今の絵）を読んで、結果を target に描く。
	// target は、inputs.color とは別の、画面と同じ大きさの HDR の画像（R16G16B16A16_FLOAT）。必ず画面ぜんたいを描くこと
	void Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target);
};
