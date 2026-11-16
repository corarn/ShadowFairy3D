// ボリュームフォグ。空気の中の霧が光を受けて見える「光のすじ」（月の光・ランタン・水晶）と、谷にたまる霧を足す。
// 2 段に分けて描く：
//   1. PSScatter  : 画面の縦横 1/4 の大きさで、カメラから各ピクセルまでを何歩かに分けて進み（レイマーチ）、霧が受けた光と、霧の向こうが透けて見える割合を求める
//   2. PSBlur     : 1/4 の大きさのまま、横 → 縦の 2 回、奥行きを見ながらぼかす（歩き始めのずらしで出た点々・影の境目の市松模様を消す）
//   3. PSComposite: 画面の大きさで、1/4 の大きさの結果を奥行きを見ながら拡大して、今の絵に重ねる（物の輪郭で霧がにじまないように）
#include "Common.hlsli"
#include "Noise.hlsli"

// FullscreenDrawer::SetPassConstants で渡す数値
//   g_passParams0: xy = 1/4 の大きさの画像の 1 ピクセルの大きさ（uv）, z = 映画っぽさ（0 = 遊んでいる最中, 1 = タイトルなど）, w = 谷の霧を使うか（1 = 使う）
//   g_passParams1: xy = PSBlur で 1 歩ずらす量（uv。横なら (1ピクセル, 0)、縦なら (0, 1ピクセル)）
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;
	float4 g_passParams1;
};

// ---- 霧の形を決める数（長さは m） ----
static const int MARCH_STEP_COUNT = 20;				// カメラから進む歩数。少なくても、歩き始めをずらすので縞は目立たない
static const float MAX_MARCH_DISTANCE = 90.0f;		// これより遠くは、Lighting.hlsl の遠くの霧に任せる
static const float AMBIENT_DENSITY = 0.006f;		// どこにでもある薄い霧の濃さ（1m あたり）
static const float VALLEY_DENSITY = 0.07f;			// 谷の底の霧の濃さ（1m あたり）
static const float VALLEY_TOP_HEIGHT = 0.0f;		// これより低いと谷の霧が出はじめる
static const float VALLEY_FULL_DEPTH = 9.0f;		// VALLEY_TOP_HEIGHT からこれだけ下で、谷の霧がいちばん濃くなる
static const float ARENA_RADIUS = 12.0f;			// 広場の半径。遊ぶ場所なので霧を薄くする
static const float ARENA_FADE_WIDTH = 4.0f;			// 広場の端から、霧がふつうの濃さに戻るまでの幅
static const float ARENA_DENSITY_SCALE = 0.12f;		// 広場の上の霧の濃さの倍率
static const float NOISE_SCALE = 0.11f;				// 霧のむらの細かさ（1m あたりの模様の数）
static const float3 WIND_VELOCITY = float3(0.35f, 0.04f, 0.18f);	// 霧のむらが流れる速さ（m/秒）
static const int NOISE_OCTAVE_COUNT = 2;			// むらを重ねる数。霧はぼやけたものなので 2 つで足りる（3 つにすると重い）

// ---- 霧の光り方 ----
static const float MOON_SCATTER_STRENGTH = 0.55f;	// 月の光を霧がどれだけ受けるか
static const float MOON_PHASE_G = 0.55f;			// 月の方向を見たときに強く光る度合い（0 = どの向きも同じ, 1 に近いほど前に集まる）
static const float3 VALLEY_GLOW_COLOR = float3(0.06f, 0.32f, 0.72f);	// 谷の霧が自分で持つ、水色の明るさ（滝のしぶきが光っている感じ）
static const float3 VALLEY_MOON_TINT = float3(0.45f, 0.75f, 1.10f);	// 谷の底では、月の光も水色に寄せる（灰色のもやに見えないように）
static const float VALLEY_GLOW_DEEP_BOOST = 1.2f;	// 谷のいちばん底で、光をどれだけ強くするか（底が青く光って見えるように）
static const float3 AMBIENT_FOG_COLOR = float3(0.020f, 0.018f, 0.045f);	// 空からの弱い光を受けた霧の色（夜の紫）
static const float HALO_DENSITY = 0.05f;			// 点光源のまわりのにじみに使う霧の濃さ（谷の霧とは別に、どこにでもある）
static const float HALO_CORE_RADIUS = 0.35f;		// 光のすぐそばで明るくなりすぎないための、芯の大きさ
static const float ARENA_HALO_SCALE = 0.4f;			// 広場の上のにじみの倍率（リングや弾の光で、予告が白くならないように）
static const float CINEMATIC_DENSITY_SCALE = 1.6f;	// タイトルなど遊んでいないときは、霧を濃くして雰囲気を出す
static const float SHADOW_BIAS = 0.0008f;			// 影の画像と比べるときのずれ（自分の影に入る縞を防ぐ）
static const float MIN_TRANSMITTANCE = 0.3f;		// 霧の向こうが、少なくともこれだけは透けて見えるようにする

// ---- 拡大のしかた ----
static const float DEPTH_WEIGHT_SHARPNESS = 6.0f;	// 奥行きの差をどれだけ厳しく見るか（大きいほど輪郭でにじまない）

Texture2D g_color : register(t0);		// 今の絵（HDR）。PSComposite で使う
Texture2D g_depth : register(t1);		// 奥行き
Texture2D g_shadowMap : register(t2);	// 月から見た奥行き。PSScatter で使う
Texture2D g_fogHalf : register(t3);		// 1/4 の大きさの霧（rgb = 霧が受けた光, a = 透けて見える割合）。PSBlur と PSComposite で使う

// 広場の上かどうか（1 = 広場の真上, 0 = 広場の外）
float ArenaMask(float3 position)
{
	const float inside = 1.0f - saturate((length(position.xz) - ARENA_RADIUS) / ARENA_FADE_WIDTH);
	const float above = saturate(position.y + 1.0f);
	return inside * above;
}

// 谷の霧の割合（0 = 谷の上, 1 = 谷の底）
float ValleyAmount(float3 position)
{
	const float depthBelow = saturate((VALLEY_TOP_HEIGHT - position.y) / VALLEY_FULL_DEPTH);
	return depthBelow * depthBelow * g_passParams0.w;
}

// その点の霧の濃さ（1m あたり）
float FogDensity(float3 position, float valley, float time)
{
	// ゆっくり流れるむら。0.3～1.7 倍の濃さにする。
	// 起動時に焼いた 3D のノイズを 1 回読むだけにする（前は 1 歩ごとにハッシュを 16 回計算していて、霧のいちばん重い所だった）
	const float noise = NoiseVolumeFbmLevel0(position * NOISE_SCALE - WIND_VELOCITY * NOISE_SCALE * time, NOISE_OCTAVE_COUNT);
	const float variation = lerp(0.3f, 1.7f, noise);
	const float density = (AMBIENT_DENSITY + VALLEY_DENSITY * valley) * variation;
	return density * lerp(1.0f, ARENA_DENSITY_SCALE, ArenaMask(position));
}

// 月の光が届いているか（1 = 届く, 0 = 影の中）。影の画像の外は届いていることにする
float MoonVisibility(float3 position)
{
	const float4 shadowClip = mul(float4(position, 1.0f), g_shadowViewProj);
	const float2 shadowUv = float2(shadowClip.x * 0.5f + 0.5f, 0.5f - shadowClip.y * 0.5f);
	if (any(shadowUv < 0.0f) || any(shadowUv > 1.0f) || shadowClip.z > 1.0f)
	{
		return 1.0f;
	}
	return g_shadowMap.SampleCmpLevelZero(g_shadowSampler, shadowUv, shadowClip.z - SHADOW_BIAS);
}

// 光が霧に当たって、見る向きにどれだけはね返るか（ヘニエイ・グリーンスタインの式。光の方向を見るほど明るい）
float PhaseHenyeyGreenstein(float cosAngle, float g)
{
	const float g2 = g * g;
	const float denominator = max(1.0f + g2 - 2.0f * g * cosAngle, 1.0e-4f);
	return (1.0f - g2) / (4.0f * PI * denominator * sqrt(denominator));
}

// 点光源のまわりのにじみ。光までの距離の 2 乗で弱まる明るさを、視線にそって 0～rayLength まで足し合わせた値を、式で一度に出す
//   ∫ 1 / (h² + (t - t0)²) dt = (atan((rayLength - t0) / h) - atan(-t0 / h)) / h
float3 PointLightHalo(float3 rayOrigin, float3 rayDirection, float rayLength)
{
	float3 halo = 0.0f;
	const int lightCount = (int)g_misc.z;
	for (int i = 0; i < lightCount; i++)
	{
		const float3 toLight = g_lightPosRadius[i].xyz - rayOrigin;
		const float closestT = dot(toLight, rayDirection);	// 視線の上で、光にいちばん近い点までの距離
		const float closestDistance = length(toLight - rayDirection * closestT);
		const float radius = g_lightPosRadius[i].w;
		if (closestDistance >= radius)
		{
			continue;
		}

		const float h = sqrt(closestDistance * closestDistance + HALO_CORE_RADIUS * HALO_CORE_RADIUS);
		const float integral = (atan((rayLength - closestT) / h) - atan(-closestT / h)) / h;

		// 届く距離の近くで、なめらかに 0 にする（Lighting.hlsl と同じ形）
		const float falloff = saturate(1.0f - pow(closestDistance / radius, 4.0f));
		const float arenaScale = lerp(1.0f, ARENA_HALO_SCALE, ArenaMask(g_lightPosRadius[i].xyz));
		halo += g_lightColor[i].rgb * (integral * falloff * falloff * arenaScale / (4.0f * PI));
	}
	return halo * HALO_DENSITY;
}

// 1. 1/4 の大きさで、霧が受けた光と、透けて見える割合を求める
float4 PSScatter(FullscreenOutput input) : SV_Target
{
	const float depth = g_depth.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float3 cameraPosition = g_cameraPos.xyz;
	const float time = g_cameraPos.w;
	const float cinematic = g_passParams0.z;

	// 空（何も描かれていない所）は、決まった距離まで進む。崖の下の空間にたまった霧が見えるように
	const float3 farPosition = ReconstructSceneWorldPosition(input.uv, depth);
	const float3 toFar = farPosition - cameraPosition;
	const float surfaceDistance = (depth >= 1.0f) ? MAX_MARCH_DISTANCE : length(toFar);
	const float3 rayDirection = toFar / max(length(toFar), 1.0e-4f);
	const float rayLength = min(surfaceDistance, MAX_MARCH_DISTANCE);

	const float stepLength = rayLength / MARCH_STEP_COUNT;
	// 動く物の上では、ずらしをフレームごとに変えない（前の絵をあまり混ぜないので、変えると霧のざらつきがそのままちらつきに見える）
	const float jitter = InterleavedGradientNoiseForScene(input.svPosition.xy, input.uv);
	const float densityScale = lerp(1.0f, CINEMATIC_DENSITY_SCALE, cinematic);

	const float3 moonDirection = normalize(g_sunDirection.xyz);
	const float moonPhase = PhaseHenyeyGreenstein(dot(rayDirection, moonDirection), MOON_PHASE_G);
	const float3 moonLight = g_sunColor.rgb * (moonPhase * MOON_SCATTER_STRENGTH);

	float3 scattered = 0.0f;
	float transmittance = 1.0f;
	for (int i = 0; i < MARCH_STEP_COUNT; i++)
	{
		// 歩き始めをピクセルごとにずらす。少ない歩数でも縞が出ず、細かいざらつきになる
		const float t = (i + jitter) * stepLength;
		const float3 position = cameraPosition + rayDirection * t;
		const float valley = ValleyAmount(position);
		const float density = FogDensity(position, valley, time) * densityScale;

		// この点の霧が受ける光：月（影の中なら 0）＋ 空からの弱い光 ＋ 谷の水色の光
		//   谷の底ほど、月の光を水色に寄せ、谷の光を強くする（深いほど青く光る）
		const float3 moonTint = lerp(float3(1.0f, 1.0f, 1.0f), VALLEY_MOON_TINT, valley);
		const float3 valleyGlow = VALLEY_GLOW_COLOR * (valley * (1.0f + VALLEY_GLOW_DEEP_BOOST * valley));
		const float3 light = moonLight * moonTint * MoonVisibility(position) + AMBIENT_FOG_COLOR + valleyGlow;

		// 1 歩ぶんの霧で、光がどれだけ足されて、向こうがどれだけ隠れるか
		const float stepOpacity = 1.0f - exp(-density * stepLength);
		scattered += light * stepOpacity * transmittance;
		transmittance *= 1.0f - stepOpacity;
	}

	// 点光源のにじみは、霧の濃さに関係なく、決まった濃さの空気で出す（遠くまで届くと、ぼやけすぎるので向こうの隠れ方は見ない）
	scattered += PointLightHalo(cameraPosition, rayDirection, rayLength) * densityScale * transmittance;

	return float4(scattered, max(transmittance, MIN_TRANSMITTANCE));
}

// ---- ぼかし方 ----
static const int BLUR_RADIUS = 2;					// 片側に読む数（全部で 5 か所）。横と縦の 2 回で、5×5 の範囲をならす
static const float BLUR_SIGMA = 1.5f;				// 釣り鐘形の重みの広がり（1/4 の大きさのピクセル数）

// 1/4 の大きさの画像の上で、その uv の点が表す面までの、カメラからの距離（m）。
// PSScatter が読んだのと同じ奥行き（同じ uv を点で読む）を使う
float HalfResDistance(float2 uv)
{
	const float depth = g_depth.SampleLevel(g_pointClamp, uv, 0).r;
	return length(ReconstructSceneWorldPosition(uv, depth) - g_cameraPos.xyz);
}

// 2. 1/4 の大きさのまま、横か縦の一方向にぼかす（2 回呼んで、横 → 縦）。
// 奥行きが大きく違う所（物の輪郭の向こう側）とは混ぜないので、猫や柱の輪郭で霧がにじまない
float4 PSBlur(FullscreenOutput input) : SV_Target
{
	const float2 stepUv = g_passParams1.xy;
	const float distanceHere = HalfResDistance(input.uv);

	float4 sum = 0.0f;
	float totalWeight = 0.0f;
	[unroll]
	for (int i = -BLUR_RADIUS; i <= BLUR_RADIUS; i++)
	{
		const float2 sampleUv = input.uv + stepUv * i;
		const float gaussian = exp(-(i * i) / (2.0f * BLUR_SIGMA * BLUR_SIGMA));
		const float depthDifference = abs(HalfResDistance(sampleUv) - distanceHere) / max(distanceHere, 1.0f);
		const float weight = gaussian * exp(-depthDifference * DEPTH_WEIGHT_SHARPNESS * DEPTH_WEIGHT_SHARPNESS) + ((i == 0) ? 1.0e-4f : 0.0f);
		sum += g_fogHalf.SampleLevel(g_pointClamp, sampleUv, 0) * weight;
		totalWeight += weight;
	}
	return sum / totalWeight;
}

// 3. 1/4 の大きさの結果を、奥行きの近いものだけを使って拡大し、今の絵に重ねる
float4 PSComposite(FullscreenOutput input) : SV_Target
{
	const float3 sceneColor = g_color.SampleLevel(g_pointClamp, input.uv, 0).rgb;
	const float depth = g_depth.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float distanceHere = length(ReconstructSceneWorldPosition(input.uv, depth) - g_cameraPos.xyz);

	// 近くにある 1/4 の大きさの 4 ピクセルを、位置の近さ × 奥行きの近さで混ぜる
	const float2 halfTexel = g_passParams0.xy;
	const float2 halfPixel = input.uv / halfTexel - 0.5f;
	const float2 basePixel = floor(halfPixel);
	const float2 fraction = halfPixel - basePixel;

	float4 fog = 0.0f;
	float totalWeight = 0.0f;
	for (int y = 0; y <= 1; y++)
	{
		for (int x = 0; x <= 1; x++)
		{
			const float2 sampleUv = (basePixel + float2(x, y) + 0.5f) * halfTexel;
			// PSScatter が、その 1/4 の大きさのピクセルで読んだのと同じ奥行き
			const float sampleDepth = g_depth.SampleLevel(g_pointClamp, sampleUv, 0).r;
			const float sampleDistance = length(ReconstructSceneWorldPosition(sampleUv, sampleDepth) - g_cameraPos.xyz);
			const float bilinear = (x == 0 ? 1.0f - fraction.x : fraction.x) * (y == 0 ? 1.0f - fraction.y : fraction.y);
			const float depthDifference = abs(sampleDistance - distanceHere) / max(distanceHere, 1.0f);
			const float weight = bilinear * exp(-depthDifference * DEPTH_WEIGHT_SHARPNESS * DEPTH_WEIGHT_SHARPNESS) + 1.0e-4f;
			fog += g_fogHalf.SampleLevel(g_pointClamp, sampleUv, 0) * weight;
			totalWeight += weight;
		}
	}
	fog /= totalWeight;

	return float4(sceneColor * fog.a + fog.rgb, 1.0f);
}
