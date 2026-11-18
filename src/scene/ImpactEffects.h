#pragma once
#include <vector>
#include <DirectXMath.h>
#include "game/Game.h"
#include "game/GameEvent.h"
#include "game/Random.h"
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/RenderWorld.h"

// 敵の頭の上に飛び出す数字1つ（与えたダメージ・倒したときの得点）
struct HitPopup
{
	// 出た場所（3D 空間）。画面のどこに描くかは、描くときにカメラから計算する
	DirectX::XMFLOAT3 position;
	int value;

	// 数字に掛ける色（1 が元の色）と、大きさの倍率。lifeSec は、消えるまでの秒数
	DirectX::XMFLOAT3 tint;
	float sizeScale;
	float ageSec;
	float lifeSec;

	// 当たった相手の足元（地面の位置）。弾の数字を、同じ相手への続けての命中で 1 つにまとめるときに使う
	Vec2 source;

	// 弾の数字なら true（続けて当たると、新しく出さずにこの数字へ足していく）
	bool isMergeable = false;

	// 出てからの通しの秒数（ageSec は、足されるたびに 0 へ戻すので、別に数える）。
	// 長く撃ち続けたときに、1 つの数字がいつまでも増え続けないよう、一定の時間で区切るのに使う
	float totalSec = 0.0f;

	// 「ぽん」と弾ませてからの秒数と、弾ませる強さ（出た瞬間は大きく、足されたときは小さく弾ませる）
	float bounceSec = 0.0f;
	float bounceStrength = 0.0f;

	// 画面の横の列（-1 = 左、0 = 真ん中、1 = 右）。続けて出た数字が縦に積み重ならないよう、GameHud が左右にずらして描く
	int lane = 0;

	// true なら白い数字の画像に tint を掛けて描く（弾・雷・衝撃波）。false なら金の数字の画像のまま（リング・かけら）
	bool isTinted = false;

	// 出た瞬間の大きさの倍率（ここから 1 倍へ、すっと縮む）。大きい当たり（リング・雷）は 1.6、ふつうは 1.35
	float popStartScale = 1.35f;

	// 大きい当たり（リング・雷）なら true。濃く太い縁取りを付ける
	bool isBig = false;

	// ボスへの数字なら true。GameHud が、ボスの頭より上・HUD の帯より下に置く
	bool isOnBoss = false;

	// まとめる仲間の番号（同じ番号どうしだけ足す）。リングはリングどうし、弾・衝撃波・雷はそれどうし
	int mergeGroup = 0;
};

// 入った得点 1 つ（倒した・よけた）。敵の上には出さず、倒した場所から右上の SCORE へ小さな光を飛ばし、着いたら SCORE の横に「+100」と出す
struct ScoreGain
{
	// 倒した場所（3D 空間）。光が飛び立つ所
	DirectX::XMFLOAT3 position;
	int value;
	// 飛び立ってからの秒数。負の間は、まだ飛び立っていない（待っている）
	float ageSec;
};

// 拾った玉 1 つ。拾った場所から、経験値の玉は画面の上の経験値の棒へ、回復の玉は HP の板へ、小さな光を飛ばす（得点の光と同じ作法）
struct OrbGain
{
	// 拾った場所（3D 空間）。光が飛び立つ所
	DirectX::XMFLOAT3 position;
	bool isHeal;
	// 飛び立ってからの秒数
	float ageSec;
};

// 倒したときの演出の段（9 回目）。全部を最大にすると止まってばかりで遊べないので、敵と出来事で 3 段に分ける
enum class KillTier
{
	None,	// 倒していない（ボスの前に退いた敵など）。止めない・ゆらさない
	Small,	// Basic・弾を撃つ敵を 1 体：止まり 0.05 秒・小さなゆれ・スローなし
	Big,	// よろい・置き物、または串刺し（1 回の片道で 2 体以上）：止まり 0.11 秒・大きなゆれ・スロー
	Huge,	// ボスを止めた・倒した：止まり・ゆれ・スローとも最大
};

// 串刺しの数「×2」「×3」の印 1 つ。倒れた所に、小さく金で出す（GameHud が描く）
struct MultiKillMark
{
	DirectX::XMFLOAT3 position;
	int count;
	float ageSec;
};

// 「当てた」「食らった」瞬間の手ごたえを作る演出をまとめたもの。
//   ・ヒットストップ … 当たった瞬間に、ゲームをほんの一瞬だけ止める。止まることで「重いものに当たった」と感じる
//   ・画面の揺れ     … 強さを出来事ごとに変える（リングが当たった＝小さく、食らった＝大きく）
//   ・火花           … 当たった場所に、十字に光る星を一瞬出す
//   ・数字           … 与えたダメージが敵の頭の上に飛び出す
//   ・赤い光         … 食らったとき、画面のふちだけを一瞬赤くする
// どれも見た目だけで、ルール（HP・当たり判定）には関わらない。
class ImpactEffects
{
public:
	// このフレームの出来事を見て演出を始め、進行中の演出を進める。deltaSec は、ゲームが止まっている間も流れる本当の時間
	void Update(const Game& game, float deltaSec, Random& random);

	// 火花を描くものの一覧に足す。quad は 1×1 の板
	void AddToWorld(RenderWorld& world, const Mesh* quad, const Camera& camera) const;

	// 外から揺れを足す（着地・咆哮など、ここで扱わない出来事用）。amplitude は揺れ幅の目安（m）。
	// 中では「ゆれの強さ（0～1）」に直して足す（ずれ = 強さの 2 乗 × いちばん大きなずれ なので、強さ = √(揺れ幅 ÷ いちばん大きなずれ)）
	void Shake(float amplitude);

	// ヒットストップ中なら true。この間、App はゲームのルールを進めない
	bool IsFreezingGame() const;

	// 残りの止まる時間（秒）。倒した敵が「はじける」時刻を、実際の止まりの明けに合わせるのに使う
	float GetHitStopRemainingSec() const;

	// ルールの時間を進める速さ（1 = ふつう）。止まりが明けた後、SLOW のときだけ 1 より小さく、なめらかに 1 へ戻る
	float GetGameTimeScale() const;

	// 今のゆれの強さ（0～1）。時間とともに 0 へ戻る（0.3 秒以内）
	float GetShakeTrauma() const;

	// 画面のずれ（m）。x = 画面の横、y = 上。強さの 2 乗 × なめらかな乱数（パーリンノイズ）。本当の時間で流す
	DirectX::XMFLOAT2 GetShakeOffset() const;

	// 倒した敵の段を決める。frameMultiKill は、同じフレームに出た MultiKill のいちばん大きい数（無ければ 0）
	static KillTier ClassifyKill(const Game& game, const GameEvent& event, int frameMultiKill);

	// 串刺しの印の一覧
	const std::vector<MultiKillMark>& GetMultiKillMarks() const;
	static constexpr float MULTI_KILL_MARK_SEC = 0.9f;

	// 1 次元のパーリンノイズ（なめらかな乱数。-1～1）。seed ごとに別の波になる
	static float PerlinNoise1D(float x, int seed);

	// 食らった直後の、HP の板をゆらす強さ（1 = 食らった瞬間、0 = 消えた）
	float GetHurtFlash() const;

	// 食らった直後の、画面のふちの赤の強さ（1 = 食らった瞬間、0 = 消えた）。HP の板のゆれより短い
	float GetHurtEdge() const;

	// いちばん新しい「食らった」で減った HP（1 以上）。HP の板で、減ったマスを全部光らせるのに使う
	int GetHurtAmount() const;
	// いちばん新しい「食らった」が、2 体が同時に食らったもの（HP が 2 回分減った）なら true
	bool IsDoubleHurt() const;

	// 「食らった」の出来事が、2 体が同時に食らったもの（1 つの攻撃を 2 体とも食らい、HP が 2 回分減った）か。
	// ルールでは、そのとき value（減った HP）が 2 倍になって届く。
	// 雑魚の敵の攻撃（弾・予告円）は 1 回分が 1 なので、2 以上なら 2 回分。
	// ボスの攻撃は 1 回分が 1〜3 とまちまちなので、2 以上で、しかも 2 体ともがその瞬間に食らった（のけぞり始めた）ときだけにする
	// （重い攻撃（2）を 1 体だけが食らったのを、2 回分と見まちがえないように）
	static bool IsDoubleHurtEvent(const Game& game, const GameEvent& event);

	const std::vector<HitPopup>& GetPopups() const;

	// 入った得点の一覧（古い順）。光が飛び終わり、「+100」を出し終わるまで残る
	const std::vector<ScoreGain>& GetScoreGains() const;

	// 得点の光が、倒した場所から SCORE へ飛ぶ秒数と、着いてから「+100」を出しておく秒数
	static constexpr float SCORE_FLY_SEC = 0.4f;
	static constexpr float SCORE_SHOW_SEC = 0.9f;

	// 拾った玉の光（飛んでいるものだけ。古い順）
	const std::vector<OrbGain>& GetOrbGains() const;

	// 経験値の棒・レベルの板・HP の板を光らせる強さ（1 = 光った瞬間、0 = 消えた）。
	// 経験値の光が棒に着いたとき・レベルが上がったとき・回復の光が HP の板に着いたとき
	float GetExpBarFlash() const;
	float GetLevelUpFlash() const;
	float GetHealFlash() const;
	// 今選んでいる強化が、何レベル目の強化か（いちばん新しい LevelUp の知らせの value。まだ知らせが無ければ 0）
	int GetChoosingUpgradeLevel() const;

	// 玉の光が飛ぶ秒数と、着いた後に板を光らせておく秒数
	static constexpr float ORB_FLY_SEC = 0.45f;
	static constexpr float EXP_BAR_FLASH_SEC = 0.3f;
	static constexpr float LEVEL_UP_FLASH_SEC = 0.8f;
	static constexpr float HEAL_FLASH_SEC = 0.5f;

private:
	// 当たった場所に一瞬出る、十字の星形の光
	struct Spark
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 color;
		float size;
		float rotationRad;
		float ageSec;
		float lifeSec;
	};

	std::vector<Spark> m_sparks;
	std::vector<HitPopup> m_popups;
	std::vector<ScoreGain> m_scoreGains;
	std::vector<OrbGain> m_orbGains;
	float m_expBarFlashRemainingSec = 0.0f;
	float m_levelUpFlashRemainingSec = 0.0f;
	float m_healFlashRemainingSec = 0.0f;
	int m_choosingUpgradeLevel = 0;
	// 拾った玉の光の数の上限（まとめて拾っても、光で画面が埋まらないように。あふれたら古いものを、着いたことにして消す）
	static constexpr size_t MAX_ORB_GAIN_COUNT = 12;
	float m_hitStopRemainingSec = 0.0f;
	float m_hurtFlashRemainingSec = 0.0f;
	int m_hurtAmount = 1;
	bool m_isDoubleHurt = false;

	// --- 画面のゆれ（9 回目：ただの sin から、パーリンノイズに作り直した） ---
	// ゆれの強さ（0～1）。出来事で足し、時間で一定の速さで減らす。ずれは強さの 2 乗に比べるので、弱いゆれはすぐ目立たなくなる
	float m_shakeTrauma = 0.0f;
	// ノイズを流す時計（本当の時間。ヒットストップの間も進める）
	float m_shakeClockSec = 0.0f;

	// --- スロー：止まりが明けてから、m_slowStartScale 倍 → 1 倍へ、m_slowRecoverSec 秒でなめらかに戻す ---
	float m_slowStartScale = 1.0f;
	float m_slowRecoverSec = 0.0f;
	float m_slowElapsedSec = 0.0f;
	bool m_isSlowPending = false;

	// --- 止まりの上限：直近 1 秒に止めた時間を覚えておき、合計が HIT_STOP_BUDGET_SEC を超えないようにする ---
	struct GrantedStop
	{
		float clockSec;		// 止め始めた時刻（m_shakeClockSec と同じ時計）
		float durationSec;	// その時に延ばした止まりの長さ
	};
	std::vector<GrantedStop> m_grantedStops;

	std::vector<MultiKillMark> m_multiKillMarks;

	// 段ごとの止まり・ゆれ・スローを始める
	void StartKillImpact(KillTier tier);
	// ゆれの強さを足す（1 を超えない）
	void AddTrauma(float amount);
	// スローを始める（今のスローより遅いときだけ置きかえる）
	void StartSlow(float startScale, float recoverSec);

	// 次に出す数字の列（LANE_ORDER の何番め）
	int m_nextLane = 0;

	// このフレームの、ボスの登場の演出中か・ボスがいるか・ボスの位置（数字の出し方を変えるのに使う）
	bool m_isBossIntro = false;
	bool m_hasBoss = false;
	Vec2 m_bossPosition;

	void HitStop(float durationSec);
	void AddSpark(const Vec2& position, float height, const DirectX::XMFLOAT3& color, float size, Random& random, float lifeSec = SPARK_LIFE_SEC);
	// 数字を 1 つ足す。出さなかったとき（0 以下・ボスの登場の演出中）は false
	bool AddPopup(const Vec2& position, float height, int value, const DirectX::XMFLOAT3& tint, float sizeScale, float lifeSec, Random& random);

	// 入った得点を、SCORE へ飛ばす一覧に足す（0 以下は足さない）。delaySec だけ待ってから飛び立つ
	void AddScoreGain(const Vec2& position, float height, int value, float delaySec = 0.0f);

	// 新しい数字を出す列を決める。同じ相手（近くの場所）に今出ている数字が使っていない列を、真ん中 → 右 → 左 の順に選ぶ
	int ChooseLane(const Vec2& position);

	// ボスへの数字を出す高さ（m。ボスの頭より上）。出来事の場所がボスの位置からこの距離（m）以内なら、ボスへの数字とみなす。
	// （前は胸の高さに出していて、マントや毛の上で読めなかった。頭の上に出し、HUD の帯に入る所は GameHud が帯の下へ押し戻す）
	static constexpr float BOSS_POPUP_HEIGHT = 4.2f;
	static constexpr float BOSS_MATCH_DISTANCE = 0.3f;

	// まとめる仲間の番号
	static constexpr int MERGE_GROUP_SKILL = 0;
	static constexpr int MERGE_GROUP_RING = 1;

	// ダメージを出す。同じ相手に少し前に当てた、同じ仲間（mergeGroup）の数字が残っていれば、そこへ足して弾ませる（数字が何個も重ならないように）。
	// リングはリングどうしでまとめる（リングの大きな金の数字に、弾の小さな数字が足されて色や大きさが変わらないように）
	// lifeSec は、最後に足されてから消えるまでの秒数
	void AddMergedPopup(const Vec2& position, int value, const DirectX::XMFLOAT3& tint, float sizeScale, bool isBig, int mergeGroup, float lifeSec, Random& random);

	// --- ヒットストップの長さ（秒）。60fps の 1 フレームが約 0.017 秒 ---
	// 何度も続けて起きるものほど短く、めったに起きない大きな出来事ほど長くしてある。
	// 長くしすぎると操作が引っかかって感じるので、ふだんの命中は 2～3 フレームに抑える
	static constexpr float HIT_STOP_RING_SEC = 0.04f;
	static constexpr float HIT_STOP_HURT_SEC = 0.10f;
	static constexpr float HIT_STOP_FUSION_SEC = 0.20f;
	// 倒したときの段（9 回目の仕様 F）。小 0.05 秒（3 コマ）・大 0.11 秒（7 コマ）・特大はボスを止めた 0.20 秒／倒した 0.30 秒
	static constexpr float HIT_STOP_SMALL_KILL_SEC = 0.05f;
	static constexpr float HIT_STOP_BIG_KILL_SEC = 0.11f;
	static constexpr float HIT_STOP_BREAK_SEC = 0.20f;
	static constexpr float HIT_STOP_BOSS_DEFEAT_SEC = 0.30f;
	// 1 秒間に止めてよい時間の合計（続けて倒しても、止まってばかりにならないように）。ボスを倒した瞬間（1 回きり）だけは、この上限の外
	static constexpr float HIT_STOP_BUDGET_SEC = 0.25f;
	static constexpr float HIT_STOP_BUDGET_WINDOW_SEC = 1.0f;

	// --- ゆれ（強さ 0～1。ずれ = 強さの 2 乗 × SHAKE_MAX_OFFSET） ---
	// いちばん大きなずれ（m）。猫の体（直径 約 1 m）の半分より小さく
	static constexpr float SHAKE_MAX_OFFSET = 0.40f;
	// 強さが 1 秒に減る量。強さ 1 でも 1 ÷ 3.4 ≒ 0.29 秒で 0 に戻る（酔わないよう、0.3 秒以内に収める）
	static constexpr float SHAKE_TRAUMA_DECAY_PER_SEC = 3.4f;
	// ノイズの速さ（1 秒あたりの山の数）。速すぎると震え、遅すぎると船酔いのゆれになる
	static constexpr float SHAKE_NOISE_FREQUENCY = 24.0f;
	// 出来事ごとの強さ（ずれは 2 乗：リング 0.30 → 0.036 m、小 0.50 → 0.10 m、食らった 0.85 → 0.29 m、大 0.80 → 0.26 m、特大 1.0 → 0.40 m）
	static constexpr float TRAUMA_RING = 0.30f;
	static constexpr float TRAUMA_SMALL_KILL = 0.50f;
	static constexpr float TRAUMA_BIG_KILL = 0.80f;
	static constexpr float TRAUMA_HURT = 0.85f;
	static constexpr float TRAUMA_HUGE = 1.0f;
	// 2 体が同時に食らったときのゆれ（強さ 1 = いちばん大きなずれ 0.40 m。ふつうの食らった 0.29 m より一段強く）
	static constexpr float TRAUMA_DOUBLE_HURT = 1.0f;

	// --- スロー（止まりが明けてから、何倍の速さで始めて、何秒で 1 倍へ戻すか） ---
	static constexpr float SLOW_BIG_SCALE = 0.35f;
	static constexpr float SLOW_BIG_RECOVER_SEC = 0.25f;
	static constexpr float SLOW_BREAK_SCALE = 0.30f;
	static constexpr float SLOW_BREAK_RECOVER_SEC = 0.45f;
	static constexpr float SLOW_DEFEAT_SCALE = 0.20f;
	static constexpr float SLOW_DEFEAT_RECOVER_SEC = 0.90f;

	// 倒した瞬間の白〜金の星形の閃光（小・大）。白は一瞬だけ（止まりの長さに合わせる）
	static constexpr float KILL_FLASH_SMALL_SIZE = 2.4f;
	static constexpr float KILL_FLASH_BIG_SIZE = 3.8f;
	static constexpr float KILL_FLASH_SMALL_LIFE_SEC = 0.07f;
	static constexpr float KILL_FLASH_BIG_LIFE_SEC = 0.12f;
	// 串刺しの印を、新しく出さずに数を増やす間（秒）。同じ片道の 2 体目・3 体目は、1 つの印の数を増やす
	static constexpr float MULTI_KILL_MERGE_SEC = 0.6f;
	// 印を出す高さ（m）。ダメージの数字の下端（ImpactEffects.cpp の POPUP_HEIGHT）と同じにして、GameHud がそこから数字の列の上へずらす
	static constexpr float MULTI_KILL_MARK_HEIGHT = 1.85f;

	// --- 火花・数字・赤い光 ---
	static constexpr float SPARK_LIFE_SEC = 0.20f;
	// ブレイクの大きな金の星の寿命（白く飛んで見えるのは 1～2 コマまでにする）
	static constexpr float BREAK_SPARK_LIFE_SEC = 0.08f;
	// 食らったときに HP の板がゆれる長さ（0.35 → 0.25）
	static constexpr float HURT_FLASH_SEC = 0.25f;
	// 画面のふちの赤の長さ。HP の板のゆれと同じ 0.25 秒だと、赤が残って画面全体が赤っぽく見え、予告（赤・橙）が読みにくかった（0.25 → 0.16）
	static constexpr float HURT_EDGE_SEC = 0.16f;

	// 弾と衝撃波は同じ出来事で届くので、ダメージの大きさで見分ける（弾は 8、合体中の弾は 14、衝撃波は 15 から）。
	// 大きさ = 重要度：リング（いちばん大事な手ごたえ）がいちばん大きく、雷・衝撃波がその次、弾は 0.6 倍の小さく目立たない数字
	static constexpr int BIG_HIT_MIN_DAMAGE = 15;
	static constexpr float RING_POPUP_SCALE = 1.15f;
	// タイミング打ちで強くなったリングの数字に、さらに掛ける大きさ
	static constexpr float BOOSTED_RING_POPUP_SCALE = 1.3f;
	// 弾の数字は、リングの金の数字を主役にするため、さらに小さく（0.6 → 0.48）
	static constexpr float BULLET_POPUP_SCALE = 0.48f;
	static constexpr float SHOCKWAVE_POPUP_SCALE = 0.85f;
	static constexpr float LIGHTNING_POPUP_SCALE = 1.0f;

	// 出た瞬間の大きさの倍率（大きい当たり・ふつう）。GameHud が、ここから 0.08 秒で 1 倍へ縮める。
	// （2.0 / 1.6 だと、出た瞬間の大きい「25」が、となりの列の数字と敵の体力の棒に重なった。2.0 → 1.6、1.6 → 1.35）
	static constexpr float BIG_POP_START_SCALE = 1.6f;
	static constexpr float POP_START_SCALE = 1.35f;

	// まとめる数字の条件：前の数字がまだ見えている（寿命が残っている）間に、相手の足元がこの距離（m）以内なら、同じ相手とみなして足す。
	// （前は「出てから 0.42 秒以内」で区切っていたが、寿命を短くしたので、寿命そのもので区切る。消えかけの数字の横に新しい数字が並ばない）
	// 1 つの数字に足し続けてよい時間（秒）。これを過ぎたら、次の命中は新しい数字として出す。
	// 区切らないと、ボスに弾を撃ち続けている間、合計が 500、1000 と増え続けて、1 回の攻撃の重さが読めなくなる
	static constexpr float MAX_MERGE_TOTAL_SEC = 1.2f;
	static constexpr float MERGE_DISTANCE = 0.6f;

	// 数字が消えるまでの秒数（最後に足されてから）。最後の 3 割弱で、さっと消える（GameHud）。
	// 前はどれも 0.7 秒で、最後の 4 割はうすいまま同じ所に残り、汚れ・不具合に見えた。
	// リングの金の数字（主役）は 0.55 秒、雷・衝撃波も 0.55 秒、弾の小さい灰白の数字は 0.4 秒
	static constexpr float RING_POPUP_LIFE_SEC = 0.55f;
	static constexpr float SKILL_POPUP_LIFE_SEC = 0.55f;
	static constexpr float BULLET_POPUP_LIFE_SEC = 0.4f;
	// 足されたときの弾み（出た瞬間の弾みは 1 倍）
	static constexpr float MERGE_BOUNCE_STRENGTH = 0.45f;

	// 続けて出た数字を振り分ける列の順番（真ん中 → 右 → 左）
	static constexpr int LANE_COUNT = 3;
	static constexpr int LANE_ORDER[LANE_COUNT] = { 0, 1, -1 };

	// 出た場所がこの距離（m）以内の数字は「同じ相手の数字」とみなして、列が重ならないようにする
	static constexpr float LANE_SHARE_DISTANCE = 1.5f;

	// 数が多すぎると、画面が数字で埋まって読めない。これ以上は古いものから捨てる
	// （弾の数字は 1 相手 1 つにまとめたので、ふつうは 10 も出ない。前は 48 個まで重なっていた）。
	// あふれたときは、小さい弾の数字から先に捨てる（大きい当たりの数字を残す）
	static constexpr size_t MAX_POPUP_COUNT = 20;
	// 得点の光の数の上限（まとめて倒しても、光で画面が埋まらないように）
	static constexpr size_t MAX_SCORE_GAIN_COUNT = 16;

	static constexpr size_t MAX_SPARK_COUNT = 32;

public:
	// --- 撃破の流れ（9 回目）：倒した瞬間に体が白く光り、止まっている間は白いままふくらんで震え（ため）、止まりが明けた瞬間にはじける ---
	// はじけるのは「止まりの残り」が 0 になる瞬間（GameView が GetHitStopRemainingSec で合わせる）。得点の光も、その瞬間に飛び立つ。
	// 止まりが上限で削られて短いときも、ためが見えるよう、最低この秒数は待つ
	static constexpr float KILL_MIN_BURST_DELAY_SEC = 0.04f;

	// 段ごとの止まりの長さ（上限で削られる前の値）
	static float GetKillStopSec(KillTier tier);
};
