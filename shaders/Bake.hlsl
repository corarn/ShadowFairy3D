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

// ---------- 床：不ぞろいな敷石 ----------

Surface EvaluateFloor(float2 uv)
{
	static const float CELL_COUNT = 5.0f;

	// 石の輪郭がまっすぐな線にならないよう、位置を少しゆがめてから石に分ける
	const float2 warp = float2(Fbm(uv * 6.0f, 6.0f, 4), Fbm(uv * 6.0f + 3.3f, 6.0f, 4)) - 0.5f;
	const float2 p = uv * CELL_COUNT + warp * 0.55f;

	// いちばん近い石と、その次に近い石を探す。2つの距離の差が小さい所が、石と石のすき間
	const float2 cell = floor(p);
	const float2 f = frac(p);
	float nearest = 8.0f;
	float second = 8.0f;
	float2 nearestCell = 0.0f;
	for (int y = -1; y <= 1; y++)
	{
		for (int x = -1; x <= 1; x++)
		{
			const float2 neighbor = float2(x, y);
			const float2 wrapped = WrapCell(cell + neighbor, CELL_COUNT);
			const float2 seed = Hash22(wrapped) * 0.8f + 0.1f;
			const float gap = length(neighbor + seed - f);
			if (gap < nearest)
			{
				second = nearest;
				nearest = gap;
				nearestCell = wrapped;
			}
			else if (gap < second)
			{
				second = gap;
			}
		}
	}
	const float edge = second - nearest;
	const float stoneId = Hash21(nearestCell + 7.7f);

	// 石の面：すき間から立ち上がって平らになる。石ごとに高さと傾きが少し違う
	const float stoneMask = smoothstep(0.03f, 0.13f, edge);
	const float coarse = Fbm(uv * 12.0f, 12.0f, 5);
	const float fine = Fbm(uv * 64.0f, 64.0f, 4);
	const float pits = smoothstep(0.62f, 0.80f, Fbm(uv * 40.0f + 9.1f, 40.0f, 3));
	const float tilt = dot(f - 0.5f, Hash22(nearestCell + 3.1f) - 0.5f) * 0.25f;

	Surface surface;
	surface.height = stoneMask * (0.62f + stoneId * 0.22f + tilt) + coarse * 0.12f + fine * 0.05f - pits * 0.10f * stoneMask;

	// 色：石ごとに明るさと色味を少し変え、表面にむらを付ける
	const float3 stoneWarm = float3(0.50f, 0.44f, 0.36f);
	const float3 stoneCool = float3(0.36f, 0.36f, 0.37f);
	float3 stoneColor = lerp(stoneCool, stoneWarm, stoneId) * (0.70f + coarse * 0.55f);
	stoneColor *= 1.0f - pits * 0.35f;
	stoneColor = lerp(stoneColor, stoneColor * float3(0.80f, 0.74f, 0.66f), smoothstep(0.45f, 0.75f, Fbm(uv * 9.0f + 21.0f, 9.0f, 4)));

	// すき間：土と苔
	const float moss = smoothstep(0.40f, 0.70f, Fbm(uv * 10.0f + 5.5f, 10.0f, 4));
	const float3 gapColor = lerp(float3(0.085f, 0.07f, 0.055f), float3(0.10f, 0.16f, 0.055f), moss);

	// 苔はすき間から石のふちへ少しはみ出す
	const float mossCreep = (1.0f - smoothstep(0.03f, 0.30f, edge)) * moss;
	surface.color = lerp(gapColor, stoneColor, stoneMask);
	surface.color = lerp(surface.color, float3(0.11f, 0.17f, 0.06f), mossCreep * 0.55f);

	surface.roughness = lerp(0.95f, lerp(0.48f, 0.82f, coarse), stoneMask);
	surface.roughness = saturate(surface.roughness + pits * 0.2f);
	surface.occlusion = lerp(0.45f, 1.0f, smoothstep(0.0f, 0.22f, edge)) * (1.0f - pits * 0.3f);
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
	const float edge = min(toEdge.x, toEdge.y) + edgeNoise;

	const float blockMask = smoothstep(0.035f, 0.10f, edge);
	const float coarse = Fbm(uv * 10.0f + 2.0f, 10.0f, 5);
	const float fine = Fbm(uv * 72.0f, 72.0f, 4);
	const float chips = smoothstep(0.60f, 0.78f, Fbm(uv * 28.0f + 4.4f, 28.0f, 4));

	// 縦に流れた雨だれの跡
	const float streak = smoothstep(0.45f, 0.80f, Fbm(float2(uv.x * 22.0f, uv.y * 3.0f) + 8.0f, 22.0f, 4));

	Surface surface;
	surface.height = blockMask * (0.70f + blockId * 0.16f) + coarse * 0.13f + fine * 0.05f - chips * 0.12f * blockMask;

	const float3 stoneLight = float3(0.56f, 0.51f, 0.43f);
	const float3 stoneDark = float3(0.38f, 0.36f, 0.34f);
	float3 stoneColor = lerp(stoneDark, stoneLight, blockId) * (0.72f + coarse * 0.5f);
	stoneColor *= 1.0f - streak * 0.28f;
	stoneColor *= 1.0f - chips * 0.25f;
	const float3 mortarColor = float3(0.13f, 0.115f, 0.10f);
	surface.color = lerp(mortarColor, stoneColor, blockMask);

	surface.roughness = lerp(0.96f, lerp(0.62f, 0.90f, coarse), blockMask);
	surface.occlusion = lerp(0.40f, 1.0f, smoothstep(0.0f, 0.16f, edge)) * (1.0f - chips * 0.25f);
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
static const float BUMP_STRENGTH = 22.0f;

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
