#include "scene/ImpactEffects.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace DirectX;

namespace
{
	// 火花の色（明るさ込み）
	const XMFLOAT3 RING_SPARK_COLOR(9.0f, 6.0f, 1.6f);
	// リングが当たった瞬間の十字の芯。RING_SPARK_COLOR はトーンマップで白黄色に飛んだので、金に見える明るさにする
	const XMFLOAT3 RING_HIT_CORE_COLOR(5.4f, 3.1f, 0.6f);
	constexpr float RING_HIT_CORE_SIZE = 2.2f;
	constexpr float RING_HIT_CORE_LIFE_SEC = 0.10f;
	const XMFLOAT3 BULLET_SPARK_COLOR(1.8f, 5.0f, 8.0f);
	const XMFLOAT3 LIGHTNING_SPARK_COLOR(5.0f, 7.5f, 12.0f);
	const XMFLOAT3 KILL_SPARK_COLOR(10.0f, 9.5f, 8.0f);
	const XMFLOAT3 HURT_SPARK_COLOR(10.0f, 1.2f, 0.8f);
	const XMFLOAT3 DODGE_SPARK_COLOR(2.2f, 8.5f, 10.0f);

	// 数字の色。色の役割（赤・橙 = 敵の攻撃だけ）に従い、自分の攻撃のダメージは「白〜金」の中で分ける
	// （出来事に、どちらの猫が当てたかが入っていないので、猫の色は使えない）。
	// リングとかけらは金の数字の画像をそのまま（白を掛ける）、それ以外は白い数字の画像に色を掛ける。
	// 得点（倒した・よけた）は、敵の上には出さず、SCORE へ飛ばす（AddScoreGain）
	const XMFLOAT3 RING_POPUP_TINT(1.0f, 1.0f, 1.0f);
	const XMFLOAT3 SCORE_POPUP_TINT(1.0f, 1.0f, 1.0f);
	const XMFLOAT3 LIGHTNING_POPUP_TINT(1.0f, 0.97f, 0.86f);
	const XMFLOAT3 SHOCKWAVE_POPUP_TINT(1.0f, 0.90f, 0.66f);
	const XMFLOAT3 BULLET_POPUP_TINT(0.74f, 0.76f, 0.82f);

	// 敵の頭の少し上（火花を出す高さ）と、数字を出す高さ。
	// 数字は、敵の HP の棒より上に出す（1.5 m だと、数字が HP の棒と重なって読めなかった）。
	// GameHud が数字の下端をこの高さにそろえ、上へだけ広げるので、いちばん大きい敵（HP の棒が 1.6 m）より少し上にする（2.1 → 1.85）。
	// 2.1 m では、数字が敵から離れすぎて、どの敵の数字か分かりにくかった
	constexpr float HIT_HEIGHT = 0.8f;
	// 拾った玉の光が飛び立つ高さ（玉の浮いている高さあたり）
	constexpr float ORB_GAIN_HEIGHT = 0.5f;
	constexpr float POPUP_HEIGHT = 1.85f;
}

void ImpactEffects::Update(const Game& game, float deltaSec, Random& random)
{
	// 進行中の演出を進める。ゲームが止まっている間も、演出は本当の時間で進める（止まったまま固まって見えないように）
	// スローは「止まりが明けてから」数える（止まっている間に戻りきってしまわないように）
	const bool wasFreezing = (m_hitStopRemainingSec > 0.0f);
	m_hitStopRemainingSec = std::max(m_hitStopRemainingSec - deltaSec, 0.0f);
	if (m_isSlowPending && !wasFreezing)
	{
		m_slowElapsedSec += deltaSec;
		if (m_slowElapsedSec >= m_slowRecoverSec)
		{
			m_isSlowPending = false;
		}
	}
	// ゆれは止まりの間も進める（止まった絵の上でゆれが続くと、衝撃が「重い」と感じる）
	m_shakeClockSec += deltaSec;
	m_shakeTrauma = std::max(m_shakeTrauma - SHAKE_TRAUMA_DECAY_PER_SEC * deltaSec, 0.0f);
	m_grantedStops.erase(std::remove_if(m_grantedStops.begin(), m_grantedStops.end(),
		[this](const GrantedStop& stop) { return m_shakeClockSec - stop.clockSec >= HIT_STOP_BUDGET_WINDOW_SEC; }), m_grantedStops.end());
	for (MultiKillMark& mark : m_multiKillMarks)
	{
		mark.ageSec += deltaSec;
	}
	m_multiKillMarks.erase(std::remove_if(m_multiKillMarks.begin(), m_multiKillMarks.end(),
		[](const MultiKillMark& mark) { return mark.ageSec >= MULTI_KILL_MARK_SEC; }), m_multiKillMarks.end());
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
		// 上へ流れるのは、画面のピクセルで GameHud が動かす（ボスの数字も、ふつうの数字も、同じ速さで流れて見えるように）
	}
	m_popups.erase(std::remove_if(m_popups.begin(), m_popups.end(),
		[](const HitPopup& popup) { return popup.ageSec >= popup.lifeSec; }), m_popups.end());

	// 得点の光と「+100」も、本当の時間で進める
	for (ScoreGain& gain : m_scoreGains)
	{
		gain.ageSec += deltaSec;
	}
	m_scoreGains.erase(std::remove_if(m_scoreGains.begin(), m_scoreGains.end(),
		[](const ScoreGain& gain) { return gain.ageSec >= SCORE_FLY_SEC + SCORE_SHOW_SEC; }), m_scoreGains.end());

	// 玉の光：着いたら、行き先の板を光らせて消す
	m_expBarFlashRemainingSec = std::max(m_expBarFlashRemainingSec - deltaSec, 0.0f);
	m_levelUpFlashRemainingSec = std::max(m_levelUpFlashRemainingSec - deltaSec, 0.0f);
	m_healFlashRemainingSec = std::max(m_healFlashRemainingSec - deltaSec, 0.0f);
	for (OrbGain& gain : m_orbGains)
	{
		gain.ageSec += deltaSec;
		if (gain.ageSec >= ORB_FLY_SEC)
		{
			if (gain.isHeal)
			{
				m_healFlashRemainingSec = HEAL_FLASH_SEC;
			}
			else
			{
				m_expBarFlashRemainingSec = EXP_BAR_FLASH_SEC;
			}
		}
	}
	m_orbGains.erase(std::remove_if(m_orbGains.begin(), m_orbGains.end(),
		[](const OrbGain& gain) { return gain.ageSec >= ORB_FLY_SEC; }), m_orbGains.end());

	// ボスの登場の演出の最中は、数字を出さない（演出の絵に数字がかぶっていた）。
	// ボスへの数字は、背の高いボスの上の HUD まで上がらないよう、胸の高さに出して上がる距離を半分にするので、ボスの位置を覚えておく
	const Enemy* bossBody = game.GetBossEnemy();
	m_isBossIntro = game.GetBoss().IsActive() && (game.GetBoss().GetState() == BossState::Intro);
	m_hasBoss = (bossBody != nullptr) && game.GetBoss().IsActive();
	m_bossPosition = m_hasBoss ? bossBody->GetPosition() : Vec2();

	// 同じフレームの串刺し（MultiKill）の、いちばん大きい数。同じフレームに倒れた敵は、まとめて「大」の段にする
	int frameMultiKill = 0;
	for (const GameEvent& event : game.GetEvents())
	{
		if (event.kind == GameEventKind::MultiKill)
		{
			frameMultiKill = std::max(frameMultiKill, event.value);
		}
	}

	// 同じフレームの雷（1 回のはさみ雷で、何体にも落ちる）のダメージを合計して、数字は 1 つにまとめる。
	// （10 回目：同じ「45」が 4 つ並んで、雷がどの倒し方より目立っていた）。場所は、雷が落ちた所のまん中
	int lightningTotal = 0;
	int lightningCount = 0;
	Vec2 lightningCenter;
	for (const GameEvent& event : game.GetEvents())
	{
		if (event.kind == GameEventKind::LightningStruck && event.value > 0)
		{
			lightningTotal += event.value;
			lightningCenter = lightningCenter + event.position;
			lightningCount++;
		}
	}
	if (lightningCount > 0)
	{
		lightningCenter = lightningCenter * (1.0f / static_cast<float>(lightningCount));
		AddMergedPopup(lightningCenter, lightningTotal, LIGHTNING_POPUP_TINT, LIGHTNING_POPUP_SCALE, true, MERGE_GROUP_SKILL, SKILL_POPUP_LIFE_SEC, random);
	}

	// このフレームの出来事から、新しい演出を始める
	for (const GameEvent& event : game.GetEvents())
	{
		switch (event.kind)
		{
		case GameEventKind::RingHit:
			HitStop(HIT_STOP_RING_SEC);
			AddTrauma(TRAUMA_RING);
			// 十字の芯は「小さく・鋭く・一瞬」（直径 3.6 → 2.2 m、寿命 0.2 → 0.1 秒、白黄色 → 金）。大きく白い十字が、白猫をおおっていた
			AddSpark(event.position, HIT_HEIGHT, RING_HIT_CORE_COLOR, RING_HIT_CORE_SIZE, random, RING_HIT_CORE_LIFE_SEC);
			// タイミング打ちで強くなった片道の命中は、数字も大きくする（強くなったのが数字でも分かるように）
			AddMergedPopup(event.position, event.value, RING_POPUP_TINT, RING_POPUP_SCALE * (game.IsRingBoosted() ? BOOSTED_RING_POPUP_SCALE : 1.0f),
				true, MERGE_GROUP_RING, RING_POPUP_LIFE_SEC, random);
			break;

		case GameEventKind::BulletHit:
			// 弾と衝撃波で共通の出来事。大きいダメージ（衝撃波）は淡い金のふつうの大きさ、小さいダメージ（弾）は小さな目立たない灰白の数字。
			// どちらも、同じ相手への続けてのダメージは 1 つの数字にまとめる
			// 弾の光も同じ考えで、短く（寿命 0.2 → 0.1 秒）
			AddSpark(event.position, HIT_HEIGHT, BULLET_SPARK_COLOR, 1.3f, random, RING_HIT_CORE_LIFE_SEC);
			if (event.value >= BIG_HIT_MIN_DAMAGE)
			{
				AddMergedPopup(event.position, event.value, SHOCKWAVE_POPUP_TINT, SHOCKWAVE_POPUP_SCALE, false, MERGE_GROUP_SKILL, SKILL_POPUP_LIFE_SEC, random);
			}
			else
			{
				AddMergedPopup(event.position, event.value, BULLET_POPUP_TINT, BULLET_POPUP_SCALE, false, MERGE_GROUP_SKILL, BULLET_POPUP_LIFE_SEC, random);
			}
			break;

		case GameEventKind::LightningStruck:
			AddTrauma(TRAUMA_RING);
			AddSpark(event.position, HIT_HEIGHT, LIGHTNING_SPARK_COLOR, 3.6f, random);
			// 数字は、上でこのフレームの雷の分を 1 つにまとめて出した
			break;

		case GameEventKind::EnemyKilled:
		{
			// 倒した瞬間：段に合わせて止め・ゆらし（大はスローも）、白〜金の星形の閃光を一瞬だけ出す。
			// 体が白くふくらんで震えるのと、止まりが明けてはじけるのは GameView。得点の光は、はじける瞬間に飛び立つ
			const KillTier tier = ClassifyKill(game, event, frameMultiKill);
			StartKillImpact(tier);
			if (tier != KillTier::None)
			{
				const bool isBig = (tier != KillTier::Small);
				// 串刺しは、数が増えるほど閃光を大きく（×2 で 1.15 倍、×3 で 1.3 倍…）
				const float multiScale = 1.0f + 0.15f * static_cast<float>(std::max(frameMultiKill - 1, 0));
				AddSpark(event.position, HIT_HEIGHT, KILL_SPARK_COLOR, (isBig ? KILL_FLASH_BIG_SIZE : KILL_FLASH_SMALL_SIZE) * multiScale, random,
					isBig ? KILL_FLASH_BIG_LIFE_SEC : KILL_FLASH_SMALL_LIFE_SEC);
			}
			AddScoreGain(event.position, HIT_HEIGHT, event.value, std::max(m_hitStopRemainingSec, KILL_MIN_BURST_DELAY_SEC));
			break;
		}

		case GameEventKind::MultiKill:
		{
			// 串刺し：倒れた所に「×2」「×3」を小さく金で出す。同じ片道で続けて出たら、新しく出さずに数を増やして、そこへ動かす
			const XMFLOAT3 position(event.position.x, MULTI_KILL_MARK_HEIGHT, event.position.y);
			const auto recent = std::find_if(m_multiKillMarks.begin(), m_multiKillMarks.end(),
				[](const MultiKillMark& mark) { return mark.ageSec < MULTI_KILL_MERGE_SEC; });
			if (recent != m_multiKillMarks.end())
			{
				recent->count = std::max(recent->count, event.value);
				recent->position = position;
				recent->ageSec = 0.0f;
			}
			else
			{
				m_multiKillMarks.push_back({ position, event.value, 0.0f });
			}
			break;
		}

		case GameEventKind::PlayerHurt:
			// 2 体が同時に食らったとき（HP が 2 回分減った）は、ゆれを一段強くし、もう 1 体の所にも赤い星を出す。止まる長さは変えない
			m_hurtAmount = std::max(event.value, 1);
			m_isDoubleHurt = IsDoubleHurtEvent(game, event);
			HitStop(HIT_STOP_HURT_SEC);
			AddTrauma(m_isDoubleHurt ? TRAUMA_DOUBLE_HURT : TRAUMA_HURT);
			AddSpark(event.position, 1.0f, HURT_SPARK_COLOR, 4.4f, random);
			if (m_isDoubleHurt)
			{
				for (int i = 0; i < Game::PLAYER_COUNT; i++)
				{
					const Vec2 catPosition = game.GetPlayer(i).position;
					if (Vec2::Distance(catPosition, event.position) > Game::PLAYER_RADIUS)
					{
						AddSpark(catPosition, 1.0f, HURT_SPARK_COLOR, 4.4f, random);
					}
				}
			}
			m_hurtFlashRemainingSec = HURT_FLASH_SEC;
			break;

		case GameEventKind::Dodged:
			// よけた瞬間。ゲームは止めない（よけた流れを切らないため）。水色の星と、入った得点だけ出す
			AddSpark(event.position, 1.0f, DODGE_SPARK_COLOR, 4.2f, random);
			AddScoreGain(event.position, 1.0f, event.value);
			break;

		case GameEventKind::OrbCollected:
			// 拾った玉の光を、行き先（経験値の棒・HP の板）へ飛ばす。多すぎるときは、いちばん古い光を着いたことにする
			if (m_orbGains.size() >= MAX_ORB_GAIN_COUNT)
			{
				m_orbGains.erase(m_orbGains.begin());
			}
			m_orbGains.push_back({ XMFLOAT3(event.position.x, ORB_GAIN_HEIGHT, event.position.y), event.detail != 0, 0.0f });
			break;

		case GameEventKind::LevelUp:
			m_levelUpFlashRemainingSec = LEVEL_UP_FLASH_SEC;
			// 選ぶ画面の「あと n 回でボス」に使う（何レベル目の強化を選ぶのか）
			m_choosingUpgradeLevel = event.value;
			break;

		case GameEventKind::ShardCollected:
			// 拾った数を、頭の上に小さく出す
			// 拾った数は、頭の上には出さない（「1」「2」とだけ出ても、何の数字か初見では分からなかった。数は、画面の下の合体ゲージのひし形で分かる）
			break;

		case GameEventKind::FusionStarted:
			// 合体の瞬間は、長めに止めて大きな星を出す
			HitStop(HIT_STOP_FUSION_SEC);
			AddSpark(event.position, 1.2f, KILL_SPARK_COLOR, 10.0f, random);
			break;

		case GameEventKind::BossBroken:
			// 特大：止まり・ゆれ・スローを、倒したときと同じ仕組みで強くする
			StartKillImpact(KillTier::Huge);
			// 大きな金の星は、ヒットストップ（0.16 秒）の前半だけで消す（0.2 秒かけて広がると、止まっている間ずっとボスの体を白っぽい金でおおった）
			AddSpark(event.position, 2.4f, RING_SPARK_COLOR, 8.0f, random, BREAK_SPARK_LIFE_SEC);
			break;

		case GameEventKind::BossDefeated:
			// 1 回きりの出来事なので、止まりの上限の外で長く止める
			m_hitStopRemainingSec = std::max(m_hitStopRemainingSec, HIT_STOP_BOSS_DEFEAT_SEC);
			AddTrauma(TRAUMA_HUGE);
			StartSlow(SLOW_DEFEAT_SCALE, SLOW_DEFEAT_RECOVER_SEC);
			AddSpark(event.position, 2.4f, KILL_SPARK_COLOR, 11.0f, random);
			AddScoreGain(event.position, 2.4f, event.value);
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
	// 揺れ幅（m）を、ゆれの強さに直す（ずれ = 強さの 2 乗 × いちばん大きなずれ）
	AddTrauma(std::sqrt(std::clamp(amplitude / SHAKE_MAX_OFFSET, 0.0f, 1.0f)));
}

void ImpactEffects::AddTrauma(float amount)
{
	// 揺れている最中に小さいゆれが来ても、弱めない。重なったら少しだけ強くする（足しすぎると、続けて倒したときに強く揺れ続ける）
	constexpr float STACK_RATIO = 0.25f;
	m_shakeTrauma = std::min(std::max(m_shakeTrauma, amount) + std::min(m_shakeTrauma, amount) * STACK_RATIO, 1.0f);
}

void ImpactEffects::StartSlow(float startScale, float recoverSec)
{
	// 今のスローより遅く始まるもの（大きな出来事）だけ、置きかえる
	if (m_isSlowPending && GetGameTimeScale() <= startScale)
	{
		return;
	}
	m_slowStartScale = startScale;
	m_slowRecoverSec = recoverSec;
	m_slowElapsedSec = 0.0f;
	m_isSlowPending = true;
}

float ImpactEffects::GetKillStopSec(KillTier tier)
{
	switch (tier)
	{
	case KillTier::Small:	return HIT_STOP_SMALL_KILL_SEC;
	case KillTier::Big:		return HIT_STOP_BIG_KILL_SEC;
	case KillTier::Huge:	return HIT_STOP_BREAK_SEC;
	default:				return 0.0f;
	}
}

void ImpactEffects::StartKillImpact(KillTier tier)
{
	switch (tier)
	{
	case KillTier::Small:
		HitStop(HIT_STOP_SMALL_KILL_SEC);
		AddTrauma(TRAUMA_SMALL_KILL);
		break;
	case KillTier::Big:
		HitStop(HIT_STOP_BIG_KILL_SEC);
		AddTrauma(TRAUMA_BIG_KILL);
		StartSlow(SLOW_BIG_SCALE, SLOW_BIG_RECOVER_SEC);
		break;
	case KillTier::Huge:
		HitStop(HIT_STOP_BREAK_SEC);
		AddTrauma(TRAUMA_HUGE);
		StartSlow(SLOW_BREAK_SCALE, SLOW_BREAK_RECOVER_SEC);
		break;
	default:
		break;
	}
}

KillTier ImpactEffects::ClassifyKill(const Game& game, const GameEvent& event, int frameMultiKill)
{
	// 得点 0 は「ボスの前に退いた」だけ。倒していないので、止めない
	if (event.kind != GameEventKind::EnemyKilled || event.value <= 0)
	{
		return KillTier::None;
	}
	if (frameMultiKill >= 2)
	{
		return KillTier::Big;
	}
	// 出来事は敵の足元の位置を持っているので、同じ場所で倒れかけている敵の種類を見る（敵には、出来事から引ける番号が無い）
	constexpr float SAME_PLACE = 0.01f;
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying() && (enemy.GetPosition() - event.position).Length() < SAME_PLACE)
		{
			const EnemyKind kind = enemy.GetKind();
			return (kind == EnemyKind::Tank || kind == EnemyKind::Turret) ? KillTier::Big : KillTier::Small;
		}
	}
	return KillTier::Small;
}

bool ImpactEffects::IsFreezingGame() const
{
	return m_hitStopRemainingSec > 0.0f;
}

float ImpactEffects::GetHitStopRemainingSec() const
{
	return m_hitStopRemainingSec;
}

float ImpactEffects::GetGameTimeScale() const
{
	if (!m_isSlowPending)
	{
		return 1.0f;
	}
	// 始めの速さから 1 倍へ、なめらか（最初と最後がゆるやか）に戻す
	const float t = std::clamp(m_slowElapsedSec / std::max(m_slowRecoverSec, 0.001f), 0.0f, 1.0f);
	const float eased = t * t * (3.0f - 2.0f * t);
	return m_slowStartScale + (1.0f - m_slowStartScale) * eased;
}

float ImpactEffects::GetShakeTrauma() const
{
	return m_shakeTrauma;
}

XMFLOAT2 ImpactEffects::GetShakeOffset() const
{
	if (m_shakeTrauma <= 0.0f)
	{
		return XMFLOAT2(0.0f, 0.0f);
	}
	// 横と縦で別の波（seed）を使う。ずれは強さの 2 乗に比べるので、強いゆれは大きく、弱いゆれはすぐ目立たなくなる
	const float amount = m_shakeTrauma * m_shakeTrauma * SHAKE_MAX_OFFSET;
	const float noiseTime = m_shakeClockSec * SHAKE_NOISE_FREQUENCY;
	return XMFLOAT2(amount * PerlinNoise1D(noiseTime, 1), amount * PerlinNoise1D(noiseTime, 2));
}

float ImpactEffects::PerlinNoise1D(float x, int seed)
{
	// 整数の格子点ごとに、決まった傾き（-1～1）を置き、間を 5 次のなめらかな曲線でつなぐ（Ken Perlin の改良版と同じ曲線）。
	// 格子点ではちょうど 0、間では隣の 2 点の傾きから出した値が、なめらかにつながる
	const float cell = std::floor(x);
	const float t = x - cell;
	const auto gradient = [seed](int point)
	{
		// 整数をかき混ぜて 0～1 の値にする（決まった値になるので、毎回同じ波になる）
		uint32_t hash = static_cast<uint32_t>(point) * 374761393u + static_cast<uint32_t>(seed) * 668265263u;
		hash = (hash ^ (hash >> 13)) * 1274126177u;
		hash ^= hash >> 16;
		return static_cast<float>(hash & 0xFFFFu) / 65535.0f * 2.0f - 1.0f;
	};
	const int point = static_cast<int>(cell);
	const float from = gradient(point) * t;
	const float to = gradient(point + 1) * (t - 1.0f);
	const float fade = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
	// 1 次元のパーリンノイズは、だいたい -0.5～0.5 に収まるので、2 倍して -1～1 にそろえる
	return std::clamp((from + (to - from) * fade) * 2.0f, -1.0f, 1.0f);
}

const std::vector<MultiKillMark>& ImpactEffects::GetMultiKillMarks() const
{
	return m_multiKillMarks;
}

const std::vector<OrbGain>& ImpactEffects::GetOrbGains() const
{
	return m_orbGains;
}

float ImpactEffects::GetExpBarFlash() const
{
	return m_expBarFlashRemainingSec / EXP_BAR_FLASH_SEC;
}

float ImpactEffects::GetLevelUpFlash() const
{
	return m_levelUpFlashRemainingSec / LEVEL_UP_FLASH_SEC;
}

float ImpactEffects::GetHealFlash() const
{
	return m_healFlashRemainingSec / HEAL_FLASH_SEC;
}

int ImpactEffects::GetChoosingUpgradeLevel() const
{
	return m_choosingUpgradeLevel;
}

float ImpactEffects::GetHurtFlash() const
{
	return m_hurtFlashRemainingSec / HURT_FLASH_SEC;
}

float ImpactEffects::GetHurtEdge() const
{
	// HP の板のゆれと同じ時計を使い、最初の HURT_EDGE_SEC 秒だけ 1 → 0 に減らす
	const float elapsedSec = HURT_FLASH_SEC - m_hurtFlashRemainingSec;
	return std::max(1.0f - elapsedSec / HURT_EDGE_SEC, 0.0f) * ((m_hurtFlashRemainingSec > 0.0f) ? 1.0f : 0.0f);
}

int ImpactEffects::GetHurtAmount() const
{
	return m_hurtAmount;
}

bool ImpactEffects::IsDoubleHurt() const
{
	return m_isDoubleHurt;
}

bool ImpactEffects::IsDoubleHurtEvent(const Game& game, const GameEvent& event)
{
	// 2 回分 = 1 回分（雑魚の敵の攻撃は 1）の 2 倍
	constexpr int DOUBLE_HURT_MIN_VALUE = 2;
	if (event.kind != GameEventKind::PlayerHurt || event.value < DOUBLE_HURT_MIN_VALUE)
	{
		return false;
	}
	if (event.detail < HurtDetail::BOSS_ATTACK_BASE)
	{
		return true;
	}
	// ボスの攻撃：2 体ともが、この瞬間に食らった（食らってからの秒が 0 に戻った）ときだけ
	constexpr float JUST_HURT_SEC = 0.0001f;
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		if (game.GetPlayer(i).hurtElapsedSec > JUST_HURT_SEC)
		{
			return false;
		}
	}
	return true;
}

const std::vector<HitPopup>& ImpactEffects::GetPopups() const
{
	return m_popups;
}

void ImpactEffects::HitStop(float durationSec)
{
	// 重ねて起きても足し合わせない（長いほうだけを使う）。足すと、敵をまとめて倒したときに長く止まりすぎる。
	// さらに、直近 1 秒に止めた時間の合計が HIT_STOP_BUDGET_SEC を超えないよう、延ばす分を削る（続けて倒しても、止まってばかりにならない）
	const float extendSec = std::max(durationSec - m_hitStopRemainingSec, 0.0f);
	if (extendSec <= 0.0f)
	{
		return;
	}
	float usedSec = 0.0f;
	for (const GrantedStop& stop : m_grantedStops)
	{
		usedSec += stop.durationSec;
	}
	const float grantedSec = std::min(extendSec, std::max(HIT_STOP_BUDGET_SEC - usedSec, 0.0f));
	if (grantedSec <= 0.0f)
	{
		return;
	}
	m_hitStopRemainingSec += grantedSec;
	m_grantedStops.push_back({ m_shakeClockSec, grantedSec });
}

void ImpactEffects::AddSpark(const Vec2& position, float height, const XMFLOAT3& color, float size, Random& random, float lifeSec)
{
	if (m_sparks.size() >= MAX_SPARK_COUNT)
	{
		m_sparks.erase(m_sparks.begin());
	}
	m_sparks.push_back({ XMFLOAT3(position.x, height, position.y), color, size, random.NextRange(0.0f, XM_PIDIV2), 0.0f, lifeSec });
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
		const auto mergeable = std::find_if(m_popups.begin(), m_popups.end(), [](const HitPopup& popup) { return popup.isMergeable && !popup.isBig; });
		m_popups.erase((mergeable != m_popups.end()) ? mergeable : m_popups.begin());
	}

	// 出す場所は、相手の真上に固定し、続けて出た数字は画面の横へ 3 列に振り分ける（GameHud が lane を見て左右にずらす）。
	// 前は前後・上下にもばらしていたので、上から見るカメラでは数字が縦に積み重なって見えた
	HitPopup popup;
	// ボスへの数字は、胸の高さに出して、上がる速さを半分にする（背が高いので、頭の上に出すと画面の上の HUD まで上がった）
	const bool isOnBoss = m_hasBoss && ((position - m_bossPosition).Length() <= BOSS_MATCH_DISTANCE);
	popup.position = XMFLOAT3(position.x, isOnBoss ? BOSS_POPUP_HEIGHT : height, position.y);
	popup.lane = ChooseLane(position);
	popup.value = value;
	popup.tint = tint;
	popup.sizeScale = sizeScale;
	popup.ageSec = 0.0f;
	popup.lifeSec = lifeSec;
	popup.source = position;
	popup.bounceStrength = 1.0f;
	popup.popStartScale = POP_START_SCALE;
	popup.isOnBoss = isOnBoss;
	// リングとかけらは金の数字のまま、それ以外（色を掛けるもの）は白い数字の画像を使う
	popup.isTinted = (tint.x != 1.0f || tint.y != 1.0f || tint.z != 1.0f);
	m_popups.push_back(popup);
	return true;
}

int ImpactEffects::ChooseLane(const Vec2& position)
{
	// 同じ相手に今出ている数字が使っていない列を選ぶ。
	// 前は、出た順に 3 列を回すだけだったので、ほかの相手の数字を間にはさむと、同じ相手のリングの数字と弾の数字が同じ列に重なって読めなかった
	for (int i = 0; i < LANE_COUNT; ++i)
	{
		const int lane = LANE_ORDER[i];
		const bool isUsed = std::any_of(m_popups.begin(), m_popups.end(), [&](const HitPopup& popup)
		{
			return (popup.lane == lane) && ((popup.source - position).Length() <= LANE_SHARE_DISTANCE);
		});
		if (!isUsed)
		{
			return lane;
		}
	}

	// 3 列とも使われていたら、順番に回す
	const int lane = LANE_ORDER[m_nextLane];
	m_nextLane = (m_nextLane + 1) % LANE_COUNT;
	return lane;
}

void ImpactEffects::AddScoreGain(const Vec2& position, float height, int value, float delaySec)
{
	// 演出中（ボスの登場）でも得点は入らないが、0 以下は飛ばさない
	if (value <= 0)
	{
		return;
	}
	if (m_scoreGains.size() >= MAX_SCORE_GAIN_COUNT)
	{
		// あふれたら、もう着いたもの（「+100」と出しているだけ）から先に捨てる。
		// まだ飛んでいるものを捨てると、その分が SCORE の数字に、光なしで突然足される（GameHud は、飛んでいる分を引いて表示している）。
		// 全部まだ飛んでいるなら、いちばん古いものの得点を、次に古いものへ足してから捨てる（合計は変えない）
		const auto arrived = std::find_if(m_scoreGains.begin(), m_scoreGains.end(), [](const ScoreGain& gain) { return gain.ageSec >= SCORE_FLY_SEC; });
		if (arrived != m_scoreGains.end())
		{
			m_scoreGains.erase(arrived);
		}
		else
		{
			m_scoreGains[1].value += m_scoreGains[0].value;
			m_scoreGains.erase(m_scoreGains.begin());
		}
	}
	m_scoreGains.push_back({ XMFLOAT3(position.x, height, position.y), value, -delaySec });
}

const std::vector<ScoreGain>& ImpactEffects::GetScoreGains() const
{
	return m_scoreGains;
}

void ImpactEffects::AddMergedPopup(const Vec2& position, int value, const XMFLOAT3& tint, float sizeScale, bool isBig, int mergeGroup, float lifeSec, Random& random)
{
	// 同じ相手に、少し前に当てた同じ仲間の数字があれば、そこへ足す。位置はそのままで、少し弾ませて「増えた」と分かるようにする。
	// 種類がまざったときは、大きいほう（雷・衝撃波）の色と大きさにする
	for (HitPopup& popup : m_popups)
	{
		const Vec2 offset = popup.source - position;
		const bool isSameTarget = offset.Length() <= MERGE_DISTANCE;
		// 前の数字がまだ見えている間なら足す（消えかけの数字の横に、新しい数字が並ばないように）
		if (popup.isMergeable && popup.mergeGroup == mergeGroup && isSameTarget && popup.ageSec < popup.lifeSec && popup.totalSec <= MAX_MERGE_TOTAL_SEC)
		{
			popup.value += value;
			popup.source = position;
			popup.ageSec = 0.0f;
			// 長く出す種類（雷・衝撃波）が足されたら、長いほうの寿命にする
			popup.lifeSec = std::max(popup.lifeSec, lifeSec);
			popup.bounceSec = 0.0f;
			popup.bounceStrength = MERGE_BOUNCE_STRENGTH;
			if (sizeScale > popup.sizeScale)
			{
				popup.sizeScale = sizeScale;
				popup.tint = tint;
				popup.isTinted = (tint.x != 1.0f || tint.y != 1.0f || tint.z != 1.0f);
			}
			popup.isBig = popup.isBig || isBig;
			popup.popStartScale = popup.isBig ? BIG_POP_START_SCALE : POP_START_SCALE;
			return;
		}
	}

	// 新しく出す（出さなかったとき＝ 0 以下・演出中は、何もしない）
	if (!AddPopup(position, POPUP_HEIGHT, value, tint, sizeScale, lifeSec, random))
	{
		return;
	}
	HitPopup& added = m_popups.back();
	added.isMergeable = true;
	added.mergeGroup = mergeGroup;
	added.isBig = isBig;
	added.popStartScale = isBig ? BIG_POP_START_SCALE : POP_START_SCALE;
}
