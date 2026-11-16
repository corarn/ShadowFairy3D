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

static const int SSAO_SAMPLE_COUNT = 16;

// 黄金角（ラジアン）。サンプルを1つ置くたびにこの角度ずつ回すと、らせん状にむらなく散らばる
static const float GOLDEN_ANGLE = 2.399963f;

// 「埋まっている」と数えるのに必要な、面からの最低の差（m）。これより小さい差は、面の細かいでこぼこ（の計算誤差）とみなす
static const float SSAO_MIN_DEPTH_GAP = 0.03f;

float PSAmbientOcclusion(FullscreenOutput input) : SV_Target
{
	const float depth = g_depthTexture.SampleLevel(g_pointClamp, input.uv, 0).r;
	if (depth >= 1.0f)
	{
		return 1.0f;
	}

	const float3 position = ReconstructSceneWorldPosition(input.uv, depth);
	const float3 normal = SafeNormalize(g_normalTexture.SampleLevel(g_pointClamp, input.uv, 0).xyz);

	// 面に沿った2本の軸を作る（面の上の半球にサンプルを置くため）
	const float3 helper = (abs(normal.y) < 0.99f) ? float3(0, 1, 0) : float3(1, 0, 0);
	const float3 tangent = normalize(cross(helper, normal));
	const float3 bitangent = cross(normal, tangent);

	const float radius = g_passParams0.x;
	// 回す角度と、近く～遠くへの散らし方を、ピクセルごとに別のノイズでずらす。
	// 同じノイズを両方に使うと模様がそろって縞に見えるので、2つ目は画面の位置をずらして作る
	const float rotation = InterleavedGradientNoiseForScene(input.svPosition.xy, input.uv) * 2.0f * PI;
	const float jitter = InterleavedGradientNoiseForScene(input.svPosition.yx + float2(17.0f, 59.0f), input.uv);

	// 面を少し浮かせた所から調べる。面そのものの奥行きの誤差で、平らな床が暗くなるのを防ぐ
	const float3 origin = position + normal * 0.02f;

	float occlusion = 0.0f;
	for (int i = 0; i < SSAO_SAMPLE_COUNT; i++)
	{
		// らせん状に、近くから遠くへ散らす。近いサンプルほど多く置く（すき間の細い暗さを拾うため）
		const float t = (i + jitter) / SSAO_SAMPLE_COUNT;
		const float angle = rotation + i * GOLDEN_ANGLE;
		const float elevation = sqrt(1.0f - t * 0.85f);
		const float spread = sqrt(1.0f - elevation * elevation);
		const float3 direction = tangent * cos(angle) * spread + bitangent * sin(angle) * spread + normal * elevation;
		const float3 samplePosition = origin + direction * radius * lerp(0.1f, 1.0f, t * t);

		const float4 clip = mul(float4(samplePosition, 1.0f), g_viewProj);
		const float2 sampleUv = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
		const float sceneDepth = g_depthTexture.SampleLevel(g_pointClamp, sampleUv, 0).r;
		// sampleUv は、ずらし込みの g_viewProj で画面へ戻した位置なので、逆算も同じずらし込みのまま行う（同じ視線の上で比べる）
		const float3 scenePosition = ReconstructWorldPosition(sampleUv, sceneDepth);

		// サンプルの点より手前に実際の面があれば、そこは物に埋まっている＝まわりがふさがれている
		const float sceneDistance = length(scenePosition - g_cameraPos.xyz);
		const float sampleDistance = length(samplePosition - g_cameraPos.xyz);
		const float isBlocked = (sceneDistance < sampleDistance - SSAO_MIN_DEPTH_GAP) ? 1.0f : 0.0f;

		// 遠く離れた手前の物（関係ない物）で暗くならないよう、ふさいでいる面が、調べている点の近くにあるときだけ数える。
		// 前は「カメラからの距離の差」で比べていたので、斜めに見る床の上では、遠い手すりでも数えてしまっていた。3D の距離で比べる
		const float blockerDistance = length(scenePosition - position);
		const float rangeWeight = 1.0f - smoothstep(radius * 0.8f, radius * 1.6f, blockerDistance);

		// 面の正面にある物ほど、よく光をさえぎる（面の横にある物は、少しだけ）
		const float facing = saturate(dot(normalize(scenePosition - position + normal * 0.001f), normal) * 0.8f + 0.5f);
		occlusion += isBlocked * rangeWeight * facing;
	}

	const float strength = g_passParams0.y;
	return saturate(1.0f - occlusion / SSAO_SAMPLE_COUNT * strength);
}

// SSAO のざらつきを消すぼかし。奥行きや面の向きが大きく違う所とは混ぜない（物の輪郭をまたいでにじませないため）
static const int SSAO_BLUR_RADIUS = 4;

// 奥行きの差を、カメラからの距離の何割まで「同じ面」とみなすか。
// 前は「差が 0.4m まで」と決めていたので、遠くの床は斜めに見るほど差が大きくなり、ぼけずにざらざらが残っていた
static const float SSAO_BLUR_DEPTH_TOLERANCE = 0.04f;

float PSAmbientOcclusionBlur(FullscreenOutput input) : SV_Target
{
	const float2 stepUv = g_passParams0.xy;
	const float centerDepth = g_depthTexture.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float centerDistance = length(ReconstructSceneWorldPosition(input.uv, centerDepth) - g_cameraPos.xyz);
	const float3 centerNormal = SafeNormalize(g_normalTexture.SampleLevel(g_pointClamp, input.uv, 0).xyz);
	const float depthTolerance = max(centerDistance * SSAO_BLUR_DEPTH_TOLERANCE, 0.02f);

	float sum = 0.0f;
	float weightSum = 0.0f;
	for (int i = -SSAO_BLUR_RADIUS; i <= SSAO_BLUR_RADIUS; i++)
	{
		const float2 uv = input.uv + stepUv * i;
		const float sampleDepth = g_depthTexture.SampleLevel(g_pointClamp, uv, 0).r;
		const float sampleDistance = length(ReconstructSceneWorldPosition(uv, sampleDepth) - g_cameraPos.xyz);
		const float3 sampleNormal = SafeNormalize(g_normalTexture.SampleLevel(g_pointClamp, uv, 0).xyz);

		// 釣り鐘形の重み（真ん中ほど強い）× 奥行きが近いほど強い × 面の向きがそろっているほど強い
		const float gaussian = exp(-(i * i) / (2.0f * 2.5f * 2.5f));
		const float depthWeight = saturate(1.0f - abs(sampleDistance - centerDistance) / depthTolerance);
		// 石畳の細かいでこぼこ（面の向きの小さな揺れ）では切らないよう、ゆるめにする。角をまたぐ所（向きが大きく違う所）だけ混ぜない
		const float normalWeight = pow(saturate(dot(sampleNormal, centerNormal)), 3.0f);
		const float weight = gaussian * depthWeight * normalWeight + ((i == 0) ? 0.0001f : 0.0f);
		sum += g_source.SampleLevel(g_pointClamp, uv, 0).r * weight;
		weightSum += weight;
	}
	return sum / max(weightSum, 0.0001f);
}
