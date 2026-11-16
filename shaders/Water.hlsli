// 谷底の水面の見た目。Mesh.hlsl が、VSOutput と ObjectConstants を決めた後に読み込む（単独では使えない）。
// G バッファに書く値（色・面の向き・ざらつき・自分で光る色）を、ここで決める。
// 目標は、お手本の絵の「青く光る谷の水」。ただし遊ぶときのカメラで広場の外へ目が行かないよう、光は滝のまわりに集める
#ifndef WATER_HLSLI
#define WATER_HLSLI

// ---- 水面の形を決める値（ArenaScene.cpp の滝の置き方と合わせる）----
// 広場の崖から落ちる滝：広場の中心からの距離（m）と、門（90 度ごと）からずらした角度（ラジアン）
static const float WATER_PLAZA_FALL_DISTANCE = 15.3f;
static const float WATER_PLAZA_FALL_ANGLE_RAD = 0.30f;
static const float WATER_HALF_PI = 1.5707963f;

// 泡の輪が広がる範囲（滝の落ちる所からの距離 m）と、輪の間隔（m）・広がる速さ（m/秒）
static const float WATER_FOAM_RADIUS = 7.0f;
static const float WATER_FOAM_RING_SPACING = 1.6f;
static const float WATER_FOAM_SPEED = 0.9f;

// 光るすじが見える範囲（広場の中心からの距離 m）。これより遠くは暗い水にして、目が外へ行かないようにする
static const float WATER_GLOW_NEAR = 16.0f;
static const float WATER_GLOW_FAR = 70.0f;

// つるつるの水面のざらつき（映り込みが乗るよう、小さくする）と、泡のざらつき
static const float WATER_ROUGHNESS = 0.04f;
static const float WATER_FOAM_ROUGHNESS = 0.55f;

// ノイズの繰り返しの長さ。水面は広いので、繰り返しが見えないよう大きくする
static const float WATER_NOISE_PERIOD = 1024.0f;

// 1つの向きに進む、さざ波（高さが sin の形の波）。
// 返り値：x = 高さ（m）、yz = 高さの傾き（x 方向と z 方向）。傾きから面の向きを作る
float3 WaterWave(float2 position, float2 direction, float frequency, float amplitude, float speed, float time)
{
	const float phase = dot(position, direction) * frequency - time * speed;
	const float slope = amplitude * frequency * cos(phase);
	return float3(amplitude * sin(phase), slope * direction);
}

// 広場の崖から落ちる 8 本の滝のうち、いちばん近いものまでの距離（m）。
// 滝は「門の左右 0.30 ラジアン」にあるので、自分のいる 90 度の区切りの、両はしの 2 本だけ調べればよい
float NearestPlazaFallDistance(float2 position)
{
	const float angle = atan2(position.y, position.x);
	const float gateAngle = floor(angle / WATER_HALF_PI) * WATER_HALF_PI;
	const float angleA = gateAngle + WATER_PLAZA_FALL_ANGLE_RAD;
	const float angleB = gateAngle + WATER_HALF_PI - WATER_PLAZA_FALL_ANGLE_RAD;
	const float2 fallA = float2(cos(angleA), sin(angleA)) * WATER_PLAZA_FALL_DISTANCE;
	const float2 fallB = float2(cos(angleB), sin(angleB)) * WATER_PLAZA_FALL_DISTANCE;
	return min(length(position - fallA), length(position - fallB));
}

// 滝の落ちる所の泡の輪。外へ広がっていく白い輪を、ノイズでちぎる。
// fallDistance = いちばん近い滝までの距離（m）。滝のまわりだけで呼ぶ（遠い所は計算を飛ばして軽くする）
void ApplyWaterFoam(float2 position, float fallDistance, float time, inout float3 albedo, inout float3 normal, inout float roughness, inout float3 emissive)
{
	const float ringPhase = frac((fallDistance - time * WATER_FOAM_SPEED) / WATER_FOAM_RING_SPACING);
	const float ring = smoothstep(0.0f, 0.25f, ringPhase) * (1.0f - smoothstep(0.25f, 0.55f, ringPhase));
	const float breakUp = smoothstep(0.35f, 0.65f, Fbm(position * 1.4f + float2(time * 0.3f, -time * 0.2f), WATER_NOISE_PERIOD, 3));
	const float foamFade = 1.0f - smoothstep(1.0f, WATER_FOAM_RADIUS, fallDistance);
	// 落ちる所のすぐそばは、輪ではなく一面の泡
	const float foamCore = 1.0f - smoothstep(0.6f, 2.4f, fallDistance + (breakUp - 0.5f) * 1.5f);
	const float foam = saturate(max(ring * breakUp * foamFade, foamCore));

	albedo = lerp(albedo, float3(0.55f, 0.70f, 0.80f), foam * 0.8f);
	roughness = lerp(roughness, WATER_FOAM_ROUGHNESS, foam);
	normal = normalize(lerp(normal, float3(0.0f, 1.0f, 0.0f), foam * 0.7f));
	// 泡は、滝の青い光を受けて、うっすら水色に光る
	emissive += float3(0.10f, 0.32f, 0.45f) * foam;
}

// 材質の値（ArenaScene.cpp の water）は使わず、ここで全部決め直す
void ShadeWater(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float3 emissive)
{
	const float2 position = input.worldPosition.xz;
	const float time = g_cameraPos.w;
	const float fromCenter = length(position);

	// ---- さざ波：向きと細かさの違う波を 4 つ重ねる ----
	float3 wave = WaterWave(position, normalize(float2(0.8f, 0.6f)), 0.55f, 0.060f, 1.1f, time);
	wave += WaterWave(position, normalize(float2(-0.4f, 0.9f)), 1.30f, 0.025f, 1.7f, time);
	wave += WaterWave(position, normalize(float2(0.9f, -0.3f)), 2.70f, 0.010f, 2.4f, time);
	wave += WaterWave(position, normalize(float2(-0.7f, -0.7f)), 4.10f, 0.005f, 3.1f, time);

	// 規則的な波だけだと模様が見えてしまうので、ノイズの傾き（隣との差）で形を崩す。時間で流す
	const float2 drift = float2(0.35f, 0.20f) * time;
	const float rippleStep = 0.08f;
	const float rippleScale = 1.8f;
	// 水面は画面の広い所をおおうので、ノイズは 2 段だけにして軽くする
	const float ripple0 = Fbm(position * rippleScale + drift, WATER_NOISE_PERIOD, 2);
	const float rippleX = Fbm((position + float2(rippleStep, 0.0f)) * rippleScale + drift, WATER_NOISE_PERIOD, 2);
	const float rippleZ = Fbm((position + float2(0.0f, rippleStep)) * rippleScale + drift, WATER_NOISE_PERIOD, 2);
	const float2 rippleSlope = float2(rippleX - ripple0, rippleZ - ripple0) / rippleStep * 0.05f;

	// 遠くの水面は、細かい波がピクセルより小さくなってちらつくので、遠いほど平らにする
	const float viewDistance = length(g_cameraPos.xyz - input.worldPosition);
	const float waveFade = 1.0f / (1.0f + viewDistance * 0.012f);
	const float2 slope = (wave.yz + rippleSlope) * waveFade;
	normal = normalize(float3(-slope.x, 1.0f, -slope.y));

	// ---- 場所による色の濃淡：崖に近い浅い所は青緑、遠い深い所は暗い紺。大きなむらも足す ----
	const float depthAmount = smoothstep(WATER_GLOW_NEAR, WATER_GLOW_FAR, fromCenter);
	const float patch = Fbm(position * 0.05f + 7.3f, WATER_NOISE_PERIOD, 4);
	const float3 shallowColor = float3(0.020f, 0.070f, 0.090f);
	const float3 deepColor = float3(0.006f, 0.014f, 0.040f);
	albedo = lerp(shallowColor, deepColor, saturate(depthAmount + (patch - 0.5f) * 0.6f));
	roughness = WATER_ROUGHNESS;

	// ---- 水色に光るすじ：水の中の光が、波でゆがんだ網目に見える（コースティクス＝光が集まってできる模様）----
	// 網目は、ボロノイ（近い点で分けたます目）の「境目」を細い線にして作る。2 枚を別の速さで流して重ねる。
	// 水は崖から外へ流れていくので、網目を「流れの向き（広場から外向き）」に引きのばして、すじに見せる
	const float2 outward = position / max(fromCenter, 1.0f);
	const float2 flowPosition = float2(dot(position, outward) * 0.35f, dot(position, float2(-outward.y, outward.x)));
	const float2 warp = float2(ValueNoise(position * 0.12f + time * 0.05f, WATER_NOISE_PERIOD),
		ValueNoise(position * 0.12f + 31.0f - time * 0.04f, WATER_NOISE_PERIOD)) * 2.0f;
	const float2 cellsA = Voronoi((flowPosition + warp) * 0.45f - float2(time * 0.12f, 0.0f), WATER_NOISE_PERIOD);
	const float2 cellsB = Voronoi((flowPosition - warp) * 0.70f - float2(time * 0.20f, 0.0f) + 13.0f, WATER_NOISE_PERIOD);
	const float lineA = exp(-cellsA.y * cellsA.y / 0.020f);
	const float lineB = exp(-cellsB.y * cellsB.y / 0.012f);
	// 網目がどこまでも続くと「ひびの入った氷」に見えるので、大きなむらで、光る所と光らない所に分ける
	const float streakMask = smoothstep(0.36f, 0.66f, Fbm(position * 0.07f - outward * time * 0.15f + 51.0f, WATER_NOISE_PERIOD, 3));
	const float streak = (lineA * 0.65f + lineB * 0.45f) * streakMask;

	// 光は滝のまわりと崖の足元に集め、遠くへ行くほど消す（遊ぶときに、広場の外が明るくなりすぎないように）
	const float fallDistance = NearestPlazaFallDistance(position);
	const float nearFall = exp(-fallDistance * fallDistance / 90.0f);
	const float nearCliff = 1.0f - depthAmount;
	const float glowAmount = saturate(nearFall * 1.0f + nearCliff * 0.70f) * (0.6f + 0.8f * patch);
	const float3 glowColor = float3(0.14f, 0.80f, 1.20f);
	emissive = glowColor * (0.04f + streak * 0.95f) * glowAmount;

	// 深い所にも、ほんのわずかに青く光るすじを残す（真っ黒な穴に見えないように）
	emissive += float3(0.006f, 0.022f, 0.045f) * (0.4f + streak * 0.5f);

	// ---- 滝の落ちる所の泡の輪：外へ広がっていく白い輪を、ノイズでちぎる ----
	// 泡は滝のまわりだけなので、遠い所は計算を飛ばす（水面の大部分は、ここに入らない）
	if (fallDistance < WATER_FOAM_RADIUS)
	{
		ApplyWaterFoam(position, fallDistance, time, albedo, normal, roughness, emissive);
	}
}

#endif
