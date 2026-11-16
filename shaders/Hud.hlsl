// 画面の上に重ねる表示（HP のゲージ・文字・暗い幕・飾りの板）を描く。
// 四角形1枚ごとに、位置・大きさ・色を C++ から受け取る。頂点データは使わず、頂点の番号から四隅を作る。
#pragma pack_matrix(row_major)

// HudRenderer.h の HudConstants と同じ並びにすること
cbuffer HudConstants : register(b0)
{
	float4 g_rect;		// xy = 左上の位置, zw = 大きさ（どちらもピクセル）
	float4 g_color;		// rgb = 色, a = 濃さ
	float4 g_params;	// x = 角の丸みの半径（ピクセル）, y = 塗り方（下の番号）, zw = 画面の大きさ
	float4 g_color2;	// 2つめの色。板なら「ふちの線」、文字や画像なら「ふち取り」の色
	float4 g_params2;	// 板：x = ふちの線の太さ, y = 影の広がり（ピクセル）, z = 上下の明るさの差
						// 文字・画像：x = ふち取りの太さ（ピクセル）
};

// 塗り方の番号。HudRenderer.h の QuadKind と合わせること
static const float KIND_GLYPHS = 1.0f;
static const float KIND_IMAGE = 2.0f;
static const float KIND_PANEL = 3.0f;
static const float KIND_BAR = 4.0f;
static const float KIND_DIAMOND = 5.0f;

// ふち取りを作るときに、まわりを見る向きの数（8 方向）
static const int OUTLINE_DIRECTION_COUNT = 8;
static const float TWO_PI = 6.28318530718f;

Texture2D g_texture : register(t0);
SamplerState g_sampler : register(s0);

struct HudOutput
{
	float4 svPosition : SV_Position;
	float2 uv : TEXCOORD0;
};

HudOutput VSMain(uint vertexId : SV_VertexID)
{
	HudOutput output;
	output.uv = float2(vertexId & 1, vertexId >> 1);

	// ピクセルの位置（左上が原点、下向きが＋）を、画面の -1～1（上向きが＋）に直す
	const float2 pixel = g_rect.xy + output.uv * g_rect.zw;
	output.svPosition = float4(pixel / g_params.zw * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
	return output;
}

// 角の丸い四角形のふちまでの距離（中では負、外では正。単位はピクセル）
float RoundedRectDistance(float2 fromCenter, float2 halfSize, float radius)
{
	const float cornerRadius = min(radius, min(halfSize.x, halfSize.y));
	const float2 outside = abs(fromCenter) - halfSize + cornerRadius;
	return length(max(outside, 0.0f)) + min(max(outside.x, outside.y), 0.0f) - cornerRadius;
}

// 画像の「塗る濃さ」を読む。文字の画像は r、色つきの画像は a に入っている。
// 画像の外（uv が 0～1 の外）は、何も塗らない
float SampleCoverage(float2 uv, bool isGlyph)
{
	if (any(uv < 0.0f) || any(uv > 1.0f))
	{
		return 0.0f;
	}
	const float4 texel = g_texture.SampleLevel(g_sampler, uv, 0.0f);
	return isGlyph ? texel.r : texel.a;
}

// まわり 8 方向を、ふち取りの太さだけ離れた所まで見て、いちばん濃い所の濃さを返す（文字を太らせた形になる）
float DilatedCoverage(float2 uv, float2 texelSize, float outlinePx, bool isGlyph)
{
	float coverage = 0.0f;
	[unroll]
	for (int i = 0; i < OUTLINE_DIRECTION_COUNT; i++)
	{
		const float angle = TWO_PI * (float)i / (float)OUTLINE_DIRECTION_COUNT;
		const float2 offset = float2(cos(angle), sin(angle)) * outlinePx * texelSize;
		coverage = max(coverage, SampleCoverage(uv + offset, isGlyph));
		// 半分の距離も見て、細い線のすき間を埋める
		coverage = max(coverage, SampleCoverage(uv + offset * 0.5f, isGlyph));
	}
	return coverage;
}

float4 PSMain(HudOutput input) : SV_Target
{
	const float kind = g_params.y;
	const float2 halfSize = g_rect.zw * 0.5f;
	const float2 fromCenter = (input.uv - 0.5f) * g_rect.zw;

	if (abs(kind - KIND_GLYPHS) < 0.5f || abs(kind - KIND_IMAGE) < 0.5f)
	{
		const bool isGlyph = abs(kind - KIND_GLYPHS) < 0.5f;
		const float outlinePx = g_params2.x;
		const float4 texel = g_texture.SampleLevel(g_sampler, input.uv, 0.0f);
		const float coverage = isGlyph ? texel.r : texel.a;
		// 文字は「どれだけ塗るか」だけを持っているので色は C++ から渡されたもの。画像は画像の色に、渡された色を掛ける
		const float3 baseColor = isGlyph ? g_color.rgb : texel.rgb * g_color.rgb;
		if (outlinePx <= 0.0f)
		{
			return float4(baseColor, g_color.a * coverage);
		}

		// ふち取り：文字を太らせた形を下に敷き、その上に文字を重ねる（明るい床や光の上でも、文字の形が読める）
		// 画像を引き伸ばして描くときは、画面の 1 ピクセルが画像の何ピクセルぶんかを合わせる
		const float2 texelSize = 1.0f / g_rect.zw;
		const float outline = DilatedCoverage(input.uv, texelSize, outlinePx, isGlyph);
		const float outlineAlpha = g_color2.a * outline * g_color.a;
		const float textAlpha = g_color.a * coverage;
		// 「上に文字・下にふち」を重ねた結果を、1 回の出力にまとめる
		const float alpha = textAlpha + outlineAlpha * (1.0f - textAlpha);
		const float3 color = (baseColor * textAlpha + g_color2.rgb * outlineAlpha * (1.0f - textAlpha)) / max(alpha, 1e-4f);
		return float4(color, alpha);
	}

	if (abs(kind - KIND_PANEL) < 0.5f)
	{
		// 飾りの板。C++ からは「影の広がり」ぶん大きい四角形が来るので、その内側が板の本体
		const float shadowPx = g_params2.y;
		const float borderPx = g_params2.x;
		const float2 panelHalf = halfSize - shadowPx;
		// 影は少し下にずらして、板が浮いて見えるようにする
		const float2 shadowCenter = float2(0.0f, shadowPx * 0.35f);
		const float shadowDistance = RoundedRectDistance(fromCenter - shadowCenter, panelHalf, g_params.x);
		const float shadow = (shadowPx > 0.0f) ? 0.55f * pow(saturate(1.0f - shadowDistance / shadowPx), 2.0f) : 0.0f;

		const float distance = RoundedRectDistance(fromCenter, panelHalf, g_params.x);
		const float inside = saturate(0.5f - distance);

		// 上が少し明るく、下が少し暗い（上から光が当たっているように見せる）
		const float vertical = saturate((fromCenter.y + panelHalf.y) / max(panelHalf.y * 2.0f, 1.0f));
		float3 fill = g_color.rgb * (1.0f + g_params2.z * (0.5f - vertical) * 2.0f);
		// 上のふちのすぐ内側に、細い光の線（ガラスの板のつや）
		const float topGloss = saturate(1.0f - abs(fromCenter.y + panelHalf.y - borderPx - 1.5f) / 1.5f);
		fill += g_color2.rgb * topGloss * 0.18f;

		// ふちの線：ふちから内側へ borderPx の幅だけ、2 つめの色で塗る
		const float borderMask = saturate(distance + borderPx + 0.5f) * inside;
		const float3 color = lerp(fill, g_color2.rgb, borderMask * g_color2.a);
		const float bodyAlpha = max(g_color.a, borderMask * g_color2.a) * inside;

		// 影の上に板を重ねる
		const float shadowAlpha = shadow * g_color.a * (1.0f - inside);
		const float alpha = bodyAlpha + shadowAlpha * (1.0f - bodyAlpha);
		return float4(color * bodyAlpha / max(alpha, 1e-4f), alpha);
	}

	if (abs(kind - KIND_BAR) < 0.5f)
	{
		// ゲージの中身。上半分を明るく、下のほうを暗くして、つやのある棒に見せる
		const float distance = RoundedRectDistance(fromCenter, halfSize, g_params.x);
		const float vertical = input.uv.y;
		// （上を 1.45 倍まで明るくしていたが、HP のマスの金色が白っぽいレモン色になり、同じ GOLD の日本語の文字と別の色に見えた。1.15 倍までにする）
		const float shine = 1.0f + 0.15f * saturate(1.0f - vertical * 2.2f) - 0.30f * saturate(vertical * 1.6f - 0.6f);
		// 上のふちの細い光
		const float topLine = saturate(1.0f - abs(fromCenter.y + halfSize.y - 1.5f) / 1.2f) * 0.35f;
		// 明るくした色が 1 を超えると、強い成分だけ頭打ちになって色みが変わる（金 1.0, 0.72, 0.22 が、レモン色に見えていた）。
		// いちばん強い成分が 1 を超えたら、全体を同じ割合で下げて、色みを保つ
		float3 shined = g_color.rgb * shine;
		shined /= max(1.0f, max(shined.r, max(shined.g, shined.b)));
		const float3 color = shined + topLine * shined;
		return float4(color, g_color.a * saturate(0.5f - distance));
	}

	if (abs(kind - KIND_DIAMOND) < 0.5f)
	{
		// ひし形（段階の目印や、かけらの印）。中心からの |x|/幅 + |y|/高さ が 1 より小さい所を塗る
		const float2 normalized = abs(fromCenter) / max(halfSize, 1.0f);
		const float diamond = normalized.x + normalized.y;
		const float edgeSoftness = 1.5f / max(min(halfSize.x, halfSize.y), 1.0f);
		const float inside = saturate((1.0f - diamond) / edgeSoftness);
		// ふちの線（2 つめの色）
		const float borderWidth = g_params2.x / max(min(halfSize.x, halfSize.y), 1.0f);
		const float borderMask = saturate((diamond - (1.0f - borderWidth)) / edgeSoftness);
		const float3 color = lerp(g_color.rgb, g_color2.rgb, borderMask * g_color2.a);
		const float alpha = max(g_color.a, borderMask * g_color2.a) * inside;
		return float4(color, alpha);
	}

	// 角の丸い、1 色の四角形。ふちの 1 ピクセルだけなめらかにぼかす
	const float edgeDistance = RoundedRectDistance(fromCenter, halfSize, g_params.x);
	return float4(g_color.rgb, g_color.a * saturate(0.5f - edgeDistance));
}
