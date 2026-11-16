#include "scene/BossView.h"
#include <algorithm>
#include <cmath>
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

namespace
{
	// 予告の色。危ない所は赤、ギミックは「何をすればよいか」が色で分かるように変える
	const XMFLOAT3 DANGER_COLOR(8.0f, 1.6f, 0.15f);
	const XMFLOAT3 STACK_COLOR(7.5f, 5.5f, 1.0f);	// 集合：金色（リングと同じ色＝2体で1つ）
	const XMFLOAT3 SPREAD_COLOR(7.0f, 1.0f, 5.5f);	// 散開：赤紫
	const XMFLOAT3 CLEARED_COLOR(2.5f, 7.0f, 6.0f);	// ギミックをこなせたときの光

	// 色あわせの円の色。GameView の、猫の足元の目印と同じ色にしてある（黒猫＝紫、白猫＝水色）
	const XMFLOAT3 TOWER_COLORS[Game::PLAYER_COUNT] =
	{
		XMFLOAT3(2.6f, 0.9f, 5.2f),
		XMFLOAT3(0.7f, 3.2f, 5.0f),
	};

	const XMFLOAT3 EYE_COLOR(1.0f, 0.10f, 0.05f);
	const XMFLOAT3 EYE_GLOW(5.0f, 0.5f, 0.25f);
	const XMFLOAT3 GOLD_COLOR(1.00f, 0.72f, 0.28f);
	const XMFLOAT3 GOLD_GLOW(0.16f, 0.10f, 0.02f);
	const XMFLOAT3 AURA_COLOR(8.0f, 1.6f, 0.5f);

	// 宝石とぬれた鼻の、自分で光る強さ（頂点の色が掛かる）。夜の舞台でも色が沈まないように
	const XMFLOAT3 GEM_GLOW(0.9f, 0.9f, 0.9f);
	const XMFLOAT3 NOSE_GLOW(0.10f, 0.10f, 0.10f);

	// 腕を何もしていないときの角度。肩がおなかの丸みの内側にあるので、真下に下ろすと手がおなかに埋まる。
	// 前へ約 35 度・外へ約 6 度出して、手をおなかの前に構えた形にする
	constexpr float REST_ARM_PITCH = -0.61f;
	constexpr float REST_ARM_SPREAD = 0.10f;

	// 攻撃を出した直後の動きの配分。最初のこの割合で一気に振り抜き、後半でゆっくり元の姿勢へ戻る
	constexpr float STRIKE_RATIO = 0.22f;

	// なぐるときに、腕を外へ開く角度
	constexpr float PUNCH_ARM_SPREAD = 0.45f;
	constexpr float SETTLE_START_RATIO = 0.45f;

	// 毛の材質の「模様の繰り返し」に入れる値。Mesh.hlsl の BOSS_FUR_STYLE_THRESHOLD（1.5）以上で、ボスだけの毛の描き方になる
	constexpr float BOSS_FUR_STYLE = 2.0f;

	// 頭（目・冠・鼻も）を置くときの拡大率。遊ぶときの斜め上のカメラから、顔の向きと何の生き物かが読めるように大きくする。
	// 模型の側で大きくすると、首の玉・目・冠・鼻の位置をすべて作り直すことになるので、置くときに拡大する
	constexpr float HEAD_SCALE = 1.25f;

	// 0→1 へ、最初と最後がゆるやかな S 字で進むカーブ
	float Ease(float t)
	{
		const float clamped = std::clamp(t, 0.0f, 1.0f);
		return clamped * clamped * (3.0f - 2.0f * clamped);
	}

	float Lerp(float from, float to, float t)
	{
		return from + (to - from) * t;
	}

	// 攻撃を出した直後の値。構えの値（windup）から振り抜いた値（strike）へ一気に動き、その後ふだんの値（rest）へ戻る
	float Swing(float windup, float strike, float rest, float progress)
	{
		const float struck = Lerp(windup, strike, Ease(progress / STRIKE_RATIO));
		return Lerp(struck, rest, Ease((progress - SETTLE_START_RATIO) / (1.0f - SETTLE_START_RATIO)));
	}

	// 向き（地面の上）から、Y 軸まわりの回転角を出す。0 のとき奥（+Z）を向く
	float YawFromDirection(const Vec2& direction)
	{
		return std::atan2(direction.x, direction.y);
	}
}

bool BossView::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_body.sfm", m_body);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_head.sfm", m_head);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_eyes.sfm", m_eyes);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_crown.sfm", m_crown);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_cape.sfm", m_cape);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_regalia.sfm", m_regalia);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_regalia_gems.sfm", m_regaliaGems);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_crown_gems.sfm", m_crownGems);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_nose.sfm", m_nose);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_arm_right.sfm", m_arms[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_arm_left.sfm", m_arms[1]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/rat_tail_segment.sfm", m_tailSegment);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cheese.sfm", m_cheese);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);
	return isCreated;
}

void BossView::Update(const Game& game, float deltaSec, ParticleSystem& particles, Random& random)
{
	m_timeSec += deltaSec;

	const Boss& boss = game.GetBoss();
	if (!boss.IsActive())
	{
		m_zoneFlashes.clear();
		m_isYawSnapped = false;
		return;
	}

	// 体の向きを、Boss の向きへなめらかに近づける。角度は1周でつながっているので、近いほうの回り方を選ぶ
	const float targetYaw = YawFromDirection(boss.GetFacing());
	if (!m_isYawSnapped)
	{
		m_yawRad = targetYaw;
		m_isYawSnapped = true;
	}
	float difference = targetYaw - m_yawRad;
	while (difference > XM_PI) { difference -= XM_2PI; }
	while (difference < -XM_PI) { difference += XM_2PI; }
	m_yawRad += difference * (1.0f - std::exp(-YAW_FOLLOW_SPEED * deltaSec));

	for (ZoneFlash& flash : m_zoneFlashes)
	{
		flash.ageSec += deltaSec;
	}
	m_zoneFlashes.erase(std::remove_if(m_zoneFlashes.begin(), m_zoneFlashes.end(),
		[](const ZoneFlash& flash) { return flash.ageSec >= ZONE_FLASH_SEC; }), m_zoneFlashes.end());

	// 判定が済んだ予告は、形ぜんたいを一瞬強く光らせて、火の粉を上げる。
	// ゲームが止まっている間（ゲームオーバーなど）は Boss が進まず、同じ結果が残ったままなので、拾わない
	if (game.GetState() == GameState::Playing && deltaSec > 0.0f)
	{
		for (const BossZone& zone : boss.GetResolvedZones())
		{
			m_zoneFlashes.push_back({ zone, 0.0f });
			const bool isGimmickCleared = (zone.rule != ZoneRule::Danger && zone.wasAvoided);
			EmitZoneSparks(zone, isGimmickCleared ? CLEARED_COLOR : Scale(ZoneColor(zone), 1.2f), STRIKE_SPARK_COUNT, particles, random);
		}

		// 予告が出ている間は、形の中から火の粉を上げ続ける。判定が近づくほど増やして、「もうすぐ来る」と目で分かるようにする
		m_emberCarrySec = std::min(m_emberCarrySec + deltaSec, EMBER_STEP_SEC * static_cast<float>(MAX_EMBER_STEPS));
		while (m_emberCarrySec >= EMBER_STEP_SEC)
		{
			m_emberCarrySec -= EMBER_STEP_SEC;
			for (const BossZone& zone : boss.GetZones())
			{
				if (zone.elapsedSec < 0.0f)
				{
					continue;
				}
				const float progress = std::clamp(zone.elapsedSec / zone.durationSec, 0.0f, 1.0f);
				EmitZoneSparks(zone, Scale(ZoneColor(zone), 0.7f), 1 + static_cast<int>(progress * 2.99f), particles, random);
			}
		}
	}
}

float BossView::GetIntroFallHeight(const Boss& boss)
{
	if (boss.GetState() != BossState::Intro || boss.GetStateProgress() >= Boss::INTRO_LANDING_RATIO)
	{
		return 0.0f;
	}

	// だんだん速くなる（残りの高さ = 全体 ×（1 − 進み具合の2乗））
	const float fall = boss.GetStateProgress() / Boss::INTRO_LANDING_RATIO;
	return INTRO_FALL_HEIGHT * (1.0f - fall * fall);
}

BossView::Pose BossView::MakePose(const Boss& boss, const Enemy& body) const
{
	Pose pose;
	const float progress = boss.GetStateProgress();

	// 何もしていないときも、息づかいと尻尾のゆれで生きているように見せる
	pose.squash = 1.0f + std::sin(m_timeSec * 2.2f) * 0.02f;
	pose.tailSwing = std::sin(m_timeSec * 1.7f) * 0.35f;
	pose.armPitch[0] = REST_ARM_PITCH + std::sin(m_timeSec * 2.2f) * 0.05f;
	pose.armPitch[1] = REST_ARM_PITCH + std::sin(m_timeSec * 2.2f + 1.0f) * 0.05f;
	pose.armSpread[0] = REST_ARM_SPREAD;
	pose.armSpread[1] = -REST_ARM_SPREAD;

	switch (boss.GetState())
	{
	case BossState::Intro:
		if (progress < Boss::INTRO_LANDING_RATIO)
		{
			// 落ちてくる
			pose.height = GetIntroFallHeight(boss);
			pose.armPitch[0] = -2.8f;
			pose.armPitch[1] = -2.8f;
			pose.armSpread[0] = 0.6f;
			pose.armSpread[1] = -0.6f;
		}
		else
		{
			// 着地で深く沈み込んでから、のけぞってほえる
			const float after = (progress - Boss::INTRO_LANDING_RATIO) / (1.0f - Boss::INTRO_LANDING_RATIO);
			const float roar = Ease((after - 0.15f) / 0.2f) * (1.0f - Ease((after - 0.85f) / 0.15f));
			pose.squash = 1.0f - 0.35f * std::max(1.0f - after * 5.0f, 0.0f);
			pose.lean = -0.30f * roar;
			pose.headPitch = -0.60f * roar;
			pose.armPitch[0] = Lerp(REST_ARM_PITCH, -0.6f, roar);
			pose.armPitch[1] = pose.armPitch[0];
			pose.armSpread[0] = 1.1f * roar;
			pose.armSpread[1] = -1.1f * roar;
			pose.inflate = 1.0f + 0.08f * roar;
			pose.shake = 0.05f * roar;
			pose.eyeGlow = 1.0f + 2.0f * roar;
		}
		break;

	case BossState::Casting:
		ApplyCastPose(pose, boss.GetAttack(), boss.GetPhase(), progress, m_timeSec);
		break;

	case BossState::Recovering:
		ApplyStrikePose(pose, boss.GetAttack(), progress);
		break;

	case BossState::Stunned:
		// ぐったり前へ倒れかけて、ふらふらしている
		pose.squash = 0.9f;
		pose.lean = 0.45f;
		pose.headPitch = 0.7f;
		pose.roll = std::sin(m_timeSec * 3.0f) * 0.06f;
		pose.armPitch[0] = 0.1f;
		pose.armPitch[1] = 0.1f;
		pose.eyeGlow = 0.2f;
		break;

	default:
		break;
	}

	// 倒されたら、横へどさっと倒れて、最後に小さくなって消える
	const float death = body.GetDeathProgress();
	if (death > 0.0f)
	{
		pose = Pose();
		pose.roll = Ease(death / 0.3f) * 1.45f;
		pose.headPitch = 0.5f;
		pose.armPitch[0] = 0.3f;
		pose.armPitch[1] = 0.3f;
		pose.eyeGlow = 0.0f;
		pose.inflate = 1.0f - Ease((death - 0.7f) / 0.3f) * 0.97f;
	}
	return pose;
}

// 予備動作（構え）。progress が進むほど深く構える。どの攻撃も、構えの形だけで見分けられるようにしてある
void BossView::ApplyCastPose(Pose& pose, BossAttack attack, int phase, float progress, float timeSec)
{
	const float windup = Ease(progress);

	switch (attack)
	{
	case BossAttack::Punch:
		// 右うでを頭の後ろまで振りかぶる。段階 2 からは、少し遅れて左うでも
		// （まっすぐ上げると手が顔にかぶるので、外へ開きながら上げる）
		pose.armPitch[0] = Lerp(REST_ARM_PITCH, -3.3f, windup);
		pose.armSpread[0] = Lerp(REST_ARM_SPREAD, PUNCH_ARM_SPREAD, windup);
		pose.twist = -0.35f * windup;
		pose.lean = -0.12f * windup;
		if (phase >= 1)
		{
			const float secondWindup = Ease(progress * 1.3f - 0.3f);
			pose.armPitch[1] = Lerp(REST_ARM_PITCH, -3.3f, secondWindup);
			pose.armSpread[1] = -Lerp(REST_ARM_SPREAD, PUNCH_ARM_SPREAD, secondWindup);
		}
		break;

	case BossAttack::Bite:
		// 頭を後ろへ引いて、のけぞる
		pose.headPitch = -0.75f * windup;
		pose.lean = -0.28f * windup;
		pose.armPitch[0] = 0.3f * windup;
		pose.armPitch[1] = 0.3f * windup;
		break;

	case BossAttack::TailSweep:
		// 尻尾を片側へ巻き込み、体をひねって後ろを見る
		pose.tailSwing = 1.7f * windup;
		pose.tailCurl = 0.9f * windup;
		pose.twist = 0.45f * windup;
		pose.headYaw = 0.5f * windup;
		break;

	case BossAttack::CleaveRight:
		// 右うでを真横から上へ高く上げる
		pose.armSpread[0] = Lerp(REST_ARM_SPREAD, 2.1f, windup);
		pose.armPitch[0] = Lerp(REST_ARM_PITCH, -0.4f, windup);
		pose.twist = 0.5f * windup;
		break;

	case BossAttack::CleaveLeft:
		pose.armSpread[1] = -Lerp(REST_ARM_SPREAD, 2.1f, windup);
		pose.armPitch[1] = Lerp(REST_ARM_PITCH, -0.4f, windup);
		pose.twist = -0.5f * windup;
		break;

	case BossAttack::BodySlam:
	{
		// まず深くしゃがみ、それから高く跳ぶ
		constexpr float CROUCH_RATIO = Boss::SLAM_CROUCH_RATIO;
		if (progress < CROUCH_RATIO)
		{
			pose.squash = 1.0f - 0.3f * Ease(progress / CROUCH_RATIO);
		}
		else
		{
			const float air = (progress - CROUCH_RATIO) / (1.0f - CROUCH_RATIO);
			pose.height = std::sin(air * XM_PI) * SLAM_JUMP_HEIGHT;
			pose.squash = 1.05f;
			pose.lean = 0.3f * air;
			pose.armPitch[0] = -2.6f;
			pose.armPitch[1] = -2.6f;
		}
		break;
	}

	case BossAttack::RoarRing:
		// 胸をふくらませて、のけぞる
		pose.lean = -0.38f * windup;
		pose.headPitch = -0.55f * windup;
		pose.inflate = 1.0f + 0.14f * windup;
		pose.armSpread[0] = 0.7f * windup;
		pose.armSpread[1] = -0.7f * windup;
		pose.shake = 0.02f * windup;
		break;

	case BossAttack::Charge:
		// 頭を下げて前のめりになり、足ぶみして体をゆらす
		pose.lean = 0.5f * windup;
		pose.headPitch = 0.25f * windup;
		pose.armPitch[0] = 0.7f * windup;
		pose.armPitch[1] = 0.7f * windup;
		pose.shake = 0.05f * windup;
		break;

	case BossAttack::CheeseRain:
	{
		// 両うでを高く上げてから、最後に前へ投げる
		constexpr float THROW_START_RATIO = 0.8f;
		const float raised = Lerp(REST_ARM_PITCH, -3.0f, Ease(progress / THROW_START_RATIO));
		const float thrown = Ease((progress - THROW_START_RATIO) / (1.0f - THROW_START_RATIO));
		pose.armPitch[0] = Lerp(raised, -1.2f, thrown);
		pose.armPitch[1] = pose.armPitch[0];
		pose.headPitch = -0.3f * windup;
		break;
	}

	case BossAttack::Stack:
	case BossAttack::Spread:
	case BossAttack::Towers:
		// 両うでを前へ突き出して、目を強く光らせる（術をかけている）
		pose.armPitch[0] = Lerp(REST_ARM_PITCH, -1.5f, windup);
		pose.armPitch[1] = pose.armPitch[0];
		pose.armSpread[0] = 0.35f * windup;
		pose.armSpread[1] = -0.35f * windup;
		pose.headPitch = 0.2f * windup;
		pose.eyeGlow = 1.0f + 2.5f * windup;
		pose.shake = 0.015f;
		break;

	case BossAttack::BigRoar:
		// 息を吸い込んで、どんどんふくらむ。ふるえも光も、時間がたつほど強くなる
		pose.inflate = 1.0f + 0.22f * progress;
		pose.lean = -0.30f * windup;
		pose.headPitch = -0.50f * windup;
		pose.armSpread[0] = 1.2f * windup;
		pose.armSpread[1] = -1.2f * windup;
		pose.shake = 0.03f + 0.07f * progress;
		pose.eyeGlow = 1.0f + 3.0f * progress;
		pose.aura = progress;
		break;

	default:
		break;
	}

	// 足ぶみ・術のふるえは、時間で向きを変える（timeSec を使うのはここだけ）
	pose.shake *= 0.7f + 0.3f * std::sin(timeSec * 9.0f);
}

// 攻撃を出した直後。構えた形から一気に振り抜いて、ゆっくり元へ戻る
void BossView::ApplyStrikePose(Pose& pose, BossAttack attack, float progress)
{
	switch (attack)
	{
	case BossAttack::Punch:
		pose.armPitch[0] = Swing(-3.3f, -0.95f, REST_ARM_PITCH, progress);
		pose.armSpread[0] = Swing(PUNCH_ARM_SPREAD, 0.0f, REST_ARM_SPREAD, progress);
		pose.twist = Swing(-0.35f, 0.3f, 0.0f, progress);
		pose.lean = Swing(-0.12f, 0.35f, 0.0f, progress);
		break;

	case BossAttack::Bite:
		pose.headPitch = Swing(-0.75f, 0.45f, 0.0f, progress);
		pose.lean = Swing(-0.28f, 0.5f, 0.0f, progress);
		break;

	case BossAttack::TailSweep:
		pose.tailSwing = Swing(1.7f, -1.7f, 0.0f, progress);
		pose.tailCurl = Swing(0.9f, 0.2f, 0.0f, progress);
		pose.twist = Swing(0.45f, -0.6f, 0.0f, progress);
		break;

	case BossAttack::CleaveRight:
		pose.armSpread[0] = Swing(2.1f, 1.5f, REST_ARM_SPREAD, progress);
		pose.armPitch[0] = Swing(-0.4f, -1.5f, REST_ARM_PITCH, progress);
		pose.twist = Swing(0.5f, -0.9f, 0.0f, progress);
		break;

	case BossAttack::CleaveLeft:
		pose.armSpread[1] = Swing(-2.1f, -1.5f, -REST_ARM_SPREAD, progress);
		pose.armPitch[1] = Swing(-0.4f, -1.5f, REST_ARM_PITCH, progress);
		pose.twist = Swing(-0.5f, 0.9f, 0.0f, progress);
		break;

	case BossAttack::BodySlam:
		pose.squash = Swing(1.05f, 0.6f, 1.0f, progress);
		pose.armPitch[0] = Swing(-2.6f, 0.2f, REST_ARM_PITCH, progress);
		pose.armPitch[1] = pose.armPitch[0];
		break;

	case BossAttack::RoarRing:
		pose.lean = Swing(-0.38f, 0.3f, 0.0f, progress);
		pose.headPitch = Swing(-0.55f, 0.1f, 0.0f, progress);
		pose.inflate = Swing(1.14f, 0.95f, 1.0f, progress);
		pose.shake = 0.08f * (1.0f - progress);
		break;

	case BossAttack::Charge:
	{
		// 走り抜ける間は前のめりのまま。止まってから体を起こす
		const float settle = Ease((progress - SETTLE_START_RATIO) / (1.0f - SETTLE_START_RATIO));
		pose.lean = 0.5f * (1.0f - settle);
		pose.headPitch = 0.25f * (1.0f - settle);
		break;
	}

	case BossAttack::CheeseRain:
		pose.armPitch[0] = Swing(-1.2f, -0.3f, REST_ARM_PITCH, progress);
		pose.armPitch[1] = pose.armPitch[0];
		break;

	case BossAttack::Stack:
	case BossAttack::Spread:
	case BossAttack::Towers:
		pose.armPitch[0] = Lerp(-1.5f, REST_ARM_PITCH, Ease(progress));
		pose.armPitch[1] = pose.armPitch[0];
		pose.eyeGlow = 1.0f + 2.5f * (1.0f - progress);
		break;

	case BossAttack::BigRoar:
		// 止められなかったとき。ためた息を一気に吐き出す
		pose.inflate = Swing(1.22f, 0.9f, 1.0f, progress);
		pose.lean = Swing(-0.30f, 0.45f, 0.0f, progress);
		pose.headPitch = Swing(-0.50f, 0.2f, 0.0f, progress);
		pose.shake = 0.12f * (1.0f - progress);
		break;

	default:
		break;
	}
}

void BossView::AddToWorld(const Game& game, RenderWorld& world, const Camera& camera) const
{
	if (!game.GetBoss().IsActive())
	{
		return;
	}
	AddZones(game, world, camera);
	AddRat(game, world, camera);
}

void BossView::AddRat(const Game& game, RenderWorld& world, const Camera& camera) const
{
	const Boss& boss = game.GetBoss();
	const Enemy* body = game.GetBossEnemy();
	if (body == nullptr)
	{
		return;
	}
	const Pose pose = MakePose(boss, *body);

	// ふるえは、周期の違う2つの波で前後左右に細かく動かす
	const Vec2 position = body->GetPosition();
	const float shakeX = std::sin(m_timeSec * 47.0f) * pose.shake;
	const float shakeZ = std::sin(m_timeSec * 61.0f + 1.3f) * pose.shake;

	// 胴体：ふくらみ・しゃがみ → 前のめり → 横倒し → 向き → 置く場所、の順に掛ける
	const XMMATRIX bodyMatrix = XMMatrixScaling(pose.inflate, pose.inflate * pose.squash, pose.inflate)
		* XMMatrixRotationX(pose.lean)
		* XMMatrixRotationZ(pose.roll)
		* XMMatrixRotationY(m_yawRad + pose.twist)
		* XMMatrixTranslation(position.x + shakeX, pose.height, position.y + shakeZ);

	// 毛の色・ピンクの肌・歯の色は、モデルの頂点の色に入っている。材質の色は白のままにする
	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	fur.roughness = 0.72f;
	// ボスだけの毛の描き方（Mesh.hlsl の ShadeBossFur）に切り替える。猫は 1 のままなので変わらない
	fur.textureScale = BOSS_FUR_STYLE;
	const float hurtRemaining = 1.0f - body->GetHurtProgress();
	fur.effectParam = hurtRemaining * hurtRemaining * hurtRemaining * HURT_FLASH_STRENGTH;
	world.AddMesh(&m_body, bodyMatrix, fur);
	// マントも同じ毛の材質で描く（布の所は頂点色の a が 0 なので毛すじは付かず、ふちの白い毛皮にだけ付く）
	world.AddMesh(&m_cape, bodyMatrix, fur);

	// 頭・目・王冠は、首の関節を中心に回す（3つとも同じ座標で作ってあるので、同じ行列で重なる）
	// 頭は HEAD_SCALE 倍にしてから回す。頭のモデルの原点が首の関節（回す中心）なので、大きくしても回す中心は動かない
	const XMMATRIX headMatrix = XMMatrixScaling(HEAD_SCALE, HEAD_SCALE, HEAD_SCALE)
		* XMMatrixRotationX(pose.headPitch) * XMMatrixRotationY(pose.headYaw)
		* XMMatrixTranslation(0.0f, NECK_Y, NECK_Z) * bodyMatrix;
	world.AddMesh(&m_head, headMatrix, fur);

	Material eye;
	eye.baseColor = EYE_COLOR;
	eye.roughness = 0.08f;
	eye.emissive = Scale(EYE_GLOW, pose.eyeGlow);
	world.AddMesh(&m_eyes, headMatrix, eye, false);

	Material gold;
	gold.baseColor = GOLD_COLOR;
	gold.metallic = 1.0f;
	gold.roughness = 0.30f;
	gold.emissive = GOLD_GLOW;
	world.AddMesh(&m_crown, headMatrix, gold);
	world.AddMesh(&m_regalia, bodyMatrix, gold);

	// 宝石。色は頂点の色（王冠は赤と青、胸は赤）。つるつるにして、少し光らせる
	Material gem;
	gem.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	gem.roughness = 0.06f;
	gem.emissive = GEM_GLOW;
	world.AddMesh(&m_crownGems, headMatrix, gem, false);
	world.AddMesh(&m_regaliaGems, bodyMatrix, gem, false);

	// ぬれた鼻。つやつやにして、月の光をきらっと返す。色は頂点の色
	Material nose;
	nose.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	nose.roughness = 0.12f;
	nose.emissive = NOSE_GLOW;
	world.AddMesh(&m_nose, headMatrix, nose, false);

	// 腕は、肩の関節を中心に回す。前後に振ってから、横へ開く
	for (int side = 0; side < 2; side++)
	{
		const float sign = (side == 0) ? 1.0f : -1.0f;
		const XMMATRIX armMatrix = XMMatrixRotationX(pose.armPitch[side]) * XMMatrixRotationZ(pose.armSpread[side])
			* XMMatrixTranslation(sign * SHOULDER_X, SHOULDER_Y, SHOULDER_Z) * bodyMatrix;
		world.AddMesh(&m_arms[side], armMatrix, fur);
	}

	AddTail(pose, bodyMatrix, m_yawRad + pose.twist, fur, world);

	// ため咆哮の間は、体のまわりに赤い光がふくらんでいく
	if (pose.aura > 0.0f)
	{
		const XMFLOAT3 center(position.x, 2.0f, position.y);
		const float size = 6.0f + 6.0f * pose.aura;
		world.AddGlow(&m_quad, camera.MakeBillboard(center, size, size), Scale(AURA_COLOR, 0.25f + 0.45f * pose.aura), MaterialKind::GlowSoft);
		world.AddPointLight(center, 9.0f, Scale(AURA_COLOR, 0.6f * pose.aura));
	}
}

// 尻尾は、同じ節のモデルを少しずつ細くしながら、数珠つなぎに置いて作る。
// 節ごとに向きを少しずつ変えれば、曲がる・振る・巻くが全部できる。
// 付け根の位置だけを胴体から受け取り、その先は「世界の中で」組み立てる。
// 胴体の子にしてしまうと、胴体がのけぞったときに尻尾が床にもぐり、前のめりになったときに空へ持ち上がってしまう
void BossView::AddTail(const Pose& pose, const XMMATRIX& bodyMatrix, float bodyYawRad, const Material& material, RenderWorld& world) const
{
	// 見た目の長さを、攻撃の届く範囲に近づけるため、長さの方向だけ引き伸ばす
	constexpr float LENGTH_STRETCH = 2.0f;

	// 床との間に空けるすき間。ぴったり付けると、床と重なってちらつく
	constexpr float GROUND_CLEARANCE = 0.03f;

	// 尻尾の先を持ち上げる高さ（m）と、1節で上下できる高さ（節の長さに対する割合）
	constexpr float TIP_LIFT = 0.45f;
	constexpr float MAX_RISE_RATIO = 0.6f;

	XMVECTOR position = XMVector3TransformCoord(XMVectorSet(0.0f, TAIL_ROOT_Y, TAIL_ROOT_Z, 1.0f), bodyMatrix);
	const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

	for (int i = 0; i < TAIL_SEGMENT_COUNT; i++)
	{
		const float along = static_cast<float>(i) / static_cast<float>(TAIL_SEGMENT_COUNT - 1);
		const float thickness = TAIL_ROOT_SCALE * pose.inflate * std::pow(TAIL_TAPER_RATIO, static_cast<float>(i));
		const float length = thickness * LENGTH_STRETCH;

		// 横の向き：体の後ろ（体の向き＋180 度）を基準に、振りと巻きを足す。先へ行くほど大きく曲がり、波も伝わっていく
		const float yaw = bodyYawRad + XM_PI + pose.tailSwing * (0.35f + 0.65f * along) + pose.tailCurl * along * along * 1.8f
			+ std::sin(m_timeSec * 2.1f - static_cast<float>(i) * 0.45f) * 0.10f * along;

		// 縦の向き：「この節の先が、次の節の太さぶんだけ床から浮いた高さ」に来るように傾ける。
		// こうすると、付け根から床へなめらかに下りて、その先は床に沿う。先のほうだけ、少し持ち上げる。
		// 1節で下りられる（上がれる）高さには限りを付けて、急に折れ曲がらないようにする
		const float nextRadius = thickness * TAIL_TAPER_RATIO * 0.5f;
		const float targetHeight = nextRadius + GROUND_CLEARANCE + TIP_LIFT * Ease((along - 0.7f) / 0.3f);
		const float maxRise = length * MAX_RISE_RATIO;
		const float rise = std::clamp(targetHeight - XMVectorGetY(position), -maxRise, maxRise);
		const float pitch = std::asin(rise / length);

		const XMVECTOR forward = XMVectorSet(std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch), 0.0f);
		const XMVECTOR right = XMVector3Normalize(XMVector3Cross(up, forward));
		const XMVECTOR segmentUp = XMVector3Cross(forward, right);

		// 節のモデルは +Z へ伸びているので、モデルの X・Y・Z を、右・上・進む向きに合わせる
		XMMATRIX segmentMatrix;
		segmentMatrix.r[0] = right * thickness;
		segmentMatrix.r[1] = segmentUp * thickness;
		segmentMatrix.r[2] = forward * length;
		segmentMatrix.r[3] = position;
		world.AddMesh(&m_tailSegment, segmentMatrix, material);

		position += forward * (length * TAIL_OVERLAP);
	}
}

void BossView::AddZones(const Game& game, RenderWorld& world, const Camera& camera) const
{
	const Boss& boss = game.GetBoss();

	for (const BossZone& zone : boss.GetZones())
	{
		// まだ出番の来ていない予告（時間をずらして落ちるチーズ）は描かない
		if (zone.elapsedSec < 0.0f)
		{
			continue;
		}
		const float progress = std::min(zone.elapsedSec / zone.durationSec, 1.0f);
		// 舞台の大半をおおう大きな予告は、暗めに塗る（同じ明るさだと画面ぜんたいが白っぽくなって、猫が見えにくい）
		const float sizeDim = (zone.radius >= LARGE_ZONE_RADIUS) ? LARGE_ZONE_BRIGHTNESS : 1.0f;
		const XMFLOAT3 color = ZoneColor(zone);
		AddZoneGlow(zone, progress, Scale(color, (0.6f + progress * 0.6f) * sizeDim), world);

		// チーズは、だんだん速くなりながら落ちてくる
		if (zone.hasFallingCheese)
		{
			AddCheese(zone.center, CHEESE_FALL_HEIGHT * (1.0f - progress * progress), 1.0f, progress * 7.0f, world);
		}

		// 色あわせの円には光の柱を立てて、遠くからでも場所と色が分かるようにする
		if (zone.rule == ZoneRule::Tower)
		{
			constexpr float PILLAR_HEIGHT = 7.0f;
			const XMFLOAT3 cameraPosition = camera.GetPosition();
			const XMFLOAT3 middle(zone.center.x, PILLAR_HEIGHT / 2.0f, zone.center.y);
			const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
			const XMVECTOR toCamera = XMVector3Normalize(XMVectorSet(cameraPosition.x - middle.x, 0.0f, cameraPosition.z - middle.z, 0.0f));

			XMMATRIX pillar;
			pillar.r[0] = up * PILLAR_HEIGHT;
			pillar.r[1] = toCamera;
			pillar.r[2] = XMVector3Cross(up, toCamera) * (zone.radius * 1.6f);
			pillar.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);
			world.AddGlow(&m_quad, pillar, Scale(color, 0.35f), MaterialKind::GlowBeam, 0.0f, PILLAR_HEIGHT);
		}
	}

	// 判定が済んだ予告：外の輪（ふちの線）だけを 0.15 秒光らせて消す。
	// 範囲ぜんたいを塗って光らせると、着弾の瞬間に画面が白く飛んで、中の猫とボスが見えなくなっていた。
	// 当たった手ごたえは、GameView の土煙の輪と石のかけらで出す。進み具合を負（ZONE_OUTLINE_ONLY）にして渡すと、ふちの線だけを描く（GlowShapes.hlsli の ZoneGlow）
	constexpr float ZONE_OUTLINE_FLASH_SEC = 0.15f;
	constexpr float ZONE_OUTLINE_FLASH_BRIGHTNESS = 1.8f;
	constexpr float ZONE_OUTLINE_ONLY = -1.0f;
	for (const ZoneFlash& flash : m_zoneFlashes)
	{
		const float remaining = 1.0f - flash.ageSec / ZONE_FLASH_SEC;
		const bool isGimmickCleared = (flash.zone.rule != ZoneRule::Danger && flash.zone.wasAvoided);
		const XMFLOAT3 color = isGimmickCleared ? CLEARED_COLOR : ZoneColor(flash.zone);
		const float outlineRemaining = std::max(1.0f - flash.ageSec / ZONE_OUTLINE_FLASH_SEC, 0.0f);
		if (outlineRemaining > 0.0f)
		{
			AddZoneGlow(flash.zone, ZONE_OUTLINE_ONLY, Scale(color, ZONE_OUTLINE_FLASH_BRIGHTNESS * outlineRemaining), world);
		}

		// 落ちたチーズは、つぶれながら小さくなって消える
		if (flash.zone.hasFallingCheese)
		{
			AddCheese(flash.zone.center, 0.0f, remaining, 7.0f, world);
		}
	}
}

void BossView::AddZoneGlow(const BossZone& zone, float progress, const XMFLOAT3& color, RenderWorld& world) const
{
	// 舞台より大きい予告は、舞台のいちばん遠いふちまでの大きさに縮めて描く。
	// 「中心から外へ埋まっていく」表示が、ちょうど攻撃の瞬間に見えている範囲の端まで届くようにするため
	const float reach = Game::ARENA_RADIUS + zone.center.Length();
	const float radius = std::min(zone.radius, reach);
	const float diameter = radius * 2.0f;
	const XMMATRIX place = XMMatrixTranslation(zone.center.x, ZONE_HEIGHT, zone.center.y);

	switch (zone.shape)
	{
	case ZoneShape::Circle:
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * place, color, MaterialKind::GlowAoe, progress);
		break;

	case ZoneShape::Donut:
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * place, color, MaterialKind::GlowDonut, progress, zone.innerRadius / radius);
		break;

	case ZoneShape::Sector:
		// 板の奥側（+Z）が扇の真ん中になるので、扇の向きへ回す
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixRotationY(YawFromDirection(zone.direction)) * place,
			color, MaterialKind::GlowSector, progress, zone.halfAngleRad);
		break;

	case ZoneShape::Rect:
	{
		// 板の中心を、長方形の真ん中（ボスから長さの半分だけ進んだ所）に置く
		const Vec2 middle = zone.center + zone.direction * (radius / 2.0f);
		world.AddGlow(&m_quad, XMMatrixScaling(zone.halfWidth * 2.0f, 1.0f, radius) * XMMatrixRotationY(YawFromDirection(zone.direction))
			* XMMatrixTranslation(middle.x, ZONE_HEIGHT, middle.y), color, MaterialKind::GlowRect, progress);
		break;
	}
	}
}

void BossView::AddCheese(const Vec2& center, float height, float squash, float spinRad, RenderWorld& world) const
{
	Material cheese;
	cheese.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	cheese.roughness = 0.45f;
	cheese.emissive = XMFLOAT3(0.10f, 0.07f, 0.0f);
	world.AddMesh(&m_cheese, XMMatrixScaling(CHEESE_SIZE * squash, CHEESE_SIZE * squash, CHEESE_SIZE * squash)
		* XMMatrixRotationY(spinRad) * XMMatrixTranslation(center.x, height, center.y), cheese);
}

void BossView::EmitZoneSparks(const BossZone& zone, const XMFLOAT3& color, int count, ParticleSystem& particles, Random& random) const
{
	// 形の中の、でたらめな場所から火の粉を上げる。舞台の中の点をでたらめに選び、形の中に入ったものだけを使う。
	// 細い形（扇・帯）は外れることが多いので、欲しい数の 4 倍まで試す
	constexpr int TRIES_PER_SPARK = 4;
	const int MAX_SPARK_COUNT = count;
	const int MAX_TRY_COUNT = count * TRIES_PER_SPARK;

	const float reach = std::min(zone.radius, Game::ARENA_RADIUS * 2.0f);
	int sparkCount = 0;
	for (int i = 0; i < MAX_TRY_COUNT && sparkCount < MAX_SPARK_COUNT; i++)
	{
		const Vec2 point(zone.center.x + random.NextRange(-reach, reach), zone.center.y + random.NextRange(-reach, reach));
		if (point.LengthSquared() > Game::ARENA_RADIUS * Game::ARENA_RADIUS || !Boss::IsInside(zone, point))
		{
			continue;
		}
		const XMFLOAT3 velocity(random.NextRange(-0.5f, 0.5f), random.NextRange(2.5f, 5.5f), random.NextRange(-0.5f, 0.5f));
		particles.EmitOne(XMFLOAT3(point.x, 0.1f, point.y), velocity, color, random.NextRange(0.4f, 0.8f), 0.18f, 0.4f);
		sparkCount++;
	}
}

XMFLOAT3 BossView::ZoneColor(const BossZone& zone)
{
	switch (zone.rule)
	{
	case ZoneRule::Stack:
		return STACK_COLOR;
	case ZoneRule::Spread:
		return SPREAD_COLOR;
	case ZoneRule::Tower:
		return TOWER_COLORS[zone.ownerPlayer];
	default:
		return DANGER_COLOR;
	}
}

XMFLOAT3 BossView::Scale(const XMFLOAT3& color, float scale)
{
	return XMFLOAT3(color.x * scale, color.y * scale, color.z * scale);
}
