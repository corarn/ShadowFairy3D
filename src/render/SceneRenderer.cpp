#include "render/SceneRenderer.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <iostream>
#include "core/FrameTimer.h"

using namespace DirectX;

namespace
{
	const char* FULLSCREEN_SHADER_FILE = "Fullscreen.hlsl";
	const char* MESH_SHADER_FILE = "Mesh.hlsl";
	const char* LIGHTING_SHADER_FILE = "Lighting.hlsl";
	const char* AMBIENT_OCCLUSION_SHADER_FILE = "AmbientOcclusion.hlsl";
	const char* POST_SHADER_FILE = "Post.hlsl";
	const char* SKY_BAKE_SHADER_FILE = "SkyBake.hlsl";

	// スライムは頂点シェーダー（AnimatePosition）で縦に最大 7%・横に 0.03 揺れるので、包む球をそのぶん大きく見積もる
	constexpr float SLIME_BOUNDS_SCALE = 1.15f;
	constexpr float SLIME_BOUNDS_MARGIN = 0.05f;

	// 猫とボスはどちらも毛の材質で、textureScale で描き方を分けている（猫 = 1、ボス = 2。BossView の BOSS_FUR_STYLE）。
	// これより小さければ猫の体とみなす
	constexpr float CAT_FUR_STYLE_LIMIT = 1.5f;

	// 真下の丸い影の元にする物か。生き物の体（毛・スライム）だけにする。
	// リング・合体のかけら・チーズ・金の飾り・羽は元にしない（丸い影は「キャラクターの真下はここ」を示すためのもので、
	// リングが猫へ戻るたびに猫の影とまとまって、中心と大きさが跳んでいた）
	bool IsGroundBlobSource(const DrawItem& item)
	{
		return item.material.kind == MaterialKind::Fur || item.material.kind == MaterialKind::Slime;
	}

	// 猫（合体した猫も含む）の体か。猫の体の包む球は、頭・しっぽ・羽まで全部を包んでいる
	bool IsCatBody(const DrawItem& item)
	{
		return item.material.kind == MaterialKind::Fur && item.material.textureScale < CAT_FUR_STYLE_LIMIT;
	}

	// 丸い影を描く高さか（床に座っている物・高すぎる物は、光の計算で描かれないので作らない）
	bool IsGroundBlobHeight(float bottomY)
	{
		const float heightAboveFloor = bottomY - LightingSettings::GROUND_BLOB_FLOOR_HEIGHT;
		return heightAboveFloor >= -LightingSettings::GROUND_BLOB_BELOW_FLOOR_LIMIT
			&& heightAboveFloor <= LightingSettings::GROUND_BLOB_ABOVE_FLOOR_LIMIT;
	}

	// 真上から見た範囲（xz の最小・最大）と体のいちばん下から、丸い影 1 つ（x, z = 中心, y = いちばん下, w = 半径）を作る
	XMFLOAT4 MakeGroundBlob(float minX, float maxX, float minZ, float maxZ, float bottomY)
	{
		const float halfSize = std::max(maxX - minX, maxZ - minZ) * 0.5f;
		const float radius = std::clamp(halfSize * LightingSettings::GROUND_BLOB_RADIUS_SCALE,
			LightingSettings::GROUND_BLOB_MIN_RADIUS, LightingSettings::GROUND_BLOB_MAX_RADIUS);
		return XMFLOAT4((minX + maxX) * 0.5f, bottomY, (minZ + maxZ) * 0.5f, radius);
	}

	// 物の包む球を、置いた場所（ワールド）の座標へ直す。拡大縮小があれば、いちばん大きい拡大率を半径に掛ける
	BoundingSphere GetWorldBounds(const DrawItem& item)
	{
		BoundingSphere local = item.mesh->GetBounds();
		if (item.material.kind == MaterialKind::Slime)
		{
			local.Radius = local.Radius * SLIME_BOUNDS_SCALE + SLIME_BOUNDS_MARGIN;
		}
		BoundingSphere result;
		local.Transform(result, XMLoadFloat4x4(&item.world));
		return result;
	}
}

bool SceneRenderer::Initialize(ID3D11Device* device, ID3D11DeviceContext* context, ShaderLibrary* shaders, uint32_t width, uint32_t height)
{
	m_device = device;
	m_context = context;
	m_shaders = shaders;
	m_width = width;
	m_height = height;

	// 色は sRGB（画面用の明るさの並び）で持ち、向きや光の量は小数のまま持つ
	bool isCreated = true;
	isCreated &= m_albedoMetallic.Create(device, width, height, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
	isCreated &= m_normalRoughness.Create(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT);
	isCreated &= m_emissiveOcclusion.Create(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT);
	isCreated &= m_dynamicMask.Create(device, width, height, DXGI_FORMAT_R8_UNORM);
	isCreated &= m_depth.Create(device, width, height);
	isCreated &= m_shadowMap.Create(device, LightingSettings::SHADOW_MAP_SIZE, LightingSettings::SHADOW_MAP_SIZE);
	isCreated &= m_staticShadowMap.Create(device, LightingSettings::SHADOW_MAP_SIZE, LightingSettings::SHADOW_MAP_SIZE);
	isCreated &= m_characterShadowMap.Create(device, LightingSettings::CHARACTER_SHADOW_MAP_SIZE, LightingSettings::CHARACTER_SHADOW_MAP_SIZE);
	// 光の計算の 2 枚目の描き込み先（映り込みのくぼみの暗さ）。32bit の小数のまま渡して、映り込みが同じ値を使えるようにする
	isCreated &= m_specularOcclusion.Create(device, width, height, DXGI_FORMAT_R32_FLOAT);
	// 作り直したら、取っておいた動かない物の影は無いものとする
	m_hasStaticShadowMap = false;
	// SSAO は縦横半分の大きさで計算する。ぼんやりした暗さなので粗くても目立たず、計算するピクセルは 1/4 で済む
	// （フル HD では、ここが1フレームの半分を占めていた）
	isCreated &= m_ambientOcclusion.Create(device, width / LightingSettings::AMBIENT_OCCLUSION_DOWNSCALE, height / LightingSettings::AMBIENT_OCCLUSION_DOWNSCALE, DXGI_FORMAT_R8_UNORM);
	isCreated &= m_ambientOcclusionBlur.Create(device, width / LightingSettings::AMBIENT_OCCLUSION_DOWNSCALE, height / LightingSettings::AMBIENT_OCCLUSION_DOWNSCALE, DXGI_FORMAT_R8_UNORM);
	isCreated &= m_hdr.Create(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT);
	isCreated &= m_hdrScratch.Create(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT);
	isCreated &= m_zoneShade.Create(device, width, height, DXGI_FORMAT_R8_UNORM);
	isCreated &= m_bloomDown.Create(device, width / 2, height / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, FilmSettings::BLOOM_MIP_COUNT);
	isCreated &= m_bloomUp.Create(device, width / 2, height / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, FilmSettings::BLOOM_MIP_COUNT);
	isCreated &= m_streak.Create(device, width / FilmSettings::STREAK_WIDTH_DIVISOR, height / FilmSettings::STREAK_HEIGHT_DIVISOR, DXGI_FORMAT_R16G16B16A16_FLOAT);
	isCreated &= m_streakWide.Create(device, width / FilmSettings::STREAK_WIDTH_DIVISOR, height / FilmSettings::STREAK_HEIGHT_DIVISOR, DXGI_FORMAT_R16G16B16A16_FLOAT);
	isCreated &= m_tonemapped.Create(device, width, height, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
	isCreated &= m_output.Create(device, width, height, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
	isCreated &= m_skyCube.Create(device, SKY_CUBE_SIZE, SKY_CUBE_SIZE, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, true);

	isCreated &= m_frameBuffer.Create(device, sizeof(FrameConstants));
	isCreated &= m_objectBuffer.Create(device, sizeof(ObjectConstants));
	isCreated &= m_passBuffer.Create(device, sizeof(PassConstants));
	isCreated &= m_characterShadowBuffer.Create(device, sizeof(CharacterShadowConstants));
	if (!isCreated || !CreateStates())
	{
		return false;
	}

	// 模様が毎ピクセル計算していたノイズを、1 回の読み出しで済ませるための 3D テクスチャを焼く
	const uint64_t noiseBakeStartUs = FrameTimer::GetNowUs();
	if (!TextureBaker::BakeNoiseVolume(device, context, shaders, m_noiseVolume))
	{
		return false;
	}
	std::cout << "[render] baked noise volume in " << (FrameTimer::GetNowUs() - noiseBakeStartUs) / 1000 << " ms" << std::endl;

	// 画面全体を描く道具は、後処理のパスにも貸す
	m_drawer.Initialize(context, shaders, &m_passBuffer, m_rasterizerState.Get(), m_depthDisabledState.Get(), m_additiveBlendState.Get());
	m_currentHdr = &m_hdr;
	if (!m_profiler.Initialize(device))
	{
		return false;
	}
	// 画面の大きさが変わったら作り直すので、前のフレームの情報もここで捨てる
	m_hasPreviousFrame = false;
	return m_reflectionPass.Initialize(device, width, height)
		&& m_volumetricPass.Initialize(device, width, height)
		&& m_depthOfFieldPass.Initialize(device, width, height)
		&& m_temporalPass.Initialize(device, width, height);
}

bool SceneRenderer::CreateStates()
{
	D3D11_RASTERIZER_DESC rasterizer{};
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_BACK;
	rasterizer.DepthClipEnable = TRUE;
	if (FAILED(m_device->CreateRasterizerState(&rasterizer, &m_rasterizerState)))
	{
		return false;
	}

	// 影の画像では、面が傾いているほど奥へずらして描く。面が自分自身の影に入る縞模様を防ぐため
	rasterizer.SlopeScaledDepthBias = 1.5f;
	if (FAILED(m_device->CreateRasterizerState(&rasterizer, &m_shadowRasterizerState)))
	{
		return false;
	}

	// 光る板（羽・炎）は裏からも見えるようにする
	rasterizer.SlopeScaledDepthBias = 0.0f;
	rasterizer.CullMode = D3D11_CULL_NONE;
	if (FAILED(m_device->CreateRasterizerState(&rasterizer, &m_noCullRasterizerState)))
	{
		return false;
	}

	// 色を上書きせず、すでにある色に足す（光が重なるほど明るくなる）
	D3D11_BLEND_DESC blend{};
	blend.RenderTarget[0].BlendEnable = TRUE;
	blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
	blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	if (FAILED(m_device->CreateBlendState(&blend, &m_additiveBlendState)))
	{
		return false;
	}

	// すでにある色に、描いた色を掛ける（1 より小さい色を描くと、そこだけ暗くなる）。透明度の枠（a）は変えない
	D3D11_BLEND_DESC multiply{};
	multiply.RenderTarget[0].BlendEnable = TRUE;
	multiply.RenderTarget[0].SrcBlend = D3D11_BLEND_ZERO;
	multiply.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_COLOR;
	multiply.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	multiply.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
	multiply.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	multiply.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	multiply.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	if (FAILED(m_device->CreateBlendState(&multiply, &m_multiplyBlendState)))
	{
		return false;
	}

	// 描いた値と、すでにある値の、大きいほうを残す（予告が重なった所でも、暗さは 1 枚ぶんのまま）
	D3D11_BLEND_DESC maximum{};
	maximum.RenderTarget[0].BlendEnable = TRUE;
	maximum.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
	maximum.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
	maximum.RenderTarget[0].BlendOp = D3D11_BLEND_OP_MAX;
	maximum.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	maximum.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	maximum.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
	maximum.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	if (FAILED(m_device->CreateBlendState(&maximum, &m_maxBlendState)))
	{
		return false;
	}
	if (!CreateParticleBuffers())
	{
		return false;
	}

	D3D11_DEPTH_STENCIL_DESC depth{};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	if (FAILED(m_device->CreateDepthStencilState(&depth, &m_depthWriteState)))
	{
		return false;
	}

	// 光るもの用：手前に物があれば隠れるが、自分は奥行きを書き換えない（光どうしが隠し合わないように）
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	if (FAILED(m_device->CreateDepthStencilState(&depth, &m_depthReadState)))
	{
		return false;
	}
	depth.DepthEnable = FALSE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	if (FAILED(m_device->CreateDepthStencilState(&depth, &m_depthDisabledState)))
	{
		return false;
	}

	D3D11_SAMPLER_DESC sampler{};
	sampler.Filter = D3D11_FILTER_ANISOTROPIC;
	sampler.MaxAnisotropy = 8;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	if (FAILED(m_device->CreateSamplerState(&sampler, &m_linearWrapSampler)))
	{
		return false;
	}

	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.MaxAnisotropy = 1;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	if (FAILED(m_device->CreateSamplerState(&sampler, &m_linearClampSampler)))
	{
		return false;
	}

	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
	if (FAILED(m_device->CreateSamplerState(&sampler, &m_pointClampSampler)))
	{
		return false;
	}

	// 影用：読んだ奥行きと比べた結果（影かどうか）を、まわり4点でなめらかに混ぜて返す
	sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
	sampler.BorderColor[0] = sampler.BorderColor[1] = sampler.BorderColor[2] = sampler.BorderColor[3] = 1.0f;
	return SUCCEEDED(m_device->CreateSamplerState(&sampler, &m_shadowSampler));
}

void SceneRenderer::Render(const RenderWorld& world, const Camera& camera)
{
	ID3D11SamplerState* samplers[] = { m_linearWrapSampler.Get(), m_linearClampSampler.Get(), m_pointClampSampler.Get(), m_shadowSampler.Get() };
	m_context->PSSetSamplers(0, static_cast<UINT>(std::size(samplers)), samplers);

	ID3D11Buffer* buffers[] = { m_frameBuffer.GetBuffer(), m_objectBuffer.GetBuffer(), m_passBuffer.GetBuffer() };
	m_context->VSSetConstantBuffers(0, static_cast<UINT>(std::size(buffers)), buffers);
	m_context->PSSetConstantBuffers(0, static_cast<UINT>(std::size(buffers)), buffers);

	// 焼いた 3D のノイズを t12 に付ける。後のパスは t0～t7 しか付け外ししないので、1 フレームの間ずっと付いたまま
	constexpr UINT NOISE_VOLUME_SLOT = 12;
	ID3D11ShaderResourceView* noiseVolume = m_noiseVolume.Get();
	m_context->PSSetShaderResources(NOISE_VOLUME_SLOT, 1, &noiseVolume);

	m_cameraRight = camera.GetRightAxis();
	m_cameraUp = camera.GetUpAxis();

	// 区切りごとに、GPU の時間を測る（計測モードのときだけ。ふだんは何もしない）
	m_profiler.BeginFrame(m_context);
	m_profiler.Mark(m_context, "setup");

	// TAA が入のときは、G バッファから後ろのパスまで、同じ（少しずらした）射影で描く。HUD と影の地図はずらさない
	PrepareTemporalFrame(camera);
	Camera jitteredCamera = camera;
	jitteredCamera.SetProjectionJitter(m_jitterPixels, m_width, m_height);
	UpdateFrameConstants(world, jitteredCamera);
	BakeSkyIfNeeded(world);
	m_profiler.Mark(m_context, "shadow");
	RenderShadowMap(world);
	RenderCharacterShadowMaps(world);
	m_profiler.Mark(m_context, "gbuffer");
	RenderGBuffer(world, camera);
	m_profiler.Mark(m_context, "ambient_occlusion");
	RenderAmbientOcclusion();
	m_profiler.Mark(m_context, "lighting");
	RenderLighting();
	m_profiler.Mark(m_context, "glow");
	RenderGlow(world);
	RenderPostPasses(world);
	RenderTemporal(world);
	m_profiler.Mark(m_context, "bloom");
	RenderBloom();
	m_profiler.Mark(m_context, "tonemap_fxaa");
	RenderTonemapAndAntialias();
	// 区切りの最後（HUD）と、フレームの終わり（EndFrame）は、HUD を描く App::RenderGameFrame が置く。
	// GPU の時間の合計に HUD も入れて、「GPU の時間はふつうで、待ちだけ長い」を言い切れるようにするため
}

void SceneRenderer::SetSurfaceTextures(ID3D11ShaderResourceView* floorA, ID3D11ShaderResourceView* floorB,
	ID3D11ShaderResourceView* wallA, ID3D11ShaderResourceView* wallB)
{
	m_surfaceTextures[0] = floorA;
	m_surfaceTextures[1] = floorB;
	m_surfaceTextures[2] = wallA;
	m_surfaceTextures[3] = wallB;
}

void SceneRenderer::PrecompileConditionalShaders()
{
	// 予告があるフレームだけ：予告の範囲の床を暗くする 2 つ
	m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSGlowShade");
	m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSZoneShadeApply");
	// 動く物があるフレームだけ：動く物の印と、取っておいた影の地図の書き戻し
	m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSDynamicMask");
	m_shaders->GetPixelShader(LIGHTING_SHADER_FILE, "PSRestoreShadowDepth");
	m_shaders->GetVertexShader(MESH_SHADER_FILE, "VSShadow");
	// 光るものがあるフレームだけ
	m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSGlow");
}

void SceneRenderer::SetShadowBounds(const XMFLOAT3& center, float radius)
{
	m_shadowCenter = center;
	m_shadowRadius = radius;
}

void SceneRenderer::SetDebugView(const std::string& name)
{
	const char* names[] = { "final", "albedo", "normal", "roughness", "ao", "shadow", "metallic" };
	m_debugView = 0;
	for (int i = 0; i < static_cast<int>(std::size(names)); i++)
	{
		if (name == names[i])
		{
			m_debugView = i;
		}
	}
}

void SceneRenderer::SetExposure(float exposure)
{
	m_exposure = exposure;
}

void SceneRenderer::SetTemporalEnabled(bool isEnabled)
{
	m_isTemporalEnabled = isEnabled;
	ResetTemporalHistory();
}

void SceneRenderer::ResetTemporalHistory()
{
	m_temporalPass.ResetHistory();
	m_hasPreviousFrame = false;
}

void SceneRenderer::PrepareTemporalFrame(const Camera& camera)
{
	// カメラが一度に大きく動いたら（場面の切り替え・カメラが飛んだ）、前のフレームの絵は別の景色なので使わない。
	// App から ResetTemporalHistory が呼ばれなかった場合の備え
	const XMFLOAT3 position = camera.GetPosition();
	const float movedDistance = XMVectorGetX(XMVector3Length(XMLoadFloat3(&position) - XMLoadFloat3(&m_previousCameraPosition)));
	if (m_hasPreviousFrame && movedDistance > CAMERA_CUT_DISTANCE)
	{
		ResetTemporalHistory();
	}
	m_previousCameraPosition = position;

	// 確認用の表示（色だけ・面の向きだけ）では、後処理をかけないので、ずらさない
	m_frameIndex++;
	m_jitterPixels = IsTemporalActive() ? Camera::GetHaltonJitter(m_frameIndex) : XMFLOAT2(0.0f, 0.0f);
}

void SceneRenderer::RenderTemporal(const RenderWorld& world)
{
	// ブルームとトーンマップが読む絵。TAA をかけないときは、後処理のパスが済んだ絵そのもの
	m_finishedHdr = m_currentHdr->GetShaderResourceView();
	if (!IsTemporalActive())
	{
		return;
	}
	m_profiler.Mark(m_context, "temporal");

	PostPassInputs inputs;
	inputs.color = m_currentHdr->GetShaderResourceView();
	inputs.depth = m_depth.GetShaderResourceView();
	inputs.normalRoughness = m_normalRoughness.GetShaderResourceView();
	inputs.albedoMetallic = m_albedoMetallic.GetShaderResourceView();
	inputs.shadowMap = m_shadowMap.GetShaderResourceView();
	inputs.skyCube = m_skyCube.GetShaderResourceView();
	inputs.dynamicMask = m_dynamicMask.GetShaderResourceView();
	inputs.width = m_width;
	inputs.height = m_height;

	// TAA の結果は TemporalPass の履歴の画像に描かれる。写さずに、その画像をブルームとトーンマップが直接読む
	m_finishedHdr = m_temporalPass.Render(m_drawer, inputs, world);
}

GpuProfiler& SceneRenderer::GetProfiler()
{
	return m_profiler;
}

const RenderTexture& SceneRenderer::GetOutput() const
{
	return m_output;
}

const RenderTexture& SceneRenderer::GetDynamicMask() const
{
	return m_dynamicMask;
}

const RenderTexture& SceneRenderer::GetGlowMask() const
{
	return m_temporalPass.GetGlowMask();
}

void SceneRenderer::UpdateFrameConstants(const RenderWorld& world, const Camera& camera)
{
	const XMMATRIX view = camera.GetViewMatrix();
	const XMMATRIX proj = camera.GetProjectionMatrix();
	const XMMATRIX viewProj = view * proj;

	// 前のフレームとの位置合わせには、ずらしを含まない行列を使う（ずらしは「動き」に数えない）
	const XMMATRIX unjitteredViewProj = view * camera.GetUnjitteredProjectionMatrix();

	// 影用のカメラ：太陽の向きから、ステージ全体が入る箱をまっすぐ（遠近なしで）見下ろす
	const XMFLOAT3 sunDirectionValue = world.GetSunDirection();
	const XMMATRIX shadowView = GetShadowViewMatrix(sunDirectionValue);
	const XMMATRIX shadowProj = GetShadowProjectionMatrix();

	FrameConstants constants{};
	XMStoreFloat4x4(&constants.view, view);
	XMStoreFloat4x4(&constants.proj, proj);
	XMStoreFloat4x4(&constants.viewProj, viewProj);
	XMStoreFloat4x4(&constants.invViewProj, XMMatrixInverse(nullptr, viewProj));
	XMStoreFloat4x4(&constants.shadowViewProj, shadowView * shadowProj);

	const XMFLOAT3 cameraPosition = camera.GetPosition();
	const XMFLOAT3 sunColor = world.GetSunColor();
	const float shadowTexelSize = m_shadowRadius * 2.0f / static_cast<float>(LightingSettings::SHADOW_MAP_SIZE);
	constants.cameraPos = XMFLOAT4(cameraPosition.x, cameraPosition.y, cameraPosition.z, world.GetTimeSec());
	constants.sunDirection = XMFLOAT4(sunDirectionValue.x, sunDirectionValue.y, sunDirectionValue.z, shadowTexelSize);
	constants.sunColor = XMFLOAT4(sunColor.x, sunColor.y, sunColor.z, world.IsNight() ? 1.0f : 0.0f);
	constants.screenSize = XMFLOAT4(static_cast<float>(m_width), static_cast<float>(m_height), 1.0f / static_cast<float>(m_width), 1.0f / static_cast<float>(m_height));
	constants.fogParams = XMFLOAT4(LightingSettings::FOG_DENSITY, LightingSettings::FOG_HEIGHT_FALLOFF, LightingSettings::FOG_START_DISTANCE, 0.0f);

	const std::vector<PointLight>& lights = world.GetPointLights();
	SelectPointLights(lights, cameraPosition);
	const uint32_t lightCount = static_cast<uint32_t>(m_selectedLightIndices.size());
	for (uint32_t i = 0; i < lightCount; i++)
	{
		const PointLight& light = lights[m_selectedLightIndices[i]];
		constants.lightPosRadius[i] = XMFLOAT4(light.position.x, light.position.y, light.position.z, light.radius);
		constants.lightColor[i] = XMFLOAT4(light.color.x, light.color.y, light.color.z, 0.0f);
	}
	constants.misc = XMFLOAT4(static_cast<float>(m_debugView), m_exposure, static_cast<float>(lightCount), static_cast<float>(m_skyCube.GetMipCount()));

	// TAA：前のフレームの viewProj（最初のフレームは今のもの）・射影のずらし（画面の 0～1 の単位）・ノイズを回すフレーム番号。
	// TAA が切のときは、フレーム番号を 0 のままにして、ノイズの模様を動かさない
	if (!m_hasPreviousFrame)
	{
		XMStoreFloat4x4(&m_previousViewProj, unjitteredViewProj);
	}
	constants.previousViewProj = m_previousViewProj;
	const bool isTemporalActive = IsTemporalActive();
	const float noiseFrame = isTemporalActive ? static_cast<float>(m_frameIndex % NOISE_FRAME_PERIOD) : 0.0f;
	constants.temporalParams = XMFLOAT4(m_jitterPixels.x / static_cast<float>(m_width), m_jitterPixels.y / static_cast<float>(m_height),
		noiseFrame, isTemporalActive ? 1.0f : 0.0f);
	XMStoreFloat4x4(&m_previousViewProj, unjitteredViewProj);
	m_hasPreviousFrame = true;

	m_frameBuffer.Update(m_context, &constants, sizeof(constants));
}

void SceneRenderer::SelectPointLights(const std::vector<PointLight>& lights, const XMFLOAT3& cameraPosition)
{
	const uint32_t totalCount = static_cast<uint32_t>(lights.size());
	m_selectedLightIndices.clear();
	m_maxPointLightCount = std::max(m_maxPointLightCount, totalCount);

	// 16 個以内なら、全部をそのままの順で使う（いつもの場面の絵は変わらない）
	if (totalCount <= MAX_POINT_LIGHTS)
	{
		for (uint32_t i = 0; i < totalCount; i++)
		{
			m_selectedLightIndices.push_back(i);
		}
		m_previousSelectedLights.clear();
		return;
	}

	// 超えたときは、画面への効き目が大きい順に 16 個を選ぶ。効き目は「明るさ × 届く距離 ÷ カメラからの距離」。
	// 後から足した光（命中の閃光）を黙って捨てず、遠くの弱い光から外す
	m_pointLightOverflowFrameCount++;
	const XMVECTOR camera = XMLoadFloat3(&cameraPosition);
	m_lightScores.clear();
	for (uint32_t i = 0; i < totalCount; i++)
	{
		const PointLight& light = lights[i];
		const XMVECTOR position = XMLoadFloat3(&light.position);
		const float distance = std::max(XMVectorGetX(XMVector3Length(position - camera)), MIN_LIGHT_SCORE_DISTANCE);
		const float brightness = std::max(light.color.x, std::max(light.color.y, light.color.z));
		float score = brightness * light.radius / distance;

		// 前のフレームで選んだ光（同じ所の近くにある光）は、効き目を少し高く見る。
		// 点数がほとんど同じ 2 つの光が、フレームごとに入れ替わって、点いたり消えたりするのを防ぐ（ヒステリシス）
		for (const XMFLOAT3& previous : m_previousSelectedLights)
		{
			if (XMVectorGetX(XMVector3LengthSq(position - XMLoadFloat3(&previous))) < LIGHT_TRACKING_DISTANCE * LIGHT_TRACKING_DISTANCE)
			{
				score *= SELECTED_LIGHT_SCORE_BONUS;
				break;
			}
		}
		m_lightScores.push_back(LightScore{ score, i });
	}

	// 点数の大きい順（同じ点数なら足した順）に並べて上から 16 個を取り、絵の計算の順は足した順に戻す
	std::sort(m_lightScores.begin(), m_lightScores.end(),
		[](const LightScore& a, const LightScore& b) { return (a.score != b.score) ? a.score > b.score : a.index < b.index; });
	for (uint32_t i = 0; i < MAX_POINT_LIGHTS; i++)
	{
		m_selectedLightIndices.push_back(m_lightScores[i].index);
	}
	std::sort(m_selectedLightIndices.begin(), m_selectedLightIndices.end());

	m_previousSelectedLights.clear();
	for (const uint32_t index : m_selectedLightIndices)
	{
		m_previousSelectedLights.push_back(lights[index].position);
	}
}

uint32_t SceneRenderer::GetPointLightOverflowFrameCount() const
{
	return m_pointLightOverflowFrameCount;
}

uint32_t SceneRenderer::GetMaxPointLightCount() const
{
	return m_maxPointLightCount;
}

void SceneRenderer::UpdateObjectConstants(const DrawItem& item)
{
	const XMMATRIX world = XMLoadFloat4x4(&item.world);

	// 面の向きは、形をつぶす拡大縮小があると位置と同じ行列では正しく直せない。逆行列を転置したもので直す
	const XMMATRIX worldInverseTranspose = XMMatrixTranspose(XMMatrixInverse(nullptr, world));

	ObjectConstants constants{};
	constants.world = item.world;
	XMStoreFloat4x4(&constants.worldInverseTranspose, worldInverseTranspose);
	const Material& material = item.material;
	constants.baseColor = XMFLOAT4(material.baseColor.x, material.baseColor.y, material.baseColor.z, material.effectParam);
	constants.materialParams = XMFLOAT4(material.roughness, material.metallic, static_cast<float>(material.kind), material.textureScale);
	constants.emissive = XMFLOAT4(material.emissive.x, material.emissive.y, material.emissive.z, material.animationPhase);
	constants.objectFlags = XMFLOAT4(item.isDynamic ? 1.0f : 0.0f, material.rimColor.x, material.rimColor.y, material.rimColor.z);
	// 光るものの TAA の印：x = 動く光るもの、y = 舞台の光るもの（動かないが、奥行きを書かない光）
	const bool isMovingGlow = item.isGlow && item.isDynamic;
	const bool isStageGlow = item.isGlow && !item.isDynamic;
	constants.glowFlags = XMFLOAT4(isMovingGlow ? 1.0f : 0.0f, isStageGlow ? 1.0f : 0.0f, 0.0f, 0.0f);
	m_objectBuffer.Update(m_context, &constants, sizeof(constants));
}

void SceneRenderer::BakeSkyIfNeeded(const RenderWorld& world)
{
	// 空の画像は、太陽（月）の向きと、昼か夜かで決まる。どちらも変わっていなければ、前に焼いたものをそのまま使う
	const XMFLOAT3 sunDirection = world.GetSunDirection();
	if (sunDirection.x == m_bakedSunDirection.x && sunDirection.y == m_bakedSunDirection.y && sunDirection.z == m_bakedSunDirection.z
		&& world.IsNight() == m_isBakedNight)
	{
		return;
	}
	m_bakedSunDirection = sunDirection;
	m_isBakedNight = world.IsNight();

	constexpr uint32_t CUBE_FACE_COUNT = 6;
	for (uint32_t face = 0; face < CUBE_FACE_COUNT; face++)
	{
		SetPassConstants(static_cast<float>(face), 0.0f, 0.0f, 0.0f);
		DrawFullscreen(SKY_BAKE_SHADER_FILE, "PSSkyCube", m_skyCube.GetRenderTargetView(0, face), SKY_CUBE_SIZE, SKY_CUBE_SIZE, nullptr, 0);
	}

	// 縮小版（ぼけた空）を作る。ざらざらな面ほど、ぼけたほうを読む
	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	m_skyCube.GenerateMips(m_context);
}

XMMATRIX SceneRenderer::GetShadowViewMatrix(const XMFLOAT3& sunDirection) const
{
	// 影の範囲の中心から、月の向きへ半径の 2 倍だけ離れた所から、中心を見る
	const XMVECTOR shadowCenter = XMLoadFloat3(&m_shadowCenter);
	const XMVECTOR shadowEye = shadowCenter + XMLoadFloat3(&sunDirection) * (m_shadowRadius * SHADOW_EYE_DISTANCE_SCALE);
	return XMMatrixLookAtLH(shadowEye, shadowCenter, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
}

XMMATRIX SceneRenderer::GetShadowProjectionMatrix() const
{
	// 横と縦は ±半径、奥行きは近い面～半径の 4 倍（月の側から、範囲の向こう端まで入る）
	return XMMatrixOrthographicLH(m_shadowRadius * 2.0f, m_shadowRadius * 2.0f, SHADOW_NEAR_CLIP, m_shadowRadius * SHADOW_FAR_CLIP_SCALE);
}

bool SceneRenderer::IsTemporalActive() const
{
	// 確認用の表示（色だけ・面の向きだけ）では、後処理をかけないので、TAA もかけない
	return m_isTemporalEnabled && m_debugView == 0;
}

bool SceneRenderer::IsStaticShadowCaster(const DrawItem& item)
{
	// スライムは、頂点シェーダーが時間で形を揺らすので、置物の扱いにしない（毎フレーム描く）
	return item.castsShadow && !item.isGlow && !item.isDynamic && item.material.kind != MaterialKind::Slime;
}

void SceneRenderer::RenderShadowMap(const RenderWorld& world)
{
	SetViewport(LightingSettings::SHADOW_MAP_SIZE, LightingSettings::SHADOW_MAP_SIZE);
	m_context->RSSetState(m_shadowRasterizerState.Get());
	m_context->OMSetDepthStencilState(m_depthWriteState.Get(), 0);
	m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);

	// 奥行きだけ書けばよいので、色を計算するシェーダーは付けない
	m_context->IASetInputLayout(m_shaders->GetMeshInputLayout());
	m_context->VSSetShader(m_shaders->GetVertexShader(MESH_SHADER_FILE, "VSShadow"), nullptr, 0);
	m_context->PSSetShader(nullptr, nullptr, 0);

	// 月から見た範囲（正射影の箱）。UpdateFrameConstants と同じ行列（GetShadowViewMatrix / GetShadowProjectionMatrix）。
	// カメラに写っていない物も、写っている所へ影を落とすので、カメラの視錐台では切らず、この箱だけで切る
	const XMFLOAT3 sunDirectionValue = world.GetSunDirection();
	const XMMATRIX shadowView = GetShadowViewMatrix(sunDirectionValue);
	const float shadowFarClip = m_shadowRadius * SHADOW_FAR_CLIP_SCALE;

	// 球の中心を月から見た座標へ直し、箱（横と縦は ±半径、奥行きは近い面～遠い面）から球ごと外れていたら描かない。
	// isRecordingRect なら、描いた物が影の地図のどの四角に収まるか（ピクセル）を覚える（次のフレームで、そこだけ元に戻すため）
	const float texelsPerMeter = static_cast<float>(LightingSettings::SHADOW_MAP_SIZE) / (m_shadowRadius * 2.0f);
	const auto drawCaster = [&](const DrawItem& item, bool isRecordingRect)
	{
		const BoundingSphere bounds = GetWorldBounds(item);
		XMFLOAT3 lightSpace;
		XMStoreFloat3(&lightSpace, XMVector3TransformCoord(XMLoadFloat3(&bounds.Center), shadowView));
		const float reach = m_shadowRadius + bounds.Radius;
		if (std::fabs(lightSpace.x) > reach || std::fabs(lightSpace.y) > reach
			|| lightSpace.z < SHADOW_NEAR_CLIP - bounds.Radius || lightSpace.z > shadowFarClip + bounds.Radius)
		{
			return;
		}
		UpdateObjectConstants(item);
		item.mesh->Draw(m_context);
		if (isRecordingRect)
		{
			// 月から見た横・縦（-半径～+半径）を、影の地図のピクセル（左上が 0）に直す。球の外には描かれないので、球の四角＋余白で足りる
			const float centerX = (lightSpace.x + m_shadowRadius) * texelsPerMeter;
			const float centerY = (m_shadowRadius - lightSpace.y) * texelsPerMeter;
			const float radius = bounds.Radius * texelsPerMeter;
			const LONG size = static_cast<LONG>(LightingSettings::SHADOW_MAP_SIZE);
			D3D11_RECT rect;
			rect.left = std::clamp(static_cast<LONG>(std::floor(centerX - radius)) - SHADOW_RESTORE_MARGIN_TEXELS, 0L, size);
			rect.top = std::clamp(static_cast<LONG>(std::floor(centerY - radius)) - SHADOW_RESTORE_MARGIN_TEXELS, 0L, size);
			rect.right = std::clamp(static_cast<LONG>(std::ceil(centerX + radius)) + SHADOW_RESTORE_MARGIN_TEXELS, 0L, size);
			rect.bottom = std::clamp(static_cast<LONG>(std::ceil(centerY + radius)) + SHADOW_RESTORE_MARGIN_TEXELS, 0L, size);
			if (rect.right > rect.left && rect.bottom > rect.top)
			{
				m_frameShadowDirtyRects.push_back(rect);
			}
		}
	};

	// 1. 舞台の置物（動く物の印が無い物）の候補を集め、前のフレームと比べる。
	// 一覧の並び（形の並び）が前と同じなら、置き場所（行列）が前と違った候補は「動く置物」（浮いて揺れる水晶など）として覚え、
	// その舞台の間は毎フレーム描く側に回す。並びが変わったら（舞台の切り替え・物が増えた／減った）、覚えを「形と行列の組」で引き継ぐ
	const std::vector<DrawItem>& items = world.GetDrawItems();
	m_frameShadowCandidates.clear();
	m_frameShadowCandidateIndices.clear();
	for (uint32_t index = 0; index < static_cast<uint32_t>(items.size()); index++)
	{
		if (IsStaticShadowCaster(items[index]))
		{
			m_frameShadowCandidates.push_back(StaticShadowCaster{ items[index].mesh, items[index].world });
			m_frameShadowCandidateIndices.push_back(index);
		}
	}
	bool isSameLayout = (m_frameShadowCandidates.size() == m_previousShadowCandidates.size());
	for (size_t i = 0; isSameLayout && i < m_frameShadowCandidates.size(); i++)
	{
		isSameLayout = (m_frameShadowCandidates[i].mesh == m_previousShadowCandidates[i].mesh);
	}
	bool hasUnknownCandidate = false;
	if (!isSameLayout)
	{
		// 前は、並びが変わると覚えを全部捨てていたので、そのフレームで動く置物ごと地図を描き、次のフレームで動いたと分かってもう一度描き直していた。
		// 前のフレームに、同じ形・同じ行列の候補があれば、その覚えを引き継ぐ。無ければ、同じ形の動く置物が前にあったときだけ「動く」とみなす
		// （行列が毎フレーム変わる動く置物は、行列では見つからないため）
		m_inheritedShadowMoving.assign(m_frameShadowCandidates.size(), 0);
		for (size_t i = 0; i < m_frameShadowCandidates.size(); i++)
		{
			bool hasExactMatch = false;
			bool hasMovingSameMesh = false;
			for (size_t j = 0; j < m_previousShadowCandidates.size(); j++)
			{
				if (m_previousShadowCandidates[j].mesh != m_frameShadowCandidates[i].mesh)
				{
					continue;
				}
				hasMovingSameMesh = hasMovingSameMesh || (m_isShadowCandidateMoving[j] != 0);
				if (std::memcmp(&m_previousShadowCandidates[j].world, &m_frameShadowCandidates[i].world, sizeof(XMFLOAT4X4)) == 0)
				{
					m_inheritedShadowMoving[i] = m_isShadowCandidateMoving[j];
					hasExactMatch = true;
					break;
				}
			}
			if (!hasExactMatch && hasMovingSameMesh)
			{
				m_inheritedShadowMoving[i] = 1;
			}
			// 前のフレームに同じ形・同じ行列の物が無かった候補は、動くかどうかがまだ分からない
			hasUnknownCandidate = hasUnknownCandidate || !hasExactMatch;
		}
		m_isShadowCandidateMoving.swap(m_inheritedShadowMoving);
	}
	else
	{
		for (size_t i = 0; i < m_frameShadowCandidates.size(); i++)
		{
			if (std::memcmp(&m_frameShadowCandidates[i].world, &m_previousShadowCandidates[i].world, sizeof(XMFLOAT4X4)) != 0)
			{
				m_isShadowCandidateMoving[i] = 1;
			}
		}
	}
	m_previousShadowCandidates.swap(m_frameShadowCandidates);

	// 動くかどうか分からない候補があるフレームは、取っておく地図を作らず、影を落とす物を全部この 1 枚に直接描く。
	// 次のフレームで、動いた物（浮いて揺れる水晶など）が分かってから 1 回だけ作る（作ってすぐ、動く置物のせいで作り直すのを防ぐ）
	if (hasUnknownCandidate)
	{
		m_hasStaticShadowMap = false;
		m_shadowDirtyRects.clear();
		m_context->OMSetRenderTargets(0, nullptr, m_shadowMap.GetDepthStencilView());
		m_context->ClearDepthStencilView(m_shadowMap.GetDepthStencilView(), D3D11_CLEAR_DEPTH, 1.0f, 0);
		for (const DrawItem& item : items)
		{
			// キャラクターは、ここではなく、キャラクターだけの地図に描く（RenderCharacterShadowMaps）
			if (item.castsShadow && !item.isGlow && !IsCharacterShadowCaster(item))
			{
				drawCaster(item, false);
			}
		}
		m_context->OMSetRenderTargets(0, nullptr, nullptr);
		return;
	}

	// 2. 動かない物だけの影の地図は、取っておいたものを使い回す。
	// 影の地図の中身を決めるのは「月から見た範囲（月の向き・影の範囲の中心と半径）」と「動かない物の形と置き場所」だけ
	// （VSShadow が読むのは g_world と g_shadowViewProj。時間で形が変わるスライムは、動かない物に入れない）。
	// 今の動かない物の一覧が、前に地図を描いたときの一覧と1つでも違えば（ビット単位で比べる）、描き直す
	m_frameStaticShadowCasters.clear();
	for (size_t i = 0; i < m_previousShadowCandidates.size(); i++)
	{
		if (m_isShadowCandidateMoving[i] == 0)
		{
			m_frameStaticShadowCasters.push_back(m_previousShadowCandidates[i]);
		}
	}
	const bool isSameView = m_hasStaticShadowMap
		&& std::memcmp(&m_staticShadowSunDirection, &sunDirectionValue, sizeof(XMFLOAT3)) == 0
		&& std::memcmp(&m_staticShadowCenter, &m_shadowCenter, sizeof(XMFLOAT3)) == 0
		&& std::memcmp(&m_staticShadowRadius, &m_shadowRadius, sizeof(float)) == 0;
	bool isSameCasters = (m_frameStaticShadowCasters.size() == m_staticShadowCasters.size());
	for (size_t i = 0; isSameCasters && i < m_frameStaticShadowCasters.size(); i++)
	{
		const StaticShadowCaster& now = m_frameStaticShadowCasters[i];
		const StaticShadowCaster& before = m_staticShadowCasters[i];
		isSameCasters = (now.mesh == before.mesh) && std::memcmp(&now.world, &before.world, sizeof(XMFLOAT4X4)) == 0;
	}
	if (!isSameView || !isSameCasters)
	{
		m_context->OMSetRenderTargets(0, nullptr, m_staticShadowMap.GetDepthStencilView());
		m_context->ClearDepthStencilView(m_staticShadowMap.GetDepthStencilView(), D3D11_CLEAR_DEPTH, 1.0f, 0);
		for (size_t i = 0; i < m_frameShadowCandidateIndices.size(); i++)
		{
			if (m_isShadowCandidateMoving[i] == 0)
			{
				drawCaster(items[m_frameShadowCandidateIndices[i]], false);
			}
		}
		m_context->OMSetRenderTargets(0, nullptr, nullptr);
		m_staticShadowCasters.swap(m_frameStaticShadowCasters);
		m_staticShadowSunDirection = sunDirectionValue;
		m_staticShadowCenter = m_shadowCenter;
		m_staticShadowRadius = m_shadowRadius;
		m_hasStaticShadowMap = true;
		m_staticShadowRebuildCount++;

		// 毎フレーム使う地図は、まるごと写し直す（4096 四方の写しは GPU で 0.3 ms ほどかかるので、描き直したときだけ）
		m_context->CopyResource(m_shadowMap.GetTexture(), m_staticShadowMap.GetTexture());
		m_shadowDirtyRects.clear();
	}
	else
	{
		// 3. 前のフレームで動く物を描き足した四角だけ、取っておいた地図の奥行きで元に戻す。
		// 奥行きのテクスチャは一部だけを写すこと（CopySubresourceRegion）ができないので、その四角を、地図の値をそのまま奥行きとして出す
		// ピクセルシェーダーで塗る（比べずに必ず書く）。32bit の小数を 32bit の奥行きへそのまま書くので、値は変わらない
		RestoreShadowRects();
	}

	// 4. それ以外の影を落とす物（動く置物・舞台のスライム）だけを描き足し、描いた四角を覚えておく。
	// キャラクター（猫・敵・ボス・リング）は、ここではなく、キャラクターだけの地図に描く（RenderCharacterShadowMaps）。
	// 奥行きは「いちばん手前」が残るだけなので、描く順や、2回に分けて描くことで結果は変わらない
	m_frameShadowDirtyRects.clear();
	m_context->OMSetRenderTargets(0, nullptr, m_shadowMap.GetDepthStencilView());
	size_t candidate = 0;
	for (uint32_t index = 0; index < static_cast<uint32_t>(items.size()); index++)
	{
		const DrawItem& item = items[index];
		if (!item.castsShadow || item.isGlow || IsCharacterShadowCaster(item))
		{
			continue;
		}
		const bool isCandidate = (candidate < m_frameShadowCandidateIndices.size() && m_frameShadowCandidateIndices[candidate] == index);
		if (isCandidate)
		{
			const bool isMoving = (m_isShadowCandidateMoving[candidate] != 0);
			candidate++;
			if (!isMoving)
			{
				continue;
			}
		}
		drawCaster(item, true);
	}
	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	m_shadowDirtyRects.swap(m_frameShadowDirtyRects);
}

void SceneRenderer::RestoreShadowRects()
{
	if (m_shadowDirtyRects.empty())
	{
		return;
	}
	// 比べずに必ず書く奥行きの設定（初めて使うときに作る）
	if (m_shadowRestoreDepthState == nullptr)
	{
		D3D11_DEPTH_STENCIL_DESC depth{};
		depth.DepthEnable = TRUE;
		depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
		depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
		if (FAILED(m_device->CreateDepthStencilState(&depth, &m_shadowRestoreDepthState)))
		{
			// 作れなければ、まるごと写して済ませる
			m_context->CopyResource(m_shadowMap.GetTexture(), m_staticShadowMap.GetTexture());
			m_shadowDirtyRects.clear();
			return;
		}
	}

	// 画面全体の三角形を、四角ごとの描画範囲（ビューポート）で描く。t4 に取っておいた地図を付け、そのピクセルの値を奥行きとして書く
	m_context->OMSetRenderTargets(0, nullptr, m_shadowMap.GetDepthStencilView());
	m_context->OMSetDepthStencilState(m_shadowRestoreDepthState.Get(), 0);
	m_context->RSSetState(m_rasterizerState.Get());
	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_context->VSSetShader(m_shaders->GetVertexShader(FULLSCREEN_SHADER_FILE, "VSMain"), nullptr, 0);
	m_context->PSSetShader(m_shaders->GetPixelShader(LIGHTING_SHADER_FILE, "PSRestoreShadowDepth"), nullptr, 0);
	constexpr UINT SHADOW_MAP_SLOT = 4;
	ID3D11ShaderResourceView* source = m_staticShadowMap.GetShaderResourceView();
	m_context->PSSetShaderResources(SHADOW_MAP_SLOT, 1, &source);
	constexpr UINT FULLSCREEN_TRIANGLE_VERTEX_COUNT = 3;
	for (const D3D11_RECT& rect : m_shadowDirtyRects)
	{
		D3D11_VIEWPORT viewport{};
		viewport.TopLeftX = static_cast<float>(rect.left);
		viewport.TopLeftY = static_cast<float>(rect.top);
		viewport.Width = static_cast<float>(rect.right - rect.left);
		viewport.Height = static_cast<float>(rect.bottom - rect.top);
		viewport.MaxDepth = 1.0f;
		m_context->RSSetViewports(1, &viewport);
		m_context->Draw(FULLSCREEN_TRIANGLE_VERTEX_COUNT, 0);
	}
	ID3D11ShaderResourceView* empty = nullptr;
	m_context->PSSetShaderResources(SHADOW_MAP_SLOT, 1, &empty);

	// 動く物を描く設定に戻す
	SetViewport(LightingSettings::SHADOW_MAP_SIZE, LightingSettings::SHADOW_MAP_SIZE);
	m_context->RSSetState(m_shadowRasterizerState.Get());
	m_context->OMSetDepthStencilState(m_depthWriteState.Get(), 0);
	m_context->IASetInputLayout(m_shaders->GetMeshInputLayout());
	m_context->VSSetShader(m_shaders->GetVertexShader(MESH_SHADER_FILE, "VSShadow"), nullptr, 0);
	m_context->PSSetShader(nullptr, nullptr, 0);
}

uint32_t SceneRenderer::GetStaticShadowRebuildCount() const
{
	return m_staticShadowRebuildCount;
}

bool SceneRenderer::IsCharacterShadowCaster(const DrawItem& item)
{
	return item.castsShadow && !item.isGlow && item.isDynamic;
}

uint32_t SceneRenderer::BuildGroundBlobs(const RenderWorld& world, XMFLOAT4* blobs)
{
	// 1. 猫の丸い影を先に入れる（枠が足りなくても、位置を読みたい猫の影は消さない）。
	// 猫の体の包む球 1 つだけから作り、ほかの物（敵・ボス・リング）とはまとめない（近くの物とまとまると、中心と大きさが跳び、
	// 床に座っている敵・ボスとまとまると、いちばん下が床より下になって影ごと消えていた）。
	// 猫 2 体が重なったときは、丸い影が 2 つ重なるが、光の計算は重なった所で濃いほうを使うので、2 重には暗くならない
	uint32_t blobCount = 0;
	const std::vector<DrawItem>& items = world.GetDrawItems();
	for (const DrawItem& item : items)
	{
		if (blobCount >= MAX_GROUND_BLOBS)
		{
			break;
		}
		if (!IsCharacterShadowCaster(item) || !IsCatBody(item))
		{
			continue;
		}
		const BoundingSphere sphere = GetWorldBounds(item);
		const float bottomY = sphere.Center.y - sphere.Radius;
		if (!IsGroundBlobHeight(bottomY))
		{
			continue;
		}
		blobs[blobCount] = MakeGroundBlob(sphere.Center.x - sphere.Radius, sphere.Center.x + sphere.Radius,
			sphere.Center.z - sphere.Radius, sphere.Center.z + sphere.Radius, bottomY);
		blobCount++;
	}

	// 2. 猫でない生き物（敵・ボス）の体の包む球を集める
	m_characterSpheres.clear();
	for (const DrawItem& item : items)
	{
		if (IsCharacterShadowCaster(item) && IsGroundBlobSource(item) && !IsCatBody(item))
		{
			m_characterSpheres.push_back(GetWorldBounds(item));
		}
	}
	const uint32_t sphereCount = static_cast<uint32_t>(m_characterSpheres.size());

	// 真上から見て（xz で）重なる球どうしを、同じ 1 体としてまとめる（親の番号をたどって、いちばん上の親が同じなら同じ 1 体）
	m_characterSphereParents.resize(sphereCount);
	for (uint32_t i = 0; i < sphereCount; i++)
	{
		m_characterSphereParents[i] = i;
	}
	const auto findRoot = [&](uint32_t index)
	{
		while (m_characterSphereParents[index] != index)
		{
			index = m_characterSphereParents[index];
		}
		return index;
	};
	for (uint32_t i = 0; i < sphereCount; i++)
	{
		for (uint32_t j = i + 1; j < sphereCount; j++)
		{
			const BoundingSphere& a = m_characterSpheres[i];
			const BoundingSphere& b = m_characterSpheres[j];
			const float dx = a.Center.x - b.Center.x;
			const float dz = a.Center.z - b.Center.z;
			const float reach = a.Radius + b.Radius;
			if (dx * dx + dz * dz < reach * reach)
			{
				m_characterSphereParents[findRoot(j)] = findRoot(i);
			}
		}
	}

	// 1 体ぶんごとに、真上から見た広さの真ん中を中心、体のいちばん下を高さ、中心から最も遠い球のふちまでを広さにする。
	// 床に座っている物（いちばん下が床より下）は作らない（キャラクターの影の地図の影と、足元の細い影がすでにあり、描かれもしない）
	for (uint32_t root = 0; root < sphereCount && blobCount < MAX_GROUND_BLOBS; root++)
	{
		if (findRoot(root) != root)
		{
			continue;
		}
		float minX = FLT_MAX;
		float maxX = -FLT_MAX;
		float minZ = FLT_MAX;
		float maxZ = -FLT_MAX;
		float bottomY = FLT_MAX;
		for (uint32_t i = 0; i < sphereCount; i++)
		{
			if (findRoot(i) != root)
			{
				continue;
			}
			const BoundingSphere& sphere = m_characterSpheres[i];
			minX = std::min(minX, sphere.Center.x - sphere.Radius);
			maxX = std::max(maxX, sphere.Center.x + sphere.Radius);
			minZ = std::min(minZ, sphere.Center.z - sphere.Radius);
			maxZ = std::max(maxZ, sphere.Center.z + sphere.Radius);
			bottomY = std::min(bottomY, sphere.Center.y - sphere.Radius);
		}
		if (!IsGroundBlobHeight(bottomY))
		{
			continue;
		}
		blobs[blobCount] = MakeGroundBlob(minX, maxX, minZ, maxZ, bottomY);
		blobCount++;
	}
	return blobCount;
}

void SceneRenderer::RenderCharacterShadowMaps(const RenderWorld& world)
{
	// 動くキャラクターの影は、舞台の影と分けて描く。光の計算で、舞台の物の影はそのままの濃さ、
	// キャラクターの影は薄く・やわらかく掛け、さらに真下に丸い影を足す（浮いている猫の影が、足元から離れた濃い形として床に落ち、
	// 敵や穴に見えていたため）。地図は毎フレーム消して描く（キャラクターは部品が 20〜30 個なので軽い）。
	// 真下の丸い影は、地図を描かず、包む球から作った円を光の計算で直接計算する（体の形は細かいので、真上から描き直すと、
	// 描く手間がもう 1 回ぶん増えるため）
	const std::vector<DrawItem>& items = world.GetDrawItems();
	m_context->RSSetState(m_shadowRasterizerState.Get());
	m_context->OMSetDepthStencilState(m_depthWriteState.Get(), 0);
	m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	m_context->IASetInputLayout(m_shaders->GetMeshInputLayout());
	m_context->VSSetShader(m_shaders->GetVertexShader(MESH_SHADER_FILE, "VSShadow"), nullptr, 0);
	m_context->PSSetShader(nullptr, nullptr, 0);

	// 1. 月から見た地図。舞台の地図と同じ行列（g_shadowViewProj）で描くので、光の計算は同じ位置を読める。
	// 地図の箱（横と縦は ±半径、奥行きは近い面～遠い面）から、包む球ごと外れている物は描かない
	SetViewport(LightingSettings::CHARACTER_SHADOW_MAP_SIZE, LightingSettings::CHARACTER_SHADOW_MAP_SIZE);
	m_context->OMSetRenderTargets(0, nullptr, m_characterShadowMap.GetDepthStencilView());
	m_context->ClearDepthStencilView(m_characterShadowMap.GetDepthStencilView(), D3D11_CLEAR_DEPTH, 1.0f, 0);
	const XMMATRIX shadowView = GetShadowViewMatrix(world.GetSunDirection());
	const float shadowFarClip = m_shadowRadius * SHADOW_FAR_CLIP_SCALE;
	for (const DrawItem& item : items)
	{
		if (!IsCharacterShadowCaster(item))
		{
			continue;
		}
		const BoundingSphere bounds = GetWorldBounds(item);
		XMFLOAT3 lightSpace;
		XMStoreFloat3(&lightSpace, XMVector3TransformCoord(XMLoadFloat3(&bounds.Center), shadowView));
		const float reach = m_shadowRadius + bounds.Radius;
		if (std::fabs(lightSpace.x) > reach || std::fabs(lightSpace.y) > reach
			|| lightSpace.z < SHADOW_NEAR_CLIP - bounds.Radius || lightSpace.z > shadowFarClip + bounds.Radius)
		{
			continue;
		}
		UpdateObjectConstants(item);
		item.mesh->Draw(m_context);
	}
	m_context->OMSetRenderTargets(0, nullptr, nullptr);

	// 2. 光の計算に渡す値（地図の1ピクセルの大きさと、真下の丸い影）
	CharacterShadowConstants constants{};
	const uint32_t blobCount = BuildGroundBlobs(world, constants.groundBlobs);
	constants.params = XMFLOAT4(m_shadowRadius * 2.0f / static_cast<float>(LightingSettings::CHARACTER_SHADOW_MAP_SIZE),
		static_cast<float>(blobCount), 0.0f, 0.0f);
	m_characterShadowBuffer.Update(m_context, &constants, sizeof(constants));
}

void SceneRenderer::RenderGBuffer(const RenderWorld& world, const Camera& camera)
{
	ID3D11RenderTargetView* targets[] =
	{
		m_albedoMetallic.GetRenderTargetView(),
		m_normalRoughness.GetRenderTargetView(),
		m_emissiveOcclusion.GetRenderTargetView(),
	};
	const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	for (ID3D11RenderTargetView* target : targets)
	{
		m_context->ClearRenderTargetView(target, clearColor);
	}
	m_context->ClearDepthStencilView(m_depth.GetDepthStencilView(), D3D11_CLEAR_DEPTH, 1.0f, 0);

	SetViewport(m_width, m_height);
	m_context->RSSetState(m_rasterizerState.Get());
	m_context->OMSetDepthStencilState(m_depthWriteState.Get(), 0);
	m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);

	m_context->IASetInputLayout(m_shaders->GetMeshInputLayout());
	m_context->VSSetShader(m_shaders->GetVertexShader(MESH_SHADER_FILE, "VSMain"), nullptr, 0);

	// カメラに写る範囲（視錐台）。写る範囲から球ごと外れている物（カメラの後ろ・画面の外）は描かない。
	// 写る物は、足した順（色を描く順）と、カメラに近い順（奥行きだけ先に描く順）の2通りに並べる
	BoundingFrustum frustum(camera.GetProjectionMatrix());
	frustum.Transform(frustum, XMMatrixInverse(nullptr, camera.GetViewMatrix()));
	const std::vector<DrawItem>& items = world.GetDrawItems();
	const XMFLOAT3 cameraPositionValue = camera.GetPosition();
	const XMVECTOR cameraPosition = XMLoadFloat3(&cameraPositionValue);
	m_gbufferVisibleItems.clear();
	m_depthPrepassOrder.clear();
	for (uint32_t index = 0; index < static_cast<uint32_t>(items.size()); index++)
	{
		const DrawItem& item = items[index];
		if (item.isGlow)
		{
			continue;
		}
		const BoundingSphere bounds = GetWorldBounds(item);
		if (!frustum.Intersects(bounds))
		{
			continue;
		}
		m_gbufferVisibleItems.push_back(index);

		// 石畳の床は、ピクセルシェーダーで円の外を切り落とす（clip）。色を計算しない奥行きだけの描画では切り落とせず、
		// 円の外にも奥行きを書いてしまうので、先に描く仲間に入れない
		if (item.material.kind != MaterialKind::StoneFloor)
		{
			const float distanceSquared = XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&bounds.Center) - cameraPosition));
			m_depthPrepassOrder.push_back(SortedDraw{ distanceSquared, index });
		}
	}

	// 1回目：奥行きだけを、カメラに近い順に描く（色の計算はしない）。どの順で描いても、残るのは「いちばん手前の奥行き」なので、
	// 並べ替えても結果は変わらない。近い順にするのは、この描画自体も、隠れたピクセルを早く捨てられるようにするため
	std::sort(m_depthPrepassOrder.begin(), m_depthPrepassOrder.end(),
		[](const SortedDraw& a, const SortedDraw& b) { return a.distanceSquared < b.distanceSquared; });
	m_context->OMSetRenderTargets(0, nullptr, m_depth.GetDepthStencilView());
	m_context->PSSetShader(nullptr, nullptr, 0);
	for (const SortedDraw& draw : m_depthPrepassOrder)
	{
		const DrawItem& item = items[draw.itemIndex];
		UpdateObjectConstants(item);
		item.mesh->Draw(m_context);
	}

	// 2回目：色・向き・ざらつきを、足した順のまま描く。奥行きはもう手前の値が入っているので、隠れているピクセルは
	// 重い模様の計算（岩・石積み・水）の前に捨てられる。奥行きの比べ方は「同じか手前なら描く」なので、
	// 同じ奥行きのピクセルが重なった所は、これまでどおり後から描いた物が残る（描く順を変えると、そこの絵が変わってしまう）。
	// 頂点シェーダーは1回目と同じなので、同じ奥行きの値がビット単位で同じに出る
	m_context->OMSetRenderTargets(static_cast<UINT>(std::size(targets)), targets, m_depth.GetDepthStencilView());
	m_context->PSSetShader(m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSGBuffer"), nullptr, 0);
	m_context->PSSetShaderResources(0, static_cast<UINT>(std::size(m_surfaceTextures)), m_surfaceTextures);
	for (const uint32_t index : m_gbufferVisibleItems)
	{
		const DrawItem& item = items[index];
		UpdateObjectConstants(item);
		item.mesh->Draw(m_context);
	}

	// 3回目：動くキャラクター（猫・敵・ボス・リング）が写っているピクセルに、印を付ける。
	// 時間方向のアンチエイリアスは「前のフレームの同じ場所」の絵を混ぜるが、動く物は前のフレームではそこにいなかったので、
	// 混ぜると輪郭や模様がぼやける。印の付いた所では、今のフレームの絵をほぼそのまま使う（Temporal.hlsl）。
	// 奥行きは書かずに「同じか手前なら描く」で比べるので、ほかの物に隠れた所には印が付かない
	// 印の画像は、前のフレームから t13 に付いたままになっている（下で付ける）。描き込み先にする前に外す
	// （読むほうに付けたまま描き込み先にすると、D3D11 の警告になる）
	constexpr UINT DYNAMIC_MASK_SLOT = 13;
	ID3D11ShaderResourceView* noSource = nullptr;
	m_context->PSSetShaderResources(DYNAMIC_MASK_SLOT, 1, &noSource);

	ID3D11RenderTargetView* maskTarget = m_dynamicMask.GetRenderTargetView();
	m_context->ClearRenderTargetView(maskTarget, clearColor);
	m_context->OMSetRenderTargets(1, &maskTarget, m_depth.GetDepthStencilView());
	m_context->OMSetDepthStencilState(m_depthReadState.Get(), 0);
	m_context->PSSetShader(m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSDynamicMask"), nullptr, 0);
	for (const uint32_t index : m_gbufferVisibleItems)
	{
		const DrawItem& item = items[index];
		if (!item.isDynamic)
		{
			continue;
		}
		UpdateObjectConstants(item);
		item.mesh->Draw(m_context);
	}

	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	UnbindShaderResources();

	// できあがった印を、1フレームの間ずっと t13 に付けておく（Common.hlsli の g_sceneDynamicMask）。
	// 影・SSAO・映り込みが、動くキャラクターの上では「散らし方の模様」をフレームごとに変えないようにするのに使う
	ID3D11ShaderResourceView* maskSource = m_dynamicMask.GetShaderResourceView();
	m_context->PSSetShaderResources(DYNAMIC_MASK_SLOT, 1, &maskSource);
}

void SceneRenderer::RenderAmbientOcclusion()
{
	const uint32_t occlusionWidth = m_ambientOcclusion.GetWidth();
	const uint32_t occlusionHeight = m_ambientOcclusion.GetHeight();

	// t2 に面の向き、t3 に奥行きを渡す（Post.hlsl の番号と合わせる）
	ID3D11ShaderResourceView* occlusionSources[] = { nullptr, nullptr, m_normalRoughness.GetShaderResourceView(), m_depth.GetShaderResourceView() };
	SetPassConstants(LightingSettings::AMBIENT_OCCLUSION_RADIUS, LightingSettings::AMBIENT_OCCLUSION_STRENGTH, 0.0f, 0.0f);
	DrawFullscreen(AMBIENT_OCCLUSION_SHADER_FILE, "PSAmbientOcclusion", m_ambientOcclusion.GetRenderTargetView(), occlusionWidth, occlusionHeight,
		occlusionSources, static_cast<uint32_t>(std::size(occlusionSources)));

	// 横にぼかしてから、縦にぼかす。面の向き（t2）も渡して、角をまたいでにじませないようにする
	ID3D11ShaderResourceView* horizontalSources[] = { m_ambientOcclusion.GetShaderResourceView(), nullptr, m_normalRoughness.GetShaderResourceView(), m_depth.GetShaderResourceView() };
	SetPassConstants(1.0f / static_cast<float>(occlusionWidth), 0.0f, 0.0f, 0.0f);
	DrawFullscreen(AMBIENT_OCCLUSION_SHADER_FILE, "PSAmbientOcclusionBlur", m_ambientOcclusionBlur.GetRenderTargetView(), occlusionWidth, occlusionHeight,
		horizontalSources, static_cast<uint32_t>(std::size(horizontalSources)));

	ID3D11ShaderResourceView* verticalSources[] = { m_ambientOcclusionBlur.GetShaderResourceView(), nullptr, m_normalRoughness.GetShaderResourceView(), m_depth.GetShaderResourceView() };
	SetPassConstants(0.0f, 1.0f / static_cast<float>(occlusionHeight), 0.0f, 0.0f);
	DrawFullscreen(AMBIENT_OCCLUSION_SHADER_FILE, "PSAmbientOcclusionBlur", m_ambientOcclusion.GetRenderTargetView(), occlusionWidth, occlusionHeight,
		verticalSources, static_cast<uint32_t>(std::size(verticalSources)));
}

void SceneRenderer::RenderLighting()
{
	ID3D11ShaderResourceView* sources[] =
	{
		m_albedoMetallic.GetShaderResourceView(),
		m_normalRoughness.GetShaderResourceView(),
		m_emissiveOcclusion.GetShaderResourceView(),
		m_depth.GetShaderResourceView(),
		m_shadowMap.GetShaderResourceView(),
		m_skyCube.GetShaderResourceView(),
		m_ambientOcclusion.GetShaderResourceView(),
		m_characterShadowMap.GetShaderResourceView(),	// t7：キャラクターだけの、月から見た影の地図
	};
	// b3：キャラクターの影の地図の読み方と、真下の丸い影（RenderCharacterShadowMaps が送った値）
	constexpr UINT CHARACTER_SHADOW_CONSTANT_SLOT = 3;
	ID3D11Buffer* characterShadowBuffer = m_characterShadowBuffer.GetBuffer();
	m_context->PSSetConstantBuffers(CHARACTER_SHADOW_CONSTANT_SLOT, 1, &characterShadowBuffer);

	// 描き込み先は 2 枚：光の計算が済んだ色（HDR）と、映り込みのくぼみの暗さ（映り込みのパスが読む）。
	// 画面全体を描く道具（FullscreenDrawer）は 1 枚にしか描けないので、ここでは同じ手順を直接書く
	ID3D11RenderTargetView* targets[] = { m_hdr.GetRenderTargetView(), m_specularOcclusion.GetRenderTargetView() };
	m_context->OMSetRenderTargets(static_cast<UINT>(std::size(targets)), targets, nullptr);
	SetViewport(m_width, m_height);
	m_context->RSSetState(m_rasterizerState.Get());
	m_context->OMSetDepthStencilState(m_depthDisabledState.Get(), 0);
	m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_context->VSSetShader(m_shaders->GetVertexShader(FULLSCREEN_SHADER_FILE, "VSMain"), nullptr, 0);
	m_context->PSSetShader(m_shaders->GetPixelShader(LIGHTING_SHADER_FILE, "PSMain"), nullptr, 0);
	m_context->PSSetShaderResources(0, static_cast<UINT>(std::size(sources)), sources);
	constexpr UINT FULLSCREEN_TRIANGLE_VERTEX_COUNT = 3;
	m_context->Draw(FULLSCREEN_TRIANGLE_VERTEX_COUNT, 0);

	// 描いた画像を、次のパスが読めるように外す
	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	ID3D11ShaderResourceView* empty[std::size(sources)] = {};
	m_context->PSSetShaderResources(0, static_cast<UINT>(std::size(empty)), empty);
}

void SceneRenderer::RenderZoneShade(const RenderWorld& world)
{
	// 敵の予告は、光を足して描く。明るい床の上では、範囲ぜんたいが「色かぶり」に見えて、危ない範囲として読みにくい。
	// 先に、範囲の中の床だけを少し暗くしておくと、後から足すふちの線と面の色が浮いて見える。
	// 2 段で描く：1. 予告の板を、暗くする量（0～1）として m_zoneShade に描く（重なった所は大きいほうを残す）。
	//             2. 全画面で 1 回だけ、HDR の絵に「暗くする量に応じた明るさ」を掛ける。
	// 予告ごとに直接掛け算すると、2 枚重なった所は 0.58 × 0.58 で、二重に暗くなっていた。
	// 奥行きは「読むだけ」で比べるので、範囲の中に立っている猫や敵（床より手前）は暗くならない
	m_hasZoneShade = false;
	bool hasZone = false;
	for (const DrawItem& item : world.GetDrawItems())
	{
		if (item.isGlow && IsZoneShadeKind(item.material.kind))
		{
			hasZone = true;
			break;
		}
	}
	if (!hasZone)
	{
		return;
	}

	// 1. 暗くする量を描く
	m_hasZoneShade = true;
	const float clearAmount[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	m_context->ClearRenderTargetView(m_zoneShade.GetRenderTargetView(), clearAmount);
	ID3D11RenderTargetView* shadeTarget = m_zoneShade.GetRenderTargetView();
	m_context->OMSetRenderTargets(1, &shadeTarget, m_depth.GetReadOnlyDepthStencilView());
	SetViewport(m_width, m_height);
	m_context->RSSetState(m_noCullRasterizerState.Get());
	m_context->OMSetDepthStencilState(m_depthReadState.Get(), 0);
	m_context->OMSetBlendState(m_maxBlendState.Get(), nullptr, 0xFFFFFFFF);

	m_context->IASetInputLayout(m_shaders->GetMeshInputLayout());
	m_context->VSSetShader(m_shaders->GetVertexShader(MESH_SHADER_FILE, "VSMain"), nullptr, 0);
	m_context->PSSetShader(m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSGlowShade"), nullptr, 0);

	for (const DrawItem& item : world.GetDrawItems())
	{
		if (!item.isGlow || !IsZoneShadeKind(item.material.kind))
		{
			continue;
		}
		UpdateObjectConstants(item);
		item.mesh->Draw(m_context);
	}

	// 2. 全画面で 1 回、HDR の絵に掛ける（掛け算で混ぜる。t5 = 暗くする量。Mesh.hlsl の t0～t4 は模様と奥行きが使う番号なので、空いている t5 にする）
	ID3D11RenderTargetView* hdrTarget = m_hdr.GetRenderTargetView();
	m_context->OMSetRenderTargets(1, &hdrTarget, nullptr);
	m_context->OMSetDepthStencilState(m_depthDisabledState.Get(), 0);
	m_context->OMSetBlendState(m_multiplyBlendState.Get(), nullptr, 0xFFFFFFFF);
	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_context->VSSetShader(m_shaders->GetVertexShader(FULLSCREEN_SHADER_FILE, "VSMain"), nullptr, 0);
	m_context->PSSetShader(m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSZoneShadeApply"), nullptr, 0);
	ID3D11ShaderResourceView* shadeSource = m_zoneShade.GetShaderResourceView();
	constexpr UINT ZONE_SHADE_SLOT = 5;
	m_context->PSSetShaderResources(ZONE_SHADE_SLOT, 1, &shadeSource);
	constexpr UINT FULLSCREEN_TRIANGLE_VERTEX_COUNT = 3;
	m_context->Draw(FULLSCREEN_TRIANGLE_VERTEX_COUNT, 0);

	ID3D11ShaderResourceView* emptySource = nullptr;
	m_context->PSSetShaderResources(ZONE_SHADE_SLOT, 1, &emptySource);
	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
}

bool SceneRenderer::IsZoneShadeKind(MaterialKind kind)
{
	// 敵の予告の形の板だけ（床に貼る、危ない範囲）
	return kind == MaterialKind::GlowAoe || kind == MaterialKind::GlowSector
		|| kind == MaterialKind::GlowDonut || kind == MaterialKind::GlowRect;
}

void SceneRenderer::RenderGlow(const RenderWorld& world)
{
	// 確認用の表示（色だけ・面の向きだけ、など）では、G バッファの中身をそのまま見せたいので、光るもの・予告の暗さ・光の粒を描かない
	if (m_debugView != 0)
	{
		m_hasZoneShade = false;
		return;
	}

	RenderZoneShade(world);

	// 奥行きは「読むだけ」で付けるので、壁や体の後ろにある光はちゃんと隠れる
	// 2 枚目の描き込み先に「動く光るものの印」を付けて、色と一緒に描く（印は大きいほうを残す）。印は、TAA が使う。
	// TAA が切のときは、印は使わないが、2 枚目は付けたままにする。光るもののシェーダー（PSGlow）は
	// いつも 2 枚目にも書くので、付けていないと、D3D11 が「描き込み先が付いていない」という警告を出すため
	// 3 枚目には「舞台の光るもの（動かないが、奥行きを書かない光）の印」を描く（TAA が、前の絵を混ぜすぎないように使う）
	ID3D11RenderTargetView* targets[] = { m_hdr.GetRenderTargetView(), m_temporalPass.GetGlowMaskTarget(), m_temporalPass.GetStaticGlowMaskTarget() };
	const float clearMask[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	m_context->ClearRenderTargetView(targets[1], clearMask);
	m_context->ClearRenderTargetView(targets[2], clearMask);
	m_context->OMSetRenderTargets(static_cast<UINT>(std::size(targets)), targets, m_depth.GetReadOnlyDepthStencilView());
	SetViewport(m_width, m_height);
	m_context->RSSetState(m_noCullRasterizerState.Get());
	m_context->OMSetDepthStencilState(m_depthReadState.Get(), 0);
	m_context->OMSetBlendState(m_temporalPass.GetGlowBlendState(), nullptr, 0xFFFFFFFF);

	m_context->IASetInputLayout(m_shaders->GetMeshInputLayout());
	m_context->VSSetShader(m_shaders->GetVertexShader(MESH_SHADER_FILE, "VSMain"), nullptr, 0);
	m_context->PSSetShader(m_shaders->GetPixelShader(MESH_SHADER_FILE, "PSGlow"), nullptr, 0);

	// 同じ奥行きを、画像としても t4 に付ける（Mesh.hlsl の g_sceneDepth）。大きな光の板が物と交わる所を、なめらかに消すため（ソフトパーティクル）。
	// 奥行きは「読むだけ」で付けているので、読む画像として同時に付けても D3D11 のエラーにならない。t0～t3 は G バッファを描くときの模様が使う番号
	constexpr UINT GLOW_DEPTH_SLOT = 4;
	ID3D11ShaderResourceView* depthSource = m_depth.GetShaderResourceView();
	m_context->PSSetShaderResources(GLOW_DEPTH_SLOT, 1, &depthSource);

	for (const DrawItem& item : world.GetDrawItems())
	{
		if (!item.isGlow)
		{
			continue;
		}
		UpdateObjectConstants(item);
		item.mesh->Draw(m_context);
	}

	RenderParticles(world);

	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	UnbindShaderResources();
}

bool SceneRenderer::CreateParticleBuffers()
{
	// 頂点：毎フレーム CPU から書き込むので、「書き込める」設定で作る
	D3D11_BUFFER_DESC vertexDescription{};
	vertexDescription.ByteWidth = MAX_PARTICLE_COUNT * VERTICES_PER_PARTICLE * sizeof(MeshVertex);
	vertexDescription.Usage = D3D11_USAGE_DYNAMIC;
	vertexDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	vertexDescription.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (FAILED(m_device->CreateBuffer(&vertexDescription, nullptr, &m_particleVertexBuffer)))
	{
		return false;
	}

	// つなぐ順番：四角1つを三角形2つで描く。角の番号は 0 = 左上、1 = 右上、2 = 右下、3 = 左下
	std::vector<uint32_t> indices(MAX_PARTICLE_COUNT * INDICES_PER_PARTICLE);
	for (uint32_t i = 0; i < MAX_PARTICLE_COUNT; i++)
	{
		const uint32_t base = i * VERTICES_PER_PARTICLE;
		uint32_t* target = &indices[static_cast<size_t>(i) * INDICES_PER_PARTICLE];
		target[0] = base;
		target[1] = base + 1;
		target[2] = base + 2;
		target[3] = base;
		target[4] = base + 2;
		target[5] = base + 3;
	}
	D3D11_BUFFER_DESC indexDescription{};
	indexDescription.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint32_t));
	indexDescription.Usage = D3D11_USAGE_IMMUTABLE;
	indexDescription.BindFlags = D3D11_BIND_INDEX_BUFFER;
	D3D11_SUBRESOURCE_DATA indexData{};
	indexData.pSysMem = indices.data();
	return SUCCEEDED(m_device->CreateBuffer(&indexDescription, &indexData, &m_particleIndexBuffer));
}

void SceneRenderer::RenderParticles(const RenderWorld& world)
{
	const std::vector<ParticleSprite>& particles = world.GetParticles();
	const uint32_t count = std::min(static_cast<uint32_t>(particles.size()), MAX_PARTICLE_COUNT);
	if (count == 0)
	{
		return;
	}

	// 前の中身は捨てて、今回の粒の四角を書き込む
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (FAILED(m_context->Map(m_particleVertexBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
	{
		return;
	}
	MeshVertex* vertices = static_cast<MeshVertex*>(mapped.pData);
	const XMVECTOR right = XMLoadFloat3(&m_cameraRight);
	const XMVECTOR up = XMLoadFloat3(&m_cameraUp);
	const XMVECTOR forward = XMVector3Cross(right, up);

	// 尾がこれより短い（またはカメラの奥行きの向きにしか伸びていない）粒は、丸いまま描く
	constexpr float MIN_TAIL_LENGTH = 0.02f;
	const XMFLOAT2 corners[VERTICES_PER_PARTICLE] = { XMFLOAT2(-0.5f, 0.5f), XMFLOAT2(0.5f, 0.5f), XMFLOAT2(0.5f, -0.5f), XMFLOAT2(-0.5f, -0.5f) };
	for (uint32_t i = 0; i < count; i++)
	{
		const ParticleSprite& particle = particles[i];
		const XMVECTOR center = XMLoadFloat3(&particle.position);

		// 四角の横の辺と縦の辺。丸い粒は、カメラの右と上をそのまま使う。
		// 尾のある粒は、縦の辺を尾の向きにそろえ、後ろ側だけ尾の長さぶん伸ばす（横の辺は、尾とカメラの奥行きの両方に垂直な向き）
		XMVECTOR side = right;
		XMVECTOR along = up;
		float tailLength = 0.0f;
		const XMVECTOR tail = XMLoadFloat3(&particle.tail);
		const XMVECTOR tailSide = XMVector3Cross(tail, forward);
		if (XMVectorGetX(XMVector3Length(tailSide)) > MIN_TAIL_LENGTH)
		{
			tailLength = XMVectorGetX(XMVector3Length(tail));
			side = XMVector3Normalize(tailSide);
			along = -XMVector3Normalize(tail);
		}
		for (uint32_t corner = 0; corner < VERTICES_PER_PARTICLE; corner++)
		{
			// 粒の中心から、横と縦の向きへ、大きさの半分ずつずらした点が四角の角になる（後ろ側の2つの角は、尾のぶん遠くへ）
			MeshVertex& vertex = vertices[i * VERTICES_PER_PARTICLE + corner];
			const float alongOffset = corners[corner].y * particle.size - ((corners[corner].y < 0.0f) ? tailLength : 0.0f);
			XMStoreFloat3(&vertex.position, center + side * (corners[corner].x * particle.size) + along * alongOffset);
			vertex.normal = XMFLOAT3(0.0f, 1.0f, 0.0f);
			vertex.uv = XMFLOAT2(corners[corner].x + 0.5f, 0.5f - corners[corner].y);
			vertex.color = XMFLOAT4(particle.color.x, particle.color.y, particle.color.z, 1.0f);
		}
	}
	m_context->Unmap(m_particleVertexBuffer.Get(), 0);

	// 粒はもう置く場所まで計算してあるので、動かさずに描く。色は頂点に入れてあるので、材質の光は白にする
	DrawItem item;
	XMStoreFloat4x4(&item.world, XMMatrixIdentity());
	item.material.kind = MaterialKind::GlowSoft;
	item.material.emissive = XMFLOAT3(1.0f, 1.0f, 1.0f);

	// 粒はどれも動くので、「動く光るもの」として、ずらさずに描き、印を付ける（動くキャラクターと同じ理由。Mesh.hlsl の PSGlow）
	item.isGlow = true;
	item.isDynamic = true;
	UpdateObjectConstants(item);

	const UINT stride = sizeof(MeshVertex);
	const UINT offset = 0;
	m_context->IASetVertexBuffers(0, 1, m_particleVertexBuffer.GetAddressOf(), &stride, &offset);
	m_context->IASetIndexBuffer(m_particleIndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_context->DrawIndexed(count * INDICES_PER_PARTICLE, 0, 0);
}

// 光の計算が済んだ絵に、映り込み → 霧と光のすじ → ピントのぼけ、の順でかける。
// どのパスも「今の絵を読んで、もう1枚のほうへ描く」ので、1パス終わるごとに、2枚の役目を入れ替える
void SceneRenderer::RenderPostPasses(const RenderWorld& world)
{
	m_currentHdr = &m_hdr;

	// 確認用の表示（色だけ・面の向きだけ、など）のときは、何も足さずにそのまま見せる
	if (m_debugView != 0)
	{
		return;
	}

	PostPassInputs inputs;
	inputs.depth = m_depth.GetShaderResourceView();
	inputs.normalRoughness = m_normalRoughness.GetShaderResourceView();
	inputs.albedoMetallic = m_albedoMetallic.GetShaderResourceView();
	inputs.shadowMap = m_shadowMap.GetShaderResourceView();
	inputs.skyCube = m_skyCube.GetShaderResourceView();
	inputs.specularOcclusion = m_specularOcclusion.GetShaderResourceView();
	inputs.zoneShade = m_hasZoneShade ? m_zoneShade.GetShaderResourceView() : nullptr;
	inputs.width = m_width;
	inputs.height = m_height;
	RenderTexture* next = &m_hdrScratch;

	m_profiler.Mark(m_context, "reflection");
	inputs.color = m_currentHdr->GetShaderResourceView();
	m_reflectionPass.Render(m_drawer, inputs, world, next->GetRenderTargetView());
	std::swap(m_currentHdr, next);

	m_profiler.Mark(m_context, "volumetric");
	inputs.color = m_currentHdr->GetShaderResourceView();
	m_volumetricPass.Render(m_drawer, inputs, world, next->GetRenderTargetView());
	std::swap(m_currentHdr, next);

	m_profiler.Mark(m_context, "depth_of_field");
	inputs.color = m_currentHdr->GetShaderResourceView();
	m_depthOfFieldPass.Render(m_drawer, inputs, world, next->GetRenderTargetView());
	std::swap(m_currentHdr, next);
}

void SceneRenderer::RenderBloom()
{
	// 半分・その半分…と縮めていく。小さい段ほど、広い範囲のにじみになる
	for (uint32_t mip = 0; mip < FilmSettings::BLOOM_MIP_COUNT; mip++)
	{
		const bool isFirst = (mip == 0);
		ID3D11ShaderResourceView* source = isFirst ? m_finishedHdr : m_bloomDown.GetMipShaderResourceView(mip - 1);
		const float sourceWidth = static_cast<float>(isFirst ? m_width : m_bloomDown.GetWidth(mip - 1));
		const float sourceHeight = static_cast<float>(isFirst ? m_height : m_bloomDown.GetHeight(mip - 1));
		SetPassConstants(1.0f / sourceWidth, 1.0f / sourceHeight, isFirst ? 1.0f : 0.0f, 0.0f);
		DrawFullscreen(POST_SHADER_FILE, "PSBloomDownsample", m_bloomDown.GetRenderTargetView(mip),
			m_bloomDown.GetWidth(mip), m_bloomDown.GetHeight(mip), &source, 1);
	}

	// いちばん小さい段から順に、広げながら足し戻していく。
	// 段ごとに重みを掛けて足すので、細かい段（芯の強い小さなにじみ）と粗い段（広くやわらかいにじみ）の割合を変えられる
	const uint32_t lastMip = FilmSettings::BLOOM_MIP_COUNT - 1;
	for (uint32_t step = 1; step <= lastMip; step++)
	{
		const uint32_t mip = lastMip - step;
		const bool isFirst = (step == 1);
		ID3D11ShaderResourceView* sources[] =
		{
			isFirst ? m_bloomDown.GetMipShaderResourceView(lastMip) : m_bloomUp.GetMipShaderResourceView(mip + 1),
			m_bloomDown.GetMipShaderResourceView(mip),
		};
		// 最初の1回は、いちばん小さい段そのものを読むので、その段の重みを掛ける。2回目からは足し終わった絵なので 1 のまま
		const float coarseWeight = isFirst ? FilmSettings::BLOOM_MIP_WEIGHTS[lastMip] : 1.0f;
		SetPassConstants(1.0f / static_cast<float>(m_bloomDown.GetWidth(mip + 1)), 1.0f / static_cast<float>(m_bloomDown.GetHeight(mip + 1)),
			FilmSettings::BLOOM_MIP_WEIGHTS[mip], coarseWeight);
		DrawFullscreen(POST_SHADER_FILE, "PSBloomUpsample", m_bloomUp.GetRenderTargetView(mip),
			m_bloomUp.GetWidth(mip), m_bloomUp.GetHeight(mip), sources, static_cast<uint32_t>(std::size(sources)));
	}

	// 光のすじ（アナモルフィック）：少し縮めた段から、とても明るい所だけを横に伸ばす。
	// 1回目は細かい間隔で（しきい値もここでかける）、2回目は広い間隔で読んで、長くなめらかなすじにする
	const float streakTexelWidth = 1.0f / static_cast<float>(m_streak.GetWidth());
	ID3D11ShaderResourceView* streakSource = m_bloomDown.GetMipShaderResourceView(FilmSettings::STREAK_SOURCE_MIP);
	SetPassConstants(streakTexelWidth, FilmSettings::STREAK_FIRST_SPACING, FilmSettings::STREAK_THRESHOLD, m_exposure);
	DrawFullscreen(POST_SHADER_FILE, "PSBloomStreak", m_streak.GetRenderTargetView(), m_streak.GetWidth(), m_streak.GetHeight(), &streakSource, 1);

	ID3D11ShaderResourceView* streakFirst = m_streak.GetShaderResourceView();
	SetPassConstants(streakTexelWidth, FilmSettings::STREAK_SECOND_SPACING, 0.0f, m_exposure);
	DrawFullscreen(POST_SHADER_FILE, "PSBloomStreak", m_streakWide.GetRenderTargetView(), m_streakWide.GetWidth(), m_streakWide.GetHeight(), &streakFirst, 1);
}

void SceneRenderer::RenderTonemapAndAntialias()
{
	// 段に掛けた重みの合計だけ明るくなっているので、合計で割って平均にする
	float bloomWeightSum = 0.0f;
	for (uint32_t mip = 0; mip < FilmSettings::BLOOM_MIP_COUNT; mip++)
	{
		bloomWeightSum += FilmSettings::BLOOM_MIP_WEIGHTS[mip];
	}
	const float bloomStrength = FilmSettings::BLOOM_STRENGTH / bloomWeightSum;

	// トーンマップと色の調整。t0 = 絵、t1 = ブルーム、t2 = 光のすじ
	ID3D11ShaderResourceView* tonemapSources[] =
	{
		m_finishedHdr,
		m_bloomUp.GetMipShaderResourceView(0),
		m_streakWide.GetShaderResourceView(),
	};
	m_drawer.SetPassConstants(
		XMFLOAT4(bloomStrength, FilmSettings::STREAK_STRENGTH, FilmSettings::CHROMATIC_ABERRATION, FilmSettings::GRADE_BLACK_LIFT),
		XMFLOAT4(FilmSettings::GRADE_CONTRAST, FilmSettings::GRADE_SATURATION, FilmSettings::GRADE_SHADOW_TINT, FilmSettings::GRADE_HIGHLIGHT_TINT));
	DrawFullscreen(POST_SHADER_FILE, "PSTonemap", m_tonemapped.GetRenderTargetView(), m_width, m_height,
		tonemapSources, static_cast<uint32_t>(std::size(tonemapSources)));

	// ギザギザ消し → ぼやけを戻すシャープ → 四すみの暗さ → フィルムの粒。
	// 粒は FXAA にぼかされないよう、いちばん最後にかける
	// FXAA は、時間方向のアンチエイリアス（TAA）が入でもかける。動くキャラクターと動く光るものには前のフレームの絵を少ししか混ぜないので、
	// そのふちのギザギザとちらつきは FXAA が消す（--flicker で、外すとキャラクターの上のちらつきが 2.8 → 4.1 / 255、
	// arena_low を 1 ピクセルずつ振ったときが 1.41 → 1.49 / 255 に増えた）。TAA でなめらかになった所は、FXAA が輪郭と見なさないので、
	// 二重にぼけることはほぼ無い。
	// TAA は絵が少し甘くなるので、入のときはシャープを強める。4 つめの値は、FXAA をかけるか（1 = かける、0 = かけない）
	const bool isTemporalActive = IsTemporalActive();
	SetPassConstants(isTemporalActive ? FilmSettings::SHARPEN_STRENGTH_WITH_TEMPORAL : FilmSettings::SHARPEN_STRENGTH,
		FilmSettings::VIGNETTE_STRENGTH, FilmSettings::GRAIN_STRENGTH, 1.0f);
	ID3D11ShaderResourceView* antialiasSource = m_tonemapped.GetShaderResourceView();
	DrawFullscreen(POST_SHADER_FILE, "PSFxaa", m_output.GetRenderTargetView(), m_width, m_height, &antialiasSource, 1);
}

void SceneRenderer::DrawFullscreen(const std::string& shaderFile, const std::string& entryPoint, ID3D11RenderTargetView* target,
	uint32_t targetWidth, uint32_t targetHeight, ID3D11ShaderResourceView* const* sources, uint32_t sourceCount)
{
	m_drawer.Draw(shaderFile, entryPoint, target, targetWidth, targetHeight, sources, sourceCount);
}

void SceneRenderer::SetPassConstants(float x0, float y0, float z0, float w0)
{
	m_drawer.SetPassConstants(XMFLOAT4(x0, y0, z0, w0), XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));
}

void SceneRenderer::SetViewport(uint32_t width, uint32_t height)
{
	D3D11_VIEWPORT viewport{};
	viewport.Width = static_cast<float>(width);
	viewport.Height = static_cast<float>(height);
	viewport.MaxDepth = 1.0f;
	m_context->RSSetViewports(1, &viewport);
}

void SceneRenderer::UnbindShaderResources()
{
	ID3D11ShaderResourceView* empty[SHADER_RESOURCE_SLOT_COUNT] = {};
	m_context->PSSetShaderResources(0, SHADER_RESOURCE_SLOT_COUNT, empty);
}
