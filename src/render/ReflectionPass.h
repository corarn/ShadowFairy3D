#pragma once
#include <cstdint>
#include <d3d11.h>
#include "render/FullscreenDrawer.h"
#include "render/PostPassInputs.h"
#include "render/RenderTexture.h"
#include "render/RenderWorld.h"

// 映り込み（スクリーンスペース・リフレクション）。ぬれた石畳・水たまり・水面に、まわりの景色（水晶・ランタン・光るもの）を映す。
// 光の計算（Lighting.hlsl）は、空の画像しか映していない。ここで、画面に映っている物そのものを、つるつるの面に映し込む。
// シェーダーは shaders/Reflection.hlsl。
// 重い光線たどりは、画面の縦横半分の大きさで行い（ピクセル数は 4 分の 1）、奥行きを見ながら拡大して足す。
class ReflectionPass
{
public:
	// 途中で使う画像があれば、ここで作る。width・height は画面の大きさ（ピクセル）
	bool Initialize(ID3D11Device* device, uint32_t width, uint32_t height);

	// inputs.color（今の絵）を読んで、結果を target に描く。
	// target は、inputs.color とは別の、画面と同じ大きさの HDR の画像（R16G16B16A16_FLOAT）。必ず画面ぜんたいを描くこと
	void Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target);

private:
	// 半分の大きさで光線をたどった結果（rgb = ぶつかった物の色 × 信じる度合い、a = 信じる度合い。映さないピクセルは -1）
	RenderTexture m_traced;
};
