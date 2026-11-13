// 空の色を、立方体の6面の画像に焼き込む。
// 焼き込んだ画像は、物の表面への「空の映り込み」と「空からの明るさ」を読むのに使う（毎ピクセル空を計算し直さなくて済む）。
#include "Common.hlsli"
#include "Sky.hlsli"

cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;	// x = 描いている面の番号（0～5）
	float4 g_passParams1;
};

// 面の番号と、面の中の位置（0～1）から、その点が指している向きを出す（D3D11 の立方体画像の決まりどおり）
float3 CubeDirection(int face, float2 uv)
{
	float2 p = uv * 2.0f - 1.0f;
	p.y = -p.y;
	if (face == 0) { return float3(1.0f, p.y, -p.x); }
	if (face == 1) { return float3(-1.0f, p.y, p.x); }
	if (face == 2) { return float3(p.x, 1.0f, -p.y); }
	if (face == 3) { return float3(p.x, -1.0f, p.y); }
	if (face == 4) { return float3(p.x, p.y, 1.0f); }
	return float3(-p.x, p.y, -1.0f);
}

float4 PSSkyCube(FullscreenOutput input) : SV_Target
{
	const float3 direction = normalize(CubeDirection((int)g_passParams0.x, input.uv));

	// 太陽そのものは入れない。太陽の光は別に計算しているので、入れると二重に明るくなる
	return float4(SkyColor(direction, g_sunDirection.xyz, false), 1.0f);
}
