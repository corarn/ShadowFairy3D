// 被写界深度（ピントのぼけ）。ピントを合わせた所（RenderWorld::GetFocusPoint）はくっきり、そこから離れるほど、ぼかす。
// ぼかす強さは RenderWorld::GetCinematicAmount（0 = 遊んでいる最中、1 = タイトルやカットシーン）で変える。
// 遊んでいる最中は、猫・敵・予告が見づらくならないことが最優先。広場の外の遠い背景だけを、少しぼかす。
//
// 4 回描く（DepthOfFieldPass.cpp）：
//   PSDownsample : 半分の大きさへ縮める。a に「符号付きのぼけの大きさ（CoC = Circle of Confusion、ぼけの円の半径）」を入れる
//   PSGather     : 半分の大きさのまま、円の形にサンプルを集めてぼかす。明るい点は、そのまま丸い玉ぼけになる
//   PSFill       : ぼかした絵に残るざらつきを、となりとならして消す
//   PSComposite  : 元の大きさの絵と、ぼかした絵を、ぼけの大きさに応じて混ぜる
// CoC の単位は「半分の画像のピクセル」。プラスは奥のぼけ、マイナスは手前のぼけ。
#include "Common.hlsli"

// FullscreenDrawer::SetPassConstants で渡す数値（DepthOfFieldPass.cpp と同じ並び）
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;	// xyz = ピントを合わせる 3D の点, w = 映画らしさ（0 = 遊び、1 = タイトル・カットシーン）
	float4 g_passParams1;	// x = 奥のぼけの最大（映画）, y = 手前のぼけの最大（映画）, z = 奥のぼけの最大（遊び）, w = 遊びでくっきり残す半径（m）
};

// 1 回め（PSDownsample）と 3 回め（PSComposite）が読む画像
Texture2D g_color : register(t0);			// 今の絵（HDR）
Texture2D<float> g_depth : register(t1);	// 奥行き（0 = 手前、1 = 空）

// 2 回め（PSGather）は、t0 に 1 回めで作った半分の画像（rgb = 色, a = 符号付きの CoC）を受け取る。
// 同じ番号に名前を 2 つ付けないよう、g_color の名前のまま読む

// 3 回め（PSComposite）が読む画像
Texture2D g_halfBlurred : register(t2);		// rgb = ぼかした色, a = 手前のぼけが、そのピクセルを覆っている割合

// --- 奥行きと距離 ---
static const float SKY_DEPTH = 0.99999f;		// これより奥は、何も描かれていない空
static const float SKY_DISTANCE = 100000.0f;	// 空は、とても遠い（m）として扱う
static const float MIN_FOCUS_DISTANCE = 0.5f;	// ピントの距離の下限（m）。0 で割らないため

// --- 映画（タイトル・カットシーン）のピント ---
// ピントの距離の前後この割合と、さらに IN_FOCUS_MARGIN（m）は、まったくぼかさない（猫の体の厚みがぼけないように）
static const float IN_FOCUS_RATIO = 0.08f;
static const float IN_FOCUS_MARGIN = 0.6f;
// 手前側は、くっきりの幅を広くとる（ボスにピントが合っているとき、ボスより手前にいる猫までは、くっきり残すため）
static const float NEAR_IN_FOCUS_RATIO = 0.35f;
// 奥のぼけの増え方。「(距離 - ピント) ÷ 距離」はレンズのぼけと同じ形（遠くへ行くほど一定の大きさに近づく）。それに掛ける倍率
// （1.6 だと、タイトル画面の背景の城も広場も、形の分からない紫のかたまりになっていた。城の形が分かる程度にする）
// （1.0 でもまだ、背景が形のない紫のかたまりだったので 0.7 にした）
static const float FAR_SCALE = 0.7f;
// 手前のぼけの増え方。カットシーンで、ボスより手前にいる猫が見分けられなくならないよう、ゆるやかにする
// （ピントの約 6 割の距離で、いちばん大きいぼけになる）
static const float NEAR_SCALE = 0.7f;

// --- 遊んでいる最中 ---
// くっきり残す半径（g_passParams1.w）の外から、この距離（m）をかけて、いちばん強いぼけまで上げる（境目が見えないように）
// （35 m だと、遊ぶカメラから見える手すりの外（中心から 13～30 m）は、ほとんどぼけなかった。手すりのすぐ外から効くように詰めた）
static const float GAMEPLAY_BLUR_RAMP = 20.0f;

// --- 集め方 ---
static const int FAR_TAP_COUNT = 48;		// 奥のぼけで集めるサンプルの数
static const int NEAR_TAP_COUNT = 24;		// 手前のぼけで集めるサンプルの数（手前のぼけは映画のときだけ）
static const float GOLDEN_ANGLE = 2.39996323f;	// 黄金角（ラジアン）。円の中に、むらなくサンプルを散らすため
static const float MIN_BLUR_RADIUS = 0.5f;	// これより小さいぼけは、ぼかさない（ぼかしても見た目が変わらない）
static const float NEAR_COVER_SCALE = 2.0f;	// 手前のぼけの縁でも、半分ほど覆えば覆いきったとみなす（縁が薄くなりすぎないように）

// --- 混ぜ方 ---
static const float BLEND_START_COC = 0.25f;	// CoC がこれを超えたら、ぼかした絵を混ぜ始める
static const float BLEND_FULL_COC = 1.0f;	// CoC がこれ以上なら、ぼかした絵だけにする

// 1 ピクセルの、符号付きのぼけの大きさ（半分の画像のピクセル）を計算する
float ComputeCoc(float2 uv, float depth)
{
	const float cinematicAmount = g_passParams0.w;
	const bool isSky = depth >= SKY_DEPTH;
	const float3 position = ReconstructWorldPosition(uv, min(depth, SKY_DEPTH));
	const float distanceToCamera = isSky ? SKY_DISTANCE : distance(position, g_cameraPos.xyz);
	const float focusDistance = max(distance(g_passParams0.xyz, g_cameraPos.xyz), MIN_FOCUS_DISTANCE);

	// 映画：ピントの距離から前後に離れるほど、ぼかす（レンズと同じく、奥は遠くで一定に、手前は近いほど急に大きくなる）
	const float focusBand = focusDistance * IN_FOCUS_RATIO + IN_FOCUS_MARGIN;
	const float farAmount = saturate((distanceToCamera - (focusDistance + focusBand)) / distanceToCamera * FAR_SCALE);
	const float nearBand = focusDistance * NEAR_IN_FOCUS_RATIO + IN_FOCUS_MARGIN;
	const float nearAmount = saturate((focusDistance - nearBand - distanceToCamera) / distanceToCamera * NEAR_SCALE);

	// 遊び：広場の中心から横に離れた、遠い背景だけをぼかす（カメラの向きにかかわらず、広場の中は 0 のまま）
	const float horizontalDistance = isSky ? SKY_DISTANCE : length(position.xz);
	const float gameplayAmount = saturate((horizontalDistance - g_passParams1.w) / GAMEPLAY_BLUR_RAMP);

	// 遊び → 映画へ、なめらかにつなぐ。手前のぼけは映画のときだけ
	const float farCoc = lerp(gameplayAmount * g_passParams1.z, farAmount * g_passParams1.x, cinematicAmount);
	const float nearCoc = nearAmount * g_passParams1.y * cinematicAmount;
	return (nearCoc > farCoc) ? -nearCoc : farCoc;
}

// 1 回め：半分の大きさへ縮める。元の 2×2 ピクセルの色を平均し、CoC は「くっきり寄り」に決める
float4 PSDownsample(FullscreenOutput input) : SV_Target
{
	uint width, height;
	g_color.GetDimensions(width, height);
	const int2 maxPixel = int2(width, height) - 1;
	const int2 basePixel = int2(input.svPosition.xy) * 2;

	float3 colorSum = 0.0f;
	float nearMax = 0.0f;
	float farMin = SKY_DISTANCE;
	for (int i = 0; i < 4; i++)
	{
		const int2 pixel = min(basePixel + int2(i & 1, i >> 1), maxPixel);
		const float2 uv = (float2(pixel) + 0.5f) / float2(width, height);
		const float coc = ComputeCoc(uv, g_depth.Load(int3(pixel, 0)));
		colorSum += g_color.Load(int3(pixel, 0)).rgb;
		nearMax = max(nearMax, -coc);
		farMin = min(farMin, max(coc, 0.0f));
	}

	// 奥のぼけは 4 つのうち最小（くっきりした物が 1 つでも混ざっていたら、そのかたまりは「くっきり」扱いにして、
	// まわりのぼけた背景へ色がにじみ出さないようにする）。手前のぼけは最大（手前の物は、外へ広がってよい）
	const float coc = (nearMax > 0.0f) ? -nearMax : farMin;
	return float4(colorSum * 0.25f, coc);
}

// 2 回め：円の形にサンプルを集めてぼかす（半分の大きさ）
float4 PSGather(FullscreenOutput input) : SV_Target
{
	uint width, height;
	g_color.GetDimensions(width, height);
	const float2 texelSize = 1.0f / float2(width, height);

	const float4 center = g_color.SampleLevel(g_pointClamp, input.uv, 0);
	const float centerFar = max(center.a, 0.0f);
	const float centerNear = max(-center.a, 0.0f);
	const float nearRadius = g_passParams1.y * g_passParams0.w;

	// 遊んでいる最中の広場の中は、ここで終わる（ぼかさない）
	if (centerFar < MIN_BLUR_RADIUS && nearRadius < MIN_BLUR_RADIUS)
	{
		return float4(center.rgb, 0.0f);
	}

	// サンプルを散らす円を、ピクセルごとに少し回す（同じ模様が並んで見えないように）
	const float rotation = InterleavedGradientNoise(input.svPosition.xy) * 2.0f * PI;

	// 奥のぼけ：自分のぼけの円の中にあって、しかも「その点自身もここまでぼけが届く」サンプルだけを集める。
	// ピントの合った手前の物（CoC が小さい）は届かないので混ざらない → 手前の物の色が、ぼけた背景へにじまない
	float3 farSum = center.rgb;
	float farWeight = 1.0f;
	if (centerFar >= MIN_BLUR_RADIUS)
	{
		for (int i = 0; i < FAR_TAP_COUNT; i++)
		{
			const float radius = sqrt((i + 0.5f) / FAR_TAP_COUNT) * centerFar;
			const float angle = i * GOLDEN_ANGLE + rotation;
			const float4 tap = g_color.SampleLevel(g_pointClamp, input.uv + float2(cos(angle), sin(angle)) * radius * texelSize, 0);
			const float weight = saturate(min(max(tap.a, 0.0f), centerFar) - radius + 1.0f);
			farSum += tap.rgb * weight;
			farWeight += weight;
		}
	}
	const float3 farColor = farSum / farWeight;

	// 手前のぼけ：手前の物のぼけは、外側へはみ出して広がる。「その点のぼけの円が、ここまで届く」サンプルを集める
	float3 nearSum = 0.0f;
	float nearWeight = 0.0f;
	if (nearRadius >= MIN_BLUR_RADIUS)
	{
		for (int i = 0; i < NEAR_TAP_COUNT; i++)
		{
			const float radius = sqrt((i + 0.5f) / NEAR_TAP_COUNT) * nearRadius;
			const float angle = i * GOLDEN_ANGLE + rotation;
			const float4 tap = g_color.SampleLevel(g_pointClamp, input.uv + float2(cos(angle), sin(angle)) * radius * texelSize, 0);
			const float weight = saturate(max(-tap.a, 0.0f) - radius + 1.0f);
			nearSum += tap.rgb * weight;
			nearWeight += weight;
		}
	}
	const float3 nearColor = (nearWeight > 0.0f) ? nearSum / nearWeight : farColor;
	const float nearCover = max(saturate(nearWeight / NEAR_TAP_COUNT * NEAR_COVER_SCALE), saturate(centerNear));

	return float4(lerp(farColor, nearColor, nearCover), nearCover);
}

// 2.5 回め：ぼかした絵に残る「ざらつき」を、となりのピクセルとならして消す（半分の大きさ）。
// 大きなぼけの円（半径 11 ピクセル = 約 380 ピクセルぶんの面積）を 48 個のサンプルで埋めているので、
// 2 回めの結果には、ピクセルごとにばらつきが残る。3×3 の山形の重みで平均すると、ばらつきが約 4 割に減る。
// ここでは t0 = 1 回めの絵（a = 符号付きの CoC）、t2 = 2 回めの絵（a = 手前のぼけの覆い）を読む
float4 PSFill(FullscreenOutput input) : SV_Target
{
	uint width, height;
	g_halfBlurred.GetDimensions(width, height);
	const int2 maxPixel = int2(width, height) - 1;
	const int2 pixel = int2(input.svPosition.xy);

	const float4 center = g_halfBlurred.Load(int3(pixel, 0));
	const float centerCoc = g_color.Load(int3(pixel, 0)).a;

	// ぼかしていないピクセル（ピントの合った所）は、そのまま返す
	if (centerCoc < MIN_BLUR_RADIUS && center.a <= 0.0f)
	{
		return center;
	}

	float4 sum = 0.0f;
	float weightSum = 0.0f;
	for (int y = -1; y <= 1; y++)
	{
		for (int x = -1; x <= 1; x++)
		{
			const int2 tapPixel = clamp(pixel + int2(x, y), int2(0, 0), maxPixel);
			const float4 tap = g_halfBlurred.Load(int3(tapPixel, 0));
			const float tapCoc = g_color.Load(int3(tapPixel, 0)).a;

			// 山形の重み（真ん中 4、上下左右 2、斜め 1）
			float weight = (2.0f - abs(x)) * (2.0f - abs(y));

			// ピントの合ったとなり（ぼかしていない物）は混ぜない。混ぜると、くっきりした物の色が、ぼけた背景へにじむ
			const bool isTapBlurred = (tapCoc >= MIN_BLUR_RADIUS) || (tap.a > 0.0f) || (x == 0 && y == 0);
			weight *= isTapBlurred ? 1.0f : 0.0f;

			sum += tap * weight;
			weightSum += weight;
		}
	}
	return sum / weightSum;
}

// 3 回め：元の大きさの絵と、ぼかした絵を混ぜる
float4 PSComposite(FullscreenOutput input) : SV_Target
{
	const int3 pixel = int3(input.svPosition.xy, 0);
	const float4 sharp = g_color.Load(pixel);
	const float4 blurred = g_halfBlurred.SampleLevel(g_linearClamp, input.uv, 0);

	// 奥のぼけは、元の大きさのピクセルごとに計算し直す（くっきりした物の輪郭が、半分の画像の粗さでぼやけないように）
	const float coc = ComputeCoc(input.uv, g_depth.Load(pixel));
	const float farMix = smoothstep(BLEND_START_COC, BLEND_FULL_COC, coc);
	const float mixAmount = max(farMix, blurred.a);
	return float4(lerp(sharp.rgb, blurred.rgb, mixAmount), sharp.a);
}
