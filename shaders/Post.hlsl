// 画面全体にかける仕上げの処理：くぼみの暗さ（SSAO）・光のにじみ（ブルーム）・色の調整（トーンマップ）・ギザギザ消し（FXAA）
#include "Common.hlsli"

// SceneRenderer.h の PassConstants と同じ並びにすること。中身の意味はパスごとに違う
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;
	float4 g_passParams1;
};

Texture2D g_source : register(t0);
Texture2D g_secondary : register(t1);
Texture2D g_depthTexture : register(t3);
Texture2D g_normalTexture : register(t2);

// ---------- SSAO：物と物が近い所・くぼんだ所を暗くする ----------

static const int SSAO_SAMPLE_COUNT = 14;

float PSAmbientOcclusion(FullscreenOutput input) : SV_Target
{
	const float depth = g_depthTexture.SampleLevel(g_pointClamp, input.uv, 0).r;
	if (depth >= 1.0f)
	{
		return 1.0f;
	}

	const float3 position = ReconstructWorldPosition(input.uv, depth);
	const float3 normal = normalize(g_normalTexture.SampleLevel(g_pointClamp, input.uv, 0).xyz);

	// 面に沿った2本の軸を作る（面の上の半球にサンプルを置くため）
	const float3 helper = (abs(normal.y) < 0.99f) ? float3(0, 1, 0) : float3(1, 0, 0);
	const float3 tangent = normalize(cross(helper, normal));
	const float3 bitangent = cross(normal, tangent);

	const float radius = g_passParams0.x;
	const float rotation = InterleavedGradientNoise(input.svPosition.xy) * 2.0f * PI;
	const float cameraDistance = length(position - g_cameraPos.xyz);

	float occlusion = 0.0f;
	for (int i = 0; i < SSAO_SAMPLE_COUNT; i++)
	{
		// らせん状に、近くから遠くへ散らす
		const float t = (i + 0.5f) / SSAO_SAMPLE_COUNT;
		const float angle = rotation + i * 2.399963f;
		const float elevation = sqrt(1.0f - t * 0.85f);
		const float spread = sqrt(1.0f - elevation * elevation);
		const float3 direction = tangent * cos(angle) * spread + bitangent * sin(angle) * spread + normal * elevation;
		const float3 samplePosition = position + direction * radius * lerp(0.15f, 1.0f, t * t);

		const float4 clip = mul(float4(samplePosition, 1.0f), g_viewProj);
		const float2 sampleUv = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
		const float sceneDepth = g_depthTexture.SampleLevel(g_pointClamp, sampleUv, 0).r;
		const float3 scenePosition = ReconstructWorldPosition(sampleUv, sceneDepth);

		// サンプルの点より手前に実際の面があれば、そこは物に埋まっている＝まわりがふさがれている
		const float sceneDistance = length(scenePosition - g_cameraPos.xyz);
		const float sampleDistance = length(samplePosition - g_cameraPos.xyz);
		const float isBlocked = (sceneDistance < sampleDistance - 0.02f) ? 1.0f : 0.0f;

		// 遠く離れた手前の物（関係ない物）で暗くならないよう、距離が近いときだけ数える
		const float rangeWeight = smoothstep(0.0f, 1.0f, radius / max(abs(cameraDistance - sceneDistance), 0.0001f));
		occlusion += isBlocked * rangeWeight;
	}

	const float strength = g_passParams0.y;
	return saturate(1.0f - occlusion / SSAO_SAMPLE_COUNT * strength);
}

// SSAO のざらつきを消すぼかし。奥行きが大きく違う所とは混ぜない（物の輪郭をまたいでにじませないため）
float PSAmbientOcclusionBlur(FullscreenOutput input) : SV_Target
{
	const float2 stepUv = g_passParams0.xy;
	const float centerDepth = g_depthTexture.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float centerDistance = length(ReconstructWorldPosition(input.uv, centerDepth) - g_cameraPos.xyz);

	float sum = 0.0f;
	float weightSum = 0.0f;
	for (int i = -4; i <= 4; i++)
	{
		const float2 uv = input.uv + stepUv * i;
		const float sampleDepth = g_depthTexture.SampleLevel(g_pointClamp, uv, 0).r;
		const float sampleDistance = length(ReconstructWorldPosition(uv, sampleDepth) - g_cameraPos.xyz);
		const float weight = exp(-abs(i) * 0.25f) * saturate(1.0f - abs(sampleDistance - centerDistance) * 2.5f);
		sum += g_source.SampleLevel(g_pointClamp, uv, 0).r * weight;
		weightSum += weight;
	}
	return sum / max(weightSum, 0.0001f);
}

// ---------- ブルーム：とても明るい所の光を、まわりへにじませる ----------

// 半分の大きさへ縮める。まわり13か所を重み付きで読むと、縮めたときのちらつきが出にくい
float4 PSBloomDownsample(FullscreenOutput input) : SV_Target
{
	const float2 texel = g_passParams0.xy;
	const float3 a = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-2, -2), 0).rgb;
	const float3 b = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(0, -2), 0).rgb;
	const float3 c = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(2, -2), 0).rgb;
	const float3 d = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-2, 0), 0).rgb;
	const float3 e = g_source.SampleLevel(g_linearClamp, input.uv, 0).rgb;
	const float3 f = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(2, 0), 0).rgb;
	const float3 g = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-2, 2), 0).rgb;
	const float3 h = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(0, 2), 0).rgb;
	const float3 i = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(2, 2), 0).rgb;
	const float3 j = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-1, -1), 0).rgb;
	const float3 k = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(1, -1), 0).rgb;
	const float3 l = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-1, 1), 0).rgb;
	const float3 m = g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(1, 1), 0).rgb;

	float3 color = e * 0.125f + (a + c + g + i) * 0.03125f + (b + d + f + h) * 0.0625f + (j + k + l + m) * 0.125f;

	// 最初の1回だけ、極端に明るい1点（太陽の反射など）がちらつきの元にならないよう抑える
	if (g_passParams0.z > 0.5f)
	{
		color /= (1.0f + Luminance(color) * 0.08f);
	}
	return float4(max(color, 0.0f), 1.0f);
}

// 小さいほうを広げながら、1つ大きい段と足し合わせる
float4 PSBloomUpsample(FullscreenOutput input) : SV_Target
{
	const float2 texel = g_passParams0.xy;
	float3 blurred = 0.0f;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-1, -1), 0).rgb;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(0, -1), 0).rgb * 2.0f;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(1, -1), 0).rgb;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-1, 0), 0).rgb * 2.0f;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv, 0).rgb * 4.0f;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(1, 0), 0).rgb * 2.0f;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-1, 1), 0).rgb;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(0, 1), 0).rgb * 2.0f;
	blurred += g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(1, 1), 0).rgb;
	blurred /= 16.0f;

	const float3 larger = g_secondary.SampleLevel(g_linearClamp, input.uv, 0).rgb;
	return float4(larger + blurred, 1.0f);
}

// ---------- トーンマップ：明るさに上限のない絵を、画面に出せる 0～1 の色へ自然に収める ----------

// 映画用の規格（ACES）に近い見た目になる近似式。明るい所が白く飛ばず、なだらかに丸まる
float3 TonemapAces(float3 color)
{
	static const float3x3 INPUT_MATRIX =
	{
		0.59719f, 0.35458f, 0.04823f,
		0.07600f, 0.90834f, 0.01566f,
		0.02840f, 0.13383f, 0.83777f
	};
	static const float3x3 OUTPUT_MATRIX =
	{
		1.60475f, -0.53108f, -0.07367f,
		-0.10208f, 1.10813f, -0.00605f,
		-0.00327f, -0.07276f, 1.07602f
	};
	color = mul(INPUT_MATRIX, color);
	const float3 a = color * (color + 0.0245786f) - 0.000090537f;
	const float3 b = color * (0.983729f * color + 0.4329510f) + 0.238081f;
	color = mul(OUTPUT_MATRIX, a / b);
	return saturate(color);
}

float4 PSTonemap(FullscreenOutput input) : SV_Target
{
	float3 color = g_source.SampleLevel(g_linearClamp, input.uv, 0).rgb;

	// 確認用の表示のときは、何も加工せずそのまま出す
	if ((int)g_misc.x != 0)
	{
		return float4(color, 1.0f);
	}

	const float bloomStrength = g_passParams0.x;
	const float3 bloom = g_secondary.SampleLevel(g_linearClamp, input.uv, 0).rgb;
	color += bloom * bloomStrength;
	color *= g_misc.y;

	color = TonemapAces(color);

	// 色を少し濃くする
	color = lerp(Luminance(color).xxx, color, 1.12f);

	// 画面の四隅を少し暗くして、視線を真ん中へ集める
	const float2 fromCenter = input.uv - 0.5f;
	const float vignette = 1.0f - dot(fromCenter, fromCenter) * g_passParams0.y;
	color *= vignette;

	// 暗い所を少し青緑に、明るい所を少し暖かい色に寄せる（映画でよく使う色づくり）
	const float luminance = Luminance(color);
	color = lerp(color * float3(0.94f, 1.0f, 1.06f), color * float3(1.05f, 1.0f, 0.95f), smoothstep(0.0f, 0.7f, luminance));

	// 8bit にしたときの色の段差（縞）を、目に見えない細かいざらつきで隠す
	color += (InterleavedGradientNoise(input.svPosition.xy) - 0.5f) / 255.0f;
	return float4(saturate(color), 1.0f);
}

// ---------- FXAA：色の差が大きい輪郭を見つけて、輪郭に沿ってぼかす ----------

float PerceptualLuma(float3 color)
{
	return sqrt(Luminance(color));
}

float4 PSFxaa(FullscreenOutput input) : SV_Target
{
	const float2 texel = g_screenSize.zw;
	const float3 colorCenter = g_source.SampleLevel(g_linearClamp, input.uv, 0).rgb;
	const float lumaNW = PerceptualLuma(g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-1, -1), 0).rgb);
	const float lumaNE = PerceptualLuma(g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(1, -1), 0).rgb);
	const float lumaSW = PerceptualLuma(g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(-1, 1), 0).rgb);
	const float lumaSE = PerceptualLuma(g_source.SampleLevel(g_linearClamp, input.uv + texel * float2(1, 1), 0).rgb);
	const float lumaCenter = PerceptualLuma(colorCenter);

	const float lumaMin = min(lumaCenter, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
	const float lumaMax = max(lumaCenter, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));

	// まわりとの明るさの差が小さい所は、輪郭ではないのでそのまま
	if (lumaMax - lumaMin < max(0.0312f, lumaMax * 0.125f))
	{
		return float4(colorCenter, 1.0f);
	}

	// 輪郭に沿った向きを出す
	float2 direction;
	direction.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
	direction.y = (lumaNW + lumaSW) - (lumaNE + lumaSE);
	const float reduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.03125f, 0.0078125f);
	const float scale = 1.0f / (min(abs(direction.x), abs(direction.y)) + reduce);
	direction = clamp(direction * scale, -8.0f, 8.0f) * texel;

	const float3 narrow = 0.5f * (
		g_source.SampleLevel(g_linearClamp, input.uv + direction * (1.0f / 3.0f - 0.5f), 0).rgb +
		g_source.SampleLevel(g_linearClamp, input.uv + direction * (2.0f / 3.0f - 0.5f), 0).rgb);
	const float3 wide = narrow * 0.5f + 0.25f * (
		g_source.SampleLevel(g_linearClamp, input.uv + direction * -0.5f, 0).rgb +
		g_source.SampleLevel(g_linearClamp, input.uv + direction * 0.5f, 0).rgb);

	// 広く取りすぎて輪郭の外の色まで混ざったら、狭いほうを使う
	const float lumaWide = PerceptualLuma(wide);
	return float4((lumaWide < lumaMin || lumaWide > lumaMax) ? narrow : wide, 1.0f);
}
