// 時間方向のアンチエイリアス（TAA = Temporal Anti-Aliasing）。
// 毎フレーム、射影をピクセルより細かくずらして描き（Camera::SetProjectionJitter）、ノイズの模様もフレームごとに変える（InterleavedGradientNoise）。
// その絵を、前のフレームまでにためた絵（履歴）と少しずつ混ぜると、何フレームぶんかの平均になり、
// 細い線のギザギザと、影のふち・映り込み・SSAO・ぼけのざらつきが、まとめて消える。
// 動く物が尾を引かないよう、履歴の色は、今のフレームのまわり 3×3 の色の範囲に押し込んでから混ぜる。
#include "Common.hlsli"

// TemporalPass.cpp の値と同じ並びにすること
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;	// x = 止まっているときに新しい絵を混ぜる割合, y = 動いているときの割合, z = 1 なら履歴あり, w = 色の範囲の広さ（標準偏差の何倍か）
	float4 g_passParams1;	// x = 割合を y へ近づけきる動きの大きさ（ピクセル）, y = 履歴を押し込んだ量が、この差を超えたら新しい絵を強める, z = 動くキャラクターの所で新しい絵を混ぜる割合, w = 動くキャラクターの所の色の範囲の広さ
};

Texture2D g_current : register(t0);			// 今のフレームの絵（HDR。ずらして描いたもの）
Texture2D<float> g_depth : register(t1);	// 今のフレームの奥行き
Texture2D g_history : register(t2);			// 前のフレームまでにためた絵（HDR）
Texture2D<float> g_dynamicMask : register(t3);	// 動くキャラクター（猫・敵・ボス・リング）が写っている所が 1
Texture2D<float> g_glowMask : register(t4);		// 動く光るもの（予告・弾・線・目印・リングの光・粒）の印。光の明るさそのもの（重なりは大きいほう）
Texture2D<float> g_stageGlowMask : register(t5);	// 舞台の光るもの（ランタンの光・水晶・滝・光の幕・床の魔法陣）の印。光の明るさそのもの

// 明るさを戻すときの上限（押さえた空間での、明るさ × 露出）。1 に近いほど明るい点を戻せるが、1 で割る数が 0 になる。
// 0.98 なら、戻した明るさは押さえる前の最大 50 倍（≒ 画面でいちばん明るい光より十分明るい）
static const float MAX_COMPRESSED_LUMINANCE = 0.98f;

// 動く光るものの印（光の明るさ）の、まわり 3×3 の差に掛ける数。差がこの逆数（明るさ 0.5）以上なら、今の絵をそのまま使う
static const float GLOW_EDGE_GAIN = 2.0f;

// 動くキャラクターの輪郭の外側 1 ピクセル（背景の床）で、新しい絵を混ぜる割合。キャラクターの上（BLEND_DYNAMIC = 0.9）より控えめ
static const float OUTLINE_BLEND = 0.4f;

// 舞台の光るもの（滝・光の幕・ランタンの光など）が、そのピクセルの明るさをすべて占めるときに、新しい絵を混ぜる割合。
// 奥行きを書かない光なので、位置合わせが後ろの景色の動きになり、流れる滝が溶けたようにぼやけ、光の玉がカメラの動きに遅れて付いてくる。
// 大きくすると、光の下の床の、フレームごとに変わるノイズ（影・SSAO）が平均されずに出る（0.5 で game 9 の光の外のちらつくピクセルが 0.07% → 0.11%）。0.25 にとどめる
static const float STAGE_GLOW_BLEND = 0.25f;

// 明るい点（HDR）が、混ぜたときにちらつきの元にならないよう、明るさを押さえた空間で混ぜる（混ぜ終わったら戻す）。
// 露出を掛けた明るさで割るので、画面での見え方に近い重みになる
float3 CompressBrightness(float3 color)
{
	return color / (1.0f + Luminance(color) * g_misc.y);
}

float3 ExpandBrightness(float3 color)
{
	// 履歴を押し込む箱は YCoCg の軸にそった箱なので、その角は「サンプルを混ぜた色」ではなく、
	// 負の色や、戻せる上限（明るさ 1 ÷ 露出）をこえる明るさになりうる。こえたまま戻すと、割る数が 0 に近づいて
	// 何百倍もの明るい点になり、ブルームで大きくにじむ。戻す前に、負を 0 に切り、明るさを上限の手前に収める
	color = max(color, 0.0f);
	const float compressedLuminance = Luminance(color) * g_misc.y;
	if (compressedLuminance > MAX_COMPRESSED_LUMINANCE)
	{
		color *= MAX_COMPRESSED_LUMINANCE / compressedLuminance;
	}
	return color / (1.0f - Luminance(color) * g_misc.y);
}

// 色を「明るさ・オレンジ～青・緑～赤紫」に分ける（YCoCg）。明るさと色合いを別々に範囲へ押し込めるので、色ずれが出にくい
float3 RgbToYCoCg(float3 color)
{
	return float3(
		dot(color, float3(0.25f, 0.5f, 0.25f)),
		dot(color, float3(0.5f, 0.0f, -0.5f)),
		dot(color, float3(-0.25f, 0.5f, -0.25f)));
}

float3 YCoCgToRgb(float3 color)
{
	return float3(color.x + color.y - color.z, color.x + color.z, color.x - color.y - color.z);
}

// 履歴の色を、箱（今のフレームのまわりの色の範囲）の中へ、箱の中心へ向かってまっすぐ引き寄せる。
// 角へ押し込む（clamp）より、色合いが変わりにくい
float3 ClipToBox(float3 history, float3 boxMin, float3 boxMax)
{
	const float3 center = (boxMax + boxMin) * 0.5f;
	const float3 halfSize = max((boxMax - boxMin) * 0.5f, 0.0001f);
	const float3 offset = history - center;
	const float3 ratio = abs(offset / halfSize);
	const float largest = max(ratio.x, max(ratio.y, ratio.z));
	return (largest > 1.0f) ? center + offset / largest : history;
}

// 画像を、4×4 ピクセルの重み（Catmull-Rom）で読む。ふつうの線形補間で読むと、ぼやけるため（履歴は毎フレーム少しずつぼやけていく）。
// 本来 16 回読むところを、線形補間を利用して 5 回で済ませる（四すみは重みが小さいので省く）
float3 SampleCatmullRom(Texture2D source, float2 uv)
{
	const float2 size = g_screenSize.xy;
	const float2 samplePosition = uv * size;
	const float2 center = floor(samplePosition - 0.5f) + 0.5f;
	const float2 f = samplePosition - center;

	const float2 w0 = f * (-0.5f + f * (1.0f - 0.5f * f));
	const float2 w1 = 1.0f + f * f * (-2.5f + 1.5f * f);
	const float2 w2 = f * (0.5f + f * (2.0f - 1.5f * f));
	const float2 w3 = f * f * (-0.5f + 0.5f * f);

	const float2 w12 = w1 + w2;
	const float2 offset12 = w2 / w12;
	const float2 uv0 = (center - 1.0f) * g_screenSize.zw;
	const float2 uv3 = (center + 2.0f) * g_screenSize.zw;
	const float2 uv12 = (center + offset12) * g_screenSize.zw;

	float3 color = 0.0f;
	color += source.SampleLevel(g_linearClamp, float2(uv12.x, uv0.y), 0).rgb * (w12.x * w0.y);
	color += source.SampleLevel(g_linearClamp, float2(uv0.x, uv12.y), 0).rgb * (w0.x * w12.y);
	color += source.SampleLevel(g_linearClamp, float2(uv12.x, uv12.y), 0).rgb * (w12.x * w12.y);
	color += source.SampleLevel(g_linearClamp, float2(uv3.x, uv12.y), 0).rgb * (w3.x * w12.y);
	color += source.SampleLevel(g_linearClamp, float2(uv12.x, uv3.y), 0).rgb * (w12.x * w3.y);
	const float weightSum = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;

	// 重みに負の値があるので、暗い所の横で少し負になることがある。0 未満は 0 にする。
	// ただし NaN・無限大はそのまま返す（max は NaN を黙って 0 にすることがあり、呼ぶ側で見分けられなくなるため）
	const float3 result = color / weightSum;
	return IsNotFinite(result) ? result : max(result, 0.0f);
}

float4 PSMain(FullscreenOutput input) : SV_Target
{
	const int2 pixel = int2(input.svPosition.xy);
	const int2 maxPixel = int2(g_screenSize.xy) - 1;

	// まわり 3×3 の色の平均と散らばり（YCoCg、明るさを押さえた空間）と、いちばん手前の奥行きを集める。
	// 位置合わせに「いちばん手前」を使うのは、動く物のふちで、後ろの背景の動きを拾わないため
	float3 current = 0.0f;
	float3 sum = 0.0f;
	float3 sumSquared = 0.0f;
	float3 boxMin = 1.0e9f;
	float3 boxMax = -1.0e9f;
	float closestDepth = 1.0f;
	int2 closestOffset = int2(0, 0);
	// まわり 3×3 に、動くキャラクターが 1 ピクセルでも写っていれば 1（ふちの外側 1 ピクセルまで含めて、輪郭がぼやけないようにする）
	float dynamicAmount = 0.0f;
	// そのピクセル自身に、動くキャラクターが写っているか（0 なら、輪郭の外側 = 背景の床）
	float dynamicCenter = 0.0f;
	// そのピクセルの明るさ（HDR のまま）。舞台の光るものが、そのうちどれだけを占めるかを出すのに使う
	float currentLuminance = 0.0f;
	// まわり 3×3 の、動く光るものの印の最大と最小。差が大きい所が、細い線・小さい弾・面のふち（光の外側 1 ピクセルまで含む）
	float glowMax = 0.0f;
	float glowMin = 1.0e9f;
	// 動くキャラクターの印が無いサンプルだけの、色の平均と散らばり・最小と最大（輪郭の外側 1 ピクセルで、色の範囲を作り直すのに使う）
	float3 backgroundSum = 0.0f;
	float3 backgroundSumSquared = 0.0f;
	float3 backgroundMin = 1.0e9f;
	float3 backgroundMax = -1.0e9f;
	float backgroundCount = 0.0f;
	[unroll]
	for (int y = -1; y <= 1; y++)
	{
		[unroll]
		for (int x = -1; x <= 1; x++)
		{
			const int2 samplePixel = clamp(pixel + int2(x, y), int2(0, 0), maxPixel);
			// 今の絵に NaN・無限大が入っていたら 0（黒）として扱う。そのまま混ぜると、色の範囲も履歴も NaN になり、消えずに残って広がる
			const float3 rawColor = g_current.Load(int3(samplePixel, 0)).rgb;
			const float3 safeColor = IsNotFinite(rawColor) ? float3(0.0f, 0.0f, 0.0f) : rawColor;
			const float3 color = RgbToYCoCg(CompressBrightness(safeColor));
			sum += color;
			sumSquared += color * color;
			boxMin = min(boxMin, color);
			boxMax = max(boxMax, color);
			if (x == 0 && y == 0)
			{
				current = color;
				currentLuminance = Luminance(safeColor);
				dynamicCenter = g_dynamicMask.Load(int3(samplePixel, 0));
			}
			const float sampleDynamic = g_dynamicMask.Load(int3(samplePixel, 0));
			dynamicAmount = max(dynamicAmount, sampleDynamic);
			if (sampleDynamic < 0.5f)
			{
				backgroundSum += color;
				backgroundSumSquared += color * color;
				backgroundMin = min(backgroundMin, color);
				backgroundMax = max(backgroundMax, color);
				backgroundCount += 1.0f;
			}
			const float glowMark = g_glowMask.Load(int3(samplePixel, 0));
			glowMax = max(glowMax, glowMark);
			glowMin = min(glowMin, glowMark);
			const float depth = g_depth.Load(int3(samplePixel, 0));
			if (depth < closestDepth)
			{
				closestDepth = depth;
				closestOffset = int2(x, y);
			}
		}
	}

	// 動くキャラクターと動く光るものの所では、今の絵を「射影のずらしを打ち消した位置」で読む。
	// ずらしたまま使うと、新しい絵を多く混ぜる所なので、輪郭や細い線が 8 フレーム周期で ±0.5 ピクセル揺れて見えるため。
	// ずらした絵では、ずらす前の位置 uv の物が uv + ずらし に写っている。ぼやけないよう 4×4 の重み（Catmull-Rom）で読む
	// （動くキャラクターと動く光るものは、頂点シェーダーで射影のずらしを打ち消して描いてある（Mesh.hlsl の VSMain）ので、
	//   ここでは今の絵をそのまま使う。前は、ずらした絵を読み直して打ち消していたが、読み直しのぶん少しぼやけ、ちらつきも残った）

	// 履歴が無い（最初のフレーム・リセットの直後）ときは、今の絵をそのまま使う
	if (g_passParams0.z < 0.5f)
	{
		return float4(ExpandBrightness(YCoCgToRgb(current)), 1.0f);
	}

	// 奥行きから 3D の位置に戻し、前のフレームのカメラで、画面のどこに映っていたかを求める（カメラの動きのぶん）。
	// 今のフレームはずらして描いているので、ずらしを引いた位置と比べる（ずらしそのものは動きに数えない）
	const float2 closestUv = (float2(pixel + closestOffset) + 0.5f) * g_screenSize.zw;
	const float3 worldPosition = ReconstructWorldPosition(closestUv, closestDepth);
	const float4 previousClip = mul(float4(worldPosition, 1.0f), g_previousViewProj);
	const float2 previousUv = float2(previousClip.x, -previousClip.y) / previousClip.w * 0.5f + 0.5f;
	const float2 velocity = (closestUv - g_temporalParams.xy) - previousUv;
	const float2 historyUv = input.uv - velocity;

	// 前のフレームでは画面の外だった所（端から入ってきた所）は、履歴が無いので今の絵を使う
	if (any(historyUv < 0.0f) || any(historyUv > 1.0f) || previousClip.w <= 0.0f)
	{
		return float4(ExpandBrightness(YCoCgToRgb(current)), 1.0f);
	}

	// 色の範囲：平均 ± 標準偏差の何倍か。ただし、実際の最小・最大より外へは広げない。
	// 動くキャラクターの所は、範囲を狭めて、前の位置の色（残像）を強く押し込む
	// 輪郭の外側 1 ピクセル（自分には印が無く、まわりにだけある所）は背景なので、印の無いサンプルだけで範囲を作る。
	// キャラクターの色まで範囲に入れると、前のフレームにそこにいたキャラクターの色（残像）が押し込まれずに、後ろ側のふちに 1 ピクセル残るため
	const bool isOutline = (dynamicCenter < 0.5f) && (dynamicAmount > 0.5f);
	const float SAMPLE_COUNT = 9.0f;
	const float boxCount = isOutline ? backgroundCount : SAMPLE_COUNT;
	const float3 boxSum = isOutline ? backgroundSum : sum;
	const float3 boxSumSquared = isOutline ? backgroundSumSquared : sumSquared;
	const float3 mean = boxSum / boxCount;
	const float3 deviation = sqrt(abs(boxSumSquared / boxCount - mean * mean));
	const float boxScale = isOutline ? g_passParams0.w : lerp(g_passParams0.w, g_passParams1.w, dynamicAmount);
	const float3 clipMin = max(mean - deviation * boxScale, isOutline ? backgroundMin : boxMin);
	const float3 clipMax = min(mean + deviation * boxScale, isOutline ? backgroundMax : boxMax);

	// 履歴に NaN・無限大が入っていたら（前のフレームまでに、どこかで入ってしまった）、このピクセルは履歴を使わず今の絵にする。
	// NaN は大小の比べをすり抜けるので、箱への押し込みでは消えない。ここで弾けば、次のフレームの履歴は有限の値に戻る
	const float3 historySample = SampleCatmullRom(g_history, historyUv);
	if (IsNotFinite(historySample))
	{
		return float4(ExpandBrightness(YCoCgToRgb(current)), 1.0f);
	}
	const float3 rawHistory = RgbToYCoCg(CompressBrightness(historySample));
	const float3 history = ClipToBox(rawHistory, clipMin, clipMax);

	// 新しい絵を混ぜる割合。止まっているときは小さく（よく平均してざらつきを消す）、動いているほど大きく（ぼやけと尾引きを防ぐ）。
	// 履歴を大きく押し込んだ所（動く猫・敵・弾が通った所）も、新しい絵を強めて、残像を早く消す
	const float motionPixels = length(velocity * g_screenSize.xy);
	float blend = lerp(g_passParams0.x, g_passParams0.y, saturate(motionPixels / g_passParams1.x));
	const float clippedAmount = abs(rawHistory.x - history.x);
	blend = lerp(blend, g_passParams0.y, saturate(clippedAmount / g_passParams1.y));

	// 動くキャラクターは、カメラの動きだけでは「前のフレームの位置」が分からない（物そのものが動いているため）。
	// 履歴を混ぜすぎると模様や輪郭がぼやけ、混ぜなさすぎると毎フレーム変わるノイズ（影のふち・SSAO）がちらつく。
	// 新しい絵を多めに混ぜ、残像は狭い色の範囲で押し込んで抑える
	// 輪郭の外側 1 ピクセル（まわりにだけ印がある所）は背景の床なので、新しい絵は控えめにする。
	// 床はずらして描いていて、影・SSAO のノイズも毎フレーム変わるので、0.9 だと猫や敵のまわりに細くちらつくふちが出る。
	// 残像は、狭い色の範囲（boxScale）で押し込んで抑える
	const float dynamicBlend = lerp(OUTLINE_BLEND, g_passParams1.z, dynamicCenter);
	blend = max(blend, dynamicAmount * dynamicBlend);

	// 動く光るものは、奥行きを書かないので、位置合わせが後ろの床の動きになり、前の絵の床の色が混ざる。
	// 細い線・小さい弾・面のふちは、まわり 3×3 に光と床が両方入り、色の範囲が床まで広がって押し込みが効かないので、
	// 暗くなって尾を引く。そこ（まわりの印の差が大きい所）だけ、今の絵をそのまま使う。
	// 広い面（予告の面・合体の光・リングのまわりのぼんやりした光）の内側は、まわりがみな同じ光なので、色の範囲が狭く、
	// 押し込みがよく効く。そこは TAA を残して、下の床のざらつきとギザギザを平均する（光ごと TAA から外すと、
	// 下の床だけ TAA 切のざらつきに戻り、毎フレーム変わるノイズがそのまま出る）
	const float glowEdge = saturate((glowMax - glowMin) * GLOW_EDGE_GAIN);
	blend = max(blend, glowEdge);

	// 舞台の光るもの（奥行きを書かない、動かない光）：そのピクセルの明るさのうち、光が占める割合に応じて、新しい絵を強める。
	// 光が薄くかかっただけの床や壁は、ほとんど今までどおり平均する
	const float stageGlowShare = saturate(g_stageGlowMask.Load(int3(pixel, 0)) / max(currentLuminance, 1.0e-4f));
	blend = max(blend, stageGlowShare * STAGE_GLOW_BLEND);

	const float3 result = lerp(history, current, blend);
	return float4(ExpandBrightness(YCoCgToRgb(result)), 1.0f);
}
