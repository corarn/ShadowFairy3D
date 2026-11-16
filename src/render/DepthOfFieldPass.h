#pragma once
#include <cstdint>
#include <d3d11.h>
#include "render/FullscreenDrawer.h"
#include "render/PostPassInputs.h"
#include "render/RenderTexture.h"
#include "render/RenderWorld.h"

// 被写界深度（ピントのぼけ）。ピントを合わせた所（RenderWorld::GetFocusPoint）はくっきり、そこから離れるほど、ぼかす。
// ぼかす強さは RenderWorld::GetCinematicAmount（0 = 遊んでいる最中、1 = タイトルやカットシーン）で変える。
// 遊んでいる最中は、猫・敵・予告が見づらくならないことが最優先。
// シェーダーは shaders/DepthOfField.hlsl。
//
// 手順（4回描く）：
//   1. 半分の大きさへ縮める。そのとき、1ピクセルごとの「ぼけの円の大きさ（CoC = Circle of Confusion）」も計算して a に入れる
//   2. 半分の大きさのまま、円の形にサンプルを集めてぼかす（明るい点は、そのまま丸い玉ぼけになる）
//   2.5. ぼかした絵に残るざらつきを、となりのピクセルとならして消す
//   3. 元の大きさの絵と、ぼかした絵を、ぼけの大きさに応じて混ぜる（ピントの合った所は元の絵のまま）
class DepthOfFieldPass
{
public:
	// 途中で使う画像（半分の大きさ 2 枚）を作る。width・height は画面の大きさ（ピクセル）
	bool Initialize(ID3D11Device* device, uint32_t width, uint32_t height);

	// inputs.color（今の絵）を読んで、結果を target に描く。
	// target は、inputs.color とは別の、画面と同じ大きさの HDR の画像（R16G16B16A16_FLOAT）。必ず画面ぜんたいを描くこと
	void Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target);

private:
	// 1. で作る、半分の大きさの絵（rgb = 色、a = 符号付きのぼけの大きさ。マイナスが手前のぼけ）
	RenderTexture m_halfColorCoc;

	// 2. で作る、ぼかした絵（rgb = 色、a = 手前のぼけが、そのピクセルをどれだけ覆っているか）
	RenderTexture m_halfBlurred;

	// 2.5. で作る、ざらつきをならした絵（中身の意味は m_halfBlurred と同じ）
	RenderTexture m_halfFilled;
};
