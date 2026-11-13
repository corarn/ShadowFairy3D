// 夕方（太陽が低い時間）の空の色を、見ている向きから計算する。
// 背景として描くのにも、物に映り込む空の画像を焼き込むのにも、同じ関数を使う。
#ifndef SKY_HLSLI
#define SKY_HLSLI

#include "Noise.hlsli"

// 夜の空。真上は深い藍色、地平線は紫。星と、月（sunDirection の向きに出る）がある。控室（戦いの前の庭）で使う
float3 NightSkyColor(float3 direction, float3 moonDirection, bool withMoonDisk)
{
	const float height = saturate(direction.y);
	const float3 zenith = float3(0.020f, 0.022f, 0.090f);
	const float3 horizon = float3(0.200f, 0.100f, 0.340f);
	float3 sky = lerp(horizon, zenith, pow(height, 0.5f));

	const float3 ground = float3(0.030f, 0.022f, 0.055f);
	sky = lerp(sky, ground, saturate(-direction.y * 5.0f));

	// 月のまわりは、うっすら明るい
	const float moonAmount = saturate(dot(direction, moonDirection));
	sky += float3(0.40f, 0.34f, 0.70f) * pow(moonAmount, 8.0f) * 0.45f;
	sky += float3(0.75f, 0.70f, 1.00f) * pow(moonAmount, 90.0f) * 0.8f;

	if (direction.y > 0.0f)
	{
		// 星。向きを細かいます目に分けて、ごく一部のますにだけ点を打つ。地平線の近くは、かすんで見えない
		const float3 scaled = direction * 110.0f;
		const float chosen = smoothstep(0.985f, 1.0f, Hash31(floor(scaled)));
		const float dotShape = saturate(1.0f - length(frac(scaled) - 0.5f) * 3.2f);
		sky += float3(0.90f, 0.90f, 1.00f) * chosen * dotShape * 2.2f * saturate(direction.y * 4.0f);

		// うすい雲。月の光で、ふちが紫に光る
		const float2 cloudPosition = direction.xz / (direction.y + 0.12f) * 1.1f;
		const float density = Fbm(cloudPosition + float2(9.1f, 4.3f), 1024.0f, 4);
		const float coverage = smoothstep(0.55f, 0.82f, density) * saturate(direction.y * 5.0f);
		const float3 cloud = lerp(float3(0.05f, 0.04f, 0.10f), float3(0.45f, 0.36f, 0.72f), pow(moonAmount, 2.0f));
		sky = lerp(sky, cloud, coverage * 0.6f);
	}

	if (withMoonDisk)
	{
		sky += float3(1.00f, 0.96f, 0.86f) * smoothstep(0.9955f, 0.9968f, moonAmount) * 5.0f;
	}
	return sky;
}

// 夕方の空（太陽が低い時間）
float3 EveningSkyColor(float3 direction, float3 sunDirection, bool withSunDisk)
{
	// 地平線は夕焼けの橙、真上は深い青
	const float height = saturate(direction.y);
	const float3 zenith = float3(0.07f, 0.17f, 0.46f);
	const float3 horizon = float3(0.95f, 0.56f, 0.32f);
	float3 sky = lerp(horizon, zenith, pow(height, 0.42f));

	// 地平線より下は、かすんだ暗い地面の色にする
	const float3 ground = float3(0.10f, 0.085f, 0.075f);
	sky = lerp(sky, ground, saturate(-direction.y * 5.0f));

	// 太陽のまわりは広くにじんで明るい
	const float sunAmount = saturate(dot(direction, sunDirection));
	sky += float3(1.0f, 0.50f, 0.20f) * pow(sunAmount, 6.0f) * 0.55f;
	sky += float3(1.0f, 0.72f, 0.45f) * pow(sunAmount, 48.0f) * 1.3f;

	// 雲。見上げる角度が浅いほど遠くの雲になるよう、向きを平らな面に投影する
	if (direction.y > 0.01f)
	{
		const float2 cloudPosition = direction.xz / (direction.y + 0.12f) * 1.1f;
		const float density = Fbm(cloudPosition + float2(3.7f, 1.3f), 1024.0f, 5);
		const float coverage = smoothstep(0.50f, 0.78f, density) * saturate(direction.y * 5.0f);

		// 太陽の側は桃色に照らされ、反対側は青みがかった灰色に沈む
		const float3 litCloud = float3(1.25f, 0.78f, 0.55f);
		const float3 shadedCloud = float3(0.32f, 0.30f, 0.42f);
		const float3 cloud = lerp(shadedCloud, litCloud, pow(sunAmount, 1.5f) * 0.85f + 0.15f * density);
		sky = lerp(sky, cloud, coverage * 0.85f);
	}

	if (withSunDisk)
	{
		sky += float3(1.0f, 0.82f, 0.60f) * smoothstep(0.9993f, 0.9997f, sunAmount) * 30.0f;
	}
	return sky * 0.80f;
}

// 空の色。昼（夕方）か夜かは、g_sunColor.a で決まる。
// （関数の途中で return すると「値が決まらないかもしれない」という警告が出るので、1つの変数に入れてから返す）
float3 SkyColor(float3 direction, float3 sunDirection, bool withSunDisk)
{
	float3 sky;
	if (g_sunColor.a > 0.5f)
	{
		sky = NightSkyColor(direction, sunDirection, withSunDisk);
	}
	else
	{
		sky = EveningSkyColor(direction, sunDirection, withSunDisk);
	}
	return sky;
}

#endif
