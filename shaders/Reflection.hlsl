// 映り込み（スクリーンスペース・リフレクション）。ぬれた石畳・水たまり・水面に、まわりの景色（水晶・ランタン・光るもの）を映す。
// 光の計算（Lighting.hlsl）は、空の画像しか映していない。ここで、画面に映っている物そのものを、つるつるの面に映し込む。
#include "Common.hlsli"

// FullscreenDrawer::SetPassConstants で渡す数値。8 つの数の意味は、このパスの中で決めてよい
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;
	float4 g_passParams1;
};

// 今の絵（HDR）
Texture2D g_color : register(t0);

float4 PSMain(FullscreenOutput input) : SV_Target
{
	// まだ何もしない：今の絵を、そのまま返す
	return g_color.SampleLevel(g_pointClamp, input.uv, 0);
}
