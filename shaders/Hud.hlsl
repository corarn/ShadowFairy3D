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
static const float KIND_ICON = 6.0f;
static const float KIND_EDGE_GLOW = 7.0f;

// 強化の記号の番号。並び順は UpgradeKind と同じにすること（GameHud.cpp の UPGRADE_LABELS の icon も同じ番号）
static const int ICON_MAX_HP = 0;
static const int ICON_RING_SPEED = 1;
static const int ICON_RING_SIZE = 2;
static const int ICON_SHOCKWAVE = 3;
static const int ICON_PINCER = 4;
static const int ICON_THREAD = 5;
static const int ICON_SECOND_RING = 6;
// ICON_TENSION = 7（最後の形なので、IconDistance の最後に描く）
// 強化ではない記号：串刺しの数の「×」（文字の画像は大きさを変えられないので、式で描く）と、その下に敷く太った暗い「×」（白い閃光の上でも読めるように）
static const int ICON_MULTI_CROSS = 8;
static const int ICON_MULTI_CROSS_BACK = 9;
// 「×」の線の端の位置と太さ（記号の半分の大きさを 1 とした長さ）・暗い下敷きの太り
static const float MULTI_CROSS_REACH = 0.62f;
static const float MULTI_CROSS_WIDTH = 0.17f;
static const float MULTI_CROSS_BACK_GROW = 0.20f;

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

// --- 強化の記号（画像は使えないので、形までの距離の式で描く。中では負、外では正。単位は、記号の半分の大きさを 1 とした長さ） ---

// 線分 a-b までの距離
float SegmentDistance(float2 p, float2 a, float2 b)
{
	const float2 pa = p - a;
	const float2 ba = b - a;
	const float h = saturate(dot(pa, ba) / dot(ba, ba));
	return length(pa - ba * h);
}

// 輪（中心 center・半径 radius）の線までの距離
float RingDistance(float2 p, float2 center, float radius)
{
	return abs(length(p - center) - radius);
}

// ハート（下の先が原点、上のふくらみが高さ 1 あたり）。Inigo Quilez さんの式
float HeartDistance(float2 p)
{
	p.x = abs(p.x);
	if (p.y + p.x > 1.0f)
	{
		return length(p - float2(0.25f, 0.75f)) - 0.35355339f;
	}
	const float2 toTop = p - float2(0.0f, 1.0f);
	const float2 toMiddle = p - 0.5f * max(p.x + p.y, 0.0f);
	return sqrt(min(dot(toTop, toTop), dot(toMiddle, toMiddle))) * sign(p.x - p.y);
}

// 記号ごとの形。p は記号の真ん中が原点、上が +y、端が ±1
float IconDistance(int icon, float2 p)
{
	if (icon == ICON_MAX_HP)
	{
		// ハート（最大 HP）。右上に「＋」も付けてみたが、小さい丸の中ではハートのふくらみとくっついて読めなかったので、ハートだけにした
		const float heartScale = 1.45f;
		return HeartDistance((p - float2(0.0f, -0.78f)) / heartScale) * heartScale;
	}
	if (icon == ICON_RING_SPEED)
	{
		// 輪と、後ろに流れる速さの線（リングが速く往復する）
		const float ring = RingDistance(p, float2(0.25f, 0.0f), 0.52f) - 0.11f;
		float lines = 1e5f;
		[unroll]
		for (int i = 0; i < 3; i++)
		{
			const float y = 0.34f * (float)(i - 1);
			const float lineLength = (i == 1) ? 0.40f : 0.28f;
			lines = min(lines, SegmentDistance(p, float2(-0.95f, y), float2(-0.95f + lineLength, y)) - 0.07f);
		}
		return min(ring, lines);
	}
	if (icon == ICON_RING_SIZE)
	{
		// 小さい輪から大きい輪へ（リングが大きくなる）
		const float small = RingDistance(p, float2(-0.55f, -0.45f), 0.26f) - 0.08f;
		const float big = RingDistance(p, float2(0.22f, 0.18f), 0.66f) - 0.11f;
		return min(small, big);
	}
	if (icon == ICON_SHOCKWAVE)
	{
		// 真ん中の点から広がる 2 つの輪
		const float center = length(p) - 0.20f;
		const float inner = RingDistance(p, float2(0.0f, 0.0f), 0.52f) - 0.08f;
		const float outer = RingDistance(p, float2(0.0f, 0.0f), 0.86f) - 0.05f;
		return min(center, min(inner, outer));
	}

	if (icon == ICON_MULTI_CROSS || icon == ICON_MULTI_CROSS_BACK)
	{
		// 串刺しの「×」：斜めの太い線 2 本。下敷きは同じ形を太らせたもの
		const float cross = min(SegmentDistance(p, float2(-MULTI_CROSS_REACH, -MULTI_CROSS_REACH), float2(MULTI_CROSS_REACH, MULTI_CROSS_REACH)),
			SegmentDistance(p, float2(-MULTI_CROSS_REACH, MULTI_CROSS_REACH), float2(MULTI_CROSS_REACH, -MULTI_CROSS_REACH))) - MULTI_CROSS_WIDTH;
		return (icon == ICON_MULTI_CROSS_BACK) ? cross - MULTI_CROSS_BACK_GROW : cross;
	}

	// ここから下は「2 体」の記号。左右の 2 つの点（猫）を、どれも同じ位置・同じ大きさで描く（同じ仲間の記号だと読めるように）
	const float catRadius = 0.19f;
	const float catLeft = length(p - float2(-0.78f, 0.0f)) - catRadius;
	const float catRight = length(p - float2(0.78f, 0.0f)) - catRadius;
	const float cats = min(catLeft, catRight);
	if (icon == ICON_PINCER)
	{
		// はさみ雷：2 つの点の真ん中に、ジグザグの稲妻（2 体ではさんだ所に落ちる）
		const float2 a = float2(0.20f, 0.92f);
		const float2 b = float2(-0.18f, 0.06f);
		const float2 c = float2(0.16f, 0.06f);
		const float2 d = float2(-0.20f, -0.92f);
		const float bolt = min(min(SegmentDistance(p, a, b), SegmentDistance(p, b, c)), SegmentDistance(p, c, d)) - 0.10f;
		return min(cats, bolt);
	}
	if (icon == ICON_THREAD)
	{
		// 結びの糸：2 つの点を、ゆるく波打つ線で結ぶ（線そのものが武器）。波は、線分を 4 つに折って作る
		float thread = 1e5f;
		[unroll]
		for (int i = 0; i < 4; i++)
		{
			const float x0 = -0.60f + 0.30f * (float)i;
			const float y0 = (i % 2 == 0) ? 0.0f : 0.16f;
			const float y1 = (i % 2 == 0) ? 0.16f : 0.0f;
			thread = min(thread, SegmentDistance(p, float2(x0, y0), float2(x0 + 0.30f, y1)));
		}
		return min(cats, thread - 0.07f);
	}
	if (icon == ICON_SECOND_RING)
	{
		// ふたつ目の輪：2 つの点を結ぶ細い線の上に、輪が 2 つ（向かい合って走る）
		const float track = SegmentDistance(p, float2(-0.60f, 0.0f), float2(0.60f, 0.0f)) - 0.035f;
		const float ringA = RingDistance(p, float2(-0.26f, 0.0f), 0.24f) - 0.075f;
		const float ringB = RingDistance(p, float2(0.26f, 0.0f), 0.24f) - 0.075f;
		return min(cats, min(track, min(ringA, ringB)));
	}
	// ICON_TENSION 張りつめ：2 つの点を結ぶ、ぴんと張った太い線と、外へ引っぱる 2 つの矢じり（離れるほど強い）
	const float taut = SegmentDistance(p, float2(-0.58f, 0.0f), float2(0.58f, 0.0f)) - 0.06f;
	float arrows = 1e5f;
	[unroll]
	for (int side = 0; side < 2; side++)
	{
		const float sign = (side == 0) ? -1.0f : 1.0f;
		const float2 tip = float2(sign * 0.98f, 0.62f);
		arrows = min(arrows, SegmentDistance(p, float2(sign * 0.50f, 0.62f), tip) - 0.06f);
		arrows = min(arrows, SegmentDistance(p, tip, tip + float2(-sign * 0.20f, 0.18f)) - 0.06f);
		arrows = min(arrows, SegmentDistance(p, tip, tip + float2(-sign * 0.20f, -0.18f)) - 0.06f);
	}
	return min(cats, min(taut, arrows));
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

	if (abs(kind - KIND_ICON) < 0.5f)
	{
		// 強化の記号。下から「やわらかい光 → 暗い縁取り → 記号」の順に重ねる
		// params2：x = 記号の番号, y = 縁取りの太さ, z = 光の強さ（記号の半分の大きさを 1 とした長さ）
		const int icon = (int)(g_params2.x + 0.5f);
		// 記号は四角形の真ん中の 1/ICON_MARGIN に収め、まわりは縁取りと光のための余白にする
		const float ICON_MARGIN = 1.35f;
		const float2 p = float2(input.uv.x * 2.0f - 1.0f, 1.0f - input.uv.y * 2.0f) * ICON_MARGIN;
		const float distance = IconDistance(icon, p);
		const float pixel = 2.0f * ICON_MARGIN / max(g_rect.z, 1.0f);
		const float fill = saturate(0.5f - distance / pixel) * g_color.a;
		const float outline = saturate(0.5f - (distance - g_params2.y) / pixel) * g_color2.a;
		const float glow = exp(-max(distance, 0.0f) * 5.0f) * g_params2.z * g_color.a;

		float3 color = g_color.rgb;
		float alpha = glow;
		// 縁取りを光の上に重ねる
		color = lerp(g_color.rgb, g_color2.rgb, outline / max(outline + alpha * (1.0f - outline), 1e-4f));
		alpha = outline + alpha * (1.0f - outline);
		// 記号を縁取りの上に重ねる
		color = lerp(color, g_color.rgb, fill / max(fill + alpha * (1.0f - fill), 1e-4f));
		alpha = fill + alpha * (1.0f - fill);
		return float4(color, alpha);
	}

	if (abs(kind - KIND_EDGE_GLOW) < 0.5f)
	{
		// 四角形のふちから内側へ、なめらかに薄くなる色（食らったときの赤いふち）。真ん中は塗らない
		// params2：x = 色が届く深さ（ピクセル）
		const float2 toEdge = halfSize - abs(fromCenter);
		// 上下・左右のふちを、角で丸くつなぐ（近いほうのふちだけを使うと、角に斜めの線が出る）
		const float2 nearEdge = saturate(1.0f - toEdge / max(g_params2.x, 1.0f));
		const float amount = saturate(length(nearEdge));
		// 3 乗で、ふちは濃く・内側へは急に消す（2 乗だと、深さの半分でも 1/4 の濃さが残り、画面全体が染まって見えた）
		return float4(g_color.rgb, g_color.a * amount * amount * amount);
	}

	// 角の丸い、1 色の四角形。ふちの 1 ピクセルだけなめらかにぼかす
	const float edgeDistance = RoundedRectDistance(fromCenter, halfSize, g_params.x);
	return float4(g_color.rgb, g_color.a * saturate(0.5f - edgeDistance));
}
