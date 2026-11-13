// 夕方（太陽が低い時間）の空の色を、見ている向きから計算する。
// 背景として描くのにも、物に映り込む空の画像を焼き込むのにも、同じ関数を使う。
#ifndef SKY_HLSLI
#define SKY_HLSLI

#include "Noise.hlsli"

float3 SkyColor(float3 direction, float3 sunDirection, bool withSunDisk)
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
	return sky * 1.15f;
}

#endif
