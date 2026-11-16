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

// NaN（数でない値）か無限大なら true。指数の 8 ビットが全部 1 の数がそれに当たる。
// isnan / isfinite は、シェーダーのコンパイラが「NaN は無い」と見なして消してしまうことがあるので、ビットで調べる
bool IsNotFinite(float3 value)
{
	const uint3 exponentBits = asuint(value) & 0x7F800000u;
	return any(exponentBits == 0x7F800000u);
}

// 長さ 0 のベクトルでも NaN を出さない正規化。長さが 0 でなければ normalize と同じ計算（ビット単位で同じ結果）になる
float3 SafeNormalize(float3 value)
{
	return value * rsqrt(max(dot(value, value), 1.0e-20f));
}

// 敵の予告の範囲の中の床に掛ける明るさ（1 = 変えない）。SceneRenderer::RenderZoneShade が「暗くする量」（0～1）を画像に描き、
// 光の計算が済んだ絵に、この明るさを掛ける（Mesh.hlsl の PSZoneShadeApply）。映り込み（Reflection.hlsl）も、引く空の量をこれでそろえる
static const float ZONE_SHADE_BRIGHTNESS = 0.58f;

// 暗くする量（0～1）から、絵に掛ける明るさを出す
float ZoneShadeFactor(float amount)
{
	return lerp(1.0f, ZONE_SHADE_BRIGHTNESS, amount);
}

// 奥行きの画像の値（0～1）を、カメラからの前向きの距離（m。ビュー空間の z）に直す。透視の行列の逆算
float LinearizeDepth(float depth)
{
	return g_proj._43 / (depth - g_proj._33);
}

// 画面の位置（0～1）と奥行きから、カメラから見た位置（ビュー空間。m）を逆算する。
// ReconstructWorldPosition（4×4 の逆行列を掛けて w で割る）と同じ点を、奥行きを距離に直すだけで出す（距離や、カメラから見た差だけが要る所で使う）。
// 射影は「x = 横 ÷ 奥行き × _11 ＋ _31」（_31・_32 は射影のずらし）なので、それを逆にたどる
float3 ReconstructViewPosition(float2 uv, float depth)
{
	const float viewDepth = LinearizeDepth(depth);
	const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
	const float2 slope = (ndc - float2(g_proj._31, g_proj._32)) / float2(g_proj._11, g_proj._22);
	return float3(slope * viewDepth, viewDepth);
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

// 上と同じだが、フレームごとに模様を変えない版
float InterleavedGradientNoiseStill(float2 pixel)
{
	return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}

// 動くキャラクター（猫・敵・ボス・リング）が写っているピクセルが 1 の画像。G バッファを描いた後、1フレームの間ずっと t13 に付いている
// （SceneRenderer::RenderGBuffer）。後のパスは t0～t7 しか外さないので、付いたままになる。
// Temporal.hlsl にも同じ印を読む g_dynamicMask（t3）があるので、名前を分けてある
Texture2D<float> g_sceneDynamicMask : register(t13);

// 影・SSAO・映り込みで、調べる位置を散らすためのノイズ。uv は、画面ぜんたいでの位置（0～1）。
// 動かない所では、フレームごとに模様を変える（TAA が平均して、ざらつきを消す）。
// 動くキャラクターの上では、模様を変えない（前の絵をあまり混ぜないので、変えると、そのままちらつきに見える）
float InterleavedGradientNoiseForScene(float2 pixel, float2 uv)
{
	const float isDynamic = g_sceneDynamicMask.SampleLevel(g_pointClamp, uv, 0);
	return (isDynamic > 0.5f) ? InterleavedGradientNoiseStill(pixel) : InterleavedGradientNoise(pixel);
}

// G バッファに描いた物の、3D 空間の位置を逆算する（ReconstructWorldPosition の、動く物に対応した版）。
// g_invViewProj はずらし込みの射影の逆行列なので、「ずらして描いた物は、ずらす前の位置 uv - ずらし にある」として逆算する。
// 動く物（印の付いたピクセル）は VSMain でずらしを打ち消して描いてあり、ずらす前の位置 uv そのものにある。
// そのまま逆算すると、ずらしの量だけ位置が毎フレーム揺れる（影・接地の影・輪郭の光・SSR・霧の調べる位置が動く）ので、
// 印の付いた所では、uv にずらし（g_temporalParams.xy。ずらした絵では、物は uv + ずらし に写る）を足してから逆算する
float3 ReconstructSceneWorldPosition(float2 uv, float depth)
{
	const float isDynamic = g_sceneDynamicMask.SampleLevel(g_pointClamp, uv, 0);
	const float2 unjitterOffset = (isDynamic > 0.5f) ? g_temporalParams.xy : float2(0.0f, 0.0f);
	return ReconstructWorldPosition(uv + unjitterOffset, depth);
}

// ReconstructViewPosition の、動く物に対応した版（ReconstructSceneWorldPosition と同じ考え方）
float3 ReconstructSceneViewPosition(float2 uv, float depth)
{
	const float isDynamic = g_sceneDynamicMask.SampleLevel(g_pointClamp, uv, 0);
	const float2 unjitterOffset = (isDynamic > 0.5f) ? g_temporalParams.xy : float2(0.0f, 0.0f);
	return ReconstructViewPosition(uv + unjitterOffset, depth);
}

// ---------- 焼いておいた 3D のノイズを読む ----------
// 起動時に焼いた 3D テクスチャ（TextureBaker::BakeNoiseVolume）。毎フレームの最初に t12 に付け、外さない（ほかのパスは t0～t7 しか使わない）。
// rgba に、細かさの違う 4 段のノイズが入っている。Noise.hlsli の Fbm3 / ValueNoise3 を毎ピクセル計算する代わりに、1 回の読み出しで済ませる
Texture3D g_noiseVolume : register(t12);

// 1 番粗い段（r）の、繰り返しの 1 周ぶんのマスの数（Bake.hlsl の NOISE_VOLUME_CELLS.x）。
// Fbm3(p) の 1 段目と同じく、p が 1 進むと 1 マス進むように、p をこれで割って読む
static const float NOISE_VOLUME_TILE = 8.0f;

// 段の重み（Fbm3 と同じく、1 段細かくなるごとに半分）
float NoiseVolumeOctaves(float4 noise, int octaveCount)
{
	const float4 weights = float4(0.5f, 0.25f, 0.125f, 0.0625f) * float4(octaveCount > 0, octaveCount > 1, octaveCount > 2, octaveCount > 3);
	return dot(noise, weights) / dot(weights, 1.0f);
}

// Fbm3(p, octaveCount) の代わり（octaveCount は 1～4）。縮小版も使うので、遠くでちらつかない
float NoiseVolumeFbm(float3 p, int octaveCount)
{
	return NoiseVolumeOctaves(g_noiseVolume.Sample(g_linearWrap, p / NOISE_VOLUME_TILE), octaveCount);
}

// 同じものを、縮小版を使わずに読む（ループの中など、画面の上の変化から縮小版を選べない所で使う）
float NoiseVolumeFbmLevel0(float3 p, int octaveCount)
{
	return NoiseVolumeOctaves(g_noiseVolume.SampleLevel(g_linearWrap, p / NOISE_VOLUME_TILE, 0.0f), octaveCount);
}

// ValueNoise3(p) の代わり（1 段だけのノイズ）
float NoiseVolumeValue(float3 p)
{
	return g_noiseVolume.Sample(g_linearWrap, p / NOISE_VOLUME_TILE).r;
}

#endif
