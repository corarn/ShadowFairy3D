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

// ---------- 床：長さの不ぞろいな、四角い敷石 ----------

// 段 row の、k 番目の継ぎ目の位置。継ぎ目を少しずつずらして、石の長さを不ぞろいにする
float FloorJointPosition(float k, float row, float columnCount)
{
	const float wrapped = WrapCell(float2(k, 0.0f), columnCount).x;
	return k + Hash21(float2(wrapped, row) + 2.9f) * 0.55f;
}

Surface EvaluateFloor(float2 uv)
{
	static const float ROW_COUNT = 5.0f;
	static const float COLUMN_COUNT = 3.0f;

	// 継ぎ目の幅の半分（段の高さを 1 としたときの割合。段が 80cm なら約 1cm）
	static const float JOINT_HALF_WIDTH = 0.013f;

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
	const float2 stone = float2(WrapCell(float2(stoneColumn, 0.0f), COLUMN_COUNT).x, row);
	const float stoneId = Hash21(stone + 7.7f);
	const float stoneId2 = Hash21(stone + 31.3f);

	// 石のふちまでの距離。ふちを少し波打たせて、欠けた感じにする
	const float sideDistance = min(columnPosition - left, right - columnPosition) * (ROW_COUNT / COLUMN_COUNT);
	const float rowDistance = min(rowFraction, 1.0f - rowFraction);
	const float chipped = (Fbm(uv * 40.0f, 40.0f, 3) - 0.5f) * 0.012f;
	const float edge = min(sideDistance, rowDistance) + chipped;

	const float stoneMask = smoothstep(JOINT_HALF_WIDTH, JOINT_HALF_WIDTH + 0.010f, edge);

	// 長年踏まれて、ふちが丸くすり減っている
	const float worn = smoothstep(JOINT_HALF_WIDTH, 0.085f, edge);

	const float coarse = Fbm(uv * 9.0f + stoneId * 5.0f, 9.0f, 5);
	const float grain = Fbm(uv * 96.0f, 96.0f, 4);
	const float pits = smoothstep(0.66f, 0.82f, Fbm(uv * 56.0f + 9.1f, 56.0f, 3)) * stoneMask;

	// 細いひび。3割くらいの石にだけ入れる
	const float crackLine = abs(Fbm(uv * 7.0f + stoneId2 * 9.0f, 7.0f, 4) - 0.5f);
	const float crack = (1.0f - smoothstep(0.0f, 0.012f, crackLine)) * step(0.70f, stoneId2) * stoneMask;

	Surface surface;
	surface.height = stoneMask * (0.50f + worn * 0.22f + stoneId * 0.10f)
		+ (coarse - 0.5f) * 0.10f * stoneMask + (grain - 0.5f) * 0.035f - pits * 0.07f - crack * 0.10f;

	// 色：灰色がかった石。石ごとに少しだけ色味が違い、しみ・むらがある
	const float3 stoneWarm = float3(0.40f, 0.36f, 0.30f);
	const float3 stoneCool = float3(0.29f, 0.29f, 0.29f);
	float3 stoneColor = lerp(stoneCool, stoneWarm, stoneId) * (0.80f + coarse * 0.40f);
	stoneColor *= 0.90f + grain * 0.20f;
	stoneColor *= 1.0f - pits * 0.30f - crack * 0.45f;

	// 大きなしみ（雨水が運んだ土）と、ふちにたまった汚れ
	const float stain = smoothstep(0.50f, 0.78f, Fbm(uv * 5.0f + 21.0f, 5.0f, 5));
	stoneColor = lerp(stoneColor, stoneColor * float3(0.70f, 0.64f, 0.55f), stain * 0.7f);
	stoneColor *= lerp(0.72f, 1.0f, worn);

	// 継ぎ目：土。ところどころ苔が生えて、石のふちへ少しはみ出す
	const float moss = smoothstep(0.46f, 0.68f, Fbm(uv * 6.0f + 5.5f, 6.0f, 5));
	const float3 jointColor = lerp(float3(0.075f, 0.062f, 0.048f), float3(0.070f, 0.115f, 0.040f), moss);
	const float mossCreep = (1.0f - smoothstep(JOINT_HALF_WIDTH, 0.11f, edge)) * moss;
	surface.color = lerp(jointColor, stoneColor, stoneMask);
	surface.color = lerp(surface.color, float3(0.085f, 0.13f, 0.045f), mossCreep * 0.6f);

	// よく踏まれる石の真ん中は、すり減って少しなめらか
	surface.roughness = lerp(0.95f, lerp(0.50f, 0.78f, coarse), stoneMask);
	surface.roughness = saturate(surface.roughness + pits * 0.2f + mossCreep * 0.3f);
	surface.occlusion = lerp(0.50f, 1.0f, smoothstep(0.0f, 0.06f, edge)) * (1.0f - pits * 0.3f - crack * 0.3f);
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
