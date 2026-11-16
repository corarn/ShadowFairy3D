#pragma once
#include <vector>
#include <DirectXMath.h>
#include "render/Mesh.h"

// 表面の見た目。Mesh.hlsl の MATERIAL_ の番号と合わせること
enum class MaterialKind
{
	Plain = 0,		// 色・ざらつき・金属っぽさを、そのまま全体に使う
	StoneFloor = 1,	// 焼き込んだ石畳の模様を、上から貼る
	StoneWall = 2,	// 焼き込んだ石積みの模様を、3方向から貼る
	Slime = 3,		// ぷるぷる揺れる、つやのある半透明っぽい体
	Fur = 4,		// 細かい毛並みの凹凸を付ける
	Ground = 5,		// 中庭の外の地面（土と草）
	Rock = 6,		// 崖・浮き島の岩（頂点の色に、岩と草の色が入っている）
	Masonry = 7,	// 積んだ石の建物（塔・アーチ・橋・石段・手すり・城）
	Foliage = 8,	// 松・草・花の葉
	Water = 9,		// 谷底の水面（見た目は Water.hlsli が決める）

	// ここから下は「光るもの」。光の計算はせず、色をそのまま画面に足す（AddGlow で使う）
	GlowSoft = 10,	// 真ん中が明るく、ふちへ向かって消える丸い光
	GlowFlame = 11,	// 下から上へ揺らめく炎
	GlowAoe = 12,	// 地面に出す範囲攻撃の予告円。effectParam（0～1）が進むほど内側が埋まる
	GlowWing = 13,	// 妖精の羽
	GlowBeam = 14,	// 2体を結ぶ光の糸
	GlowShell = 15,	// 形の輪郭だけが光る膜（リングのまわりのオーラ）
	GlowMarker = 16,	// 猫の足元の目印（輪と、弾が飛ぶ向きを指す三角）
	GlowBlast = 17,	// 地面の爆発。effectParam（0～1）が進むほど、輪が外へ広がって消える
	GlowBolt = 18,	// 雷。effectParam（1～0）は残りの強さ

	// ボスの予告。effectParam（0～1）が進むほど埋まり、全部埋まったら攻撃が出る。舞台の外にはみ出した所は描かれない
	GlowSector = 19,	// 扇形。animationPhase に、開きの半分の角度（ラジアン）を入れる
	GlowDonut = 20,	// 輪。animationPhase に、内側の穴の半径（板の半分を 1 とした割合）を入れる
	GlowRect = 21,	// 直線（長方形）。板そのものが形になる
	GlowStar = 22,	// 命中の瞬間の、十字にとがった星形の光。effectParam（1～0）は残りの強さ

	// 控室の飾り
	GlowCircle = 23,	// 床の魔法陣（輪・8方向の星・三日月と猫の紋章）
	GlowPaw = 24,	// 床の肉球のあと
	GlowWaterfall = 26,	// 滝。板を縦に立てて使う。effectParam に、滝の高さ（m）を入れる
	GlowMoon = 27,	// 空の月（丸い月と、まわりのにじみ）
	GlowVeil = 28,	// 門をふさぐ光の幕。板を縦に立てて使う（下が濃く、上へ薄れる。細いすじが昇っていく）
	GlowPortal = 25,	// ポータルの中のうず。板はアーチ形（下が四角・上が半円）に切り抜かれる。effectParam（0～1）が大きいほど強く光る
};

struct Material
{
	DirectX::XMFLOAT3 baseColor = DirectX::XMFLOAT3(0.8f, 0.8f, 0.8f);

	// 0 = 鏡のようにつるつる、1 = ざらざら
	float roughness = 0.5f;

	// 0 = 金属でない、1 = 金属
	float metallic = 0.0f;
	MaterialKind kind = MaterialKind::Plain;

	// 自分で光る色（明るさ込み）。1 を大きく超えると、まわりに光がにじむ
	DirectX::XMFLOAT3 emissive = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);

	// 模様を 1m あたり何回繰り返すか
	float textureScale = 1.0f;

	// 揺れや羽ばたきの進み具合をずらす値（同じ形が同じ動きにならないように）
	float animationPhase = 0.0f;

	// 見た目の種類ごとに意味が変わる値（予告円の進み具合、ダメージを受けた瞬間の白さ など）
	float effectParam = 0.0f;

	// 輪郭の光の色（明るさ込み）。面をカメラから見て斜めの所（輪郭に近い所）ほど、この色で光る。(0, 0, 0) なら付けない。
	// 暗い床の上でもキャラクターの形が読めるよう、役ごとの色（黒猫 = 紫、白猫 = 水色）を入れる
	DirectX::XMFLOAT3 rimColor = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
};

struct DrawItem
{
	const Mesh* mesh = nullptr;
	DirectX::XMFLOAT4X4 world{};
	Material material;
	bool castsShadow = true;

	// true のものは光の計算をせず、できあがった絵の上に色を足して描く
	bool isGlow = false;

	// true のものは、毎フレーム位置が動くキャラクター（猫・敵・ボス・リング）。
	// 時間方向のアンチエイリアスで、前のフレームの絵を混ぜすぎてぼやけないよう、写っているピクセルに印を付ける
	bool isDynamic = false;
};

// 光の粒1つ。いつもカメラのほうを向く、丸くぼんやり光る小さな板として描かれる。
// 数が多いので、1つずつではなく、全部を1回でまとめて描く（SceneRenderer が、粒の数だけ四角を並べた頂点を毎フレーム作る）
struct ParticleSprite
{
	DirectX::XMFLOAT3 position{};
	float size = 0.1f;

	// 光の色（明るさ込み）
	DirectX::XMFLOAT3 color{};

	// 尾を引く向きと長さ（m）。全部 0 なら、ただの丸い粒。速く飛ぶ粒に入れると、流れ星のように伸びた火花になる
	DirectX::XMFLOAT3 tail{};
};

struct PointLight
{
	DirectX::XMFLOAT3 position{};

	// この距離で光が届かなくなる
	float radius = 1.0f;
	DirectX::XMFLOAT3 color{};
};

// 1フレームに描くものの一覧。ゲーム側が毎フレーム詰め直し、SceneRenderer がこれを見て描く。
// 「何があるか」と「どう描くか」を分けておくと、ゲームのルールが描画の仕組みを知らなくて済む。
class RenderWorld
{
public:
	void Clear();
	void AddMesh(const Mesh* mesh, const DirectX::XMMATRIX& world, const Material& material, bool castsShadow = true);

	// true にしてから AddMesh / AddGlow した物は「動くもの」として扱う（DrawItem::isDynamic）。Clear のたびに false へ戻る。
	// 光るもの（AddGlow）は、動くものなら「動く光るもの」、そうでなければ「舞台の光るもの」として、TAA の印を付けて描く（SceneRenderer）
	void SetAddingDynamic(bool isDynamic);
	// 光るものを足す。color は明るさ込み。kind は Glow で始まる種類を選ぶ
	void AddGlow(const Mesh* mesh, const DirectX::XMMATRIX& world, const DirectX::XMFLOAT3& color, MaterialKind kind,
		float effectParam = 0.0f, float animationPhase = 0.0f);
	void AddPointLight(const DirectX::XMFLOAT3& position, float radius, const DirectX::XMFLOAT3& color);
	// tail は、粒の後ろへ引く尾（向きと長さ）。丸い粒なら (0, 0, 0)
	void AddParticle(const DirectX::XMFLOAT3& position, float size, const DirectX::XMFLOAT3& color,
		const DirectX::XMFLOAT3& tail = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f));

	// direction は「太陽のある向き」（長さ1でなくてよい）。color は明るさ込み
	void SetSun(const DirectX::XMFLOAT3& direction, const DirectX::XMFLOAT3& color);

	// true にすると夜になる（空が星空になり、SetSun の向きに月が出て、霧が紫になる）。Clear のたびに昼へ戻る
	void SetNight(bool isNight);
	bool IsNight() const;
	void SetTimeSec(float timeSec);

	// 絵作り用の情報。point は、ピントを合わせたい場所。cinematicAmount は「映画らしさ」の度合い
	// （0 = 遊んでいる最中。見やすさが最優先。1 = タイトルやカットシーン。背景を大きくぼかしてよい）。
	// Clear では消えないので、毎フレーム入れ直すこと
	void SetFocus(const DirectX::XMFLOAT3& point, float cinematicAmount);
	DirectX::XMFLOAT3 GetFocusPoint() const;
	float GetCinematicAmount() const;

	// 遊んでいる最中の「広場の外の背景を少しぼかす」処理の強さ（1 = ふつう、0 = ぼかさない）。
	// 舞台ぜんたいを遠くから見るカメラでは、背景そのものが主役なので 0 にする。Clear では消えないので、毎フレーム入れ直すこと
	void SetBackgroundBlurAmount(float amount);
	float GetBackgroundBlurAmount() const;

	const std::vector<DrawItem>& GetDrawItems() const;
	const std::vector<PointLight>& GetPointLights() const;
	const std::vector<ParticleSprite>& GetParticles() const;
	DirectX::XMFLOAT3 GetSunDirection() const;
	DirectX::XMFLOAT3 GetSunColor() const;
	float GetTimeSec() const;

private:
	std::vector<DrawItem> m_drawItems;
	bool m_isAddingDynamic = false;
	std::vector<PointLight> m_pointLights;
	std::vector<ParticleSprite> m_particles;
	DirectX::XMFLOAT3 m_sunDirection = DirectX::XMFLOAT3(0.4f, 0.5f, -0.6f);
	DirectX::XMFLOAT3 m_sunColor = DirectX::XMFLOAT3(4.0f, 3.2f, 2.4f);
	float m_timeSec = 0.0f;
	bool m_isNight = false;
	DirectX::XMFLOAT3 m_focusPoint = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	float m_cinematicAmount = 0.0f;
	float m_backgroundBlurAmount = 1.0f;
};
