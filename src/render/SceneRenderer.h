#pragma once
#include <cstdint>
#include <string>
#include <d3d11.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include "render/Camera.h"
#include "render/ConstantBuffer.h"
#include "render/DepthOfFieldPass.h"
#include "render/DepthTexture.h"
#include "render/FilmSettings.h"
#include "render/FullscreenDrawer.h"
#include "render/GpuProfiler.h"
#include "render/LightingSettings.h"
#include "render/PostPassInputs.h"
#include "render/ReflectionPass.h"
#include "render/RenderTexture.h"
#include "render/RenderWorld.h"
#include "render/ShaderLibrary.h"
#include "render/VolumetricPass.h"

// 1フレームの絵を作る手順をまとめたクラス。次の順番で描く。
//   1. 影の画像（太陽から見た奥行き）
//   2. G バッファ（表面の色・向き・ざらつき）
//   3. SSAO（くぼみの暗さ）
//   4. ライティング（太陽・空・点光源・霧）と、光るもの（羽・炎・光の粒）
//   5. 後処理のパス：映り込み（ReflectionPass）→ 霧と光のすじ（VolumetricPass）→ ピントのぼけ（DepthOfFieldPass）
//   6. ブルーム（光のにじみ）
//   7. トーンマップ（画面に出せる色へ）
//   8. FXAA（ギザギザ消し）
// 5 のパスは、それぞれ別のクラス・別のシェーダーのファイルになっている（1つを直しても、ほかに響かないように）。
// できあがった絵は GetOutput で受け取り、ウィンドウに映すか png に保存する。
class SceneRenderer
{
public:
	bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context, ShaderLibrary* shaders, uint32_t width, uint32_t height);
	void Render(const RenderWorld& world, const Camera& camera);

	// 起動時に焼き込んだ床と壁の模様を受け取る（TextureBaker が作る）
	void SetSurfaceTextures(ID3D11ShaderResourceView* floorA, ID3D11ShaderResourceView* floorB,
		ID3D11ShaderResourceView* wallA, ID3D11ShaderResourceView* wallB);

	// 影を落とす範囲。小さいステージなので、ステージ全体が入る球を1つ決めて、その中だけ影を作る
	void SetShadowBounds(const DirectX::XMFLOAT3& center, float radius);

	// "final" 以外を選ぶと、途中の情報をそのまま表示する（albedo / normal / roughness / ao / shadow / metallic）
	void SetDebugView(const std::string& name);
	void SetExposure(float exposure);

	const RenderTexture& GetOutput() const;

	// 手順の区切りごとに GPU の時間を測る道具（計測モードが、有効にして結果を読む）
	GpuProfiler& GetProfiler();

private:
	// Common.hlsli の FrameConstants と同じ並びにすること
	struct FrameConstants
	{
		DirectX::XMFLOAT4X4 view;
		DirectX::XMFLOAT4X4 proj;
		DirectX::XMFLOAT4X4 viewProj;
		DirectX::XMFLOAT4X4 invViewProj;
		DirectX::XMFLOAT4X4 shadowViewProj;
		DirectX::XMFLOAT4 cameraPos;
		DirectX::XMFLOAT4 sunDirection;
		DirectX::XMFLOAT4 sunColor;
		DirectX::XMFLOAT4 screenSize;
		DirectX::XMFLOAT4 fogParams;
		DirectX::XMFLOAT4 misc;
		DirectX::XMFLOAT4 lightPosRadius[16];
		DirectX::XMFLOAT4 lightColor[16];
	};

	// Mesh.hlsl の ObjectConstants と同じ並びにすること
	struct ObjectConstants
	{
		DirectX::XMFLOAT4X4 world;
		DirectX::XMFLOAT4X4 worldInverseTranspose;
		DirectX::XMFLOAT4 baseColor;
		DirectX::XMFLOAT4 materialParams;
		DirectX::XMFLOAT4 emissive;
	};

	// Post.hlsl の PassConstants と同じ並びにすること
	struct PassConstants
	{
		DirectX::XMFLOAT4 params0;
		DirectX::XMFLOAT4 params1;
	};

	ID3D11Device* m_device = nullptr;
	ID3D11DeviceContext* m_context = nullptr;
	ShaderLibrary* m_shaders = nullptr;
	uint32_t m_width = 0;
	uint32_t m_height = 0;

	// --- 描き込み先 ---
	RenderTexture m_albedoMetallic;
	RenderTexture m_normalRoughness;
	RenderTexture m_emissiveOcclusion;
	DepthTexture m_depth;
	DepthTexture m_shadowMap;
	RenderTexture m_ambientOcclusion;
	RenderTexture m_ambientOcclusionBlur;
	// （光・影のための画像を足すときは、この行のすぐ下に足す）

	// 光の計算が済んだ絵（HDR）。後処理のパスは、片方を読んでもう片方へ描き、1パス終わるごとに役目を入れ替える。
	// m_currentHdr が、今いちばん新しい絵のあるほうを指す
	RenderTexture m_hdr;
	RenderTexture m_hdrScratch;
	RenderTexture* m_currentHdr = nullptr;

	RenderTexture m_bloomDown;
	RenderTexture m_bloomUp;
	// （仕上げ（ブルーム・色の調整）のための画像を足すときは、この行のすぐ下に足す）
	// 横に伸びる光のすじ（アナモルフィック）。1回目で m_streak へ、2回目で m_streakWide へ伸ばし、トーンマップで足す
	RenderTexture m_streak;
	RenderTexture m_streakWide;

	RenderTexture m_tonemapped;
	RenderTexture m_output;
	RenderTexture m_skyCube;

	// --- 後処理のパス（かける順） ---
	FullscreenDrawer m_drawer;
	GpuProfiler m_profiler;
	ReflectionPass m_reflectionPass;
	VolumetricPass m_volumetricPass;
	DepthOfFieldPass m_depthOfFieldPass;

	// --- 設定のかたまり ---
	ConstantBuffer m_frameBuffer;
	ConstantBuffer m_objectBuffer;
	ConstantBuffer m_passBuffer;
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_rasterizerState;
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_shadowRasterizerState;
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_noCullRasterizerState;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthReadState;
	Microsoft::WRL::ComPtr<ID3D11BlendState> m_additiveBlendState;

	// 光の粒をまとめて描くための入れ物。頂点は毎フレーム書き換える（粒1つにつき、四角の角 4 つ）。
	// 頂点をつなぐ順番は、どの粒でも同じ形なので、最初に1回だけ作っておく
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_particleVertexBuffer;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_particleIndexBuffer;

	// カメラの右と上の向き。粒の四角を、カメラのほうへ向けるのに使う
	DirectX::XMFLOAT3 m_cameraRight = DirectX::XMFLOAT3(1.0f, 0.0f, 0.0f);
	DirectX::XMFLOAT3 m_cameraUp = DirectX::XMFLOAT3(0.0f, 1.0f, 0.0f);
	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthWriteState;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthDisabledState;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> m_linearWrapSampler;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> m_linearClampSampler;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> m_pointClampSampler;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> m_shadowSampler;

	// G バッファで描く物の順番。毎フレーム作り直すが、入れ物は使い回して、確保し直さない
	struct SortedDraw
	{
		float distanceSquared;
		uint32_t itemIndex;
	};
	std::vector<uint32_t> m_gbufferVisibleItems;	// 写る物（足した順。色を描く順）
	std::vector<SortedDraw> m_depthPrepassOrder;	// 奥行きだけ先に描く物（カメラに近い順）

	ID3D11ShaderResourceView* m_surfaceTextures[4] = {};
	DirectX::XMFLOAT3 m_shadowCenter = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	float m_shadowRadius = DEFAULT_SHADOW_RADIUS;
	DirectX::XMFLOAT3 m_bakedSunDirection = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	bool m_isBakedNight = false;
	int m_debugView = 0;
	float m_exposure = FilmSettings::DEFAULT_EXPOSURE;

	bool CreateStates();
	void UpdateFrameConstants(const RenderWorld& world, const Camera& camera);
	// isNormalMatrixNeeded が false なら、面の向き用の逆行列を計算しない（影・奥行きだけの描画用）
	void UpdateObjectConstants(const DrawItem& item, bool isNormalMatrixNeeded = true);
	void BakeSkyIfNeeded(const RenderWorld& world);
	void RenderShadowMap(const RenderWorld& world);
	// カメラの視錐台の外にある物は描かない。奥行きだけを近い順に先に描いてから、色を足した順に描く
	void RenderGBuffer(const RenderWorld& world, const Camera& camera);
	void RenderAmbientOcclusion();
	void RenderLighting();

	// 光るもの（羽・炎・光の粒）を、光の計算が済んだ絵の上に足す
	void RenderGlow(const RenderWorld& world);

	// 映り込み → 霧と光のすじ → ピントのぼけ、の順でかける
	void RenderPostPasses(const RenderWorld& world);

	// 光の粒を、全部まとめて1回で描く（RenderGlow の中から呼ぶ）
	bool CreateParticleBuffers();
	void RenderParticles(const RenderWorld& world);
	void RenderBloom();
	void RenderTonemapAndAntialias();

	// 画面全体を1回描く。sources は t0 から順に読ませる画像
	void DrawFullscreen(const std::string& shaderFile, const std::string& entryPoint, ID3D11RenderTargetView* target,
		uint32_t targetWidth, uint32_t targetHeight, ID3D11ShaderResourceView* const* sources, uint32_t sourceCount);
	void SetPassConstants(float x0, float y0, float z0, float w0);
	void SetViewport(uint32_t width, uint32_t height);

	// 描き込み先にする画像を、読むほうにも付けたままにすると D3D11 のエラーになるので、パスの終わりに毎回外す
	void UnbindShaderResources();

	// 影・くぼみの暗さ・霧の調整値は LightingSettings.h、ブルーム・四すみの暗さ・露出の調整値は FilmSettings.h にある
	static constexpr uint32_t SKY_CUBE_SIZE = 256;
	static constexpr uint32_t MAX_POINT_LIGHTS = 16;

	// 1フレームに描ける光の粒の数。これを超えたぶんは描かない
	static constexpr uint32_t MAX_PARTICLE_COUNT = 8000;
	static constexpr uint32_t VERTICES_PER_PARTICLE = 4;
	static constexpr uint32_t INDICES_PER_PARTICLE = 6;
	static constexpr uint32_t SHADER_RESOURCE_SLOT_COUNT = 8;
	static constexpr float DEFAULT_SHADOW_RADIUS = 24.0f;
};
