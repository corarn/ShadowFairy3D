// 夕方（太陽が低い時間）と夜の空の色を、見ている向きから計算する。
// 背景として描くのにも、物に映り込む空の画像（立方体の画像。SkyBake.hlsl）を焼き込むのにも、同じ関数を使う。
// 焼き込みは「月の向き・昼夜が変わったとき」に1回だけなので、時間で動くもの（星のまたたき）は背景のときだけにする
#ifndef SKY_HLSLI
#define SKY_HLSLI

#include "Noise.hlsli"

// ---- 夜空の形を決める値 ----
// 天の川の帯が通る大きな円の「軸」の向き。帯が、arena_low のカメラの向き（+X +Z の低い空）と、
// タイトルのカメラの右上（-Z の側、月とは反対）の両方を通るように選んだ（2 つの向きの外積）
static const float3 MILKY_WAY_AXIS = float3(-0.61f, 0.73f, 0.25f);
// 天の川の帯の太さ（軸との内積で測る。0.22 ≒ 帯の中心から ±13 度）
static const float MILKY_WAY_WIDTH = 0.22f;
// 月のかさ（氷の粒で光が曲がってできる輪）の半径。本物と同じ 22 度（ラジアン）
static const float MOON_HALO_RADIUS_RAD = 0.384f;
// 月の円盤のふち（月の向きとの内積）。この内側が月
static const float MOON_DISK_INNER = 0.9968f;
static const float MOON_DISK_OUTER = 0.9955f;

// 星の1層。向きを細かい立方体のます目に分けて、ごく一部のますにだけ点を打つ。
// cellCount = ます目の細かさ、density = 点を打つますの割合、radius = 点の半径（ますの大きさに対する割合）
// 返り値の rgb は色込みの明るさ。点の場所・明るさ・色は、ますの番号から決まる（毎フレーム同じ）
float3 StarLayer(float3 direction, float cellCount, float density, float radius, float brightness, float twinkleTime)
{
	const float3 scaled = direction * cellCount;
	const float3 cell = floor(scaled);
	const float pick = Hash31(cell);
	// 選ばれなかったますは 0（途中で return すると警告が出ることがあるので、最後に掛ける）
	const float chosen = step(1.0f - density, pick);

	// ますの中で、点の位置を少しずらす（格子に並んで見えないように）
	const float3 jitter = float3(Hash31(cell + 11.3f), Hash31(cell + 27.1f), Hash31(cell + 43.7f)) * 0.5f + 0.25f;
	const float gap = length(frac(scaled) - jitter);

	// 星はとても小さいので、ふちをぼかした点にする（ピクセルより小さい点が、ちらついて消えたり出たりしないように）
	const float shape = exp(-gap * gap / (radius * radius));

	// 明るさは、暗い星が多く明るい星が少ない（3乗で偏らせる）
	const float magnitude = Hash31(cell + 71.9f);
	float strength = (0.25f + 0.75f * magnitude * magnitude * magnitude) * brightness;

	// 色：多くは白、一部は青白い星、一部は橙の星
	const float temperature = Hash31(cell + 91.4f);
	float3 tint = float3(0.92f, 0.95f, 1.00f);
	tint = lerp(tint, float3(0.66f, 0.78f, 1.00f), smoothstep(0.65f, 0.85f, temperature));
	tint = lerp(tint, float3(1.00f, 0.78f, 0.55f), smoothstep(0.20f, 0.05f, temperature));

	// またたき（背景のときだけ、twinkleTime に時間が入ってくる）
	strength *= 0.75f + 0.25f * sin(twinkleTime * (2.0f + magnitude * 3.0f) + pick * 40.0f);
	return tint * shape * strength * chosen;
}

// 天の川。大きな円に沿った、雲のような光の帯。真ん中に、暗いちり（星の光をさえぎる雲）のすじが通る。
// 返り値：x = 帯の光の濃さ（0～1）、y = 帯のどこにいるか（星を増やすのに使う 0～1）
float2 MilkyWay(float3 direction)
{
	const float3 axis = normalize(MILKY_WAY_AXIS);
	const float fromCenter = dot(direction, axis);
	const float band = exp(-fromCenter * fromCenter / (MILKY_WAY_WIDTH * MILKY_WAY_WIDTH));

	// 帯の中の、ふわふわしたむら（大きな塊と細かな粒）
	const float cloud = Fbm3(direction * 5.0f + 3.1f, 4);
	const float grain = ValueNoise3(direction * 38.0f);
	float glow = band * smoothstep(0.25f, 0.65f, cloud) * (0.7f + 0.3f * grain);

	// 暗いちりのすじ。帯の中心より少しずらした所を、うねりながら通る
	const float laneNoise = Fbm3(direction * 9.0f + 17.0f, 3);
	const float lane = exp(-pow((fromCenter - 0.03f + (laneNoise - 0.5f) * 0.10f) / 0.045f, 2.0f));
	glow *= 1.0f - lane * 0.75f;
	return float2(saturate(glow), band);
}

// 夜の空。真上は深い藍色、地平線はうす紫にかすむ。
// 星（大きさと色の違う 3 層）・天の川・月に照らされたうすい雲・月のかさ・月（sunDirection の向き）がある。
// withMoonDisk が true のときは背景として描くとき（月の円盤と、星のまたたきを入れる）。false は焼き込み用
float3 NightSkyColor(float3 direction, float3 moonDirection, bool withMoonDisk)
{
	const float height = saturate(direction.y);
	const float3 zenith = float3(0.008f, 0.012f, 0.050f);
	const float3 horizon = float3(0.130f, 0.090f, 0.270f);
	float3 sky = lerp(horizon, zenith, pow(height, 0.45f));

	// 地平線の近くの、ほのかな明るさ。谷の青く光る水と霧が、低い空を青白く照らしている
	sky += float3(0.050f, 0.080f, 0.170f) * exp(-height * 9.0f);

	const float3 ground = float3(0.030f, 0.024f, 0.060f);
	sky = lerp(sky, ground, saturate(-direction.y * 5.0f));

	// 月のまわりは、うっすら明るい（大気で光が散らばる）
	const float moonAmount = saturate(dot(direction, moonDirection));
	sky += float3(0.30f, 0.30f, 0.62f) * pow(moonAmount, 8.0f) * 0.40f;
	sky += float3(0.75f, 0.72f, 1.00f) * pow(moonAmount, 90.0f) * 0.70f;

	// 月のかさ（22 度の輪）。内側はわずかに赤く、外側は青い。地平線の近くは、かすんで見えない
	const float angleFromMoon = acos(clamp(dot(direction, moonDirection), -1.0f, 1.0f));
	const float haloOffset = angleFromMoon - MOON_HALO_RADIUS_RAD;
	const float halo = exp(-haloOffset * haloOffset / 0.0009f);
	const float3 haloTint = lerp(float3(1.00f, 0.80f, 0.70f), float3(0.65f, 0.75f, 1.00f), saturate(haloOffset / 0.06f + 0.5f));
	sky += haloTint * halo * 0.040f * saturate(direction.y * 6.0f);

	if (direction.y > 0.0f)
	{
		// 地平線の近くは、厚い空気で星も天の川もかすむ
		const float clearness = saturate(direction.y * 4.0f);

		// 天の川。芯は暖かい白、ふちは青紫
		const float2 milkyWay = MilkyWay(direction);
		const float3 milkyColor = lerp(float3(0.30f, 0.32f, 0.62f), float3(0.62f, 0.56f, 0.70f), milkyWay.x);
		// 帯のまわりにも、ごく薄い光のもや（たくさんの見えない星の光）を敷いて、帯の形を見えやすくする
		float3 heavens = milkyColor * (milkyWay.x * 0.30f + milkyWay.y * 0.025f);

		// 星。細かく暗い星・中くらいの星・少ない明るい星の 3 層。天の川の中は、細かい星が多い
		const float twinkleTime = withMoonDisk ? g_cameraPos.w : 0.0f;
		heavens += StarLayer(direction, 420.0f, 0.10f + 0.25f * milkyWay.y, 0.22f, 0.45f, twinkleTime);
		heavens += StarLayer(direction, 170.0f, 0.035f, 0.16f, 1.60f, twinkleTime);
		const float3 brightStars = StarLayer(direction, 60.0f, 0.020f, 0.07f, 5.00f, twinkleTime);
		// 焼き込みでは、明るい星を弱める（つるつるの床や水たまりに、白い点がちらちら映らないように）
		heavens += brightStars * (withMoonDisk ? 1.0f : 0.35f);

		// 月の近くは明るくて、星が見えにくい
		heavens *= 1.0f - pow(moonAmount, 12.0f) * 0.85f;

		// うすい雲。見上げる角度が浅いほど遠くの雲になるよう、向きを平らな面に投影する。ゆっくり流れる
		const float2 cloudPosition = direction.xz / (direction.y + 0.12f) * 1.1f;
		const float density = Fbm(cloudPosition + float2(9.1f, 4.3f), 1024.0f, 5);
		const float coverage = smoothstep(0.52f, 0.80f, density) * clearness;

		// 雲は月の光を受けて、月に近いほど銀色に光る。うすい所（ふち）ほど光が透けて明るい
		const float thinness = 1.0f - smoothstep(0.55f, 0.85f, density);
		const float moonLit = pow(moonAmount, 3.0f);
		const float3 cloudShade = float3(0.035f, 0.032f, 0.085f);
		const float3 cloudLit = float3(0.42f, 0.42f, 0.66f);
		const float3 cloud = cloudShade + cloudLit * (moonLit * (0.35f + 0.65f * thinness)) + float3(0.04f, 0.05f, 0.10f) * thinness;

		sky += heavens * clearness * (1.0f - coverage * 0.9f);
		sky = lerp(sky, cloud, coverage * 0.55f);
	}

	if (withMoonDisk)
	{
		// 月の円盤。表面に、海（暗い模様）と、ふちほど少し暗くなる見え方を付ける
		const float disk = smoothstep(MOON_DISK_OUTER, MOON_DISK_INNER, moonAmount);
		if (disk > 0.0f)
		{
			const float3 side = normalize(cross(moonDirection, float3(0.0f, 1.0f, 0.0f)));
			const float3 up = cross(side, moonDirection);
			const float2 onDisk = float2(dot(direction, side), dot(direction, up)) * 30.0f;
			const float maria = smoothstep(0.45f, 0.70f, Fbm(onDisk + 5.0f, 1024.0f, 4));
			const float limb = sqrt(saturate((moonAmount - MOON_DISK_OUTER) / (1.0f - MOON_DISK_OUTER)));
			const float3 moonSurface = float3(1.00f, 0.96f, 0.86f) * 5.0f * (1.0f - maria * 0.30f) * (0.75f + 0.25f * limb);
			sky = lerp(sky, moonSurface, disk);
		}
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
		sky = NightSkyColor(direction, sunDirection, withSunDisk);	}
	else
	{
		sky = EveningSkyColor(direction, sunDirection, withSunDisk);
	}
	return sky;
}

#endif
