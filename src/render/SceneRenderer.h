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
#include "render/TemporalPass.h"
#include "render/TextureBaker.h"
#include "render/VolumetricPass.h"

// 1フレームの絵を作る手順をまとめたクラス。次の順番で描く。
//   1. 影の画像（太陽から見た奥行き）
//   2. G バッファ（表面の色・向き・ざらつき）
//   3. SSAO（くぼみの暗さ）
//   4. ライティング（太陽・空・点光源・霧）と、光るもの（羽・炎・光の粒）
//   5. 後処理のパス：映り込み（ReflectionPass）→ 霧と光のすじ（VolumetricPass）→ ピントのぼけ（DepthOfFieldPass）
//      → 時間方向のアンチエイリアス（TemporalPass。射影を毎フレーム少しずつずらして描き、前のフレームまでの絵と混ぜる）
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

	// 条件が合ったフレームでしか使わないシェーダー（予告で床を暗くする処理など）を、先にコンパイルしておく。
	// シェーダーは最初に使うときにコンパイルされるので、起動時に 1 フレーム描くだけでは、そのフレームで使わなかったものが残り、
	// 遊んでいる最中の「最初の予告」で画面が 1 秒以上止まる
	void PrecompileConditionalShaders();

	// 影を落とす範囲。小さいステージなので、ステージ全体が入る球を1つ決めて、その中だけ影を作る
	void SetShadowBounds(const DirectX::XMFLOAT3& center, float radius);

	// "final" 以外を選ぶと、途中の情報をそのまま表示する（albedo / normal / roughness / ao / shadow / metallic）
	void SetDebugView(const std::string& name);
	void SetExposure(float exposure);

	// 時間方向のアンチエイリアス（TAA）・射影のずらし・ノイズのフレームごとの変化を、まとめて入れる／切る（既定は入）
	void SetTemporalEnabled(bool isEnabled);

	// 前のフレームまでにためた絵を捨てる。画面の切り替え・カメラが飛んだときに呼ぶ（古い絵が混ざって残像になるのを防ぐ）
	void ResetTemporalHistory();

	const RenderTexture& GetOutput() const;

	// 動くキャラクターが写っている所の印（R8）。ちらつきの計測（--flicker）で、キャラクターの上とそれ以外を分けるのに使う
	const RenderTexture& GetDynamicMask() const;

	// 動く光るものの印（R16_FLOAT。光の明るさそのもの。TemporalPass が持つ）。--flicker で、光の下を分けるのに使う
	const RenderTexture& GetGlowMask() const;

	// 手順の区切りごとに GPU の時間を測る道具（計測モードが、有効にして結果を読む）
	GpuProfiler& GetProfiler();

	// 動かない物だけの影の地図を描き直した回数（計測モードが、取っておいた地図が使い回せているかを見るのに使う）
	uint32_t GetStaticShadowRebuildCount() const;

	// 点光源が 16 個（シェーダーで使える数）を超えたフレームの数と、1 フレームの点光源のいちばん多い数（計測モードのログ用）
	uint32_t GetPointLightOverflowFrameCount() const;
	uint32_t GetMaxPointLightCount() const;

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
		DirectX::XMFLOAT4X4 previousViewProj;	// 前のフレームの viewProj（ずらし無し）
		DirectX::XMFLOAT4 temporalParams;		// xy = 射影のずらし（画面の 0～1 の単位）, z = フレーム番号, w = TAA が入なら 1
	};

	// Mesh.hlsl の ObjectConstants と同じ並びにすること
	struct ObjectConstants
	{
		DirectX::XMFLOAT4X4 world;
		DirectX::XMFLOAT4X4 worldInverseTranspose;
		DirectX::XMFLOAT4 baseColor;
		DirectX::XMFLOAT4 materialParams;
		DirectX::XMFLOAT4 emissive;
		DirectX::XMFLOAT4 objectFlags;	// x = 1 なら、動くキャラクター・動く光（TAA 用の射影のずらしを打ち消して描く）。yzw = 輪郭の光の色
		DirectX::XMFLOAT4 glowFlags;	// 光るものだけ：x = 1 なら動く光るもの、y = 1 なら舞台の光るもの（TAA の印をどちらに書くか）。zw は使わない
	};

	// Post.hlsl の PassConstants と同じ並びにすること
	struct PassConstants
	{
		DirectX::XMFLOAT4 params0;
		DirectX::XMFLOAT4 params1;
	};

	// Lighting.hlsl の CharacterShadowConstants と同じ並びにすること
	static constexpr uint32_t MAX_GROUND_BLOBS = 16;
	struct CharacterShadowConstants
	{
		DirectX::XMFLOAT4 params;							// x = 月から見たキャラクターの地図の1ピクセルの大きさ（m）, y = 真下の丸い影の数, zw は使わない
		DirectX::XMFLOAT4 groundBlobs[MAX_GROUND_BLOBS];	// キャラクター 1 体ぶんの真下の丸い影。x, z = 中心, y = 体のいちばん下の高さ（m）, w = 半径（m）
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
	// 動くキャラクターが写っているピクセルの印（1 = 動く物）。G バッファと一緒に作る
	RenderTexture m_dynamicMask;
	DepthTexture m_depth;
	DepthTexture m_shadowMap;
	RenderTexture m_ambientOcclusion;
	RenderTexture m_ambientOcclusionBlur;
	// （光・影のための画像を足すときは、この行のすぐ下に足す）
	// 動くキャラクター（猫・敵・ボス・リング）だけの、月から見た影の地図。毎フレーム消して描く（RenderCharacterShadowMaps）。
	// 光の計算が t7 で読み、舞台の影より薄く・やわらかく掛ける
	DepthTexture m_characterShadowMap;
	// キャラクターの真下の丸い影を作るための入れ物（使い回す）。包む球と、球をキャラクター 1 体ぶんにまとめるための親の番号
	std::vector<DirectX::BoundingSphere> m_characterSpheres;
	std::vector<uint32_t> m_characterSphereParents;

	// 光の計算が出す「映り込みのくぼみの暗さ」（R32_FLOAT）。映り込みのパスが、空を引く量をそろえるのに読む
	RenderTexture m_specularOcclusion;

	// 動かない物（舞台の置物）だけを描いた影の地図。月から見た範囲か、動かない物の形・置き場所が変わったときだけ描き直し、
	// 毎フレームはこれを m_shadowMap へ写してから、動く物を描き足す。描き直すかどうかは、前に描いたときの一覧と比べて決める
	struct StaticShadowCaster
	{
		const Mesh* mesh;
		DirectX::XMFLOAT4X4 world;
	};
	DepthTexture m_staticShadowMap;
	std::vector<StaticShadowCaster> m_staticShadowCasters;		// 取っておいた地図を描いたときの、動かない物の一覧
	std::vector<StaticShadowCaster> m_frameStaticShadowCasters;	// このフレームの、動かない物の一覧（入れ物は使い回す）
	std::vector<StaticShadowCaster> m_frameShadowCandidates;	// このフレームの、置物の候補（動く物の印が無く、影を落とす物）
	std::vector<StaticShadowCaster> m_previousShadowCandidates;	// 前のフレームの、置物の候補（置き場所が変わったかを比べる）
	std::vector<uint32_t> m_frameShadowCandidateIndices;		// 候補が、描くものの一覧の何番目か
	std::vector<uint8_t> m_isShadowCandidateMoving;				// 候補ごとに、前のフレームから置き場所が変わったことがあれば 1
	std::vector<uint8_t> m_inheritedShadowMoving;				// 並びが変わったフレームに、前の覚えを引き継いで作り直す入れ物（使い回す）
	DirectX::XMFLOAT3 m_staticShadowSunDirection = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	DirectX::XMFLOAT3 m_staticShadowCenter = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	float m_staticShadowRadius = 0.0f;
	bool m_hasStaticShadowMap = false;
	uint32_t m_staticShadowRebuildCount = 0;

	// 前のフレームで動く物を描き足した、影の地図の四角（ピクセル）。次のフレームの始めに、そこだけ取っておいた地図の値に戻す
	std::vector<D3D11_RECT> m_shadowDirtyRects;
	std::vector<D3D11_RECT> m_frameShadowDirtyRects;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_shadowRestoreDepthState;	// 比べずに必ず奥行きを書く（四角を元に戻す用）

	// 光の計算が済んだ絵（HDR）。後処理のパスは、片方を読んでもう片方へ描き、1パス終わるごとに役目を入れ替える。
	// m_currentHdr が、今いちばん新しい絵のあるほうを指す
	RenderTexture m_hdr;
	RenderTexture m_hdrScratch;
	RenderTexture* m_currentHdr = nullptr;

	// ブルームとトーンマップが読む、仕上げ前の絵（HDR）。TAA が入なら TemporalPass の履歴の画像、切なら m_currentHdr。
	// RenderTemporal が毎フレーム決める（TAA の結果を別の画像へ写さずに、そのまま読ませるため）
	ID3D11ShaderResourceView* m_finishedHdr = nullptr;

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
	TemporalPass m_temporalPass;

	// --- 時間方向のアンチエイリアス（TAA）のための、フレームをまたいで覚えておくもの ---
	bool m_isTemporalEnabled = true;
	uint32_t m_frameIndex = 0;
	DirectX::XMFLOAT2 m_jitterPixels = DirectX::XMFLOAT2(0.0f, 0.0f);
	DirectX::XMFLOAT4X4 m_previousViewProj = {};
	DirectX::XMFLOAT3 m_previousCameraPosition = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	bool m_hasPreviousFrame = false;

	// --- 設定のかたまり ---
	ConstantBuffer m_frameBuffer;
	ConstantBuffer m_objectBuffer;
	ConstantBuffer m_passBuffer;
	ConstantBuffer m_characterShadowBuffer;	// 光の計算だけが b3 で読む（CharacterShadowConstants）
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_rasterizerState;
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_shadowRasterizerState;
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_noCullRasterizerState;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthReadState;
	Microsoft::WRL::ComPtr<ID3D11BlendState> m_additiveBlendState;
	// すでにある色に、描いた色を掛ける設定（1 より小さい色を描くと、そこだけ暗くなる）
	Microsoft::WRL::ComPtr<ID3D11BlendState> m_multiplyBlendState;
	// 予告の下の床の暗さ（0～1）を、重なった所では「大きいほう」を残して描くためのブレンド（RenderZoneShade）
	Microsoft::WRL::ComPtr<ID3D11BlendState> m_maxBlendState;
	// 予告の下の床を、どれだけ暗くするか（0～1）。予告の板をここへ描いてから、全画面で 1 回だけ HDR に掛ける（重なっても二重に暗くならない）
	RenderTexture m_zoneShade;
	// このフレームで m_zoneShade を描いたか（予告が無いフレームは描かないので、中身は前のフレームのまま。読ませない）
	bool m_hasZoneShade = false;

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
	// 起動時に焼いた 3D のノイズ（TextureBaker::BakeNoiseVolume）。毎フレーム、ピクセルシェーダーの t12 に付ける（Common.hlsli の g_noiseVolume）
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_noiseVolume;
	DirectX::XMFLOAT3 m_shadowCenter = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	float m_shadowRadius = DEFAULT_SHADOW_RADIUS;
	DirectX::XMFLOAT3 m_bakedSunDirection = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	bool m_isBakedNight = false;
	int m_debugView = 0;
	float m_exposure = FilmSettings::DEFAULT_EXPOSURE;

	// --- 点光源の選び方（16 個を超えたとき） ---
	struct LightScore
	{
		float score;
		uint32_t index;
	};
	std::vector<uint32_t> m_selectedLightIndices;			// このフレームで使う光の、一覧での番号（足した順）
	std::vector<LightScore> m_lightScores;					// 選ぶときの入れ物（使い回す）
	std::vector<DirectX::XMFLOAT3> m_previousSelectedLights;	// 前のフレームで選んだ光の位置（入れ替わりのちらつきを防ぐ）
	uint32_t m_pointLightOverflowFrameCount = 0;
	uint32_t m_maxPointLightCount = 0;

	bool CreateStates();
	void UpdateFrameConstants(const RenderWorld& world, const Camera& camera);

	// 点光源を、多くても 16 個まで選んで m_selectedLightIndices に入れる。超えたときは、画面への効き目が大きい順に選ぶ
	void SelectPointLights(const std::vector<PointLight>& lights, const DirectX::XMFLOAT3& cameraPosition);
	void UpdateObjectConstants(const DrawItem& item);
	void BakeSkyIfNeeded(const RenderWorld& world);
	void RenderShadowMap(const RenderWorld& world);

	// 月から見た影の地図の、ビュー行列と射影行列（正射影の箱）。UpdateFrameConstants と RenderShadowMap が同じ物を使う
	DirectX::XMMATRIX GetShadowViewMatrix(const DirectX::XMFLOAT3& sunDirection) const;
	DirectX::XMMATRIX GetShadowProjectionMatrix() const;

	// TAA（射影のずらし・ノイズのフレームごとの変化・前の絵との混ぜ合わせ）をかけるか。切にしたときと、確認用の表示のときはかけない
	bool IsTemporalActive() const;

	// 影の地図を取っておける物か（影を落とし、光るものでも動く物でもなく、頂点シェーダーで形が揺れない）
	static bool IsStaticShadowCaster(const DrawItem& item);

	// 前のフレームで動く物を描き足した四角だけ、影の地図を、取っておいた動かない物だけの地図の値に戻す
	void RestoreShadowRects();

	// 動くキャラクター（猫・敵・ボス・リング）か。この物の影は舞台の地図に描かず、キャラクターだけの地図に描く
	static bool IsCharacterShadowCaster(const DrawItem& item);
	// キャラクターだけの、月から見た影の地図を描き、真下の丸い影と合わせて、光の計算に渡す値を送る
	void RenderCharacterShadowMaps(const RenderWorld& world);
	// キャラクターの真下の丸い影を、包む球から作る。猫は体 1 つずつ（ほかの物とまとめない・先に枠へ入れる）、
	// 敵・ボスは体の部品の重なる球を 1 体ぶんにまとめる。描かれない高さの物は作らない。作った数を返す
	uint32_t BuildGroundBlobs(const RenderWorld& world, DirectX::XMFLOAT4* blobs);
	// カメラの視錐台の外にある物は描かない。奥行きだけを近い順に先に描いてから、色を足した順に描く
	void RenderGBuffer(const RenderWorld& world, const Camera& camera);
	void RenderAmbientOcclusion();
	void RenderLighting();

	// 光るもの（羽・炎・光の粒）を、光の計算が済んだ絵の上に足す
	void RenderGlow(const RenderWorld& world);

	// 敵の予告（円・扇・輪・直線）の範囲の中だけ、床を少し暗くする。光るものを足す前に呼ぶ
	void RenderZoneShade(const RenderWorld& world);
	// 床を暗くする、予告の形の板か
	static bool IsZoneShadeKind(MaterialKind kind);

	// 映り込み → 霧と光のすじ → ピントのぼけ、の順でかける
	void RenderPostPasses(const RenderWorld& world);

	// ぼけの後・ブルームの前に、前のフレームまでの絵と混ぜる（TAA）
	void RenderTemporal(const RenderWorld& world);

	// 今のフレームの射影のずらし量を決め、カメラが飛んでいたら履歴を捨てる
	void PrepareTemporalFrame(const Camera& camera);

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

	// 点光源の効き目を出すときの、カメラからの距離の下限（m）。カメラのすぐそばの光の点数が、無限に大きくならないように
	static constexpr float MIN_LIGHT_SCORE_DISTANCE = 1.0f;
	// 前のフレームで選んだ光と「同じ光」とみなす距離（m）。弾は 1 フレームに数十 cm しか動かないので、これで追える
	static constexpr float LIGHT_TRACKING_DISTANCE = 0.75f;
	// 前のフレームで選んだ光の点数に掛ける数。2 割以上の差がつかないと入れ替わらない
	static constexpr float SELECTED_LIGHT_SCORE_BONUS = 1.2f;

	// 1フレームに描ける光の粒の数。これを超えたぶんは描かない
	static constexpr uint32_t MAX_PARTICLE_COUNT = 8000;
	static constexpr uint32_t VERTICES_PER_PARTICLE = 4;
	static constexpr uint32_t INDICES_PER_PARTICLE = 6;
	static constexpr uint32_t SHADER_RESOURCE_SLOT_COUNT = 8;
	static constexpr float DEFAULT_SHADOW_RADIUS = 24.0f;

	// 影のカメラ：範囲の中心から、月の向きへ「半径 × これ」だけ離れた所に置く。奥行きは近い面～「半径 × SHADOW_FAR_CLIP_SCALE」
	static constexpr float SHADOW_EYE_DISTANCE_SCALE = 2.0f;
	static constexpr float SHADOW_NEAR_CLIP = 0.1f;
	static constexpr float SHADOW_FAR_CLIP_SCALE = 4.0f;

	// 影の地図の四角を元に戻すとき、包む球の四角のまわりに足す余白（ピクセル）。三角形の端の丸めのぶん
	static constexpr LONG SHADOW_RESTORE_MARGIN_TEXELS = 2;

	// ノイズの模様を何フレームで1周させるか（InterleavedGradientNoise のずらし）
	static constexpr uint32_t NOISE_FRAME_PERIOD = 64;

	// 1フレームでカメラがこれ以上（m）動いたら、場面が切り替わったとみなして履歴を捨てる
	static constexpr float CAMERA_CUT_DISTANCE = 4.0f;
};
