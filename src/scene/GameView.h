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
#include "scene/BossView.h"
#include "scene/ParticleSystem.h"

// カメラの置き方
enum class CameraMode
{
	Follow,		// 遊ぶとき。2体が両方映るように斜め上から追いかけ、1P が左・2P が右に見える側へ回り込む
	CloseUp,	// Follow と同じ向きで、ぐっと近づく（猫の見た目を撮影モードで確かめる用）
	Title,		// タイトル画面。猫の正面へ回り込み、低い位置からゆっくり左右に振る
};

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

	void SetCameraMode(CameraMode mode);

	// 次の Update で、カメラを追いかけさせずにその場へ置き直す（画面を切り替えた直後に、遠くから回ってくるのを防ぐ）
	void SnapCamera();

	// 画面の右と奥が、地面の上でどの向きか（長さ1）。操作を「画面基準」にするのに使う。
	// カメラが回り込んでも、スティックを上に倒せば画面の上へ進むようにするため
	Vec2 GetScreenRight() const;
	Vec2 GetScreenForward() const;
	void AddToWorld(const Game& game, RenderWorld& world, const Camera& camera) const;

private:
	static constexpr int WING_COUNT = 2;

	// 爆発や命中の瞬間に、まわりを一瞬照らす光
	struct Flash
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 color;
		float radius;
		float ageSec;
		float lifeSec;
	};

	// 地面に広がる爆発（敵の範囲攻撃・衝撃波）。範囲全体が光ってから、輪が外へ広がって消える
	struct Blast
	{
		Vec2 center;
		float radius;
		DirectX::XMFLOAT3 color;
		float ageSec;
		float lifeSec;
	};

	// 雷1本
	struct Bolt
	{
		Vec2 position;
		float ageSec;
		float lifeSec;

		// 形を1本ずつ変えるための値
		float shapePhase;
	};

	Mesh m_quad;
	Mesh m_sphere;
	Mesh m_ringMesh;

	// Blender で作ったモデル。目は体と同じ座標で作ってあるので、同じ行列で置けば顔に重なる
	Mesh m_catBody;
	Mesh m_catEyes;
	Mesh m_slime;

	// 猫の部品。色を変える所（毛・羽・宝石）と変えない所（金・ピンク）でモデルを分けてあるので、
	// 1P と 2P は同じモデルを、材質の色だけ変えて使い回せる
	Mesh m_catSkin;
	Mesh m_catGold;
	Mesh m_catGems;
	Mesh m_catRuff;
	Mesh m_catWhiskers;

	// 羽と、その金の縁取り。[0] が右、[1] が左。付け根がモデルの原点になっているので、回すだけで羽ばたく
	Mesh m_catWing[WING_COUNT];
	Mesh m_catWingTrim[WING_COUNT];
	ParticleSystem m_particles;

	// ボス（おおネズミ）の見た目は量が多いので、別のクラスに分けてある
	BossView m_bossView;
	std::vector<Flash> m_flashes;
	std::vector<Blast> m_blasts;
	std::vector<Bolt> m_bolts;
	Random m_random;

	// カメラが見ている地面の点と、そこまでの距離。急に動くと酔うので、なめらかに追いかけさせる
	Vec2 m_cameraTarget;
	float m_cameraDistance = CAMERA_MIN_DISTANCE;

	// カメラが回り込んでいる角度（ラジアン）。0 のとき手前（-Z）から奥を見る。ばねで目標へ近づけるので、速さも持ち越す
	float m_cameraYawRad = 0.0f;
	float m_cameraYawVelocity = 0.0f;
	bool m_isCameraSnapped = false;
	CameraMode m_cameraMode = CameraMode::Follow;
	float m_shakeRemainingSec = 0.0f;
	float m_timeSec = 0.0f;

	void UpdateCamera(const Game& game, float deltaSec);
	void UpdateCameraYaw(const Vec2& fromPlayer1ToPlayer2, float deltaSec);
	void HandleEvents(const Game& game);
	void EmitRingTrail(const Game& game);
	void AddFlash(const Vec2& position, float height, const DirectX::XMFLOAT3& color, float radius, float lifeSec);

	// 範囲の中のあちこちから、上へ昇る火の粉を出す（「この範囲全部が攻撃された」と見て分かるように）
	void EmitRisingSparks(const Vec2& center, float radius, const DirectX::XMFLOAT3& color, int count);

	void AddPlayer(const PlayerState& player, int index, RenderWorld& world) const;
	void AddPlayerMarker(const PlayerState& player, int index, RenderWorld& world) const;
	void AddBlasts(RenderWorld& world) const;
	void AddBolts(RenderWorld& world, const Camera& camera) const;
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
	static constexpr float CAMERA_CLOSE_UP_DISTANCE = 5.5f;

	// --- タイトル画面のカメラ ---
	static constexpr float TITLE_DISTANCE = 6.8f;
	static constexpr float TITLE_PITCH_RAD = 0.10f;

	// 猫より上を見ることで、猫を画面の下半分に置く（上半分にタイトルの文字を出すため）
	static constexpr float TITLE_TARGET_HEIGHT = 1.95f;
	static constexpr float TITLE_SWAY_ANGLE_RAD = 0.38f;
	static constexpr float TITLE_SWAY_SPEED = 0.22f;

	// 2体のまわりに、最低これだけの余白（m）を映す
	static constexpr float CAMERA_MARGIN_X = 9.0f;
	static constexpr float CAMERA_MARGIN_Z = 7.0f;
	static constexpr float CAMERA_FOLLOW_SPEED = 4.0f;

	// --- 回り込み ---
	// ばねの硬さ。大きいほど早く回り込む。行き過ぎずに最速で着く減衰（臨界減衰）と組にして使う
	static constexpr float YAW_SPRING = 36.0f;

	// 2体がこれより近いと、線の向きが決まらないので回さない
	static constexpr float YAW_MIN_SEPARATION = 0.05f;

	// 2体がこの距離より近いときは、近いほどゆっくり回す。
	// すれ違う瞬間は目標の角度が一気に反転するので、そのまま追うと画面が急に回って酔う
	static constexpr float YAW_FULL_SPEED_SEPARATION = 4.0f;
	static constexpr float YAW_MIN_SPEED_RATIO = 0.06f;

	// フレームが大きく飛んだときに、ばねが暴れないようにする上限
	static constexpr float YAW_MAX_STEP_SEC = 1.0f / 30.0f;
	static constexpr float SHAKE_DURATION_SEC = 0.35f;
	static constexpr float SHAKE_AMPLITUDE = 0.22f;

	// ボスの攻撃のうち、この半径より大きいものが出たときは画面を揺らす
	static constexpr float SHAKE_BLAST_RADIUS = 5.0f;

	// --- 見た目 ---
	static constexpr float CAT_HOVER_HEIGHT = 0.90f;

	// モデルは全長 約 0.76m。当たり判定の円（直径 1m）とだいたい同じ大きさに見えるよう、少し大きく描く
	static constexpr float CAT_SCALE = 1.35f;

	// スライムの体の横幅（半径）を、当たり判定の半径の何倍で見せるか。少し大きめにすると、触れたときに納得しやすい
	static constexpr float SLIME_WIDTH_RATIO = 1.18f;

	// 敵がダメージを受けた瞬間に白く光る強さ
	static constexpr float HURT_FLASH_STRENGTH = 0.4f;
	static constexpr float RING_HEIGHT = 0.80f;
	static constexpr float BULLET_HEIGHT = 0.75f;
	static constexpr float GROUND_DECAL_HEIGHT = 0.04f;

	// --- 足元の目印 ---
	// 猫は浮いていて、影は太陽の向きへずれて落ちる。真下の地面に輪を出して「当たり判定のある場所」を示す。
	// 板の大きさ（m）。輪はこの 0.56 倍の半径（＝当たり判定の円より少し大きい）で描かれ、残りは三角を出す余白
	static constexpr float MARKER_SIZE = 2.2f;

	// 予告円と重なったときにちらつかないよう、予告円よりほんの少し上に置く
	static constexpr float MARKER_HEIGHT = 0.06f;
	static constexpr float MARKER_BRIGHTNESS = 0.55f;

	// --- 爆発・雷 ---
	static constexpr float BLAST_LIFE_SEC = 0.55f;
	static constexpr float BLAST_HEIGHT = 0.07f;

	// 爆発の明るさ（元の色に掛ける）。強すぎると範囲の中が真っ白になって、猫や敵が見えなくなる。
	// 敵の攻撃は「危ない」と伝えたいので強め、自分の衝撃波は邪魔にならないよう弱めにする
	static constexpr float AOE_BLAST_BRIGHTNESS = 0.6f;
	static constexpr float SHOCKWAVE_BLAST_BRIGHTNESS = 0.16f;
	static constexpr float BOLT_LIFE_SEC = 0.28f;
	static constexpr float BOLT_HEIGHT = 11.0f;
	static constexpr float BOLT_WIDTH = 2.6f;

	// 点光源は全部で 16 個までなので、弾に使う数を絞る
	static constexpr size_t MAX_BULLET_LIGHT_COUNT = 4;
};
