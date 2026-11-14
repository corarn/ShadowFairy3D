// くぼみの暗さ（SSAO）：物と物が近い所・くぼんだ所を暗くする。画面の半分の大きさで計算して、ぼかしてから使う
#include "Common.hlsli"

// SceneRenderer が SetPassConstants で渡す数値。中身の意味は、下のそれぞれの関数に書いてある
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;
	float4 g_passParams1;
};

Texture2D g_source : register(t0);
Texture2D g_normalTexture : register(t2);
Texture2D g_depthTexture : register(t3);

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
