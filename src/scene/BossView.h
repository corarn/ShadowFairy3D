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

// ボス（おおネズミ）の見た目。体の部品を組み立てて動かすのと、地面の予告・落ちてくるチーズ・攻撃が出た瞬間の光を受け持つ。
//
// ネズミは、部品（胴体・頭・腕・尻尾の節）を別々のモデルにしてあり、関節の位置で回して動かす。
// 「今どの攻撃の、どこまで進んだか」は Boss から聞き、それを姿勢（腕の角度・頭の角度・しゃがみ具合…）に直す。
// 攻撃の前には必ず予備動作があるので、プレイヤーは地面の予告とネズミの構えの両方から、次に来る攻撃を読める。
class BossView
{
public:
	// modelDirectory は、Blender で作ったモデル（.gmdl）の入っているフォルダ
	bool Initialize(ID3D11Device* device, const std::wstring& modelDirectory);

	// 演出を進める。Game を1回進めるたびに、その後で呼ぶ。光の粒は GameView のものに出す
	void Update(const Game& game, float deltaSec, ParticleSystem& particles, Random& random);

	void AddToWorld(const Game& game, RenderWorld& world, const Camera& camera) const;

	// 登場で落ちてくる途中の、地面からの高さ（m）。着地した後は 0。カメラが落ちてくるボスを見上げるのに使う
	static float GetIntroFallHeight(const Boss& boss);

	// のしかかりで跳ぶ高さ（m）。高すぎると、遊ぶときのカメラの外（上）へ出て、何が来るか見えなくなる。
	// GameView が、跳んでいるボスを画面に収めるのに使う
	static constexpr float SLAM_JUMP_HEIGHT = 3.2f;

	// 気絶の星の輪の、外の端までの半径（m。輪の半径 + 星の板の半分）。GameHud が、気絶の間のボスへの数字を輪の外へ出すのに使う
	static float GetDizzyRingOuterRadius();

private:
	// ネズミの姿勢。角度はラジアン、長さは m
	struct Pose
	{
		float height = 0.0f;		// 地面からの高さ（跳んでいる間）
		float squash = 1.0f;		// 縦の縮み具合（1 = ふつう、小さいほどしゃがむ）
		float inflate = 1.0f;		// 全体のふくらみ（息を吸い込む）
		float lean = 0.0f;			// 前のめり（＋で前、－でのけぞる）
		float roll = 0.0f;			// 横倒し（倒されたとき）
		float twist = 0.0f;			// 体のひねり（＋で右を向く）
		float headPitch = 0.0f;		// 頭の上下（＋で下、－で上）
		float headYaw = 0.0f;		// 頭の左右
		float armPitch[2] = {};		// 腕の前後。[0] が右、[1] が左。0 で真下、－で前から上へ振り上げる
		float armSpread[2] = {};	// 腕を横へ開く角度（0 で体に沿う）
		float tailSwing = 0.0f;		// 尻尾の振り（＋で右へ）
		float tailCurl = 0.0f;		// 尻尾の巻き
		float shake = 0.0f;			// 体の細かいふるえ（m）
		float eyeGlow = 1.0f;		// 目の光の強さ（倍率）
		float aura = 0.0f;			// 体のまわりの光（ため咆哮）
		float lunge = 0.0f;			// 体ごと前へ突き出す量（m。見た目だけ）
		float flash = 0.0f;			// 体を白く光らせる強さ（0～1。ブレイクの瞬間）
		float crownTilt = 0.0f;		// 冠の傾き（ラジアン。ブレイクで落ちかける）
		float widen = 1.0f;			// 横（と前後）の広がり（着地・尻もちでつぶれたとき）
		float bodyStretch = 1.0f;	// 体を前へ伸ばす割合（振り抜きのスミア）
		float armStretch[2] = { 1.0f, 1.0f };	// 腕を長く伸ばす割合（振り抜きのスミア）
		float headRoll = 0.0f;		// 頭の左右の傾き（目を回しているとき）
	};

	// 判定が済んだ予告。ふちの線だけを 0.15 秒光らせる（落ちたチーズのつぶれる動きには、ZONE_FLASH_SEC の間使う）
	struct ZoneFlash
	{
		BossZone zone;
		float ageSec;
	};

	Mesh m_body;
	Mesh m_head;
	Mesh m_eyes;
	Mesh m_crown;

	// 王様の飾り。マント・金の首飾り・胸の宝石は体と同じ座標、王冠の宝石・ぬれた鼻は頭と同じ座標で作ってある
	Mesh m_cape;
	Mesh m_regalia;
	Mesh m_regaliaGems;
	Mesh m_crownGems;
	Mesh m_nose;

	// [0] が右、[1] が左。肩がモデルの原点になっているので、回すだけで振れる
	Mesh m_arms[2];
	Mesh m_tailSegment;
	Mesh m_cheese;
	Mesh m_quad;

	std::vector<ZoneFlash> m_zoneFlashes;

	// 体の向き（ラジアン）。Boss の向きは攻撃のたびに一瞬で変わるので、見た目はなめらかに追いかけさせる
	float m_yawRad = 3.14159265f;
	bool m_isYawSnapped = false;
	// 振り向きのばねの、向きの変わる速さ（ラジアン毎秒）
	float m_yawVelocity = 0.0f;
	float m_timeSec = 0.0f;

	// 予告の火の粉を出すための、たまった時間（フレームの速さで量が変わらないようにする）
	float m_emberCarrySec = 0.0f;

	// 前のフレームのゲームの経過秒。ゲームの時間が進んだフレームか（ヒットストップで止まっていないか）を見分ける
	float m_lastGameElapsedSec = -1.0f;

	// ボスが今の状態（構え・すき…）に入ってからの秒数。ゲームの時間の差分で数えるので、ヒットストップでずれず、
	// 段階と難しさによる速さの倍率も自然に入る（Boss は状態の全体の秒数を外へ出していないため、ここで数える）
	float m_stateSec = 0.0f;
	// 直前の構え（予備動作）の、本当の秒数（倍率の入ったもの）。すきの間に「構えの最後の姿勢」を作り直すのに使う
	float m_lastCastSec = 0.0f;
	// ブレイクした瞬間の m_timeSec（白く光る秒数を、本当の時間で数えるため）
	float m_stunStartTimeSec = 0.0f;
	BossState m_lastState = BossState::Intro;
	BossAttack m_lastAttack = BossAttack::None;

	Pose MakePose(const Boss& boss, const Enemy& body) const;
	static void ApplyCastPose(Pose& pose, BossAttack attack, int phase, float progress, float timeSec, float castSec);
	static void ApplyStrikePose(Pose& pose, BossAttack attack, int phase, float elapsedSec, float durationSec);
	// 振り抜き（すき）の姿勢。構えの最後の姿勢から始め、構えで足した差分（肩の張り・目の光など）を少しずつ抜く。
	// strikeSec は判定の瞬間からの秒数（判定の前から振り始める攻撃では、マイナスから始まる）
	static Pose MakeStrikePose(const Pose& rest, BossAttack attack, int phase, float strikeSec, float recoverSec, float castSec, float timeSec);
	// 何もしていないときの姿勢（息づかい・尻尾のゆれ）
	static Pose MakeRestPose(float timeSec);
	// 振り抜きの姿勢を使う時刻なら true にして、判定からの秒数・すきの秒数・予備動作の秒数を返す
	bool GetStrikeTiming(const Boss& boss, float& strikeSec, float& recoverSec, float& castSec) const;
	static DirectX::XMMATRIX MakeBodyMatrix(const Pose& pose, float yawRad, const Vec2& position);
	static DirectX::XMMATRIX MakeArmMatrix(const Pose& pose, int side, const DirectX::XMMATRIX& bodyMatrix);
	void AddSwingTrail(const Boss& boss, const Vec2& position, RenderWorld& world, const Camera& camera) const;
	// 1 本の腕の残像。delaySec は、その腕の振り抜きが、1 発目の判定から何秒遅れるか（段階 2 からの 2 発目のパンチ）
	void AddArmTrail(const Boss& boss, int side, float strikeSec, float delaySec, float recoverSec, float castSec,
		const Vec2& position, RenderWorld& world, const Camera& camera) const;
	// pose に、(from - to) × amount を、姿勢の全部の値に足したものを返す
	static Pose AddPoseDifference(const Pose& pose, const Pose& from, const Pose& to, float amount);
	static void ApplyBrokenPose(Pose& pose, float elapsedSec, float timeSec);

	void AddRat(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddTail(const Pose& pose, const DirectX::XMMATRIX& bodyMatrix, float bodyYawRad, const Material& material, RenderWorld& world) const;
	void AddZones(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddZoneGlow(const BossZone& zone, float progress, const DirectX::XMFLOAT3& color, RenderWorld& world) const;
	void AddCheese(const Vec2& center, float height, float squash, float spinRad, RenderWorld& world) const;
	// スタン（ブレイク）の間、頭の上に、輪になって回る気絶の星を出す。headMatrix は頭の行列（星の輪が頭の動きについて行く）
	void AddDizzyStars(const Boss& boss, const DirectX::XMMATRIX& headMatrix, RenderWorld& world, const Camera& camera) const;
	// 形の中の、でたらめな場所から、火の粉を count 個上げる
	void EmitZoneSparks(const BossZone& zone, const DirectX::XMFLOAT3& color, int count, ParticleSystem& particles, Random& random) const;

	static DirectX::XMFLOAT3 ZoneColor(const BossZone& zone);
	static DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& color, float scale);

	// --- 関節の位置（胴体のモデルの座標。tools/blender/make_rat.py と同じ値にすること） ---
	static constexpr float NECK_Y = 2.35f;
	static constexpr float NECK_Z = 0.75f;
	static constexpr float SHOULDER_X = 1.20f;
	static constexpr float SHOULDER_Y = 2.05f;
	static constexpr float SHOULDER_Z = 0.55f;
	static constexpr float TAIL_ROOT_Y = 0.55f;
	static constexpr float TAIL_ROOT_Z = -1.25f;

	// --- 尻尾 ---
	// 節のモデルは長さ 1・付け根の半径 0.5。これを TAIL_ROOT_SCALE 倍にしたものから始めて、先へ行くほど細くする
	static constexpr int   TAIL_SEGMENT_COUNT = 13;
	static constexpr float TAIL_ROOT_SCALE = 0.45f;

	// 節1つごとに、太さをこの割合に細くする。節のモデルの「先の半径 ÷ 付け根の半径」（0.40 ÷ 0.5）と同じ値にすると、
	// 前の節の先と次の節の付け根がぴったり同じ太さになって、つなぎ目が段にならない
	static constexpr float TAIL_TAPER_RATIO = 0.80f;

	// 次の節を、前の節の長さの何倍進んだ所に置くか。節のモデルは、付け根と先に同じ中心の玉が付いているので、
	// ちょうど 1 倍の所に置けば、前の節の先の玉と次の節の付け根の玉が重なって、曲げてもすき間ができない
	static constexpr float TAIL_OVERLAP = 1.0f;

	// --- 演出 ---
	static constexpr float INTRO_FALL_HEIGHT = 24.0f;
	static constexpr float YAW_FOLLOW_SPEED = 9.0f;
	// 予備動作の間の、振り向きのばね。固有の速さ（ラジアン毎秒）と減衰の割合（1 未満で少し行き過ぎる）。
	// 12 / 0.6 で、約 0.3 秒で向きの行き過ぎの山（約 10%）に着き、0.5 秒ほどで落ち着く。（前は、速さ 18 で 0.2 秒で向き終えていた）
	static constexpr float YAW_SPRING_FREQUENCY = 12.0f;
	static constexpr float YAW_SPRING_DAMPING = 0.6f;
	// ばねを進める刻み（秒）。フレームが大きく飛んでも、ばねが暴れないように
	static constexpr float YAW_SPRING_STEP_SEC = 1.0f / 240.0f;
	static constexpr float ZONE_FLASH_SEC = 0.4f;

	// 予告の火の粉：1/60 秒を1回ぶんとして出す。フレームが大きく飛んでも、まとめて出すのは 3 回ぶんまで
	static constexpr float EMBER_STEP_SEC = 1.0f / 60.0f;
	static constexpr int   MAX_EMBER_STEPS = 3;

	// 判定の瞬間に、形の中から上げる火の粉の数（110 だと、範囲いっぱいの火の粉で、着弾の土煙と石のかけらが読めなかったので半分にした）
	static constexpr int   STRIKE_SPARK_COUNT = 55;
	static constexpr float ZONE_HEIGHT = 0.04f;
	static constexpr float LARGE_ZONE_RADIUS = 10.0f;
	static constexpr float LARGE_ZONE_BRIGHTNESS = 0.6f;
	static constexpr float CHEESE_FALL_HEIGHT = 18.0f;
	static constexpr float CHEESE_SIZE = 1.9f;

	// --- 腕の残像（振り抜きの軌跡） ---
	// さかのぼる回数と、1 回ぶんの秒数（合わせて 0.06 秒ぶんの道を描く）・点と点の間を埋める粒の数・粒の大きさ（m）
	static constexpr int   TRAIL_SAMPLE_COUNT = 4;
	static constexpr float TRAIL_SAMPLE_STEP_SEC = 0.015f;
	static constexpr int   TRAIL_DOTS_PER_SAMPLE = 3;
	static constexpr float TRAIL_DOT_SIZE = 1.1f;
	// 手の先の位置（腕のモデルの座標の Y。手の中心は make_rat.py で肩から 1.30 m 下）
	static constexpr float TRAIL_HAND_Y = -1.35f;

	// 攻撃を受けた瞬間に白く光る強さ。弾が当たり続けるので、ごく弱くしてある
	static constexpr float HURT_FLASH_STRENGTH = 0.04f;

	// --- 気絶の星（スタンの間、頭の上で回る） ---
	// 星の数・輪の半径（m）・星 1 つの板の大きさ（m。猫の頭くらい）・回る速さ（ラジアン毎秒。ゆっくり）
	static constexpr int   DIZZY_STAR_COUNT = 5;
	static constexpr float DIZZY_RING_RADIUS = 1.45f;
	static constexpr float DIZZY_STAR_SIZE = 1.0f;
	static constexpr float DIZZY_SPIN_SPEED = 1.8f;
	// 輪の中心（頭のモデルの座標。冠の底の中心 CROWN_PIVOT より上）。
	// （2.0 だと、上からのカメラで、手前の星がボスの胸の上に重なった）
	static constexpr float DIZZY_CENTER_Y = 2.5f;
	static constexpr float DIZZY_CENTER_Z = 0.30f;
	// 星の上下のゆれ（m）と速さ（ラジアン毎秒）。星ごとにずらす
	static constexpr float DIZZY_BOB_HEIGHT = 0.15f;
	static constexpr float DIZZY_BOB_SPEED = 3.2f;
	// 出るときに、ぽんと広がる秒数（少し行き過ぎてから戻る）
	static constexpr float DIZZY_POP_SEC = 0.35f;
	// スタンの残りがこの秒数を切ったら、星を 1 つずつ消していく（「もうすぐ動き出す」の合図）。1 つが縮んで消える秒数
	static constexpr float DIZZY_FADE_START_SEC = 1.0f;
	static constexpr float DIZZY_STAR_VANISH_SEC = 0.15f;
};
