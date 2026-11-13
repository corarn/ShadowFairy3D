// メッシュを描く。ここでは光の計算はせず、表面の情報（色・向き・ざらつきなど）だけを G バッファへ書き出す。
// 光の計算は、後から画面全体に1回だけ行う（Lighting.hlsl）。物がいくつ重なっていても、光の計算は見えている面の分だけで済む。
#include "Common.hlsli"
#include "Noise.hlsli"

#define MATERIAL_PLAIN 0
#define MATERIAL_STONE_FLOOR 1
#define MATERIAL_STONE_WALL 2
#define MATERIAL_SLIME 3
#define MATERIAL_FUR 4

// SceneRenderer.h の ObjectConstants と同じ並びにすること
cbuffer ObjectConstants : register(b1)
{
	float4x4 g_world;
	float4x4 g_worldInverseTranspose;
	float4 g_baseColor;			// rgb = 色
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

	// 大きな範囲のむら：低い所に水がたまって、つるつるで暗く見える
	const float wetness = smoothstep(0.52f, 0.70f, Fbm(input.worldPosition.xz * 0.35f + 11.0f, 1024.0f, 4)) * smoothstep(0.55f, 0.25f, a.a);
	roughness = lerp(roughness, 0.06f, wetness);
	albedo *= lerp(1.0f, 0.55f, wetness);
	normal = normalize(lerp(normal, input.normal, wetness * 0.9f));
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

	albedo = a.rgb * g_baseColor.rgb;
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
	float3 emissive = g_emissive.rgb;

	const int kind = (int)g_materialParams.z;
	if (kind == MATERIAL_STONE_FLOOR)
	{
		ShadeStoneFloor(input, albedo, normal, roughness, occlusion);
	}
	else if (kind == MATERIAL_STONE_WALL)
	{
		ShadeStoneWall(input, albedo, normal, roughness, occlusion);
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

	GBufferOutput output;
	output.albedoMetallic = float4(albedo, metallic);
	output.normalRoughness = float4(normal, roughness);
	output.emissiveOcclusion = float4(emissive, occlusion);
	return output;
}
