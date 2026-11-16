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
// 影の地図を 64 ピクセル四方ごとにまとめた、奥行きの最小（r）と最大（g）。動く物を描き足した四角にかかる所は、最小を 0 にしてある
Texture2D g_shadowMinMax : register(t7);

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
	const float3 halfVector = normalize(viewDirection + lightDirection);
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

// まわりの空からの映り込みの強さを、ざらつきと見る角度から近似する（表を引かずに式で済ませる方法）
float3 EnvironmentBrdf(float3 f0, float roughness, float nDotV)
{
	const float4 c0 = float4(-1.0f, -0.0275f, -0.572f, 0.022f);
	const float4 c1 = float4(1.0f, 0.0425f, 1.04f, -0.04f);
	const float4 r = roughness * c0 + c1;
	const float a004 = min(r.x * r.x, exp2(-9.28f * nDotV)) * r.x + r.y;
	const float2 scaleBias = float2(-1.04f, 1.04f) * a004 + r.zw;
	return f0 * scaleBias.x + scaleBias.y;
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
// 影の地図の奥行きの最小・最大を、何ピクセル四方ごとにまとめるか（SceneRenderer の SHADOW_MINMAX_TILE_TEXELS と同じ値にすること）
static const uint SHADOW_MINMAX_TILE_TEXELS = 64;
// 1 回の影の判定で読みうるピクセルの、中心からの最大の距離（ピクセル）。
// 探す広さ 12 とぼかしの最大 12 に、POISSON_DISK の最大の長さ 1.234 を掛けた 14.8 に、比べる読み出しの となり 1 ピクセルと余白を足す
static const float SHADOW_SKIP_REGION_TEXELS = 18.0f;
// 最小・最大をまとめる 1 段ごとの縮め方（8 × 8 ピクセルを 1 つにまとめる。4096 → 512 → 64）
static const int SHADOW_MINMAX_REDUCTION = 8;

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

	// 0. 下の 1・3 で読みうる影の地図のピクセルを全部含む四角について、奥行きの最小・最大を、まとめた画像から読む。
	// 最小がこの点より奥なら、さえぎる物は1つも見つからない（1 で全部光）。最大がこの点より手前なら、16 回比べても全部影（0）。
	// どちらも、下を全部計算したときと同じ値を返すので、絵は変わらない。四角が地図からはみ出す所（ふちの外は比べ方が変わる）では使わない
	const float2 shadowTexel = shadowUv * float2(width, height);
	const int2 regionMin = int2(floor(shadowTexel - SHADOW_SKIP_REGION_TEXELS));
	const int2 regionMax = int2(floor(shadowTexel + SHADOW_SKIP_REGION_TEXELS));
	if (all(regionMin >= 0) && all(regionMax < int2(width, height)))
	{
		// （ここでは四角が地図の中にあり、負の数にならないので、割り算は符号なしで行う）
		const uint2 tileMin = uint2(regionMin) / SHADOW_MINMAX_TILE_TEXELS;
		const uint2 tileMax = uint2(regionMax) / SHADOW_MINMAX_TILE_TEXELS;
		float regionMinDepth = 1.0f;
		float regionMaxDepth = 0.0f;
		for (uint tileY = tileMin.y; tileY <= tileMax.y; tileY++)
		{
			for (uint tileX = tileMin.x; tileX <= tileMax.x; tileX++)
			{
				const float2 minMax = g_shadowMinMax.Load(int3(tileX, tileY, 0)).rg;
				regionMinDepth = min(regionMinDepth, minMax.x);
				regionMaxDepth = max(regionMaxDepth, minMax.y);
			}
		}
		if (regionMinDepth >= receiverDepth)
		{
			return 1.0f;
		}
		if (regionMaxDepth < receiverDepth)
		{
			const float2 edgeDistanceInside = min(shadowUv, 1.0f - shadowUv);
			const float edgeFadeInside = saturate(min(edgeDistanceInside.x, edgeDistanceInside.y) / SHADOW_EDGE_FADE_UV);
			return lerp(1.0f, 0.0f, edgeFadeInside);
		}
	}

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

// 影の地図の一部を、取っておいた「動かない物だけの影の地図」（t4 に付けて渡す）の値に戻す（SceneRenderer::RestoreShadowRects）。
// 読んだ 32bit の小数を、そのまま 32bit の奥行きとして書くので、値は1ビットも変わらない
float PSRestoreShadowDepth(FullscreenOutput input) : SV_Depth
{
	return g_shadowMap.Load(int3(input.svPosition.xy, 0)).r;
}

// 影の地図（t4）の 8 × 8 ピクセルごとに、奥行きの最小（r）と最大（g）を出す（1 段目。4096 → 512）
float4 PSShadowMinMaxFromDepth(FullscreenOutput input) : SV_Target
{
	const int2 basePixel = int2(input.svPosition.xy) * SHADOW_MINMAX_REDUCTION;
	float minDepth = 1.0f;
	float maxDepth = 0.0f;
	for (int y = 0; y < SHADOW_MINMAX_REDUCTION; y++)
	{
		for (int x = 0; x < SHADOW_MINMAX_REDUCTION; x++)
		{
			const float depth = g_shadowMap.Load(int3(basePixel + int2(x, y), 0)).r;
			minDepth = min(minDepth, depth);
			maxDepth = max(maxDepth, depth);
		}
	}
	return float4(minDepth, maxDepth, 0.0f, 0.0f);
}

// 1 段目の結果（t4）の 8 × 8 ごとに、最小の最小・最大の最大を出す（2 段目。512 → 64）
float4 PSShadowMinMaxFromMinMax(FullscreenOutput input) : SV_Target
{
	const int2 basePixel = int2(input.svPosition.xy) * SHADOW_MINMAX_REDUCTION;
	float minDepth = 1.0f;
	float maxDepth = 0.0f;
	for (int y = 0; y < SHADOW_MINMAX_REDUCTION; y++)
	{
		for (int x = 0; x < SHADOW_MINMAX_REDUCTION; x++)
		{
			const float2 minMax = g_shadowMap.Load(int3(basePixel + int2(x, y), 0)).rg;
			minDepth = min(minDepth, minMax.x);
			maxDepth = max(maxDepth, minMax.y);
		}
	}
	return float4(minDepth, maxDepth, 0.0f, 0.0f);
}

// 動く物を描き足した所の最小を 0（分からない）にする。書くのは r だけ（g の最大はそのまま。描き足しで奥行きは手前にしかならないので、最大は大きすぎる側にしかずれない）
float4 PSShadowMinMaxUnknown(FullscreenOutput input) : SV_Target
{
	return float4(0.0f, 0.0f, 0.0f, 0.0f);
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
		const float sceneDistance = length(ReconstructWorldPosition(sampleUv, sceneDepth) - g_cameraPos.xyz);
		const float sampleDistance = length(samplePosition - g_cameraPos.xyz);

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
		const float3 samplePosition = ReconstructWorldPosition(sampleUv, sampleDepth);
		const float sampleDistance = length(samplePosition - g_cameraPos.xyz);
		// 後ろにあり、しかも「この面をのばした平面」から外れている所だけを、別の物（背景）とみなす。
		// 斜めに見る広い床では、となりのピクセルでも距離が大きく違うが、同じ平面の上なので輪郭ではない
		const float planeGap = abs(dot(samplePosition - worldPosition, normal));
		silhouette = smoothstep(RIM_MIN_DEPTH_STEP, RIM_MAX_DEPTH_STEP, min(sampleDistance - centerDistance, planeGap));
	}

	// 遠くの景色（島や木）にまで輪郭の線が付くと、アニメの線画のように見えるので、遊ぶ場所のまわりだけにする
	const float distanceFade = 1.0f - smoothstep(RIM_FADE_START, RIM_FADE_END, centerDistance);

	// 輪郭の中でも、カメラに対して横を向いている所ほど強く（ふちに沿った細い線にする）
	// nDotV は計算の誤差で 1 をわずかに超えることがある。マイナスの数のべき乗は決まらない（NaN になりうる）ので、0～1 に収めてから計算する
	const float fresnel = pow(saturate(1.0f - nDotV), RIM_FRESNEL_POWER);
	return silhouette * fresnel * distanceFade;
}

// 半分の大きさの SSAO を拡大するときに、奥行きの差をどれだけ厳しく見るか（Volumetric.hlsl の霧の拡大と同じ値）
static const float AMBIENT_OCCLUSION_DEPTH_SHARPNESS = 6.0f;

// 半分の大きさの SSAO を、奥行きを見ながら拡大して読む。
// ふつうの拡大（となり 4 点をそのまま混ぜる）だと、輪郭をまたいで床の暗さが体の端へしみ出し、体の端は明るく抜ける。
// 近い 4 点を「位置の近さ × 奥行きの近さ」で混ぜて、このピクセルと同じ物の上にある点だけを使う
float SampleAmbientOcclusion(float2 uv, float distanceHere)
{
	float occlusionWidth;
	float occlusionHeight;
	g_ambientOcclusion.GetDimensions(occlusionWidth, occlusionHeight);
	const float2 occlusionTexel = 1.0f / float2(occlusionWidth, occlusionHeight);
	const float2 occlusionPixel = uv / occlusionTexel - 0.5f;
	const float2 basePixel = floor(occlusionPixel);
	const float2 fraction = occlusionPixel - basePixel;

	float occlusion = 0.0f;
	float totalWeight = 0.0f;
	[unroll]
	for (int y = 0; y <= 1; y++)
	{
		[unroll]
		for (int x = 0; x <= 1; x++)
		{
			const float2 sampleUv = (basePixel + float2(x, y) + 0.5f) * occlusionTexel;
			// SSAO を計算したときに、その半分の大きさのピクセルで読んだのと同じ奥行き
			const float sampleDepth = g_depth.SampleLevel(g_pointClamp, sampleUv, 0).r;
			const float sampleDistance = length(ReconstructWorldPosition(sampleUv, sampleDepth) - g_cameraPos.xyz);
			const float bilinear = (x == 0 ? 1.0f - fraction.x : fraction.x) * (y == 0 ? 1.0f - fraction.y : fraction.y);
			const float depthDifference = abs(sampleDistance - distanceHere) / max(distanceHere, 1.0f);
			const float weight = bilinear * exp(-depthDifference * AMBIENT_OCCLUSION_DEPTH_SHARPNESS * AMBIENT_OCCLUSION_DEPTH_SHARPNESS) + 1.0e-4f;
			occlusion += g_ambientOcclusion.SampleLevel(g_pointClamp, sampleUv, 0).r * weight;
			totalWeight += weight;
		}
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
	const float3 worldPosition = ReconstructWorldPosition(input.uv, depth);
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
	const float3 normal = normalize(normalRoughness.xyz);
	const float roughness = clamp(normalRoughness.a, 0.045f, 1.0f);
	const float occlusion = emissiveOcclusion.a * screenOcclusion;
	const float3 viewDirection = -viewRay;
	const float nDotV = max(dot(normal, viewDirection), 0.0001f);

	// 金属は色のついた反射だけ、金属でないものは色のない弱い反射（4%）と、色のついた拡散
	const float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
	const float3 diffuseColor = albedo * (1.0f - metallic);

	// 太陽
	float shadow = SampleSunShadow(worldPosition, normal, input.svPosition.xy);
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
		color += EvaluateLight(normal, viewDirection, toLight / distanceToLight, diffuseColor, f0, roughness, MAX_POINT_SPECULAR)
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
	const float fogAmount = (1.0f - exp(-max(distanceToCamera - g_fogParams.z, 0.0f) * g_fogParams.x))
		* exp(-max(worldPosition.y, 0.0f) * g_fogParams.y);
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
