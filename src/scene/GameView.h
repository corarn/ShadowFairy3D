#pragma once
#include <string>
#include <vector>
#include <d3d11.h>
#include <DirectXMath.h>
#include "game/Game.h"
#include "game/Random.h"
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/RenderWorld.h"
#include "scene/ParticleSystem.h"

// ゲームの状態（Game）を、描くものの一覧（RenderWorld）に直す。
// 猫・スライム・リング・弾・予告円の見た目と、光の粒・一瞬の光・カメラの動きといった演出は、全部ここが決める。
// Game は見た目を知らず、GameView はルールを変えない。この分け方のおかげで、見た目だけを安心して作り直せる。
class GameView
{
public:
	// modelDirectory は、Blender で作ったモデル（.sfm）の入っているフォルダ
	bool Initialize(ID3D11Device* device, const std::wstring& modelDirectory);

	// 演出（カメラの追いかけ・光の粒・揺れ）を進める。Game を1回進めるたびに、その後で呼ぶ
	void Update(const Game& game, float deltaSec);

	// 2体が両方映るようにカメラを置く。AddToWorld の前に呼ぶ（光る板をカメラへ向けるのに、カメラの向きが要るため）
	void SetupCamera(Camera& camera, float aspectRatio) const;
	void AddToWorld(const Game& game, RenderWorld& world, const Camera& camera) const;

private:
	// 爆発や命中の瞬間に、まわりを一瞬照らす光
	struct Flash
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 color;
		float radius;
		float ageSec;
		float lifeSec;
	};

	Mesh m_quad;
	Mesh m_sphere;
	Mesh m_ringMesh;

	// Blender で作ったモデル。目は体と同じ座標で作ってあるので、同じ行列で置けば顔に重なる
	Mesh m_catBody;
	Mesh m_catEyes;
	Mesh m_slime;
	ParticleSystem m_particles;
	std::vector<Flash> m_flashes;
	Random m_random;

	// カメラが見ている地面の点と、そこまでの距離。急に動くと酔うので、なめらかに追いかけさせる
	Vec2 m_cameraTarget;
	float m_cameraDistance = CAMERA_MIN_DISTANCE;
	bool m_isCameraSnapped = false;
	float m_shakeRemainingSec = 0.0f;
	float m_timeSec = 0.0f;

	void UpdateCamera(const Game& game, float deltaSec);
	void HandleEvents(const Game& game);
	void EmitRingTrail(const Game& game);
	void AddFlash(const Vec2& position, float height, const DirectX::XMFLOAT3& color, float radius, float lifeSec);

	void AddPlayer(const PlayerState& player, int index, RenderWorld& world) const;
	void AddWing(RenderWorld& world, const DirectX::XMMATRIX& body, float side, float span, float chord, float lift, float flapAngle,
		const DirectX::XMFLOAT3& color, float phase) const;
	void AddRing(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddEnemies(const Game& game, RenderWorld& world) const;
	void AddBullets(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddAoeWarnings(const Game& game, RenderWorld& world) const;
	void AddFlashes(RenderWorld& world) const;

	// 1×1 の板を、カメラのほうへ向けて置く行列を作る
	static DirectX::XMMATRIX MakeBillboard(const DirectX::XMFLOAT3& position, float width, float height, const Camera& camera);
	static DirectX::XMFLOAT3 EnemyColor(EnemyKind kind);
	static DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& color, float scale);

	// --- カメラ ---
	static constexpr float CAMERA_PITCH_RAD = 0.89f;	// 約 51 度。見下ろす角度
	static constexpr float CAMERA_FOV_Y_RAD = 0.70f;	// 約 40 度
	static constexpr float CAMERA_MIN_DISTANCE = 15.0f;
	static constexpr float CAMERA_MAX_DISTANCE = 30.0f;

	// 2体のまわりに、最低これだけの余白（m）を映す
	static constexpr float CAMERA_MARGIN_X = 9.0f;
	static constexpr float CAMERA_MARGIN_Z = 7.0f;
	static constexpr float CAMERA_FOLLOW_SPEED = 4.0f;
	static constexpr float SHAKE_DURATION_SEC = 0.35f;
	static constexpr float SHAKE_AMPLITUDE = 0.22f;

	// --- 見た目 ---
	static constexpr float CAT_HOVER_HEIGHT = 0.78f;

	// スライムの体の横幅（半径）を、当たり判定の半径の何倍で見せるか。少し大きめにすると、触れたときに納得しやすい
	static constexpr float SLIME_WIDTH_RATIO = 1.18f;
	static constexpr float RING_HEIGHT = 0.80f;
	static constexpr float BULLET_HEIGHT = 0.75f;
	static constexpr float GROUND_DECAL_HEIGHT = 0.04f;

	// 点光源は全部で 16 個までなので、弾に使う数を絞る
	static constexpr size_t MAX_BULLET_LIGHT_COUNT = 4;
};
