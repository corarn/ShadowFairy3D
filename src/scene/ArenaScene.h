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

// ゲームの舞台「月の広場」。夜の、崖の上の、円い石畳の広場。
// 広場のふちは石の手すりで、東西南北に門がある（戦いの間は、光の幕で閉じている）。
// 東西の門の先は石の橋、南北の門の先は石段で、その先に浮き島がある。斜めの4方向には、一段低い庭が張り出していて、
// 大きな水晶・崩れた塔・旗・松・花がある。まわりは深い谷で、滝が落ち、谷の向こうに城が見える。
// 動かないものは全部ここが置く。
class ArenaScene
{
public:
	// modelDirectory は、Blender で作ったモデル（.sfm）の入っているフォルダ
	bool Initialize(ID3D11Device* device, const std::wstring& modelDirectory);

	// ただよう光の粒を進める
	void Update(float deltaSec);

	// 動かないものと、月・ランタン・水晶の光を world に足す。
	// 光の板をカメラへ向けるので、カメラを決めた後に呼ぶこと
	void AddToWorld(RenderWorld& world, const Camera& camera, float timeSec) const;

	// 手すりの内側の面を、ルールが決めている「動ける範囲」の円にぴったり合わせる
	static constexpr float RADIUS = Game::ARENA_RADIUS;

private:
	static constexpr int ISLAND_KIND_COUNT = 3;

	// 置く物1つ。glow が 0 より大きければ、モデルの頂点の色 × glow の強さで、自分で光る（灯り・花びら）
	struct Prop
	{
		const Mesh* mesh;
		DirectX::XMFLOAT3 position;
		float yawRad;
		float scale;
		float glow;
	};

	// 光る水晶1つ。hasLight のものだけ、まわりを照らす（点光源の数には限りがあるため）。
	// isFloating のものは、ゆっくり浮き沈みしながら回る（台の上の大きな水晶）。そうでないものは、地面に生えている
	struct Crystal
	{
		DirectX::XMFLOAT3 position;
		float scale;
		bool hasLight;
		bool isFloating;
	};

	// 大きな水晶の群れ1つ（地面から生えている）。根元の岩は、ふつうの置く物（Prop）として別に置く。
	// 点光源は使わず、ぼんやりした光と、地面に寝かせた明かりで、光って見せる
	struct BigCrystal
	{
		DirectX::XMFLOAT3 position;
		float yawRad;
		float scale;
	};

	// ランタン1つ。hasLight のものだけ、まわりを照らす。scale は大きさ（橋や石段の壁の上のものは小さめ）
	struct Lantern
	{
		DirectX::XMFLOAT3 position;
		float yawRad;
		bool hasLight;
		float scale = 1.0f;
	};

	// 滝1本。position は、落ち始める所（上のふちの真ん中）
	struct Waterfall
	{
		DirectX::XMFLOAT3 position;
		float yawRad;
		float width;
		float height;
	};

	// 手すり1区切り
	struct Rail
	{
		DirectX::XMFLOAT3 position;
		float yawRad;
	};

	// 地面に落ちる、ぼんやりした明かり。本物の光（点光源）は 16 個までしか置けないので、
	// 灯りの足元に、色の付いた丸い光を寝かせて「照らされている」ように見せる
	struct LightPool
	{
		DirectX::XMFLOAT3 position;
		float radius;
		DirectX::XMFLOAT3 color;
	};

	// 灯りのまわりの、ぼんやりした光（いつもカメラのほうを向く）
	struct Halo
	{
		DirectX::XMFLOAT3 position;
		float size;
		DirectX::XMFLOAT3 color;
	};

	// 門をふさぐ光の幕。position は、幕の下のふちの真ん中
	struct Veil
	{
		DirectX::XMFLOAT3 position;
		float yawRad;
	};

	Mesh m_floor;
	Mesh m_water;
	Mesh m_quad;

	// 舞台用のモデル（tools/blender/make_stage.py）。浮き島は、[0] = 大、[1] = 小、[2] = 細長い
	Mesh m_plaza;
	Mesh m_garden;
	Mesh m_islands[ISLAND_KIND_COUNT];
	Mesh m_pine;
	Mesh m_tower;
	Mesh m_archway;
	Mesh m_bridge;
	Mesh m_stairs;
	Mesh m_gatepost;
	Mesh m_gatepostGlow;
	Mesh m_pedestal;
	Mesh m_flowers;
	Mesh m_flowersGlow;
	Mesh m_gazebo;
	Mesh m_gazeboGlow;
	Mesh m_castle;
	Mesh m_castleGlow;
	Mesh m_moonStatue;
	Mesh m_pineTall;
	Mesh m_ruin;
	Mesh m_rubble;
	Mesh m_crystalBig;
	Mesh m_crystalBase;

	// 控室と共通のモデル（tools/blender/make_lobby.py）
	Mesh m_balustrade;
	Mesh m_lantern;
	Mesh m_lanternGlow;
	Mesh m_crystal;
	Mesh m_banner;

	std::vector<Prop> m_props;
	std::vector<Crystal> m_crystals;
	std::vector<BigCrystal> m_bigCrystals;
	std::vector<Lantern> m_lanterns;
	std::vector<Waterfall> m_waterfalls;
	std::vector<Rail> m_rails;
	std::vector<LightPool> m_pools;
	std::vector<Halo> m_halos;
	std::vector<Veil> m_veils;
	ParticleSystem m_motes;
	Random m_random;

	// 手すりのモデル（長さ 2m）を、円に沿って並べたときにすき間ができないよう、長さに掛ける倍率
	float m_railScale = 1.0f;

	// 次の光の粒を出すまでの時間をためておく
	float m_moteTimerSec = 0.0f;

	void PlaceProps();
	void PlaceRim(Random& random);
	void PlaceGarden(float angleRad, int index, Random& random);
	void PlaceBridgeIsland(float side, Random& random);
	void PlaceStairTerrace(float side, bool hasGazebo, Random& random);
	void PlaceFarIslands(Random& random);
	void AddProp(const Mesh* mesh, const DirectX::XMFLOAT3& position, float yawRad, float scale = 1.0f, float glow = 0.0f);
	void AddFlowers(const DirectX::XMFLOAT3& position, Random& random);

	// 松を1本置く。形の違う2種類（ふつうの松・細くて背の高い松）から、でたらめに選ぶ
	void AddPine(const DirectX::XMFLOAT3& position, float minScale, float maxScale, Random& random);

	// 大きな水晶の群れを1つ置く（根元の岩・水晶・地面の紫の明かり）
	void AddBigCrystal(const DirectX::XMFLOAT3& position, float yawRad, float scale);

	// 橋と石段に沿って、ランタンを並べる（点光源は使わない）
	void PlacePathLanterns();

	// その物を、どの表面の種類（岩・石積み・葉）で描くか
	MaterialKind GetPropKind(const Mesh* mesh) const;
	void AddIsland(int kind, float x, float y, float z, float yawRad, float radius, int pineCount, Random& random);

	void AddGround(RenderWorld& world, float timeSec) const;
	void AddRailings(RenderWorld& world) const;
	void AddLights(RenderWorld& world, const Camera& camera, float timeSec) const;
	void AddWaterfalls(RenderWorld& world, float timeSec) const;
	void AddBackdrop(RenderWorld& world, const Camera& camera) const;

	static DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& color, float scale);

	// --- 広場 ---
	// 石畳は、手すりの外まで少し広く敷く（手すりの足元で床が切れて見えないように）。その外は、崖の上の草の輪
	static constexpr float FLOOR_RADIUS = RADIUS + 1.2f;
	static constexpr float FLOOR_TEXTURE_SCALE = 0.25f;

	// 手すりの厚みと、モデル1区切りの長さ。内側の面を「動ける範囲」の円に合わせるので、中心線は厚みの半分だけ外に置く
	static constexpr float RAILING_THICKNESS = 0.3f;
	static constexpr float RAILING_LENGTH = 2.0f;
	static constexpr float RAIL_DISTANCE = RADIUS + RAILING_THICKNESS / 2.0f;

	// 門は東西南北の4か所。門と門の間を、手すり 7 区切りでつなぐ
	static constexpr int GATE_COUNT = 4;
	static constexpr int RAILS_PER_QUARTER = 7;

	// 門の柱：中心からの距離と、門の真ん中から柱までの角度（柱と柱の間が 約 2.7m になる）
	static constexpr float GATE_POST_DISTANCE = RADIUS + 0.31f;
	static constexpr float GATE_POST_ANGLE_RAD = 0.1196f;

	// 手すりを並べ始める角度（門の真ん中から。柱の太さのぶんだけ、柱の角度より大きい）
	static constexpr float RAIL_START_ANGLE_RAD = 0.151f;

	// 門の柱のてっぺんの灯り：高さと、光らせる強さ
	static constexpr float GATE_LAMP_HEIGHT = 1.69f;
	static constexpr float GATE_LAMP_GLOW = 5.0f;

	// 門をふさぐ光の幕の大きさ
	static constexpr float VEIL_WIDTH = 2.1f;
	static constexpr float VEIL_HEIGHT = 1.5f;

	// 床の真ん中の、月の紋章。地面の明かりは、紋章より下に置く（重なった面がちらつかないよう、高さを少しずつ変える）
	static constexpr float EMBLEM_DIAMETER = 11.5f;
	static constexpr float DECAL_HEIGHT = 0.03f;
	static constexpr float POOL_HEIGHT = 0.02f;

	// --- まわり ---
	// 斜めの4方向に張り出す庭：中心からの距離と、高さ（広場より低い）
	static constexpr float GARDEN_DISTANCE = 18.3f;
	static constexpr float GARDEN_HEIGHT = -1.3f;

	// 水晶の台の高さ
	static constexpr float PEDESTAL_TOP = 1.1f;

	// 石段を下りた先の島の高さ（石段のモデルが下りる高さと同じにすること）
	static constexpr float TERRACE_HEIGHT = -1.6f;

	// 花びらと、あずまやの灯りを光らせる強さ
	// （0.6 だと、画面の上の背景に細かい光の点が高いコントラストで並び、遊ぶ場所と目を取り合っていた）
	// （0.3 でもまだ、花の光の点が遊ぶ場所と競っていたので、さらに 0.6 倍にした。ランタンは暖かい色の見せ場なので変えない）
	static constexpr float FLOWER_GLOW = 0.18f;
	static constexpr float GAZEBO_GLOW = 5.0f;

	// --- 谷 ---
	// 谷底の水面の高さと、広さ
	static constexpr float WATER_HEIGHT = -15.0f;
	static constexpr float WATER_SIZE = 420.0f;

	// --- 明かり ---
	static constexpr float LANTERN_LIGHT_HEIGHT = 1.25f;
	static constexpr float LANTERN_LIGHT_RADIUS = 10.0f;
	static constexpr float CRYSTAL_LIGHT_RADIUS = 10.0f;

	// 橋と石段の壁の上に並べるランタンの大きさ（壁の上に乗るので、地面に立つものより小さくする）
	static constexpr float PATH_LANTERN_SCALE = 0.7f;

	// --- 松・水晶 ---
	// 細くて背の高い松を選ぶ割合と、そのときに掛ける大きさ（モデルが ふつうの松より高いので、少し小さくする）
	static constexpr float TALL_PINE_RATIO = 0.35f;
	static constexpr float TALL_PINE_SCALE = 0.9f;

	// 大きな水晶の群れ：モデルの高さと、自分で光る強さ
	static constexpr float BIG_CRYSTAL_HEIGHT = 3.4f;
	static constexpr float BIG_CRYSTAL_GLOW = 2.2f;

	// --- ただよう光の粒 ---
	static constexpr float MOTE_INTERVAL_SEC = 0.03f;
	static constexpr float MOTE_SPREAD_RADIUS = 32.0f;
	static constexpr uint32_t PROP_SEED = 11;
};
