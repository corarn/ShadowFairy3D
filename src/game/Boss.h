#pragma once
#include <vector>
#include "game/GameEvent.h"
#include "game/Random.h"
#include "game/Vec2.h"

// ボスの攻撃の種類。どの攻撃にも、出る前に必ず予備動作（詠唱）の時間がある
enum class BossAttack
{
	None,
	Punch,			// なぐる。狙った猫の足元に円
	Bite,			// かみつき。前方の扇形
	TailSweep,		// しっぽなぎ払い。後ろ側の広い扇形（前が安全）
	CleaveRight,	// 右うでなぎ払い。ボスの右側ぜんぶ
	CleaveLeft,		// 左うでなぎ払い。ボスの左側ぜんぶ
	BodySlam,		// のしかかり。舞台の真ん中へ跳んで、まわりに大きな円（離れれば安全）
	RoarRing,		// 大声の輪。ボスから離れた所ぜんぶ（近づけば安全）
	Charge,			// とっしん。狙った猫へ向かう太い直線
	CheeseRain,		// チーズの雨。あちこちに円が次々と落ちる
	Stack,			// あつまれ。片方の猫に付いた円に、2体とも入る
	Spread,			// はなれろ。2体それぞれに付いた円が、重ならないように離れる
	Towers,			// 色あわせ。紫の円に黒猫、水色の円に白猫が入る
	BigRoar,		// ため咆哮。リングを決まった回数当てると止められる。止められないと全体に大ダメージ

	Count,
};

enum class BossState
{
	Inactive,	// ボス戦ではない
	Intro,		// 空から落ちてきて、ほえる
	Idle,		// 次の攻撃までの間
	Casting,	// 予備動作（詠唱）中。地面に予告が出ている
	Recovering,	// 攻撃を出した直後のすき
	Stunned,	// ため咆哮を止められて、動けない
	Defeated,
};

// 予告の形
enum class ZoneShape
{
	Circle,
	Donut,	// 輪。innerRadius より内側は安全
	Sector,	// 扇形。center から direction を中心に、左右へ halfAngleRad ずつ開く
	Rect,	// 長方形。center から direction へ radius の長さ、左右へ halfWidth ずつ
};

// 予告が埋まったときの判定のしかた
enum class ZoneRule
{
	Danger,	// 中にいたらダメージ
	Stack,	// ownerPlayer に付いて動く。もう片方も中にいればダメージなし
	Spread,	// ownerPlayer に付いて動く。もう片方が中にいたらダメージ
	Tower,	// ownerPlayer が中にいればダメージなし
};

// 地面に出す予告1つ。elapsedSec が durationSec に届いた瞬間に判定する
struct BossZone
{
	ZoneShape shape = ZoneShape::Circle;
	ZoneRule rule = ZoneRule::Danger;
	Vec2 center;
	Vec2 direction = Vec2(0.0f, 1.0f);
	float radius = 1.0f;
	float innerRadius = 0.0f;
	float halfAngleRad = 0.0f;
	float halfWidth = 0.0f;

	// マイナスから始めると、0 になるまでは「まだ出ていない」扱いになる（チーズの雨を、時間をずらして落とすのに使う）
	float elapsedSec = 0.0f;
	float durationSec = 1.0f;
	int damage = 1;

	// Stack・Spread・Tower で、どちらの猫のものか（0 = 黒猫、1 = 白猫）。Danger では使わない
	int ownerPlayer = NO_OWNER;

	// 空からチーズが落ちてくる演出を付けるか
	bool hasFallingCheese = false;

	// 判定の結果（判定が済んだ予告にだけ意味がある）。true ならダメージを受けずに済んだ
	bool wasAvoided = false;

	// 予告が出ている間に、1度でも猫が中にいたら true（中にいたのに逃げきったら「よけた」ごほうびを出すため）
	bool hadPlayerInside = false;

	// どの攻撃の予告か（食らったときに、原因として記録する）
	BossAttack attack = BossAttack::None;

	static constexpr int NO_OWNER = -1;
};

// ボスが、そのフレームにプレイヤーへ与えたダメージ1回ぶん
struct BossHit
{
	int damage;
	Vec2 position;

	// どの攻撃で当たったか
	BossAttack attack;
};

// ボス（おおネズミ）の頭脳。攻撃の順番・予備動作・地面の予告・ギミックの判定を受け持つ。
// HP と当たり判定は、ほかの敵と同じ Enemy に持たせてある（リング・弾・雷がそのまま当たるようにするため）。
// このクラスは「今どこで・どちらを向いて・何をしているか」を決め、Game がそれを Enemy に写す。
//
// 流れは MMORPG のボス戦をまねている。
//   ・攻撃は決まった順番で出る（何度も挑めば覚えられる）
//   ・HP が減ると段階（フェーズ）が進み、新しい攻撃が増えて、予備動作が短くなる
//   ・段階の変わり目には「ため咆哮」が来る。2体の間を往復するリングを当てて止める
class Boss
{
public:
	static constexpr int PLAYER_COUNT = 2;
	static constexpr int PHASE_COUNT = 3;

	// 体の半径（m）。Enemy の当たり判定と同じ値にしてある
	static constexpr float BODY_RADIUS = 2.0f;

	// ため咆哮を止めるのに必要な、リングを当てる回数
	static constexpr int BARRIER_HIT_COUNT = 4;

	// 難しさを上げたときの、上の回数のいちばん大きい値（画面の文字を先に作っておくのに使う）
	static constexpr int MAX_BARRIER_HIT_COUNT = 5;

	// 登場（落ちてきて、ほえ終わるまで）の秒数。この間、カメラはボスに寄る
	static constexpr float INTRO_SEC = 3.0f;

	// 登場のうち、この割合まで来たら着地（そこから先はほえている）
	static constexpr float INTRO_LANDING_RATIO = 0.5f;

	// のしかかりの予備動作のうち、最初のこの割合はしゃがんでいて、残りが空中
	static constexpr float SLAM_CROUCH_RATIO = 0.25f;

	// 段階が進む HP の割合（これ以下になったら、ため咆哮をはさんで次の段階へ）
	static constexpr float PHASE_HP_RATIOS[PHASE_COUNT - 1] = { 0.66f, 0.33f };

	// ボス戦を始める。arenaHalfWidth・arenaHalfDepth は舞台の半分の大きさ
	// castScale は予備動作の長さの倍率（大きいほど、見てから動ける時間が長い）。
	// barrierHitCount は、ため咆哮を止めるのに必要なリングの回数。どちらも難しさで変わる
	void Start(float arenaRadius, float castScale, int barrierHitCount);
	void Stop();

	// playerPositions は2体の位置、hpRatio はボスの残り HP の割合（0～1）
	void Update(float deltaSec, const Vec2 playerPositions[PLAYER_COUNT], float hpRatio, Random& random);

	// リングがボスに当たった。ため咆哮の最中なら、止めるまでの残り回数が減る
	void NotifyRingHit();

	// HP が尽きた。出ている予告を全部消して、何もしなくなる
	void NotifyDefeated();

	bool IsActive() const;

	// 空中にいる間は true（登場で落ちてくる途中・のしかかりで跳んでいる間）。この間は、地面の猫を体で押さない
	bool IsAirborne() const;
	BossState GetState() const;
	BossAttack GetAttack() const;
	const Vec2& GetPosition() const;
	const Vec2& GetFacing() const;
	int GetPhase() const;

	// 0～1。それぞれの状態がどこまで進んだか（予備動作のアニメーションと、画面の詠唱バーに使う）
	float GetStateProgress() const;

	// ため咆哮を止めるまでの、リングの残り回数
	int GetBarrierRemaining() const;

	// 出ている予告と、このフレームに判定が済んだ予告
	const std::vector<BossZone>& GetZones() const;
	const std::vector<BossZone>& GetResolvedZones() const;

	// このフレームに与えたダメージと、起きた出来事
	const std::vector<BossHit>& GetHits() const;
	const std::vector<GameEvent>& GetEvents() const;

	// 点が予告の中にあるか
	static bool IsInside(const BossZone& zone, const Vec2& point);

	// 攻撃の予備動作にかける秒数（段階 1 のとき）。画面の表示でも使う
	static float GetCastSec(BossAttack attack);

private:
	BossState m_state = BossState::Inactive;
	BossAttack m_attack = BossAttack::None;
	Vec2 m_position;
	Vec2 m_facing = Vec2(0.0f, -1.0f);
	float m_stateElapsedSec = 0.0f;
	float m_stateDurationSec = 0.0f;
	int m_phase = 0;

	// 攻撃の順番の、今どこまで来たか
	int m_timelineIndex = 0;

	// ボスが向く相手。攻撃のたびに入れ替えて、2体とも狙われるようにする
	int m_targetPlayer = 0;
	int m_barrierRemaining = 0;
	float m_castScale = 1.0f;
	int m_barrierHitCount = BARRIER_HIT_COUNT;
	bool m_hasLanded = false;

	// とっしん・のしかかりで動くときの、始めと終わりの位置
	Vec2 m_moveFrom;
	Vec2 m_moveTo;

	// 舞台（円）の半径
	float m_arenaRadius = 0.0f;

	std::vector<BossZone> m_zones;
	std::vector<BossZone> m_resolvedZones;
	std::vector<BossHit> m_hits;
	std::vector<GameEvent> m_events;

	void ChangeState(BossState state, float durationSec);
	void BeginNextAttack(const Vec2 playerPositions[PLAYER_COUNT], float hpRatio, Random& random);
	void BeginAttack(BossAttack attack, const Vec2 playerPositions[PLAYER_COUNT], Random& random);
	void FinishCast(const Vec2 playerPositions[PLAYER_COUNT], Random& random);
	void UpdateZones(float deltaSec, const Vec2 playerPositions[PLAYER_COUNT]);
	void ResolveZone(BossZone& zone, const Vec2 playerPositions[PLAYER_COUNT]);

	void AddDangerCircle(const Vec2& center, float radius, float durationSec, int damage);
	void AddDangerSector(const Vec2& direction, float halfAngleRad, float radius, float durationSec, int damage);
	void AddCheeseRain(const Vec2 playerPositions[PLAYER_COUNT], Random& random);
	void AddEvent(GameEventKind kind, const Vec2& position, float radius = 0.0f);

	int FindNearestPlayer(const Vec2 playerPositions[PLAYER_COUNT]) const;
	Vec2 DirectionTo(const Vec2& target) const;
	Vec2 ClampInsideArena(const Vec2& position, float margin) const;
	float GetSpeedScale() const;

	// --- 登場 ---

	// --- 攻撃の間 ---
	static constexpr float RECOVER_SEC = 0.9f;
	static constexpr float IDLE_SEC = 1.3f;
	static constexpr float STUN_SEC = 5.0f;

	// ため咆哮を始めてよい、舞台の真ん中からの距離。これより離れていたら、先に真ん中へ戻る
	static constexpr float BIG_ROAR_MAX_DISTANCE_FROM_CENTER = 2.5f;

	// 段階が進むごとに、予備動作と間をこの割合ずつ短くする
	static constexpr float PHASE_SPEED_STEP = 0.12f;

	// --- 攻撃ごとの大きさ（m・ラジアン） ---
	static constexpr float PUNCH_RADIUS = 2.4f;
	static constexpr float BITE_HALF_ANGLE_RAD = 0.87f;		// 約 50 度
	static constexpr float BITE_RADIUS = 7.5f;
	static constexpr float TAIL_HALF_ANGLE_RAD = 1.75f;		// 約 100 度
	static constexpr float TAIL_RADIUS = 8.5f;
	static constexpr float CLEAVE_HALF_ANGLE_RAD = 1.5708f;	// 90 度（片側ぜんぶ）
	static constexpr float WHOLE_ARENA_RADIUS = 32.0f;
	static constexpr float SLAM_RADIUS = 6.0f;
	static constexpr float ROAR_RING_INNER_RADIUS = 4.6f;
	static constexpr float CHARGE_HALF_WIDTH = 2.3f;
	static constexpr float CHARGE_STOP_MARGIN = 2.6f;
	static constexpr float CHEESE_RADIUS = 1.7f;
	static constexpr int   CHEESE_COUNT = 9;
	static constexpr float CHEESE_INTERVAL_SEC = 0.28f;
	static constexpr float CHEESE_FALL_SEC = 1.4f;
	static constexpr float STACK_RADIUS = 2.2f;
	static constexpr float SPREAD_RADIUS = 4.2f;
	static constexpr float TOWER_RADIUS = 1.7f;

	// 色あわせの円を、ボスの体からこれだけ離して置く
	static constexpr float TOWER_MIN_DISTANCE_FROM_BOSS = 4.8f;

	// --- ダメージ ---
	static constexpr int LIGHT_DAMAGE = 1;
	static constexpr int HEAVY_DAMAGE = 2;
	static constexpr int BIG_ROAR_DAMAGE = 3;
};
