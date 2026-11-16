// 全部のシェーダーが共通で使う定数と関数。
// C++ 側（DirectXMath）と同じ「行ベクトル × 行列」の並びで計算するため、行列は行優先で受け取る。
#pragma pack_matrix(row_major)

#ifndef COMMON_HLSLI
#define COMMON_HLSLI

#define MAX_POINT_LIGHTS 16

static const float PI = 3.14159265f;

// SceneRenderer.h の FrameConstants と同じ並びにすること
cbuffer FrameConstants : register(b0)
{
	float4x4 g_view;
	float4x4 g_proj;
	float4x4 g_viewProj;
	float4x4 g_invViewProj;
	float4x4 g_shadowViewProj;
	float4 g_cameraPos;			// xyz = カメラの位置, w = 時間（秒）
	float4 g_sunDirection;		// xyz = 太陽のある向き, w = 影の画像の1ピクセルの大きさ（m）
	float4 g_sunColor;			// rgb = 太陽（夜は月）の色（明るさ込み）, a = 1 なら夜
	float4 g_screenSize;		// xy = 画面の大きさ, zw = 1 ÷ 画面の大きさ
	float4 g_fogParams;			// x = 霧の濃さ, y = 高さで薄くなる速さ, z = 霧が始まる距離
	float4 g_misc;				// x = 確認用の表示番号, y = 露出, z = 点光源の数, w = 空の画像の縮小版の枚数
	float4 g_lightPosRadius[MAX_POINT_LIGHTS];	// xyz = 位置, w = 届く距離
	float4 g_lightColor[MAX_POINT_LIGHTS];		// rgb = 色（明るさ込み）
	float4x4 g_previousViewProj;	// 前のフレームの viewProj（ずらし無し）。時間方向のアンチエイリアス（TAA）で、前の絵のどこにあったかを調べる
	float4 g_temporalParams;		// xy = 今のフレームの射影のずらし（画面の 0～1 の単位。y は下向き）, z = フレーム番号（0～63 で回る）, w = 1 なら TAA が入
};

SamplerState g_linearWrap : register(s0);
SamplerState g_linearClamp : register(s1);
SamplerState g_pointClamp : register(s2);
SamplerComparisonState g_shadowSampler : register(s3);

struct FullscreenOutput
{
	float4 svPosition : SV_Position;
	float2 uv : TEXCOORD0;
};

// 画面の位置（0～1）と奥行きから、3D 空間の位置を逆算する
float3 ReconstructWorldPosition(float2 uv, float depth)
{
	const float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f);
	const float4 world = mul(clip, g_invViewProj);
	return world.xyz / world.w;
}

// 明るさ（人の目の感じ方に合わせた重み付け）
float Luminance(float3 color)
{
	return dot(color, float3(0.2126f, 0.7152f, 0.0722f));
}

// 画面の位置から、毎ピクセル違う 0～1 の値を作る（影やAOのサンプル位置を散らして、縞を目立たなくする）。
// フレームごとに模様をずらす（TAA が何フレームぶんかを平均して、ざらつきを消す）。TAA が切のときはフレーム番号が 0 のままなので、模様は動かない
float InterleavedGradientNoise(float2 pixel)
{
	pixel += 5.588238f * g_temporalParams.z;
	return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}

#endif
