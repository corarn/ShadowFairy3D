// 映り込み（スクリーンスペース・リフレクション）。ぬれた石畳・水たまり・水面に、まわりの景色（水晶・ランタン・光るもの）を映す。
// 光の計算（Lighting.hlsl）は、空の画像しか映していない。ここで、画面に映っている物そのものを、つるつるの面に映し込む。
//
// やり方は 2 つを組み合わせる。
//  1. レイマーチ（光線を少しずつ進めて、奥行きの画像とぶつかる所を探す）。ぶつかった所の色を、今の絵から読む。
//     水晶・ランタン・手すり・猫など「奥行きを書く物」が映る。
//  2. 点光源の映り込み。リング・弾・ランタンの火などの「光るもの」は奥行きを書かないので、1 ではぶつからない。
//     そこで、反射の向きが点光源のすぐ近くを通るほど、その光の色を足す（ぬれた道に街灯が縦長に映る、あの見え方になる）。
#include "Common.hlsli"

// FullscreenDrawer::SetPassConstants で渡す数値
//   g_passParams0.x = 映り込みの強さ（1 = 物理的に正しい強さ）
//   g_passParams0.y = 点光源の映り込みの強さ
//   g_passParams0.z = 映画らしさ（0 = 遊んでいる最中、1 = タイトルやカットシーン）
cbuffer PassConstants : register(b2)
{
	float4 g_passParams0;
	float4 g_passParams1;
};

// 今の絵（HDR）
Texture2D g_color : register(t0);
// 奥行き（0 = 手前、1 = いちばん奥）
Texture2D g_depth : register(t1);
// rgb = 面の向き、a = ざらつき
Texture2D g_normalRoughness : register(t2);
// rgb = 表面の色、a = 金属っぽさ
Texture2D g_albedoMetallic : register(t3);
// 空の画像（光の計算が足した空の映り込みを、ぶつかった所だけ差し替えるために読む）
TextureCube g_skyCube : register(t4);
// 映り込みのくぼみの暗さ（specularOcclusion）。光の計算（Lighting.hlsl の PSMain）が 2 枚目の描き込み先に出した値（R32_FLOAT）。
// 光の計算は、空の映り込みにこれを掛けて足しているので、引くときも同じ値を掛ける。同じ式をここで計算し直さない
Texture2D g_specularOcclusion : register(t5);
// 敵の予告で床を暗くする量（0～1。SceneRenderer の m_zoneShade）。予告が無いフレームは付いていない（読むと 0 = 暗くしない）。
// 光の計算が足した空の映り込みは、この後で予告の暗さを掛けられているので、引く量にも同じ明るさを掛ける
Texture2D<float> g_zoneShade : register(t6);

// 光の計算（Lighting.hlsl）と同じ、ざらつきの下限。ここで切らないと、つるつるの面で引く空の量が光の計算と合わない
static const float MIN_ROUGHNESS = 0.045f;

// --- レイマーチの設定 ---
// （歩数は 28 → 16 に減らし、届く距離（約 13m）が変わらないよう、1 歩ごとの伸びを 1.13 → 1.31 倍にした。1080p で約 0.2 ms 軽くなる）
static const int MARCH_STEP_COUNT = 16;			// 光線を進める回数
static const int REFINE_STEP_COUNT = 6;			// ぶつかった後、二分探索で場所を絞る回数
static const float FIRST_STEP_LENGTH = 0.06f;	// 最初の 1 歩（m）。近くの物（猫の足元）を取りこぼさないよう短くする
static const float STEP_GROWTH = 1.31f;			// 1 歩ごとに歩幅を何倍にするか。遠くは大まかでよいので、歩数を節約できる
static const float MAX_RAY_DISTANCE = 16.0f;	// これより遠くは探さない（m）
static const float START_OFFSET = 0.03f;		// 出発点を面から浮かせる量（m）。自分自身にぶつかるのを防ぐ
static const float BASE_THICKNESS = 0.35f;		// 「ぶつかった」とみなす、奥行きの差の最大（m）。これより厚い差は「物の後ろを通った」とみなす

// --- 映すかどうか・どれだけ映すか ---
static const float ROUGHNESS_FULL = 0.2f;		// これよりつるつるなら、映り込みをそのまま使う
static const float ROUGHNESS_CUTOFF = 0.75f;	// これよりざらざらなら、映さない（ざらざらの面は空の映り込みだけで足りる）
static const float EDGE_FADE_WIDTH = 0.12f;		// 画面のふちで、映り込みを消していく幅（画面の割合）
static const float MAX_HIT_LUMINANCE = 6.0f;	// 映す色の明るさの上限。とても明るい 1 点が、ちらつく白い点にならないように
static const float BLUR_SPREAD = 0.35f;			// ざらつき 1 のとき、映り込みが広がる角度（ラジアン）
static const float MAX_BLUR_UV = 0.025f;		// ぼかしの半径の上限（画面の割合）

// --- 点光源の映り込み ---
static const float LIGHT_EMITTER_RADIUS = 0.12f;	// 光る物の大きさ（m）。リングや弾の、光っている芯の太さくらい
static const float LIGHT_SPREAD_BASE = 0.015f;		// 鏡でも残る、映り込みの広がり（ラジアン）。水面のさざ波のぶん
static const float LIGHT_SPREAD_ROUGH = 0.3f;		// ざらつきに比例して増える広がり（ラジアン）
static const float LIGHT_MAX_LUMINANCE = 4.0f;		// 1 つの光の映り込みの明るさの上限。床が白くならないように

// 奥行きの画像の値（0～1）を、カメラからの前向きの距離（m）に直す。透視の行列の逆算
float LinearizeDepth(float depth)
{
	return g_proj._43 / (depth - g_proj._33);
}

// 3D の位置を、画面の位置（0～1）とカメラからの前向きの距離に直す
float3 ProjectToScreen(float3 worldPosition)
{
	const float4 clip = mul(float4(worldPosition, 1.0f), g_viewProj);
	const float2 ndc = clip.xy / clip.w;
	return float3(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f, clip.w);
}

// 画面のふちに近いほど 0 に近づく。急に切れないよう、なめらかに消す
float ScreenEdgeFade(float2 uv)
{
	const float2 distanceToEdge = min(uv, 1.0f - uv);
	const float2 fade = saturate(distanceToEdge / EDGE_FADE_WIDTH);
	return smoothstep(0.0f, 1.0f, fade.x * fade.y);
}

// まわりの空からの映り込みの強さ（Lighting.hlsl と同じ式。光の計算と同じ強さで映すため）
float3 EnvironmentBrdf(float3 f0, float roughness, float nDotV)
{
	const float4 c0 = float4(-1.0f, -0.0275f, -0.572f, 0.022f);
	const float4 c1 = float4(1.0f, 0.0425f, 1.04f, -0.04f);
	const float4 r = roughness * c0 + c1;
	const float a004 = min(r.x * r.x, exp2(-9.28f * nDotV)) * r.x + r.y;
	const float2 scaleBias = float2(-1.04f, 1.04f) * a004 + r.zw;
	return f0 * scaleBias.x + scaleBias.y;
}

// 明るすぎる色を、色合いを保ったまま上限まで下げる
float3 ClampLuminance(float3 color, float maxLuminance)
{
	const float luminance = Luminance(color);
	return color * (maxLuminance / max(luminance, maxLuminance));
}

// 光線を進めて、奥行きの画像とぶつかる所を探す。
// 戻り値：xy = ぶつかった画面の位置、z = 光線が進んだ距離（m）、w = ぶつかったら 1、外れたら 0
float4 MarchRay(float3 origin, float3 direction, float jitter)
{
	float previousDistance = 0.0f;
	float stepLength = FIRST_STEP_LENGTH;
	// 歩く位置をピクセルごとに少しずらす。歩幅の縞模様を、目立たない細かいざらつきに変える
	float rayDistance = stepLength * (0.5f + jitter);

	[loop]
	for (int i = 0; i < MARCH_STEP_COUNT; i++)
	{
		const float3 screen = ProjectToScreen(origin + direction * rayDistance);
		// 画面の外・カメラの後ろへ出たら、もう探せない
		if (screen.z <= 0.0f || any(screen.xy < 0.0f) || any(screen.xy > 1.0f))
		{
			break;
		}

		const float sceneDistance = LinearizeDepth(g_depth.SampleLevel(g_pointClamp, screen.xy, 0).r);
		const float behind = screen.z - sceneDistance;
		// 光線が物の後ろへ入った。ただし差が厚すぎるなら、物の手前を通り抜けて、その奥へ回っただけ
		if (behind > 0.0f && behind < BASE_THICKNESS + stepLength * 1.5f)
		{
			// 二分探索：1 つ前の歩（物の手前）と今の歩（物の後ろ）の間を、半分ずつ絞る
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

// ぶつかった所の色を、ざらつきに応じてぼかして読む。中心と、まわり 4 か所の平均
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

// 反射の向きが点光源の近くを通るほど、その光の色を返す（光る物の、ぼやけた映り込み）
float3 ReflectPointLights(float3 origin, float3 normal, float3 direction, float roughness)
{
	float3 sum = 0.0f;
	const float spread = LIGHT_SPREAD_BASE + roughness * roughness * LIGHT_SPREAD_ROUGH;
	const int lightCount = (int)g_misc.z;
	for (int i = 0; i < lightCount; i++)
	{
		const float3 toLight = g_lightPosRadius[i].xyz - origin;
		const float alongRay = dot(toLight, direction);
		// 反射の向きの後ろにある光と、面の裏側にある光は映らない
		if (alongRay <= 0.0f || dot(toLight, normal) <= 0.0f)
		{
			continue;
		}

		// 反射の向きから、光までどれだけ外れているか（角度）
		const float missAngle = length(toLight - direction * alongRay) / alongRay;
		// 光る物の見かけの大きさ。遠いほど小さく映る
		const float emitterAngle = LIGHT_EMITTER_RADIUS / alongRay;
		const float width2 = spread * spread + emitterAngle * emitterAngle;
		// 広がるほど、同じ光が広い所に散らばるので、1 点あたりは暗くなる
		const float peak = emitterAngle * emitterAngle / width2;
		const float shape = exp(-missAngle * missAngle / width2);
		sum += ClampLuminance(g_lightColor[i].rgb * peak, LIGHT_MAX_LUMINANCE) * shape;
	}
	return sum;
}

// ---------- 2 段に分けて描く ----------
// 1. PSTrace  : 画面の縦横半分の大きさで、光線をたどった色と点光源の映り込み（足す色）と「信じる度合い」を求める（重いのはここ）
// 2. PSMain   : 画面の大きさで、半分の大きさの結果を奥行きを見ながら拡大し、空の映り込みを差し替えて足す
// 映り込みは、ざらつきに応じてもともとぼかしてあり、TAA でもならされるので、半分の大きさでも形は保たれる（少しやわらかくなる）。
// 強さ（フレネル）・引く空の量は、画面の大きさのピクセルごとに計算するので、光の計算が足した空とずれない

// 半分の大きさの結果（PSTrace が描き、PSMain が読む）。
//   rgb = ぶつかった物の色 × 信じる度合い × 強さ ＋ 点光源の映り込み ×（1 − 信じる度合い）× 強さ（空を引く前の、足す色）
//   a   = 信じる度合い（映さないピクセルは -1）
Texture2D g_traced : register(t7);

// PSTrace で、映さないピクセル（空・ざらざらの面）に入れる印。拡大するときに、まわりの映すピクセルだけを使う
static const float TRACE_INVALID = -1.0f;

// 半分の大きさの結果を拡大するときに、奥行きの差をどれだけ厳しく見るか（大きいほど、物の輪郭で映り込みがにじまない）
static const float TRACE_DEPTH_SHARPNESS = 6.0f;

// 映り込みを計算するピクセルか（空と、ざらざらの面は計算しない）
bool IsReflectiveSurface(float depth, float roughness)
{
	return depth < 1.0f && roughness < ROUGHNESS_CUTOFF;
}

// 面の上の、光線の出発点と反射の向き（PSTrace と PSMain で同じ式にする）。
// ここは、ずらし込みのまま逆算する（ReconstructSceneWorldPosition にしない）。光線をたどる MarchRay は、ずらし込みの g_viewProj で
// 画面へ戻して奥行きと比べるので、出発点も同じずらし込みの空間で求めないと、動く物の上で、出発点の自分の面に毎フレーム違う量でぶつかり、
// かえってちらつく（ロビーの猫の上で、ちらつくピクセルが 0.04% → 0.14% に増えた）
void GetReflectionRay(float2 uv, float depth, float3 normal, out float3 worldPosition, out float3 viewRay, out float3 direction)
{
	worldPosition = ReconstructWorldPosition(uv, depth);
	viewRay = normalize(worldPosition - g_cameraPos.xyz);
	direction = reflect(viewRay, normal);
}

// 1. 半分の大きさで、光線をたどる。uv は半分の大きさのピクセルの中心で、画面の大きさの画像を点で読む（PSMain の拡大でも同じ uv で奥行きを読む）
float4 PSTrace(FullscreenOutput input) : SV_Target
{
	const float depth = g_depth.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float4 normalRoughness = g_normalRoughness.SampleLevel(g_pointClamp, input.uv, 0);
	const float roughness = normalRoughness.a;
	if (!IsReflectiveSurface(depth, roughness))
	{
		return float4(0.0f, 0.0f, 0.0f, TRACE_INVALID);
	}

	const float3 normal = SafeNormalize(normalRoughness.xyz);
	float3 worldPosition;
	float3 viewRay;
	float3 direction;
	GetReflectionRay(input.uv, depth, normal, worldPosition, viewRay, direction);
	const float3 viewDirection = -viewRay;

	const float jitter = InterleavedGradientNoiseForScene(input.svPosition.xy, input.uv);
	const float3 origin = worldPosition + normal * START_OFFSET;
	const float4 hit = MarchRay(origin, direction, jitter);

	// 点光源の映り込み（光るものは奥行きを書かないので、レイマーチではぶつからない。ReflectPointLights）。
	// 光の数だけ繰り返す重い計算なので、光線たどりと一緒に半分の大きさで計算する
	const float3 pointLights = ReflectPointLights(origin, normal, direction, roughness) * g_passParams0.y;
	if (hit.w <= 0.0f)
	{
		return float4(pointLights, 0.0f);
	}

	// ぶつかった面が、光線と同じ向きを向いている（物の裏側に当たった）なら信じない
	const float3 hitNormal = SafeNormalize(g_normalRoughness.SampleLevel(g_pointClamp, hit.xy, 0).xyz);
	const float backFace = smoothstep(0.35f, 0.0f, dot(hitNormal, direction));
	// カメラのほうへ戻ってくる光線は、物の裏側（画面に映っていない所）に当たりやすいので弱める
	const float towardCamera = smoothstep(0.75f, 0.25f, dot(direction, viewDirection));
	// 遠くまで進んだ当たりほど、あやしいので弱める
	const float distanceFade = 1.0f - smoothstep(MAX_RAY_DISTANCE * 0.6f, MAX_RAY_DISTANCE, hit.z);
	const float confidence = ScreenEdgeFade(hit.xy) * backFace * towardCamera * distanceFade;

	// ざらつくほど、進んだ距離が長いほど、映り込みはぼける
	const float hitViewDistance = max(ProjectToScreen(origin + direction * hit.z).z, 0.1f);
	const float blurWorld = hit.z * roughness * BLUR_SPREAD;
	const float blurUv = min(blurWorld * g_proj._22 * 0.5f / hitViewDistance, MAX_BLUR_UV);
	const float3 traced = SampleHitColor(hit.xy, blurUv, jitter * PI);
	// レイマーチで物に当たった所は、その物が光を隠しているので、点光源の映り込みを弱める
	return float4(traced * confidence * g_passParams0.x + pointLights * (1.0f - confidence), confidence);
}

// 半分の大きさの結果を、近い 4 ピクセルから「位置の近さ × 奥行きの近さ」で混ぜて読む（映さないピクセルは混ぜない）。
// rgb = 足す色（g_traced と同じ）、a = 信じる度合い。halfTexel は、半分の大きさの画像の 1 ピクセルの大きさ（uv）
float4 SampleTracedUpsampled(float2 uv, float2 halfTexel, float viewDepthHere)
{
	const float2 halfPixel = uv / halfTexel - 0.5f;
	const float2 basePixel = floor(halfPixel);
	const float2 fraction = halfPixel - basePixel;

	float4 sum = 0.0f;
	float totalWeight = 0.0f;
	[unroll]
	for (int y = 0; y <= 1; y++)
	{
		[unroll]
		for (int x = 0; x <= 1; x++)
		{
			const float2 sampleUv = (basePixel + float2(x, y) + 0.5f) * halfTexel;
			const float4 traced = g_traced.SampleLevel(g_pointClamp, sampleUv, 0);
			// PSTrace が、その半分の大きさのピクセルで読んだのと同じ奥行き
			const float sampleViewDepth = LinearizeDepth(g_depth.SampleLevel(g_pointClamp, sampleUv, 0).r);
			const float bilinear = (x == 0 ? 1.0f - fraction.x : fraction.x) * (y == 0 ? 1.0f - fraction.y : fraction.y);
			const float depthDifference = abs(sampleViewDepth - viewDepthHere) / max(viewDepthHere, 1.0f);
			const float isValid = (traced.a >= 0.0f) ? 1.0f : 0.0f;
			const float weight = bilinear * exp(-depthDifference * TRACE_DEPTH_SHARPNESS * TRACE_DEPTH_SHARPNESS) * isValid;
			sum += traced * weight;
			totalWeight += weight;
		}
	}
	return (totalWeight > 1.0e-4f) ? sum / totalWeight : float4(0.0f, 0.0f, 0.0f, 0.0f);
}

// 2. 画面の大きさで、映り込みを今の絵に足す（g_passParams1.xy = 半分の大きさの画像の 1 ピクセルの大きさ）
float4 PSMain(FullscreenOutput input) : SV_Target
{
	// a は後のパスが使う値なので、そのまま渡す
	const float4 sceneSample = g_color.SampleLevel(g_pointClamp, input.uv, 0);
	const float3 sceneColor = sceneSample.rgb;
	const float depth = g_depth.SampleLevel(g_pointClamp, input.uv, 0).r;
	const float4 normalRoughness = g_normalRoughness.SampleLevel(g_pointClamp, input.uv, 0);
	const float roughness = normalRoughness.a;

	// 空と、ざらざらの面は、何もしない（ほとんどのピクセルはここで終わるので、速さにも効く）
	if (!IsReflectiveSurface(depth, roughness))
	{
		return sceneSample;
	}

	const float3 normal = SafeNormalize(normalRoughness.xyz);
	float3 worldPosition;
	float3 viewRay;
	float3 direction;
	GetReflectionRay(input.uv, depth, normal, worldPosition, viewRay, direction);
	const float3 viewDirection = -viewRay;

	// 映り込みの強さ。浅い角度ほど強い（フレネル）。ざらつくほど弱い
	const float4 albedoMetallic = g_albedoMetallic.SampleLevel(g_pointClamp, input.uv, 0);
	const float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), albedoMetallic.rgb, albedoMetallic.a);
	const float roughnessFade = smoothstep(ROUGHNESS_CUTOFF, ROUGHNESS_FULL, roughness);
	// 空の映り込みの強さ・空の画像のぼけ具合は、光の計算と同じ下限で切ったざらつきで出す（引く量を、足した量とそろえるため）
	const float brdfRoughness = clamp(roughness, MIN_ROUGHNESS, 1.0f);
	const float brdfNDotV = max(dot(normal, viewDirection), 0.0001f);
	const float3 specularWeight = EnvironmentBrdf(f0, brdfRoughness, brdfNDotV) * roughnessFade;

	// 映り込みのくぼみの暗さ。光の計算（Lighting.hlsl の PSMain）とまったく同じ値を使う。
	// 光の計算は、空の映り込みにこれを掛けて足しているので、引くときも同じだけ掛けないと、くぼみ（継ぎ目・壁ぎわ・足元）で引きすぎて黒く沈む
	const float specularOcclusion = g_specularOcclusion.Load(int3(input.svPosition.xy, 0)).r;

	// 霧。光の計算と同じ式で、遠くの床の映り込みは霧に沈める
	const float distanceToCamera = length(worldPosition - g_cameraPos.xyz);
	const float fogAmount = (1.0f - exp(-max(distanceToCamera - g_fogParams.z, 0.0f) * g_fogParams.x))
		* exp(-max(worldPosition.y, 0.0f) * g_fogParams.y);
	const float fogKeep = 1.0f - saturate(fogAmount);

	// --- 1. レイマーチの結果（半分の大きさ）を拡大して読む ---
	const float4 traced = SampleTracedUpsampled(input.uv, g_passParams1.xy, LinearizeDepth(depth));
	const float confidence = traced.a;

	// 光の計算は、空の映り込みをもう足している。ぶつかった所は、その空を、ぶつかった物の色に差し替える
	const float mipCount = g_misc.w;
	// 光の計算が足したのは「空 × 強さ × 映り込みのくぼみの暗さ」（その後で予告の暗さも掛かっている）なので、引く量にも同じものを掛ける
	const float3 skyReflection = g_skyCube.SampleLevel(g_linearClamp, direction, brdfRoughness * (mipCount - 2.0f)).rgb * specularOcclusion
		* ZoneShadeFactor(g_zoneShade.Load(int3(input.svPosition.xy, 0)));
	// 強さを掛けるのは、ぶつかった物の色だけ。空は光の計算が 1 回ぶん足しているので、ちょうど 1 回ぶんだけ引く
	// （強さを空にも掛けると、引きすぎて床が黒くなり、光の計算が足した点光源のつやまで消えてしまう）
	// （点光源の映り込みは、PSTrace が足す色に入れてある）
	const float3 added = traced.rgb - skyReflection * confidence;

	const float3 result = sceneColor + added * specularWeight * fogKeep;
	return float4(max(result, 0.0f), sceneSample.a);
}
