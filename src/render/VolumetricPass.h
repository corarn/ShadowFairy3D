#pragma once
#include <cstdint>
#include <d3d11.h>
#include "render/FullscreenDrawer.h"
#include "render/PostPassInputs.h"
#include "render/RenderTexture.h"
#include "render/RenderWorld.h"

// ボリュームフォグ。空気の中の霧が光を受けて見える「光のすじ」（月の光・ランタン・水晶）と、谷にたまる霧を足す。
// シェーダーは shaders/Volumetric.hlsl。
// 霧は細かい形を持たないので、画面の縦横 1/4 の大きさで計算して（ピクセル数は 16 分の 1。半分の大きさで計算していたときより、さらに軽い）、奥行きを見ながら拡大して重ねる。
class VolumetricPass
{
public:
	// 途中で使う画像があれば、ここで作る。width・height は画面の大きさ（ピクセル）
	bool Initialize(ID3D11Device* device, uint32_t width, uint32_t height);

	// inputs.color（今の絵）を読んで、結果を target に描く。
	// target は、inputs.color とは別の、画面と同じ大きさの HDR の画像（R16G16B16A16_FLOAT）。必ず画面ぜんたいを描くこと
	void Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target);

private:
	// 1/4 の大きさの霧の計算結果（rgb = 霧が受けた光, a = 霧の向こうが透けて見える割合）
	RenderTexture m_fogQuarter;
	// 横にぼかした途中の結果（同じ大きさ・同じ形式）。縦にぼかして m_fogQuarter へ戻す
	RenderTexture m_fogBlur;
};
