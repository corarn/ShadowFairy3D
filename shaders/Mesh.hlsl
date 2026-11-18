// メッシュを描く。ここでは光の計算はせず、表面の情報（色・向き・ざらつきなど）だけを G バッファへ書き出す。
// 光の計算は、後から画面全体に1回だけ行う（Lighting.hlsl）。物がいくつ重なっていても、光の計算は見えている面の分だけで済む。
#include "Common.hlsli"
#include "Noise.hlsli"

#define MATERIAL_PLAIN 0
#define MATERIAL_STONE_FLOOR 1
#define MATERIAL_STONE_WALL 2
#define MATERIAL_SLIME 3
#define MATERIAL_FUR 4
#define MATERIAL_GROUND 5
#define MATERIAL_ROCK 6
#define MATERIAL_MASONRY 7
#define MATERIAL_FOLIAGE 8
#define MATERIAL_WATER 9

// 床の真ん中の、暗い石の盤の半径（m）。月の紋章（直径 11.5m）が、ちょうど収まる大きさ
#define PLAZA_INLAY_RADIUS 5.75f

// 舞台（円）の半径（m）。Game.h の ARENA_RADIUS と同じ値にすること。
// ボスの予告は舞台より大きく描くことがあるので、壁の外にはみ出したぶんをここで切り落とす
#define ARENA_RADIUS 11.0f

// 毛（MATERIAL_FUR）で、材質の「模様の繰り返し」（g_materialParams.w）がこの値以上なら、ボスの毛として描く。
// 猫は 1 のままなので、猫の見た目は変わらない（BossView.cpp の BOSS_FUR_STYLE と合わせること）
#define BOSS_FUR_STYLE_THRESHOLD 1.5f

// 猫の毛：毛すじの明暗の暗い側（1 = 明暗なし）と、毛の中で回り込む光の色（毛の色に掛けて足す）・月の側にも残す割合
static const float CAT_FUR_STRAND_DARK = 0.84f;
static const float3 CAT_FUR_SCATTER_COLOR = float3(0.13f, 0.095f, 0.075f);
static const float CAT_FUR_SCATTER_FLOOR = 0.3f;

// SceneRenderer.h の ObjectConstants と同じ並びにすること
cbuffer ObjectConstants : register(b1)
{
	float4x4 g_world;
	float4x4 g_worldInverseTranspose;
	float4 g_baseColor;			// rgb = 色, a = 種類ごとに意味が変わる値（予告円の進み具合・白く光る強さ など）
	float4 g_materialParams;	// x = ざらつき, y = 金属っぽさ, z = 見た目の種類, w = 模様の繰り返し
	float4 g_emissive;			// rgb = 自分で光る色, a = 動きのずらし
	float4 g_objectFlags;		// x = 1 なら、動くキャラクター・動く光（TAA 用の射影のずらしを打ち消して描く）。yzw = 輪郭の光の色
	float4 g_glowFlags;			// 光るものだけ：x = 1 なら動く光るもの、y = 1 なら舞台の光るもの（TAA の印をどちらに書くか。PSGlow）。zw は使わない
};

// 起動時に焼き込んだ模様。A は rgb = 色 / a = 高さ、B は rg = 凹凸の向き / b = ざらつき / a = くぼみの暗さ
Texture2D g_floorTextureA : register(t0);
Texture2D g_floorTextureB : register(t1);
Texture2D g_wallTextureA : register(t2);
Texture2D g_wallTextureB : register(t3);

struct VSInput
{
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 color : COLOR0;
};

struct VSOutput
{
	float4 svPosition : SV_Position;
	float3 worldPosition : TEXCOORD0;
	float3 normal : TEXCOORD1;
	float2 uv : TEXCOORD2;
	float4 color : COLOR0;
	float3 localPosition : TEXCOORD3;
};

struct GBufferOutput
{
	float4 albedoMetallic : SV_Target0;		// rgb = 色, a = 金属っぽさ
	float4 normalRoughness : SV_Target1;	// rgb = 面の向き, a = ざらつき
	float4 emissiveOcclusion : SV_Target2;	// rgb = 自分で光る色, a = くぼみの暗さ
};

// 形そのものを動かす（スライムのぷるぷる）。影を描くときも同じ形にしたいので、関数に分けてある
float3 AnimatePosition(float3 localPosition)
{
	const int kind = (int)g_materialParams.z;
	if (kind == MATERIAL_SLIME)
	{
		// 上にいくほど大きく揺らし、底は地面に付けたままにする
		const float time = g_cameraPos.w * 3.0f + g_emissive.a;
		const float lift = saturate(localPosition.y * 1.5f);
		const float squash = sin(time) * 0.07f;
		localPosition.y *= 1.0f + squash;
		localPosition.xz *= 1.0f - squash * 0.5f;
		localPosition.x += sin(time * 0.7f + localPosition.y * 4.0f) * 0.03f * lift;
	}
	return localPosition;
}

VSOutput VSMain(VSInput input)
{
	VSOutput output;
	const float3 localPosition = AnimatePosition(input.position);
	const float4 worldPosition = mul(float4(localPosition, 1.0f), g_world);
	output.svPosition = mul(worldPosition, g_viewProj);

	// 動くキャラクターと動く光は、TAA 用の射影のずらし（g_temporalParams.xy。画面の 0～1 での量）を打ち消して描く。
	// ずらしたまま描くと、前の絵をあまり混ぜられない動く物の上で、ずらしの揺れがそのままちらつきに見えるため。
	// 画面の位置（0～1、下向きが正）のずれを、クリップ空間（-1～1、上向きが正）のずれに直して引く。TAA が切のときは 0 なので何も変わらない
	output.svPosition.xy -= float2(g_temporalParams.x, -g_temporalParams.y) * 2.0f * output.svPosition.w * g_objectFlags.x;
	output.worldPosition = worldPosition.xyz;
	output.normal = mul(float4(input.normal, 0.0f), g_worldInverseTranspose).xyz;
	output.uv = input.uv;
	output.color = input.color;
	output.localPosition = input.position;
	return output;
}

// 影の画像を描くとき用。太陽から見た位置だけ出せばよい
float4 VSShadow(VSInput input) : SV_Position
{
	const float3 localPosition = AnimatePosition(input.position);
	const float4 worldPosition = mul(float4(localPosition, 1.0f), g_world);
	return mul(worldPosition, g_shadowViewProj);
}

// 凹凸の向き（接線空間）を、面の向きに合わせて 3D 空間の向きへ直す。
// 上から貼る面では x→X, y→Z として足し込む（白色合成：傾きを足してから正規化）
float3 ApplyPlanarNormal(float3 normal, float2 bump, float3 axisU, float3 axisV, float strength)
{
	return normalize(normal + (axisU * bump.x + axisV * bump.y) * strength);
}

// ---------- ダメージを受けた瞬間に体を光らせる値（PSGBuffer と、敵の石の部品 ShadeSlimeStone の両方で使う） ----------
// 真っ白に光らせると、どの種類の敵か（体の色）が分からなくなるので、体の色みを残した明るい色で光らせる。
// HURT_FLASH_TINT が 0 なら白、1 なら体の色そのもの。HURT_FLASH_GAIN は光の強さ
static const float HURT_FLASH_TINT = 0.6f;
static const float HURT_FLASH_GAIN = 3.0f;
// 敵が倒れた瞬間からはじけるまでの「白い光」（9 回目）。effectParam が KILL_FLASH_BASE より大きいとき、(値 - KILL_FLASH_BASE) の強さで、
// 体の色を残さず白く光らせる（GameView.h の KILL_FLASH_PARAM_BASE と同じ値にすること）。白 = 当たった芯・倒れた瞬間（一瞬だけ）の色の役割
static const float KILL_FLASH_BASE = 2.0f;
static const float KILL_FLASH_GAIN = 2.6f;

// 体に足す光の色。ふだん（0～1）は体の色みを残した当たった光、KILL_FLASH_BASE を超えたら白い光
float3 BodyFlashEmissive(float flashParam, float3 hue)
{
	if (flashParam > KILL_FLASH_BASE)
	{
		return float3(1.0f, 1.0f, 1.0f) * (saturate(flashParam - KILL_FLASH_BASE) * KILL_FLASH_GAIN);
	}
	return flashParam * lerp(float3(1.0f, 1.0f, 1.0f), hue, HURT_FLASH_TINT) * HURT_FLASH_GAIN;
}

// ---------- 石畳（ShadeStoneFloor）が使う、自分用の関数と値 ----------

// 焼いた床の模様の、石の並べ方（Bake.hlsl の EvaluateFloor と同じ数にすること）
static const float FLOOR_ROW_COUNT = 8.0f;
static const float FLOOR_COLUMN_COUNT = 5.0f;
static const float FLOOR_SPLIT_ACROSS_CHANCE = 0.22f;
static const float FLOOR_SPLIT_ALONG_CHANCE = 0.48f;

// 石 1 枚ごとの、明るさのずれ（±12%）と、色みのずれ（暖かい ⇔ 冷たい。色相で ±3 度くらい）
static const float FLOOR_STONE_TONE_RANGE = 0.24f;
static const float FLOOR_STONE_HUE_RANGE = 0.05f;

// 割れて沈んだ石の割合と、その傾きの強さ
static const float FLOOR_BROKEN_CHANCE = 0.09f;
static const float FLOOR_BROKEN_TILT = 0.22f;

// 中心から東西南北（門・橋の向き）へ通る、すり減った道。幅の半分（m）と、明るくする量
static const float FLOOR_PATH_HALF_WIDTH = 0.75f;
static const float FLOOR_PATH_BRIGHTEN = 0.45f;

// 細かい目地を弱め始める・弱め終わるカメラからの距離（m）。遊ぶときのカメラは、見ている点から 11.5 ～ 30 m（ふだんは 12 ～ 16 m）。
// 画面の手前～真ん中の床は、カメラから約 9 ～ 12 m なので、13 からにして、手前の目地は弱めない（弱まるのは画面の奥・カメラが引いたときだけ）
static const float FLOOR_JOINT_FADE_NEAR = 13.0f;
static const float FLOOR_JOINT_FADE_FAR = 30.0f;

// 床の真ん中の光だまりを、月のある側へずらす距離（m）。
// （2.0 では、遊ぶ場所の真ん中まで暗い側に入り、手前（画面の下）が暗く見えた）
static const float FLOOR_MOON_POOL_SHIFT = 1.0f;
// 光だまりの真ん中と、ふちでの明るさ（掛ける数）
static const float FLOOR_POOL_CENTER_BRIGHTNESS = 1.22f;
static const float FLOOR_POOL_RIM_BRIGHTNESS = 0.58f;

// 数 m の大きさのむら（湿り・汚れ・乾いた所）の周波数（1 m あたり。0.15 で、いちばん粗い段が約 7 m）
static const float FLOOR_MOTTLE_FREQUENCY = 0.15f;

// 手すりの足元の暗い帯の幅（m）と暗さ。門の開いた所の幅の半分（m。手すりは門から 0.151 rad 離れて始まる）
static const float FLOOR_RAIL_CONTACT_WIDTH = 0.9f;
static const float FLOOR_RAIL_CONTACT_DARKEN = 0.45f;
static const float FLOOR_GATE_HALF_WIDTH = 1.6f;

// 月の紋章（石に彫った溝と、色の違う石のはめ込み）の半径（m）。前の光る板（直径 11.5 m）と同じ大きさ
static const float FLOOR_EMBLEM_RADIUS = 5.75f;
// 紋章の外側の輪の溝の濃さ（ひし形・三日月のふちの溝を 1 として）と、東西南北で途切れさせる幅（0 = 道の真上、1 = 斜め 45 度。この値より道に近い所は彫らない）
static const float FLOOR_EMBLEM_RING_STRENGTH = 0.55f;
static const float FLOOR_EMBLEM_RING_GAP = 0.12f;
// 真ん中の少し青い石の盤の色みを、ふちで混ぜる幅（m）。くっきりした境目が、遊びの円に見えないように
static const float FLOOR_INLAY_EDGE_BLEND = 1.5f;
// 溝の深さ（m）と、溝の中の暗さ
static const float FLOOR_GROOVE_DEPTH = 0.012f;
static const float FLOOR_GROOVE_DARKEN = 0.30f;
// 遊ぶ場所での、溝の暗さ・くぼみの暗さ・彫りの深さ（目地を静かにしたぶん、紋章の溝の輪と星が、猫の足元の輪や予告の線と競っていたので 1 段やわらげる）
static const float FLOOR_PLAY_GROOVE_DARKEN = 0.20f;
static const float FLOOR_PLAY_GROOVE_OCCLUSION = 0.15f;
static const float FLOOR_PLAY_GROOVE_DEPTH_SCALE = 0.6f;

// 遊ぶ場所（広場の真ん中から、この半径まで）は、細かい模様を抑えて静かにする。手すりの近く（外側の帯）は、今の細かさを残す。
// （6 回目の講評：目地の濃い線が画面いっぱいに一様に入り、猫・敵・弾と同じくらい目立っていた。模様は縁に寄せ、明暗は大きな光だまりで付ける）
static const float FLOOR_PLAY_RADIUS = 9.0f;
static const float FLOOR_PLAY_EDGE_WIDTH = 1.4f;
// 遊ぶ場所での、目地の暗さを石の色へ寄せる割合（0 = 今のまま、1 = 目地が消える）。線は消さず、近くで見れば石畳に見える程度に残す
static const float FLOOR_PLAY_JOINT_SOFTEN = 0.55f;
// 遊ぶ場所での、焼いたくぼみの暗さ（目地と石のふち）を戻す割合
static const float FLOOR_PLAY_OCCLUSION_LIFT = 0.5f;
// 遊ぶ場所での、凹凸（目地の彫り・石の傾き）の強さに掛ける数
static const float FLOOR_PLAY_BUMP_SCALE = 0.45f;
// 遊ぶ場所での、石 1 枚ごとの明るさ・色みのばらつきに掛ける数（数 m の大きなむらは、そのまま残す）
static const float FLOOR_PLAY_STONE_VARIATION = 0.5f;
// 床（広場）の彩度に掛ける数。床は、猫・敵・予告・弾より地味にする
static const float FLOOR_SATURATION = 0.65f;

// 焼いた床の模様で、段 row の k 番目の継ぎ目の位置（Bake.hlsl の FloorJointPosition と同じ式）
float FloorStoneJoint(float k, float row)
{
	const float wrapped = WrapCell(float2(k, 0.0f), FLOOR_COLUMN_COUNT).x;
	return k + Hash21(float2(wrapped, row) + 2.9f) * 0.62f;
}

// 床の uv（4 m で 1）から、乗っている石の番号を出す。焼いた模様と同じ並べ方を、ノイズを使わずに計算し直す。
// 焼いた模様は 4 m ごとに同じ石が繰り返すが、この番号は繰り返さないので、石ごとの明るさ・色みで繰り返しを崩せる
float2 FloorStoneKey(float2 uv)
{
	const float rowGlobal = floor(uv.y * FLOOR_ROW_COUNT);
	const float row = WrapCell(float2(rowGlobal, 0.0f), FLOOR_ROW_COUNT).x;
	const float rowFraction = frac(uv.y * FLOOR_ROW_COUNT);
	const float columnPosition = uv.x * FLOOR_COLUMN_COUNT + Hash21(float2(row, 1.0f)) * FLOOR_COLUMN_COUNT;
	const float column = floor(columnPosition);

	float stoneColumn = column;
	float left = FloorStoneJoint(column, row);
	float right = FloorStoneJoint(column + 1.0f, row);
	if (columnPosition < left)
	{
		stoneColumn = column - 1.0f;
		right = left;
		left = FloorStoneJoint(column - 1.0f, row);
	}
	// 焼いた模様と同じく、一部の石は 2 つに割れている。割れた片方ずつに、別の番号を付ける
	const float2 stone = float2(WrapCell(float2(stoneColumn, 0.0f), FLOOR_COLUMN_COUNT).x, row);
	const float splitRoll = Hash21(stone + 51.7f);
	float half = 0.0f;
	if (splitRoll < FLOOR_SPLIT_ACROSS_CHANCE)
	{
		half = step(0.5f, rowFraction);
	}
	else
	{
		const float columnToRow = FLOOR_ROW_COUNT / FLOOR_COLUMN_COUNT;
		const float width = (right - left) * columnToRow;
		if (splitRoll < FLOOR_SPLIT_ALONG_CHANCE && width > 1.1f)
		{
			const float cut = width * (0.40f + Hash21(stone + 3.1f) * 0.20f);
			half = 2.0f * step(cut, (columnPosition - left) * columnToRow);
		}
	}
	return float2(stoneColumn + half * 0.31f, rowGlobal);
}

// 高さ（m）の模様から、面の向きを傾ける（となりのピクセルとの差を使う。PerturbNormalByHeight と同じ考え方の、床用）
float3 FloorPerturbByHeight(VSOutput input, float3 surfaceNormal, float height)
{
	const float3 positionDx = ddx(input.worldPosition);
	const float3 positionDy = ddy(input.worldPosition);
	const float3 tangentX = cross(positionDy, surfaceNormal);
	const float3 tangentY = cross(surfaceNormal, positionDx);
	const float area = dot(positionDx, tangentX);
	const float3 slope = sign(area) * (ddx(height) * tangentX + ddy(height) * tangentY);
	return normalize(abs(area) * surfaceNormal - slope);
}

// 細い線（中心からの距離 distance が 0 の所）を、1 ピクセルの幅（pixel）ぶん太くぼかして描く。遠くでちらつかないように、太くしたぶん薄くする
float FloorLine(float distance, float halfWidth, float pixel)
{
	const float width = halfWidth + pixel;
	return (1.0f - smoothstep(width * 0.5f, width, distance)) * saturate(halfWidth / width + 0.35f);
}

// 月の紋章を、石に彫った溝（groove）と、色の違う石のはめ込み（inlay）として計算する。
// 形は、前の光る紋章（GlowShapes.hlsli の GLOW_CIRCLE）と同じ：外側の二重の輪・内側の輪・8 方向のひし形・あいだの点・真ん中の三日月
// footprint = 1 ピクセルが床の上で何 m か（分岐の中で呼ぶので、fwidth は呼ぶ側で計算しておく）
void FloorMoonEmblem(float2 position, float footprint, out float groove, out float inlay)
{
	// p は、半径を 1 とした座標（+Z = 奥が上）
	const float2 p = position / FLOOR_EMBLEM_RADIUS;
	const float radius = length(p);
	const float pixel = footprint / FLOOR_EMBLEM_RADIUS;

	// 8 方向の向き（1 周で 0 ～ 8）。輪の切れ目と、ひし形の両方で使う
	const float turn = atan2(p.y, p.x) / (2.0f * PI) * 8.0f;

	// 輪：彫った溝。外側の 1 本だけを、うすく・途切れた弧で残す。
	// （7 回目の講評：内側の輪・二重の外側の輪が、猫の足元の輪・予告の円と同じ「遊びの円」に見えた。内側の輪と、二重の内側の 1 本は彫らない）
	// 東西南北（門へ続く道の向き）で、踏まれてすり減って溝が消えている。4 本の弧に分かれる
	const float axisTurn = abs(frac(turn * 0.5f + 0.5f) - 0.5f) * 2.0f;
	const float ringArc = smoothstep(FLOOR_EMBLEM_RING_GAP, FLOOR_EMBLEM_RING_GAP + 0.12f, axisTurn);
	groove = FloorLine(abs(radius - 0.93f), 0.010f, pixel) * ringArc * FLOOR_EMBLEM_RING_STRENGTH;

	// 8 方向のひし形：はめ込んだ石。ふちには細い溝
	const float offAxis = abs(frac(turn + 0.5f) - 0.5f) / 8.0f * (2.0f * PI) * radius;
	const float along = saturate((radius - 0.52f) / 0.32f);
	const float spikeHalfWidth = 0.040f * (1.0f - along);
	const float spikeDistance = max(offAxis - spikeHalfWidth, max(0.52f - radius, radius - 0.84f));
	const float spikePixel = pixel * 1.5f;
	const float spike = 1.0f - smoothstep(-spikePixel, spikePixel, spikeDistance);

	// ひし形のあいだの点：小さな丸い穴
	const float offHalf = abs(frac(turn) - 0.5f) / 8.0f * (2.0f * PI) * radius;
	const float dotHole = 1.0f - smoothstep(0.012f - pixel, 0.016f + pixel, length(float2(radius - 0.70f, offHalf)));

	// 真ん中の三日月（大きい円から、ずらした円をくり抜く）：はめ込んだ石。ふちには細い溝
	const float moonDistance = max(radius - 0.356f, 0.306f - length(p - float2(0.120f, 0.060f)));
	const float moon = 1.0f - smoothstep(-pixel, pixel, moonDistance);

	inlay = max(spike, moon);
	groove = max(groove, max(FloorLine(abs(spikeDistance), 0.0035f, spikePixel), FloorLine(abs(moonDistance), 0.004f, pixel)));
	groove = max(groove, dotHole);
}

// 散った落ち葉と、白っぽい花びら。0.35 m のマスに 1 枚まで、ところどころに置く。density = 置く割合（0 ～ 1）。
// 戻り値: x = 葉の覆い具合, y = 花びらの覆い具合
// footprint = 1 ピクセルが床の上で何 m か（分岐の中で呼ぶので、fwidth は呼ぶ側で計算しておく）
float2 FloorLitter(float2 position, float density, float footprint)
{
	static const float CELL_SIZE = 0.35f;
	const float2 cell = floor(position / CELL_SIZE);
	const float2 jitter = Hash22(cell + 13.7f);
	const float roll = Hash21(cell + 4.1f);
	const float2 local = (position / CELL_SIZE - cell - (0.25f + jitter * 0.5f)) * CELL_SIZE;
	// 向きをばらばらに回した、細長い楕円
	const float angle = roll * 37.0f;
	const float2 axis = float2(cos(angle), sin(angle));
	const float2 rotated = float2(dot(local, axis), dot(local, float2(-axis.y, axis.x)));
	const float isPetal = step(0.55f, Hash21(cell + 8.3f));
	const float2 size = lerp(float2(0.100f, 0.055f), float2(0.055f, 0.036f), isPetal);
	const float shape = length(rotated / size);
	const float edge = footprint / size.y + 0.15f;
	const float cover = (1.0f - smoothstep(1.0f - edge, 1.0f, shape)) * step(roll, density);
	return float2(cover * (1.0f - isPetal), cover * isPetal);
}

void ShadeStoneFloor(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float occlusion)
{
	// 戦いの舞台（円い広場）では、床は四角い板で描いているので、円の外を切り落とす。
	// 重い模様の計算（Fbm）より前に捨てて、捨てるピクセルまで模様を計算しないようにする。g_emissive.a に床の円の半径が入っている（0 なら四角い床）
	const float plazaRadius = g_emissive.a;
	const float fromCenter = length(input.worldPosition.xz);
	if (plazaRadius > 0.5f)
	{
		clip(plazaRadius - fromCenter);
	}

	const float2 p = input.worldPosition.xz;
	const float2 uv = p * g_materialParams.w;
	const float4 a = g_floorTextureA.Sample(g_linearWrap, uv);
	const float4 b = g_floorTextureB.Sample(g_linearWrap, uv);
	albedo = a.rgb * g_baseColor.rgb;
	roughness = b.b;
	occlusion = b.a;
	const bool isPlaza = (plazaRadius > 0.5f);

	// 目地（石と石のすき間）の所。焼いた高さが低い所が目地
	const float joint = 1.0f - smoothstep(0.25f, 0.42f, a.a);
	// カメラから遠い所ほど、細かい目地を弱める（遠くの細かい格子は、絵のざわつきにしかならない）。控室は今のまま
	const float farFade = isPlaza ? smoothstep(FLOOR_JOINT_FADE_NEAR, FLOOR_JOINT_FADE_FAR, distance(input.worldPosition, g_cameraPos.xyz)) : 0.0f;

	// 凹凸の強さ。円い広場では 0.6 に弱める（1.0 だと、黒い目地の細かい格子が、猫や敵と同じ強さで目に入った。目地は「模様」ではなく「質感」にする）
	// 遠くでは、さらに弱める
	// 遊ぶ場所の中は 1、手すりへ向かう外側の帯で 0 になる
	const float playZone = isPlaza ? 1.0f - smoothstep(FLOOR_PLAY_RADIUS, FLOOR_PLAY_RADIUS + FLOOR_PLAY_EDGE_WIDTH, fromCenter) : 0.0f;
	// 遊ぶ場所では、さらに弱める（目地の彫りの陰が、細かい黒い格子に見えないように）
	const float bumpStrength = isPlaza ? lerp(0.6f, 0.35f, farFade) * lerp(1.0f, FLOOR_PLAY_BUMP_SCALE, playZone) : 1.0f;
	normal = ApplyPlanarNormal(normal, b.rg * 2.0f - 1.0f, float3(1, 0, 0), float3(0, 0, 1), bumpStrength);

	if (isPlaza)
	{
		// 遠くの目地と、遊ぶ場所の目地を、石の平均の色へ寄せ、くぼみの暗さも戻す（大きいほうを使う）
		// 遊ぶ場所では、目地のすぐ脇（焼いた模様で、すり減ったふちが暗くしてある所）までを、広めの範囲として寄せる
		const float jointWide = 1.0f - smoothstep(0.30f, 0.56f, a.a);
		const float jointSoften = max(joint * farFade * 0.65f, jointWide * playZone * FLOOR_PLAY_JOINT_SOFTEN);
		albedo = lerp(albedo, float3(0.33f, 0.32f, 0.31f) * g_baseColor.rgb, jointSoften);
		occlusion = lerp(occlusion, 1.0f, jointSoften);
		// 焼いた模様のくぼみの暗さは、目地の外（石のふちの丸み）まで広がっていて、目地の線を太く見せる。遊ぶ場所では、その暗さも戻す
		occlusion = lerp(occlusion, 1.0f, playZone * FLOOR_PLAY_OCCLUSION_LIFT);

		// ---- 石 1 枚ごとの違い（石の番号からの乱数。ノイズは使わない） ----
		const float2 stoneKey = FloorStoneKey(uv);
		const float stoneTone = Hash21(stoneKey + 0.37f);
		const float stoneHue = Hash21(stoneKey + 19.1f);
		const float stoneRoll = Hash21(stoneKey + 47.3f);
		// 遊ぶ場所では、ばらつきを小さくする（石 1 枚ずつのまだらが、細かい市松模様に見えないように）
		const float stoneVariation = lerp(1.0f, FLOOR_PLAY_STONE_VARIATION, playZone);
		albedo *= 1.0f + (stoneTone - 0.5f) * FLOOR_STONE_TONE_RANGE * stoneVariation;
		albedo *= 1.0f + (stoneHue - 0.5f) * FLOOR_STONE_HUE_RANGE * stoneVariation * float3(1.0f, 0.0f, -1.0f);
		// 床の彩度を 1 段落とす（焼いた模様の目地のこけの緑・汚れの茶も含めて）。紋章のはめ込みの銀青は、この後で足すので残る
		albedo = lerp(dot(albedo, float3(0.2126f, 0.7152f, 0.0722f)).xxx, albedo, FLOOR_SATURATION);

		// ---- 数 m の大きさのむら（湿り・汚れ・乾いてすれた所）。石 1 枚ごとの違いの上に、もう 1 段大きな模様を重ねる ----
		// 焼いた 3D ノイズを低い周波数で 1 回だけ読む（r ≒ 7 m、g ≒ 3.5 m、b ≒ 1.7 m の大きさのむら）。
		// なめらかな面ぜんたいのむらなので、縮小版を使って読み、遠くでもちらつかないようにする
		const float4 mottleNoise = g_noiseVolume.Sample(g_linearWrap, float3(p.x, 4.6f, p.y) * (FLOOR_MOTTLE_FREQUENCY / NOISE_VOLUME_TILE));
		const float wetMottle = smoothstep(0.44f, 0.62f, dot(mottleNoise.rg, float2(0.65f, 0.35f)));
		const float dirtMottle = smoothstep(0.50f, 0.72f, (1.0f - mottleNoise.r) * 0.45f + mottleNoise.b * 0.55f) * (1.0f - wetMottle);
		const float dryMottle = saturate(1.0f - wetMottle - dirtMottle) * smoothstep(0.35f, 0.60f, mottleNoise.g);
		// 真ん中（遊ぶ場所）では、湿りの暗さを弱める（前に、真ん中の暗いかたまりの上で黒猫が沈んだため）
		// （7 回目の講評：大きな明るさのむらが弱く、同じレンガが続いて見えた。湿り・汚れ・乾いた所の明暗を、もう 1 段強くした：
		//   湿り 0.88 / 0.76 → 0.84 / 0.70 倍、汚れ 0.88, 0.80, 0.68 → 0.80, 0.77, 0.72 倍（暖色を弱めて暗さで見せる）、乾いた所 +20% → +30%）
		const float wetDarken = lerp(0.84f, 0.70f, smoothstep(PLAZA_INLAY_RADIUS * 0.6f, ARENA_RADIUS * 0.8f, fromCenter));
		// 湿った所：暗く、少し青く、つやがある（月の映り込みが出る）。
		// つやは、ふちの近く（水たまりの出る所）だけ。遊ぶ場所の真ん中までつやを出すと、映り込みのちらつき（--flicker）が増えた
		albedo *= lerp(float3(1.0f, 1.0f, 1.0f), float3(0.97f, 0.99f, 1.06f) * wetDarken, wetMottle);
		roughness = lerp(roughness, roughness * 0.72f, wetMottle * smoothstep(ARENA_RADIUS * 0.6f, ARENA_RADIUS * 0.8f, fromCenter));
		// 汚れ：雨水が運んだ土。少し暖かく暗く、ざらつく
		albedo *= lerp(float3(1.0f, 1.0f, 1.0f), float3(0.80f, 0.77f, 0.72f), dirtMottle);
		roughness = lerp(roughness, saturate(roughness + 0.10f), dirtMottle);
		// 乾いてすれた所：明るく、ざらつく
		albedo *= 1.0f + dryMottle * 0.30f;
		roughness = lerp(roughness, saturate(roughness + 0.08f), dryMottle);

		// 遊ぶ場所の真ん中（紋章の盤の内側）は落ち着かせる。飾り（割れた石・草・落ち葉）は、外側・ふち・道の脇に寄せる
		const float outer = smoothstep(PLAZA_INLAY_RADIUS + 0.4f, ARENA_RADIUS * 0.80f, fromCenter);

		// ---- すり減った道：中心から東西南北（門・橋の向き）へ。踏まれて、明るく・なめらかで、目地が浅い ----
		// 焼いた 3D ノイズを 1 回だけ読み、粗い 2 段（rg）を道の揺れに、細かい 2 段（ba）を目地の草のまだらに使う
		const float4 floorNoise = g_noiseVolume.Sample(g_linearWrap, float3(p.x, 2.3f, p.y) * (0.45f / NOISE_VOLUME_TILE));
		const float pathWobble = (dot(floorNoise.rg, float2(0.667f, 0.333f)) - 0.5f) * 0.7f;
		const float axisDistance = min(abs(p.x), abs(p.y)) + pathWobble;
		const float path = (1.0f - smoothstep(FLOOR_PATH_HALF_WIDTH * 0.55f, FLOOR_PATH_HALF_WIDTH * 1.25f, axisDistance))
			* smoothstep(PLAZA_INLAY_RADIUS - 0.3f, PLAZA_INLAY_RADIUS + 0.6f, fromCenter);
		albedo = lerp(albedo, float3(0.36f, 0.345f, 0.325f) * g_baseColor.rgb, joint * path * 0.7f);
		albedo *= 1.0f + FLOOR_PATH_BRIGHTEN * path;
		roughness = lerp(roughness, roughness * 0.82f, path);
		// 道のすぐ脇（踏まれない所）に、飾りを寄せる
		const float pathSide = (1.0f - smoothstep(0.0f, 0.6f, abs(axisDistance - FLOOR_PATH_HALF_WIDTH * 1.6f))) * smoothstep(PLAZA_INLAY_RADIUS, PLAZA_INLAY_RADIUS + 1.5f, fromCenter);
		const float decor = saturate(max(outer, pathSide * 0.6f));

		// ---- 割れて沈んだ石：暗く、傾き、ひびが走る。道の上と真ん中には置かない ----
		const float broken = step(stoneRoll, FLOOR_BROKEN_CHANCE * 2.5f * decor) * (1.0f - path);
		const float2 tiltDirection = Hash22(stoneKey + 3.3f) - 0.5f;
		normal = normalize(normal + float3(tiltDirection.x, 0.0f, tiltDirection.y) * FLOOR_BROKEN_TILT * broken);
		// ひびは「値がちょうど 0.5 の所」を線にするので、縮小版を使わずに読み、遠くでは線の幅を広げて薄くする（ShadeRock の割れ目と同じ）
		const float crackNoise = NoiseVolumeFbmLevel0(float3(p.x, 5.1f + stoneRoll * 3.0f, p.y) * 1.4f, 3);
		const float crackWidth = 0.022f + fwidth(crackNoise) * 1.5f;
		const float crack = (1.0f - smoothstep(0.0f, crackWidth, abs(crackNoise - 0.5f))) * saturate(0.022f / crackWidth) * broken * (1.0f - joint);
		albedo *= lerp(1.0f, 0.86f, broken) * (1.0f - crack * 0.55f);
		occlusion *= 1.0f - crack * 0.4f;

		// ---- 月の紋章：石に彫った溝と、月明かりの銀青の石のはめ込み ----
		// 紋章の外では計算しない（atan2 などが重いので）。分岐の中では fwidth が使えないので、1 ピクセルの大きさは先に出しておく
		const float footprint = length(fwidth(p));
		float groove = 0.0f;
		float emblemInlay = 0.0f;
		[branch] if (fromCenter < FLOOR_EMBLEM_RADIUS * 0.96f)
		{
			FloorMoonEmblem(p, footprint, groove, emblemInlay);
		}
		albedo = lerp(albedo, albedo * float3(1.00f, 1.14f, 1.50f) * 1.28f, emblemInlay * 0.85f);
		roughness = lerp(roughness, roughness * 0.70f, emblemInlay);
		albedo *= 1.0f - groove * lerp(FLOOR_GROOVE_DARKEN, FLOOR_PLAY_GROOVE_DARKEN, playZone);
		occlusion *= 1.0f - groove * lerp(0.25f, FLOOR_PLAY_GROOVE_OCCLUSION, playZone);
		const float grooveDepth = FLOOR_GROOVE_DEPTH * lerp(1.0f, FLOOR_PLAY_GROOVE_DEPTH_SCALE, playZone);

		// 溝とひびの深さで、面の向きをへこませる
		normal = FloorPerturbByHeight(input, normal, -(groove * grooveDepth + crack * 0.006f));

		// ---- 目地の草と、散った落ち葉・花びら（ふち・道の脇だけ） ----
		const float tuftNoise = dot(floorNoise.ba, float2(0.5f, 0.5f));
		const float tuft = joint * decor * smoothstep(0.45f, 0.65f, tuftNoise);
		albedo = lerp(albedo, float3(0.075f, 0.140f, 0.060f) * (0.7f + tuftNoise * 0.6f), tuft * 0.8f);
		roughness = lerp(roughness, 0.95f, tuft);
		float2 litter = float2(0.0f, 0.0f);
		[branch] if (decor > 0.01f)
		{
			litter = FloorLitter(p, decor * 0.28f, footprint);
		}
		albedo = lerp(albedo, float3(0.26f, 0.17f, 0.075f), litter.x * 0.85f);
		albedo = lerp(albedo, float3(0.50f, 0.47f, 0.42f), litter.y * 0.75f);
		roughness = lerp(roughness, 0.80f, litter.x + litter.y);
		occlusion = lerp(occlusion, 1.0f, litter.x + litter.y);
	}

	// 雨上がり。地面のゆるやかなくぼみに水が残っている。
	// まず石がぬれて暗く・なめらかになり（damp）、いちばん低い所は水たまりになって鏡のように映り込む（puddle）
	// （前は 2D の Fbm を 4 段計算していた。焼いた 3D ノイズの読み出しに替えた。値の狭い範囲を取り出す形なので、縮小版を使わずに読む）
	const float low = NoiseVolumeFbmLevel0(float3(p.x * 0.17f + 11.0f, 7.7f, p.y * 0.17f + 11.0f), 4);
	// （ぬれた所を 0.80 倍・水たまりを 0.70 倍に暗くしていたが、こけと重なって床に大きな暗いかたまりができ、黒猫が沈んで見えた。
	//   ぬれる範囲を狭め、暗さも弱くした。なめらかさ（映り込み）は残す）
	// 円い広場では、水たまりとぬれた所を、ふちの近くだけに出す。真ん中の 6 割に水たまりがあると、つるつるの面が暗い夜空を映して、
	// 上から見ると「誰かの黒い影」に見え、その上に来た黒猫が消えた（fusion.png の左）。ふつうの四角い床（控室）は今のまま
	const float wetArea = (plazaRadius > 0.5f) ? smoothstep(ARENA_RADIUS * 0.6f, ARENA_RADIUS * 0.8f, fromCenter) : 1.0f;
	const float lowEdge = fwidth(low);
	const float damp = smoothstep(0.56f - lowEdge, 0.66f + lowEdge, low) * lerp(0.35f, 1.0f, wetArea);
	const float puddle = smoothstep(0.655f - lowEdge, 0.680f + lowEdge, low - (a.a - 0.5f) * 0.10f) * wetArea;
	albedo *= lerp(1.0f, 0.90f, damp);
	// （ぬれた石のなめらかさ。0.45 倍まで下げると、月の光がそのまま跳ね返って、床に白い楕円ができた）
	roughness = lerp(roughness, roughness * 0.72f, damp);

	// 水面は平らなので、凹凸の向きを消して元の面の向きに戻す
	roughness = lerp(roughness, 0.025f, puddle);
	albedo *= lerp(1.0f, 0.85f, puddle);
	normal = normalize(lerp(normal, normalize(input.normal), puddle));
	occlusion = lerp(occlusion, 1.0f, puddle);

	// ---- ここから下は、戦いの舞台（円い広場）のときだけ（円の外は、関数の始めで切り落としてある） ----
	if (plazaRadius > 0.5f)
	{
		// 遊ぶ場所の真ん中を明るく、手すりへ向かって少し落とす（真ん中も端も同じ明るさで、目の集まる所が無かった）
		// （0.70 倍・半径の 0.45 からでは、撮った絵で分からなかったので、0.55 倍・0.30 からにした）
		// 光だまりの中心は、月のある側へ少しずらす。月に近い側の床が明るく、反対側（影の側）が暗くなり、月がどちらから差しているかが床の明暗で読める
		// （真ん中から外へ落とす傾きが、絵で分からなかった。真ん中をいちばん明るく、外へ向かって なめらかに落とす形にした。
		//   0.55 倍・0.30 から だった所を、真ん中 1.22 倍 → ふち 0.58 倍に）
		const float poolDistance = length(p - normalize(g_sunDirection.xz + 1e-4f) * FLOOR_MOON_POOL_SHIFT);
		const float poolFalloff = smoothstep(0.0f, ARENA_RADIUS * 1.1f, poolDistance);
		albedo *= lerp(FLOOR_POOL_CENTER_BRIGHTNESS, FLOOR_POOL_RIM_BRIGHTNESS, poolFalloff);

		// 真ん中の、月の紋章の下に、少し青い丸い石の盤。そのふちに、明るい石の輪。
		// （前は 0.46, 0.52, 0.84 倍の濃い紺で、広場の真ん中に大きな暗い円ができ、そこに入った黒猫が見えにくかった）
		// （0.74, 0.78, 0.94 倍でも、遊ぶ場所の真ん中が画面でいちばん暗くなっていた。色みだけを残し、暗さは弱めた）
		// （7 回目の講評：盤のふちのくっきりした境目と、そのすぐ外の明るい石の輪（1.55, 1.42, 1.10 倍 = 暖色）が、
		//   月の光の下で「金色の円の線」に見え、「金 = リング・得点」とぶつかった。盤の色みは、ふちで ぼかして溶かし、明るい石の輪は外した）
		const float inlay = 1.0f - smoothstep(PLAZA_INLAY_RADIUS - FLOOR_INLAY_EDGE_BLEND, PLAZA_INLAY_RADIUS + FLOOR_INLAY_EDGE_BLEND * 0.3f, fromCenter);
		albedo = lerp(albedo, albedo * float3(0.88f, 0.92f, 1.04f), inlay);
		roughness = lerp(roughness, roughness * 0.85f, inlay);

		// 手すりの足元から外は、少し明るい縁石の輪
		const float curb = smoothstep(ARENA_RADIUS - 0.42f, ARENA_RADIUS - 0.36f, fromCenter);
		albedo = lerp(albedo, albedo * float3(1.28f, 1.24f, 1.16f), curb * 0.6f);

		// 手すりの足元の暗さ：手すりのすぐ内側は、手すりにさえぎられて空の光が届きにくい。
		// 床と手すりが、別々に置いた物でなく、つながって見えるように、内側の縁に暗い帯を足す。門の開いた所（東西南北）には足さない
		const float gateOpening = 1.0f - smoothstep(FLOOR_GATE_HALF_WIDTH - 0.15f, FLOOR_GATE_HALF_WIDTH + 0.15f, min(abs(p.x), abs(p.y)));
		const float railContact = smoothstep(ARENA_RADIUS - FLOOR_RAIL_CONTACT_WIDTH, ARENA_RADIUS - 0.05f, fromCenter)
			* (1.0f - smoothstep(ARENA_RADIUS + 0.05f, ARENA_RADIUS + 0.35f, fromCenter)) * (1.0f - gateOpening);
		albedo *= 1.0f - railContact * railContact * FLOOR_RAIL_CONTACT_DARKEN;
		occlusion *= 1.0f - railContact * 0.35f;

		// こけ：ふちに近いほど、石のすき間（高さの低い所）から緑が広がる。真ん中の盤には生やさない
		// （前は 2D の Fbm を 4 段計算していた。焼いた 3D ノイズの読み出しに替えた）
		const float mossNoise = NoiseVolumeFbmLevel0(float3(p.x * 0.33f + 70.0f, 12.3f, p.y * 0.33f + 70.0f), 4);
		// （こけが広場の中ほどまで大きく広がり、暗い緑のかたまりになって黒猫が沈んでいた。生える所を、ふちの近くへ寄せ、
		//   色を明るく・かぶせ方を薄くした（0.85 → 0.55）。石の目地から生えている程度に見せる）
		const float towardRim = smoothstep(ARENA_RADIUS * 0.68f, ARENA_RADIUS + 0.6f, fromCenter);
		const float mossEdge = fwidth(mossNoise);
		const float moss = smoothstep(0.70f - towardRim * 0.30f - mossEdge, 0.78f - towardRim * 0.28f + mossEdge, mossNoise + (0.5f - a.a) * 0.22f) * (1.0f - inlay);
		albedo = lerp(albedo, float3(0.080f, 0.160f, 0.095f) * (0.6f + a.a * 0.8f), moss * 0.55f);
		roughness = lerp(roughness, 0.95f, moss);
	}
}

// 中庭の外の地面：土と、まばらな草。
// 画面の広い範囲に映るのに、目が行く場所ではない。ノイズの計算は必要なぶんだけに絞ってある
// 地面の模様を読む、3D のノイズの高さ（どこでもよい。岩や霧と同じ模様の切り口にならないよう、ずらしておく）
static const float GROUND_NOISE_SLICE = 3.7f;

void ShadeGround(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness)
{
	const float2 p = input.worldPosition.xz;
	// 焼いた 3D のノイズを、水平な 1 枚の面で切って読む（2D の Fbm を 7 段ぶん計算する代わりに、2 回の読み出し）。
	// 縮小版も使うので、遠くの地面の細かいむらがちらつかない
	// 土と草の境目は「値の狭い範囲を取り出す」形なので、縮小版を使わずに読み、遠くでは境目の幅を広げる（縮小版は平均の 0.5 に寄り、境目が面ぜんたいに広がるため）
	const float patches = NoiseVolumeFbmLevel0(float3(p.x, GROUND_NOISE_SLICE, p.y) * 0.13f + 3.0f, 3);
	const float detail = NoiseVolumeFbm(float3(p.x, GROUND_NOISE_SLICE, p.y) * 2.1f, 4);
	const float3 dirt = float3(0.17f, 0.125f, 0.085f);
	const float3 grass = float3(0.085f, 0.125f, 0.040f);
	const float grassMix = patches + (detail - 0.5f) * 0.35f;
	const float grassEdge = fwidth(grassMix);
	albedo = lerp(dirt, grass, smoothstep(0.42f - grassEdge, 0.58f + grassEdge, grassMix)) * (0.65f + detail * 0.7f) * g_baseColor.rgb;
	roughness = 0.93f;

	// でこぼこの向きは、となりのピクセルとの差（GPU がただで出してくれる）から作る。
	// 前は「少しずらした場所でノイズをもう2回計算」していたが、それをやめて計算を半分以下にした
	const float3 positionDx = ddx(input.worldPosition);
	const float3 positionDy = ddy(input.worldPosition);
	const float3 surfaceNormal = normalize(input.normal);
	const float3 tangentX = cross(positionDy, surfaceNormal);
	const float3 tangentY = cross(surfaceNormal, positionDx);
	const float area = dot(positionDx, tangentX);
	const float3 slope = sign(area) * (ddx(detail) * tangentX + ddy(detail) * tangentY);
	normal = normalize(abs(area) * surfaceNormal - slope * 0.20f);
}

void ShadeStoneWall(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float occlusion)
{
	// 面の向きに応じて、3方向から貼った模様を混ぜる（どの向きの面でも模様が引き伸ばされない）
	const float3 n = normalize(input.normal);
	float3 weight = pow(abs(n), 6.0f);
	weight /= (weight.x + weight.y + weight.z);

	const float3 p = input.worldPosition * g_materialParams.w;
	const float2 uvX = p.zy * float2(1.0f, -1.0f);
	const float2 uvY = p.xz;
	const float2 uvZ = p.xy * float2(1.0f, -1.0f);

	const float4 a = g_wallTextureA.Sample(g_linearWrap, uvX) * weight.x
		+ g_floorTextureA.Sample(g_linearWrap, uvY) * weight.y
		+ g_wallTextureA.Sample(g_linearWrap, uvZ) * weight.z;
	const float4 bX = g_wallTextureB.Sample(g_linearWrap, uvX);
	const float4 bY = g_floorTextureB.Sample(g_linearWrap, uvY);
	const float4 bZ = g_wallTextureB.Sample(g_linearWrap, uvZ);
	const float4 b = bX * weight.x + bY * weight.y + bZ * weight.z;

	// 頂点の色には、モデルを作るときに焼いた「くぼみの暗さ」と色むらが入っている
	albedo = a.rgb * g_baseColor.rgb * input.color.rgb;
	roughness = b.b;
	occlusion = b.a;

	const float3 bumpX = ApplyPlanarNormal(n, bX.rg * 2.0f - 1.0f, float3(0, 0, 1), float3(0, -1, 0), 1.0f);
	const float3 bumpY = ApplyPlanarNormal(n, bY.rg * 2.0f - 1.0f, float3(1, 0, 0), float3(0, 0, 1), 1.0f);
	const float3 bumpZ = ApplyPlanarNormal(n, bZ.rg * 2.0f - 1.0f, float3(1, 0, 0), float3(0, -1, 0), 1.0f);
	normal = normalize(bumpX * weight.x + bumpY * weight.y + bumpZ * weight.z);

	// 地面に近い所ほど、湿って苔むして暗い
	const float damp = saturate(1.0f - input.worldPosition.y * 0.9f) * NoiseVolumeFbm(input.worldPosition * 1.7f, 3);
	albedo = lerp(albedo, albedo * float3(0.45f, 0.62f, 0.32f), saturate(damp * 1.6f - 0.25f));
	roughness = lerp(roughness, 0.95f, saturate(damp));
}

// 高さ（m）の模様から、面の向きを傾ける。となりのピクセルとの差（ddx・ddy：GPU がただで出してくれる）を使うので、
// 「少しずらした場所でもう一度計算」がいらない。height が急に変わる所ほど、面が大きく傾く
float3 PerturbNormalByHeight(VSOutput input, float3 surfaceNormal, float height)
{
	const float3 positionDx = ddx(input.worldPosition);
	const float3 positionDy = ddy(input.worldPosition);
	const float3 tangentX = cross(positionDy, surfaceNormal);
	const float3 tangentY = cross(surfaceNormal, positionDx);
	const float area = dot(positionDx, tangentX);
	const float3 slope = sign(area) * (ddx(height) * tangentX + ddy(height) * tangentY);
	return normalize(abs(area) * surfaceNormal - slope);
}

// 頂点の色が「草の緑」かどうか（0～1）。緑が赤・青より目立って強い所を草とみなす
float GrassAmount(float3 vertexColor)
{
	static const float GRASS_SHARPNESS = 9.0f;
	return saturate((vertexColor.g - max(vertexColor.r, vertexColor.b)) * GRASS_SHARPNESS);
}

// 崖・浮き島の岩（舞台のまわり）。頂点の色に、岩の色・草の色が入っている。
// 頂点の色を土台に、地層のすじ・割れ目・細かい凹凸を足し、上を向いた面には、こけと草を生やす
void ShadeRock(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float occlusion)
{
	// 地層の厚さ（m）。すじは水平に走るが、ゆるく波打たせて、定規で引いた線に見えないようにする
	static const float STRATA_THICKNESS = 0.45f;
	static const float STRATA_WARP = 0.55f;
	// 1枚の層の中で、上のふちが張り出す高さ（m）。これで、層の段差に影ができる
	static const float STRATA_STEP_HEIGHT = 0.045f;
	static const float CRACK_DEPTH = 0.05f;
	static const float GRAIN_HEIGHT = 0.018f;
	// 割れ目の線の太さ（ノイズの値の幅）
	static const float CRACK_WIDTH = 0.030f;

	const float3 p = input.worldPosition;
	const float3 surfaceNormal = normalize(input.normal);
	// ノイズは、どれも焼いた 3D のノイズの読み出し（前は 1 ピクセルで ValueNoise3 を約 12 回計算していた）

	// 地層：高さ方向にくり返す「のこぎりの歯」の形。歯の付け根が、層と層のすき間（暗いすじ）になる
	const float warp = NoiseVolumeFbm(p * 0.30f, 2);
	const float layerCoord = (p.y + (warp - 0.5f) * STRATA_WARP * 2.0f) / STRATA_THICKNESS;
	const float layer = frac(layerCoord);
	const float layerId = floor(layerCoord);
	const float seam = 1.0f - smoothstep(0.0f, 0.10f, layer);

	// 割れ目：縦に長いひび。ノイズの値がちょうど真ん中（0.5）になる細い線を使う
	// 「値がちょうど 0.5 の所」を線にするので、縮小版を使わずに読む（縮小版は平均の 0.5 に寄り、遠くの崖の全面が割れ目になる）。
	// 代わりに、1 ピクセルでの値の変化（fwidth）ぶん線を太くし、そのぶん薄くして、遠くでちらつかないようにする
	const float crackNoise = NoiseVolumeFbmLevel0(p * float3(0.75f, 0.28f, 0.75f) + 17.0f, 3);
	const float crackWidth = CRACK_WIDTH + fwidth(crackNoise) * 1.5f;
	const float crack = (1.0f - smoothstep(0.0f, crackWidth, abs(crackNoise - 0.5f))) * saturate(CRACK_WIDTH / crackWidth);

	// 細かいざらざら（近くで見たときの岩肌）
	const float grain = NoiseVolumeFbm(p * 5.0f, 2);

	const float height = layer * STRATA_STEP_HEIGHT - seam * 0.02f - crack * CRACK_DEPTH + grain * GRAIN_HEIGHT;
	const float3 rockNormal = PerturbNormalByHeight(input, surfaceNormal, height);

	// 色：層ごとに少しずつ明るさ・色味が違う。すき間と割れ目は暗い
	const float layerTone = Hash21(float2(layerId, 5.3f));
	float3 rockColor = albedo * lerp(0.78f, 1.14f, layerTone) * lerp(float3(1.0f, 1.0f, 1.0f), float3(1.06f, 1.0f, 0.92f), layerTone);
	rockColor *= 0.82f + grain * 0.36f;
	rockColor *= 1.0f - seam * 0.35f - crack * 0.55f;
	float rockRoughness = 0.86f + grain * 0.10f;
	const float rockOcclusion = 1.0f - seam * 0.30f - crack * 0.45f;

	// こけ：上を向いた岩の面と、割れ目のまわりに、まだらに生える
	const float upFacing = smoothstep(0.45f, 0.85f, rockNormal.y);
	// こけ・土の「まだら」も値の範囲を取り出す形なので、縮小版を使わずに読み、遠くでは境目の幅を広げる
	const float mossNoise = NoiseVolumeFbmLevel0(p * 0.9f + 40.0f, 2);
	const float mossEdge = fwidth(mossNoise);
	const float moss = saturate(smoothstep(0.42f - mossEdge, 0.62f + mossEdge, mossNoise) * upFacing + crack * smoothstep(0.5f - mossEdge, 0.7f + mossEdge, mossNoise) * 0.6f);
	const float3 mossColor = float3(0.050f, 0.095f, 0.045f) * (0.75f + grain * 0.5f);
	rockColor = lerp(rockColor, mossColor, moss * 0.85f);
	rockRoughness = lerp(rockRoughness, 0.95f, moss);

	// 草（頂点の色が緑の所）：細かい草の葉の明暗。ところどころ土がのぞく
	const float grass = GrassAmount(input.color.rgb);
	const float blades = NoiseVolumeValue(p * float3(14.0f, 3.0f, 14.0f));
	const float dirtNoise = NoiseVolumeFbmLevel0(p * 0.6f + 9.0f, 2);
	const float dirtEdge = fwidth(dirtNoise);
	const float dirt = smoothstep(0.62f - dirtEdge, 0.74f + dirtEdge, dirtNoise);
	float3 grassColor = albedo * lerp(0.62f, 1.22f, blades);
	grassColor = lerp(grassColor, float3(0.10f, 0.075f, 0.055f) * (0.8f + blades * 0.4f), dirt * 0.55f);
	const float3 grassNormal = PerturbNormalByHeight(input, surfaceNormal, blades * 0.012f);

	albedo = lerp(rockColor, grassColor, grass);
	normal = normalize(lerp(rockNormal, grassNormal, grass));
	roughness = lerp(rockRoughness, 0.94f, grass);
	occlusion = lerp(rockOcclusion, 0.75f + blades * 0.25f, grass);
}

// 積んだ石の建物（塔・アーチ・橋・石段・手すり・城）。頂点の色に、石の色が入っている。
// 焼き込んだ壁の模様（石の継ぎ目・欠け）を3方向から貼り、色は頂点の色を土台にする。雨だれの風化と、下のほうのこけを足す
void ShadeMasonry(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float occlusion)
{
	// 壁の模様1枚が何 m ぶんか（1枚に石が 4段 × 2個）。1 m だと石が小さすぎて、塔が細かいタイル張りに見えた
	static const float BLOCK_TILE_SIZE = 1.35f;
	// 焼き込んだ壁の模様の、平均の明るさ。これで割って、頂点の色の明るさを保つ
	static const float WALL_TEXTURE_AVERAGE = 0.36f;

	const float3 surfaceNormal = normalize(input.normal);
	float3 weight = pow(abs(surfaceNormal), 6.0f);
	weight /= (weight.x + weight.y + weight.z);

	const float3 p = input.worldPosition * (g_materialParams.w / BLOCK_TILE_SIZE);
	const float2 uvX = p.zy * float2(1.0f, -1.0f);
	const float2 uvY = p.xz;
	const float2 uvZ = p.xy * float2(1.0f, -1.0f);

	const float4 aX = g_wallTextureA.Sample(g_linearWrap, uvX);
	const float4 aY = g_wallTextureA.Sample(g_linearWrap, uvY);
	const float4 aZ = g_wallTextureA.Sample(g_linearWrap, uvZ);
	const float4 bX = g_wallTextureB.Sample(g_linearWrap, uvX);
	const float4 bY = g_wallTextureB.Sample(g_linearWrap, uvY);
	const float4 bZ = g_wallTextureB.Sample(g_linearWrap, uvZ);
	const float4 a = aX * weight.x + aY * weight.y + aZ * weight.z;
	const float4 b = bX * weight.x + bY * weight.y + bZ * weight.z;

	// 模様の色は「明るさの変化」としてだけ使い、色味は頂点の色（建物ごとに決めた石の色）を残す
	const float textureLuminance = dot(a.rgb, float3(0.30f, 0.55f, 0.15f));
	const float3 textureTint = lerp(float3(1.0f, 1.0f, 1.0f), a.rgb / max(textureLuminance, 0.01f), 0.35f);
	float3 stoneColor = albedo * (textureLuminance / WALL_TEXTURE_AVERAGE) * textureTint;

	const float3 bumpX = ApplyPlanarNormal(surfaceNormal, bX.rg * 2.0f - 1.0f, float3(0, 0, 1), float3(0, -1, 0), 1.0f);
	const float3 bumpY = ApplyPlanarNormal(surfaceNormal, bY.rg * 2.0f - 1.0f, float3(1, 0, 0), float3(0, 0, 1), 1.0f);
	const float3 bumpZ = ApplyPlanarNormal(surfaceNormal, bZ.rg * 2.0f - 1.0f, float3(1, 0, 0), float3(0, -1, 0), 1.0f);
	normal = normalize(bumpX * weight.x + bumpY * weight.y + bumpZ * weight.z);

	// 風化：縦に流れた雨だれの黒ずみと、石の表面の細かいざらざら
	const float3 w = input.worldPosition;
	// 雨だれ・こけは値の範囲を取り出す形なので、縮小版を使わずに読み、遠くでは境目の幅を広げる
	const float streakNoise = NoiseVolumeFbmLevel0(w * float3(3.5f, 0.35f, 3.5f) + 3.0f, 3);
	const float streakEdge = fwidth(streakNoise);
	const float streak = smoothstep(0.50f - streakEdge, 0.85f + streakEdge, streakNoise);
	const float grime = NoiseVolumeFbm(w * 1.3f + 21.0f, 2);
	stoneColor *= 1.0f - streak * 0.30f;
	stoneColor *= lerp(0.80f, 1.10f, grime);

	// こけ：建物の下のほう（モデルの足元）と、上を向いた出っぱりに。継ぎ目（高さの低い所）から先に生える
	const float lowness = saturate(1.0f - input.localPosition.y * 0.55f);
	const float upFacing = smoothstep(0.55f, 0.90f, surfaceNormal.y);
	const float mossNoise = NoiseVolumeFbmLevel0(w * 1.1f + 60.0f, 2);
	const float mossGrowth = saturate(lowness * 0.85f + upFacing * 0.55f) + (0.5f - a.a) * 0.6f;
	const float mossAmount = mossNoise * 0.6f + mossGrowth * 0.55f;
	const float mossEdge = fwidth(mossAmount);
	const float moss = smoothstep(0.62f - mossEdge, 0.86f + mossEdge, mossAmount);
	stoneColor = lerp(stoneColor, float3(0.045f, 0.090f, 0.045f) * (0.7f + grime * 0.6f), moss * 0.8f);

	albedo = stoneColor;
	roughness = lerp(b.b, 0.96f, moss);
	occlusion = b.a * (1.0f - streak * 0.10f);
}

// 松・草・花の葉。頂点の色に、葉の色が入っている。
// のっぺりした円すいに見えないよう、針葉の房の細かい明暗と凹凸、枝の段ごとの陰を足す
void ShadeFoliage(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float occlusion)
{
	// 枝の段の間隔（モデルの中の長さ）。段の下側ほど、上の枝の陰で暗い
	static const float BRANCH_LAYER_SPACING = 0.22f;
	// 針葉の房の大きさ。数字が大きいほど細かい
	static const float3 TUFT_FREQUENCY = float3(16.0f, 9.0f, 16.0f);
	static const float3 NEEDLE_FREQUENCY = float3(70.0f, 22.0f, 70.0f);

	const float3 q = input.localPosition;
	const float3 surfaceNormal = normalize(input.normal);

	// 房：枝の先にかたまった葉。房の中ほどが盛り上がり、すき間は暗い
	// 房は、枝の段の波打ち・若葉の先（値の範囲を取り出す形）にも使うので、縮小版を使わずに読む。
	// 縮小版で読むと、遠くの松は房が平均にならされて、段の縞だけが規則正しく並んで見えた
	const float tuft = NoiseVolumeFbmLevel0(q * TUFT_FREQUENCY, 3);
	// 針葉：さらに細かい、すじ状の明暗
	const float needle = NoiseVolumeValue(q * NEEDLE_FREQUENCY);

	// 枝の段：段ごとに、上が明るく（月に照らされる枝先）、下が暗い（上の枝の陰）。段の位置は少し波打たせる
	const float layer = frac(q.y / BRANCH_LAYER_SPACING + tuft * 0.6f);
	const float underside = 1.0f - smoothstep(0.0f, 0.55f, layer);

	const float height = (tuft * 0.05f + needle * 0.012f) - underside * 0.03f;
	normal = PerturbNormalByHeight(input, surfaceNormal, height);

	// 色：房の明暗・針葉の明暗・段の陰。房の先（明るい所）は、少し黄みのある若葉の色にする
	float3 leafColor = albedo * lerp(0.55f, 1.25f, tuft) * lerp(0.80f, 1.12f, needle);
	leafColor *= 1.0f - underside * 0.40f;
	const float tipEdge = fwidth(tuft);
	const float tip = smoothstep(0.62f - tipEdge, 0.80f + tipEdge, tuft);
	leafColor = lerp(leafColor, leafColor * float3(1.20f, 1.25f, 0.90f), tip * 0.5f);

	albedo = leafColor;
	roughness = 0.82f + needle * 0.12f;
	occlusion = (0.62f + tuft * 0.38f) * (1.0f - underside * 0.25f);
}

// ボス（おおネズミ王）の毛。模型は「1 = 1m」の大きさのまま置くので、小さく縮めて置く猫とは毛すじの細かさの単位が違う。だから別の式にする。
// 頂点の色の a に「毛の量」（1 = 毛、0 = 肌・歯・つめ）が入っている。肌の所には毛すじを付けない
void ShadeBossFur(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float occlusion, inout float3 emissive)
{
	// 毛のかたまり（房）と毛すじの細かさ（1m あたりの数）。猫と同じ「やわらかい毛のかたまり」に見せるため、
	// 房は丸に近く（縦横の差を小さく）、毛すじは細かく短くする。差を大きくすると、引き伸ばした筆のあとの縞に見えた
	// （7 回目の講評：房 7.5 / 4.0・毛すじ 95 / 30 では、細かいまだらが「カビたぬいぐるみ・汚れ」に見えた。
	//   房の大きさを約 3.5 倍（2.2 / 1.2）にし、毛すじの深さと明暗を半分にした。房の明暗は 3 段に分けて、絵本ふうの塗りにする）
	static const float CLUMP_ACROSS = 2.2f;
	static const float CLUMP_ALONG = 1.2f;
	static const float STRAND_ACROSS = 95.0f;
	static const float STRAND_ALONG = 30.0f;
	// 房のすき間の深さと、毛すじの深さ（m）。面の向きを傾けて、光の当たり方に凹凸を出す。
	// （0.012 / 0.002 まで浅くすると、陰が無くなって粘土に見えた。縞に見えた原因は深さではなく、すじの細長さと明暗の幅だった）
	// （房を大きくすると傾きがゆるくなるので、房の深さは 0.035 → 0.05 に。毛すじは 0.006 → 0.003）
	static const float CLUMP_DEPTH = 0.05f;
	static const float STRAND_DEPTH = 0.003f;
	// 肌・布・毛皮のつやの上限（ざらつきの下限）。ピンクの手足がつるつる光らないように
	static const float MATTE_ROUGHNESS = 0.78f;
	// 夜の舞台で黒いかたまりにならないための、絵本ふうの補助の光（カメラ側の斜め上から当たる）。色に掛ける明るさ
	// （強すぎると、房の陰を消して、つるっとした粘土に見えた）
	static const float3 FILL_COLOR = float3(0.29f, 0.26f, 0.31f);
	// 毛のふちの明るさ。面がカメラに対して横を向いている所ほど、体の色で明るくする（猫のぬいぐるみのような、ふちのふわっとした光）
	static const float FUR_EDGE_POWER = 3.0f;
	static const float FUR_EDGE_BRIGHTNESS = 0.6f;
	static const float FILL_UP_BIAS = 0.9f;

	const float3 p = input.localPosition;
	const float furAmount = input.color.a;

	// 模型の座標での面の向き（となりのピクセルとの差から出す）。横（±X）を向いた面だけ、すじを縦に流す式へ切り替える。
	// （前後・上を向いた面は、X を細かくするだけで「縦に垂れる」「前から後ろへ流れる」すじになる）
	const float3 localFace = normalize(cross(ddx(p), ddy(p)) + 1e-7f);
	const float side = smoothstep(0.45f, 0.80f, abs(localFace.x));
	const float clump = lerp(Fbm3(p * float3(CLUMP_ACROSS, CLUMP_ALONG, CLUMP_ALONG), 2),
		Fbm3(p * float3(CLUMP_ALONG, CLUMP_ALONG, CLUMP_ACROSS) + 13.0f, 2), side);
	const float strand = lerp(Fbm3(p * float3(STRAND_ACROSS, STRAND_ALONG, STRAND_ALONG) + 5.0f, 2),
		Fbm3(p * float3(STRAND_ALONG, STRAND_ALONG, STRAND_ACROSS) + 29.0f, 2), side);

	// 房の盛り上がり（0 = すき間、1 = 房の上）
	// （境目を急にすると、房のふちが筋になって、ひび割れた木の皮のように見えた）
	const float tuft = smoothstep(0.15f, 0.75f, clump);
	const float height = (tuft * CLUMP_DEPTH + strand * STRAND_DEPTH) * furAmount;
	const float3 surfaceNormal = normal;
	normal = PerturbNormalByHeight(input, normal, height);

	// すき間は暗く、房の上と毛先は少し明るく
	// （明暗の幅は狭く。広いと、汚れた半分写実の毛に見えて、猫のぬいぐるみの質感とそろわなかった）
	// （房の暗さを強くすると、ひょうのような斑点に見えた）
	// 房の明るさは、なめらかな境目の 3 段（すき間・中・房の上）に分ける。毛すじの明暗は半分（0.93 ～ 1.05 → 0.97 ～ 1.03）
	const float clumpEdge = fwidth(clump) + 0.03f;
	const float tuftBand = 0.5f * (smoothstep(0.38f - clumpEdge, 0.38f + clumpEdge, clump) + smoothstep(0.62f - clumpEdge, 0.62f + clumpEdge, clump));
	const float furShade = lerp(0.92f, 1.04f, tuftBand) * lerp(0.97f, 1.03f, strand);
	albedo *= lerp(1.0f, furShade, furAmount);
	occlusion *= lerp(1.0f, lerp(0.95f, 1.0f, tuftBand), furAmount);
	// 肌・布（毛のない所）もつやを消す。つるつるにすると、マントは風船のように、手足はゴムのように光ってしまう
	roughness = lerp(max(roughness, MATTE_ROUGHNESS), lerp(0.82f, 0.95f, strand), furAmount);

	const float3 viewDirection = normalize(g_cameraPos.xyz - input.worldPosition);
	const float3 fillDirection = normalize(viewDirection + float3(0.0f, FILL_UP_BIAS, 0.0f));
	const float wrap = saturate(dot(normal, fillDirection) * 0.5f + 0.5f);
	emissive += albedo * FILL_COLOR * (wrap * wrap) * occlusion;

	// ふちの明るさは、凹凸を付ける前の面の向きで決める（凹凸の向きで決めると、房のふちごとに光る筋が出た）
	const float nDotV = saturate(dot(surfaceNormal, viewDirection));
	emissive += albedo * pow(1.0f - nDotV, FUR_EDGE_POWER) * FUR_EDGE_BRIGHTNESS * lerp(0.4f, 1.0f, furAmount);
}

// ---------- 敵（スライムの一族） ----------
// 敵は、ゼリーの体・顔・石の部品・水晶を、同じ行列で重ねて描く（ぷるぷる揺れる動きは、どれも AnimatePosition で同じにかかる）。
// どの部品かは g_materialParams.w（材質の textureScale）で見分ける。GameView.h の SLIME_PART_～ と同じ値にすること
#define SLIME_PART_FACE 0
#define SLIME_PART_JELLY 1
#define SLIME_PART_STONE 2
#define SLIME_PART_CRYSTAL 3

// 体の中に浮かぶ泡の数
#define SLIME_BUBBLE_COUNT 4

// 視線（モデルの座標）が、点 center にいちばん近づくときの距離。視線より後ろの点なら、大きな値を返す
float RayDistanceToPoint(float3 origin, float3 direction, float3 center)
{
	const float along = dot(center - origin, direction);
	return (along > 0.0f) ? length(origin + direction * along - center) : 1000.0f;
}

// ゼリー：中が透けて見えるように、奥にある光る核と泡を、視線との距離から描く（本当の半透明は使わない）。
// g_emissive.rgb に、x = 核の高さ, y = 核の半径（どちらもモデルの座標）, z = 核の明るさ が入っている（0 なら核なし）
void ShadeSlimeJelly(VSOutput input, inout float3 albedo, float3 normal, inout float roughness, inout float3 emissive)
{
	const float time = g_cameraPos.w;
	const float3 viewDirection = normalize(g_cameraPos.xyz - input.worldPosition);
	const float facing = saturate(dot(normal, viewDirection));
	const float rim = pow(1.0f - facing, 2.5f);

	// 中のにごり。厚く見える真ん中ほど暗く、薄いふちほど明るい（光が抜けてくる）
	const float inner = Fbm3(input.localPosition * 3.0f + time * 0.3f, 3);
	albedo *= lerp(0.50f, 1.0f, inner) * lerp(1.15f, 0.80f, facing);
	roughness = 0.10f;
	emissive = g_baseColor.rgb * (rim * 0.6f + 0.08f);

	const float coreHeight = g_emissive.r;
	const float coreRadius = g_emissive.g;
	const float coreBrightness = g_emissive.b;
	if (coreRadius <= 0.0f)
	{
		return;
	}

	// 視線の向きを、モデルの座標に直す（世界の逆行列 = 逆転置行列の転置。行ベクトルなので左から掛ける）
	const float3 ray = normalize(mul(g_worldInverseTranspose, float4(-viewDirection, 0.0f)).xyz);
	const float3 origin = input.localPosition;
	const float3 coreCenter = float3(0.0f, coreHeight, 0.0f);

	// 核：芯は白っぽく、まわりはその敵の色でぼんやり光る。ゆっくり脈打つ
	const float pulse = 0.85f + 0.15f * sin(time * 2.6f + g_emissive.a);
	const float coreDistance = RayDistanceToPoint(origin, ray, coreCenter) / coreRadius;
	const float halo = saturate(1.0f - coreDistance * 0.5f);
	const float heart = 1.0f - smoothstep(0.35f, 0.80f, coreDistance);
	// 芯は、白ではなく、体の色を明るくした色にする（白いと、顔の真ん中に光が反射しているように見えて、表情が読めない）
	const float3 coreColor = lerp(g_baseColor.rgb, float3(1.0f, 1.0f, 0.9f), 0.18f);
	emissive += (g_baseColor.rgb * halo * halo + coreColor * heart * 0.55f) * coreBrightness * pulse;
	albedo *= 1.0f - heart * 0.5f;

	// 泡：核のまわりを、下から上へゆっくり昇る。輪のふちだけ光らせると、中の泡に見える
	[unroll]
	for (int i = 0; i < SLIME_BUBBLE_COUNT; i++)
	{
		const float rise = frac(time * 0.18f + i * 0.27f + g_emissive.a * 0.1f);
		const float angle = i * 2.4f + g_emissive.a;
		const float3 bubbleCenter = coreCenter + float3(cos(angle) * 1.3f, (rise - 0.4f) * 2.6f, sin(angle) * 1.3f) * coreRadius;
		const float bubbleRadius = coreRadius * (0.16f + 0.06f * (i % 2));
		const float distance = RayDistanceToPoint(origin, ray, bubbleCenter) / bubbleRadius;
		// 泡の中は少し明るく、ふちはもっと明るい
		const float inside = 1.0f - smoothstep(0.85f, 1.0f, distance);
		const float ringShape = smoothstep(0.45f, 0.90f, distance) * inside;
		const float fade = sin(rise * 3.14159f);
		emissive += lerp(g_baseColor.rgb, float3(1.0f, 1.0f, 1.0f), 0.4f) * (ringShape * 0.45f + inside * 0.12f) * fade;
	}
}

// 石の部品（よろい・角・つぼ）。色は頂点の色。細かいざらつきと凹凸を足す
// 夜の舞台で、月の当たらない側が真っ黒につぶれないよう、カメラ側から弱い光を足す（猫の毛と同じ考え方）
void ShadeSlimeStone(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float3 emissive)
{
	static const float3 STONE_FILL_COLOR = float3(0.30f, 0.27f, 0.32f);
	static const float STONE_FILL_UP_BIAS = 0.9f;

	const float grain = Fbm3(input.localPosition * 9.0f, 3);
	albedo *= lerp(0.72f, 1.18f, grain);
	normal = PerturbNormalByHeight(input, normal, grain * 0.012f);
	roughness = 0.82f;

	const float3 viewDirection = normalize(g_cameraPos.xyz - input.worldPosition);
	const float wrap = saturate(dot(normal, normalize(viewDirection + float3(0.0f, STONE_FILL_UP_BIAS, 0.0f))) * 0.5f + 0.5f);
	emissive = albedo * STONE_FILL_COLOR * (wrap * wrap);

	// 当たったときの光（PSGBuffer の最後で、全部の部品に足される）を、石の部品だけ弱める。
	// 石・甲羅まで明るく光ると、敵全体が淡いクリーム色になって、何の敵か分からなくなる（赤い敵が菓子パンに見えた）。
	// 後で足される光と同じ式の色を、ここで先に引いておく（足し算なので、最後は STONE_FLASH_KEEP の割合だけ残る）
	static const float STONE_FLASH_KEEP = 0.25f;
	const float3 stoneHue = albedo / max(max(albedo.r, max(albedo.g, albedo.b)), 0.05f);
	// 倒れた瞬間の白い光（KILL_FLASH_BASE を超えた値）は、石も含めて体ぜんたいを白くするので、弱めない
	if (g_baseColor.a <= KILL_FLASH_BASE)
	{
		emissive -= BodyFlashEmissive(g_baseColor.a, stoneHue) * (1.0f - STONE_FLASH_KEEP);
	}
}

// 光る水晶。平らな面ごとに明るさが変わり、ふちと先が強く光る。光の色は g_emissive.rgb（その敵の色）
void ShadeSlimeCrystal(VSOutput input, inout float3 albedo, float3 normal, inout float roughness, inout float3 emissive)
{
	const float3 viewDirection = normalize(g_cameraPos.xyz - input.worldPosition);
	const float rim = pow(1.0f - saturate(dot(normal, viewDirection)), 3.0f);
	const float facet = Hash21(floor(normal.xz * 4.0f + normal.y * 7.0f));
	const float shimmer = 0.85f + 0.15f * sin(g_cameraPos.w * 4.0f + facet * 6.28f);
	albedo *= 0.35f;
	roughness = 0.06f;
	emissive = g_emissive.rgb * input.color.rgb * (0.55f + facet * 0.5f + rim * 1.6f) * shimmer;
}

void ShadeSlime(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float3 emissive)
{
	const int part = (int)(g_materialParams.w + 0.5f);
	if (part == SLIME_PART_JELLY)
	{
		ShadeSlimeJelly(input, albedo, normal, roughness, emissive);
	}
	else if (part == SLIME_PART_STONE)
	{
		ShadeSlimeStone(input, albedo, normal, roughness, emissive);
	}
	else if (part == SLIME_PART_CRYSTAL)
	{
		ShadeSlimeCrystal(input, albedo, normal, roughness, emissive);
	}
	// 顔（SLIME_PART_FACE）は、頂点の色をそのまま使う（黒目・白目・光の点）
}

// 谷底の水面は、Water.hlsli が決める
#include "Water.hlsli"

GBufferOutput PSGBuffer(VSOutput input)
{
	float3 normal = normalize(input.normal);
	float3 albedo = g_baseColor.rgb * input.color.rgb;
	float roughness = g_materialParams.x;
	float metallic = g_materialParams.y;
	float occlusion = 1.0f;
	// 頂点の色を掛けておくと、1つのモデルの中で「光る所・光らない所」を塗り分けられる（目のひとみ・白い照り返しなど）
	float3 emissive = g_emissive.rgb * input.color.rgb;

	const int kind = (int)g_materialParams.z;
	if (kind == MATERIAL_STONE_FLOOR)
	{
		ShadeStoneFloor(input, albedo, normal, roughness, occlusion);
	}
	else if (kind == MATERIAL_STONE_WALL)
	{
		ShadeStoneWall(input, albedo, normal, roughness, occlusion);
	}
	else if (kind == MATERIAL_GROUND)
	{
		ShadeGround(input, albedo, normal, roughness);
	}
	else if (kind == MATERIAL_ROCK)
	{
		ShadeRock(input, albedo, normal, roughness, occlusion);
	}
	else if (kind == MATERIAL_MASONRY)
	{
		ShadeMasonry(input, albedo, normal, roughness, occlusion);
	}
	else if (kind == MATERIAL_FOLIAGE)
	{
		ShadeFoliage(input, albedo, normal, roughness, occlusion);
	}
	else if (kind == MATERIAL_WATER)
	{
		ShadeWater(input, albedo, normal, roughness, emissive);
	}
	else if (kind == MATERIAL_SLIME)
	{
		ShadeSlime(input, albedo, normal, roughness, emissive);
	}
	else if (kind == MATERIAL_FUR)
	{
		if (g_materialParams.w >= BOSS_FUR_STYLE_THRESHOLD)
		{
			// ボス（おおネズミ王）だけの毛。猫は下の、もとの式のまま
			ShadeBossFur(input, albedo, normal, roughness, occlusion, emissive);
		}
		else
		{
			// 毛の流れに沿った細かい明暗と凹凸
			// （7 回目の講評：白猫の影の側が、灰色～薄紫のまだらに沈んで汚れて見えた。暗い側の明暗の幅 0.72 ～ 1.12 を 0.84 ～ 1.10 に狭めた）
			const float strand = Fbm3(input.localPosition * float3(60.0f, 14.0f, 60.0f), 3);
			albedo *= lerp(CAT_FUR_STRAND_DARK, 1.10f, strand);
			roughness = lerp(roughness, 1.0f, strand * 0.4f);
			normal = normalize(normal + (strand - 0.5f) * 0.35f * float3(0.7f, 0.0f, 0.7f));

			// 毛の中で光が回り込む分（毛は、光が毛の間で散って、影の側まで少し明るく暖かくなる）。
			// 夜の環境光は青紫だけなので、白い毛の影の側が「汚れた灰色」になっていた。月と反対を向く所ほど、毛の色 × 暖かい色を足す。
			// 毛の色を掛けるので、黒猫（色が暗い）にはほとんど効かず、黒は黒のまま。影の地図の影の中でも、下限として少し残す
			const float awayFromMoon = saturate(0.5f - 0.5f * dot(normal, g_sunDirection.xyz));
			emissive += albedo * CAT_FUR_SCATTER_COLOR * lerp(CAT_FUR_SCATTER_FLOOR, 1.0f, awayFromMoon);
		}
	}

	// 輪郭の光：面をカメラから見て斜めの所ほど、材質が決めた色（g_objectFlags.yzw）で光らせる。
	// 月の逆光（Lighting.hlsl のリムライト）は、月のほうを向いたふちにしか強く出ないので、黒猫が暗い床や予告の中で沈むことがあった。
	// 役ごとの色でふちを光らせると、どこにいても形と「どちらの猫か」が読める
	static const float CHARACTER_RIM_POWER = 3.0f;
	const float3 rimViewDirection = normalize(g_cameraPos.xyz - input.worldPosition);
	const float characterRim = pow(saturate(1.0f - dot(normal, rimViewDirection)), CHARACTER_RIM_POWER);
	emissive += g_objectFlags.yzw * characterRim;

	// ダメージを受けた瞬間などに、体全体を光らせる。真っ白に光らせると、どの種類の敵か（体の色）が分からなくなるので、
	// 体の色みを残した明るい色で光らせる（HURT_FLASH_TINT が 0 なら白、1 なら体の色そのもの）。黒い体でも暗くならないよう、色の明るさはそろえる
	const float3 bodyHue = albedo / max(max(albedo.r, max(albedo.g, albedo.b)), 0.05f);
	emissive += BodyFlashEmissive(g_baseColor.a, bodyHue);

	// 幾何スペキュラ AA：面の向きがピクセルごとに大きく変わる所（細かい凹凸・遠くの面）では、つるつるの面の光の点が
	// ピクセル単位でちらつく。向きの変わり方の大きさだけ、ざらつきを少し上げて、光の点をならす（上げすぎないよう 0.18 で止める）
	const float3 dndx = ddx(normal);
	const float3 dndy = ddy(normal);
	const float variance = 0.25f * (dot(dndx, dndx) + dot(dndy, dndy));
	const float kernel = min(2.0f * variance, 0.18f);
	const float alpha = roughness * roughness;
	roughness = sqrt(sqrt(saturate(alpha * alpha + kernel)));

	GBufferOutput output;
	output.albedoMetallic = float4(albedo, metallic);
	output.normalRoughness = float4(normal, roughness);
	output.emissiveOcclusion = float4(emissive, occlusion);
	return output;
}

// ---------- 光るもの ----------
// 形は GlowShapes.hlsli が決める。ここでは、その強さに、光の色（材質の色 × 頂点の色）を掛けて返すだけ
#include "GlowShapes.hlsli"

// 画面の奥行き（光るものを描くときだけ付ける。SceneRenderer::RenderGlow。奥行きは「読むだけ」で付けてあるので、同時に読める）
// 動くキャラクターが写っているピクセルに、印（1）を付けるだけの描画（SceneRenderer::RenderGBuffer の 3 回目）
float4 PSDynamicMask(VSOutput input) : SV_Target
{
	return float4(1.0f, 1.0f, 1.0f, 1.0f);
}

Texture2D g_sceneDepth : register(t4);

// ソフトパーティクル：ぼんやりした大きな光の板が、床・岩・手すりと交わる所で、まっすぐな切れ目にならないよう、
// 板と後ろの面の距離（m）が近い所ほど、光を弱める
static const float SOFT_FADE_DISTANCE = 0.5f;		// この距離（m）より離れていれば、弱めない（いちばん大きな板のとき）
static const float SOFT_FADE_PER_SIZE = 0.07f;		// 板の大きさ 1m あたりの、弱める距離（m）。小さめの板は、弱める幅も狭くする
static const float SOFT_PARTICLE_MIN_SIZE = 3.0f;	// これより小さいカメラ向きの板（弾・リングのまわりの光・ランタン・粒）には掛けない
static const float WATERFALL_FADE_DISTANCE = 0.15f;	// 滝の板の、弱める距離（m）
static const float BILLBOARD_FACING = 0.999f;		// 板の表の向きが、カメラの向きとここまでそろっていれば「カメラ向きの板」

// この光の板に、ソフトパーティクルを掛けるか。
// 掛けるのは、ぼんやりした大きな板だけ：大きなカメラ向きの GLOW_SOFT（水晶・ポータル・ボスの気配など）、光の幕、滝。
// 床に寝かせた板（床の光だまり・予告の輪・足元の目印）は床に接しているので、掛けると消える。リング・弾の光は小さいので外れる
bool UsesSoftFade(int kind, out float fadeDistance)
{
	fadeDistance = SOFT_FADE_DISTANCE;
	if (kind == GLOW_VEIL)
	{
		return true;
	}
	if (kind == GLOW_WATERFALL)
	{
		// 滝は崖の面にそって落ちるので、0.5m で弱めると、落ち口の泡まで広く薄れる。崖とぶつかる線のまわりだけを、なめらかにする
		fadeDistance = WATERFALL_FADE_DISTANCE;
		return true;
	}
	if (kind != GLOW_SOFT)
	{
		return false;
	}
	// 板（XZ に寝た 1×1）の表の向きは、世界の行列の 2 行目。カメラ向きの板（Camera::MakeBillboard）は、ここがカメラの向きの逆になる
	const float3 cameraForward = float3(g_view._13, g_view._23, g_view._33);
	const bool isBillboard = dot(normalize(g_world[1].xyz), cameraForward) < -BILLBOARD_FACING;
	const float size = length(g_world[0].xyz);
	fadeDistance = min(SOFT_FADE_DISTANCE, size * SOFT_FADE_PER_SIZE);
	return isBillboard && size >= SOFT_PARTICLE_MIN_SIZE;
}

// 光るものは、色を足す先（SV_Target0）のほかに、「動く光るものの印」（SV_Target1。TemporalPass の印の画像）にも書く。
// 光るものは奥行きを書かないので、TAA が後ろの床の動きで位置を合わせてしまい、動く線・弾・予告のふちが暗くなって尾を引く。
// 印は、光の明るさそのもの（0～1 に収めない。R16F の画像に、重なった所は大きいほうを残す）。
// TAA（Temporal.hlsl）は、まわり 3×3 の印の差が大きい所（細い線・弾・面のふち。広い面の上に乗った線も）だけ、今の絵をそのまま使う。
// 動く光るものかどうかは、物ごとの定数の g_glowFlags.x で受け取る（SceneRenderer::UpdateObjectConstants。粒は 1）。
// 舞台の光るもの（ランタンの光・水晶・滝・光の幕・床の魔法陣。g_glowFlags.y = 1）は、ずらしは打ち消さないが、3 枚目（SV_Target2）に印を書く。
// TAA は、光がそのピクセルの明るさを占める割合に応じて、前の絵を混ぜる割合を下げる（流れる滝が溶けず、光の玉がカメラに遅れて付いてこない）

// 敵の予告の範囲の中だけ、後ろの絵（床）を少し暗くする描画（SceneRenderer::RenderZoneShade）。2 段で描く：
//   PSGlowShade      … 予告の板を「暗くする量」（0～1）として、別の画像に描く（重なった所は大きいほうが残る）
//   PSZoneShadeApply … 全画面で 1 回、その量に応じた明るさを、今の絵に掛ける（掛け算で混ぜる）
// 形は、光るものと同じ ComputeGlow で決める（光の強さが少しでもある所 = 範囲の中）。
// 予告の光（GlowShapes.hlsli の ZoneGlow）は、形の外ではちょうど 0、中ではいちばん弱い所（まだ埋まっていない所 × 脈打ちの谷）でも 0 より大きい。
// 前は「光の強さ × 25」を 0～1 に収めていたが、埋まっていない所は 0.018～0.03 しかなく 1 に届かず、24 回/秒の脈打ち・ふちの内側のにじみ・
// 目盛りの輪が、そのまま床の暗さの模様に出ていた。光の強さそのものは使わず、「少しでも光っている所」を 1 にする
// （ZoneGlow の明るさの配分を変えても、形の外が 0 である限り、暗さは変わらない）
// 範囲の中の床に掛ける明るさは、Common.hlsli の ZONE_SHADE_BRIGHTNESS（映り込みも同じ値を使う）
static const float ZONE_SHADE_MIN_GLOW = 1.0e-4f;		// 光の強さがこれより大きい所を「範囲の中」とみなす（0 との比べ。計算の誤差だけを除く）
static const float ZONE_SHADE_COLOR_GAIN = 0.5f;		// 予告の色の明るさが、この逆数（2）以上なら、いっぱいまで暗くする
// 予告の進み具合（g_baseColor.a。0 = 出た瞬間、1 = 攻撃が出る瞬間）で、暗さを出し入れする。
// 出てからこの割合までで、なめらかに暗くなりきる（出た瞬間に床が急に暗くならない）
static const float ZONE_SHADE_FADE_IN_END = 0.15f;
// 敵の予告は、攻撃が出ると板ごと消えるので、最後のこの割合で、なめらかに元の明るさへ戻しておく（消えた瞬間に床が急に明るく戻らない）。
// 進み具合がちょうど 1 の板（BossView::AddZones・GameView::AddAoeWarnings が std::min で 1 に止めた板）も、暗さ 0 のまま（戻りきった明るさ）。
// （前は 1 ちょうどだけ暗さをいっぱいに戻す枝があり、消えかけた暗さが 1 フレームだけ跳ね返っていた）
// ボスの攻撃が出た後の「当たった範囲の光」（BossView の m_zoneFlashes）は、進み具合を -1（ZONE_OUTLINE_ONLY = 外枠だけ）で渡すので、
// fadeIn が 0 になり、床は暗くならない
static const float ZONE_SHADE_FADE_OUT_START = 0.95f;

// うすい影（10 回目。砲弾の真下の楕円。GameView::AddShells）：GlowAoe の板で、animationPhase（g_emissive.a）が BLOB_SHADOW_PHASE より小さいもの。
// 光は足さず（色 0）、この暗くする描画にだけ、真ん中ほど濃く・ふちへなめらかに消える量を描く（濃さ = effectParam）。
// 不透明な黒い円盤（前の作り）は、床に開いた穴に見えた。掛け算で床を暗くするので、床の模様が透けて「影」に見える
static const float BLOB_SHADOW_PHASE = -0.5f;
static const float BLOB_SHADOW_SOFT_START = 0.2f;	// 半径のこの割合から外へ、なめらかにうすくする

bool IsBlobShadow(int kind)
{
	return kind == GLOW_AOE && g_emissive.a < BLOB_SHADOW_PHASE;
}

float4 PSGlowShade(VSOutput input) : SV_Target
{
	const int kind = (int)g_materialParams.z;
	if (IsBlobShadow(kind))
	{
		const float radial = saturate(length(input.uv * 2.0f - 1.0f));
		const float shadowAmount = saturate(g_baseColor.a) * (1.0f - smoothstep(BLOB_SHADOW_SOFT_START, 1.0f, radial));
		// 予告の暗さ（いちばん暗くて ZONE_SHADE_BRIGHTNESS）より濃くできるよう、掛ける明るさから、画像に書く値へ直す（Common.hlsli）
		const float encoded = EncodeZoneShade(lerp(1.0f, ZONE_SHADE_DEEPEST, shadowAmount));
		return float4(encoded, encoded, encoded, encoded);
	}
	const float progress = g_baseColor.a;
	const float3 glow = ComputeGlow(input, kind, g_cameraPos.w, g_emissive.a, progress);
	const float coverage = (max(glow.r, max(glow.g, glow.b)) > ZONE_SHADE_MIN_GLOW) ? 1.0f : 0.0f;
	const float strength = saturate(max(g_emissive.r, max(g_emissive.g, g_emissive.b)) * ZONE_SHADE_COLOR_GAIN);
	const float fadeIn = smoothstep(0.0f, ZONE_SHADE_FADE_IN_END, progress);
	const float fadeOut = 1.0f - smoothstep(ZONE_SHADE_FADE_OUT_START, 1.0f, progress);
	const float fade = fadeIn * fadeOut;
	// 予告の暗さは、画像の値の 0～ZONE_SHADE_WARNING_RANGE に入れる（その上は、うすい影の「もっと暗い」に使う。Common.hlsli）
	const float amount = coverage * strength * fade * ZONE_SHADE_WARNING_RANGE;
	return float4(amount, amount, amount, amount);
}

// 全画面の 1 回で、暗くする量（t5。PSGlowShade が描いたもの）に応じた明るさを返す。掛け算で混ぜるので、この値が今の絵に掛かる
Texture2D g_zoneShadeAmount : register(t5);

float4 PSZoneShadeApply(FullscreenOutput input) : SV_Target
{
	const float amount = g_zoneShadeAmount.Load(int3(input.svPosition.xy, 0)).r;
	const float shade = ZoneShadeFactor(amount);
	return float4(shade, shade, shade, 1.0f);
}

struct GlowOutput
{
	float4 color : SV_Target0;
	float4 dynamicMask : SV_Target1;
	float4 stageGlowMask : SV_Target2;
};

GlowOutput PSGlow(VSOutput input)
{
	const int kind = (int)g_materialParams.z;
	if (IsBlobShadow(kind))
	{
		// うすい影は、床を暗くする描画（PSGlowShade）だけで描く。光は足さない
		GlowOutput none;
		none.color = float4(0.0f, 0.0f, 0.0f, 1.0f);
		none.dynamicMask = float4(0.0f, 0.0f, 0.0f, 0.0f);
		none.stageGlowMask = float4(0.0f, 0.0f, 0.0f, 0.0f);
		return none;
	}
	const float3 glow = ComputeGlow(input, kind, g_cameraPos.w, g_emissive.a, g_baseColor.a);

	float softFade = 1.0f;
	float fadeDistance;
	if (UsesSoftFade(kind, fadeDistance))
	{
		// 画面の奥行きと、自分の奥行き（ピクセルシェーダーの SV_Position.w は、カメラからの前向きの距離）の差
		const float sceneDistance = LinearizeDepth(g_sceneDepth.Load(int3(input.svPosition.xy, 0)).r);
		softFade = saturate((sceneDistance - input.svPosition.w) / fadeDistance);
	}
	GlowOutput output;
	output.color = float4(g_emissive.rgb * glow * input.color.rgb * softFade, 1.0f);
	const float glowLuminance = Luminance(output.color.rgb);
	const float movingMask = glowLuminance * g_glowFlags.x;
	const float stageMask = glowLuminance * g_glowFlags.y;
	output.dynamicMask = float4(movingMask, movingMask, movingMask, movingMask);
	output.stageGlowMask = float4(stageMask, stageMask, stageMask, stageMask);
	return output;
}
