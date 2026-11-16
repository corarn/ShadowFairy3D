// 床と壁の模様を計算で作る。起動時に1回だけ画面全体に描いて、テクスチャへ焼き込む。
// 出力は2枚：A = rgb 色 / a 高さ、B = rg 凹凸の向き / b ざらつき / a くぼみの暗さ。
// どの模様も上下左右がつながるように作ってあるので、並べても継ぎ目が出ない。
#include "Common.hlsli"
#include "Noise.hlsli"

struct BakeOutput
{
	float4 colorHeight : SV_Target0;
	float4 bumpRoughnessOcclusion : SV_Target1;
};

struct Surface
{
	float3 color;
	float height;
	float roughness;
	float occlusion;
};

// ---------- 床：大きさも形もそろわない敷石 ----------
// お手本の絵の石畳のように、長い石・短い石・半分に割った石が混ざる。
// 段（横一列）ごとに継ぎ目をずらし、さらに一部の石を縦か横に2つに割って、同じ形が並ばないようにする

// 段 row の、k 番目の継ぎ目の位置。継ぎ目を少しずつずらして、石の長さを不ぞろいにする
float FloorJointPosition(float k, float row, float columnCount)
{
	const float wrapped = WrapCell(float2(k, 0.0f), columnCount).x;
	return k + Hash21(float2(wrapped, row) + 2.9f) * 0.62f;
}

// 角を丸めた四角の、ふちまでの距離。d = 左右のふち・上下のふちまでの距離、radius = 角の丸み
float RoundedEdgeDistance(float2 d, float radius)
{
	if (d.x < radius && d.y < radius)
	{
		return radius - length(radius - d);
	}
	return min(d.x, d.y);
}

Surface EvaluateFloor(float2 uv)
{
	// 模様1枚（4m 四方）に、8段 × 平均 5個。段の高さは 50cm
	static const float ROW_COUNT = 8.0f;
	static const float COLUMN_COUNT = 5.0f;

	// 継ぎ目の幅の半分（段の高さを 1 としたときの割合。段が 50cm なら約 1cm）
	static const float JOINT_HALF_WIDTH = 0.017f;

	// 石を2つに割る割合。横に割る（細長い石が2本）・縦に割る（四角い石が2つ）
	static const float SPLIT_ACROSS_CHANCE = 0.22f;
	static const float SPLIT_ALONG_CHANCE = 0.48f;

	const float rowPosition = uv.y * ROW_COUNT;
	const float row = WrapCell(float2(floor(rowPosition), 0.0f), ROW_COUNT).x;
	const float rowFraction = frac(rowPosition);

	// 段ごとに横へずらして、継ぎ目が縦に一直線に並ばないようにする
	const float columnPosition = uv.x * COLUMN_COUNT + Hash21(float2(row, 1.0f)) * COLUMN_COUNT;
	const float column = floor(columnPosition);

	// この点が、継ぎ目の左右どちらの石に乗っているかを決める
	float stoneColumn = column;
	float left = FloorJointPosition(column, row, COLUMN_COUNT);
	float right = FloorJointPosition(column + 1.0f, row, COLUMN_COUNT);
	if (columnPosition < left)
	{
		stoneColumn = column - 1.0f;
		right = left;
		left = FloorJointPosition(column - 1.0f, row, COLUMN_COUNT);
	}
	float2 stone = float2(WrapCell(float2(stoneColumn, 0.0f), COLUMN_COUNT).x, row);

	// 石の中での位置（段の高さを 1 とした長さ）。横 = 左右のふちから、縦 = 上下のふちから
	const float columnToRow = ROW_COUNT / COLUMN_COUNT;
	float2 fromLow = float2((columnPosition - left) * columnToRow, rowFraction);
	float2 size = float2((right - left) * columnToRow, 1.0f);

	// 一部の石を2つに割る。割った片方ずつに、別の番号を付ける
	const float splitRoll = Hash21(stone + 51.7f);
	if (splitRoll < SPLIT_ACROSS_CHANCE)
	{
		const float half = step(0.5f, fromLow.y);
		fromLow.y -= half * 0.5f;
		size.y = 0.5f;
		stone += float2(0.0f, half * 0.37f);
	}
	else if (splitRoll < SPLIT_ALONG_CHANCE && size.x > 1.1f)
	{
		const float cut = size.x * (0.40f + Hash21(stone + 3.1f) * 0.20f);
		const float isRight = step(cut, fromLow.x);
		fromLow.x -= isRight * cut;
		size.x = lerp(cut, size.x - cut, isRight);
		stone += float2(isRight * 0.53f, 0.0f);
	}
	const float stoneId = Hash21(stone + 7.7f);
	const float stoneId2 = Hash21(stone + 31.3f);
	const float2 tiltDirection = Hash22(stone + 17.0f) - 0.5f;

	// 石のふちまでの距離。角を少し丸め、ふちを波打たせて、欠けた感じにする
	const float2 toEdge = min(fromLow, size - fromLow);
	const float cornerRadius = 0.05f + stoneId2 * 0.07f;
	const float chipped = (Fbm(uv * 40.0f, 40.0f, 3) - 0.5f) * 0.030f;
	// 大きな欠け：ところどころ、ふちがえぐれている
	const float bigChip = smoothstep(0.68f, 0.80f, Fbm(uv * 14.0f + 2.0f, 14.0f, 3)) * 0.05f;
	const float edge = RoundedEdgeDistance(toEdge, cornerRadius) + chipped - bigChip * (1.0f - smoothstep(0.0f, 0.12f, min(toEdge.x, toEdge.y)));

	const float stoneMask = smoothstep(JOINT_HALF_WIDTH, JOINT_HALF_WIDTH + 0.012f, edge);

	// 長年踏まれて、ふちが丸くすり減っている
	const float worn = smoothstep(JOINT_HALF_WIDTH, 0.10f, edge);

	const float coarse = Fbm(uv * 9.0f + stoneId * 5.0f, 9.0f, 5);
	const float grain = Fbm(uv * 96.0f, 96.0f, 4);
	const float pits = smoothstep(0.68f, 0.84f, Fbm(uv * 56.0f + 9.1f, 56.0f, 3)) * stoneMask;

	// ひび：割れた石のように、まっすぐに近い線が折れ曲がってつながる（ボロノイの境目を使う）。
	// 4割くらいの石にだけ入れ、線の途中を所々切って、描いた線に見えないようにする
	const float2 crackCell = Voronoi(uv * 6.0f + float2(stoneId, stoneId2) * 0.0f, 6.0f);
	const float crackBreak = smoothstep(0.40f, 0.55f, Fbm(uv * 11.0f + 30.0f, 11.0f, 3));
	const float crack = (1.0f - smoothstep(0.006f, 0.022f, crackCell.y)) * step(0.60f, stoneId2) * crackBreak * stoneMask;

	// 石ごとの傾き：敷いてから長い年月で、石が少しずつ沈んで、そろわない向きに傾いている
	const float tilt = dot(fromLow - size * 0.5f, tiltDirection) * 0.10f;

	Surface surface;
	surface.height = stoneMask * (0.52f + worn * 0.20f + stoneId * 0.08f + tilt)
		+ (coarse - 0.5f) * 0.10f * stoneMask + (grain - 0.5f) * 0.035f - pits * 0.06f - crack * 0.14f;

	// 色：青みがかった灰色の石。石ごとの色味の差は小さめ（床の模様が、猫や敵より目立たないように）
	const float3 stoneWarm = float3(0.37f, 0.345f, 0.31f);
	const float3 stoneCool = float3(0.29f, 0.30f, 0.31f);
	float3 stoneColor = lerp(stoneCool, stoneWarm, stoneId) * (0.80f + coarse * 0.40f);
	stoneColor *= 0.90f + grain * 0.20f;
	stoneColor *= 1.0f - pits * 0.28f - crack * 0.55f;

	// 大きなしみ（雨水が運んだ土）と、ふちにたまった汚れ
	const float stain = smoothstep(0.50f, 0.78f, Fbm(uv * 5.0f + 21.0f, 5.0f, 5));
	stoneColor = lerp(stoneColor, stoneColor * float3(0.72f, 0.67f, 0.58f), stain * 0.6f);
	stoneColor *= lerp(0.74f, 1.0f, worn);

	// 継ぎ目：土。ところどころ苔と小さな草が生えて、石のふちへ少しはみ出す
	const float moss = smoothstep(0.44f, 0.66f, Fbm(uv * 6.0f + 5.5f, 6.0f, 5));
	const float tufts = smoothstep(0.55f, 0.75f, Fbm(uv * 48.0f + 1.3f, 48.0f, 3)) * moss;
	// 継ぎ目の土は、真っ黒にしない（暗すぎると、床が太い黒線の格子に見え、猫や敵より目立つ）
	const float3 jointColor = lerp(float3(0.105f, 0.090f, 0.074f), float3(0.075f, 0.125f, 0.048f), moss) * (0.8f + tufts * 0.5f);
	const float mossCreep = (1.0f - smoothstep(JOINT_HALF_WIDTH, 0.12f + tufts * 0.05f, edge)) * moss;
	surface.color = lerp(jointColor, stoneColor, stoneMask);
	surface.color = lerp(surface.color, float3(0.075f, 0.125f, 0.042f), mossCreep * 0.6f);
	surface.height += tufts * (1.0f - stoneMask) * 0.20f;

	// よく踏まれる石の真ん中は、すり減って少しなめらか
	surface.roughness = lerp(0.95f, lerp(0.50f, 0.78f, coarse), stoneMask);
	surface.roughness = saturate(surface.roughness + pits * 0.2f + mossCreep * 0.3f + crack * 0.2f);
	surface.occlusion = lerp(0.50f, 1.0f, smoothstep(0.0f, 0.07f, edge)) * (1.0f - pits * 0.3f - crack * 0.35f);
	return surface;
}

// ---------- 壁：切り出した石を積んだもの ----------

Surface EvaluateWall(float2 uv)
{
	static const float ROW_COUNT = 4.0f;
	static const float COLUMN_COUNT = 2.0f;

	// 段ごとに横へずらして積む（れんが積み）。ずらす量は段ごとに違う
	const float row = floor(uv.y * ROW_COUNT);
	const float rowOffset = Hash21(float2(row, 3.0f)) + row * 0.5f;
	const float2 p = float2(uv.x * COLUMN_COUNT + rowOffset, uv.y * ROW_COUNT);
	const float2 block = float2(WrapCell(float2(floor(p.x), 0.0f), COLUMN_COUNT).x, row);
	const float2 f = frac(p);
	const float blockId = Hash21(block + 13.0f);

	// 石のふちまでの距離（横長なので、横は長さの比で直す）
	const float2 toEdge = min(f, 1.0f - f) * float2(COLUMN_COUNT > 1.0f ? 2.0f : 1.0f, 1.0f);
	const float edgeNoise = (Fbm(uv * 24.0f, 24.0f, 3) - 0.5f) * 0.05f;
	const float edgeBase = min(toEdge.x, toEdge.y) + edgeNoise;

	// 角の大きな欠け：ふちの近くだけ、ところどころ石がえぐれて、継ぎ目が太く見える
	const float bigChip = smoothstep(0.64f, 0.80f, Fbm(uv * 16.0f + 7.0f, 16.0f, 3)) * (1.0f - smoothstep(0.04f, 0.22f, edgeBase));
	const float edge = edgeBase - bigChip * 0.09f;

	const float blockMask = smoothstep(0.035f, 0.10f, edge);
	const float coarse = Fbm(uv * 10.0f + 2.0f, 10.0f, 5);
	const float fine = Fbm(uv * 72.0f, 72.0f, 4);
	const float chips = smoothstep(0.60f, 0.78f, Fbm(uv * 28.0f + 4.4f, 28.0f, 4));

	// 石の面のふくらみ：手で切り出した石は、真ん中が少し盛り上がり、ふちに向かって丸く落ちる
	const float pillow = smoothstep(0.0f, 0.24f, edge);

	// ひび：3割くらいの石にだけ、折れ曲がった細い割れ目（ボロノイの境目）を入れる
	const float2 crackCell = Voronoi(uv * 5.0f + 1.7f, 5.0f);
	// 線の途中を所々切って、網目に見えないようにする
	const float crackBreak = smoothstep(0.45f, 0.58f, Fbm(uv * 9.0f + 50.0f, 9.0f, 3));
	const float crack = (1.0f - smoothstep(0.004f, 0.014f, crackCell.y)) * step(0.70f, Hash21(block + 41.0f)) * crackBreak * blockMask;

	// 縦に流れた雨だれの跡
	const float streak = smoothstep(0.45f, 0.80f, Fbm(float2(uv.x * 22.0f, uv.y * 3.0f) + 8.0f, 22.0f, 4));

	Surface surface;
	surface.height = blockMask * (0.62f + pillow * 0.14f + blockId * 0.16f) + coarse * 0.13f + fine * 0.05f - chips * 0.12f * blockMask - crack * 0.12f;

	const float3 stoneLight = float3(0.56f, 0.51f, 0.43f);
	const float3 stoneDark = float3(0.38f, 0.36f, 0.34f);
	float3 stoneColor = lerp(stoneDark, stoneLight, blockId) * (0.72f + coarse * 0.5f);
	stoneColor *= 1.0f - streak * 0.28f;
	stoneColor *= 1.0f - chips * 0.25f - crack * 0.45f;
	// 欠けた所は、風雨にさらされた時間が短いので、少し明るい生地が見える
	stoneColor *= 1.0f + bigChip * blockMask * 0.18f;
	const float3 mortarColor = float3(0.13f, 0.115f, 0.10f);
	surface.color = lerp(mortarColor, stoneColor, blockMask);

	surface.roughness = lerp(0.96f, lerp(0.62f, 0.90f, coarse), blockMask);
	surface.occlusion = lerp(0.40f, 1.0f, smoothstep(0.0f, 0.16f, edge)) * (1.0f - chips * 0.25f - crack * 0.3f);
	return surface;
}

// 高さの傾きから、凹凸の向きを作る。となりの点との高さの差が大きいほど、面が大きく傾いている
BakeOutput Finish(Surface center, float heightRight, float heightDown, float bumpStrength)
{
	const float2 slope = float2(center.height - heightRight, center.height - heightDown) * bumpStrength;

	BakeOutput output;
	output.colorHeight = float4(center.color, saturate(center.height));
	output.bumpRoughnessOcclusion = float4(saturate(slope * 0.5f + 0.5f), center.roughness, center.occlusion);
	return output;
}

static const float BAKE_TEXEL = 1.0f / 1024.0f;
// 高さ 1 を約 3cm、1ピクセルを約 4mm として、実際の傾きに近い強さにしてある
static const float BUMP_STRENGTH = 9.0f;

BakeOutput PSBakeFloor(FullscreenOutput input)
{
	const Surface center = EvaluateFloor(input.uv);
	const float heightRight = EvaluateFloor(input.uv + float2(BAKE_TEXEL, 0.0f)).height;
	const float heightDown = EvaluateFloor(input.uv + float2(0.0f, BAKE_TEXEL)).height;
	return Finish(center, heightRight, heightDown, BUMP_STRENGTH);
}

BakeOutput PSBakeWall(FullscreenOutput input)
{
	const Surface center = EvaluateWall(input.uv);
	const float heightRight = EvaluateWall(input.uv + float2(BAKE_TEXEL, 0.0f)).height;
	const float heightDown = EvaluateWall(input.uv + float2(0.0f, BAKE_TEXEL)).height;
	return Finish(center, heightRight, heightDown, BUMP_STRENGTH);
}

// ---------- 3D のノイズ：霧・岩・石・松の模様が読む、なめらかにつながるむら ----------
// TextureBaker::BakeNoiseVolume が、1 層（z）ずつ描く。rgba に、細かさの違う 4 段のノイズを入れる。
// どの段も、1 辺のマスの数が画像の 1 辺を割り切るので、上下左右前後がつながり、繰り返しても継ぎ目が出ない

// x = 今描いている層の番号, y = 1 辺のテクセル数
cbuffer BakeConstants : register(b2)
{
	float4 g_bakeParams;
};

// 段ごとの、画像の 1 辺あたりのマスの数（r がいちばん粗い）。Common.hlsli の NOISE_VOLUME_TILE（= r のマスの数）と合わせること
static const float4 NOISE_VOLUME_CELLS = float4(8.0f, 16.0f, 32.0f, 64.0f);
// 段ごとに別の模様にするための、ずらし
static const float4 NOISE_VOLUME_SEEDS = float4(0.0f, 131.0f, 257.0f, 389.0f);

// マスの番号を 0 ～ period-1 に折り返す（3D 版）
float3 WrapCell3(float3 cell, float period)
{
	return cell - period * floor((cell + 0.5f) / period);
}

// period マスごとに同じ模様が繰り返す、なめらかな 0～1 のノイズ（Noise.hlsli の ValueNoise3 の、繰り返す版）
float PeriodicValueNoise3(float3 p, float period, float seed)
{
	const float3 cell = floor(p);
	float3 f = frac(p);
	f = f * f * (3.0f - 2.0f * f);
	const float n000 = Hash31(WrapCell3(cell + float3(0, 0, 0), period) + seed);
	const float n100 = Hash31(WrapCell3(cell + float3(1, 0, 0), period) + seed);
	const float n010 = Hash31(WrapCell3(cell + float3(0, 1, 0), period) + seed);
	const float n110 = Hash31(WrapCell3(cell + float3(1, 1, 0), period) + seed);
	const float n001 = Hash31(WrapCell3(cell + float3(0, 0, 1), period) + seed);
	const float n101 = Hash31(WrapCell3(cell + float3(1, 0, 1), period) + seed);
	const float n011 = Hash31(WrapCell3(cell + float3(0, 1, 1), period) + seed);
	const float n111 = Hash31(WrapCell3(cell + float3(1, 1, 1), period) + seed);
	return lerp(
		lerp(lerp(n000, n100, f.x), lerp(n010, n110, f.x), f.y),
		lerp(lerp(n001, n101, f.x), lerp(n011, n111, f.x), f.y), f.z);
}

float4 PSBakeNoiseVolume(FullscreenOutput input) : SV_Target
{
	// テクセルの番号（0 ～ 1辺-1）。テクセルの真ん中ではなく番号そのもので計算するので、いちばん細かい段（1 テクセル = 1 マス）でも、
	// マスの角の値がそのまま入り、読むときの 3 軸の線形補間で、なめらかなノイズになる
	const float size = g_bakeParams.y;
	const float3 texel = float3(floor(input.svPosition.xy), g_bakeParams.x);
	float4 noise;
	[unroll]
	for (int i = 0; i < 4; i++)
	{
		const float cells = NOISE_VOLUME_CELLS[i];
		noise[i] = PeriodicValueNoise3(texel * (cells / size), cells, NOISE_VOLUME_SEEDS[i]);
	}
	return noise;
}
