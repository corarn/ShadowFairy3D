// G バッファ（表面の情報）を読んで、画面の1ピクセルごとに光の計算をする。
// 物理ベース（PBR）：ざらつきと金属っぽさから、光の跳ね返り方を現実に近い式で計算する。
#include "Common.hlsli"
#include "Sky.hlsli"

Texture2D g_albedoMetallic : register(t0);
Texture2D g_normalRoughness : register(t1);
Texture2D g_emissiveOcclusion : register(t2);
Texture2D g_depth : register(t3);
Texture2D g_shadowMap : register(t4);
TextureCube g_skyCube : register(t5);
Texture2D g_ambientOcclusion : register(t6);
// 動くキャラクター（猫・敵・ボス・リング）だけの影の地図。t7 は月から見た地図（g_shadowViewProj で読む）、t8 は真上から見た地図
Texture2D g_characterShadowMap : register(t7);
Texture2D g_characterGroundMap : register(t8);

// SceneRenderer.h の CharacterShadowConstants と同じ並びにすること
cbuffer CharacterShadowConstants : register(b3)
{
	float4x4 g_characterGroundViewProj;	// 真上から見た地図の、ビュー × 射影
	float4 g_characterShadowParams;		// x = 月から見た地図の1ピクセルの大きさ（m）, y = 真上の地図の1ピクセルの大きさ（m）, z = 真上の地図の奥行き 0～1 が何 m か
};

// --- 光の跳ね返りの式（Cook-Torrance）---

// 表面の細かい凹凸のうち、ちょうど光を目のほうへ跳ね返す向きの面がどれだけあるか（GGX）
float DistributionGGX(float nDotH, float roughness)
{
	const float a = roughness * roughness;
	const float a2 = a * a;
	const float d = nDotH * nDotH * (a2 - 1.0f) + 1.0f;
	return a2 / (PI * d * d);
}

// 凹凸どうしが影になって、光がさえぎられる割合
float VisibilitySmith(float nDotV, float nDotL, float roughness)
{
	const float a = roughness * roughness;
	const float visibilityV = nDotL * (nDotV * (1.0f - a) + a);
	const float visibilityL = nDotV * (nDotL * (1.0f - a) + a);
	return 0.5f / max(visibilityV + visibilityL, 0.0001f);
}

// 浅い角度で見るほど、よく反射する（フレネル）
float3 FresnelSchlick(float cosine, float3 f0)
{
	return f0 + (1.0f - f0) * pow(1.0f - cosine, 5.0f);
}

// 映り込み（鏡のような反射）の強さの上限。
// 月（太陽）は舞台ぜんたいを照らす強い光なので、低くする（ぬれた床に、白く飛んだ楕円ができるのを防ぐ。やわらかい照り返しは残る）。
// 点光源（リング・弾・ランタン）は、きらっと光るほうが気持ちいいので、高いままにする
static const float MAX_SUN_SPECULAR = 0.3f;
static const float MAX_POINT_SPECULAR = 3.0f;

// 1つの光から来た光が、目のほうへどれだけ跳ね返るか
float3 EvaluateLight(float3 normal, float3 viewDirection, float3 lightDirection, float3 diffuseColor, float3 f0, float roughness, float maxSpecular)
{
	const float3 halfVector = SafeNormalize(viewDirection + lightDirection);
	const float nDotL = saturate(dot(normal, lightDirection));
	const float nDotV = max(dot(normal, viewDirection), 0.0001f);
	const float nDotH = saturate(dot(normal, halfVector));
	const float vDotH = saturate(dot(viewDirection, halfVector));

	const float3 fresnel = FresnelSchlick(vDotH, f0);
	// つるつるの面（水たまり・金属）は、光の映り込みの強さが何千倍にもなる。そのままだと白い点や楕円になって飛ぶので、上限を付ける
	const float3 specular = min(DistributionGGX(nDotH, roughness) * VisibilitySmith(nDotV, nDotL, roughness) * fresnel, maxSpecular);
	const float3 diffuse = diffuseColor / PI;
	return (diffuse + specular) * nDotL;
}

// --- 影 ---

static const float2 POISSON_DISK[16] =
{
	float2(-0.94201624f, -0.39906216f), float2(0.94558609f, -0.76890725f), float2(-0.09418410f, -0.92938870f), float2(0.34495938f, 0.29387760f),
	float2(-0.91588581f, 0.45771432f), float2(-0.81544232f, -0.87912464f), float2(-0.38277543f, 0.27676845f), float2(0.97484398f, 0.75648379f),
	float2(0.44323325f, -0.97511554f), float2(0.53742981f, -0.47373420f), float2(-0.26496911f, -0.41893023f), float2(0.79197514f, 0.19090188f),
	float2(-0.24188840f, 0.99706507f), float2(-0.81409955f, 0.91437590f), float2(0.19984126f, 0.78641367f), float2(0.14383161f, -0.14100790f)
};

// 影の比べ方の、奥行きのずらし（0～1 の奥行きで）。面そのものが自分の影に入る縞を防ぐ
static const float SHADOW_DEPTH_BIAS = 0.0006f;
// 光をさえぎる物を探す数と、探す広さ（影の画像のピクセル数）
static const int SHADOW_BLOCKER_SAMPLE_COUNT = 8;
static const float SHADOW_BLOCKER_SEARCH_TEXELS = 12.0f;
// 月の見かけの大きさ（落とす物から 1m 離れるごとに、影のふちが何 m ぼけるか）。
// 本物の月は 0.009 ほどだが、雲や霧で光が散っている夜らしさを出すため、少し大きめにする
static const float SHADOW_LIGHT_SIZE = 0.035f;
// ふちのぼかしの、いちばん細いときと太いとき（影の画像のピクセル数）
static const float SHADOW_MIN_FILTER_TEXELS = 1.5f;
static const float SHADOW_MAX_FILTER_TEXELS = 12.0f;
// 影の画像のふちから、この割合の幅で「影なし」へ戻していく
static const float SHADOW_EDGE_FADE_UV = 0.05f;

// キャラクターが月の光で落とす影。浮いている猫の影は、足元から斜めに離れた所に落ちる（物理としては正しい）が、
// 濃いと、敵や穴に見えて「猫がどこにいるか」の読みを邪魔する。舞台の物（手すり・柱）の影より薄く、やわらかくする。
// CHARACTER_SHADOW_ON_STAGE は床や舞台に落ちる影の濃さ（1 = 舞台の影と同じ）。キャラクターの体の上に落ちる影は、立体感のため元の濃さのまま
static const float CHARACTER_SHADOW_ON_STAGE = 0.55f;
// ふちのぼかしの半径（m）。舞台の影のいちばん広いぼかしより、少し広い
static const float CHARACTER_SHADOW_SOFTNESS = 0.16f;
static const int CHARACTER_SHADOW_SAMPLE_COUNT = 8;

// キャラクターの真下に落とす、丸いやわらかい影（真上から見た地図を、ぼかして読む）。
// 浮いている猫でも「真下はここ」と分かるようにする。足元の輪（紫・水色）を汚さないよう、真っ黒にはしない
static const float GROUND_SHADOW_STRENGTH = 0.5f;
// ぼかしの半径（m）。猫の体の幅（約 0.6 m）に足して、丸く見える広さ
static const float GROUND_SHADOW_RADIUS = 0.35f;
static const int GROUND_SHADOW_SAMPLE_COUNT = 12;
// 面からこの高さ（m）までの物は数えない（キャラクター自身の、床に接した所の誤差）
static const float GROUND_SHADOW_MIN_HEIGHT = 0.03f;
// 床からの高さ（m）がこの間で、影を薄くして消す（高く飛んでいる物の影は出さない）
static const float GROUND_SHADOW_FADE_START = 1.2f;
static const float GROUND_SHADOW_FADE_END = 3.5f;
// 上を向いた面（床・段の上）だけに落とす。面の上向きの成分がこの間で、0 から 1 へ
static const float GROUND_SHADOW_NORMAL_START = 0.4f;
static const float GROUND_SHADOW_NORMAL_END = 0.8f;

// コンタクトシャドウ：たどる長さ（m）・回数・面から浮かせる量（m）・数える厚み（m）・濃さ
static const float CONTACT_SHADOW_LENGTH = 0.35f;
// （回数は 12 → 6 に減らした。たどり始めの位置はピクセルごと・フレームごとにずれるので、粗くなったぶんは TAA で平均される。
//   1080p で光の計算が約 0.18 ms 軽くなり、足元の影の見た目はほぼ変わらなかった）
static const int CONTACT_SHADOW_STEP_COUNT = 6;
static const float CONTACT_SHADOW_START_OFFSET = 0.02f;
static const float CONTACT_SHADOW_MIN_GAP = 0.015f;
static const float CONTACT_SHADOW_THICKNESS = 0.25f;
static const float CONTACT_SHADOW_STRENGTH = 0.85f;
// カメラからこの距離（m）の間で、コンタクトシャドウを弱めて消す
static const float CONTACT_SHADOW_FADE_START = 18.0f;
static const float CONTACT_SHADOW_FADE_END = 35.0f;

// リムライト：輪郭を探すずらし幅（画面のピクセル）・後ろとの段差がどれだけあれば輪郭か（m）・ふちの細さ
static const float RIM_SCREEN_OFFSET_PX = 5.0f;
static const float RIM_MIN_DEPTH_STEP = 0.15f;
static const float RIM_MAX_DEPTH_STEP = 0.8f;
static const float RIM_FRESNEL_POWER = 1.5f;
// カメラからこの距離（m）の間で、リムライトを弱めて消す
static const float RIM_FADE_START = 30.0f;
static const float RIM_FADE_END = 45.0f;
// リムライトの色と明るさ（月の青白い光）。黒猫が暗い床に埋もれないための光なので、表面の色にはあまりよらない
static const float3 RIM_COLOR = float3(0.90f, 1.05f, 2.00f);
// 月の影に入っている所でも、この割合はふちの光を残す（まわりの空からの光のふちとして）
static const float RIM_SHADOWED_AMOUNT = 0.45f;
// ふちの光は、月のほうを向いたふちで強く、反対側では弱くする（ぐるりと同じ太さで光ると、シールの縁取りのように見えるため）。
// RIM_MOON_WRAP は「月に対して真横を向いた面」にどれだけ光を回り込ませるか、RIM_FAR_SIDE_AMOUNT は反対側に残す割合
// （0 にすると、黒猫の月と反対側のふちが暗い床に溶けるので、少し残す）
static const float RIM_MOON_WRAP = 0.6f;
static const float RIM_FAR_SIDE_AMOUNT = 0.45f;
// 輪郭を探すずらし幅（RIM_SCREEN_OFFSET_PX）は、この高さ（ピクセル）の画面で合わせた値。
// 画面が大きいときは同じ割合で広げて、ふちの太さが解像度で変わらないようにする
static const float RIM_REFERENCE_SCREEN_HEIGHT = 720.0f;

// 夜の環境光：上（空）は青紫、下（石畳からの照り返し）は暖かい灰色。空の画像の明るさに掛ける色の傾き
static const float3 AMBIENT_SKY_TINT = float3(0.85f, 0.90f, 1.25f);
static const float3 AMBIENT_GROUND_TINT = float3(1.15f, 1.0f, 0.85f);
// 下向きの面の暗さ（照り返しは、空からの光より弱い）
static const float AMBIENT_GROUND_LEVEL = 0.55f;

// 点光源の光る玉の大きさ（m）。0 の点だと、すぐ近くの面だけが白く飛ぶので、大きさのある玉として計算する
static const float POINT_LIGHT_SOURCE_RADIUS = 0.2f;

// 太陽から見てこの点が隠れていなければ 1、隠れていれば 0。
// 影を落とす物までの距離を先に調べ、近ければくっきり・遠ければぼかす（PCSS：ふちのやわらかさが変わる影）
float SampleSunShadow(float3 worldPosition, float3 normal, float2 pixel)
{
	// 面から少し浮かせた点で調べる。面そのものが自分の影に入ってしまう縞模様を防ぐため
	const float texelWorldSize = g_sunDirection.w;
	const float3 offsetPosition = worldPosition + normal * texelWorldSize * 2.5f;
	const float4 shadowClip = mul(float4(offsetPosition, 1.0f), g_shadowViewProj);
	const float2 shadowUv = float2(shadowClip.x * 0.5f + 0.5f, 0.5f - shadowClip.y * 0.5f);
	if (any(shadowUv < 0.0f) || any(shadowUv > 1.0f) || shadowClip.z > 1.0f)
	{
		return 1.0f;
	}

	float width;
	float height;
	g_shadowMap.GetDimensions(width, height);
	const float2 texelSize = 1.0f / float2(width, height);
	const float receiverDepth = shadowClip.z - SHADOW_DEPTH_BIAS;

	// 影の画像の奥行き 0～1 が、何 m ぶんに当たるか（影のカメラは遠近なしなので、まっすぐ比例する）。
	// 影の画像の範囲は「1ピクセルの大きさ × ピクセル数 ÷ 2」が半径で、奥行きはその 4 倍まで取ってある（SceneRenderer の UpdateFrameConstants）
	const float shadowDepthRange = texelWorldSize * width * 2.0f;

	// 調べる位置をピクセルごとに違う角度で回して、縞の代わりに細かいざらつきにする（後のぼけで見えなくなる細かさ）
	const float angle = InterleavedGradientNoiseForScene(pixel, pixel * g_screenSize.zw) * 2.0f * PI;
	const float2x2 rotation = float2x2(cos(angle), -sin(angle), sin(angle), cos(angle));

	// 1. まわりで「光をさえぎっている物」を探し、その平均の高さ（影を落とす物までの距離）を出す
	float blockerDepthSum = 0.0f;
	float blockerCount = 0.0f;
	for (int s = 0; s < SHADOW_BLOCKER_SAMPLE_COUNT; s++)
	{
		const float2 offset = mul(POISSON_DISK[s * 2], rotation) * texelSize * SHADOW_BLOCKER_SEARCH_TEXELS;
		const float blockerDepth = g_shadowMap.SampleLevel(g_pointClamp, shadowUv + offset, 0).r;
		if (blockerDepth < receiverDepth)
		{
			blockerDepthSum += blockerDepth;
			blockerCount += 1.0f;
		}
	}
	if (blockerCount <= 0.0f)
	{
		return 1.0f;
	}

	// 2. 落とす物から遠いほど、影のふちを広くぼかす（月にも大きさがあるので、離れるほど半影が広がる）
	const float blockerDistance = (receiverDepth - blockerDepthSum / blockerCount) * shadowDepthRange;
	const float penumbraTexels = clamp(blockerDistance * SHADOW_LIGHT_SIZE / texelWorldSize, SHADOW_MIN_FILTER_TEXELS, SHADOW_MAX_FILTER_TEXELS);

	// 3. その広さで、まわりを16か所調べて平均する
	float lit = 0.0f;
	for (int i = 0; i < 16; i++)
	{
		const float2 offset = mul(POISSON_DISK[i], rotation) * texelSize * penumbraTexels;
		lit += g_shadowMap.SampleCmpLevelZero(g_shadowSampler, shadowUv + offset, receiverDepth);
	}
	lit /= 16.0f;

	// 影の画像のふち近くでは、少しずつ「影なし」へ戻す（範囲の外で、影がぷつんと切れる線を見せない）
	const float2 edgeDistance = min(shadowUv, 1.0f - shadowUv);
	const float edgeFade = saturate(min(edgeDistance.x, edgeDistance.y) / SHADOW_EDGE_FADE_UV);
	return lerp(1.0f, lit, edgeFade);
}

// キャラクターだけの地図で、月から見てこの点が隠れていなければ 1、隠れていれば 0。
// 舞台の影（SampleSunShadow）と同じ行列で読む。ふちは決まった広さでやわらかくぼかす（キャラクターの影は小さいので、PCSS の探しは省く）
float SampleCharacterShadow(float3 worldPosition, float3 normal, float2 pixel)
{
	const float texelWorldSize = g_characterShadowParams.x;
	const float3 offsetPosition = worldPosition + normal * texelWorldSize * 1.5f;
	const float4 shadowClip = mul(float4(offsetPosition, 1.0f), g_shadowViewProj);
	const float2 shadowUv = float2(shadowClip.x * 0.5f + 0.5f, 0.5f - shadowClip.y * 0.5f);
	if (any(shadowUv < 0.0f) || any(shadowUv > 1.0f) || shadowClip.z > 1.0f)
	{
		return 1.0f;
	}
	const float receiverDepth = shadowClip.z - SHADOW_DEPTH_BIAS;

	// 調べる位置をピクセルごとに違う角度で回す（ざらつきは TAA で平均される）
	const float angle = InterleavedGradientNoiseForScene(pixel + float2(13.0f, 57.0f), pixel * g_screenSize.zw) * 2.0f * PI;
	const float2x2 rotation = float2x2(cos(angle), -sin(angle), sin(angle), cos(angle));
	// ぼかしの半径を、地図の 0～1 の単位へ（地図の 1 辺は「1ピクセルの大きさ × ピクセル数」m）
	float width;
	float height;
	g_characterShadowMap.GetDimensions(width, height);
	const float radiusUv = CHARACTER_SHADOW_SOFTNESS / (texelWorldSize * width);

	float lit = 0.0f;
	[unroll]
	for (int i = 0; i < CHARACTER_SHADOW_SAMPLE_COUNT; i++)
	{
		const float2 offset = mul(POISSON_DISK[i * 2], rotation) * radiusUv;
		lit += g_characterShadowMap.SampleCmpLevelZero(g_shadowSampler, shadowUv + offset, receiverDepth);
	}
	return lit / CHARACTER_SHADOW_SAMPLE_COUNT;
}

// キャラクターの真下の、丸いやわらかい影の濃さ（0 = 影なし、1 = いちばん濃い）。
// 真上から見た地図のまわりを読み、この点の上（決まった高さの間）にキャラクターがある割合を出す。真上の形をぼかすので、丸い影になる
float CharacterGroundShadow(float3 worldPosition, float3 normal, float2 pixel)
{
	const float upward = smoothstep(GROUND_SHADOW_NORMAL_START, GROUND_SHADOW_NORMAL_END, normal.y);
	if (upward <= 0.0f)
	{
		return 0.0f;
	}
	const float4 groundClip = mul(float4(worldPosition, 1.0f), g_characterGroundViewProj);
	const float2 groundUv = float2(groundClip.x * 0.5f + 0.5f, 0.5f - groundClip.y * 0.5f);
	if (any(groundUv < 0.0f) || any(groundUv > 1.0f) || groundClip.z > 1.0f || groundClip.z < 0.0f)
	{
		return 0.0f;
	}

	const float angle = InterleavedGradientNoiseForScene(pixel + float2(71.0f, 23.0f), pixel * g_screenSize.zw) * 2.0f * PI;
	const float2x2 rotation = float2x2(cos(angle), -sin(angle), sin(angle), cos(angle));
	float width;
	float height;
	g_characterGroundMap.GetDimensions(width, height);
	const float radiusUv = GROUND_SHADOW_RADIUS / (g_characterShadowParams.y * width);
	const float depthRange = g_characterShadowParams.z;

	float covered = 0.0f;
	[unroll]
	for (int i = 0; i < GROUND_SHADOW_SAMPLE_COUNT; i++)
	{
		const float2 offset = mul(POISSON_DISK[i], rotation) * radiusUv;
		const float blockerDepth = g_characterGroundMap.SampleLevel(g_pointClamp, groundUv + offset, 0).r;
		// この点から、上にあるキャラクターまでの高さ（m）。何も無い所は奥行き 1 なので、高さはマイナスになって数えない
		const float heightAbove = (groundClip.z - blockerDepth) * depthRange;
		const float isAbove = step(GROUND_SHADOW_MIN_HEIGHT, heightAbove);
		covered += isAbove * (1.0f - smoothstep(GROUND_SHADOW_FADE_START, GROUND_SHADOW_FADE_END, heightAbove));
	}
	return covered / GROUND_SHADOW_SAMPLE_COUNT * upward * GROUND_SHADOW_STRENGTH;
}

// 影の地図の一部を、取っておいた「動かない物だけの影の地図」（t4 に付けて渡す）の値に戻す（SceneRenderer::RestoreShadowRects）。
// 読んだ 32bit の小数を、そのまま 32bit の奥行きとして書くので、値は1ビットも変わらない
float PSRestoreShadowDepth(FullscreenOutput input) : SV_Depth
{
	return g_shadowMap.Load(int3(input.svPosition.xy, 0)).r;
}

// 物が地面に接している所の、細い影（コンタクトシャドウ）。
// 影の画像は 1ピクセル 1cm ほどで、面から浮かせて調べるので、足元のすき間の影が消えてしまう。
// 画面の奥行きを、月の方向へ少しだけたどって、何かにぶつかれば影にする
float ContactShadow(float3 worldPosition, float3 normal, float3 sunDirection, float2 pixel)
{
	const float jitter = InterleavedGradientNoiseForScene(pixel + float2(31.0f, 7.0f), pixel * g_screenSize.zw);
	const float3 start = worldPosition + normal * CONTACT_SHADOW_START_OFFSET;
	const float stepLength = CONTACT_SHADOW_LENGTH / CONTACT_SHADOW_STEP_COUNT;

	float occluded = 0.0f;
	for (int i = 0; i < CONTACT_SHADOW_STEP_COUNT; i++)
	{
		const float3 samplePosition = start + sunDirection * stepLength * (i + jitter);
		const float4 clip = mul(float4(samplePosition, 1.0f), g_viewProj);
		const float2 sampleUv = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
		if (any(sampleUv < 0.0f) || any(sampleUv > 1.0f))
		{
			break;
		}
		const float sceneDepth = g_depth.SampleLevel(g_pointClamp, sampleUv, 0).r;
		const float sampleDistance = length(samplePosition - g_cameraPos.xyz);
		// 画面の面は、たどっている点と同じ視線の上にある（同じ sampleUv に写る。ずらし込みの g_viewProj で戻した位置なので、ずらしも同じ）。
		// 同じ視線の上では、カメラからの距離は前向きの距離に比例するので、逆行列を掛けずに「奥行き × 距離 ÷ 前向きの距離」で出す
		const float sceneDistance = LinearizeDepth(sceneDepth) * sampleDistance / clip.w;

		// 実際の面が、たどっている点より手前にあり、しかも厚みの範囲内なら「さえぎられた」。
		// 厚みを超える差は、ずっと手前にある別の物なので数えない（物の後ろに偽の影ができるのを防ぐ）
		const float gap = sampleDistance - sceneDistance;
		if (gap > CONTACT_SHADOW_MIN_GAP && gap < CONTACT_SHADOW_THICKNESS)
		{
			// 出発点に近い所でぶつかったほど、濃い影にする
			occluded = 1.0f - (float)i / CONTACT_SHADOW_STEP_COUNT;
			break;
		}
	}

	// カメラから遠い所では、画面の1ピクセルが大きく、誤差で縞が出るので弱める
	const float cameraDistance = length(worldPosition - g_cameraPos.xyz);
	const float distanceFade = 1.0f - smoothstep(CONTACT_SHADOW_FADE_START, CONTACT_SHADOW_FADE_END, cameraDistance);
	return 1.0f - occluded * distanceFade * CONTACT_SHADOW_STRENGTH;
}

// 輪郭の光（リムライト）の強さ 0～1。
// 画面の上で、面の向きの方へ少しずれた所の奥行きを見て、ずっと奥（後ろが床や遠くの景色）なら、そこは物の輪郭。
// 面の向きだけで決めると、斜めに見る壁や床まで光ってしまうので、本当の輪郭（後ろとの段差）だけに付ける
float RimMask(float2 uv, float3 normal, float3 worldPosition, float nDotV)
{
	const float3 viewNormal = mul(normal, (float3x3)g_view);
	const float2 screenDirection = normalize(float2(viewNormal.x, -viewNormal.y) + 0.0001f);
	const float offsetPixels = RIM_SCREEN_OFFSET_PX * g_screenSize.y / RIM_REFERENCE_SCREEN_HEIGHT;
	const float2 sampleUv = uv + screenDirection * offsetPixels * g_screenSize.zw;
	const float sampleDepth = g_depth.SampleLevel(g_pointClamp, sampleUv, 0).r;
	const float centerDistance = length(worldPosition - g_cameraPos.xyz);

	float silhouette = 1.0f;
	if (sampleDepth < 1.0f)
	{
		// 比べるのは、カメラからの距離と、面の平面からの離れ具合だけなので、カメラから見た位置（ビュー空間）で計算する（逆行列を掛けずに済む）
		const float3 sampleView = ReconstructSceneViewPosition(sampleUv, sampleDepth);
		const float3 centerView = mul(float4(worldPosition, 1.0f), g_view).xyz;
		const float sampleDistance = length(sampleView);
		// 後ろにあり、しかも「この面をのばした平面」から外れている所だけを、別の物（背景）とみなす。
		// 斜めに見る広い床では、となりのピクセルでも距離が大きく違うが、同じ平面の上なので輪郭ではない
		const float planeGap = abs(dot(sampleView - centerView, viewNormal));
		silhouette = smoothstep(RIM_MIN_DEPTH_STEP, RIM_MAX_DEPTH_STEP, min(sampleDistance - centerDistance, planeGap));
	}

	// 遠くの景色（島や木）にまで輪郭の線が付くと、アニメの線画のように見えるので、遊ぶ場所のまわりだけにする
	const float distanceFade = 1.0f - smoothstep(RIM_FADE_START, RIM_FADE_END, centerDistance);

	// 輪郭の中でも、カメラに対して横を向いている所ほど強く（ふちに沿った細い線にする）
	// nDotV は計算の誤差で 1 をわずかに超えることがある。マイナスの数のべき乗は決まらない（NaN になりうる）ので、0～1 に収めてから計算する
	const float fresnel = pow(saturate(1.0f - nDotV), RIM_FRESNEL_POWER);
	return silhouette * fresnel * distanceFade;
}

// 半分の大きさの SSAO を、奥行きを見ながら拡大して読む（Common.hlsli の GetDepthAwareUpsampleTaps。輪郭をまたいで床の暗さが体の端へしみ出さない）
float SampleAmbientOcclusion(float2 uv, float distanceHere)
{
	float occlusionWidth;
	float occlusionHeight;
	g_ambientOcclusion.GetDimensions(occlusionWidth, occlusionHeight);
	const DepthAwareTaps taps = GetDepthAwareUpsampleTaps(g_depth, uv, 1.0f / float2(occlusionWidth, occlusionHeight), distanceHere);

	float occlusion = 0.0f;
	float totalWeight = 0.0f;
	[unroll]
	for (int i = 0; i < 4; i++)
	{
		occlusion += g_ambientOcclusion.SampleLevel(g_pointClamp, taps.uv[i], 0).r * taps.weight[i];
		totalWeight += taps.weight[i];
	}
	return occlusion / totalWeight;
}

// 光の計算の出力。SV_Target0 = 光の計算が済んだ色（HDR）、SV_Target1 = 映り込みのくぼみの暗さ（specularOcclusion。R32_FLOAT）。
// 映り込み（Reflection.hlsl）は、空を引く量を、ここで空を足した量とそろえるために 2 枚目を読む。
// 32bit の小数のまま渡すので、向こうで同じ式を計算し直したときと1ビットも変わらない（HDR の a に入れると 16bit に丸まって絵が変わった）
struct LightingOutput
{
	float4 color : SV_Target0;
	float specularOcclusion : SV_Target1;
};

LightingOutput PSMain(FullscreenOutput input)
{
	LightingOutput output;
	const float depth = g_depth.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float3 worldPosition = ReconstructSceneWorldPosition(input.uv, depth);
	const float3 viewRay = normalize(worldPosition - g_cameraPos.xyz);
	const float3 sunDirection = g_sunDirection.xyz;

	// 何も描かれていない所は空（映り込みは空のピクセルを計算しないので、2 枚目は使われない）
	if (depth >= 1.0f)
	{
		output.color = float4(SkyColor(viewRay, sunDirection, true), 1.0f);
		output.specularOcclusion = 1.0f;
		return output;
	}

	const float4 albedoMetallic = g_albedoMetallic.SampleLevel(g_pointClamp, input.uv, 0);
	const float4 normalRoughness = g_normalRoughness.SampleLevel(g_pointClamp, input.uv, 0);
	const float4 emissiveOcclusion = g_emissiveOcclusion.SampleLevel(g_pointClamp, input.uv, 0);
	const float screenOcclusion = SampleAmbientOcclusion(input.uv, length(worldPosition - g_cameraPos.xyz));

	const float3 albedo = albedoMetallic.rgb;
	const float metallic = albedoMetallic.a;
	const float3 normal = SafeNormalize(normalRoughness.xyz);
	const float roughness = clamp(normalRoughness.a, MIN_SPECULAR_ROUGHNESS, 1.0f);
	// キャラクター（猫・敵・ボス・リング）が写っているピクセルか（Common.hlsli の g_sceneDynamicMask）
	const bool isCharacterPixel = g_sceneDynamicMask.SampleLevel(g_pointClamp, input.uv, 0) > 0.5f;
	// キャラクターの真下の丸い影。床や舞台だけに落とす（キャラクター自身の体には落とさない）。
	// 月の光と、まわりからの光（環境光）の両方を弱める（月の影の中でも、真下が分かるように）
	const float groundShade = isCharacterPixel ? 1.0f : 1.0f - CharacterGroundShadow(worldPosition, normal, input.svPosition.xy);
	const float occlusion = emissiveOcclusion.a * screenOcclusion * groundShade;
	const float3 viewDirection = -viewRay;
	const float nDotV = max(dot(normal, viewDirection), 0.0001f);

	// 金属は色のついた反射だけ、金属でないものは色のない弱い反射（4%）と、色のついた拡散
	const float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
	const float3 diffuseColor = albedo * (1.0f - metallic);

	// 太陽
	float shadow = SampleSunShadow(worldPosition, normal, input.svPosition.xy);
	// キャラクターの影は、舞台の影と別の地図から読み、床や舞台の上では薄く掛ける。キャラクターの体の上では、元の濃さで掛ける
	if (shadow > 0.0f)
	{
		const float characterStrength = isCharacterPixel ? 1.0f : CHARACTER_SHADOW_ON_STAGE;
		shadow *= 1.0f - (1.0f - SampleCharacterShadow(worldPosition, normal, input.svPosition.xy)) * characterStrength;
	}
	shadow *= groundShade;
	// 月の方を向いていて、まだ光が当たっている所だけ、足元の細い影を調べる（裏側や影の中では調べても変わらないので省く）
	if (dot(normal, sunDirection) > 0.0f && shadow > 0.0f)
	{
		shadow *= ContactShadow(worldPosition, normal, sunDirection, input.svPosition.xy);
	}
	float3 color = EvaluateLight(normal, viewDirection, sunDirection, diffuseColor, f0, roughness, MAX_SUN_SPECULAR) * g_sunColor.rgb * shadow;

	// 空からの光。ぼかした空の画像を、面の向きで読むと「まわりからの明るさ」、反射の向きで読むと「映り込み」になる
	const float mipCount = g_misc.w;
	const float3 skyIrradiance = g_skyCube.SampleLevel(g_linearClamp, normal, mipCount - 2.0f).rgb;
	// 上を向く面は空の青紫、下を向く面は石畳の照り返しの暖かい灰色に寄せる（環境光がどの向きでも同じ色の、のっぺりした絵を防ぐ）
	const float3 hemisphereTint = lerp(AMBIENT_GROUND_TINT * AMBIENT_GROUND_LEVEL, AMBIENT_SKY_TINT, saturate(normal.y * 0.5f + 0.5f));
	const float3 irradiance = skyIrradiance * hemisphereTint;
	const float3 reflection = reflect(viewRay, normal);
	const float3 prefiltered = g_skyCube.SampleLevel(g_linearClamp, reflection, roughness * (mipCount - 2.0f)).rgb;

	// くぼみは映り込みも弱くなる。つるつるの面ほど、くぼみの影響を受けにくい
	const float specularOcclusion = saturate(pow(abs(nDotV + occlusion), exp2(-16.0f * roughness - 1.0f)) - 1.0f + occlusion);
	color += diffuseColor * irradiance * occlusion;
	color += prefiltered * EnvironmentBrdf(f0, roughness, nDotV) * specularOcclusion;

	// 点光源（リング・弾・かがり火）。影は落とさない
	const int lightCount = (int)g_misc.z;
	for (int i = 0; i < lightCount; i++)
	{
		const float3 toLight = g_lightPosRadius[i].xyz - worldPosition;
		const float distanceToLight = length(toLight);
		const float radius = g_lightPosRadius[i].w;
		if (distanceToLight >= radius)
		{
			continue;
		}

		// 距離の2乗で弱まり（現実の光と同じ）、届く距離のところでなめらかに 0 になる。
		// 光る玉の大きさのぶんを足して割るので、玉のすぐそばでも明るさが無限に大きくならない
		const float falloff = saturate(1.0f - pow(distanceToLight / radius, 4.0f));
		const float attenuation = falloff * falloff / (distanceToLight * distanceToLight + POINT_LIGHT_SOURCE_RADIUS * POINT_LIGHT_SOURCE_RADIUS);
		color += EvaluateLight(normal, viewDirection, toLight / max(distanceToLight, 1.0e-4f), diffuseColor, f0, roughness, MAX_POINT_SPECULAR)
			* g_lightColor[i].rgb * attenuation * lerp(1.0f, occlusion, 0.5f);
	}

	// 月の逆光の、輪郭の光（リムライト）。猫・敵が暗い床に埋もれず、形が読めるようにする。
	// 月が物の向こう側（カメラから見て奥）にあるほど強い。表面の色にはあまりよらない（黒猫でも光る）
	const float backLight = lerp(0.5f, 1.0f, saturate(dot(viewRay, sunDirection) * 0.5f + 0.5f));
	const float moonSide = saturate(dot(normal, sunDirection) * RIM_MOON_WRAP + (1.0f - RIM_MOON_WRAP));
	const float rimDirection = lerp(RIM_FAR_SIDE_AMOUNT, 1.0f, moonSide * moonSide);
	const float rim = RimMask(input.uv, normal, worldPosition, nDotV) * backLight * rimDirection * lerp(RIM_SHADOWED_AMOUNT, 1.0f, shadow);
	color += RIM_COLOR * lerp(float3(1.0f, 1.0f, 1.0f), albedo, 0.3f) * rim * g_sunColor.a;

	color += emissiveOcclusion.rgb;

	// 霧。遠いほど・低いほど濃く、太陽の方向は橙に染まる
	const float distanceToCamera = length(worldPosition - g_cameraPos.xyz);
	const float fogAmount = DistanceFogAmount(worldPosition, distanceToCamera);
	const float sunAmount = pow(saturate(dot(viewRay, sunDirection)), 6.0f);
	float3 fogColor = lerp(float3(0.20f, 0.22f, 0.29f), float3(0.95f, 0.52f, 0.26f), sunAmount);
	if (g_sunColor.a > 0.5f)
	{
		// 夜は紫の霧。月の方向だけ、少し明るい
		fogColor = lerp(float3(0.07f, 0.045f, 0.14f), float3(0.30f, 0.24f, 0.50f), sunAmount);
	}
	color = lerp(color, fogColor, saturate(fogAmount));

	// 確認用の表示
	const int debugView = (int)g_misc.x;
	if (debugView == 1) { color = albedo; }
	if (debugView == 2) { color = normal * 0.5f + 0.5f; }
	if (debugView == 3) { color = roughness; }
	if (debugView == 4) { color = occlusion; }
	if (debugView == 5) { color = shadow; }
	if (debugView == 6) { color = metallic; }

	output.color = float4(color, 1.0f);
	output.specularOcclusion = specularOcclusion;
	return output;
}
