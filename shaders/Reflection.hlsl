// 譏繧願ｾｼ縺ｿ・医せ繧ｯ繝ｪ繝ｼ繝ｳ繧ｹ繝壹・繧ｹ繝ｻ繝ｪ繝輔Ξ繧ｯ繧ｷ繝ｧ繝ｳ・峨ゅ〓繧後◆遏ｳ逡ｳ繝ｻ豌ｴ縺溘∪繧翫・豌ｴ髱｢縺ｫ縲√∪繧上ｊ縺ｮ譎ｯ濶ｲ・域ｰｴ譎ｶ繝ｻ繝ｩ繝ｳ繧ｿ繝ｳ繝ｻ蜈峨ｋ繧ゅ・・峨ｒ譏縺吶・
// 蜈峨・險育ｮ暦ｼ・ighting.hlsl・峨・縲∫ｩｺ縺ｮ逕ｻ蜒上＠縺区丐縺励※縺・↑縺・ゅ％縺薙〒縲∫判髱｢縺ｫ譏縺｣縺ｦ縺・ｋ迚ｩ縺昴・繧ゅ・繧偵√▽繧九▽繧九・髱｢縺ｫ譏縺苓ｾｼ繧縲・
//
// 繧・ｊ譁ｹ縺ｯ2縺､繧堤ｵ・∩蜷医ｏ縺帙ｋ縲・
//  1. 繝ｬ繧､繝槭・繝・ｼ亥・邱壹ｒ蟆代＠縺壹▽騾ｲ繧√※縲∝･･陦後″縺ｮ逕ｻ蜒上→縺ｶ縺､縺九ｋ謇繧呈爾縺呻ｼ峨ゅ・縺､縺九▲縺滓園縺ｮ濶ｲ繧偵∽ｻ翫・邨ｵ縺九ｉ隱ｭ繧縲・
//     豌ｴ譎ｶ繝ｻ繝ｩ繝ｳ繧ｿ繝ｳ繝ｻ謇九☆繧翫・迪ｫ縺ｪ縺ｩ縲悟･･陦後″繧呈嶌縺冗黄縲阪′譏繧九・
//  2. 轤ｹ蜈画ｺ舌・譏繧願ｾｼ縺ｿ縲ゅΜ繝ｳ繧ｰ繝ｻ蠑ｾ繝ｻ繝ｩ繝ｳ繧ｿ繝ｳ縺ｮ轣ｫ縺ｪ縺ｩ縺ｮ縲悟・繧九ｂ縺ｮ縲阪・螂･陦後″繧呈嶌縺九↑縺・・縺ｧ縲・ 縺ｧ縺ｯ縺ｶ縺､縺九ｉ縺ｪ縺・・
//     縺昴％縺ｧ縲∝渚蟆・・蜷代″縺檎せ蜈画ｺ舌・縺吶＄霑代￥繧帝壹ｋ縺ｻ縺ｩ縲√◎縺ｮ蜈峨・濶ｲ繧定ｶｳ縺呻ｼ医〓繧後◆驕薙↓陦礼・縺檎ｸｦ髟ｷ縺ｫ譏繧九√≠縺ｮ隕九∴譁ｹ縺ｫ縺ｪ繧具ｼ峨・
#include "Common.hlsli"

// FullscreenDrawer::SetPassConstants 縺ｧ貂｡縺呎焚蛟､
//   g_passParams0.x = 譏繧願ｾｼ縺ｿ縺ｮ蠑ｷ縺包ｼ・ = 迚ｩ逅・噪縺ｫ豁｣縺励＞蠑ｷ縺包ｼ・
//   g_passParams0.y = 轤ｹ蜈画ｺ舌・譏繧願ｾｼ縺ｿ縺ｮ蠑ｷ縺・
//   g_passParams0.z = 譏逕ｻ繧峨＠縺包ｼ・ = 驕翫ｓ縺ｧ縺・ｋ譛荳ｭ縲・ = 繧ｿ繧､繝医Ν繧・き繝・ヨ繧ｷ繝ｼ繝ｳ・・
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;
	float4 g_passParams1;
};

// 莉翫・邨ｵ・・DR・・
Texture2D g_color : register(t0);
// 螂･陦後″・・ = 謇句燕縲・ = 縺・■縺ｰ繧灘･･・・
Texture2D g_depth : register(t1);
// rgb = 髱｢縺ｮ蜷代″縲∥ = 縺悶ｉ縺､縺・
Texture2D g_normalRoughness : register(t2);
// rgb = 陦ｨ髱｢縺ｮ濶ｲ縲∥ = 驥大ｱ槭▲縺ｽ縺・
Texture2D g_albedoMetallic : register(t3);
// 遨ｺ縺ｮ逕ｻ蜒擾ｼ亥・縺ｮ險育ｮ励′雜ｳ縺励◆遨ｺ縺ｮ譏繧願ｾｼ縺ｿ繧偵√・縺､縺九▲縺滓園縺縺大ｷｮ縺玲崛縺医ｋ縺溘ａ縺ｫ隱ｭ繧・・
TextureCube g_skyCube : register(t4);
// a = 模型に焼き込んだくぼみの暗さ（rgb は使わない）
Texture2D g_emissiveOcclusion : register(t5);
// 画面から求めたくぼみの暗さ（SSAO。画面の半分の大きさ）
Texture2D g_ambientOcclusion : register(t6);

// 光の計算（Lighting.hlsl）と同じ、ざらつきの下限。ここで切らないと、つるつるの面で引く空の量が光の計算と合わない
static const float MIN_ROUGHNESS = 0.045f;
// 半分の大きさの SSAO を拡大するときに、奥行きの差をどれだけ厳しく見るか（Lighting.hlsl と同じ値）
static const float AMBIENT_OCCLUSION_DEPTH_SHARPNESS = 6.0f;

// --- 繝ｬ繧､繝槭・繝√・險ｭ螳・---
// （歩数は 28 → 16 に減らし、届く距離（約 13m）が変わらないよう、1 歩ごとの伸びを 1.13 → 1.31 倍にした。1080p で約 0.2 ms 軽くなる）
static const int MARCH_STEP_COUNT = 16;			// 蜈臥ｷ壹ｒ騾ｲ繧√ｋ蝗樊焚
static const int REFINE_STEP_COUNT = 6;			// 縺ｶ縺､縺九▲縺溷ｾ後∽ｺ悟・謗｢邏｢縺ｧ蝣ｴ謇繧堤ｵ槭ｋ蝗樊焚
static const float FIRST_STEP_LENGTH = 0.06f;	// 譛蛻昴・1豁ｩ・・・峨りｿ代￥縺ｮ迚ｩ・育賢縺ｮ雜ｳ蜈・ｼ峨ｒ蜿悶ｊ縺薙⊂縺輔↑縺・ｈ縺・洒縺上☆繧・
static const float STEP_GROWTH = 1.31f;			// 1豁ｩ縺斐→縺ｫ豁ｩ蟷・ｒ菴募阪↓縺吶ｋ縺九る□縺上・螟ｧ縺ｾ縺九〒繧医＞縺ｮ縺ｧ縲∵ｭｩ謨ｰ繧堤ｯ邏・〒縺阪ｋ
static const float MAX_RAY_DISTANCE = 16.0f;	// 縺薙ｌ繧医ｊ驕縺上・謗｢縺輔↑縺・ｼ・・・
static const float START_OFFSET = 0.03f;		// 蜃ｺ逋ｺ轤ｹ繧帝擇縺九ｉ豬ｮ縺九○繧矩㍼・・・峨り・蛻・・霄ｫ縺ｫ縺ｶ縺､縺九ｋ縺ｮ繧帝亟縺・
static const float BASE_THICKNESS = 0.35f;		// 縲後・縺､縺九▲縺溘阪→縺ｿ縺ｪ縺吶∝･･陦後″縺ｮ蟾ｮ縺ｮ譛蟆擾ｼ・・峨ゅ％繧後ｈ繧雁字縺・ｷｮ縺ｯ縲檎黄縺ｮ蠕後ｍ繧帝壹▲縺溘阪→縺ｿ縺ｪ縺・

// --- 譏縺吶°縺ｩ縺・°繝ｻ縺ｩ繧後□縺第丐縺吶° ---
static const float ROUGHNESS_FULL = 0.2f;		// 縺薙ｌ繧医ｊ縺､繧九▽繧九↑繧峨∵丐繧願ｾｼ縺ｿ繧偵◎縺ｮ縺ｾ縺ｾ菴ｿ縺・
static const float ROUGHNESS_CUTOFF = 0.75f;	// 縺薙ｌ繧医ｊ縺悶ｉ縺悶ｉ縺ｪ繧峨∵丐縺輔↑縺・ｼ医＊繧峨＊繧峨・髱｢縺ｯ遨ｺ縺ｮ譏繧願ｾｼ縺ｿ縺縺代〒雜ｳ繧翫ｋ・・
static const float EDGE_FADE_WIDTH = 0.12f;		// 逕ｻ髱｢縺ｮ縺ｵ縺｡縺ｧ縲∵丐繧願ｾｼ縺ｿ繧呈ｶ医＠縺ｦ縺・￥蟷・ｼ育判髱｢縺ｮ蜑ｲ蜷茨ｼ・
static const float MAX_HIT_LUMINANCE = 6.0f;	// 譏縺呵牡縺ｮ譏弱ｋ縺輔・荳企剞縲ゅ→縺ｦ繧よ・繧九＞1轤ｹ縺後√■繧峨▽縺冗區縺・せ縺ｫ縺ｪ繧峨↑縺・ｈ縺・↓
static const float BLUR_SPREAD = 0.35f;			// 縺悶ｉ縺､縺・1 縺ｮ縺ｨ縺阪∵丐繧願ｾｼ縺ｿ縺悟ｺ・′繧玖ｧ貞ｺｦ・医Λ繧ｸ繧｢繝ｳ・・
static const float MAX_BLUR_UV = 0.025f;		// 縺ｼ縺九＠縺ｮ蜊雁ｾ・・荳企剞・育判髱｢縺ｮ蜑ｲ蜷茨ｼ・

// --- 轤ｹ蜈画ｺ舌・譏繧願ｾｼ縺ｿ ---
static const float LIGHT_EMITTER_RADIUS = 0.12f;	// 蜈峨ｋ迚ｩ縺ｮ螟ｧ縺阪＆・・・峨ゅΜ繝ｳ繧ｰ繧・ｼｾ縺ｮ縲∝・縺｣縺ｦ縺・ｋ闃ｯ縺ｮ螟ｪ縺輔￥繧峨＞
static const float LIGHT_SPREAD_BASE = 0.015f;		// 髀｡縺ｧ繧よｮ九ｋ縲∵丐繧願ｾｼ縺ｿ縺ｮ蠎・′繧奇ｼ医Λ繧ｸ繧｢繝ｳ・峨よｰｴ髱｢縺ｮ縺輔＊豕｢縺ｮ縺ｶ繧・
static const float LIGHT_SPREAD_ROUGH = 0.3f;		// 縺悶ｉ縺､縺阪↓豈比ｾ九＠縺ｦ蠅励∴繧句ｺ・′繧奇ｼ医Λ繧ｸ繧｢繝ｳ・・
static const float LIGHT_MAX_LUMINANCE = 4.0f;		// 1縺､縺ｮ蜈峨・譏繧願ｾｼ縺ｿ縺ｮ譏弱ｋ縺輔・荳企剞縲ょｺ翫′逋ｽ縺上↑繧峨↑縺・ｈ縺・↓

// 螂･陦後″縺ｮ逕ｻ蜒上・蛟､・・・・・峨ｒ縲√き繝｡繝ｩ縺九ｉ縺ｮ蜑榊髄縺阪・霍晞屬・・・峨↓逶ｴ縺吶る剰ｦ悶・陦悟・縺ｮ騾・ｮ・
float LinearizeDepth(float depth)
{
	return g_proj._43 / (depth - g_proj._33);
}

// 3D 縺ｮ菴咲ｽｮ繧偵∫判髱｢縺ｮ菴咲ｽｮ・・・・・峨→繧ｫ繝｡繝ｩ縺九ｉ縺ｮ蜑榊髄縺阪・霍晞屬縺ｫ逶ｴ縺・
float3 ProjectToScreen(float3 worldPosition)
{
	const float4 clip = mul(float4(worldPosition, 1.0f), g_viewProj);
	const float2 ndc = clip.xy / clip.w;
	return float3(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f, clip.w);
}

// 逕ｻ髱｢縺ｮ縺ｵ縺｡縺ｫ霑代＞縺ｻ縺ｩ 0 縺ｫ霑代▼縺上よ･縺ｫ蛻・ｌ縺ｪ縺・ｈ縺・↓縲√↑繧√ｉ縺九↓豸医☆
float ScreenEdgeFade(float2 uv)
{
	const float2 distanceToEdge = min(uv, 1.0f - uv);
	const float2 fade = saturate(distanceToEdge / EDGE_FADE_WIDTH);
	return smoothstep(0.0f, 1.0f, fade.x * fade.y);
}

// 縺ｾ繧上ｊ縺ｮ遨ｺ縺九ｉ縺ｮ譏繧願ｾｼ縺ｿ縺ｮ蠑ｷ縺包ｼ・ighting.hlsl 縺ｨ蜷後§蠑上ょ・縺ｮ險育ｮ励→蜷後§蠑ｷ縺輔〒譏縺吶◆繧・ｼ・
float3 EnvironmentBrdf(float3 f0, float roughness, float nDotV)
{
	const float4 c0 = float4(-1.0f, -0.0275f, -0.572f, 0.022f);
	const float4 c1 = float4(1.0f, 0.0425f, 1.04f, -0.04f);
	const float4 r = roughness * c0 + c1;
	const float a004 = min(r.x * r.x, exp2(-9.28f * nDotV)) * r.x + r.y;
	const float2 scaleBias = float2(-1.04f, 1.04f) * a004 + r.zw;
	return f0 * scaleBias.x + scaleBias.y;
}

// 譏弱ｋ縺吶℃繧玖牡繧偵∬牡蜷医＞繧剃ｿ昴▲縺溘∪縺ｾ荳企剞縺ｾ縺ｧ荳九￡繧・
float3 ClampLuminance(float3 color, float maxLuminance)
{
	const float luminance = Luminance(color);
	return color * (maxLuminance / max(luminance, maxLuminance));
}

// 蜈臥ｷ壹ｒ騾ｲ繧√※縲∝･･陦後″縺ｮ逕ｻ蜒上→縺ｶ縺､縺九ｋ謇繧呈爾縺吶・
// 謌ｻ繧雁､・噎y = 縺ｶ縺､縺九▲縺溽判髱｢縺ｮ菴咲ｽｮ縲】 = 蜈臥ｷ壹′騾ｲ繧薙□霍晞屬・・・峨『 = 縺ｶ縺､縺九▲縺溘ｉ 1縲∝､悶ｌ縺溘ｉ 0
float4 MarchRay(float3 origin, float3 direction, float jitter)
{
	float previousDistance = 0.0f;
	float stepLength = FIRST_STEP_LENGTH;
	// 豁ｩ縺丈ｽ咲ｽｮ繧偵ヴ繧ｯ繧ｻ繝ｫ縺斐→縺ｫ蟆代＠縺壹ｉ縺吶よｭｩ蟷・・邵樊ｨ｡讒倥ｒ縲∫岼遶九◆縺ｪ縺・ｴｰ縺九＞縺悶ｉ縺､縺阪↓螟峨∴繧・
	float rayDistance = stepLength * (0.5f + jitter);

	[loop]
	for (int i = 0; i < MARCH_STEP_COUNT; i++)
	{
		const float3 screen = ProjectToScreen(origin + direction * rayDistance);
		// 逕ｻ髱｢縺ｮ螟悶・繧ｫ繝｡繝ｩ縺ｮ蠕後ｍ縺ｸ蜃ｺ縺溘ｉ縲√ｂ縺・爾縺帙↑縺・
		if (screen.z <= 0.0f || any(screen.xy < 0.0f) || any(screen.xy > 1.0f))
		{
			break;
		}

		const float sceneDistance = LinearizeDepth(g_depth.SampleLevel(g_pointClamp, screen.xy, 0).r);
		const float behind = screen.z - sceneDistance;
		// 蜈臥ｷ壹′迚ｩ縺ｮ蠕後ｍ縺ｸ蜈･縺｣縺溘ゅ◆縺縺怜ｷｮ縺悟字縺吶℃繧九↑繧峨∫黄縺ｮ謇句燕繧帝壹ｊ謚懊￠縺ｦ縲√◎縺ｮ螂･縺ｸ蝗槭▲縺溘□縺・
		if (behind > 0.0f && behind < BASE_THICKNESS + stepLength * 1.5f)
		{
			// 莠悟・謗｢邏｢・・縺､蜑阪・豁ｩ・育黄縺ｮ謇句燕・峨→莉翫・豁ｩ・育黄縺ｮ蠕後ｍ・峨・髢薙ｒ縲∝濠蛻・★縺､邨槭ｋ
			float nearDistance = previousDistance;
			float farDistance = rayDistance;
			float2 hitUv = screen.xy;
			[unroll]
			for (int j = 0; j < REFINE_STEP_COUNT; j++)
			{
				const float middleDistance = (nearDistance + farDistance) * 0.5f;
				const float3 middle = ProjectToScreen(origin + direction * middleDistance);
				const float middleScene = LinearizeDepth(g_depth.SampleLevel(g_pointClamp, middle.xy, 0).r);
				if (middle.z > middleScene)
				{
					farDistance = middleDistance;
					hitUv = middle.xy;
				}
				else
				{
					nearDistance = middleDistance;
				}
			}
			return float4(hitUv, farDistance, 1.0f);
		}

		previousDistance = rayDistance;
		stepLength *= STEP_GROWTH;
		rayDistance += stepLength;
		if (rayDistance > MAX_RAY_DISTANCE)
		{
			break;
		}
	}
	return float4(0.0f, 0.0f, 0.0f, 0.0f);
}

// 縺ｶ縺､縺九▲縺滓園縺ｮ濶ｲ繧偵√＊繧峨▽縺阪↓蠢懊§縺ｦ縺ｼ縺九＠縺ｦ隱ｭ繧縲ゆｸｭ蠢・→縲√∪繧上ｊ4縺区園縺ｮ蟷ｳ蝮・
float3 SampleHitColor(float2 hitUv, float blurUv, float angle)
{
	float3 sum = ClampLuminance(g_color.SampleLevel(g_linearClamp, hitUv, 0).rgb, MAX_HIT_LUMINANCE) * 2.0f;
	[unroll]
	for (int i = 0; i < 4; i++)
	{
		const float tapAngle = angle + i * (PI * 0.5f);
		const float2 offset = float2(cos(tapAngle), sin(tapAngle)) * blurUv;
		sum += ClampLuminance(g_color.SampleLevel(g_linearClamp, hitUv + offset, 0).rgb, MAX_HIT_LUMINANCE);
	}
	return sum / 6.0f;
}

// 蜿榊ｰ・・蜷代″縺檎せ蜈画ｺ舌・霑代￥繧帝壹ｋ縺ｻ縺ｩ縲√◎縺ｮ蜈峨・濶ｲ繧定ｿ斐☆・亥・繧狗黄縺ｮ縲√⊂繧・￠縺滓丐繧願ｾｼ縺ｿ・・
float3 ReflectPointLights(float3 origin, float3 normal, float3 direction, float roughness)
{
	float3 sum = 0.0f;
	const float spread = LIGHT_SPREAD_BASE + roughness * roughness * LIGHT_SPREAD_ROUGH;
	const int lightCount = (int)g_misc.z;
	for (int i = 0; i < lightCount; i++)
	{
		const float3 toLight = g_lightPosRadius[i].xyz - origin;
		const float alongRay = dot(toLight, direction);
		// 蜿榊ｰ・・蜷代″縺ｮ蠕後ｍ縺ｫ縺ゅｋ蜈峨→縲・擇縺ｮ陬丞・縺ｫ縺ゅｋ蜈峨・譏繧峨↑縺・
		if (alongRay <= 0.0f || dot(toLight, normal) <= 0.0f)
		{
			continue;
		}

		// 蜿榊ｰ・・蜷代″縺九ｉ縲∝・縺ｾ縺ｧ縺ｩ繧後□縺大､悶ｌ縺ｦ縺・ｋ縺具ｼ郁ｧ貞ｺｦ・・
		const float missAngle = length(toLight - direction * alongRay) / alongRay;
		// 蜈峨ｋ迚ｩ縺ｮ隕九°縺代・螟ｧ縺阪＆縲る□縺・⊇縺ｩ蟆上＆縺乗丐繧・
		const float emitterAngle = LIGHT_EMITTER_RADIUS / alongRay;
		const float width2 = spread * spread + emitterAngle * emitterAngle;
		// 蠎・′繧九⊇縺ｩ縲∝酔縺伜・縺悟ｺ・＞謇縺ｫ謨｣繧峨・繧九・縺ｧ縲・轤ｹ縺ゅ◆繧翫・證励￥縺ｪ繧・
		const float peak = emitterAngle * emitterAngle / width2;
		const float shape = exp(-missAngle * missAngle / width2);
		sum += ClampLuminance(g_lightColor[i].rgb * peak, LIGHT_MAX_LUMINANCE) * shape;
	}
	return sum;
}

// 半分の大きさの SSAO を、奥行きを見ながら拡大して読む。Lighting.hlsl の同じ名前の関数と、まったく同じ中身にすること
// （光の計算が使ったくぼみの暗さと、ここで使う値がずれると、空を引く量がまた合わなくなる）
float SampleAmbientOcclusion(float2 uv, float distanceHere)
{
	float occlusionWidth;
	float occlusionHeight;
	g_ambientOcclusion.GetDimensions(occlusionWidth, occlusionHeight);
	const float2 occlusionTexel = 1.0f / float2(occlusionWidth, occlusionHeight);
	const float2 occlusionPixel = uv / occlusionTexel - 0.5f;
	const float2 basePixel = floor(occlusionPixel);
	const float2 fraction = occlusionPixel - basePixel;

	float occlusion = 0.0f;
	float totalWeight = 0.0f;
	[unroll]
	for (int y = 0; y <= 1; y++)
	{
		[unroll]
		for (int x = 0; x <= 1; x++)
		{
			const float2 sampleUv = (basePixel + float2(x, y) + 0.5f) * occlusionTexel;
			// SSAO を計算したときに、その半分の大きさのピクセルで読んだのと同じ奥行き
			const float sampleDepth = g_depth.SampleLevel(g_pointClamp, sampleUv, 0).r;
			const float sampleDistance = length(ReconstructWorldPosition(sampleUv, sampleDepth) - g_cameraPos.xyz);
			const float bilinear = (x == 0 ? 1.0f - fraction.x : fraction.x) * (y == 0 ? 1.0f - fraction.y : fraction.y);
			const float depthDifference = abs(sampleDistance - distanceHere) / max(distanceHere, 1.0f);
			const float weight = bilinear * exp(-depthDifference * AMBIENT_OCCLUSION_DEPTH_SHARPNESS * AMBIENT_OCCLUSION_DEPTH_SHARPNESS) + 1.0e-4f;
			occlusion += g_ambientOcclusion.SampleLevel(g_pointClamp, sampleUv, 0).r * weight;
			totalWeight += weight;
		}
	}
	return occlusion / totalWeight;
}

float4 PSMain(FullscreenOutput input) : SV_Target
{
	// a は後のパスが使う値なので、そのまま渡す
	const float4 sceneSample = g_color.SampleLevel(g_pointClamp, input.uv, 0);
	const float3 sceneColor = sceneSample.rgb;
	const float depth = g_depth.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float4 normalRoughness = g_normalRoughness.SampleLevel(g_pointClamp, input.uv, 0);
	const float roughness = normalRoughness.a;

	// 遨ｺ縺ｨ縲√＊繧峨＊繧峨・髱｢縺ｯ縲∽ｽ輔ｂ縺励↑縺・ｼ医⊇縺ｨ繧薙←縺ｮ繝斐け繧ｻ繝ｫ縺ｯ縺薙％縺ｧ邨ゅｏ繧九・縺ｧ縲・溘＆縺ｫ繧ょ柑縺擾ｼ・
	if (depth >= 1.0f || roughness >= ROUGHNESS_CUTOFF)
	{
		return sceneSample;
	}

	const float3 worldPosition = ReconstructWorldPosition(input.uv, depth);
	const float3 normal = normalize(normalRoughness.xyz);
	const float3 viewRay = normalize(worldPosition - g_cameraPos.xyz);
	const float3 viewDirection = -viewRay;
	const float nDotV = saturate(dot(normal, viewDirection));
	const float3 direction = reflect(viewRay, normal);

	// 譏繧願ｾｼ縺ｿ縺ｮ蠑ｷ縺輔よｵ・＞隗貞ｺｦ縺ｻ縺ｩ蠑ｷ縺・ｼ医ヵ繝ｬ繝阪Ν・峨・縺悶ｉ縺､縺上⊇縺ｩ蠑ｱ縺・
	const float4 albedoMetallic = g_albedoMetallic.SampleLevel(g_pointClamp, input.uv, 0);
	const float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), albedoMetallic.rgb, albedoMetallic.a);
	const float roughnessFade = smoothstep(ROUGHNESS_CUTOFF, ROUGHNESS_FULL, roughness);
	// 空の映り込みの強さ・空の画像のぼけ具合は、光の計算と同じ下限で切ったざらつきで出す（引く量を、足した量とそろえるため）
	const float brdfRoughness = clamp(roughness, MIN_ROUGHNESS, 1.0f);
	const float brdfNDotV = max(dot(normal, viewDirection), 0.0001f);
	const float3 specularWeight = EnvironmentBrdf(f0, brdfRoughness, brdfNDotV) * roughnessFade;

	// 映り込みのくぼみの暗さ。光の計算（Lighting.hlsl の PSMain）とまったく同じ式で出す。
	// 光の計算は、空の映り込みにこれを掛けて足しているので、引くときも同じだけ掛けないと、くぼみ（継ぎ目・壁ぎわ・足元）で引きすぎて黒く沈む
	const float screenOcclusion = SampleAmbientOcclusion(input.uv, length(worldPosition - g_cameraPos.xyz));
	const float occlusion = g_emissiveOcclusion.SampleLevel(g_pointClamp, input.uv, 0).a * screenOcclusion;
	const float specularOcclusion = saturate(pow(abs(brdfNDotV + occlusion), exp2(-16.0f * brdfRoughness - 1.0f)) - 1.0f + occlusion);

	// 髴ｧ縲ょ・縺ｮ險育ｮ励→蜷後§蠑上〒縲・□縺上・蠎翫・譏繧願ｾｼ縺ｿ縺ｯ髴ｧ縺ｫ豐医ａ繧・
	const float distanceToCamera = length(worldPosition - g_cameraPos.xyz);
	const float fogAmount = (1.0f - exp(-max(distanceToCamera - g_fogParams.z, 0.0f) * g_fogParams.x))
		* exp(-max(worldPosition.y, 0.0f) * g_fogParams.y);
	const float fogKeep = 1.0f - saturate(fogAmount);

	// --- 1. 繝ｬ繧､繝槭・繝・---
	const float jitter = InterleavedGradientNoiseForScene(input.svPosition.xy, input.uv);
	const float3 origin = worldPosition + normal * START_OFFSET;
	const float4 hit = MarchRay(origin, direction, jitter);

	float3 traced = 0.0f;
	float confidence = 0.0f;
	if (hit.w > 0.0f)
	{
		// 縺ｶ縺､縺九▲縺滄擇縺後∝・邱壹→蜷後§蜷代″繧貞髄縺・※縺・ｋ・育黄縺ｮ陬丞・縺ｫ蠖薙◆縺｣縺滂ｼ峨↑繧我ｿ｡縺倥↑縺・
		const float3 hitNormal = normalize(g_normalRoughness.SampleLevel(g_pointClamp, hit.xy, 0).xyz);
		const float backFace = smoothstep(0.35f, 0.0f, dot(hitNormal, direction));
		// 繧ｫ繝｡繝ｩ縺ｮ縺ｻ縺・∈謌ｻ縺｣縺ｦ縺上ｋ蜈臥ｷ壹・縲∫黄縺ｮ陬丞・・育判髱｢縺ｫ譏縺｣縺ｦ縺・↑縺・園・峨↓蠖薙◆繧翫ｄ縺吶＞縺ｮ縺ｧ蠑ｱ繧√ｋ
		const float towardCamera = smoothstep(0.75f, 0.25f, dot(direction, viewDirection));
		// 驕縺上∪縺ｧ騾ｲ繧薙□蠖薙◆繧翫⊇縺ｩ縲√≠繧・＠縺・・縺ｧ蠑ｱ繧√ｋ
		const float distanceFade = 1.0f - smoothstep(MAX_RAY_DISTANCE * 0.6f, MAX_RAY_DISTANCE, hit.z);
		confidence = ScreenEdgeFade(hit.xy) * backFace * towardCamera * distanceFade;

		// 縺悶ｉ縺､縺上⊇縺ｩ縲・ｲ繧薙□霍晞屬縺碁聞縺・⊇縺ｩ縲∵丐繧願ｾｼ縺ｿ縺ｯ縺ｼ縺代ｋ
		const float hitViewDistance = max(ProjectToScreen(origin + direction * hit.z).z, 0.1f);
		const float blurWorld = hit.z * roughness * BLUR_SPREAD;
		const float blurUv = min(blurWorld * g_proj._22 * 0.5f / hitViewDistance, MAX_BLUR_UV);
		traced = SampleHitColor(hit.xy, blurUv, jitter * PI);
	}

	// 蜈峨・險育ｮ励・縲∫ｩｺ縺ｮ譏繧願ｾｼ縺ｿ繧偵ｂ縺・ｶｳ縺励※縺・ｋ縲ゅ・縺､縺九▲縺滓園縺ｯ縲√◎縺ｮ遨ｺ繧偵√・縺､縺九▲縺溽黄縺ｮ濶ｲ縺ｫ蟾ｮ縺玲崛縺医ｋ
	const float mipCount = g_misc.w;
	// 光の計算が足したのは「空 × 強さ × 映り込みのくぼみの暗さ」なので、引く量にも、くぼみの暗さを掛ける
	const float3 skyReflection = g_skyCube.SampleLevel(g_linearClamp, direction, brdfRoughness * (mipCount - 2.0f)).rgb * specularOcclusion;
	// 蠑ｷ縺輔ｒ謗帙￠繧九・縺ｯ縲√・縺､縺九▲縺溽黄縺ｮ濶ｲ縺縺代らｩｺ縺ｯ蜈峨・險育ｮ励′1蝗槭・繧楢ｶｳ縺励※縺・ｋ縺ｮ縺ｧ縲√■繧・≧縺ｩ1蝗槭・繧薙□縺大ｼ輔￥
	// ・亥ｼｷ縺輔ｒ遨ｺ縺ｫ繧よ寺縺代ｋ縺ｨ縲∝ｼ輔″縺吶℃縺ｦ蠎翫′鮟偵￥縺ｪ繧翫∝・縺ｮ險育ｮ励′雜ｳ縺励◆轤ｹ蜈画ｺ舌・縺､繧・∪縺ｧ豸医∴縺ｦ縺励∪縺・ｼ・
	float3 added = (traced * g_passParams0.x - skyReflection) * confidence;

	// --- 2. 轤ｹ蜈画ｺ舌・譏繧願ｾｼ縺ｿ縲ゅΞ繧､繝槭・繝√〒迚ｩ縺ｫ蠖薙◆縺｣縺滓園縺ｯ縲√◎縺ｮ迚ｩ縺悟・繧帝國縺励※縺・ｋ縺ｮ縺ｧ蠑ｱ繧√ｋ ---
	added += ReflectPointLights(origin, normal, direction, roughness) * (1.0f - confidence) * g_passParams0.y;

	const float3 result = sceneColor + added * specularWeight * fogKeep;
	return float4(max(result, 0.0f), sceneSample.a);
}
