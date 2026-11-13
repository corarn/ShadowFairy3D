// 画面の上に重ねる表示（HP のゲージ・文字・暗い幕）を描く。
// 四角形1枚ごとに、位置・大きさ・色を C++ から受け取る。頂点データは使わず、頂点の番号から四隅を作る。
#pragma pack_matrix(row_major)

// HudRenderer.h の HudConstants と同じ並びにすること
cbuffer HudConstants : register(b0)
{
	float4 g_rect;		// xy = 左上の位置, zw = 大きさ（どちらもピクセル）
	float4 g_color;		// rgb = 色, a = 濃さ
	float4 g_params;	// x = 角の丸みの半径（ピクセル）, y = 塗り方（0 = 四角形, 1 = 文字, 2 = 色つきの画像）, zw = 画面の大きさ
};

Texture2D g_texture : register(t0);
SamplerState g_sampler : register(s0);

struct HudOutput
{
	float4 svPosition : SV_Position;
	float2 uv : TEXCOORD0;
};

HudOutput VSMain(uint vertexId : SV_VertexID)
{
	HudOutput output;
	output.uv = float2(vertexId & 1, vertexId >> 1);

	// ピクセルの位置（左上が原点、下向きが＋）を、画面の -1～1（上向きが＋）に直す
	const float2 pixel = g_rect.xy + output.uv * g_rect.zw;
	output.svPosition = float4(pixel / g_params.zw * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
	return output;
}

float4 PSMain(HudOutput input) : SV_Target
{
	if (g_params.y > 1.5f)
	{
		// 色つきの画像。画像の色に C++ から渡された色を掛ける（白ならそのまま、赤なら赤みがかる）
		const float4 texel = g_texture.Sample(g_sampler, input.uv);
		return float4(texel.rgb * g_color.rgb, texel.a * g_color.a);
	}
	if (g_params.y > 0.5f)
	{
		// 文字の画像は「どれだけ塗るか」だけを持っている。色は C++ から渡されたものを使う
		const float coverage = g_texture.Sample(g_sampler, input.uv).r;
		return float4(g_color.rgb, g_color.a * coverage);
	}

	// 角の丸い四角形。四角形のふちまでの距離を計算して、ふちの1ピクセルだけなめらかにぼかす
	const float2 halfSize = g_rect.zw * 0.5f;
	const float2 fromCenter = (input.uv - 0.5f) * g_rect.zw;
	const float cornerRadius = min(g_params.x, min(halfSize.x, halfSize.y));
	const float2 outside = abs(fromCenter) - halfSize + cornerRadius;
	const float edgeDistance = length(max(outside, 0.0f)) + min(max(outside.x, outside.y), 0.0f) - cornerRadius;
	return float4(g_color.rgb, g_color.a * saturate(0.5f - edgeDistance));
}
