// 被写界深度（ピントのぼけ）。ピントを合わせた所（RenderWorld::GetFocusPoint）はくっきり、そこから離れるほど、ぼかす。
// ぼかす強さは RenderWorld::GetCinematicAmount（0 = 遊んでいる最中、1 = タイトルやカットシーン）で変える。
// 遊んでいる最中は、猫・敵・予告が見づらくならないことが最優先。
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
