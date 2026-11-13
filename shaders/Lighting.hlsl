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

// 太陽から見てこの点が隠れていなければ 1、隠れていれば 0。まわりを16か所調べて平均し、影のふちをやわらかくする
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

	// 調べる位置をピクセルごとに違う角度で回して、縞の代わりに細かいざらつきにする
	const float angle = InterleavedGradientNoise(pixel) * 2.0f * PI;
	const float2x2 rotation = float2x2(cos(angle), -sin(angle), sin(angle), cos(angle));

	const float filterRadiusTexels = 2.2f;
	float lit = 0.0f;
	for (int i = 0; i < 16; i++)
	{
		const float2 offset = mul(POISSON_DISK[i], rotation) * texelSize * filterRadiusTexels;
		lit += g_shadowMap.SampleCmpLevelZero(g_shadowSampler, shadowUv + offset, shadowClip.z - 0.0006f);
	}
	return lit / 16.0f;
}

float4 PSMain(FullscreenOutput input) : SV_Target
{
	const float depth = g_depth.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float3 worldPosition = ReconstructWorldPosition(input.uv, depth);
	const float3 viewRay = normalize(worldPosition - g_cameraPos.xyz);
	const float3 sunDirection = g_sunDirection.xyz;

	// 何も描かれていない所は空
	if (depth >= 1.0f)
	{
		return float4(SkyColor(viewRay, sunDirection, true), 1.0f);
	}

	const float4 albedoMetallic = g_albedoMetallic.SampleLevel(g_pointClamp, input.uv, 0);
	const float4 normalRoughness = g_normalRoughness.SampleLevel(g_pointClamp, input.uv, 0);
	const float4 emissiveOcclusion = g_emissiveOcclusion.SampleLevel(g_pointClamp, input.uv, 0);
	const float screenOcclusion = g_ambientOcclusion.SampleLevel(g_linearClamp, input.uv, 0).r;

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
	const float shadow = SampleSunShadow(worldPosition, normal, input.svPosition.xy);
	float3 color = EvaluateLight(normal, viewDirection, sunDirection, diffuseColor, f0, roughness, MAX_SUN_SPECULAR) * g_sunColor.rgb * shadow;

	// 空からの光。ぼかした空の画像を、面の向きで読むと「まわりからの明るさ」、反射の向きで読むと「映り込み」になる
	const float mipCount = g_misc.w;
	const float3 irradiance = g_skyCube.SampleLevel(g_linearClamp, normal, mipCount - 2.0f).rgb;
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

		// 距離の2乗で弱まり、届く距離のところでなめらかに 0 になる
		const float falloff = saturate(1.0f - pow(distanceToLight / radius, 4.0f));
		const float attenuation = falloff * falloff / (distanceToLight * distanceToLight + 0.05f);
		color += EvaluateLight(normal, viewDirection, toLight / distanceToLight, diffuseColor, f0, roughness, MAX_POINT_SPECULAR)
			* g_lightColor[i].rgb * attenuation * lerp(1.0f, occlusion, 0.5f);
	}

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

	return float4(color, 1.0f);
}
