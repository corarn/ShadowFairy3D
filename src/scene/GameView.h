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
#include "scene/ImpactEffects.h"
#include "scene/ParticleSystem.h"

// カメラの置き方
enum class CameraMode
{
	Follow,		// 遊ぶとき。2体が両方映るように斜め上から追いかけ、1P が左・2P が右に見える側へ回り込む
	CloseUp,	// Follow と同じ向きで、ぐっと近づく（猫の見た目を撮影モードで確かめる用）
	Title,		// タイトル画面。猫の正面へ回り込み、低い位置からゆっくり左右に振る
};

// ゲームの状態（Game）を、描くものの一覧（RenderWorld）に直す。
// 猫・敵（ネズミ）・リング・弾・予告円の見た目と、光の粒・一瞬の光・カメラの動きといった演出は、全部ここが決める。
// Game は見た目を知らず、GameView はルールを変えない。この分け方のおかげで、見た目だけを安心して作り直せる。
class GameView
{
public:
	// modelDirectory は、Blender で作ったモデル（.gmdl）の入っているフォルダ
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

	// true の間、App はゲームのルールを進めない（命中の瞬間のヒットストップと、新しい敵を見せている間）。
	// 止めるかどうかは見た目の都合なので、ルール（Game）ではなく、ここが決める
	bool IsFreezingGame() const;

	// ルールの時間を進める速さ（1 = ふつう、0.3 なら 3 割の速さ = スロー）。App が、ルールへ渡す時間に掛ける。
	// 大きな敵を倒した瞬間などに、演出の側がスローにする。演出そのものは、本当の時間で進む
	float GetGameTimeScale() const;

	// 命中の演出（数字・赤い光）。画面の上に重ねる表示（GameHud）が使う
	const ImpactEffects& GetImpact() const;

	// 敵の登場をカメラが見せている度合い（0 = ふだんのカメラ、1 = 敵に寄りきった）。上下の黒い帯の太さに使う
	float GetCutsceneAmount() const;

	// 今、名前を紹介している敵の種類（EnemyKind を int にしたもの）。紹介していなければ NO_CAPTION
	int GetCutsceneCaptionKind() const;
	static constexpr int NO_CAPTION = -1;

	// ボスのため咆哮を止めて（ブレイク）からの、本当の時間（秒）。ブレイクの知らせの帯を、少し遅らせて出すのに使う
	float GetSecondsSinceBossBroken() const;

	// ブレイクの知らせの帯を出すまでの秒数（一瞬止まる → ボスがよろめく → 粒がはじける → 文字、の順に見せる）
	static constexpr float BREAK_BANNER_DELAY_SEC = 0.35f;

	// 遊んでいた時間（秒）。最後に遊んでいた（GameState::Playing の）フレームの、ゲームの経過秒。
	// クリア・ゲームオーバーの間は、ゲームの経過秒が遅回しで進み続けるので、結果の板の「TIME」にはこちらを使う
	float GetPlayElapsedSec() const;

	// 今のカメラの状態を 1 行の文字で返す（撮影モードのログ用）。カメラの位置・注視点・距離・猫の画面上の高さ（ピクセル）・
	// 画面の外にいる敵の数・画面の外にはみ出した予告の数。screenHeight は描いた画面の縦のピクセル数
	std::string GetCameraReport(const Game& game, const Camera& camera, int screenHeight) const;

	// 遊んでいるときの猫の体の、下の端と上の端の高さ（m。浮いている高さ込み）。HUD が、猫に重なる表示をうすくするのに使う
	static float GetCatBodyBottomHeight();
	static float GetCatBodyTopHeight();

private:
	// ---------------------------------------------------------------------------------------------
	// 演出の設計：「光る円盤」をやめ、6 つの「形の部品」を、出来事ごとに選んで・順番に出す。
	//   ① 白い芯（0.04～0.06 秒の十字の光）  ② 外へ走る細い輪（幅は半径の 8%、内側はほぼ塗らない）
	//   ③ 放射状のすじ  ④ 破片（重力で落ちて地面ではねる。光る粒と、光らない小さなメッシュ）
	//   ⑤ 地面に残るしみ（その色で 1～1.5 秒）  ⑥ 土煙の輪（地面を低く広がる）
	// 派手さは「面の明るさ」ではなく「動きの速さ・破片の数・輪の走り・溜めと解放の順番」で出す。
	// 出来事の起きた点は、芯の一瞬のあとすぐ空ける（輪もすじも外へ逃げる形にしてある）ので、猫・敵・予告・弾を隠さない。
	//
	// | 出来事             | 0 秒（その瞬間）                      | 続き                                                    | 色                 |
	// |--------------------|---------------------------------------|---------------------------------------------------------|--------------------|
	// | リングの命中       | 十字の光（芯）+ 尾を引く火花 + ③ 短く | ―                                                       | 金（リングの色）   |
	// | 撃破               | 止める 0.07 秒 → 敵を 0.05 秒つぶす    | 0.12 秒で ① 白い芯 0.05 → ④ 敵の色の平たいかたまり 8（0.3 秒）+ しぶき → ② 輪 → ③ → ⑤ うすいしみ 0.6 秒 | かたまり・しみは敵の色、光は月明かりの青灰（芯だけ白） |
	// | 衝撃波（自分）     | ② 輪が 0.25 秒で半径いっぱい + ほこり  | 0.06 秒で 2 本めの細い輪が追いかける                    | 当てた猫の色       |
	// | 雷                 | 縦のすじ + ① + ③ + 火花 + ② 小さく    | ―                                                       | 淡い金（白は 1～2 コマ） |
	// | 敵が出てくる       | 細い破線の輪 2 本が回りながら縮む + うすい粒 | ―（予告と形・色・明るさで別物にする）              | 月明かりの青灰     |
	// | よけた             | ② 細い輪 + 粒                          | ―                                                       | よけた猫の色       |
	// | 食らった           | ② 赤い細い輪 + 赤い粒 + 体の一瞬の白   | その猫の色の輪郭の光を強める。画面の赤はふちだけ（外側 14%）0.16 秒（GameHud が出す） | 赤（体は白とその猫の色） |
	// | 敵の範囲攻撃の爆発 | ② 範囲のふちまで走る輪 + ③ + 火の粉    | ―                                                       | 赤・橙             |
	// | ボスの攻撃の着弾   | 予告の外の輪だけ 0.15 秒 + ⑥ 土煙 + ④ 石の破片 | ―                                              | 予告の色・土・石   |
	// | ボスの着地         | ⑥ 土煙 + ④ 石の破片 20 + 揺れ          | 0.08 秒で 2 本めの土煙                                  | 土・石             |
	// | 弾                 | 色の付いた短い尾（白い玉にしない）      | ―                                                       | 黒猫 紫・白猫 水色・敵 赤 |
	// なぜこの順番か：撃破は「止まる → つぶれる → はじける」の溜めと解放。全部を同じ瞬間に出すと、何が起きたか読めない。
	// 外へ走る輪は「ここから力が出た」、内へ縮む輪は「ここへ集まって何かが出てくる」と、止まった絵 1 枚でも読める。
	// ---------------------------------------------------------------------------------------------

	// 遅らせて出す演出の種類。大きな出来事の演出を、全部同じ瞬間に出さず、少しずつずらして「ため」を作る
	enum class DelayedEffectKind
	{
		BreakBurst,			// ブレイク：金の粒がはじける
		DefeatBurst,		// ボスを倒した：白い粒と地面の輪
		DefeatFountain,		// ボスを倒した：金の粒と噴水
		FusionGoldBurst,	// 合体：金の粒・地面の輪・噴水
		EnemyBurst,			// 敵を倒した：つぶれた後に、芯・破片・輪・すじ・しみ（color と radius を使う）
		EchoRing,			// 衝撃波：少し遅れて、追いかける 2 本めの輪（color と radius を使う）
		EchoDust,			// 着地：少し遅れて、2 本めの土煙（radius を使う）
	};

	// 遅らせて出す演出 1 つ。remainingSec が 0 になったら出す（本当の時間で数える。ヒットストップの間も進む）
	struct DelayedEffect
	{
		DelayedEffectKind kind;
		Vec2 position;
		float remainingSec;
		DirectX::XMFLOAT3 color = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
		float radius = 0.0f;
		// 大きさ・数の倍率（倒したときの段：小 1、大・串刺しは 1 より大きい）
		float scale = 1.0f;
		// 飛ばす向き（長さ 1。長さ 0 なら全方向）。倒した敵の破片を、リングが進んでいた向きへ飛ばすのに使う
		Vec2 direction;
	};

	// 地面の「形の部品」の種類。GlowShapes.hlsli の GLOW_BLAST の中の番号と合わせること
	enum class BlastStyle
	{
		Ring = 0,			// ② 外へ走る細い輪
		RingInward = 1,		// ② 外から内へ縮む細い輪（敵が出てくる）
		Stain = 2,			// ⑤ 地面に残るしみ
		Dust = 3,			// ⑥ 土煙の輪
		Streaks = 4,		// ③ 放射状のすじ
		Tail = 5,			// 弾の尾（地面ではなく、弾の後ろに立てる）
		SpawnMark = 6,		// 敵が出てくる印（細い破線の輪が 2 本、回りながら縮む。面は塗らない）
		Heart = 7,			// 回復の玉のハート（カメラを向けた板に描く。effectParam は明るさの倍率）
		Charge = 8,			// はさみ雷のたまり具合の輪（地面。effectParam は、たまり具合 0～1）
		Cue = 9,			// タイミング打ちの押しどきの細い輪（地面。effectParam は、輪の半径の割合）
		Aim = 10,			// 弾を撃つ敵の構えの線（地面。effectParam は、構えの進み具合 0～1）
		Bind = 11,			// はさまれて撃てない敵の足元の金の輪（地面。effectParam は、0～1 で輪の半径、1～2 でほどける途中）
		TimingArc = 12,		// タイミング打ちの「使えるか」の金の弧（地面。effectParam は、満ちた割合 0～1）
		Slash = 13,			// 結びの糸で切った瞬間の切り傷の光（カメラを向けた細長い板。effectParam は進み具合 0～1）
		DizzyStar = 14,		// ボスの気絶の星（カメラを向けた板の 5 つ角の星。effectParam は明るさの倍率。BossView が同じ番号で使う）
	};

	// 形の部品の板を 1 枚足す（ふだんの Blast とちがい、毎フレーム描き直すもの用。玉・はさみ雷の輪・押しどきの輪）。
	// matrix は 1×1 の板を置く行列。progress は effectParam にそのまま入る
	void AddShape(RenderWorld& world, const DirectX::XMMATRIX& matrix, const DirectX::XMFLOAT3& color, BlastStyle style, float progress) const;

	// ① 白い芯。カメラを向いた十字の光を、ほんの一瞬だけ出す
	struct Core
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 color;
		float size;
		float ageSec;
		float lifeSec;
	};

	// ④ 破片のメッシュ（光らない石のかけら・敵のゼリーのかたまり）。重力で落ちて、地面ではねて、転がって止まる
	struct Debris
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 velocity;
		float yawRad;
		float pitchRad;
		float yawSpeed;
		float pitchSpeed;
		float size;
		float ageSec;
		float lifeSec;
		DirectX::XMFLOAT3 color;
		bool isJelly;
	};

	// 前のフレームの、自分の弾 1 つ（誰が撃った弾かを、フレームをまたいで覚える）
	struct BulletTrack
	{
		Vec2 position;
		Vec2 direction;
		int owner;
	};

	static constexpr int WING_COUNT = 2;

	// カメラを寄せて紹介する敵の種類の数（Basic・Tank・Ranged・Turret。ボスは別の見せ方をする）
	static constexpr int INTRODUCED_KIND_COUNT = 4;

	// 見た目のモデルを持っている敵の種類の数（ボスは BossView が描く）
	static constexpr int ENEMY_LOOK_COUNT = 4;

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
		BlastStyle style;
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

	// 敵の登場を見せるカメラの動き。ふだんのカメラから敵へ寄って、少し止めて、また戻る
	struct Cutscene
	{
		bool isActive = false;

		// true なら、寄りきっている間だけゲームを止める（新しい敵の紹介）。false なら止めない（ボスの登場）
		bool pausesGame = false;

		// true なら、ボスの今いる場所を見続ける
		bool followsBoss = false;

		// true なら、猫（1P）の今いる場所を見続ける（合体した瞬間に寄るとき）
		bool followsPlayer = false;
		Vec2 focus;
		float focusHeight = 0.0f;
		float distance = 0.0f;

		// 寄ったときの見下ろす角度。ボスの登場だけ、低い所から見上げる角度にする
		float pitchRad = CUTSCENE_PITCH_RAD;
		float elapsedSec = 0.0f;
		float durationSec = 0.0f;
		int captionKind = NO_CAPTION;
	};

	Mesh m_quad;
	Mesh m_sphere;
	Mesh m_ringMesh;

	// Blender で作ったモデル。目は体と同じ座標で作ってあるので、同じ行列で置けば顔に重なる
	Mesh m_catBody;
	Mesh m_catEyes;

	// 敵（ボスの手下のネズミ 4 種類）の部品。並び順は EnemyKind と同じ（Basic・Tank・Ranged・Turret）。
	// どの部品も同じ座標で作ってあるので、同じ行列で重ねて置く。その種類にない部品（Basic の持ち物など）は読み込まない
	Mesh m_enemyBody[ENEMY_LOOK_COUNT];		// 毛の体
	Mesh m_enemyFace[ENEMY_LOOK_COUNT];		// 目・鼻・前歯
	Mesh m_enemyProp[ENEMY_LOOK_COUNT];		// 身に着けた物
	Mesh m_enemyHeld[ENEMY_LOOK_COUNT];		// 手に持つ物（まほうつかいの杖）
	Mesh m_enemyGlow[ENEMY_LOOK_COUNT];		// 攻撃の合図で光る所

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

	// 合体した猫の部品（体の色・目の色・宝石の色は、モデルの頂点の色に入っている）と、ドロップアイテムの「合体のかけら」。
	// 羽は、ふだんの猫の羽を大きさを変えて4枚付ける
	Mesh m_fusionBody;
	Mesh m_fusionSkin;
	Mesh m_fusionEyes;
	Mesh m_fusionGold;
	Mesh m_fusionGems;
	Mesh m_fusionRuff;
	Mesh m_shard;
	ParticleSystem m_particles;

	// ボス（おおネズミ）の見た目は量が多いので、別のクラスに分けてある
	BossView m_bossView;

	// 命中の手ごたえ（ヒットストップ・揺れ・火花・数字）
	ImpactEffects m_impact;
	Cutscene m_cutscene;

	// もう紹介した敵の種類。同じ種類は、その回の遊びで1回しか紹介しない。並び順は EnemyKind と同じ
	bool m_isKindIntroduced[INTRODUCED_KIND_COUNT] = {};

	// 前のフレームの、ゲームの経過時間。巻き戻っていたら「最初からやり直した」と分かる
	float m_lastGameElapsedSec = 0.0f;
	std::vector<Flash> m_flashes;
	std::vector<Blast> m_blasts;
	std::vector<Bolt> m_bolts;
	std::vector<DelayedEffect> m_delayedEffects;
	std::vector<Core> m_cores;
	std::vector<Debris> m_debris;

	// 倒した敵をつぶし始めた場所と、そこからの本当の時間（秒）。ヒットストップでゲームが止まっている間も、つぶす動きを進めるため
	struct KillSquash
	{
		Vec2 position;
		float ageSec;
		// はじける時刻（倒してからの本当の秒数）= 実際に止まっている長さ。ここまで、白くふくらんで震える（ため）
		float burstSec;
	};
	std::vector<KillSquash> m_killSquashes;

	// ネズミの敵の走り方（見た目だけ）。敵 1 体ごとに、前のフレームの位置から速さを測り、はねる動きの進み具合を数える
	struct EnemyGait
	{
		uint32_t id;			// 敵の番号（Enemy::GetId）
		Vec2 lastPosition;
		float runAmount;		// 0 = 止まっている、1 = その種類の決まった速さで走っている（なめらかにならした値）
		float strideCycles;		// はねた回数（1 で 1 回はねる。走った距離に合わせて進む）
		float bombReturnSec;	// ばくだんネズミ：投げた爆弾が着いてからの秒数（投げている間は 0。まだ投げていなければ NEVER_THROWN_SEC）
		bool hasAttacked;		// 一度でも攻撃した（自分の予告・構えを見た）。まだなら、攻撃の後の余韻を出さない
		bool hadOwnAoe;			// 前のフレームに、自分の足元の予告円が出ていた（消えた瞬間 = 攻撃が当たった瞬間）
		float pressedAmount;	// まほうつかい：はさまれて撃てない割合（0～1。なめらかにならした値）
	};
	// 敵 1 体の、攻撃の動きの姿勢（見た目だけ。モデルの座標 = 足元の半径 1 の単位で、置く行列の前に掛ける）
	struct EnemyAttackPose
	{
		DirectX::XMMATRIX body;	// 体全体（全部の部品に掛ける）
		DirectX::XMMATRIX held;	// 手に持つ物（杖と玉）だけに、body より先に掛ける
		DirectX::XMMATRIX bomb;	// 手の爆弾だけに、body より先に掛ける
		float orbScale;			// 杖の玉の大きさの倍率
		float chargeAmount;		// チャージの進み具合（0～1。玉のまわりの回る輪の濃さ）
		bool isBombShown;		// 手の爆弾を描くか
	};
	// 攻撃の「ため → 攻撃 → 余韻」の姿勢を、ゲームの状態（予告の経過秒・次の攻撃までの残り秒）から計算する。
	// 時計はゲームの時間（予告円・当たり判定と同じ時計）。ヒットストップ・スローの間は、予告円と一緒に止まる・遅くなる
	EnemyAttackPose ComputeEnemyAttackPose(const Game& game, const Enemy& enemy) const;
	// 足元の範囲攻撃が当たった瞬間（ちびがぶつかった・よろいが倒れ込んだ）の、足元の淡い砂ぼこり
	void EmitAttackLanding(const Enemy& enemy);
	// まほうつかいネズミのチャージで、杖の先の玉へ吸い込まれる光の粒
	void EmitChargeMotes(const Game& game);
	static constexpr float NEVER_THROWN_SEC = 1000.0f;
	std::vector<EnemyGait> m_enemyGaits;
	// 敵の位置の変わり方から、走っている割合と、はねる動きの進み具合を更新する（いなくなった敵の分は消す）
	void UpdateEnemyGaits(const Game& game, float deltaSec);
	// 番号 id の敵の走り方を探す。まだ無ければ nullptr
	const EnemyGait* FindEnemyGait(uint32_t id) const;

	// 前のフレームの自分の弾と、今のフレームの弾それぞれの撃ち手（game.GetBullets() と同じ並び。敵の弾は -1）
	std::vector<BulletTrack> m_bulletTracks;
	std::vector<int> m_bulletOwners;

	// ブレイクしてからの本当の時間（秒）。まだブレイクしていなければ、大きな値
	float m_secondsSinceBossBroken = NEVER_BROKEN_SEC;
	static constexpr float NEVER_BROKEN_SEC = 1000.0f;

	// 遅らせて出す演出の、出来事からの秒数。
	// ブレイク：止まる（0.16 秒）→ 0.2 秒で粒 → 0.35 秒で帯。倒した：止まる（0.3 秒）→ 0.3 秒で白い粒 → 0.45 秒で金の噴水。
	// 合体：2 体の色の粒はすぐ（混ざる瞬間）→ 止まる（0.2 秒）の後、0.25 秒で金の粒
	static constexpr float BREAK_BURST_DELAY_SEC = 0.2f;
	static constexpr float DEFEAT_BURST_DELAY_SEC = 0.3f;
	static constexpr float DEFEAT_FOUNTAIN_DELAY_SEC = 0.45f;
	static constexpr float FUSION_GOLD_DELAY_SEC = 0.25f;
	// ブレイクで散らす金の粒の数（100 では、よろめくボスと足元の金の円が粒に埋もれた）
	static constexpr int BREAK_BURST_COUNT = 60;
	// ブレイクの瞬間の光。強い光（白く飛ぶ）はこの秒数（60fps の約 2 コマ）だけで、その後は RING_COLOR × この明るさの弱い金の光を残す
	static constexpr float BREAK_WHITE_FLASH_SEC = 0.035f;
	static constexpr float BREAK_GOLD_LIGHT_BRIGHTNESS = 0.35f;

	// かけらの足元の金の輪と光の柱を、出てからこの秒数（ゲームの時間）待って、この秒数かけて光らせる（ブレイクの帯が出てから光るように）
	static constexpr float SHARD_MARKER_DELAY_SEC = 0.25f;
	static constexpr float SHARD_MARKER_FADE_SEC = 0.2f;

	Random m_random;

	// カメラが見ている地面の点と、そこまでの距離。急に動くと酔うので、なめらかに追いかけさせる
	Vec2 m_cameraTarget;
	float m_cameraDistance = CAMERA_MIN_DISTANCE;

	// 距離をばねで動かすための、今の寄り引きの速さ（m/秒）。寄り始め・引き始めがなめらかになるよう、速さも持ち越す
	float m_cameraDistanceSpeed = 0.0f;

	// 今の目標の距離（全部が収まる距離）。撮影のログで、追いかけの遅れと見比べるために持っておく
	float m_cameraGoalDistance = CAMERA_MIN_DISTANCE;

	// カメラに収めたい点（猫・近い敵・弾・予告の端）。毎フレーム作り直すので、メモリを取り直さないよう持っておく
	std::vector<DirectX::XMFLOAT3> m_framePoints;

	// m_framePoints のうち、この番号から後ろは「なるべく収める点」（引く量に上限がある）。前は「必ず収める点」
	size_t m_softFramePointStart = 0;

	// カメラが回り込んでいる角度（ラジアン）。0 のとき手前（-Z）から奥を見る。ばねで目標へ近づけるので、速さも持ち越す
	float m_cameraYawRad = 0.0f;
	float m_cameraYawVelocity = 0.0f;
	bool m_isCameraSnapped = false;
	CameraMode m_cameraMode = CameraMode::Follow;
	float m_timeSec = 0.0f;

	// 出しっぱなしの粒を出すための、たまった時間（フレームの速さで量が変わらないようにする）
	float m_emitCarrySec = 0.0f;

	// タイミング打ちが決まってからの秒数（猫ごと。小さくはねる動きに使う）。まだなら大きな値
	float m_timingHopSec[Game::PLAYER_COUNT] = { NEVER_TIMING_SEC, NEVER_TIMING_SEC };
	// 2 体が同時に食らった瞬間の、ゲームの経過秒（2 体ともを、のけぞらせるのに使う。ゲームの時間で数えるのは、
	// 猫ののけぞり（PlayerState::hurtElapsedSec）と同じ時計にして、2 体の動きをそろえるため）。まだなら大きな負の値
	float m_doubleHurtGameSec = -NEVER_DOUBLE_HURT_SEC;
	// 最後に遊んでいたフレームの、ゲームの経過秒（GetPlayElapsedSec）。まだ遊んでいなければ負
	float m_playElapsedSec = -1.0f;
	static constexpr float NEVER_DOUBLE_HURT_SEC = 1.0e6f;
	static constexpr float NEVER_TIMING_SEC = 1000.0f;

	// 押しどきの輪：リングがその猫に着くまでの見込みの秒数（猫ごと）。リングが向かっていなければ負
	float m_cueArrivalSec[Game::PLAYER_COUNT] = { -1.0f, -1.0f };
	// 前のフレームの、1 本目のリングから猫までの距離と、リングが近づいているか（近づく向きと速さを測るため）
	float m_lastRingDistance[Game::PLAYER_COUNT] = { 0.0f, 0.0f };
	bool m_isRingApproaching[Game::PLAYER_COUNT] = { false, false };
	// 測ったリングの速さ（m/秒）。ヒットストップでリングが止まっている間は、前の値を使う
	float m_ringSpeedEstimate = 0.0f;

	// 押しどきの輪を進める（リングが近づく速さから、着くまでの秒数を見込む）
	void UpdateTimingCue(const Game& game, float deltaSec);
	// 押しどきの輪を描く
	void AddTimingCue(const Game& game, RenderWorld& world) const;
	// 猫 index の足元に、押しどきの輪を出してよいか。条件はここ 1 か所にまとめる（遊んでいる最中で、Game::IsTimingReady の間だけ）
	static bool IsTimingCueAllowed(const Game& game, int index);
	// --- 変わったルールを、画面から読めるようにする（8 回目の見た目の 2 回目） ---
	// 「はさまれて撃てない」敵の足元の金の輪 1 つ。敵には番号が無いので、前のフレームの場所にいちばん近い敵を、同じ敵とみなして追いかける
	struct BindMark
	{
		Vec2 position;
		float boundSec;		// はさまれてからの秒数（ほどけている間は使わない）
		float releaseSec;	// 外れてからの秒数。負なら、まだはさまれている
	};
	std::vector<BindMark> m_bindMarks;
	// 敵ごとの「はさまれて撃てない」を見て、輪を作る・追いかける・ほどく
	void UpdateBindMarks(const Game& game, float deltaSec);
	// 足元の金の輪と、2 体を結ぶ線の、その敵に近い所の金の明るみ
	void AddBindMarks(const Game& game, RenderWorld& world, const Camera& camera) const;
	// 弾を撃つ敵の構えの線（地面）
	void AddAimLines(const Game& game, RenderWorld& world) const;

	// タイミング打ち：使える状態に戻った瞬間からの秒数（満ちた瞬間に小さく光らせる）。まだなら大きな値
	float m_timingReadyFlashSec = NEVER_TIMING_SEC;
	// 前のフレームに、待ちの 2 秒の途中だったか（待ちが終わって使えるようになった瞬間だけ光らせる。合体が解けた瞬間などは光らせない）
	bool m_wasTimingCoolingDown = false;
	// 猫の足元の輪の外の、タイミング打ちの「使えるか」の金の弧
	void AddTimingArcs(const Game& game, RenderWorld& world) const;

	// --- 固定砲台（置き物の敵）の砲弾（9 回目の仕様 G） ---
	// 前のフレームの予告円 1 つ。AoeCancelled（予告が消えた）の出来事は、消えた予告そのものを持たないので、
	// 砲弾がどこを飛んでいたか・どこから撃ったかは、前のフレームの予告から、出した敵の番号で引く
	// （中心で引くと、同じ場所をねらう砲台 2 体の予告を取り違えた）
	struct AoeSnapshot
	{
		Vec2 center;
		float radius;
		Vec2 origin;
		float progress;		// 0～1（予告の進み具合 = 砲弾の飛んだ割合）
		bool isLobbed;
		uint32_t ownerId;	// 出した敵の番号（出来事の detail と突き合わせる）
	};
	std::vector<AoeSnapshot> m_lastAoes;
	// 消された予告円（持ち主が倒れた）。0.15 秒で外枠がほどけて消える（「消えた = 安全」と分かるように）
	struct FadingAoe
	{
		Vec2 center;
		float radius;
		float ageSec;
	};
	std::vector<FadingAoe> m_fadingAoes;
	// 予告円の出来事（出た・消えた）を見て、口の光・砲弾のはじけ・ほどける円を出す。最後に、今のフレームの予告を覚える
	void UpdateAoeEffects(const Game& game, float deltaSec);
	// 砲弾（山なりに飛ぶ赤橙の玉・短い尾・真下の影）を描く
	void AddShells(const Game& game, RenderWorld& world, const Camera& camera) const;
	// 砲弾の通った後に、火の粉を残す
	void EmitShellTrails(const Game& game);
	// 進み具合 progress（0～1）のときの砲弾の位置と、進む向き（長さ 1）
	static DirectX::XMFLOAT3 ShellPosition(const Vec2& origin, const Vec2& center, float progress);
	static DirectX::XMFLOAT3 ShellDirection(const Vec2& origin, const Vec2& center, float progress);
	// 爆弾（砲弾）が飛び出す高さ（m）。ばくだんネズミが頭の前上で持っている爆弾の中心の高さ（モデルの TURRET_BOMB_HOLD.y 2.56 × 半径 0.50 × 1.18 = 1.51）。
	// 見た目だけの数字（山なりの式がこの高さから始まる）
	static constexpr float TURRET_MUZZLE_HEIGHT = 1.51f;
	// 山なりの高さ = 飛ぶ距離 × この割合（上限 SHELL_MAX_ARC m）。遠いほど高く上がる
	static constexpr float SHELL_ARC_RATIO = 0.35f;
	static constexpr float SHELL_MAX_ARC = 4.0f;
	// 爆弾の玉の大きさ（半径 m）と、鉄の金属っぽさ・ざらつき
	// （0.46 の大きな鉄の玉は、手に持った爆弾（半径 約 0.24 m）とつながらなかったので、少し大きいくらいに）
	static constexpr float SHELL_SIZE = 0.30f;
	// 爆弾の導火線の火花（玉の真上に出す、ちらつく橙の光。直径 m・明るさ・ちらつく速さ（ラジアン/秒））
	static constexpr float SHELL_FUSE_SPARK_SIZE = 0.55f;
	static constexpr float SHELL_FUSE_SPARK_GLOW = 1.6f;
	static constexpr float SHELL_FUSE_FLICKER_SPEED = 37.0f;
	static constexpr float SHELL_IRON_METALLIC = 0.8f;
	static constexpr float SHELL_IRON_ROUGHNESS = 0.4f;
	// 鉄の玉が自分で光る強さ（ふだんは、熾火のようにほんのり。着く直前は 1 まで上げる）と、ふちの橙の光の強さ
	// （熾火 0.06・ふち 0.55 では、玉ぜんたいが赤茶の銅色に見え、鉄に見えなかった）
	static constexpr float SHELL_EMBER_GLOW = 0.0f;
	static constexpr float SHELL_RIM_GLOW = 0.30f;
	// まわりの橙の光（直径 m と強さ）。着く直前は、この割合だけ大きく・この強さだけ足して明るくする
	static constexpr float SHELL_HALO_SIZE = 1.8f;
	static constexpr float SHELL_HALO_GLOW = 0.9f;
	static constexpr float SHELL_LANDING_HALO_GROW = 0.5f;
	static constexpr float SHELL_LANDING_HALO_GLOW = 0.45f;
	// 着く直前の、明るくする秒数
	static constexpr float SHELL_LANDING_GLOW_SEC = 0.2f;
	// 後ろの熱の尾（橙の光の板）の長さ・幅・強さ
	static constexpr float SHELL_TAIL_LENGTH = 1.4f;
	static constexpr float SHELL_TAIL_WIDTH = 0.55f;
	static constexpr float SHELL_TAIL_GLOW = 0.40f;
	// 煙の尾：煙の玉の数・何秒前の位置ごとに置くか・大きさ（砲弾の半径に対する、いちばん前と後ろの倍率）・
	// 光の板の大きさに掛ける倍率（丸い光は、ふちへ向かって消えるので、見える大きさより板を大きくする）
	static constexpr int SHELL_SMOKE_COUNT = 8;
	static constexpr float SHELL_SMOKE_SPACING_SEC = 0.04f;
	static constexpr float SHELL_SMOKE_START_SCALE = 0.75f;
	static constexpr float SHELL_SMOKE_END_SCALE = 1.6f;
	static constexpr float SHELL_SMOKE_GLOW_SPREAD = 1.8f;
	// 真下のうすい影：直径（m）に掛ける倍率（低い・高い）と濃さ（低い・高い）、飛ぶ向きへの伸ばし
	static constexpr float SHELL_SHADOW_SIZE = 1.0f;
	static constexpr float SHELL_SHADOW_LOW_SCALE = 0.9f;
	static constexpr float SHELL_SHADOW_HIGH_SCALE = 1.9f;
	static constexpr float SHELL_SHADOW_LOW_DENSITY = 1.0f;
	static constexpr float SHELL_SHADOW_HIGH_DENSITY = 0.8f;
	static constexpr float SHELL_SHADOW_STRETCH = 1.25f;
	// うすい影の印（GlowAoe の animationPhase。Mesh.hlsl の BLOB_SHADOW_PHASE（-0.5）より小さい値）
	static constexpr float SHELL_SHADOW_PHASE = -1.0f;
	// 消された予告円が、ほどけて消えるまでの秒数。Mesh の GLOW_AOE に AOE_UNRAVEL_PARAM_BASE + 進み具合（0～1）を渡すと、ほどける絵になる
	// 10 回目：0.15 秒・予告のいちばん明るい色（AOE_COLOR × 0.65。トーンマップで白っぽく飛んだ）で、倒した後に灰白の輪が残って見えた。
	// 0.10 秒に短くし、色は元の赤をうすくしたもの（AOE_COLOR × AOE_UNRAVEL_BRIGHTNESS）にする。白は「当たった芯・倒れた瞬間」だけ
	static constexpr float AOE_UNRAVEL_SEC = 0.10f;
	static constexpr float AOE_UNRAVEL_BRIGHTNESS = 0.22f;
	static constexpr float AOE_UNRAVEL_PARAM_BASE = 2.0f;

	// 結びの糸で切った瞬間の切り傷の光
	struct Slash
	{
		Vec2 position;
		Vec2 direction;	// 2 体を結ぶ線の向き（長さ 1）
		float ageSec;
	};
	std::vector<Slash> m_slashes;
	void AddSlashes(RenderWorld& world, const Camera& camera) const;

	// 吸い寄せられている玉の尾・結びの糸に沿って流れる粒
	void EmitOrbTrails(const Game& game);
	void EmitThreadMotes(const Game& game);
	// 張りつめの強さ（0 = 近い・効いていない、1 = いちばん効く距離より離れている）。持っていなければ 0。距離の数字はルール（Game::GetTensionAmount）が持つ
	float GetTensionAmount(const Game& game) const;

	void UpdateCamera(const Game& game, float deltaSec);
	void UpdateCameraYaw(const Vec2& fromPlayer1ToPlayer2, float deltaSec);

	// 画面に収めたい点を m_framePoints に集める。猫から遠い脅威ほど、猫のほうへ引き寄せた点にする（遠くの敵のために引きすぎないように）
	void CollectFramePoints(const Game& game);

	// 点 point を、猫から近い（nearDistance 以内）ならそのまま、遠い（farDistance 以上）なら猫の位置まで引き寄せて足す。間はなめらかにつなぐ
	void AddThreatPoint(const Game& game, const DirectX::XMFLOAT3& point, float nearDistance, float farDistance);
	void HandleEvents(const Game& game);
	// 遅らせた演出の時間を進めて、時間が来たものを出す
	void UpdateDelayedEffects(float deltaSec);
	void PlayDelayedEffect(const DelayedEffect& effect);
	// 出しっぱなしの粒を、1回ぶん（1/60 秒ぶん）出す。下の4つをまとめて呼ぶ
	void EmitAmbient(const Game& game);
	void EmitRingTrail(const Game& game);
	void EmitCatSparkles(const Game& game);
	void EmitBulletTrails(const Game& game);
	void EmitAoeEmbers(const Game& game);

	// 高さ height の、半径 spread の範囲のどこかから、ゆっくりただよう粒を1つ出す
	void EmitSparkle(const Vec2& position, float height, float spread, const DirectX::XMFLOAT3& color);

	// 地面すれすれを、輪になって外へ走る粒を出す。radius は輪の最初の半径、speed は広がる速さ（m/秒）
	void EmitGroundRing(const Vec2& center, float radius, float speed, const DirectX::XMFLOAT3& color, int count, float lifeSec, float size);

	// 真上へ噴き上がって、放物線で落ちてくる粒を出す
	void EmitFountain(const Vec2& center, float height, const DirectX::XMFLOAT3& color, int count, float speed);
	void UpdateCutscene(const Game& game, float deltaSec);
	void StartEnemyIntroduction(EnemyKind kind, const Vec2& position, float radius);
	void AddFlash(const Vec2& position, float height, const DirectX::XMFLOAT3& color, float radius, float lifeSec);
	// 何度も同時に起きる出来事（敵の範囲攻撃の爆発・よけた）の床を照らす光。近く（FLASH_SHARE_DISTANCE 以内）に、まだ明るい光（寿命の前半）があれば、
	// その光が同じ所を照らしているので、点光源は足さない（光る板・粒はそのまま出す）。
	// 10 回目：範囲攻撃 7 つ・よけた 3 つが同じ瞬間に起きて、点光源が上限の 16 個を超え（いちばん多いフレームで 22 個）、遠くの光が点いたり消えたりした
	void AddSharedFlash(const Vec2& position, float height, const DirectX::XMFLOAT3& color, float radius, float lifeSec);
	static constexpr float FLASH_SHARE_DISTANCE = 5.0f;
	static constexpr float FLASH_SHARE_AGE_RATIO = 0.5f;

	// --- 形の部品を出す ---
	void AddBlast(const Vec2& center, float radius, const DirectX::XMFLOAT3& color, float lifeSec, BlastStyle style);
	void AddCore(const Vec2& position, float height, const DirectX::XMFLOAT3& color, float size, float lifeSec);
	// 破片のメッシュを count 個、center から放射状に飛ばす。isJelly なら敵の色のゼリー、false なら暗い石
	// push（長さ 1）を渡すと、全部の破片をその向きへ寄せて飛ばす（長さ 0 なら全方向）
	void EmitDebris(const Vec2& center, float spread, const DirectX::XMFLOAT3& color, int count, float speed, bool isJelly, const Vec2& push = Vec2());
	// 破片を寄せるときに足す速さ（破片の速さに対する割合）
	static constexpr float DEBRIS_PUSH_RATIO = 0.9f;

	// position のそばを通っているリングの、進んでいる向き（長さ 1）。そばにリングが無い・止まっているなら長さ 0
	Vec2 FindRingDirection(const Game& game, const Vec2& position) const;
	// リングの進む向きを測るための、前のフレームのリングの位置と、測った向き（リングごと）
	Vec2 m_lastRingPositions[Enemy::MAX_RING_COUNT];
	Vec2 m_ringDirections[Enemy::MAX_RING_COUNT];
	// リングの中心がこの距離（m）より近いとき、「そのリングで倒した」とみなす
	static constexpr float RING_KILL_MATCH_DISTANCE = 2.0f;
	// 重力で落ちて地面ではねる、光る粒（しぶき・火花）。上向きの速さを足して、放物線で飛ばす
	void EmitArcBurst(const Vec2& center, float height, const DirectX::XMFLOAT3& color, int count, float speed, float lifeSec, float size);
	void UpdateDebris(float deltaSec);
	// 弾の撃ち手を、前のフレームの弾から引き継ぐ（新しい弾は、いちばん近い猫が撃ったとみなす）
	void UpdateBulletOwners(const Game& game, float deltaSec);
	int FindNearestPlayer(const Game& game, const Vec2& position) const;
	DirectX::XMFLOAT3 BulletColor(const Bullet& bullet, size_t index) const;
	// 撃ち手（猫の番号か FUSED_OWNER）の光の色に scale を掛けた色。分からなければ、自分の弾の決まった色
	DirectX::XMFLOAT3 OwnerColor(int owner, float scale) const;
	// 自分の攻撃の演出（衝撃波・よけた）の色。position にいちばん近い猫の色（合体中は合体の色）
	DirectX::XMFLOAT3 CatEffectColor(const Game& game, const Vec2& position) const;
	// 倒したときの光の色：体の色の色相を保ち、鮮やかさを少し落として、いちばん強い成分を brightness にそろえた色
	static DirectX::XMFLOAT3 KillGlowColor(const DirectX::XMFLOAT3& bodyColor, float brightness);
	void AddCores(RenderWorld& world, const Camera& camera) const;
	void AddDebris(RenderWorld& world) const;

	// 範囲の中のあちこちから、上へ昇る火の粉を出す（「この範囲全部が攻撃された」と見て分かるように）
	void EmitRisingSparks(const Vec2& center, float radius, const DirectX::XMFLOAT3& color, int count, float size = RISING_SPARK_SIZE);

	// isFallen が true なら、ゲームオーバーの「力が抜けた」姿（低く沈めて、前へうなだれる）で描く
	void AddPlayer(const PlayerState& player, int index, bool isFallen, RenderWorld& world) const;

	// 猫 index に、どちらの猫の見た目（色）を使うか。タイトルだけ入れ替える（タイトルのカメラは正面から見るので、そのままだと 1P が右に映る）
	int TitleLookIndex(int index) const;
	// isInDanger は、猫が敵の予告円の中にいるとき true（輪を明るくして、赤い塗りに負けないようにする）
	void AddPlayerMarker(const PlayerState& player, int index, bool isInDanger, RenderWorld& world) const;
	// 足元の目印の明るさの倍率（予告円の中にいるとき）
	static constexpr float MARKER_DANGER_BOOST = 1.6f;
	void AddFusedPlayer(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddShards(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddExpOrbs(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddPincerMarker(const Game& game, RenderWorld& world) const;
	void AddBlasts(RenderWorld& world) const;
	void AddBolts(RenderWorld& world, const Camera& camera) const;
	void AddRing(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddRingModel(const Game& game, int ringIndex, RenderWorld& world, const Camera& camera) const;
	void AddEnemies(const Game& game, RenderWorld& world) const;
	void AddBullets(const Game& game, RenderWorld& world, const Camera& camera) const;
	void AddAoeWarnings(const Game& game, RenderWorld& world) const;
	void AddFlashes(RenderWorld& world) const;

	// 1×1 の板を、カメラのほうへ向けて置く行列を作る
	static DirectX::XMMATRIX MakeBillboard(const DirectX::XMFLOAT3& position, float width, float height, const Camera& camera);
	static DirectX::XMFLOAT3 EnemyColor(EnemyKind kind);
	static DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& color, float scale);

	// --- カメラ ---
	// 見下ろす角度。約 46 度（前の約 51 度より少し寝かせて、猫の顔が見える割合を増やす。寝かせすぎると、手すりの外のぼけた背景が増える）
	static constexpr float CAMERA_PITCH_RAD = 0.80f;
	static constexpr float CAMERA_FOV_Y_RAD = 0.70f;	// 約 40 度

	// 注視点の高さ（地面から少し上。猫の体の高さあたり）
	static constexpr float CAMERA_TARGET_HEIGHT = 0.4f;

	// 寄り引きの両端。2 体が近くて、まわりに脅威がないときが最も寄った距離（猫が画面の高さの約 9%）。
	// 2 体が離れたり、脅威が近づいたりしたら、全部が収まる距離まで引く
	static constexpr float CAMERA_MIN_DISTANCE = 11.5f;
	static constexpr float CAMERA_MAX_DISTANCE = 30.0f;
	static constexpr float CAMERA_CLOSE_UP_DISTANCE = 5.5f;

	// --- タイトル画面のカメラ ---
	static constexpr float TITLE_DISTANCE = 6.8f;
	static constexpr float TITLE_PITCH_RAD = 0.10f;

	// 猫より上を見ることで、猫を画面の下半分に置く（上半分にタイトルの文字を出すため）
	static constexpr float TITLE_TARGET_HEIGHT = 1.95f;
	static constexpr float TITLE_SWAY_ANGLE_RAD = 0.38f;
	static constexpr float TITLE_SWAY_SPEED = 0.22f;

	// 猫のまわりに、最低これだけの余白（m）を映す（動く先と、すぐ近くの敵が見えるように）
	static constexpr float CAMERA_CAT_MARGIN = 2.5f;
	// 猫の上の、収めたい高さ（羽の先まで）
	static constexpr float CAMERA_CAT_TOP_HEIGHT = 2.2f;

	// 収めたい点を、画面の端からこれだけ内側（画面の半分の幅・高さに対する割合）に入れる。
	// 上は HP やボスの名前の帯、下は合体の帯があるので、上下を広めにとる
	static constexpr float CAMERA_SAFE_SIDE = 0.10f;
	static constexpr float CAMERA_SAFE_TOP = 0.22f;
	static constexpr float CAMERA_SAFE_BOTTOM = 0.16f;

	// 注視点が追いかける速さ（1 秒あたり、残りの距離のどれだけを詰めるか）
	static constexpr float CAMERA_FOLLOW_SPEED = 3.0f;
	// 注視点の遅れを補うために、目標の距離より余分に引いてよい長さ（m）
	static constexpr float CAMERA_MAX_LAG_PULL = 1.2f;

	// 寄り引きのばねの硬さ。引く（危ないものを早く見せる）ほうを硬く、寄るほうはゆっくりにする。
	// 行き過ぎずに着く減衰（臨界減衰）と組にして使うので、着くまでの時間はおよそ 4 / √(硬さ) 秒（引く 約 1 秒、寄る 約 1.6 秒）
	static constexpr float CAMERA_ZOOM_OUT_SPRING = 16.0f;
	static constexpr float CAMERA_ZOOM_IN_SPRING = 6.0f;

	// 脅威を収める範囲。猫からの距離が near 以内なら必ず収め、far より遠いものは気にしない（間はなめらかにつなぐ）。
	// 弾を撃つ敵は遠くから撃ってくるので広めに、ボスの予告は大きいので広めにとる
	// 間（near～far）にある脅威は、猫のほうへ引き寄せた点で数えるので、画面の端で体が切れることがある。間は狭くしておく
	static constexpr float THREAT_MELEE_NEAR = 7.0f;
	static constexpr float THREAT_MELEE_FAR = 9.0f;
	static constexpr float THREAT_SHOOTER_NEAR = 9.0f;
	static constexpr float THREAT_SHOOTER_FAR = 12.0f;
	static constexpr float THREAT_BULLET_NEAR = 7.0f;
	static constexpr float THREAT_BULLET_FAR = 9.0f;
	static constexpr float THREAT_AOE_NEAR = 6.0f;
	static constexpr float THREAT_AOE_FAR = 10.0f;
	// ボスの予告は大きいので、猫の近く（逃げる先）の端だけを収める。遠い側の端まで収めると、引きすぎて猫が豆粒になる
	static constexpr float THREAT_BOSS_ZONE_NEAR = 4.5f;
	static constexpr float THREAT_BOSS_ZONE_FAR = 9.0f;

	// ボスの予告のうち、舞台ぜんたいのような大きなものは、中心からこの半径までを収める（全部を収めると引きすぎて、猫が豆粒になる）
	static constexpr float BOSS_ZONE_FRAME_LIMIT = 8.0f;

	// ボスの頭の上（冠）までの高さ
	static constexpr float BOSS_TOP_HEIGHT = 4.8f;

	// のしかかりの予備動作が始まったら、跳んだ時の高さまで先に上へ振って・少し引いておく（跳んでから引くと、上へ消えたボスを追いかけることになる）。
	// 一番高い所での冠の高さ = 跳ぶ高さ（BossView::SLAM_JUMP_HEIGHT）+ 冠までの高さ（BOSS_TOP_HEIGHT）。
	// 頭まで入りきらないときは、下の上限（引く量・上へ振る量）の中で、入る所まで収める。上限なしで収めると、引きすぎて猫が豆粒になる
	static constexpr float BOSS_SLAM_FRAME_HEIGHT = BossView::SLAM_JUMP_HEIGHT + BOSS_TOP_HEIGHT;

	// 「なるべく収める点」（跳んだボス）のために、「必ず収める点」で決まる距離からさらに引いてよい上限（m）
	static constexpr float CAMERA_SOFT_MAX_EXTRA_PULL = 2.0f;
	// 同じく、上へ振ってよい上限（画面の縦の向きで、m）
	static constexpr float CAMERA_SOFT_MAX_SHIFT = 1.5f;

	// --- 回り込み ---
	// ばねの硬さ。大きいほど早く回り込む。行き過ぎずに最速で着く減衰（臨界減衰）と組にして使う
	static constexpr float YAW_SPRING = 36.0f;

	// 2体がこれより近いと、線の向きが決まらないので回さない
	static constexpr float YAW_MIN_SEPARATION = 0.05f;

	// 2体がこの距離より近いときは、近いほどゆっくり回す。
	// すれ違う瞬間は目標の角度が一気に反転するので、そのまま追うと画面が急に回って酔う
	static constexpr float YAW_FULL_SPEED_SEPARATION = 4.0f;
	static constexpr float YAW_MIN_SPEED_RATIO = 0.06f;

	// フレームが大きく飛んだときに、ばねが暴れないよう、ばねの計算 1 回で進める時間の上限。これより長いフレームは、小分けにして進める
	static constexpr float YAW_MAX_STEP_SEC = 1.0f / 30.0f;
	// 小分けにして追いつく時間の上限（秒）。読み込みなどで何秒も止まった後に、その分を全部計算しないため
	static constexpr float CAMERA_MAX_CATCH_UP_SEC = 0.5f;
	static constexpr float SHAKE_AMPLITUDE = 0.22f;

	// ボスの攻撃のうち、この半径より大きいものが出たときは画面を揺らす
	static constexpr float SHAKE_BLAST_RADIUS = 5.0f;

	// --- 敵の登場を見せるカメラ ---
	// 寄るのにかける秒数・寄りきって止める秒数・戻るのにかける秒数
	static constexpr float CUTSCENE_IN_SEC = 0.5f;
	static constexpr float CUTSCENE_HOLD_SEC = 0.9f;
	static constexpr float CUTSCENE_OUT_SEC = 0.55f;

	// 寄ったときの見下ろす角度（ふだんの約 46 度より低くして、敵を横から見上げ気味に映す）と、敵までの距離
	static constexpr float CUTSCENE_PITCH_RAD = 0.52f;
	static constexpr float CUTSCENE_ENEMY_DISTANCE = 6.0f;
	// ボスの登場は、寄って（10 m）、低い所から冠を見上げる（約 17 度）。体が上の黒い帯からはみ出さないよう、見る高さは体の真ん中
	static constexpr float CUTSCENE_BOSS_DISTANCE = 10.0f;
	static constexpr float CUTSCENE_BOSS_PITCH_RAD = 0.30f;
	static constexpr float CUTSCENE_BOSS_HEIGHT = 2.6f;

	// 落ちてくるボスを見上げるとき、これより高い所は追わない（真上を向きすぎて、地面が見えなくなるのを防ぐ）
	static constexpr float CUTSCENE_MAX_LOOK_UP_HEIGHT = 14.0f;

	// --- 合体 ---
	// 合体した猫を描く大きさと、浮かせる高さ。モデルはふだんの猫と同じ大きさで作ってあるので、
	// ふだんの猫（1.6 倍）の約 1.4 倍にして、ひと回り大きく見せる
	static constexpr float FUSION_SCALE = 2.2f;
	static constexpr float FUSION_HOVER_HEIGHT = 1.25f;

	// 合体した瞬間に、小さい所からふくらんで現れるのにかける秒数
	static constexpr float FUSION_APPEAR_SEC = 0.35f;

	// 合体が解ける、この秒数前から点滅させて知らせる
	static constexpr float FUSION_WARN_SEC = 1.8f;

	// 合体した瞬間にカメラを寄せる距離と、寄せておく秒数
	static constexpr float FUSION_CAMERA_DISTANCE = 6.0f;
	static constexpr float FUSION_CAMERA_SEC = 1.3f;

	// かけら：描く大きさ・浮かせる高さ・消える前に点滅を始める秒数
	static constexpr float SHARD_SCALE = 1.2f;
	static constexpr float SHARD_HEIGHT = 0.8f;
	static constexpr float SHARD_WARN_SEC = 3.0f;

	// --- 経験値の玉・回復の玉 ---
	// 浮かせる高さ（m）・上下の揺れの幅（m）と速さ・回る速さ（ラジアン/秒）
	static constexpr float ORB_HEIGHT = 0.42f;
	static constexpr float ORB_BOB_HEIGHT = 0.06f;
	static constexpr float ORB_BOB_SPEED = 4.0f;
	static constexpr float ORB_SPIN_SPEED = 2.4f;
	// 結晶の大きさ（かけらのモデルに掛ける。かけら 1.2 の約 2/3。0.42 では遊ぶときの大きさで 5 ピクセルの点になった）と、経験値 1 増えるごとに大きくする割合
	static constexpr float ORB_CRYSTAL_SCALE = 0.78f;
	static constexpr float ORB_VALUE_SIZE_STEP = 0.22f;
	// 出てきた瞬間にふくらむ秒数・はねる秒数（2 回ぶん）・最初にはねる高さ（m）
	static constexpr float ORB_APPEAR_SEC = 0.15f;
	static constexpr float ORB_BOUNCE_SEC = 0.55f;
	static constexpr float ORB_BOUNCE_HEIGHT = 0.45f;
	// 結晶のまわりの光の大きさ（m）と明るさ（EXP_ORB_HALO_COLOR に掛ける）
	static constexpr float ORB_HALO_SIZE = 1.25f;
	static constexpr float ORB_HALO_BRIGHTNESS = 0.30f;
	// きらめき：波の速さ・きらめく所（波の値がこれを超えた間だけ光る）・十字の光の大きさ（m）
	static constexpr float ORB_TWINKLE_SPEED = 2.6f;
	static constexpr float ORB_TWINKLE_THRESHOLD = 0.82f;
	static constexpr float ORB_TWINKLE_SIZE = 1.3f;
	// 回復の玉のハートの板の大きさ（m）
	static constexpr float ORB_HEART_SIZE = 0.95f;
	// 消える前の点滅：周期（秒。始め → 消える直前）・消えている半分の明るさ・最後に小さくなる割合
	static constexpr float ORB_BLINK_SLOW_SEC = 0.40f;
	static constexpr float ORB_BLINK_FAST_SEC = 0.10f;
	static constexpr float ORB_BLINK_DIM = 0.25f;
	static constexpr float ORB_BLINK_SHRINK = 0.35f;
	// 吸い寄せられている玉の尾の粒（1 回に出す確率・寿命 秒・大きさ m）
	static constexpr float ORB_TRAIL_CHANCE = 0.8f;
	static constexpr float ORB_TRAIL_LIFE_SEC = 0.22f;
	static constexpr float ORB_TRAIL_SIZE = 0.09f;

	// --- タイミング打ち ---
	// 決まった瞬間に、猫が小さくはねる秒数と高さ（m）
	static constexpr float TIMING_HOP_SEC = 0.28f;
	static constexpr float TIMING_HOP_HEIGHT = 0.30f;
	// 決まった瞬間の、その猫の色の輪（半径 m・寿命 秒・明るさ）と、金の火花の数・速さ・寿命・大きさ
	static constexpr float TIMING_RING_RADIUS = 1.7f;
	static constexpr float TIMING_RING_LIFE_SEC = 0.30f;
	static constexpr float TIMING_RING_BRIGHTNESS = 1.0f;
	static constexpr int   TIMING_SPARK_COUNT = 16;
	static constexpr float TIMING_SPARK_SPEED = 7.0f;
	static constexpr float TIMING_SPARK_LIFE_SEC = 0.28f;
	static constexpr float TIMING_SPARK_SIZE = 0.13f;
	// 押しどきの輪：リングが着くこの秒数前から出す。輪は足元の輪の CUE_START_SCALE 倍の半径から、足元の輪まで縮む
	static constexpr float CUE_LEAD_SEC = 0.45f;
	static constexpr float CUE_START_SCALE = 2.3f;
	// 押しどきの輪の明るさ（足元の輪の色に掛ける。ふだん → 押せば決まる間）。リングは 0.4～1 秒ごとに着くので、うすく細く
	static constexpr float CUE_BRIGHTNESS = 0.30f;
	static constexpr float CUE_WINDOW_BRIGHTNESS = 0.75f;
	// リングの速さを測るとき、これより短い距離の変化は「止まっている」とみなす（m）
	static constexpr float CUE_MIN_MOVE = 0.0005f;
	// タイミング打ちで強くなったリングの、面の光・まわりの光・尾の粒の数の倍率
	static constexpr float BOOSTED_RING_SURFACE_SCALE = 1.6f;
	// （まわりの光 2.0 倍に張りつめの光が重なると、輪が白っぽく飛んだので 1.5 倍まで）
	static constexpr float BOOSTED_RING_HALO_SCALE = 1.5f;
	static constexpr int   BOOSTED_RING_TRAIL_EXTRA = 4;
	// 強くなったリングが当たったときの、火花の数と光の大きさの倍率
	static constexpr float BOOSTED_HIT_SCALE = 1.7f;

	// --- 2 体の位置関係で効くスキルの見た目 ---
	// はさみ雷の「たまりきった」輪の明るさ（LIGHTNING_COLOR に掛ける）。赤い予告より目立たない所まで落とす（0.45 では予告の外枠と同じ強さだった）
	static constexpr float PINCER_MARK_BRIGHTNESS = 0.22f;
	// たまりきったとみなす値（GetPincerCharge が 1 で「真ん中に敵が来たら落ちる」。小数の誤差で 1 にわずかに届かない場合も含める）
	static constexpr float PINCER_FULL_CHARGE = 0.999f;
	// 張りつめがいちばん効いたときに、光の糸を太くする割合・明るくする割合・リングのまわりの光を明るくする割合
	// （明るさ 1.6 倍では、糸の芯が白く飛んだ。白は「当たった瞬間の芯」だけなので、金に見える所までにする）
	static constexpr float TENSION_BEAM_WIDEN = 0.8f;
	static constexpr float TENSION_BEAM_BRIGHTEN = 0.6f;
	static constexpr float TENSION_HALO_BRIGHTEN = 0.5f;
	// 結びの糸：猫の色の帯の幅（m）と明るさ（猫の足元の輪の色に掛ける）
	static constexpr float THREAD_BAND_WIDTH = 0.7f;
	static constexpr float THREAD_BAND_BRIGHTNESS = 0.32f;
	// 結びの糸に沿って流れる粒（1 回に出す確率・速さ m/秒・寿命 秒・大きさ m）
	static constexpr float THREAD_MOTE_CHANCE = 0.9f;
	static constexpr float THREAD_MOTE_SPEED = 3.5f;
	static constexpr float THREAD_MOTE_LIFE_SEC = 0.55f;
	static constexpr float THREAD_MOTE_SIZE = 0.09f;

	// --- 弾を撃つ敵の構え（赤～橙 = 敵の攻撃の色） ---
	// 線の長さ（m）：弾が約 1 秒で飛ぶ距離（Game::ENEMY_BULLET_SPEED × 1 秒）。板の幅（m。線と「く」の字が入る幅）
	static constexpr float AIM_LINE_LENGTH = Game::ENEMY_BULLET_SPEED * 1.0f;
	static constexpr float AIM_LINE_WIDTH = 0.6f;
	// 線の明るさ（構えの始め → 撃つ直前）。予告円の外枠より下にする（線は細いので、これでも読める）
	static constexpr float AIM_LINE_BRIGHTNESS_MIN = 0.22f;
	static constexpr float AIM_LINE_BRIGHTNESS_MAX = 0.55f;
	// 線を置く高さ（m）。予告円（GROUND_DECAL_HEIGHT）と猫の足元の輪（MARKER_HEIGHT）の間
	static constexpr float AIM_LINE_HEIGHT = 0.05f;
	// 頭の結晶（発射口）を構えの間に光らせる強さ（ENEMY_CRYSTAL_GLOW に掛ける。撃つ直前がいちばん明るい）
	static constexpr float AIM_CRYSTAL_GLOW = 0.6f;

	// --- はさまれて撃てない（金 = 2 体の線が効いているしるし） ---
	// 板の半径（敵の半径の何倍か）と、締まりきった輪の半径（板の半分を 1 とした割合。敵の体のすぐ外）
	static constexpr float BIND_PLATE_RATIO = 2.4f;
	static constexpr float BIND_TIGHT_RADIUS = 0.62f;
	// 締まるのにかける秒数・ほどけて消えるのにかける秒数
	static constexpr float BIND_TIGHTEN_SEC = 0.2f;
	static constexpr float BIND_UNRAVEL_SEC = 0.3f;
	// 輪の明るさ（RING_COLOR に掛ける）：締まった瞬間 → ふだん（ゆっくり脈打つ幅と速さ）
	static constexpr float BIND_FLASH_BRIGHTNESS = 0.55f;
	static constexpr float BIND_BRIGHTNESS = 0.26f;
	static constexpr float BIND_PULSE_DEPTH = 0.25f;
	static constexpr float BIND_PULSE_SPEED = 4.0f;
	// 2 体を結ぶ線の、その敵に近い所の金の明るみ（大きさ m・明るさ）。やりすぎない
	static constexpr float BIND_THREAD_GLOW_SIZE = 1.3f;
	static constexpr float BIND_THREAD_GLOW_BRIGHTNESS = 0.10f;
	// 前のフレームの輪と同じ敵とみなす距離（m。弾を撃つ敵の 1 フレームの移動より十分大きく、敵どうしの間より小さく）
	static constexpr float BIND_TRACK_DISTANCE = 0.6f;

	// --- タイミング打ちの「使えるか」の金の弧（猫の足元の輪の外） ---
	// 弧の半径（m。足元の輪 約 0.62 m の少し外）。シェーダーの ARC_RADIUS（板の半分の 0.9）に合わせて板の大きさを決める
	static constexpr float TIMING_ARC_RADIUS = 0.80f;
	static constexpr float TIMING_ARC_PLATE_RATIO = 0.9f;
	// 明るさ（RING_COLOR に掛ける）：強くなっている間（強くなる片道は 1 回だけ）・待ちの間・満ちた瞬間の光（明るさと秒数）。
	// 使える間は弧を出さない（1 周の弧と満ちる途中の弧が、この大きさでは見分けられなかった）
	static constexpr float TIMING_ARC_BOOSTED_BRIGHTNESS = 0.30f;
	// （待ちの間の弧は 0.10 では、寄ったチュートリアルのカメラでも、満ちていく途中がほとんど見えなかった）
	static constexpr float TIMING_ARC_COOLDOWN_BRIGHTNESS = 0.16f;
	// 9 回目：タイミング打ちが「敵を倒してためる切り札」になったので、たまりきった瞬間をはっきりさせる
	// （明るさ 0.35 → 0.6、秒数 0.25 → 0.4、消えながら 1.35 倍まで外へ広がる）
	static constexpr float TIMING_ARC_FLASH_BRIGHTNESS = 0.6f;
	static constexpr float TIMING_ARC_FLASH_SEC = 0.4f;
	static constexpr float TIMING_ARC_FLASH_GROW = 0.35f;
	static constexpr int TIMING_READY_SPARK_COUNT = 10;
	// リングが当たった向きへ扇に飛ばす金の火花：数・扇の半分の角度（ラジアン）・速さ（m/秒）
	static constexpr int RING_HIT_DIRECTED_COUNT = 8;
	static constexpr float RING_HIT_DIRECTED_SPREAD = 0.45f;
	static constexpr float RING_HIT_DIRECTED_SPEED = 13.0f;
	// レベルが上がった瞬間の、2 体の足元からの金の光の柱（粒の数・噴き上がる速さ m/秒・明るさ）
	static constexpr int LEVEL_UP_PILLAR_COUNT = 40;
	static constexpr float LEVEL_UP_PILLAR_SPEED = 11.0f;
	static constexpr float LEVEL_UP_PILLAR_BRIGHTNESS = 0.9f;
	// たまっている最中か（使えない・強くなっている片道も無い・合体していない・まだたまりきっていない）
	static bool IsTimingRecharging(const Game& game);

	// --- 結びの糸で切った瞬間 ---
	// 切り傷の板の長さ・幅（m）・出している秒数・明るさ（RING_COLOR に掛ける）
	static constexpr float SLASH_LENGTH = 1.8f;
	static constexpr float SLASH_WIDTH = 0.32f;
	static constexpr float SLASH_LIFE_SEC = 0.15f;
	static constexpr float SLASH_BRIGHTNESS = 0.32f;
	// 金の火花の数
	static constexpr int SLASH_SPARK_COUNT = 8;

	// --- 猫が攻撃を食らったときの動き ---
	// 跳ね上がって、のけぞりながら1回転するのにかける秒数
	static constexpr float HURT_MOTION_SEC = 0.5f;
	static constexpr float HURT_HOP_HEIGHT = 0.6f;
	static constexpr float HURT_LEAN_RAD = 0.9f;

	// 食らった後、次を食らわない間は点滅させる。その1回ぶんの長さ
	static constexpr float HURT_BLINK_SEC = 0.12f;

	// 食らった瞬間に体を白く光らせる秒数と強さ（Mesh.hlsl の HURT_FLASH_GAIN に掛かる）。一瞬だけにして、体の色を塗り替えない
	static constexpr float HURT_CORE_SEC = 0.06f;
	static constexpr float HURT_CORE_FLASH = 0.12f;
	// 食らった直後に、輪郭の光（その猫の色）を何倍まで強くするか。点滅中は、点いているコマだけさらに足す
	static constexpr float HURT_RIM_BOOST = 2.0f;
	static constexpr float HURT_BLINK_RIM_BOOST = 1.2f;

	// 敵が出てくる印：出している秒数と、立ち昇る粒の色の鮮やかさ（敵の体の色を、この割合だけ残して灰色に寄せる）
	// 輪が縮みきるのと、敵が跳ねて着地するのを合わせる（0.7 → 0.5 秒。敵の出てくる動きは Enemy の 0.45 秒）
	static constexpr float SPAWN_MARK_LIFE_SEC = 0.5f;
	// 輪の最初の半径（敵の半径の何倍か。2.6 → 3.4。小さいと気づかなかった）
	static constexpr float SPAWN_MARK_RADIUS_RATIO = 3.4f;
	// 出てくる敵の動き：出てくる動き（0～1）のうち、この割合までで地面から（全体が同じ割合で）ふくらみ、残りで小さく跳ねて着地する
	static constexpr float SPAWN_RISE_FRACTION = 0.55f;
	// 跳ねる高さ（m）・着地でつぶれる割合（ネズミは縦に伸ばさない。伸ばすと耳が長くなってウサギに見えた）
	static constexpr float SPAWN_HOP_HEIGHT = 0.35f;
	static constexpr float SPAWN_LAND_SQUASH = 0.18f;
	static constexpr float SPAWN_MOTE_SATURATION = 0.35f;

	// 敵の弾：赤い殻の玉の半径（m）・その手前に出す黄橙の芯の半径（m）・下に敷く暗い縁取りの円盤の半径（m）。
	// 当たり判定の半径は Game::BULLET_RADIUS = 0.22 m。殻はその約 1.3 倍（前の 0.19 m の約 1.5 倍）にして、判定より大きくなりすぎないようにする
	static constexpr float ENEMY_BULLET_SHELL_SIZE = 0.29f;
	static constexpr float ENEMY_BULLET_HOT_SIZE = 0.15f;
	static constexpr float ENEMY_BULLET_RIM_SIZE = 0.40f;
	// 殻の光の強さ（ENEMY_BULLET_COLOR に掛ける）と、床を照らす点光源の強さ
	static constexpr float ENEMY_BULLET_SHELL_GLOW = 0.5f;
	static constexpr float ENEMY_BULLET_LIGHT_SCALE = 2.0f;
	// 弾の真下の床に落とす光の点の直径（m）
	static constexpr float ENEMY_BULLET_GROUND_SIZE = 1.0f;
	// 自分の弾の芯の玉の半径（m）と光の強さ
	static constexpr float PLAYER_BULLET_CORE_SIZE = 0.13f;
	static constexpr float PLAYER_BULLET_CORE_GLOW = 1.1f;

	// 出来事の場所と敵の位置が、この距離（m）より近ければ、同じ敵とみなす（出来事は敵の足元の位置そのものを持っているので、ほぼ 0）
	static constexpr float SAME_PLACE_DISTANCE = 0.01f;
	// 撃破：はじける直前の、この秒数で体を縮めて消す（はじけた後に、つぶれた体が残らないように）
	// （0.03 → 0.05。前半でふくらみ、後半で縮む）
	static constexpr float KILL_POP_SEC = 0.05f;
	// はじける前にふくらむ大きさ（元の何倍か）と、ふくらむのに使う割合（KILL_POP_SEC のうち）
	static constexpr float KILL_SWELL_SCALE = 1.25f;
	static constexpr float KILL_SWELL_FRACTION = 0.6f;
	// つぶしを覚えておく秒数（本当の時間）。死ぬ動き（ゲームの時間で 0.6 秒）より十分長く
	static constexpr float KILL_SQUASH_MEMORY_SEC = 1.0f;

	// 弾の撃ち手を引き継ぐ：1 フレームで進める距離（弾の速さ × 経過時間）に掛ける余裕と、それに足す最低の距離（m）。
	// フレームが止まって長い時間が経っても、引き継ぎに失敗して色が途中で変わらないように、経過時間に合わせて広げる
	static constexpr float BULLET_TRACK_SLACK = 2.0f;
	static constexpr float BULLET_TRACK_MIN_DISTANCE = 0.5f;
	// 弾が当たった出来事の場所から、この距離（m）以内の前のフレームの弾を、当たった弾とみなす
	static constexpr float BULLET_HIT_MATCH_DISTANCE = 3.0f;
	// 弾の尾を描く向きの外積の長さの 2 乗が、これより小さいとき（弾がほぼカメラへまっすぐ飛ぶとき）は尾を描かない
	static constexpr float MIN_TAIL_CROSS_SQ = 0.0025f;

	// 弾の撃ち手の印。0・1 は猫の番号、FUSED_OWNER は合体した猫
	static constexpr int FUSED_OWNER = 2;

	// 敵の範囲攻撃の予告の明るさ（AOE_COLOR に掛ける。出た瞬間 → 攻撃の瞬間で、この値 → この値 + GAIN）
	// 雑魚の敵の予告だと、シェーダーに伝える印（GlowAoe の animationPhase に入れる）。満ちる帯の先頭の線を弱めて、外枠 1 本を主役にする（ボスの予告は 0 のまま）
	static constexpr float MINOR_AOE_PHASE = 1.0f;
	static constexpr float AOE_WARNING_BRIGHTNESS = 0.35f;
	static constexpr float AOE_WARNING_BRIGHTNESS_GAIN = 0.3f;
	// 範囲攻撃の火の粉（予告のふち・爆発）の明るさ（AOE_COLOR に掛ける。前は 0.9～1.3 倍で、白っぽいサーモン色に飛んだ）
	static constexpr float AOE_SPARK_BRIGHTNESS = 0.6f;
	// 範囲攻撃が爆発した瞬間の粒（数・大きさ m・明るさ）。小さい粒が多いと、生まれた直後の白い熱い色で、白い四角のちらばりに見えた
	static constexpr int AOE_BURST_SPARK_COUNT = 20;
	static constexpr int AOE_RISING_SPARK_COUNT = 24;
	static constexpr float AOE_BURST_SPARK_SIZE = 0.22f;
	static constexpr float AOE_BURST_SPARK_BRIGHTNESS = 0.4f;
	// 下から上がる火の粉の、ふだんの大きさ（m）
	static constexpr float RISING_SPARK_SIZE = 0.16f;
	// 合体の色（明るさ約 9）を、猫の光の色（明るさ約 5）とそろえる割合
	static constexpr float FUSION_LIGHT_RATIO = 0.5f;
	// 自分の弾の光（猫の光の色に掛ける）と、弾が当たった火花の明るさ
	static constexpr float PLAYER_BULLET_LIGHT_SCALE = 1.5f;
	static constexpr float BULLET_HIT_LIGHT_SCALE = 1.3f;


	// 猫の輪郭の光の強さ（猫の色に掛ける）。強すぎると体ぜんたいが光って見え、弱いと黒猫が暗い床に溶ける
	static constexpr float CAT_RIM_STRENGTH = 1.6f;

	// 敵に当てたとき、体がぷるんと横に広がる割合
	static constexpr float HIT_WOBBLE = 0.18f;

	// --- 見た目 ---
	static constexpr float CAT_HOVER_HEIGHT = 0.90f;

	// モデルは全長 約 0.76m。主役として画面の中で読める大きさにするため、当たり判定の円（直径 1m）より大きく描く。
	// 当たり判定は変えていない（足元の輪が判定の大きさを示す）
	static constexpr float CAT_SCALE = 1.6f;

	// ゲームオーバーの見せ方：2 体を見た目だけ離しておく最小の間（m。猫の描く大きさ 約 1.2 m より少し広く）・沈める高さ（m）・
	// 前へうなだれる角度（ラジアン。約 20 度）・ふわふわ揺れる大きさの割合
	static constexpr float GAME_OVER_MIN_SEPARATION = 1.8f;
	static constexpr float GAME_OVER_SINK_HEIGHT = 0.4f;
	static constexpr float GAME_OVER_LEAN_RAD = 0.35f;
	static constexpr float GAME_OVER_BOB_RATIO = 0.3f;

	// タイトル画面の猫の大きさ（タイトルのカメラとメニューの配置は、この大きさに合わせて決めてある）
	static constexpr float TITLE_CAT_SCALE = 1.35f;

	// カメラの報告で、猫の高さを測る線の、体の原点から下・上への長さ（モデルの大きさ。CAT_SCALE を掛けて使う）
	static constexpr float CAT_REPORT_BELOW = 0.25f;
	static constexpr float CAT_REPORT_ABOVE = 0.45f;

	// 敵のモデル（足元の半径 1）を、当たり判定の半径の何倍で見せるか。少し大きめにすると、触れたときに納得しやすい
	static constexpr float ENEMY_WIDTH_RATIO = 1.18f;

	// 顔の光の点・虹彩を、少しだけ自分で光らせる強さ（夜の暗さでも目が見えるように）
	static constexpr float ENEMY_FACE_GLOW = 0.25f;

	// --- ネズミの敵（13 回目） ---
	// 毛並みの描き方の印（材質の textureScale）。Mesh.hlsl の BOSS_FUR_STYLE_THRESHOLD（1.5）以上なら、ボスと同じ毛（ShadeBossFur）で描く
	static constexpr float ENEMY_FUR_STYLE = 2.0f;
	// 毛と顔のざらつき（毛はボスと同じ。顔は少しつやを付けて、黒い目に光が入るように）
	static constexpr float MOUSE_FUR_ROUGHNESS = 0.72f;
	static constexpr float MOUSE_FACE_ROUGHNESS = 0.25f;
	// 光る所（よろいのトゲ・杖の先の玉）のざらつき（少しつや）
	static constexpr float MOUSE_GLOW_PART_ROUGHNESS = 0.25f;
	// 持ち物の補助の光（自分の色 × この値で光らせる）。Plain の材質には夜の補助の光が無く、鉄が黒猫と同じ黒に見えたため
	static constexpr float MOUSE_PROP_FILL = 0.30f;
	// 走るときの はね：1 回はねる間に進む距離（m）・はねる高さ（体の横幅の半径に対する割合）・宙で伸びて着地でつぶれる割合・前のめりの角度（ラジアン。約 8 度）
	static constexpr float MOUSE_HOP_LENGTH = 0.30f;
	static constexpr float MOUSE_HOP_HEIGHT_RATIO = 0.16f;
	static constexpr float MOUSE_HOP_STRETCH = 0.10f;
	static constexpr float MOUSE_RUN_LEAN_RAD = 0.14f;
	// 前のめりの回転の中心（モデルの前の位置。足元の半径 1 の単位。前足の先あたり）
	static constexpr float MOUSE_LEAN_PIVOT = 0.70f;
	// 止まっているときの呼吸：縦にふくらむ割合と、速さ（ラジアン/秒。約 2.2 秒に 1 回）
	static constexpr float MOUSE_BREATH_SCALE = 0.03f;
	static constexpr float MOUSE_BREATH_SPEED = 2.9f;
	// 走っている割合をならす時間（秒）。押し合いで一瞬動いただけでは、はねないように
	static constexpr float MOUSE_RUN_SMOOTH_SEC = 0.12f;
	// 1 フレームでこれより大きく動いたら（出てきた・やり直した）、走ったとみなさない（m）
	static constexpr float MOUSE_MAX_STEP = 1.0f;

	// --- ネズミの攻撃の動き（13 回目。見た目だけ。距離・高さは足元の半径 1 のモデルの単位、角度はラジアン） ---
	// ちびネズミの体当たり。ため（予告の間）：後ろへ引いて、前足を中心に前へ傾けて低く構える（おしりが上がり、頭が下がる）。後半ほど小刻みにふるえる
	static constexpr float BASIC_CROUCH_BACK = 0.34f;
	static constexpr float BASIC_CROUCH_PITCH_RAD = 0.38f;
	static constexpr float BASIC_CROUCH_SQUASH = 0.14f;
	static constexpr float BASIC_SHIVER_RAD = 0.07f;
	static constexpr float BASIC_SHIVER_SPEED = 55.0f;	// ふるえの速さ（ラジアン/秒。約 9 回/秒）
	// 攻撃：予告の最後の この秒数で、頭から飛び出す（予告円の半径 × BASIC_LUNGE_REACH まで。前後に伸びて、縦に縮む）。爆発の瞬間に届く
	static constexpr float BASIC_LUNGE_SEC = 0.07f;
	static constexpr float BASIC_LUNGE_REACH = 0.55f;
	static constexpr float BASIC_LUNGE_PITCH_RAD = 0.22f;
	static constexpr float BASIC_LUNGE_STRETCH = 0.28f;
	// 余韻：ぶつかって縦につぶれ（BASIC_IMPACT_SEC で戻る）、BASIC_BOUNCE_SEC で後ろへはね返り（少し浮く）、小さく 1 回はねて、頭をぷるっと振る
	static constexpr float BASIC_IMPACT_SEC = 0.12f;
	static constexpr float BASIC_IMPACT_SQUASH = 0.30f;
	static constexpr float BASIC_BOUNCE_START_SEC = 0.04f;
	static constexpr float BASIC_BOUNCE_SEC = 0.15f;
	static constexpr float BASIC_BOUNCE_HEIGHT = 0.30f;
	static constexpr float BASIC_SMALL_HOP_SEC = 0.16f;
	static constexpr float BASIC_SMALL_HOP_HEIGHT = 0.10f;
	static constexpr float BASIC_SHAKE_SEC = 0.26f;
	static constexpr float BASIC_SHAKE_RAD = 0.30f;
	static constexpr float BASIC_SHAKE_TURNS = 2.0f;	// 頭を振る回数（左右 1 往復で 1）
	// よろいネズミののしかかり。ため：後ろ足を中心に体を起こす（予告の TANK_REAR_FRACTION までに TANK_REAR_RAD まで。重そうにゆっくり）、
	// 起こしきった所で止まって、ぐらっと後ろへ揺れる。攻撃：予告の最後の TANK_SLAM_SEC で前へ倒れ込み（少し行きすぎる）、爆発の瞬間に着く
	static constexpr float TANK_REAR_FRACTION = 0.6f;
	static constexpr float TANK_REAR_RAD = 0.96f;		// 約 55 度
	static constexpr float TANK_TOP_SWAY_RAD = 0.10f;	// 起こしきった所で、後ろへ揺れる角度
	static constexpr float TANK_GATHER_SQUASH = 0.08f;	// 起こし始めに、ぐっと沈む割合
	static constexpr float TANK_SLAM_SEC = 0.10f;
	static constexpr float TANK_SLAM_OVERSHOOT_RAD = 0.10f;
	// 余韻：着いた瞬間に横 1 + TANK_IMPACT_WIDEN・縦 1 - TANK_IMPACT_SQUASH につぶれ、TANK_RECOVER_SEC かけて戻る（途中で 1 回だけ小さく浮く）
	static constexpr float TANK_IMPACT_WIDEN = 0.30f;
	static constexpr float TANK_IMPACT_SQUASH = 0.35f;
	static constexpr float TANK_RECOVER_SEC = 0.36f;
	static constexpr float TANK_RECOVER_HOP = 0.12f;
	static constexpr float TANK_OVERSHOOT_RELAX_SEC = 0.15f;
	// まほうつかいネズミの詠唱 → チャージ → 撃つ。詠唱：構えの RANGED_CHANT_LEAD_SEC 前から杖を少し上げ始め（RANGED_LEAD_RAISE まで）、構えの間に掲げきる（RANGED_RAISE_RAD。握る所で回す）。
	// 体は唱えるリズムで上下に揺れる（進むほど速く。全部で RANGED_CHANT_TURNS 回）
	static constexpr float RANGED_CHANT_LEAD_SEC = 0.45f;
	static constexpr float RANGED_LEAD_RAISE = 0.35f;
	static constexpr float RANGED_RAISE_RAD = 0.85f;
	static constexpr float RANGED_BOB_HEIGHT = 0.05f;
	static constexpr float RANGED_BOB_SWAY_RAD = 0.06f;
	static constexpr float RANGED_CHANT_TURNS = 5.0f;
	// チャージ：玉が 1 + RANGED_ORB_CHARGE_SCALE 倍まで大きくなる。玉のまわりの回る輪（半径 m・回る速さ ラジアン/秒・明るさ）と、吸い込まれる粒（1/60 秒ごとの最大の数・出す距離 m・大きさ m）
	static constexpr float RANGED_ORB_CHARGE_SCALE = 0.5f;
	static constexpr float RANGED_CHARGE_RING_RADIUS = 0.17f;
	static constexpr float RANGED_CHARGE_RING_SPIN = 7.0f;
	static constexpr float RANGED_CHARGE_RING_GLOW = 0.9f;
	// 輪を出し始めるチャージの進み具合（輪は透けないので、暗い黒い輪に見えないよう、ある程度ためてから明るく出す）・吸い込まれる粒の明るさ（敵の弾の色に掛ける）
	static constexpr float RANGED_CHARGE_RING_START = 0.15f;
	static constexpr float RANGED_CHARGE_MOTE_GLOW = 0.6f;
	static constexpr int RANGED_CHARGE_MOTE_COUNT = 2;
	static constexpr float RANGED_CHARGE_MOTE_DISTANCE = 0.60f;
	static constexpr float RANGED_CHARGE_MOTE_SIZE = 0.10f;
	// 撃つ：RANGED_SWING_SEC で杖を前へ振り下ろし（掲げた所から RANGED_SWING_DOWN_RAD まで）、体は反動で後ろへのけぞり、玉は一瞬しぼむ。RANGED_RETURN_SEC で戻る
	static constexpr float RANGED_SWING_SEC = 0.08f;
	static constexpr float RANGED_SWING_DOWN_RAD = 0.45f;
	static constexpr float RANGED_RECOIL_RAD = 0.16f;
	static constexpr float RANGED_ORB_SHRINK = 0.4f;
	static constexpr float RANGED_RETURN_SEC = 0.30f;
	// はさまれて撃てない間：杖が下がり、体がしょんぼり前へ傾いて、少し縮む
	static constexpr float RANGED_PRESSED_STAFF_RAD = 0.70f;
	static constexpr float RANGED_PRESSED_LEAN_RAD = 0.22f;
	static constexpr float RANGED_PRESSED_SQUASH = 0.05f;
	// ばくだんネズミ：持ち上げる → よろよろ抱える → 振りかぶる → 投げる → つんのめる → 一息
	// 持ち上げる：着いてから TURRET_PICKUP_SEC（次に振りかぶるまでの間が短ければ、それに合わせて短く）で、木箱の爆弾を頭の上へ。前半で沈み、後半で伸び上がる
	static constexpr float TURRET_PICKUP_SEC = 0.40f;
	static constexpr float TURRET_PICKUP_MIN_SEC = 0.15f;
	static constexpr float TURRET_PICKUP_DIP = 0.12f;
	static constexpr float TURRET_PICKUP_STRETCH = 0.06f;
	static constexpr float TURRET_PICKUP_ARC = 0.45f;	// 持ち上げる爆弾の道の、ふくらみ（モデルの単位）
	// 抱える：重くて左右によろよろ（角度・速さ）・ひざがぷるぷる（縦の伸び縮みの割合・速さ）
	static constexpr float TURRET_HOLD_SWAY_RAD = 0.06f;
	static constexpr float TURRET_HOLD_SWAY_SPEED = 3.4f;
	static constexpr float TURRET_KNEE_SHAKE = 0.015f;
	static constexpr float TURRET_KNEE_SPEED = 45.0f;
	// 振りかぶる：投げる TURRET_WINDUP_SEC 前から、後ろへ反る。投げる TURRET_SWING_SEC 前から、全身で前へ振る
	static constexpr float TURRET_WINDUP_SEC = 0.35f;
	static constexpr float TURRET_SWING_SEC = 0.08f;
	static constexpr float TURRET_WINDUP_BACK_RAD = 0.40f;
	static constexpr float TURRET_THROW_FORWARD_RAD = 0.32f;
	// 投げた直後：足が一瞬浮く（高さ・秒）、勢いあまって前へ倒れかけ（追加の角度）、手をばたばたさせて戻る（TURRET_STUMBLE_SEC）。そのあと一息（沈む）
	static constexpr float TURRET_THROW_HOP = 0.14f;
	static constexpr float TURRET_THROW_HOP_SEC = 0.16f;
	static constexpr float TURRET_STUMBLE_SEC = 0.30f;
	static constexpr float TURRET_STUMBLE_RAD = 0.18f;
	static constexpr float TURRET_FLAIL_RAD = 0.10f;
	static constexpr float TURRET_FLAIL_SPEED = 48.0f;
	static constexpr float TURRET_SIGH_SEC = 0.20f;
	static constexpr float TURRET_SIGH_SQUASH = 0.08f;
	// 攻撃が当たった瞬間の砂ぼこり（床になじむ淡い灰茶。白・遊びの色にしない）：粒の数（ちび・よろい）・広がる速さ（m/秒）・寿命（秒）・大きさ（m）
	static constexpr int BASIC_DUST_COUNT = 6;
	static constexpr int TANK_DUST_COUNT = 16;
	static constexpr float ATTACK_DUST_SPEED = 2.4f;
	static constexpr float ATTACK_DUST_LIFE_SEC = 0.45f;
	static constexpr float ATTACK_DUST_SIZE = 0.20f;
	// まほうつかい：はさまれて撃てない割合を、なめらかにする時間（秒）
	static constexpr float RANGED_PRESSED_SMOOTH_SEC = 0.12f;

	// 弾を撃つ敵（まほうつかいネズミ。灰の毛）だけ、輪郭の光（月明かりの青白）を強める倍率。夜の床に溶けないように
	static constexpr float RANGED_RIM_BOOST = 2.0f;

	// 光る所（トゲ・杖の玉）が光る強さ（その敵の色に掛ける）
	static constexpr float ENEMY_CRYSTAL_GLOW = 4.0f;
	// 予告の間だけ光る所（よろいネズミのトゲ）の、予告が出た瞬間の光の割合（そこから攻撃の瞬間の 1 まで強くなる）
	static constexpr float CAST_GLOW_MIN = 0.35f;

	// 敵がダメージを受けた瞬間に白く光る強さ
	static constexpr float HURT_FLASH_STRENGTH = 0.18f;
	static constexpr float RING_HEIGHT = 0.80f;

	// リングの輪の軸を、進む向きからカメラのほうへ倒す角度（約 40 度）と、その揺れ（約 ±5 度）・揺れの速さ（ラジアン/秒）
	static constexpr float RING_TILT_RAD = 0.70f;
	static constexpr float RING_WOBBLE_RAD = 0.09f;
	static constexpr float RING_WOBBLE_SPEED = 3.0f;
	// カメラ側の向きが決まらない（カメラが進む向きの延長にいる）とみなす、長さの 2 乗
	static constexpr float MIN_RING_CAMERA_SIDE_SQ = 0.0001f;
	// リングのまわりのぼんやりした光と、地面を照らす光の明るさ（RING_COLOR に掛ける。前は 0.30・1.5 で、輪が白く飛んで見えた）
	static constexpr float RING_HALO_BRIGHTNESS = 0.16f;
	static constexpr float RING_LIGHT_BRIGHTNESS = 1.1f;
	// リングが当たった瞬間の、火花・すじ・床を照らす光の明るさ（RING_COLOR に掛ける）
	// 火花は 0.45 では、小さい粒が白く飽和した点に見えた（0.45 → 0.30）
	static constexpr float RING_HIT_SPARK_BRIGHTNESS = 0.30f;
	// リングが当たった瞬間の、まっすぐ飛ぶ火花と、放物線で落ちる火花の数（前は 20 と 8）
	static constexpr int RING_HIT_SPARK_COUNT = 10;
	static constexpr int RING_HIT_ARC_COUNT = 5;
	static constexpr float RING_HIT_STREAK_BRIGHTNESS = 0.32f;
	static constexpr float RING_HIT_FLASH_BRIGHTNESS = 0.5f;
	// リングが当たった瞬間の火花を出す高さ（m。リングの輪の高さあたり）
	static constexpr float RING_HIT_SPARK_HEIGHT = 0.7f;
	// まっすぐ飛ぶ火花の速さ（m/秒）・寿命（秒）・大きさ（m）。速いうちに消えて、尾を引いた金の火花に見えるように
	static constexpr float RING_HIT_SPARK_SPEED = 11.0f;
	static constexpr float RING_HIT_SPARK_LIFE_SEC = 0.2f;
	static constexpr float RING_HIT_SPARK_SIZE = 0.18f;
	// 放物線で落ちる火花の速さ（m/秒）・寿命（秒）・大きさ（m）
	static constexpr float RING_HIT_ARC_SPEED = 6.0f;
	static constexpr float RING_HIT_ARC_LIFE_SEC = 0.3f;
	static constexpr float RING_HIT_ARC_SIZE = 0.16f;
	// 地面の短いすじの半径（m）と寿命（秒）
	static constexpr float RING_HIT_STREAK_RADIUS = 1.7f;
	static constexpr float RING_HIT_STREAK_LIFE_SEC = 0.18f;
	// 床を照らす一瞬の光の高さ（m）・届く半径（m）・寿命（秒）
	static constexpr float RING_HIT_FLASH_HEIGHT = 0.8f;
	static constexpr float RING_HIT_FLASH_RADIUS = 3.0f;
	static constexpr float RING_HIT_FLASH_LIFE_SEC = 0.12f;
	static constexpr float BULLET_HEIGHT = 0.75f;
	static constexpr float GROUND_DECAL_HEIGHT = 0.04f;

	// --- 足元の目印 ---
	// 猫は浮いていて、影は太陽の向きへずれて落ちる。真下の地面に輪を出して「当たり判定のある場所」を示す。
	// 板の大きさ（m）。輪はこの 0.56 倍の半径（＝当たり判定の円より少し大きい）で描かれ、残りは三角を出す余白
	static constexpr float MARKER_SIZE = 2.2f;
	// 足元の輪の半径の、板の半分に対する割合（GlowShapes.hlsli の GLOW_MARKER の ringRadius と同じ値）
	static constexpr float MARKER_RING_RATIO = 0.56f;

	// 予告円と重なったときにちらつかないよう、予告円よりほんの少し上に置く
	static constexpr float MARKER_HEIGHT = 0.06f;
	// （0.55 だと、輪の真ん中が白っぽく飛んで、黒猫の紫が桃色がかった藤色に見えた）
	static constexpr float MARKER_BRIGHTNESS = 0.45f;
	// --- 爆発・雷 ---
	// この距離（m）より近くに、自分より新しい同じ部品が MAX_CROWDED_BLAST_COUNT 個あれば、古いほうは描かない
	static constexpr float BLAST_CROWD_DISTANCE = 3.0f;
	static constexpr int MAX_CROWDED_BLAST_COUNT = 2;
	static constexpr float BLAST_HEIGHT = 0.07f;

	// 雷の柱が光っている秒数と高さ（m）。10 回目：画面の上まで届く白い柱が、どの倒し方より目立っていたので、
	// 時間を 6 割（0.28 → 0.17 秒）、高さを猫の背（約 1.2 m）の 4〜5 倍（11 → 5.5 m）に抑えた。白さ・太さ・粒は変えない
	static constexpr float BOLT_LIFE_SEC = 0.17f;
	// 雷が白く光る秒数（落ちた瞬間の 1～2 コマ。60fps で 1 コマ 0.017 秒）
	static constexpr float BOLT_WHITE_SEC = 0.035f;
	static constexpr float BOLT_HEIGHT = 5.5f;
	static constexpr float BOLT_WIDTH = 2.6f;

	// --- 形の部品 ---
	// 部品の番号を、光の板の animationPhase に「番号 × この値 + 模様のずらし」として入れる（GlowShapes.hlsli の BLAST_STYLE_STRIDE と同じ値）
	static constexpr float BLAST_STYLE_STRIDE = 1000.0f;
	static constexpr float BLAST_SEED_RANGE = 100.0f;

	// ① 白い芯：出している秒数（0.04～0.06 秒。1 フレームだけだと見えない、長いと白い円盤に戻る）
	static constexpr float CORE_LIFE_SEC = 0.05f;
	static constexpr size_t MAX_CORE_COUNT = 16;

	// ④ 破片のメッシュ：同時に出しておく数の上限（描く数が増えすぎないように）・重力（m/秒²。粒より強くして、重い物に見せる）・
	// 地面ではねたときに残る縦の速さと横の速さの割合
	static constexpr size_t MAX_DEBRIS_COUNT = 40;
	static constexpr float DEBRIS_GRAVITY = 22.0f;
	static constexpr float DEBRIS_BOUNCE = 0.32f;
	static constexpr float DEBRIS_FRICTION = 0.55f;
	// 寿命のこの割合を過ぎたら、小さくして消す
	static constexpr float DEBRIS_SHRINK_FRACTION = 0.7f;
	static constexpr float STONE_DEBRIS_SIZE = 0.30f;
	// 破片が回る速さの上限（ラジアン/秒。約 2 回転/秒。速いほど「強くはじかれた」に見える）と、寿命（秒）
	static constexpr float DEBRIS_MAX_SPIN = 14.0f;
	// ゼリーのかたまりは短く（0.55～0.8 → 0.25～0.35 秒）。長く残ると「スライムが増えた」「茶色い豆の弾」に見えた
	static constexpr float JELLY_DEBRIS_MIN_LIFE_SEC = 0.25f;
	static constexpr float JELLY_DEBRIS_MAX_LIFE_SEC = 0.35f;
	// ゼリーは寿命の 4 割を過ぎたら縮め始める（石は DEBRIS_SHRINK_FRACTION のまま）。最後は縮んで消える
	static constexpr float JELLY_DEBRIS_SHRINK_FRACTION = 0.4f;
	// ゼリーのかたまりの形（size に掛ける 横・縦・奥）。丸い玉（弾に見える）ではなく、平たくちぎれた形にする
	static constexpr float JELLY_DEBRIS_STRETCH_X = 1.35f;
	static constexpr float JELLY_DEBRIS_STRETCH_Y = 0.42f;
	static constexpr float JELLY_DEBRIS_STRETCH_Z = 0.85f;
	// ゼリーのかたまりの色：体の色を灰色へ寄せる割合（1 = そのまま）と、暗くする倍率。敵そのもの・敵の弾とまぎれないように
	static constexpr float JELLY_DEBRIS_SATURATION = 0.6f;
	static constexpr float JELLY_DEBRIS_SHADE = 0.6f;
	// つやを消す（0.15 だと、照り返しでつやつやの豆・玉に見えた）
	static constexpr float JELLY_DEBRIS_ROUGHNESS = 0.6f;
	static constexpr float STONE_DEBRIS_MIN_LIFE_SEC = 0.9f;
	static constexpr float STONE_DEBRIS_MAX_LIFE_SEC = 1.4f;
	// （0.19 → 0.11。大きいと、ひとつひとつが弾や小さい敵に見えた）
	static constexpr float JELLY_DEBRIS_SIZE = 0.11f;
	// ゼリーのかたまりを自分で光らせる強さ（夜でも敵の色が読めるように。石の色は GameView.cpp の STONE_DEBRIS_COLOR）
	// （1.4 だと、焦げ茶の敵のかたまりが「くすんだサーモン色の玉」に見え、敵の弾とまぎれた）
	// （0.6 → 0.25。光るかたまりは、それ自体が弾に見えた）
	static constexpr float JELLY_DEBRIS_GLOW = 0.25f;

	// 撃破：最後の 1 発のあと、敵をつぶす割合（死ぬ動きの 0～1 のうち、この所まで）と、つぶれたあと消えきるまで
	// （死ぬ動きは 0.6 秒なので、0.083 で 0.05 秒、0.2 で 0.12 秒）
	static constexpr float KILL_SQUASH_END = 0.083f;
	static constexpr float KILL_POP_END = 0.2f;
	static constexpr float KILL_SQUASH_HEIGHT = 0.6f;
	static constexpr float KILL_SQUASH_WIDTH = 1.4f;
	// --- 9 回目の撃破の「ため → はじけ」（本当の時間で進む） ---
	// 止まっている間：体ぜんたいを白く光らせ（KILL_WHITE_FLASH）、少しふくらませ（KILL_CHARGE_SWELL）、横に細かく震わせる。
	// 止まりが明けた瞬間（KillSquash::burstSec）から KILL_COLLAPSE_SEC で一気に縮めて消し、同じ瞬間に破片・輪がはじける
	// （10 回目：小さい敵の白い 1 拍が、ふつうの速さで見えなかったので、ふくらみ 0.20 → 0.30、明けた後も白を 0.05 秒残す。止まりの長さは変えない）
	static constexpr float KILL_CHARGE_SWELL = 0.30f;
	static constexpr float KILL_WHITE_HOLD_SEC = 0.05f;
	static constexpr float KILL_TREMBLE_RATIO = 0.07f;		// 震えの幅（体の半径に対する割合）
	static constexpr float KILL_TREMBLE_SPEED = 190.0f;		// 震えの速さ（ラジアン/秒。約 30 回/秒）
	static constexpr float KILL_COLLAPSE_SEC = 0.03f;
	// 体を白く光らせる強さ。Mesh.hlsl の KILL_FLASH_BASE（2）を足した値を effectParam に入れると、体の色を残さず白く光る
	static constexpr float KILL_FLASH_PARAM_BASE = 2.0f;
	static constexpr float KILL_WHITE_FLASH = 1.0f;
	// 「大」の段（よろい・置き物・串刺し）の、はじける破片・粒・輪の倍率
	static constexpr float BIG_KILL_BURST_SCALE = 1.5f;
	// かたまりの数と速さ（14 個・7.0 m/秒 → 8 個・5.0 m/秒。遠くへ散らばると、敵が増えたように見えた）
	static constexpr int KILL_DEBRIS_COUNT = 8;
	static constexpr float KILL_DEBRIS_SPEED = 5.0f;
	static constexpr float KILL_RING_RADIUS_RATIO = 2.4f;
	static constexpr float KILL_RING_LIFE_SEC = 0.22f;
	static constexpr float KILL_STREAK_LIFE_SEC = 0.16f;
	static constexpr float KILL_STAIN_RADIUS_RATIO = 1.7f;
	// しみは短く（1.3 → 0.6 秒）・うすく（KILL_STAIN_BRIGHTNESS）。長く濃いと、敵が出てくる予告に見えた
	static constexpr float KILL_STAIN_LIFE_SEC = 0.6f;
	// 倒したときの光の色の鮮やかさ（1 = 体の色のまま、0 = 灰色）と、部品ごとの明るさ（いちばん強い成分の値）。
	// 白（芯）・橙（敵の攻撃）・金（得点）に見えないよう、明るさは芯より十分下にする
	static constexpr float KILL_GLOW_SATURATION = 0.7f;
	static constexpr float KILL_GLOW_MIN_PEAK = 0.05f;
	// しぶき・火花・輪・すじ・床の光は KILL_LIGHT_COLOR（月明かりの青灰）に掛ける明るさ。2.0 未満にして白く飛ばさない
	// （前は体の色で 3.5・3.0・2.4・2.0・4.0。しみだけは体の色のまま）
	static constexpr float KILL_SPLASH_BRIGHTNESS = 1.8f;
	static constexpr float KILL_SPARK_BRIGHTNESS = 1.6f;
	static constexpr float KILL_RING_BRIGHTNESS = 1.2f;
	static constexpr float KILL_STREAK_BRIGHTNESS = 1.0f;
	static constexpr float KILL_STAIN_BRIGHTNESS = 0.45f;
	static constexpr float KILL_FLASH_BRIGHTNESS = 1.8f;

	// 衝撃波の輪：半径いっぱいまで広がる秒数（輪の進み方は 3 乗で止まるので、寿命はその約 1.3 倍）と、2 本めが遅れる秒数
	static constexpr float SHOCKWAVE_RING_LIFE_SEC = 0.32f;
	static constexpr float SHOCKWAVE_ECHO_DELAY_SEC = 0.06f;

	// 着地・着弾の土煙と石：2 本めの土煙が遅れる秒数・土煙の半径の上限（舞台ぜんたいの攻撃でも、画面を土煙で埋めない）
	static constexpr float LANDING_ECHO_DELAY_SEC = 0.08f;
	static constexpr float MAX_DUST_RADIUS = 9.0f;
	static constexpr int LANDING_DEBRIS_COUNT = 20;
	static constexpr int STRIKE_DEBRIS_COUNT = 10;

	// 弾の尾：長さ（m）・幅（m）
	static constexpr float BULLET_TAIL_LENGTH = 1.3f;
	static constexpr float BULLET_TAIL_WIDTH = 0.34f;

	// --- 出しっぱなしの粒 ---
	// 1/60 秒を1回ぶんとして出す。フレームが大きく飛んでも、まとめて出すのは 3 回ぶんまで
	static constexpr float EMIT_STEP_SEC = 1.0f / 60.0f;
	static constexpr int   MAX_EMIT_STEPS = 3;

	// リングの尾：1回に出す数
	static constexpr int   RING_TRAIL_COUNT = 3;

	// 猫の羽のきらめき：1回に出す数の期待値。止まっているときと、全速で動いているときに足す分。
	// 速く動くほど多く出るので、よけた道筋が光の帯になって残る
	static constexpr float SPARKLE_IDLE_RATE = 0.35f;
	static constexpr float SPARKLE_MOVE_RATE = 2.2f;
	static constexpr float SPARKLE_BRIGHTNESS = 1.5f;
	static constexpr int   FUSED_SPARKLE_COUNT = 4;

	// 弾の尾：弾1つが、1回に粒を出す確率
	static constexpr float BULLET_TRAIL_CHANCE = 0.6f;

	// 点光源は全部で 16 個までなので、弾に使う数を絞る
	static constexpr size_t MAX_BULLET_LIGHT_COUNT = 4;

	// 弾のまわりの光の板の大きさ（m）と、床を照らす光の届く半径（m）。
	// （1.1 m・3.2 m だと、白く飛んだ大きな玉に見えた。0.6 倍にした。弾の芯の玉の大きさは変えないので、位置は読める）
	static constexpr float BULLET_GLOW_SIZE = 0.66f;
	static constexpr float BULLET_LIGHT_RADIUS = 1.9f;

	// 合体中に、合体した猫のまわりに足す光の板の明るさ（0.16 だと、白と緑の光の中で猫の形が消えた）
	static constexpr float FUSION_AURA_BRIGHTNESS = 0.08f;
};
