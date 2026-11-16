#include "scene/ImpactEffects.h"
#include <algorithm>

using namespace DirectX;

namespace
{
	// 火花の色（明るさ込み）
	const XMFLOAT3 RING_SPARK_COLOR(9.0f, 6.0f, 1.6f);
	const XMFLOAT3 BULLET_SPARK_COLOR(1.8f, 5.0f, 8.0f);
	const XMFLOAT3 LIGHTNING_SPARK_COLOR(5.0f, 7.5f, 12.0f);
	const XMFLOAT3 KILL_SPARK_COLOR(10.0f, 9.5f, 8.0f);
	const XMFLOAT3 HURT_SPARK_COLOR(10.0f, 1.2f, 0.8f);
	const XMFLOAT3 DODGE_SPARK_COLOR(2.2f, 8.5f, 10.0f);

	// 数字の色。リングと得点は金の数字の画像をそのまま（白を掛ける）、それ以外は白い数字の画像に色を掛けて、種類を色で分ける。
	// （前は金の画像に水色を掛けていて、金 × 水色 = にごったオリーブ色になり、決めた色に見えなかった）
	const XMFLOAT3 RING_POPUP_TINT(1.0f, 1.0f, 1.0f);
	const XMFLOAT3 SCORE_POPUP_TINT(1.0f, 1.0f, 1.0f);
	const XMFLOAT3 LIGHTNING_POPUP_TINT(0.80f, 0.90f, 1.0f);
	const XMFLOAT3 SHOCKWAVE_POPUP_TINT(1.0f, 0.62f, 0.30f);
	const XMFLOAT3 DODGE_POPUP_TINT(0.40f, 1.0f, 0.85f);
	const XMFLOAT3 BULLET_POPUP_TINT(0.50f, 0.80f, 1.0f);

	// 敵の頭の少し上（火花を出す高さ）と、数字を出す高さ。
	// 数字は、敵の HP の棒より上に出す（1.5 m だと、数字が HP の棒と重なって読めなかった）
	constexpr float HIT_HEIGHT = 0.8f;
	constexpr float POPUP_HEIGHT = 2.1f;
}

void ImpactEffects::Update(const Game& game, float deltaSec, Random& random)
{
	// 進行中の演出を進める。ゲームが止まっている間も、演出は本当の時間で進める（止まったまま固まって見えないように）
	m_hitStopRemainingSec = std::max(m_hitStopRemainingSec - deltaSec, 0.0f);
	m_shakeRemainingSec = std::max(m_shakeRemainingSec - deltaSec, 0.0f);
	m_hurtFlashRemainingSec = std::max(m_hurtFlashRemainingSec - deltaSec, 0.0f);

	for (Spark& spark : m_sparks)
	{
		spark.ageSec += deltaSec;
	}
	m_sparks.erase(std::remove_if(m_sparks.begin(), m_sparks.end(),
		[](const Spark& spark) { return spark.ageSec >= spark.lifeSec; }), m_sparks.end());

	for (HitPopup& popup : m_popups)
	{
		popup.ageSec += deltaSec;
		popup.totalSec += deltaSec;
		popup.bounceSec += deltaSec;
		popup.position.y += popup.riseSpeed * deltaSec;
	}
	m_popups.erase(std::remove_if(m_popups.begin(), m_popups.end(),
		[](const HitPopup& popup) { return popup.ageSec >= popup.lifeSec; }), m_popups.end());

	// ボスの登場の演出の最中は、数字を出さない（演出の絵に数字がかぶっていた）。
	// ボスへの数字は、背の高いボスの上の HUD まで上がらないよう、胸の高さに出して上がる距離を半分にするので、ボスの位置を覚えておく
	const Enemy* bossBody = game.GetBossEnemy();
	m_isBossIntro = game.GetBoss().IsActive() && (game.GetBoss().GetState() == BossState::Intro);
	m_hasBoss = (bossBody != nullptr) && game.GetBoss().IsActive();
	m_bossPosition = m_hasBoss ? bossBody->GetPosition() : Vec2();

	// このフレームの出来事から、新しい演出を始める
	for (const GameEvent& event : game.GetEvents())
	{
		switch (event.kind)
		{
		case GameEventKind::RingHit:
			HitStop(HIT_STOP_RING_SEC);
			Shake(SHAKE_RING);
			AddSpark(event.position, HIT_HEIGHT, RING_SPARK_COLOR, 3.6f, random);
			AddPopup(event.position, POPUP_HEIGHT, event.value, RING_POPUP_TINT, 1.0f, POPUP_LIFE_SEC, random);
			break;

		case GameEventKind::BulletHit:
			// 弾と衝撃波で共通の出来事。大きいダメージ（衝撃波）は橙のふつうの大きさ、小さいダメージ（弾）は小さな水色の数字。
			// どちらも、同じ相手への続けてのダメージは 1 つの数字にまとめる
			AddSpark(event.position, HIT_HEIGHT, BULLET_SPARK_COLOR, 1.3f, random);
			if (event.value >= BIG_HIT_MIN_DAMAGE)
			{
				AddMergedPopup(event.position, event.value, SHOCKWAVE_POPUP_TINT, SHOCKWAVE_POPUP_SCALE, random);
			}
			else
			{
				AddMergedPopup(event.position, event.value, BULLET_POPUP_TINT, BULLET_POPUP_SCALE, random);
			}
			break;

		case GameEventKind::LightningStruck:
			Shake(SHAKE_RING);
			AddSpark(event.position, HIT_HEIGHT, LIGHTNING_SPARK_COLOR, 3.6f, random);
			AddMergedPopup(event.position, event.value, LIGHTNING_POPUP_TINT, LIGHTNING_POPUP_SCALE, random);
			break;

		case GameEventKind::EnemyKilled:
			// 倒した瞬間は、長めに止めて大きな星を出し、得点を飛び出させる
			HitStop(HIT_STOP_KILL_SEC);
			Shake(SHAKE_KILL);
			AddSpark(event.position, HIT_HEIGHT, KILL_SPARK_COLOR, 5.6f, random);
			AddPopup(event.position, POPUP_HEIGHT + 0.5f, event.value, SCORE_POPUP_TINT, 1.35f, POPUP_LIFE_SEC, random);
			break;

		case GameEventKind::PlayerHurt:
			HitStop(HIT_STOP_HURT_SEC);
			Shake(SHAKE_HURT);
			AddSpark(event.position, 1.0f, HURT_SPARK_COLOR, 4.4f, random);
			m_hurtFlashRemainingSec = HURT_FLASH_SEC;
			break;

		case GameEventKind::Dodged:
			// よけた瞬間。ゲームは止めない（よけた流れを切らないため）。水色の星と、入った得点だけ出す
			AddSpark(event.position, 1.0f, DODGE_SPARK_COLOR, 4.2f, random);
			AddPopup(event.position, POPUP_HEIGHT + 0.3f, event.value, DODGE_POPUP_TINT, 1.0f, POPUP_LIFE_SEC, random);
			break;

		case GameEventKind::ShardCollected:
			// 拾った数を、頭の上に小さく出す
			AddPopup(event.position, POPUP_HEIGHT, event.value, SCORE_POPUP_TINT, 0.8f, POPUP_LIFE_SEC, random);
			break;

		case GameEventKind::FusionStarted:
			// 合体の瞬間は、長めに止めて大きな星を出す
			HitStop(HIT_STOP_FUSION_SEC);
			AddSpark(event.position, 1.2f, KILL_SPARK_COLOR, 10.0f, random);
			break;

		case GameEventKind::BossBroken:
			HitStop(HIT_STOP_BREAK_SEC);
			AddSpark(event.position, 2.4f, RING_SPARK_COLOR, 8.0f, random);
			break;

		case GameEventKind::BossDefeated:
			HitStop(HIT_STOP_BOSS_DEFEAT_SEC);
			AddSpark(event.position, 2.4f, KILL_SPARK_COLOR, 11.0f, random);
			AddPopup(event.position, 4.0f, event.value, SCORE_POPUP_TINT, 2.0f, POPUP_LIFE_SEC, random);
			break;

		default:
			break;
		}
	}
}

void ImpactEffects::AddToWorld(RenderWorld& world, const Mesh* quad, const Camera& camera) const
{
	for (const Spark& spark : m_sparks)
	{
		// 出た瞬間は小さく強く、広がりながら消える
		const float progress = spark.ageSec / spark.lifeSec;
		const float size = spark.size * (0.55f + 0.75f * progress);
		const float remaining = 1.0f - progress;

		// 板は「面に垂直な軸」（板の Y 軸）で回してから、カメラへ向ける。同じ向きの星ばかりにならないようにするため
		const XMMATRIX matrix = XMMatrixRotationY(spark.rotationRad) * camera.MakeBillboard(spark.position, size, size);
		world.AddGlow(quad, matrix, spark.color, MaterialKind::GlowStar, remaining * remaining);
	}
}

void ImpactEffects::Shake(float amplitude)
{
	// 揺れている最中に小さい揺れが来ても、弱めない
	const float current = GetShakeAmplitude();
	if (amplitude >= current)
	{
		m_shakeAmplitude = amplitude;
		m_shakeRemainingSec = SHAKE_SEC;
	}
}

bool ImpactEffects::IsFreezingGame() const
{
	return m_hitStopRemainingSec > 0.0f;
}

float ImpactEffects::GetShakeAmplitude() const
{
	return m_shakeAmplitude * (m_shakeRemainingSec / SHAKE_SEC);
}

float ImpactEffects::GetHurtFlash() const
{
	return m_hurtFlashRemainingSec / HURT_FLASH_SEC;
}

const std::vector<HitPopup>& ImpactEffects::GetPopups() const
{
	return m_popups;
}

void ImpactEffects::HitStop(float durationSec)
{
	// 重ねて起きても足し合わせない（長いほうだけを使う）。足すと、敵をまとめて倒したときに長く止まりすぎる
	m_hitStopRemainingSec = std::max(m_hitStopRemainingSec, durationSec);
}

void ImpactEffects::AddSpark(const Vec2& position, float height, const XMFLOAT3& color, float size, Random& random)
{
	if (m_sparks.size() >= MAX_SPARK_COUNT)
	{
		m_sparks.erase(m_sparks.begin());
	}
	m_sparks.push_back({ XMFLOAT3(position.x, height, position.y), color, size, random.NextRange(0.0f, XM_PIDIV2), 0.0f, SPARK_LIFE_SEC });
}

// （出す場所を乱数でばらすのをやめたので、random は使わない。呼ぶ側を変えないよう、引数だけ残してある）
bool ImpactEffects::AddPopup(const Vec2& position, float height, int value, const XMFLOAT3& tint, float sizeScale, float lifeSec, Random& /*random*/)
{
	if (value <= 0 || m_isBossIntro)
	{
		return false;
	}
	if (m_popups.size() >= MAX_POPUP_COUNT)
	{
		// 小さい弾の数字が残っていれば、その中でいちばん古いものを捨てる。無ければ、いちばん古いものを捨てる
		const auto mergeable = std::find_if(m_popups.begin(), m_popups.end(), [](const HitPopup& popup) { return popup.isMergeable; });
		m_popups.erase((mergeable != m_popups.end()) ? mergeable : m_popups.begin());
	}

	// 出す場所は、相手の真上に固定し、続けて出た数字は画面の横へ 3 列に振り分ける（GameHud が lane を見て左右にずらす）。
	// 前は前後・上下にもばらしていたので、上から見るカメラでは数字が縦に積み重なって見えた
	HitPopup popup;
	// ボスへの数字は、胸の高さに出して、上がる速さを半分にする（背が高いので、頭の上に出すと画面の上の HUD まで上がった）
	const bool isOnBoss = m_hasBoss && ((position - m_bossPosition).Length() <= BOSS_MATCH_DISTANCE);
	popup.position = XMFLOAT3(position.x, isOnBoss ? BOSS_POPUP_HEIGHT : height, position.y);
	popup.lane = LANE_ORDER[m_nextLane];
	m_nextLane = (m_nextLane + 1) % LANE_COUNT;
	popup.value = value;
	popup.tint = tint;
	popup.sizeScale = sizeScale;
	popup.ageSec = 0.0f;
	popup.lifeSec = lifeSec;
	popup.source = position;
	popup.bounceStrength = 1.0f;
	popup.riseSpeed = POPUP_RISE_SPEED * (isOnBoss ? BOSS_RISE_RATIO : 1.0f);
	// リングと得点は金の数字のまま、それ以外（色を掛けるもの）は白い数字の画像を使う
	popup.isTinted = (tint.x != 1.0f || tint.y != 1.0f || tint.z != 1.0f);
	m_popups.push_back(popup);
	return true;
}

void ImpactEffects::AddMergedPopup(const Vec2& position, int value, const XMFLOAT3& tint, float sizeScale, Random& random)
{
	// 同じ相手に、少し前に当てた弾・衝撃波・雷の数字があれば、そこへ足す。位置はそのままで、少し弾ませて「増えた」と分かるようにする。
	// 種類がまざったときは、大きいほう（雷・衝撃波）の色と大きさにする
	for (HitPopup& popup : m_popups)
	{
		const Vec2 offset = popup.source - position;
		const bool isSameTarget = offset.Length() <= MERGE_DISTANCE;
		if (popup.isMergeable && isSameTarget && popup.ageSec <= MERGE_SEC && popup.totalSec <= MAX_MERGE_TOTAL_SEC)
		{
			popup.value += value;
			popup.source = position;
			popup.ageSec = 0.0f;
			popup.bounceSec = 0.0f;
			popup.bounceStrength = MERGE_BOUNCE_STRENGTH;
			if (sizeScale > popup.sizeScale)
			{
				popup.sizeScale = sizeScale;
				popup.tint = tint;
			}
			return;
		}
	}

	// 新しく出す（出さなかったとき＝ 0 以下・演出中は、何もしない）
	if (!AddPopup(position, POPUP_HEIGHT, value, tint, sizeScale, MERGED_POPUP_LIFE_SEC, random))
	{
		return;
	}
	const bool isOnBoss = m_hasBoss && ((position - m_bossPosition).Length() <= BOSS_MATCH_DISTANCE);
	m_popups.back().isMergeable = true;
	m_popups.back().riseSpeed = MERGED_POPUP_RISE_SPEED * (isOnBoss ? BOSS_RISE_RATIO : 1.0f);
}
