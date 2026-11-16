// 画面全体にかける仕上げの処理：光のにじみ（ブルーム）・色の調整（トーンマップ）・ギザギザ消し（FXAA）
#include "Common.hlsli"

// SceneRenderer.h の PassConstants と同じ並びにすること。中身の意味はパスごとに違う
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;
	float4 g_passParams1;
};

Texture2D g_source : register(t0);
Texture2D g_secondary : register(t1);
Texture2D g_streak : register(t2);			// 横に伸びる光のすじ（アナモルフィック）。トーンマップのときだけ使う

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

// 小さいほうを広げながら、1つ大きい段と足し合わせる。
// 段ごとに重みを変える：大きい段（細かい）を強めると芯の強い小さなにじみ、小さい段（粗い）を強めると広くやわらかいにじみになる。
// g_passParams0.z = 大きい段（g_secondary）の重み、w = 小さいほう（g_source）にかける重み（いちばん小さい段を読む最初の1回だけ 1 以外）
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
	return float4(larger * g_passParams0.z + blurred * g_passParams0.w, 1.0f);
}

// ---------- 光のすじ（アナモルフィック）：とても明るい光だけを、横に細長く伸ばす ----------
// 映画の横長レンズ（アナモルフィックレンズ）で撮ると、強い光から横へ1本のすじが出る。それをまねる。
// 縦を縮めた小さい画像の上で横にだけぼかすので、軽い。2回かけて（細かい間隔→広い間隔）長く伸ばす。

static const int STREAK_TAP_RADIUS = 7;		// 片側に読む数（全部で 15 か所）

// g_passParams0.x = 1テクセル（画像の1ピクセル）の横幅、y = 読む間隔（テクセル数）、
// z = しきい値（これより明るい所だけ使う。0 なら2回目以降としてしきい値をかけない）、w = 露出
float4 PSBloomStreak(FullscreenOutput input) : SV_Target
{
	const float step = g_passParams0.x * g_passParams0.y;
	const float threshold = g_passParams0.z;
	float3 sum = 0.0f;
	float weightSum = 0.0f;
	[unroll]
	for (int i = -STREAK_TAP_RADIUS; i <= STREAK_TAP_RADIUS; i++)
	{
		float3 color = g_source.SampleLevel(g_linearClamp, input.uv + float2(step * i, 0.0f), 0).rgb;
		if (threshold > 0.0f)
		{
			// 露出をかけた明るさがしきい値を超えたぶんだけ残す（境目がくっきりしないよう、なだらかに）
			const float luminance = Luminance(color) * g_passParams0.w;
			color *= max(luminance - threshold, 0.0f) / max(luminance, 0.0001f);
		}
		// 真ん中ほど重く、端ほど軽く（すじの先が細く消えていくように）
		const float distance = abs((float)i) / (float)(STREAK_TAP_RADIUS + 1);
		const float weight = (1.0f - distance) * (1.0f - distance);
		sum += color * weight;
		weightSum += weight;
	}
	return float4(sum / weightSum, 1.0f);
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

// ---------- 色の調整（カラーグレーディング）：映画の仕上げのような色づくり ----------

// スプリットトーン（暗い所と明るい所に別の色味を足す）の色。明るさは変えず、色味だけ寄せるために使う
static const float3 SHADOW_TINT = float3(0.80f, 1.02f, 1.14f);		// 暗い所：青緑
static const float3 HIGHLIGHT_TINT = float3(1.14f, 1.00f, 0.82f);	// 明るい所：暖色
// 明るさ（人の目の感じ方に近い 0～1）で、どこまでを「暗い所」「明るい所」とするか
static const float SHADOW_TONE_END = 0.40f;
static const float HIGHLIGHT_TONE_START = 0.45f;
// コントラストの中心（人の目で真ん中の灰色くらいの明るさ。この明るさは変えない）
static const float CONTRAST_PIVOT = 0.45f;

// 色味を寄せる。tint の明るさで割ってから掛けるので、明るさは変わらず色味だけが動く
float3 ApplyTint(float3 color, float3 tint, float amount)
{
	const float3 normalizedTint = tint / Luminance(tint);
	return color * lerp(1.0f.xxx, normalizedTint, amount);
}

// トーンマップの後（0～1 の色）にかける色の調整。
// 明るさのカーブ（コントラスト）は色の比率を保ったまま明るさだけに掛けるので、赤・金・紫・水色の色相は動かない
float3 GradeColor(float3 color, float contrast, float saturation, float shadowTint, float highlightTint, float blackLift)
{
	// 人の目の感じ方に近い明るさ（0～1）で考える
	const float luminance = max(Luminance(color), 0.00001f);
	const float tone = sqrt(luminance);

	// コントラスト：真ん中の灰色を中心に、明るさのカーブを少しだけ S 字にする（暗い所は 0 に張り付かないよう、下は丸める）
	float gradedTone = saturate((tone - CONTRAST_PIVOT) * contrast + CONTRAST_PIVOT);
	gradedTone = lerp(tone, gradedTone, smoothstep(0.0f, CONTRAST_PIVOT, tone));
	color *= (gradedTone * gradedTone) / luminance;

	// 彩度：もともと色の薄い所ほど少し濃くし、もう濃い色（敵の予告の赤など）はほとんど変えない（ビブランス）
	const float maxChannel = max(color.r, max(color.g, color.b));
	const float minChannel = min(color.r, min(color.g, color.b));
	const float chroma = (maxChannel - minChannel) / max(maxChannel, 0.0001f);
	color = lerp(Luminance(color).xxx, color, 1.0f + saturation * (1.0f - chroma));

	// スプリットトーン：暗い所は青緑、明るい所は暖色へ、ほんの少し
	const float newTone = sqrt(max(Luminance(color), 0.0f));
	color = ApplyTint(color, SHADOW_TINT, shadowTint * (1.0f - smoothstep(0.0f, SHADOW_TONE_END, newTone)));
	color = ApplyTint(color, HIGHLIGHT_TINT, highlightTint * smoothstep(HIGHLIGHT_TONE_START, 1.0f, newTone));

	// 黒の持ち上げ：いちばん暗い所に、青緑がかったごくわずかな明るさを足す（黒猫の毛並みが真っ黒につぶれないように）
	color += blackLift * normalize(SHADOW_TINT) * (1.0f - smoothstep(0.0f, SHADOW_TONE_END, newTone));
	return max(color, 0.0f);
}

// リニアの色 ⇔ sRGB（画面に出すときのガンマのかかった値）の変換。D3D の _SRGB 形式と同じ式
float3 LinearToSrgb(float3 c)
{
	return (c <= 0.0031308f) ? c * 12.92f : 1.055f * pow(abs(c), 1.0f / 2.4f) - 0.055f;
}

float3 SrgbToLinear(float3 c)
{
	return (c <= 0.04045f) ? c / 12.92f : pow(abs((c + 0.055f) / 1.055f), 2.4f);
}

// g_passParams0.x = ブルームの強さ、y = 光のすじの強さ、z = 色収差の大きさ（画面の四すみでのずれ。画面の幅に対する割合）、w = 黒の持ち上げ
// g_passParams1.x = コントラスト、y = 彩度の上げ幅、z = 暗い所の青緑の強さ、w = 明るい所の暖色の強さ
float4 PSTonemap(FullscreenOutput input) : SV_Target
{
	float3 color = g_source.SampleLevel(g_linearClamp, input.uv, 0).rgb;

	// 確認用の表示のときは、何も加工せずそのまま出す
	if ((int)g_misc.x != 0)
	{
		return float4(color, 1.0f);
	}

	// 色収差：レンズは色ごとに曲がり方が少し違うので、画面のふちほど赤と青がずれる。
	// 真ん中からの距離の2乗でずらすので、猫や敵のいる真ん中あたりにはほぼかからない
	const float2 fromCenter = input.uv - 0.5f;
	const float2 aberration = fromCenter * dot(fromCenter, fromCenter) * 2.0f * g_passParams0.z;
	color.r = g_source.SampleLevel(g_linearClamp, input.uv - aberration, 0).r;
	color.b = g_source.SampleLevel(g_linearClamp, input.uv + aberration, 0).b;

	const float3 bloom = g_secondary.SampleLevel(g_linearClamp, input.uv, 0).rgb;
	const float3 streak = g_streak.SampleLevel(g_linearClamp, input.uv, 0).rgb;
	color += bloom * g_passParams0.x + streak * g_passParams0.y;
	// 露出を掛ける（光のにじみ・すじも含めた明るさを、画面に出す明るさにそろえる。この後でトーンマップする）
	color *= g_misc.y;

	color = TonemapAces(color);
	color = GradeColor(color, g_passParams1.x, g_passParams1.y, g_passParams1.z, g_passParams1.w, g_passParams0.w);

	// 8bit にしたときの色の段差（縞）を、目に見えない細かいざらつきで隠す。
	// 書き込む先は sRGB の画像（書くときにガンマがかかる）なので、1段の幅がそろっている sRGB の値の上で ±0.5 段ずらし、リニアへ戻して書く。
	// リニアの値に足すと、黒の近くでは sRGB で何段ぶんもの揺れになって暗い所に点々が出る（マイナス側は 0 に切られて黒も浮く）
	float3 encoded = LinearToSrgb(saturate(color));
	encoded += (InterleavedGradientNoise(input.svPosition.xy) - 0.5f) / 255.0f;
	return float4(SrgbToLinear(saturate(encoded)), 1.0f);
}

// ---------- FXAA：色の差が大きい輪郭を見つけて、輪郭に沿ってぼかす ----------

float PerceptualLuma(float3 color)
{
	return sqrt(Luminance(color));
}

// FXAA の本体。輪郭だったら isEdge を true にする
float3 Fxaa(float2 uv, float3 colorCenter, out bool isEdge)
{
	const float2 texel = g_screenSize.zw;
	const float lumaNW = PerceptualLuma(g_source.SampleLevel(g_linearClamp, uv + texel * float2(-1, -1), 0).rgb);
	const float lumaNE = PerceptualLuma(g_source.SampleLevel(g_linearClamp, uv + texel * float2(1, -1), 0).rgb);
	const float lumaSW = PerceptualLuma(g_source.SampleLevel(g_linearClamp, uv + texel * float2(-1, 1), 0).rgb);
	const float lumaSE = PerceptualLuma(g_source.SampleLevel(g_linearClamp, uv + texel * float2(1, 1), 0).rgb);
	const float lumaCenter = PerceptualLuma(colorCenter);

	const float lumaMin = min(lumaCenter, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
	const float lumaMax = max(lumaCenter, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));

	// まわりとの明るさの差が小さい所は、輪郭ではないのでそのまま
	isEdge = (lumaMax - lumaMin >= max(0.0312f, lumaMax * 0.125f));
	if (!isEdge)
	{
		return colorCenter;
	}

	// 輪郭に沿った向きを出す
	float2 direction;
	direction.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
	direction.y = (lumaNW + lumaSW) - (lumaNE + lumaSE);
	const float reduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.03125f, 0.0078125f);
	const float scale = 1.0f / (min(abs(direction.x), abs(direction.y)) + reduce);
	direction = clamp(direction * scale, -8.0f, 8.0f) * texel;

	const float3 narrow = 0.5f * (
		g_source.SampleLevel(g_linearClamp, uv + direction * (1.0f / 3.0f - 0.5f), 0).rgb +
		g_source.SampleLevel(g_linearClamp, uv + direction * (2.0f / 3.0f - 0.5f), 0).rgb);
	const float3 wide = narrow * 0.5f + 0.25f * (
		g_source.SampleLevel(g_linearClamp, uv + direction * -0.5f, 0).rgb +
		g_source.SampleLevel(g_linearClamp, uv + direction * 0.5f, 0).rgb);

	// 広く取りすぎて輪郭の外の色まで混ざったら、狭いほうを使う
	const float lumaWide = PerceptualLuma(wide);
	return (lumaWide < lumaMin || lumaWide > lumaMax) ? narrow : wide;
}

// 輪郭でギザギザを消した所に、もう一度シャープをかけるとギザギザが戻るので、輪郭では弱める
static const float SHARPEN_EDGE_SCALE = 0.25f;
// フィルムの粒の模様を、毎フレーム変えるための速さ（1秒に何回くらい模様が入れ替わるか。映画のコマ数）
static const float GRAIN_FRAMES_PER_SECOND = 24.0f;
// 粒は、真ん中の明るさで強く、真っ暗と真っ白では弱い（本物のフィルムと同じ）。暗い所の粒をどれだけ残すか
static const float GRAIN_SHADOW_AMOUNT = 0.35f;

// ピクセルの位置とコマの番号から、0～1 のばらばらな値を作る（フィルムの粒の模様用）
float GrainHash(float2 pixel, float frame)
{
	float3 p = frac((pixel.xyx + frame * float3(17.0f, 59.0f, 83.0f)) * 0.1031f);
	p += dot(p, p.yzx + 33.33f);
	return frac((p.x + p.y) * p.z);
}

// g_passParams0.x = シャープの強さ、y = 四すみの暗さの強さ、z = フィルムの粒の強さ、w = FXAA をかけるか（1 = かける、0 = かけない）
float4 PSFxaa(FullscreenOutput input) : SV_Target
{
	const float3 colorCenter = g_source.SampleLevel(g_linearClamp, input.uv, 0).rgb;
	bool isEdge = false;
	float3 color = colorCenter;
	// FXAA は、時間方向のアンチエイリアス（TAA）が入でもかける（SceneRenderer::RenderTonemapAndAntialias が w = 1 を渡す）。
	// TAA は動くキャラクターと動く光るものの所で前のフレームの絵を少ししか混ぜないので、そこに残るギザギザとちらつきを FXAA が消す。
	// 見比べ（--flicker）では、TAA 入で FXAA を外すと、止めたキャラクターの上のちらつきが 平均 2.8 → 4.1 / 255 に増えた。
	// w = 0 にすると FXAA を飛ばし、シャープ・四すみ・粒だけかける
	if (g_passParams0.w > 0.5f)
	{
		color = Fxaa(input.uv, colorCenter, isEdge);
	}

	// 確認用の表示のときは、ギザギザ消しだけにする
	if ((int)g_misc.x != 0)
	{
		return float4(color, 1.0f);
	}

	// シャープ：上下左右との差を少し強めて、FXAA やぼけで甘くなった所を戻す。
	// まわりの色の範囲を超えないように抑えるので、輪郭のふちに白い線（ハロー）は出ない
	const float2 texel = g_screenSize.zw;
	const float3 up = g_source.SampleLevel(g_linearClamp, input.uv + float2(0.0f, -texel.y), 0).rgb;
	const float3 down = g_source.SampleLevel(g_linearClamp, input.uv + float2(0.0f, texel.y), 0).rgb;
	const float3 left = g_source.SampleLevel(g_linearClamp, input.uv + float2(-texel.x, 0.0f), 0).rgb;
	const float3 right = g_source.SampleLevel(g_linearClamp, input.uv + float2(texel.x, 0.0f), 0).rgb;
	const float3 neighborMin = min(colorCenter, min(min(up, down), min(left, right)));
	const float3 neighborMax = max(colorCenter, max(max(up, down), max(left, right)));
	const float sharpen = g_passParams0.x * (isEdge ? SHARPEN_EDGE_SCALE : 1.0f);
	color = clamp(color + (color - (up + down + left + right) * 0.25f) * sharpen, neighborMin, neighborMax);

	// 四すみを少し暗くして、視線を真ん中へ集める（真ん中はほとんど変えず、ふちへなだらかに落とす）
	const float2 fromCenter = input.uv - 0.5f;
	const float cornerDistance = dot(fromCenter, fromCenter) * 2.0f;	// 真ん中 0、四すみ 1
	color *= 1.0f - g_passParams0.y * 0.5f * cornerDistance * cornerDistance;

	// フィルムの粒：人の目の感じ方に近い明るさの上で、ごくわずかに揺らす（白黒の粒。色味は変えない）
	const float frame = floor(g_cameraPos.w * GRAIN_FRAMES_PER_SECOND);
	const float grain = GrainHash(input.svPosition.xy, frame) - 0.5f;
	const float tone = sqrt(max(Luminance(color), 0.00001f));
	const float grainResponse = lerp(GRAIN_SHADOW_AMOUNT, 1.0f, saturate(tone * 2.0f)) * saturate((1.0f - tone) * 4.0f);
	const float grainedTone = max(tone + grain * g_passParams0.z * grainResponse, 0.0f);
	color *= (grainedTone * grainedTone) / (tone * tone);

	return float4(saturate(color), 1.0f);
}

