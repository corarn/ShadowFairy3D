// ボリュームフォグ。空気の中の霧が光を受けて見える「光のすじ」（月の光・ランタン・水晶）と、谷にたまる霧を足す。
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
