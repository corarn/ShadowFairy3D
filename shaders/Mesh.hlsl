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

// 光るもの（PSGlow で使う）。RenderWorld.h の MaterialKind と番号を合わせること
#define GLOW_SOFT 10
#define GLOW_FLAME 11
#define GLOW_AOE 12
#define GLOW_WING 13
#define GLOW_BEAM 14
#define GLOW_SHELL 15
#define GLOW_MARKER 16
#define GLOW_BLAST 17
#define GLOW_BOLT 18
#define GLOW_SECTOR 19
#define GLOW_DONUT 20
#define GLOW_RECT 21
#define GLOW_STAR 22
#define GLOW_CIRCLE 23
#define GLOW_PAW 24
#define GLOW_PORTAL 25
#define GLOW_WATERFALL 26
#define GLOW_MOON 27
#define GLOW_VEIL 28

// 床の真ん中の、暗い石の盤の半径（m）。月の紋章（直径 11.5m）が、ちょうど収まる大きさ
#define PLAZA_INLAY_RADIUS 5.75f

// 舞台（円）の半径（m）。Game.h の ARENA_RADIUS と同じ値にすること。
// ボスの予告は舞台より大きく描くことがあるので、壁の外にはみ出したぶんをここで切り落とす
#define ARENA_RADIUS 11.0f

// ボスの予告（扇・輪・直線）の、共通の塗り方。
//   inside       … 形の中なら 1、外なら 0
//   edgePixels   … 形のふちまでの距離（画面のピクセル数）。ふちの線を、形の大きさに関係なく同じ太さで描くのに使う
//   isFilled     … 「埋まった」所なら 1。時間とともに広がって、全部埋まったら攻撃が出る
float ZoneIntensity(float inside, float edgePixels, float isFilled, float time)
{
	const float outline = 1.0f - smoothstep(2.0f, 4.5f, edgePixels);
	const float pulse = 0.85f + 0.15f * sin(time * 14.0f);
	return inside * (outline * 1.6f + isFilled * 0.42f + 0.10f) * pulse;
}

// SceneRenderer.h の ObjectConstants と同じ並びにすること
cbuffer ObjectConstants : register(b1)
{
	float4x4 g_world;
	float4x4 g_worldInverseTranspose;
	float4 g_baseColor;			// rgb = 色, a = 種類ごとに意味が変わる値（予告円の進み具合・白く光る強さ など）
	float4 g_materialParams;	// x = ざらつき, y = 金属っぽさ, z = 見た目の種類, w = 模様の繰り返し
	float4 g_emissive;			// rgb = 自分で光る色, a = 動きのずらし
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

void ShadeStoneFloor(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float occlusion)
{
	const float2 uv = input.worldPosition.xz * g_materialParams.w;
	const float4 a = g_floorTextureA.Sample(g_linearWrap, uv);
	const float4 b = g_floorTextureB.Sample(g_linearWrap, uv);
	albedo = a.rgb * g_baseColor.rgb;
	roughness = b.b;
	occlusion = b.a;
	normal = ApplyPlanarNormal(normal, b.rg * 2.0f - 1.0f, float3(1, 0, 0), float3(0, 0, 1), 1.0f);

	// 雨上がり。地面のゆるやかなくぼみに水が残っている。
	// まず石がぬれて暗く・なめらかになり（damp）、いちばん低い所は水たまりになって鏡のように映り込む（puddle）
	const float low = Fbm(input.worldPosition.xz * 0.17f + 11.0f, 1024.0f, 4);
	const float damp = smoothstep(0.52f, 0.64f, low);
	const float puddle = smoothstep(0.635f, 0.665f, low - (a.a - 0.5f) * 0.10f);
	albedo *= lerp(1.0f, 0.80f, damp);
	// （ぬれた石のなめらかさ。0.45 倍まで下げると、月の光がそのまま跳ね返って、床に白い楕円ができた）
	roughness = lerp(roughness, roughness * 0.72f, damp);

	// 水面は平らなので、凹凸の向きを消して元の面の向きに戻す
	roughness = lerp(roughness, 0.025f, puddle);
	albedo *= lerp(1.0f, 0.70f, puddle);
	normal = normalize(lerp(normal, normalize(input.normal), puddle));
	occlusion = lerp(occlusion, 1.0f, puddle);

	// ---- ここから下は、戦いの舞台（円い広場）のときだけ。g_emissive.a に、床の円の半径が入っている（0 なら、ふつうの四角い床） ----
	const float plazaRadius = g_emissive.a;
	if (plazaRadius > 0.5f)
	{
		// 床は四角い板で描いているので、円の外を切り落とす
		const float fromCenter = length(input.worldPosition.xz);
		clip(plazaRadius - fromCenter);

		// 真ん中の、月の紋章の下に、暗い青の丸い石の盤。そのふちに、明るい石の輪
		const float inlay = 1.0f - smoothstep(PLAZA_INLAY_RADIUS - 0.06f, PLAZA_INLAY_RADIUS, fromCenter);
		albedo = lerp(albedo, albedo * float3(0.46f, 0.52f, 0.84f), inlay);
		roughness = lerp(roughness, roughness * 0.85f, inlay);
		const float inlayRing = 1.0f - smoothstep(0.07f, 0.11f, abs(fromCenter - PLAZA_INLAY_RADIUS - 0.13f));
		albedo = lerp(albedo, albedo * float3(1.55f, 1.42f, 1.10f), inlayRing * 0.85f);

		// 手すりの足元から外は、少し明るい縁石の輪
		const float curb = smoothstep(ARENA_RADIUS - 0.42f, ARENA_RADIUS - 0.36f, fromCenter);
		albedo = lerp(albedo, albedo * float3(1.28f, 1.24f, 1.16f), curb * 0.6f);

		// こけ：ふちに近いほど、石のすき間（高さの低い所）から緑が広がる。真ん中の盤には生やさない
		const float mossNoise = Fbm(input.worldPosition.xz * 0.33f + 70.0f, 1024.0f, 4);
		const float towardRim = smoothstep(ARENA_RADIUS * 0.50f, ARENA_RADIUS + 0.6f, fromCenter);
		const float moss = smoothstep(0.66f - towardRim * 0.30f, 0.76f - towardRim * 0.28f, mossNoise + (0.5f - a.a) * 0.22f) * (1.0f - inlay);
		albedo = lerp(albedo, float3(0.045f, 0.120f, 0.066f) * (0.6f + a.a * 0.8f), moss * 0.85f);
		roughness = lerp(roughness, 0.95f, moss);
	}
}

// 中庭の外の地面：土と、まばらな草。
// 画面の広い範囲に映るのに、目が行く場所ではない。ノイズの計算は必要なぶんだけに絞ってある
void ShadeGround(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness)
{
	const float2 p = input.worldPosition.xz;
	const float patches = Fbm(p * 0.13f + 3.0f, 1024.0f, 3);
	const float detail = Fbm(p * 2.1f, 1024.0f, 4);
	const float3 dirt = float3(0.17f, 0.125f, 0.085f);
	const float3 grass = float3(0.085f, 0.125f, 0.040f);
	albedo = lerp(dirt, grass, smoothstep(0.42f, 0.58f, patches + (detail - 0.5f) * 0.35f)) * (0.65f + detail * 0.7f) * g_baseColor.rgb;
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
	const float damp = saturate(1.0f - input.worldPosition.y * 0.9f) * Fbm3(input.worldPosition * 1.7f, 3);
	albedo = lerp(albedo, albedo * float3(0.45f, 0.62f, 0.32f), saturate(damp * 1.6f - 0.25f));
	roughness = lerp(roughness, 0.95f, saturate(damp));
}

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
	else if (kind == MATERIAL_SLIME)
	{
		// 体の中から光が透けて見えるように、縁（視線と面が浅い角度の所）を自分で光らせる
		const float3 viewDirection = normalize(g_cameraPos.xyz - input.worldPosition);
		const float rim = pow(1.0f - saturate(dot(normal, viewDirection)), 2.5f);
		const float inner = Fbm3(input.localPosition * 3.0f + g_cameraPos.w * 0.3f, 3);
		albedo *= lerp(0.55f, 1.0f, inner);
		emissive += g_baseColor.rgb * (rim * 0.9f + 0.08f);
	}
	else if (kind == MATERIAL_FUR)
	{
		// 毛の流れに沿った細かい明暗と凹凸
		const float strand = Fbm3(input.localPosition * float3(60.0f, 14.0f, 60.0f), 3);
		albedo *= lerp(0.72f, 1.12f, strand);
		roughness = lerp(roughness, 1.0f, strand * 0.4f);
		normal = normalize(normal + (strand - 0.5f) * 0.35f * float3(0.7f, 0.0f, 0.7f));
	}

	// ダメージを受けた瞬間などに、体全体を白く光らせる
	emissive += g_baseColor.a * float3(3.0f, 3.0f, 3.0f);

	GBufferOutput output;
	output.albedoMetallic = float4(albedo, metallic);
	output.normalRoughness = float4(normal, roughness);
	output.emissiveOcclusion = float4(emissive, occlusion);
	return output;
}

// ---------- 光るもの ----------
// 光の計算はせず、ここで返した色をそのまま画面に足す。形は板（uv が 0～1）に、式で描く。

float4 PSGlow(VSOutput input) : SV_Target
{
	const int kind = (int)g_materialParams.z;
	const float time = g_cameraPos.w;
	const float phase = g_emissive.a;
	const float param = g_baseColor.a;
	const float2 centered = input.uv * 2.0f - 1.0f;
	const float radius = length(centered);
	float intensity = 0.0f;

	if (kind == GLOW_SOFT)
	{
		// 真ん中が強く、ふちへ向かってなめらかに消える
		const float falloff = saturate(1.0f - radius);
		intensity = falloff * falloff;
	}
	else if (kind == GLOW_FLAME)
	{
		// 下が太く上が細い形を、上へ流れるノイズで削って揺らめかせる
		const float height = 1.0f - input.uv.y;
		const float flowing = Fbm(float2(centered.x * 1.6f + phase, height * 2.2f - time * 2.4f + phase * 3.0f) + 64.0f, 1024.0f, 4);
		const float width = lerp(0.85f, 0.05f, pow(saturate(height), 0.75f));
		const float shape = saturate(1.0f - abs(centered.x + (flowing - 0.5f) * 0.7f * height) / width);
		intensity = shape * saturate(flowing * 1.9f - height * 0.95f) * smoothstep(0.0f, 0.12f, height) * 2.2f;
	}
	else if (kind == GLOW_AOE)
	{
		// 外側の輪はいつも見せ、内側は時間とともに外へ向かって埋まっていく（埋まりきったら爆発）
		const float ring = smoothstep(0.90f, 0.95f, radius) * (1.0f - smoothstep(0.97f, 1.0f, radius));
		const float fill = (1.0f - smoothstep(param - 0.03f, param, radius)) * 0.42f;
		const float base = (1.0f - smoothstep(0.95f, 1.0f, radius)) * 0.10f;
		const float pulse = 0.85f + 0.15f * sin(time * 14.0f);
		intensity = (ring * 1.6f + fill + base) * pulse;
	}
	else if (kind == GLOW_WING)
	{
		// 根元（uv.x = 0）から広がる羽。葉脈のような筋が走り、ゆっくりきらめく
		const float span = input.uv.x;
		const float across = centered.y;
		const float outline = saturate(1.0f - abs(across) / (sin(span * PI) * 0.85f + 0.02f));
		const float veins = 0.55f + 0.45f * pow(abs(sin((across * 3.0f + span * 2.0f) * 4.0f)), 6.0f);
		const float shimmer = 0.75f + 0.25f * sin(time * 5.0f + span * 9.0f + phase);
		intensity = pow(outline, 0.7f) * veins * shimmer * smoothstep(0.0f, 0.08f, span);
	}
	else if (kind == GLOW_BEAM)
	{
		// 細い芯と、まわりのぼんやりした光。流れるノイズで脈打たせる
		const float core = pow(saturate(1.0f - abs(centered.y)), 6.0f);
		const float flow = 0.6f + 0.4f * Fbm(float2(input.uv.x * 14.0f - time * 3.0f + 512.0f, phase + 8.0f), 1024.0f, 3);
		intensity = core * flow;
	}
	else if (kind == GLOW_SHELL)
	{
		// 見る向きと面が浅い角度の所（輪郭）ほど強く光る
		const float3 viewDirection = normalize(g_cameraPos.xyz - input.worldPosition);
		const float facing = abs(dot(normalize(input.normal), viewDirection));
		intensity = pow(1.0f - facing, 2.0f);
	}
	else if (kind == GLOW_MARKER)
	{
		// 猫の足元の目印。輪と、弾が飛ぶ向きを指す三角（板の奥側 = uv.y が 0 の側に出る。向きは板を回して合わせる）
		const float ringRadius = 0.56f;
		const float ring = 1.0f - smoothstep(0.035f, 0.06f, abs(radius - ringRadius));
		const float inner = (1.0f - smoothstep(ringRadius - 0.10f, ringRadius, radius)) * 0.16f;

		// 三角：先（板のふち）に近いほど細くなる
		const float along = -centered.y;
		const float halfWidth = (1.0f - along) * 0.60f;
		const float arrow = smoothstep(0.66f, 0.70f, along) * (1.0f - smoothstep(halfWidth - 0.03f, halfWidth, abs(centered.x)));

		const float pulse = 0.88f + 0.12f * sin(time * 4.0f + phase);
		intensity = (ring * 1.3f + inner + arrow * 1.5f) * pulse;
	}
	else if (kind == GLOW_BLAST)
	{
		// 地面の爆発。param は進み具合（0 = 爆発した瞬間、1 = 消える瞬間）。
		// 最初に範囲全体が強く光り、そこから衝撃の輪が外へ広がりながら消えていく
		const float inside = 1.0f - smoothstep(0.94f, 1.0f, radius);
		const float fade = 1.0f - param;

		// 範囲全体の光。中心から放射状の筋を入れて、ただの円に見えないようにする
		// （角度の数字をそのまま使うと 1 周した所に継ぎ目が出るので、中心からの向きそのものを模様の座標にする）
		const float2 direction = centered / max(radius, 0.001f);
		const float streaks = 0.55f + 0.45f * Fbm(direction * 2.2f + 40.0f + phase, 1024.0f, 3);
		const float flash = inside * fade * fade * fade * streaks * 0.8f;

		// 外へ広がる輪。最初は速く、だんだん遅くなる
		const float front = lerp(0.10f, 0.96f, sqrt(saturate(param)));
		const float distanceToFront = (radius - front) / 0.085f;
		const float wave = exp(-distanceToFront * distanceToFront) * fade * 1.8f;

		intensity = (flash + wave) * inside;
	}
	else if (kind == GLOW_BOLT)
	{
		// 雷。板は縦長で、uv.x が高さ（0 = 地面、1 = 空）。param は残りの強さ（1 = 落ちた瞬間、0 = 消える瞬間）。
		// 高さごとに横へずらした線を描くと、ぎざぎざの稲妻になる。ずらし方を一定時間ごとに変えて、ちらつかせる
		const float flicker = floor(time * 28.0f);
		const float wide = Fbm(float2(input.uv.x * 5.0f + phase * 17.0f, flicker * 0.61f + phase) + 200.0f, 1024.0f, 2) - 0.5f;
		const float fine = Fbm(float2(input.uv.x * 22.0f + phase * 9.0f, flicker * 0.37f) + 300.0f, 1024.0f, 2) - 0.5f;

		// 地面に近いほどずれを小さくして、狙った敵の真上に落ちるようにする
		const float offset = (wide * 1.3f + fine * 0.35f) * smoothstep(0.0f, 0.30f, input.uv.x);
		const float distanceToBolt = abs(centered.y - offset);
		const float core = pow(saturate(1.0f - distanceToBolt / 0.10f), 2.0f);
		const float halo = pow(saturate(1.0f - distanceToBolt / 0.55f), 3.0f) * 0.35f;

		// 空の側の端は、すっと消す（板のふちで急に切れて見えないように）
		intensity = (core * 2.2f + halo) * param * (1.0f - smoothstep(0.85f, 1.0f, input.uv.x));
	}
	else if (kind == GLOW_SECTOR)
	{
		// 扇形。板の奥側（uv.y が 0 の側）が扇の真ん中の向きで、phase が開きの半分の角度（ラジアン）。
		// 向きは板を回して合わせる。param（0～1）が進むほど、中心から外へ向かって埋まっていく
		const float angle = atan2(abs(centered.x), -centered.y);
		const float inside = step(radius, 1.0f) * step(angle, phase);

		// ふちは、外側の弧と、左右のまっすぐな辺。近いほうまでの距離を、ピクセル数に直す
		const float toArc = (1.0f - radius) / max(fwidth(radius), 0.00001f);
		const float toSide = (phase - angle) * radius / max(fwidth(radius), 0.00001f);
		const float edgePixels = (phase >= PI - 0.01f) ? toArc : min(toArc, toSide);
		intensity = ZoneIntensity(inside, edgePixels, step(radius, param), time);
	}
	else if (kind == GLOW_DONUT)
	{
		// 輪。phase が内側の穴の半径（板の半分を 1 としたときの割合）。穴の中は安全。穴のふちから外へ向かって埋まる
		const float inside = step(phase, radius) * step(radius, 1.0f);
		const float edgePixels = min(radius - phase, 1.0f - radius) / max(fwidth(radius), 0.00001f);
		const float fillFront = lerp(phase, 1.0f, param);
		intensity = ZoneIntensity(inside, edgePixels, step(radius, fillFront), time);
	}
	else if (kind == GLOW_RECT)
	{
		// 直線（長方形）。板そのものが形。板の手前側（uv.y が 1 の側）がボスの位置で、奥へ向かって埋まる
		const float2 toEdge = (0.5f - abs(input.uv - 0.5f)) / max(fwidth(input.uv), 0.00001f);
		intensity = ZoneIntensity(1.0f, min(toEdge.x, toEdge.y), step(1.0f - input.uv.y, param), time);
	}

	else if (kind == GLOW_STAR)
	{
		// 命中の瞬間の火花。十字に伸びる細い光と、真ん中の丸い光。param は残りの強さ（1 = 出た瞬間、0 = 消える瞬間）。
		// 「縦と横を、それぞれ 1 より小さい数で累乗して足したもの」が小さい所だけを光らせると、四方へとがった星形になる。
		// 累乗の数が小さいほど、とがった腕が細くなる（0.5 だと細すぎて見えず、0.72 だと太すぎて白い菱形になった）
		// 最後に 2.2 乗して、腕から離れた所を急に暗くする（1.2 乗のときは、腕の間まで白く埋まって、夜の舞台では白い四角に見えた）
		const float star = saturate(1.0f - (pow(abs(centered.x), 0.64f) + pow(abs(centered.y), 0.64f)));
		const float core = saturate(1.0f - radius * 1.8f);
		intensity = (pow(star, 2.2f) * 3.0f + core * core * 0.9f) * param;
	}

	else if (kind == GLOW_CIRCLE)
	{
		// 床の魔法陣。p は、板の奥側（+Z）を上にした座標（-1～1）
		const float2 p = float2(centered.x, -centered.y);

		// 外側の二重の輪と、内側の輪
		float lines = 1.0f - smoothstep(0.006f, 0.012f, abs(radius - 0.93f));
		lines += 1.0f - smoothstep(0.003f, 0.007f, abs(radius - 0.86f));
		lines += 1.0f - smoothstep(0.004f, 0.009f, abs(radius - 0.50f));

		// 8方向へ伸びる、細いひし形の光。角度を「いちばん近い 8 方向からのずれ」に直すと、1つの式で 8 本描ける
		const float turn = atan2(p.y, p.x) / (2.0f * PI) * 8.0f;
		const float offAxis = abs(frac(turn + 0.5f) - 0.5f) / 8.0f * (2.0f * PI) * radius;
		const float along = saturate((radius - 0.52f) / 0.32f);
		const float spikeHalfWidth = 0.040f * (1.0f - along);
		const float spikes = step(0.52f, radius) * step(radius, 0.84f) * (1.0f - smoothstep(spikeHalfWidth * 0.6f, spikeHalfWidth, offAxis));

		// ひし形のあいだに、小さな点
		const float offHalf = abs(frac(turn) - 0.5f) / 8.0f * (2.0f * PI) * radius;
		const float dots = 1.0f - smoothstep(0.010f, 0.020f, length(float2(radius - 0.70f, offHalf)));

		// 真ん中の紋章：三日月（大きい円から、ずらした円をくり抜く）と、その中に座る猫
		const float moon = (1.0f - smoothstep(0.350f, 0.362f, length(p))) * smoothstep(0.300f, 0.312f, length(p - float2(0.120f, 0.060f)));
		const float2 catCenter = float2(0.100f, -0.040f);
		const float2 bodyOffset = (p - (catCenter + float2(0.0f, -0.070f))) / float2(0.085f, 0.105f);
		float cat = 1.0f - smoothstep(0.92f, 1.0f, length(bodyOffset));
		cat = max(cat, 1.0f - smoothstep(0.066f, 0.072f, length(p - (catCenter + float2(0.0f, 0.075f)))));
		// 耳：上へとがった三角を2つ
		const float earHeight = p.y - (catCenter.y + 0.105f);
		const float earDistance = min(abs(p.x - (catCenter.x - 0.040f)), abs(p.x - (catCenter.x + 0.040f)));
		cat = max(cat, step(0.0f, earHeight) * (1.0f - smoothstep(0.050f, 0.056f, earHeight + earDistance * 1.9f)));
		// しっぽ：体の横に、くるりと丸
		cat = max(cat, 1.0f - smoothstep(0.030f, 0.036f, abs(length(p - (catCenter + float2(0.085f, -0.120f))) - 0.045f) + 0.022f));

		const float pulse = 0.88f + 0.12f * sin(time * 1.6f);
		// param が 1 のとき（戦いの舞台）は、猫を描かずに三日月だけにする
		cat *= 1.0f - step(0.5f, param);
		intensity = (saturate(lines) + spikes * 0.55f + dots * 0.9f + max(moon, cat) * 0.75f) * pulse;
	}
	else if (kind == GLOW_PAW)
	{
		// 肉球のあと。大きい丸（手のひら）1つと、小さい丸（指）4つ。板の奥側（+Z）が指先
		const float2 p = float2(centered.x, -centered.y);
		float paw = 1.0f - smoothstep(0.85f, 1.0f, length((p - float2(0.0f, -0.28f)) / float2(0.46f, 0.36f)));
		paw = max(paw, 1.0f - smoothstep(0.15f, 0.19f, length(float2(abs(p.x) - 0.44f, p.y - 0.12f))));
		paw = max(paw, 1.0f - smoothstep(0.15f, 0.19f, length(float2(abs(p.x) - 0.16f, p.y - 0.44f))));
		intensity = paw;
	}
	else if (kind == GLOW_PORTAL)
	{
		// ポータルの中のうず。板は縦に立てて使う（板の奥側 = 上）。q は m 単位で、アーチの開口部（幅 2.4・高さ 3.2）に合わせてある
		const float2 q = float2(centered.x * 1.2f, -centered.y * 1.6f);

		// アーチ形に切り抜く：下は四角、上は半円
		const float archTop = 0.4f;
		const float inside = (q.y > archTop) ? step(length(q - float2(0.0f, archTop)), 1.2f) : step(abs(q.x), 1.2f);

		// 中心のまわりを回りながら吸い込まれていく、うずの腕。角度に掛ける数を整数にすると、1周した所に継ぎ目が出ない
		const float2 fromCenter = q - float2(0.0f, 0.1f);
		const float distanceFromCenter = length(fromCenter) / 1.7f;
		const float angle = atan2(fromCenter.y, fromCenter.x);
		const float arms = 0.5f + 0.5f * sin(angle * 3.0f + distanceFromCenter * 11.0f - time * 2.2f);
		const float clouds = Fbm(fromCenter * 1.8f + float2(time * 0.15f, -time * 0.1f) + 50.0f, 1024.0f, 3);
		const float core = pow(saturate(1.0f - distanceFromCenter), 3.0f) * 1.8f;
		intensity = inside * ((0.25f + 0.75f * arms * arms) * (0.45f + 0.9f * clouds) * (1.0f - distanceFromCenter * 0.45f) + core) * (0.75f + 0.75f * param);
	}

	else if (kind == GLOW_WATERFALL)
	{
		// 滝。板は縦に立てて使う（uv.y が 0 = 落ち始める所、1 = 滝つぼ）。param は滝の高さ（m）。
		// 水のすじ：横には細かく、縦には長くのびた模様を、下へ流す。高さを掛けて、滝が長くても模様が間のびしないようにする
		const float down = input.uv.y * param;
		const float streaks = Fbm(float2(input.uv.x * 7.0f + phase * 5.0f, down * 0.22f - time * 1.5f) + 30.0f, 1024.0f, 3);
		const float fine = Fbm(float2(input.uv.x * 26.0f + phase * 3.0f, down * 0.9f - time * 3.4f) + 80.0f, 1024.0f, 2);

		// 両わきは、すっと消す。落ち始めは白く泡立ち、滝つぼに近づくと水けむりにとけて消える
		const float sides = pow(saturate(1.0f - abs(centered.x)), 0.7f);
		const float foam = 1.0f - smoothstep(0.0f, 1.2f, down);
		const float fade = 1.0f - smoothstep(0.70f, 1.0f, input.uv.y);
		intensity = sides * ((0.22f + 1.1f * streaks * streaks + 0.6f * fine * fine) * fade + foam * 1.4f);
	}
	else if (kind == GLOW_MOON)
	{
		// 空の月。くっきりした丸と、うっすらした模様、まわりのにじみ
		const float disc = 1.0f - smoothstep(0.44f, 0.47f, radius);
		const float patches = Fbm(centered * 2.4f + 7.0f, 1024.0f, 3);
		const float halo = pow(saturate(1.0f - radius), 3.0f) * 0.30f;
		intensity = disc * (0.70f + 0.45f * patches) + halo;
	}

	else if (kind == GLOW_VEIL)
	{
		// 門をふさぐ光の幕。板は縦に立てて使う（uv.y が 0 = 上、1 = 下）。
		// 下が濃く、上へ向かって薄れる。細いすじが、ゆっくり昇っていく。両わき（柱の所）は、すっと消す
		const float height = 1.0f - input.uv.y;
		const float streaks = Fbm(float2(input.uv.x * 9.0f + phase, height * 2.2f - time * 0.55f) + 20.0f, 1024.0f, 3);
		const float sides = smoothstep(0.0f, 0.10f, input.uv.x) * smoothstep(1.0f, 0.90f, input.uv.x);
		intensity = pow(saturate(1.0f - height), 1.5f) * (0.30f + 1.3f * streaks * streaks) * sides;
	}

	// 舞台より大きい予告は、手すりの外を描かない
	if (kind >= GLOW_SECTOR && kind <= GLOW_RECT)
	{
		intensity *= step(length(input.worldPosition.xz), ARENA_RADIUS);
	}

	return float4(g_emissive.rgb * intensity * input.color.rgb, 1.0f);
}
