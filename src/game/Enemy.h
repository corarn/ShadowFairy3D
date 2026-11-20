#pragma once
#include <cstdint>
#include "game/Vec2.h"

enum class EnemyKind
{
	Basic,		// 近いほうを追いかけ、自分の足元に範囲攻撃を出す
	Tank,		// 遅くて大きく、HP が高い。範囲攻撃も広い
	Ranged,		// 距離を保って弾を撃ってくる
	Turret,		// 動かず、2 体の真ん中に範囲攻撃を出す（固まるのを罰する）
	Boss,		// ボス（おおネズミ）。HP と当たり判定だけをここに持ち、動きと攻撃は Boss クラスが決める
};

enum class EnemyAttack
{
	AoeAtSelf,
	BulletAtNearestPlayer,
	// 2 体の真ん中に出す。固まっていると 2 体とも入り、離れると間に落ちる（離れるとリングの往復が遅くなる、という引き換えを作る）
	AoeAtPlayersMiddle,
};

// 種類ごとに違う数値。種類が増えても、ここに1行足すだけで済むようにまとめてある
struct EnemySpec
{
	float moveSpeed;		// m/秒
	float radius;			// 体の半径
	int maxHp;
	EnemyAttack attack;
	float castIntervalSec;	// 攻撃の間隔
	float castRadius;		// 範囲攻撃の半径
	float preferredDistance;	// 保ちたい距離（0 なら、触れるまで近づく）
};

// 敵1体。動き方と「いつ攻撃したいか」だけを自分で決め、攻撃そのもの（予告円・弾）は Game が出す。
class Enemy
{
public:
	Enemy(EnemyKind kind, const Vec2& position);

	// target は近いほうのプレイヤーの位置、targetRadius はその体の半径
	void Update(float deltaSec, const Vec2& target, float targetRadius);

	// リングは何フレームも触れ続けるので、触れた瞬間の1回だけダメージにする。ダメージが入ったら true。
	// ringIndex は、どのリングか（強化で 2 本になる。0～MAX_RING_COUNT-1）。リングごとに「触れた瞬間」を見分ける
	bool NotifyRingTouch(int ringIndex, bool isTouchingNow, int damage);
	void TakeDamage(int damage);

	// 同時に走るリングの数の上限
	static constexpr int MAX_RING_COUNT = 2;

	// true にすると、動かず攻撃もしない練習台になる（チュートリアルで、リングを当てる練習だけをさせる用）
	void SetPassive(bool isPassive);

	bool WantsToCast() const;
	void ResetCastTimer();

	// 弾を撃つ敵が、今、2 体を結ぶ線にはさまれていて撃てないなら true（見た目の側で、撃てないことを見せるのに使える）。
	// 名前は前のまま（前は「1 匹に詰め寄られて撃てない」だった。見た目の側が使っているので、名前は変えずに意味だけ変えた）
	bool IsPressed() const;

	// 今、2 体を結ぶ線にはさまれているかを教える（Game が毎フレーム、Update の前に呼ぶ）。弾を撃つ敵だけが、これで撃てなくなる
	void SetPinched(bool isPinched);

	// --- 結びの糸（2 体を結ぶ線が、敵を横切ったら切る） ---
	// 今、敵が 2 体を結ぶ線のどちら側にいるか（+1 / -1。0 = まだ分からない）を教える。前と反対側に移ったら true
	bool NotifyLineSide(int side);

	// 結びの糸で、次に切れるようになる時刻（Game の経過秒）。同じ敵を続けて切りすぎないため
	float GetThreadReadySec() const;
	void SetThreadReadySec(float readySec);

	// 弾を撃つ敵の「構え」の進み具合（0～1。1 で撃つ）。構えていなければ 0。
	// 撃つ AIM_SEC 前から構えに入り、その間は動かない（見た目の側で、撃つ前の予告を見せるのに使う）
	float GetAimProgress() const;

	// 構えに入った瞬間に決めた、撃つ向き（長さ 1）。構えの間はこの向きのまま変わらない
	const Vec2& GetAimDirection() const;

	// 弾を撃つ敵が、撃つ前に構える秒数
	static constexpr float AIM_SEC = 0.5f;

	// 次の攻撃までの残り秒（ゲームの時間）。攻撃を出した瞬間に GetSpec().castIntervalSec に戻る。
	// 読むだけ（見た目の側が、攻撃の前の「ため」と、攻撃した後の「余韻」の時刻を知るのに使う）
	float GetCastRemainingSec() const;

	EnemyKind GetKind() const;
	const EnemySpec& GetSpec() const;
	const Vec2& GetPosition() const;
	void SetPosition(const Vec2& position);
	int GetHp() const;
	bool IsDying() const;

	// 死ぬ演出が終わって、消してよくなったら true
	bool IsGone() const;

	// 敵 1 体ごとの番号（Game が、出すときに 1 から順に付ける。0 は「番号なし」）。
	// 敵は配列の中で場所が入れ替わるので、「この予告円はどの敵が出したか」を覚えるのに使う
	uint32_t GetId() const;
	void SetId(uint32_t id);

	// 0 = 今ダメージを受けた、1 = 受けてから時間が経った。体を白く光らせるのに使う
	float GetHurtProgress() const;

	// 0 = 倒された瞬間、1 = 消える瞬間。しぼませるのに使う
	float GetDeathProgress() const;

	// 0 = 出てきた瞬間、1 = 出てくる演出が終わった。地面からふくらんで出てくるように見せるのに使う
	float GetSpawnProgress() const;

	int GetMaxHp() const;

	// 最大 HP を変えて、満タンにする（ボスの HP を、種類の表とは別に決めるため）
	void SetMaxHp(int maxHp);

	// 同じ形の敵が同じ動きにならないよう、個体ごとに違う値
	float GetAnimationPhase() const;

	static const EnemySpec& GetSpec(EnemyKind kind);

private:
	EnemyKind m_kind;
	uint32_t m_id = 0;
	Vec2 m_position;
	int m_hp = 0;
	int m_maxHp = 0;
	bool m_wasTouchingRing[MAX_RING_COUNT] = {};
	float m_castRemainingSec = 0.0f;
	float m_hurtElapsedSec = HURT_DURATION_SEC;
	bool m_isDying = false;
	float m_deathElapsedSec = 0.0f;
	float m_animationPhase = 0.0f;
	float m_ageSec = 0.0f;
	bool m_isPassive = false;

	// 2 体を結ぶ線にはさまれている間 true（Game が教える）と、そのために撃てない間 true（弾を撃つ敵だけ）
	bool m_isPinched = false;
	bool m_isPressed = false;

	// 結びの糸：前のフレームに、2 体を結ぶ線のどちら側にいたか（+1 / -1。0 = まだ分からない）と、次に切れる時刻
	int m_lineSide = 0;
	float m_threadReadySec = 0.0f;

	// 弾を撃つ敵が、撃つ前の構えに入っている間 true と、構えに入った瞬間に決めた撃つ向き
	bool m_isAiming = false;
	Vec2 m_aimDirection = Vec2(0.0f, 1.0f);

	float GetDeathDurationSec() const;

	// 白く光る長さ。弾が続けて当たっても、合間に元の色が見える短さにしてある
	static constexpr float HURT_DURATION_SEC = 0.2f;
	static constexpr float DEATH_DURATION_SEC = 0.6f;

	// ボスは、倒れる演出をゆっくり見せてから消す
	static constexpr float BOSS_DEATH_DURATION_SEC = 3.0f;
	static constexpr float SPAWN_DURATION_SEC = 0.45f;
	static constexpr float DISTANCE_TOLERANCE = 0.35f;
};
