#include "scene/GameView.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

namespace
{
	// 1P は黒猫に紫の羽、2P は白猫に水色の羽。離れていても、どちらがどちらか分かるようにする
	struct CatPalette
	{
		XMFLOAT3 fur;		// 毛の色
		XMFLOAT3 accent;	// 羽・宝石・胸の飾り・目の色
		XMFLOAT3 glow;		// 上の色で光らせるときの色（明るさ 1 のとき）
		XMFLOAT3 light;		// 足元の地面を照らす光の色
	};
	const CatPalette CAT_PALETTES[Game::PLAYER_COUNT] =
	{
		{ XMFLOAT3(0.035f, 0.030f, 0.045f), XMFLOAT3(0.36f, 0.08f, 0.85f), XMFLOAT3(0.38f, 0.11f, 0.84f), XMFLOAT3(2.6f, 0.9f, 5.2f) },
		{ XMFLOAT3(0.80f, 0.76f, 0.70f), XMFLOAT3(0.06f, 0.46f, 0.92f), XMFLOAT3(0.09f, 0.46f, 0.80f), XMFLOAT3(0.7f, 3.2f, 5.0f) },
	};
	const XMFLOAT3 GOLD_COLOR(1.00f, 0.72f, 0.28f);
	const XMFLOAT3 GOLD_GLOW(0.16f, 0.10f, 0.02f);

	// 光らせる強さ。強くしすぎると白く飛んで、紫・水色に見えなくなる
	constexpr float EYE_GLOW = 4.0f;
	constexpr float GEM_GLOW = 1.75f;
	constexpr float RUFF_GLOW = 0.75f;
	constexpr float WING_GLOW = 1.5f;

	// 羽の付け根の位置（体のモデルの座標）。肩の少し後ろ、背骨のすぐ横
	const XMFLOAT3 WING_ROOT(0.040f, 0.137f, 0.031f);

	// 羽の角度（ラジアン）。0 で水平、大きいほど先が上がる。この角度を中心に上下へ羽ばたく
	constexpr float WING_REST_ANGLE = 0.42f;
	constexpr float WING_FLAP_ANGLE = 0.30f;
	constexpr float WING_FLAP_SPEED = 16.0f;

	const XMFLOAT3 RING_COLOR(9.0f, 5.4f, 1.3f);
	const XMFLOAT3 PLAYER_BULLET_COLOR(1.6f, 5.5f, 9.0f);
	const XMFLOAT3 ENEMY_BULLET_COLOR(10.0f, 1.4f, 0.8f);
	const XMFLOAT3 AOE_COLOR(7.0f, 0.7f, 0.35f);
	const XMFLOAT3 LIGHTNING_COLOR(5.0f, 7.5f, 12.0f);
	const XMFLOAT3 FUSION_COLOR(9.0f, 7.0f, 2.4f);
	const XMFLOAT3 SHARD_COLOR(1.0f, 0.86f, 0.42f);
	const XMFLOAT3 SHARD_GLOW(2.4f, 1.7f, 0.5f);

	// 攻撃をよけたときの色（水色）。敵の赤・リングの金と見分けがつく色にする
	const XMFLOAT3 DODGE_COLOR(2.0f, 8.0f, 9.5f);
	const XMFLOAT3 WHITE_SPARK_COLOR(8.0f, 7.5f, 6.0f);

	// 合体した猫に付ける羽（上の組と下の組）。付け根の位置は、合体した猫の体のモデルの座標。
	// tools/blender/make_fusion.py で作った体に合わせて決めた値
	struct FusionWing
	{
		XMFLOAT3 root;		// 右の羽の付け根（左は x の符号を逆にする）
		float scale;		// ふだんの羽の何倍の大きさか
		float restAngle;	// 基本の角度（ラジアン。0 で水平、大きいほど先が上がる）
		float flapPhase;	// 羽ばたきをずらす値（上下の組が同時に動かないように）
	};
	const FusionWing FUSION_WINGS[] =
	{
		{ XMFLOAT3(0.044f, 0.150f, 0.040f), 1.30f, 0.62f, 0.0f },
		{ XMFLOAT3(0.050f, 0.125f, -0.045f), 0.85f, 0.10f, 1.4f },
	};

	// 敵の種類ごとのモデルのファイル（tools/blender/make_enemies.py で作る）と、体の中の光る核の場所。並び順は EnemyKind と同じ。
	// ファイル名が nullptr の部品は、その種類にはない
	struct EnemyLook
	{
		const wchar_t* bodyFile;
		const wchar_t* faceFile;
		const wchar_t* stoneFile;		// 石の部品（よろい・角・つぼ）
		const wchar_t* crystalFile;		// 光る水晶
		float coreHeight;				// 核の高さ（モデルの座標。足元の半径を 1 とした長さ）
		float coreRadius;
	};
	const EnemyLook ENEMY_LOOKS[] =
	{
		{ L"/slime.sfm", L"/enemy_basic_face.sfm", nullptr, nullptr, 0.55f, 0.30f },
		{ L"/enemy_tank_body.sfm", L"/enemy_tank_face.sfm", L"/enemy_tank_stone.sfm", L"/enemy_tank_crystal.sfm", 0.42f, 0.32f },
		{ L"/enemy_ranged_body.sfm", L"/enemy_ranged_face.sfm", nullptr, L"/enemy_ranged_crystal.sfm", 0.80f, 0.26f },
		{ L"/enemy_turret_body.sfm", L"/enemy_turret_face.sfm", L"/enemy_turret_stone.sfm", nullptr, 1.00f, 0.28f },
	};

	XMFLOAT3 ToWorld(const Vec2& position, float height)
	{
		return XMFLOAT3(position.x, height, position.y);
	}

	// 向き（地面の上）から、Y 軸まわりの回転角を出す。0 のとき奥（+Z）を向く
	float YawFromDirection(const Vec2& direction)
	{
		return std::atan2(direction.x, direction.y);
	}

	// 0→1 へ、最初と最後がゆるやかな S 字で進むカーブ
	float Ease(float t)
	{
		const float clamped = std::clamp(t, 0.0f, 1.0f);
		return clamped * clamped * (3.0f - 2.0f * clamped);
	}

	XMFLOAT3 LerpPoint(const XMFLOAT3& from, const XMFLOAT3& to, float t)
	{
		return XMFLOAT3(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t);
	}
}

bool GameView::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_body.sfm", m_catBody);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_eyes.sfm", m_catEyes);
	for (int look = 0; look < ENEMY_LOOK_COUNT; look++)
	{
		// その種類にない部品は読み込まない（空のまま。描くときに IsValid で飛ばす）
		const EnemyLook& files = ENEMY_LOOKS[look];
		isCreated &= ModelLoader::Load(device, modelDirectory + files.bodyFile, m_enemyBody[look]);
		isCreated &= ModelLoader::Load(device, modelDirectory + files.faceFile, m_enemyFace[look]);
		if (files.stoneFile != nullptr)
		{
			isCreated &= ModelLoader::Load(device, modelDirectory + files.stoneFile, m_enemyStone[look]);
		}
		if (files.crystalFile != nullptr)
		{
			isCreated &= ModelLoader::Load(device, modelDirectory + files.crystalFile, m_enemyCrystal[look]);
		}
	}
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_skin.sfm", m_catSkin);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_gold.sfm", m_catGold);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_gems.sfm", m_catGems);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_ruff.sfm", m_catRuff);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_whiskers.sfm", m_catWhiskers);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_wing.sfm", m_catWing[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_wing_left.sfm", m_catWing[1]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_wing_trim.sfm", m_catWingTrim[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_wing_trim_left.sfm", m_catWingTrim[1]);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);
	isCreated &= MeshFactory::CreateSphere(device, m_sphere, 1.0f, 40, 20);
	isCreated &= MeshFactory::CreateTorus(device, m_ringMesh, Game::RING_RADIUS, 0.07f, 48, 14);
	isCreated &= m_bossView.Initialize(device, modelDirectory);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fusion_body.sfm", m_fusionBody);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fusion_skin.sfm", m_fusionSkin);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fusion_eyes.sfm", m_fusionEyes);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fusion_gold.sfm", m_fusionGold);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fusion_gems.sfm", m_fusionGems);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fusion_ruff.sfm", m_fusionRuff);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/shard.sfm", m_shard);
	return isCreated;
}

void GameView::Update(const Game& game, float deltaSec)
{
	m_timeSec += deltaSec;

	// ゲームの時間が巻き戻っていたら、最初からやり直したということ。敵の紹介も、また最初からにする
	if (game.GetElapsedSec() < m_lastGameElapsedSec)
	{
		for (bool& isIntroduced : m_isKindIntroduced)
		{
			isIntroduced = false;
		}
		m_cutscene.isActive = false;
		m_delayedEffects.clear();
		m_secondsSinceBossBroken = NEVER_BROKEN_SEC;
	}
	m_lastGameElapsedSec = game.GetElapsedSec();

	HandleEvents(game);
	UpdateDelayedEffects(deltaSec);
	m_impact.Update(game, deltaSec, m_random);
	UpdateCutscene(game, deltaSec);
	// 出しっぱなしの粒（リングの尾・猫の羽のきらめき・弾の尾・予告円の火の粉）。
	// フレームの速さで量が変わらないよう、1/60 秒を1回ぶんとして、たまった時間のぶんだけ出す
	if (game.GetState() == GameState::Playing && deltaSec > 0.0f)
	{
		m_emitCarrySec = std::min(m_emitCarrySec + deltaSec, EMIT_STEP_SEC * static_cast<float>(MAX_EMIT_STEPS));
		while (m_emitCarrySec >= EMIT_STEP_SEC)
		{
			m_emitCarrySec -= EMIT_STEP_SEC;
			EmitAmbient(game);
		}
	}
	UpdateCamera(game, deltaSec);
	m_bossView.Update(game, deltaSec, m_particles, m_random);
	m_particles.Update(deltaSec);

	for (Flash& flash : m_flashes)
	{
		flash.ageSec += deltaSec;
	}
	m_flashes.erase(std::remove_if(m_flashes.begin(), m_flashes.end(),
		[](const Flash& flash) { return flash.ageSec >= flash.lifeSec; }), m_flashes.end());

	for (Blast& blast : m_blasts)
	{
		blast.ageSec += deltaSec;
	}
	m_blasts.erase(std::remove_if(m_blasts.begin(), m_blasts.end(),
		[](const Blast& blast) { return blast.ageSec >= blast.lifeSec; }), m_blasts.end());

	for (Bolt& bolt : m_bolts)
	{
		bolt.ageSec += deltaSec;
	}
	m_bolts.erase(std::remove_if(m_bolts.begin(), m_bolts.end(),
		[](const Bolt& bolt) { return bolt.ageSec >= bolt.lifeSec; }), m_bolts.end());
}

void GameView::UpdateDelayedEffects(float deltaSec)
{
	m_secondsSinceBossBroken = std::min(m_secondsSinceBossBroken + deltaSec, NEVER_BROKEN_SEC);
	// 時間が来たものを出して、一覧から外す（出す処理の中で一覧が増えることは無いので、出してからまとめて消す）
	for (DelayedEffect& effect : m_delayedEffects)
	{
		effect.remainingSec -= deltaSec;
		if (effect.remainingSec <= 0.0f)
		{
			PlayDelayedEffect(effect);
		}
	}
	m_delayedEffects.erase(std::remove_if(m_delayedEffects.begin(), m_delayedEffects.end(),
		[](const DelayedEffect& effect) { return effect.remainingSec <= 0.0f; }), m_delayedEffects.end());
}

void GameView::PlayDelayedEffect(const DelayedEffect& effect)
{
	switch (effect.kind)
	{
	case DelayedEffectKind::BreakBurst:
		// 金の粒がはじける。よろめくボスと、足元の金の円（次にすることの目印）が見えるよう、数は控えめに（100 → 60）
		m_particles.EmitBurst(ToWorld(effect.position, 2.2f), Scale(RING_COLOR, 1.2f), BREAK_BURST_COUNT, 14.0f, 1.0f, 0.22f, m_random);
		EmitGroundRing(effect.position, 1.5f, 13.0f, Scale(RING_COLOR, 1.0f), 60, 0.8f, 0.18f);
		EmitFountain(effect.position, 2.0f, Scale(RING_COLOR, 1.1f), 30, 12.0f);
		break;
	case DelayedEffectKind::DefeatBurst:
		m_particles.EmitBurst(ToWorld(effect.position, 2.0f), XMFLOAT3(9.0f, 8.0f, 6.0f), 260, 15.0f, 1.5f, 0.24f, m_random);
		EmitGroundRing(effect.position, 2.0f, 15.0f, XMFLOAT3(9.0f, 8.0f, 6.0f), 120, 1.0f, 0.2f);
		break;
	case DelayedEffectKind::DefeatFountain:
		m_particles.EmitBurst(ToWorld(effect.position, 2.0f), Scale(RING_COLOR, 1.1f), 160, 10.0f, 1.2f, 0.2f, m_random);
		EmitFountain(effect.position, 2.0f, Scale(RING_COLOR, 1.2f), 120, 14.0f);
		break;
	case DelayedEffectKind::FusionGoldBurst:
		m_particles.EmitBurst(ToWorld(effect.position, 1.0f), Scale(FUSION_COLOR, 1.2f), 120, 14.0f, 1.1f, 0.24f, m_random);
		EmitGroundRing(effect.position, 0.6f, 12.0f, Scale(FUSION_COLOR, 1.0f), 90, 0.8f, 0.18f);
		EmitFountain(effect.position, 0.6f, Scale(FUSION_COLOR, 1.1f), 80, 12.0f);
		break;
	}
}

float GameView::GetSecondsSinceBossBroken() const
{
	return m_secondsSinceBossBroken;
}

void GameView::UpdateCamera(const Game& game, float deltaSec)
{
	const Vec2 position1 = game.GetPlayer(0).position;
	const Vec2 position2 = game.GetPlayer(1).position;
	const Vec2 middle = Vec2::Lerp(position1, position2, 0.5f);
	const Vec2 fromPlayer1ToPlayer2 = position2 - position1;

	if (!m_isCameraSnapped)
	{
		// 最初の1回は、追いかけずにその場へ置く（遠くから飛んでくるように見えるのを防ぐ）。回り込みも目標の角度にいきなり合わせる
		m_cameraTarget = middle;
		m_cameraYawVelocity = 0.0f;
		if (fromPlayer1ToPlayer2.Length() >= YAW_MIN_SEPARATION)
		{
			m_cameraYawRad = std::atan2(-fromPlayer1ToPlayer2.y, fromPlayer1ToPlayer2.x);
		}
	}
	else
	{
		UpdateCameraYaw(fromPlayer1ToPlayer2, deltaSec);
	}

	// 収めたい点（猫・近くの脅威）を集め、「画面の右」と「画面の上」の向きで、いちばん端の点を探す。
	// 「画面の上」は、地面の奥行きと高さを、見下ろす角度で 1 本の向きにまとめたもの（高い点は、奥にある点と同じく画面の上に映る）
	CollectFramePoints(game);
	const Vec2 right = GetScreenRight();
	const Vec2 forward = GetScreenForward();
	const float cosPitch = std::cos(CAMERA_PITCH_RAD);
	const float sinPitch = std::sin(CAMERA_PITCH_RAD);
	float minRight = 0.0f;
	float maxRight = 0.0f;
	float minUp = 0.0f;
	float maxUp = 0.0f;
	float softMaxUp = 0.0f;
	for (size_t i = 0; i < m_framePoints.size(); i++)
	{
		const XMFLOAT3& point = m_framePoints[i];
		const Vec2 offset = Vec2(point.x, point.z) - middle;
		const float alongRight = offset.Dot(right);
		const float alongUp = offset.Dot(forward) * sinPitch + point.y * cosPitch;
		if (i >= m_softFramePointStart)
		{
			softMaxUp = std::max(softMaxUp, alongUp);
			continue;
		}
		minRight = (i == 0) ? alongRight : std::min(minRight, alongRight);
		maxRight = (i == 0) ? alongRight : std::max(maxRight, alongRight);
		minUp = (i == 0) ? alongUp : std::min(minUp, alongUp);
		maxUp = (i == 0) ? alongUp : std::max(maxUp, alongUp);
	}

	// 注視点は、収めたい範囲のまん中（2 体のまん中ではなく）。脅威が片側にあれば、そちらへ少し寄せて、引きすぎずに収める。
	// 「なるべく収める点」が上にはみ出すなら、CAMERA_SOFT_MAX_SHIFT まで上へ振る
	const float softShift = std::clamp((softMaxUp - maxUp) * 0.5f, 0.0f, CAMERA_SOFT_MAX_SHIFT);
	const float centerUp = (minUp + maxUp) * 0.5f + softShift;
	// タイトル画面のカメラは、2 体のまん中を基準に置く決まり（猫の正面へ回り込む）なので、まん中のままにする
	const Vec2 framedTarget = middle + right * ((minRight + maxRight) * 0.5f) + forward * (centerUp / sinPitch);
	const Vec2 goalTarget = (m_cameraMode == CameraMode::Title) ? middle : framedTarget;

	// 注視点から見た各点が、画面の安全な枠に入る距離を求める。
	// カメラは注視点から視線の逆向きへ distance 下がった所にあるので、点の「カメラからの奥行き」は depth + distance、
	// 画面の横・縦の位置（right・up）は距離によらない。「横 ÷ 奥行き ≦ tan(画角の半分) × 横長の比 × 枠の割合」を distance について解く
	constexpr float ASPECT_RATIO = 16.0f / 9.0f;
	const float halfTan = std::tan(CAMERA_FOV_Y_RAD / 2.0f);
	const float sideLimit = halfTan * ASPECT_RATIO * (1.0f - CAMERA_SAFE_SIDE);
	const float topLimit = halfTan * (1.0f - CAMERA_SAFE_TOP);
	const float bottomLimit = halfTan * (1.0f - CAMERA_SAFE_BOTTOM);
	// 「必ず収める点」だけで要る距離と、のしかかりの跳んだボス（m_softFramePointStart から後ろ）まで含めて要る距離を、別に求める
	float neededDistance = CAMERA_MIN_DISTANCE;
	float neededSoftDistance = CAMERA_MIN_DISTANCE;
	for (size_t i = 0; i < m_framePoints.size(); i++)
	{
		const XMFLOAT3& point = m_framePoints[i];
		float& needed = (i < m_softFramePointStart) ? neededDistance : neededSoftDistance;
		const Vec2 offset = Vec2(point.x, point.z) - goalTarget;
		const float alongRight = offset.Dot(right);
		const float alongForward = offset.Dot(forward);
		const float height = point.y - CAMERA_TARGET_HEIGHT;
		const float screenUp = alongForward * sinPitch + height * cosPitch;
		const float depth = alongForward * cosPitch - height * sinPitch;
		const float verticalLimit = (screenUp > 0.0f) ? topLimit : bottomLimit;
		needed = std::max(needed, std::abs(alongRight) / sideLimit - depth);
		needed = std::max(needed, std::abs(screenUp) / verticalLimit - depth);
	}

	// 跳んだボスのためには、上へ振ったうえで、引くのは CAMERA_SOFT_MAX_EXTRA_PULL までにする（頭まで全部収めようと引くと、猫が豆粒になる）
	neededDistance = std::max(neededDistance, std::min(neededSoftDistance, neededDistance + CAMERA_SOFT_MAX_EXTRA_PULL));
	const float goalDistance = std::min(neededDistance, CAMERA_MAX_DISTANCE);
	m_cameraGoalDistance = goalDistance;

	if (!m_isCameraSnapped)
	{
		m_cameraTarget = goalTarget;
		m_cameraDistance = goalDistance;
		m_cameraDistanceSpeed = 0.0f;
		m_isCameraSnapped = true;
		return;
	}

	// 注視点は、残りの距離の一定の割合ずつ近づく。フレームの長さが変わっても、同じ速さで追いつくようにしてある
	const float blend = 1.0f - std::exp(-CAMERA_FOLLOW_SPEED * deltaSec);
	m_cameraTarget = Vec2::Lerp(m_cameraTarget, goalTarget, blend);

	// 距離は、臨界減衰のばねで動かす（動き始めと止まり際がなめらかで、目標が小刻みに動いても画面が震えない）。
	// 引くときは硬いばね（早く危ないものを見せる）、寄るときは柔らかいばね（ゆっくり寄る）
	const float spring = (goalDistance > m_cameraDistance) ? CAMERA_ZOOM_OUT_SPRING : CAMERA_ZOOM_IN_SPRING;
	const float damping = 2.0f * std::sqrt(spring);
	const float stepSec = std::min(deltaSec, YAW_MAX_STEP_SEC);
	const float acceleration = spring * (goalDistance - m_cameraDistance) - damping * m_cameraDistanceSpeed;
	m_cameraDistanceSpeed += acceleration * stepSec;
	m_cameraDistance = std::clamp(m_cameraDistance + m_cameraDistanceSpeed * stepSec, CAMERA_MIN_DISTANCE, CAMERA_MAX_DISTANCE);
}

void GameView::CollectFramePoints(const Game& game)
{
	m_framePoints.clear();

	// 猫 2 体（合体中は 1P の位置に 1 体）。足元の四方に余白をとった点と、羽の先の高さの点
	const int catCount = game.IsFused() ? 1 : Game::PLAYER_COUNT;
	const Vec2 right = GetScreenRight();
	const Vec2 forward = GetScreenForward();
	for (int i = 0; i < catCount; i++)
	{
		const Vec2 position = game.GetPlayer(i).position;
		const Vec2 sideOffset = right * CAMERA_CAT_MARGIN;
		const Vec2 depthOffset = forward * CAMERA_CAT_MARGIN;
		m_framePoints.push_back(ToWorld(position + sideOffset, 0.0f));
		m_framePoints.push_back(ToWorld(position - sideOffset, 0.0f));
		m_framePoints.push_back(ToWorld(position + depthOffset, CAMERA_CAT_TOP_HEIGHT));
		m_framePoints.push_back(ToWorld(position - depthOffset, 0.0f));
	}

	// 雑魚の敵。体の左右と、奥・手前の端。弾を撃つ敵は遠くから撃つので、広めの範囲まで収める
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying() || enemy.IsGone())
		{
			continue;
		}
		const EnemyKind kind = enemy.GetKind();
		const bool isShooter = (kind == EnemyKind::Ranged || kind == EnemyKind::Turret);
		const float nearDistance = isShooter ? THREAT_SHOOTER_NEAR : THREAT_MELEE_NEAR;
		const float farDistance = isShooter ? THREAT_SHOOTER_FAR : THREAT_MELEE_FAR;
		const float radius = enemy.GetSpec().radius;
		const Vec2 position = enemy.GetPosition();
		AddThreatPoint(game, ToWorld(position + right * radius, 0.0f), nearDistance, farDistance);
		AddThreatPoint(game, ToWorld(position - right * radius, 0.0f), nearDistance, farDistance);
		AddThreatPoint(game, ToWorld(position + forward * radius, radius * 2.0f), nearDistance, farDistance);
		AddThreatPoint(game, ToWorld(position - forward * radius, 0.0f), nearDistance, farDistance);
	}

	// 敵の弾
	for (const Bullet& bullet : game.GetBullets())
	{
		if (bullet.isEnemyBullet)
		{
			AddThreatPoint(game, ToWorld(bullet.position, 0.5f), THREAT_BULLET_NEAR, THREAT_BULLET_FAR);
		}
	}

	// 雑魚の範囲攻撃の予告。円の四方の端
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		const Vec2 offsets[] = { right * warning.radius, right * -warning.radius, forward * warning.radius, forward * -warning.radius };
		for (const Vec2& offset : offsets)
		{
			AddThreatPoint(game, ToWorld(warning.center + offset, 0.0f), THREAT_AOE_NEAR, THREAT_AOE_FAR);
		}
	}

	// ボス。体はいつも収める（いちばんの脅威なので）。のしかかりの予備動作に入ったら、跳んだ時の高さまで収める
	const Enemy* bossEnemy = game.GetBossEnemy();
	if (bossEnemy != nullptr)
	{
		const Boss& boss = game.GetBoss();
		const Vec2 position = bossEnemy->GetPosition();
		m_framePoints.push_back(ToWorld(position + right * Boss::BODY_RADIUS, 0.0f));
		m_framePoints.push_back(ToWorld(position - right * Boss::BODY_RADIUS, 0.0f));
		m_framePoints.push_back(ToWorld(position - forward * Boss::BODY_RADIUS, 0.0f));
		m_framePoints.push_back(ToWorld(position, BOSS_TOP_HEIGHT));

		// 出ている予告。形ごとに端の点をとる。大きすぎる予告は、中心から BOSS_ZONE_FRAME_LIMIT までに切る
		for (const BossZone& zone : boss.GetZones())
		{
			if (zone.elapsedSec < 0.0f)
			{
				continue;
			}
			const float reach = std::min(zone.radius, BOSS_ZONE_FRAME_LIMIT);
			switch (zone.shape)
			{
			case ZoneShape::Circle:
			case ZoneShape::Donut:
			{
				const Vec2 offsets[] = { right * reach, right * -reach, forward * reach, forward * -reach };
				for (const Vec2& offset : offsets)
				{
					AddThreatPoint(game, ToWorld(zone.center + offset, 0.0f), THREAT_BOSS_ZONE_NEAR, THREAT_BOSS_ZONE_FAR);
				}
				// 輪は、内側の安全な円の端も必ず収める（逃げ込む先なので）
				if (zone.shape == ZoneShape::Donut)
				{
					const float inner = zone.innerRadius;
					const Vec2 innerOffsets[] = { right * inner, right * -inner, forward * inner, forward * -inner };
					for (const Vec2& offset : innerOffsets)
					{
						m_framePoints.push_back(ToWorld(zone.center + offset, 0.0f));
					}
				}
				break;
			}
			case ZoneShape::Sector:
			{
				// 扇の要と、両端・まん中の先
				const float baseAngle = std::atan2(zone.direction.y, zone.direction.x);
				const float angles[] = { baseAngle - zone.halfAngleRad, baseAngle, baseAngle + zone.halfAngleRad };
				AddThreatPoint(game, ToWorld(zone.center, 0.0f), THREAT_BOSS_ZONE_NEAR, THREAT_BOSS_ZONE_FAR);
				for (float angle : angles)
				{
					const Vec2 tip = zone.center + Vec2(std::cos(angle), std::sin(angle)) * reach;
					AddThreatPoint(game, ToWorld(tip, 0.0f), THREAT_BOSS_ZONE_NEAR, THREAT_BOSS_ZONE_FAR);
				}
				break;
			}
			case ZoneShape::Rect:
			{
				// 長方形の四隅
				const Vec2 side(-zone.direction.y, zone.direction.x);
				const Vec2 tip = zone.center + zone.direction * reach;
				const Vec2 corners[] = { zone.center + side * zone.halfWidth, zone.center - side * zone.halfWidth, tip + side * zone.halfWidth, tip - side * zone.halfWidth };
				for (const Vec2& corner : corners)
				{
					AddThreatPoint(game, ToWorld(corner, 0.0f), THREAT_BOSS_ZONE_NEAR, THREAT_BOSS_ZONE_FAR);
				}
				break;
			}
			}
		}
	}

	// ここから後ろは「なるべく収める点」。のしかかりの予備動作に入ったら、跳んだボスの高さの点を足す（上へ振って、少しだけ引く）
	m_softFramePointStart = m_framePoints.size();
	if (bossEnemy != nullptr)
	{
		const Boss& boss = game.GetBoss();
		if (boss.GetState() == BossState::Casting && boss.GetAttack() == BossAttack::BodySlam)
		{
			m_framePoints.push_back(ToWorld(bossEnemy->GetPosition(), BOSS_SLAM_FRAME_HEIGHT));
		}
	}
}

void GameView::AddThreatPoint(const Game& game, const XMFLOAT3& point, float nearDistance, float farDistance)
{
	// いちばん近い猫を探す
	const Vec2 flat(point.x, point.z);
	const int catCount = game.IsFused() ? 1 : Game::PLAYER_COUNT;
	Vec2 nearestCat = game.GetPlayer(0).position;
	for (int i = 1; i < catCount; i++)
	{
		const Vec2 position = game.GetPlayer(i).position;
		if ((position - flat).Length() < (nearestCat - flat).Length())
		{
			nearestCat = position;
		}
	}

	// 近いほど 1、遠いほど 0。間は Ease でなめらかにつなぐ（敵が範囲を出入りしても、カメラが急に動かないように）
	const float distance = (flat - nearestCat).Length();
	const float weight = 1.0f - Ease((distance - nearDistance) / (farDistance - nearDistance));
	if (weight <= 0.0f)
	{
		return;
	}
	const Vec2 pulled = nearestCat + (flat - nearestCat) * weight;
	m_framePoints.push_back(XMFLOAT3(pulled.x, point.y * weight, pulled.y));
}

// 1P が画面の左、2P が画面の右に見える側へ、カメラをばねで回り込ませる。
// 左右が入れ替わると「左手の猫が右にいる」状態になって操作しにくいので、いつも同じ並びに見えるようにする。
// 考え方は就職作品の FollowCamera と同じ（2体を結ぶ線から目標の角度を出し、臨界減衰のばねで追う）
void GameView::UpdateCameraYaw(const Vec2& fromPlayer1ToPlayer2, float deltaSec)
{
	// 重なっていると線の向きが決まらず、角度が飛ぶ。今の角度を保つ
	const float separation = fromPlayer1ToPlayer2.Length();
	if (separation < YAW_MIN_SEPARATION)
	{
		m_cameraYawVelocity = 0.0f;
		return;
	}

	// 目標の角度：2体を結ぶ線が「画面の右」になる角度
	const float targetYaw = std::atan2(-fromPlayer1ToPlayer2.y, fromPlayer1ToPlayer2.x);

	// 角度は1周でつながっているので、差を -180～180 度に畳んで「近いほうの回り方」を選ぶ
	float difference = targetYaw - m_cameraYawRad;
	while (difference > XM_PI) { difference -= XM_2PI; }
	while (difference < -XM_PI) { difference += XM_2PI; }

	// 2体が近いほど、ばねを弱くしてゆっくり回す
	const float closeness = std::clamp(separation / YAW_FULL_SPEED_SEPARATION, 0.0f, 1.0f);
	const float spring = YAW_SPRING * std::max(closeness * closeness, YAW_MIN_SPEED_RATIO);

	// 離れているほど強く引かれ、速く回っているほど強く止められる。減衰を 2√(ばね) にすると、行き過ぎずに最速で着く
	const float damping = 2.0f * std::sqrt(spring);
	const float acceleration = spring * difference - damping * m_cameraYawVelocity;

	const float stepSec = std::min(deltaSec, YAW_MAX_STEP_SEC);
	m_cameraYawVelocity += acceleration * stepSec;
	m_cameraYawRad += m_cameraYawVelocity * stepSec;
}

void GameView::StartEnemyIntroduction(EnemyKind kind, const Vec2& position, float radius)
{
	const int kindIndex = static_cast<int>(kind);
	if (kindIndex < 0 || kindIndex >= INTRODUCED_KIND_COUNT || m_isKindIntroduced[kindIndex] || m_cutscene.isActive)
	{
		return;
	}
	m_isKindIntroduced[kindIndex] = true;

	m_cutscene = Cutscene();
	m_cutscene.isActive = true;
	m_cutscene.pausesGame = true;
	m_cutscene.focus = position;
	m_cutscene.focusHeight = radius;
	m_cutscene.distance = CUTSCENE_ENEMY_DISTANCE;
	m_cutscene.durationSec = CUTSCENE_IN_SEC + CUTSCENE_HOLD_SEC + CUTSCENE_OUT_SEC;
	m_cutscene.captionKind = kindIndex;
}

void GameView::UpdateCutscene(const Game& game, float deltaSec)
{
	if (!m_cutscene.isActive)
	{
		return;
	}

	// ゲームが止まっている間も、カメラは本当の時間で動かす
	m_cutscene.elapsedSec += deltaSec;
	if (m_cutscene.followsPlayer)
	{
		m_cutscene.focus = game.GetPlayer(0).position;
	}
	if (m_cutscene.followsBoss)
	{
		const Enemy* bossEnemy = game.GetBossEnemy();
		if (bossEnemy != nullptr)
		{
			m_cutscene.focus = bossEnemy->GetPosition();
		}

		// 落ちてくる間は、見る高さをボスの高さの半分くらいまで上げて、空から来るのが画面に入るようにする。
		// 着地に合わせて、見る高さも地面近くまで下りてくる
		const float fallHeight = std::min(BossView::GetIntroFallHeight(game.GetBoss()), CUTSCENE_MAX_LOOK_UP_HEIGHT);
		m_cutscene.focusHeight = CUTSCENE_BOSS_HEIGHT + fallHeight * 0.5f;
	}

	// 終わったら片づける。遊んでいる最中でなくなったとき（ゲームオーバーなど）も、そこでやめる
	if (m_cutscene.elapsedSec >= m_cutscene.durationSec || game.GetState() != GameState::Playing)
	{
		m_cutscene.isActive = false;
	}
}

bool GameView::IsFreezingGame() const
{
	if (m_impact.IsFreezingGame())
	{
		return true;
	}

	// 敵の紹介は、カメラが寄りきっている間だけ止める。
	// 寄っていく間は止めない（止めると、敵が地面からふくらんで出てくる動きまで止まって、何もいない所を映してしまう）
	const bool isHolding = (m_cutscene.elapsedSec >= CUTSCENE_IN_SEC && m_cutscene.elapsedSec < m_cutscene.durationSec - CUTSCENE_OUT_SEC);
	return m_cutscene.isActive && m_cutscene.pausesGame && isHolding;
}

const ImpactEffects& GameView::GetImpact() const
{
	return m_impact;
}

float GameView::GetCutsceneAmount() const
{
	if (!m_cutscene.isActive)
	{
		return 0.0f;
	}

	// 寄っていく（0→1）と、戻っていく（1→0）を掛け合わせる。どちらもなめらかなカーブにして、急に動いて酔わないようにする
	const float goingIn = Ease(m_cutscene.elapsedSec / CUTSCENE_IN_SEC);
	const float goingOut = 1.0f - Ease((m_cutscene.elapsedSec - (m_cutscene.durationSec - CUTSCENE_OUT_SEC)) / CUTSCENE_OUT_SEC);
	return goingIn * goingOut;
}

int GameView::GetCutsceneCaptionKind() const
{
	return m_cutscene.isActive ? m_cutscene.captionKind : NO_CAPTION;
}

void GameView::SnapCamera()
{
	m_isCameraSnapped = false;
}

std::string GameView::GetCameraReport(const Game& game, const Camera& camera, int screenHeight) const
{
	const XMMATRIX viewProjection = camera.GetViewMatrix() * camera.GetUnjitteredProjectionMatrix();

	// 3D の点を、画面の位置（-1～1。上が +）にする。カメラの後ろにある点は、画面の外として扱う
	auto project = [&viewProjection](const XMFLOAT3& point, XMFLOAT2& screen)
	{
		const XMVECTOR clip = XMVector4Transform(XMVectorSet(point.x, point.y, point.z, 1.0f), viewProjection);
		const float w = XMVectorGetW(clip);
		if (w <= 0.0f)
		{
			return false;
		}
		screen = XMFLOAT2(XMVectorGetX(clip) / w, XMVectorGetY(clip) / w);
		return true;
	};
	auto isOnScreen = [&project](const XMFLOAT3& point)
	{
		XMFLOAT2 screen;
		return project(point, screen) && std::abs(screen.x) <= 1.0f && std::abs(screen.y) <= 1.0f;
	};

	// 猫の画面上の高さ：体の下の端から羽の先までの縦の線を映したときの長さ（ピクセル）。2 体の大きいほう
	float catPixels = 0.0f;
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		const Vec2 position = game.GetPlayer(i).position;
		XMFLOAT2 bottom;
		XMFLOAT2 top;
		if (project(ToWorld(position, CAT_HOVER_HEIGHT - CAT_SCALE * CAT_REPORT_BELOW), bottom)
			&& project(ToWorld(position, CAT_HOVER_HEIGHT + CAT_SCALE * CAT_REPORT_ABOVE), top))
		{
			catPixels = std::max(catPixels, (top.y - bottom.y) * 0.5f * static_cast<float>(screenHeight));
		}
	}

	int enemyOutside = 0;
	int enemyCount = 0;
	std::ostringstream outsideDistances;
	outsideDistances.setf(std::ios::fixed);
	outsideDistances.precision(1);
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying() || enemy.IsGone())
		{
			continue;
		}
		enemyCount++;
		if (!isOnScreen(ToWorld(enemy.GetPosition(), 0.3f)))
		{
			enemyOutside++;
			// 画面の外の敵が、近いほうの猫からどれだけ離れているか（遠い敵は、外にいてよい）
			const float toCat1 = (enemy.GetPosition() - game.GetPlayer(0).position).Length();
			const float toCat2 = (enemy.GetPosition() - game.GetPlayer(1).position).Length();
			outsideDistances << " " << std::min(toCat1, toCat2);
		}
	}
	int bulletOutside = 0;
	for (const Bullet& bullet : game.GetBullets())
	{
		if (bullet.isEnemyBullet && !isOnScreen(ToWorld(bullet.position, 0.5f)))
		{
			bulletOutside++;
		}
	}
	int aoeOutside = 0;
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		aoeOutside += isOnScreen(ToWorld(warning.center, 0.0f)) ? 0 : 1;
	}
	const Enemy* bossEnemy = game.GetBossEnemy();
	const char* bossText = (bossEnemy == nullptr) ? "none" : (isOnScreen(ToWorld(bossEnemy->GetPosition(), 1.0f)) ? "in" : "OUT");

	const XMFLOAT3 position = camera.GetPosition();
	const XMFLOAT3 target = camera.GetTarget();
	std::ostringstream text;
	text.setf(std::ios::fixed);
	text.precision(2);
	text << "camera pos (" << position.x << ", " << position.y << ", " << position.z << ")"
		<< " target (" << target.x << ", " << target.y << ", " << target.z << ")"
		<< " distance " << m_cameraDistance << " (goal " << m_cameraGoalDistance << ")"
		<< " catPx " << catPixels
		<< " enemiesOut " << enemyOutside << "/" << enemyCount << " (m from cat:" << outsideDistances.str() << ")"
		<< " enemyBulletsOut " << bulletOutside
		<< " aoeOut " << aoeOutside
		<< " boss " << bossText;
	return text.str();
}

Vec2 GameView::GetScreenRight() const
{
	return Vec2(std::cos(m_cameraYawRad), -std::sin(m_cameraYawRad));
}

Vec2 GameView::GetScreenForward() const
{
	return Vec2(std::sin(m_cameraYawRad), std::cos(m_cameraYawRad));
}

void GameView::HandleEvents(const Game& game)
{
	for (const GameEvent& event : game.GetEvents())
	{
		switch (event.kind)
		{
		case GameEventKind::RingHit:
			// 金色の火花を大きく散らし、白い芯と、地面を走る輪を足す（いちばん気持ちよくしたい瞬間）
			m_particles.EmitBurst(ToWorld(event.position, 0.7f), Scale(RING_COLOR, 0.9f), 42, 8.5f, 0.55f, 0.16f, m_random);
			m_particles.EmitBurst(ToWorld(event.position, 0.7f), WHITE_SPARK_COLOR, 14, 4.0f, 0.3f, 0.10f, m_random);
			EmitGroundRing(event.position, 0.3f, 7.0f, Scale(RING_COLOR, 0.8f), 26, 0.45f, 0.13f);
			AddFlash(event.position, 0.8f, RING_COLOR, 4.5f, 0.18f);
			break;
		case GameEventKind::BulletHit:
			m_particles.EmitBurst(ToWorld(event.position, 0.7f), Scale(PLAYER_BULLET_COLOR, 0.8f), 16, 5.5f, 0.35f, 0.12f, m_random);
			break;
		case GameEventKind::EnemyKilled:
		{
			// はじけた体のしぶきを、その敵の色で飛ばす（何を倒したかが色で分かる）。白い粒と、地面を走る輪も足す
			XMFLOAT3 bodyColor(0.10f, 0.70f, 0.14f);
			for (const Enemy& enemy : game.GetEnemies())
			{
				if (enemy.IsDying() && Vec2::Distance(enemy.GetPosition(), event.position) < 0.01f)
				{
					bodyColor = EnemyColor(enemy.GetKind());
				}
			}
			m_particles.EmitBurst(ToWorld(event.position, 0.5f), Scale(bodyColor, 9.0f), 80, 11.0f, 0.9f, 0.24f, m_random);
			m_particles.EmitBurst(ToWorld(event.position, 0.5f), XMFLOAT3(6.0f, 6.0f, 5.0f), 50, 7.0f, 0.6f, 0.15f, m_random);
			EmitGroundRing(event.position, event.radius, 9.0f, Scale(bodyColor, 8.0f), 44, 0.6f, 0.16f);
			EmitFountain(event.position, 0.4f, Scale(bodyColor, 9.0f), 36, 9.0f);
			// 輪の広がる範囲は、敵の体の 2.6 倍まで（4 倍だと、となりにいる猫や別の敵まで光の中に入って、見えなくなっていた）
			m_blasts.push_back({ event.position, event.radius * 2.6f, Scale(bodyColor, KILL_BLAST_BRIGHTNESS), 0.0f, BLAST_LIFE_SEC * 0.7f });
			// 床を照らす光は控えめにする（強いと、床に白い円盤ができて、近くの猫と予告の輪が見えなくなる）。派手さは、広がる輪と火花で出す
			AddFlash(event.position, 0.9f, XMFLOAT3(6.0f, 5.2f, 4.0f), 4.5f, 0.3f);
			break;
		}
		case GameEventKind::PlayerHurt:
			// 食らった猫のまわりに、赤い粒と、赤い輪と、赤い光
			m_particles.EmitBurst(ToWorld(event.position, 0.8f), XMFLOAT3(9.0f, 0.8f, 0.5f), 70, 9.0f, 0.6f, 0.18f, m_random);
			EmitGroundRing(event.position, 0.4f, 8.0f, XMFLOAT3(8.0f, 0.7f, 0.4f), 32, 0.5f, 0.15f);
			m_blasts.push_back({ event.position, 1.9f, XMFLOAT3(3.2f, 0.35f, 0.2f), 0.0f, BLAST_LIFE_SEC * 0.7f });
			AddFlash(event.position, 1.0f, XMFLOAT3(16.0f, 2.0f, 1.2f), 6.0f, 0.3f);
			break;
		case GameEventKind::EnemySpawned:
		{
			// 出てくる場所に、その敵の色の輪と、立ち昇る粒を出す
			const EnemyKind kind = static_cast<EnemyKind>(event.value);
			const XMFLOAT3 bodyColor = EnemyColor(kind);
			m_blasts.push_back({ event.position, event.radius * 3.2f, Scale(bodyColor, SPAWN_BLAST_BRIGHTNESS), 0.0f, BLAST_LIFE_SEC });
			EmitRisingSparks(event.position, event.radius * 1.6f, Scale(bodyColor, 7.0f), 40);
			EmitGroundRing(event.position, event.radius * 0.5f, 5.0f, Scale(bodyColor, 6.0f), 28, 0.5f, 0.14f);
			AddFlash(event.position, 0.6f, Scale(bodyColor, 5.0f), 3.0f, 0.35f);

			// 初めて出てくる種類なら、カメラを寄せて紹介する（練習中は、説明の邪魔になるのでやらない）
			if (!game.IsTutorial())
			{
				StartEnemyIntroduction(kind, event.position, event.radius);
			}
			break;
		}
		case GameEventKind::BossAppeared:
			// ボスの登場は、ゲームを止めずに、落ちてきてほえ終わるまでカメラを寄せ続ける
			m_cutscene = Cutscene();
			m_cutscene.isActive = true;
			m_cutscene.followsBoss = true;
			m_cutscene.focus = event.position;
			m_cutscene.focusHeight = CUTSCENE_BOSS_HEIGHT;
			m_cutscene.distance = CUTSCENE_BOSS_DISTANCE;
			m_cutscene.pitchRad = CUTSCENE_BOSS_PITCH_RAD;
			m_cutscene.durationSec = Boss::INTRO_SEC;
			break;
		case GameEventKind::AoeExploded:
			// 予告円が埋まった瞬間。「円の中ぜんぶが攻撃された」と分かるよう、範囲いっぱいに光と火の粉を出す
			m_blasts.push_back({ event.position, event.radius, Scale(AOE_COLOR, AOE_BLAST_BRIGHTNESS), 0.0f, BLAST_LIFE_SEC });
			m_particles.EmitBurst(ToWorld(event.position, 0.2f), Scale(AOE_COLOR, 1.2f), 60, 7.0f, 0.55f, 0.18f, m_random);
			EmitRisingSparks(event.position, event.radius, Scale(AOE_COLOR, 1.3f), 70);
			EmitGroundRing(event.position, event.radius, 5.0f, Scale(AOE_COLOR, 1.2f), 48, 0.5f, 0.15f);
			AddFlash(event.position, 0.9f, Scale(AOE_COLOR, 2.6f), event.radius * 3.0f, 0.3f);
			break;
		case GameEventKind::LightningStruck:
			m_bolts.push_back({ event.position, 0.0f, BOLT_LIFE_SEC, m_random.NextRange(0.0f, 10.0f) });
			m_particles.EmitBurst(ToWorld(event.position, 0.6f), Scale(LIGHTNING_COLOR, 0.9f), 80, 9.5f, 0.45f, 0.14f, m_random);
			EmitGroundRing(event.position, 0.3f, 8.0f, Scale(LIGHTNING_COLOR, 0.8f), 30, 0.4f, 0.13f);
			EmitFountain(event.position, 0.3f, Scale(LIGHTNING_COLOR, 0.9f), 30, 8.0f);
			AddFlash(event.position, 1.2f, Scale(LIGHTNING_COLOR, 2.0f), 8.0f, 0.22f);
			break;
		case GameEventKind::BossLanded:
			// 着地の衝撃。土ぼこりの色の輪を広げて、画面を揺らす
			m_blasts.push_back({ event.position, event.radius, XMFLOAT3(1.6f, 1.3f, 0.9f), 0.0f, BLAST_LIFE_SEC });
			m_particles.EmitBurst(ToWorld(event.position, 0.3f), XMFLOAT3(3.0f, 2.4f, 1.6f), 160, 12.0f, 0.8f, 0.22f, m_random);
			EmitGroundRing(event.position, 2.5f, 13.0f, XMFLOAT3(3.4f, 2.6f, 1.6f), 90, 0.8f, 0.2f);
			EmitRisingSparks(event.position, event.radius, XMFLOAT3(3.0f, 2.2f, 1.4f), 60);
			m_impact.Shake(SHAKE_AMPLITUDE);
			break;
		case GameEventKind::BossRoared:
			// 声が地面を走っていくように、輪を広げる
			EmitGroundRing(event.position, 2.0f, 15.0f, Scale(AOE_COLOR, 1.0f), 80, 0.7f, 0.16f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			break;
		case GameEventKind::BossStruck:
			// 大きな攻撃ほど、当たっていなくても画面を揺らして重さを伝える
			if (event.radius >= SHAKE_BLAST_RADIUS)
			{
				m_impact.Shake(SHAKE_AMPLITUDE);
			}
			AddFlash(event.position, 1.0f, Scale(AOE_COLOR, 2.4f), std::min(event.radius * 2.0f, 14.0f), 0.3f);
			break;
		case GameEventKind::BossGimmickCleared:
			m_particles.EmitBurst(ToWorld(event.position, 0.8f), XMFLOAT3(2.4f, 8.5f, 7.0f), 60, 8.0f, 0.7f, 0.16f, m_random);
			EmitRisingSparks(event.position, std::max(event.radius, 1.0f), XMFLOAT3(2.4f, 8.5f, 7.0f), 40);
			AddFlash(event.position, 1.0f, XMFLOAT3(5.0f, 14.0f, 12.0f), event.radius * 3.0f, 0.35f);
			break;
		case GameEventKind::BossBroken:
			// ため咆哮を止めた。全部を同じ瞬間に出さず「一瞬止まる（ヒットストップ）→ 光と揺れ → 少し遅れて金の粒 → 知らせの帯」の順に見せる。
			// ここでは光と揺れだけ。金の粒は BREAK_BURST_DELAY_SEC 後、帯は GameHud が BREAK_BANNER_DELAY_SEC 後に出す
			AddFlash(event.position, 2.5f, Scale(RING_COLOR, 2.0f), 16.0f, 0.5f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			m_delayedEffects.push_back({ DelayedEffectKind::BreakBurst, event.position, BREAK_BURST_DELAY_SEC });
			m_secondsSinceBossBroken = 0.0f;
			break;
		case GameEventKind::BossDefeated:
			// 倒した瞬間は、白い光と揺れだけ。止まった後に白い粒と地面の輪、さらに少し遅れて金の噴水を出す
			AddFlash(event.position, 2.5f, XMFLOAT3(16.0f, 14.0f, 10.0f), 18.0f, 0.7f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			m_delayedEffects.push_back({ DelayedEffectKind::DefeatBurst, event.position, DEFEAT_BURST_DELAY_SEC });
			m_delayedEffects.push_back({ DelayedEffectKind::DefeatFountain, event.position, DEFEAT_FOUNTAIN_DELAY_SEC });
			break;
		case GameEventKind::ShardsDropped:
			// ボスから、金色の粒が四方へ飛び散る
			m_particles.EmitBurst(ToWorld(event.position, 2.0f), Scale(FUSION_COLOR, 1.0f), 110, 12.0f, 0.9f, 0.2f, m_random);
			EmitFountain(event.position, 2.0f, Scale(FUSION_COLOR, 1.0f), 50, 10.0f);
			break;
		case GameEventKind::ShardCollected:
			m_particles.EmitBurst(ToWorld(event.position, SHARD_HEIGHT), Scale(FUSION_COLOR, 1.0f), 30, 6.0f, 0.5f, 0.15f, m_random);
			EmitFountain(event.position, SHARD_HEIGHT, Scale(FUSION_COLOR, 0.9f), 12, 6.0f);
			AddFlash(event.position, SHARD_HEIGHT, FUSION_COLOR, 4.0f, 0.25f);
			break;
		case GameEventKind::FusionReady:
			// 2体の足元から金色の粒を立ち昇らせて、「合体できる」と知らせる
			for (int i = 0; i < Game::PLAYER_COUNT; i++)
			{
				EmitRisingSparks(game.GetPlayer(i).position, 0.9f, Scale(FUSION_COLOR, 1.0f), 40);
				EmitGroundRing(game.GetPlayer(i).position, 0.4f, 5.0f, Scale(FUSION_COLOR, 0.9f), 24, 0.5f, 0.13f);
			}
			break;
		case GameEventKind::FusionStarted:
			// 2体の色（紫・水色）と金色の粒を大きく散らし、地面に金色の輪を走らせて、カメラを一瞬寄せる
			m_particles.EmitBurst(ToWorld(event.position, 1.0f), Scale(CAT_PALETTES[0].light, 2.0f), 90, 11.0f, 0.9f, 0.22f, m_random);
			m_particles.EmitBurst(ToWorld(event.position, 1.0f), Scale(CAT_PALETTES[1].light, 2.0f), 90, 11.0f, 0.9f, 0.22f, m_random);
			// 金の粒・地面の輪・噴水は、2 体の色が混ざった後（止まった後）に少し遅らせて出す（全部が同じ瞬間に出ないように）
			m_delayedEffects.push_back({ DelayedEffectKind::FusionGoldBurst, event.position, FUSION_GOLD_DELAY_SEC });
			m_blasts.push_back({ event.position, 6.0f, Scale(FUSION_COLOR, 0.35f), 0.0f, BLAST_LIFE_SEC });
			AddFlash(event.position, 1.5f, Scale(FUSION_COLOR, 2.0f), 16.0f, 0.5f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			m_cutscene = Cutscene();
			m_cutscene.isActive = true;
			m_cutscene.followsPlayer = true;
			m_cutscene.focus = event.position;
			m_cutscene.focusHeight = FUSION_HOVER_HEIGHT;
			m_cutscene.distance = FUSION_CAMERA_DISTANCE;
			m_cutscene.durationSec = FUSION_CAMERA_SEC;
			break;
		case GameEventKind::FusionEnded:
			m_particles.EmitBurst(ToWorld(event.position, 1.0f), Scale(FUSION_COLOR, 0.9f), 80, 9.0f, 0.7f, 0.2f, m_random);
			EmitGroundRing(event.position, 0.5f, 7.0f, Scale(FUSION_COLOR, 0.8f), 40, 0.5f, 0.14f);
			m_blasts.push_back({ event.position, 3.0f, Scale(FUSION_COLOR, 0.25f), 0.0f, BLAST_LIFE_SEC * 0.7f });
			break;
		case GameEventKind::ShockwaveBurst:
			m_blasts.push_back({ event.position, event.radius, Scale(RING_COLOR, SHOCKWAVE_BLAST_BRIGHTNESS), 0.0f, BLAST_LIFE_SEC });
			// 衝撃波は広いので、床を照らす光は弱く・狭くする（金色の円盤が、中にいる猫と予告を隠していた）
			AddFlash(event.position, 0.8f, Scale(RING_COLOR, 0.4f), event.radius * 1.5f, 0.2f);

			// 輪といっしょに、金色の粒も外へ走らせる。粒は空気で減速するので、輪の端に届くよう、半径の約 3.3 倍の速さで出す
			EmitGroundRing(event.position, 0.5f, event.radius * 3.3f, Scale(RING_COLOR, 0.7f), 60, 0.5f, 0.14f);
			break;
		case GameEventKind::Dodged:
			// よけた！ 猫の足元から、水色の輪と粒を広げて「今のはうまかった」と伝える
			m_particles.EmitBurst(ToWorld(event.position, 0.9f), DODGE_COLOR, 46, 7.5f, 0.55f, 0.15f, m_random);
			EmitGroundRing(event.position, 0.5f, 8.0f, DODGE_COLOR, 40, 0.5f, 0.14f);
			EmitFountain(event.position, 0.3f, Scale(DODGE_COLOR, 0.8f), 24, 6.5f);
			// よけた猫そのものが光の中に沈まないよう、足元の円盤は小さく、床を照らす光は弱く・狭くする（輪と粒が主役）
			m_blasts.push_back({ event.position, 1.6f, Scale(DODGE_COLOR, DODGE_BLAST_BRIGHTNESS), 0.0f, BLAST_LIFE_SEC * 0.7f });
			AddFlash(event.position, 1.0f, Scale(DODGE_COLOR, 0.8f), 3.5f, 0.3f);
			break;
		default:
			break;
		}
	}
}

void GameView::EmitRisingSparks(const Vec2& center, float radius, const XMFLOAT3& color, int count)
{
	for (int i = 0; i < count; i++)
	{
		// 円の中に、かたよりなく散らす（半径に平方根を掛けないと、真ん中に集まってしまう）
		const float angle = m_random.NextRange(0.0f, XM_2PI);
		const float distance = radius * std::sqrt(m_random.NextFloat());
		const XMFLOAT3 position(center.x + std::cos(angle) * distance, 0.1f, center.y + std::sin(angle) * distance);
		const XMFLOAT3 velocity(m_random.NextRange(-0.5f, 0.5f), m_random.NextRange(2.5f, 5.5f), m_random.NextRange(-0.5f, 0.5f));
		m_particles.EmitOne(position, velocity, color, m_random.NextRange(0.4f, 0.8f), 0.16f, 0.4f);
	}
}

void GameView::EmitGroundRing(const Vec2& center, float radius, float speed, const XMFLOAT3& color, int count, float lifeSec, float size)
{
	for (int i = 0; i < count; i++)
	{
		// 輪の上に等間隔で並べて（少しだけずらす）、中心から外へ向かって走らせる
		const float angle = (static_cast<float>(i) + m_random.NextFloat()) / static_cast<float>(count) * XM_2PI;
		const Vec2 direction(std::cos(angle), std::sin(angle));
		const float particleSpeed = speed * m_random.NextRange(0.75f, 1.0f);
		const XMFLOAT3 position(center.x + direction.x * radius, 0.15f, center.y + direction.y * radius);
		const XMFLOAT3 velocity(direction.x * particleSpeed, m_random.NextRange(0.3f, 1.6f), direction.y * particleSpeed);
		m_particles.EmitOne(position, velocity, color, lifeSec * m_random.NextRange(0.7f, 1.0f), size, 0.25f);
	}
}

void GameView::EmitFountain(const Vec2& center, float height, const XMFLOAT3& color, int count, float speed)
{
	for (int i = 0; i < count; i++)
	{
		// ほぼ真上へ。横へは少しだけ広げる
		const float angle = m_random.NextRange(0.0f, XM_2PI);
		const float flatSpeed = speed * m_random.NextRange(0.05f, 0.4f);
		const XMFLOAT3 velocity(std::cos(angle) * flatSpeed, speed * m_random.NextRange(0.6f, 1.0f), std::sin(angle) * flatSpeed);
		m_particles.EmitOne(ToWorld(center, height), velocity, color, m_random.NextRange(0.6f, 1.1f), 0.16f, 1.0f);
	}
}

void GameView::EmitSparkle(const Vec2& position, float height, float spread, const XMFLOAT3& color)
{
	const XMFLOAT3 start(
		position.x + m_random.NextRange(-spread, spread),
		height + m_random.NextRange(-spread, spread) * 0.6f,
		position.y + m_random.NextRange(-spread, spread));
	const XMFLOAT3 velocity(m_random.NextRange(-0.5f, 0.5f), m_random.NextRange(-0.2f, 0.7f), m_random.NextRange(-0.5f, 0.5f));
	m_particles.EmitOne(start, velocity, color, m_random.NextRange(0.45f, 0.9f), m_random.NextRange(0.07f, 0.13f), 0.12f);
}

void GameView::EmitAmbient(const Game& game)
{
	EmitRingTrail(game);
	EmitCatSparkles(game);
	EmitBulletTrails(game);
	EmitAoeEmbers(game);
}

// リングが通った後に、ゆっくり落ちる光の粒を残す。リングの動きの速さと向きが、目で追いやすくなる
void GameView::EmitRingTrail(const Game& game)
{
	const Vec2 ringPosition = game.GetRingPosition();
	for (int i = 0; i < RING_TRAIL_COUNT; i++)
	{
		const XMFLOAT3 position(
			ringPosition.x + m_random.NextRange(-0.3f, 0.3f),
			RING_HEIGHT + m_random.NextRange(-0.35f, 0.35f),
			ringPosition.y + m_random.NextRange(-0.3f, 0.3f));
		const XMFLOAT3 velocity(m_random.NextRange(-0.5f, 0.5f), m_random.NextRange(0.0f, 0.7f), m_random.NextRange(-0.5f, 0.5f));
		m_particles.EmitOne(position, velocity, Scale(RING_COLOR, 0.55f), m_random.NextRange(0.35f, 0.7f), m_random.NextRange(0.08f, 0.14f), 0.25f);
	}
}

// 猫の羽から、その猫の色のきらめきをこぼす。速く動くほどたくさん出るので、よけた道筋が光の帯になって残る
void GameView::EmitCatSparkles(const Game& game)
{
	if (game.IsFused())
	{
		for (int i = 0; i < FUSED_SPARKLE_COUNT; i++)
		{
			EmitSparkle(game.GetPlayer(0).position, FUSION_HOVER_HEIGHT + 0.3f, 0.9f, Scale(FUSION_COLOR, 0.7f));
		}
		return;
	}

	constexpr float FULL_SPEED = 5.0f;
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		// 出す数の期待値（例：1.7 なら、1 粒は必ず出して、もう 1 粒を 70% の確率で出す）
		const PlayerState& player = game.GetPlayer(i);
		const float speedRatio = std::min(player.velocity.Length() / FULL_SPEED, 1.0f);
		const float expected = SPARKLE_IDLE_RATE + speedRatio * SPARKLE_MOVE_RATE;
		int count = static_cast<int>(expected);
		if (m_random.NextFloat() < expected - static_cast<float>(count))
		{
			count++;
		}
		for (int k = 0; k < count; k++)
		{
			EmitSparkle(player.position, CAT_HOVER_HEIGHT + 0.25f, 0.45f, Scale(CAT_PALETTES[i].light, SPARKLE_BRIGHTNESS));
		}
	}
}

// 弾の後ろに、短い光の尾を残す。弾の向きと速さが読みやすくなる（敵の弾は赤、自分の弾は水色）
void GameView::EmitBulletTrails(const Game& game)
{
	for (const Bullet& bullet : game.GetBullets())
	{
		if (m_random.NextFloat() > BULLET_TRAIL_CHANCE)
		{
			continue;
		}
		const XMFLOAT3& color = bullet.isEnemyBullet ? ENEMY_BULLET_COLOR : PLAYER_BULLET_COLOR;
		const XMFLOAT3 position(
			bullet.position.x + m_random.NextRange(-0.08f, 0.08f),
			BULLET_HEIGHT + m_random.NextRange(-0.08f, 0.08f),
			bullet.position.y + m_random.NextRange(-0.08f, 0.08f));
		const XMFLOAT3 velocity(-bullet.direction.x + m_random.NextRange(-0.4f, 0.4f), m_random.NextRange(-0.2f, 0.4f), -bullet.direction.y + m_random.NextRange(-0.4f, 0.4f));
		m_particles.EmitOne(position, velocity, Scale(color, 0.5f), m_random.NextRange(0.2f, 0.4f), 0.11f, 0.0f);
	}
}

// 予告円のふちから、火の粉を上げ続ける。爆発が近づくほど増やして、「もうすぐ来る」と目で分かるようにする
void GameView::EmitAoeEmbers(const Game& game)
{
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		const float progress = std::min(warning.elapsedSec / game.GetAoeWarningSec(), 1.0f);
		const int count = 1 + static_cast<int>(progress * 2.99f);
		for (int i = 0; i < count; i++)
		{
			const float angle = m_random.NextRange(0.0f, XM_2PI);
			const XMFLOAT3 position(warning.center.x + std::cos(angle) * warning.radius, 0.08f, warning.center.y + std::sin(angle) * warning.radius);
			const XMFLOAT3 velocity(m_random.NextRange(-0.3f, 0.3f), m_random.NextRange(1.2f, 2.6f + progress * 2.0f), m_random.NextRange(-0.3f, 0.3f));
			m_particles.EmitOne(position, velocity, Scale(AOE_COLOR, 0.9f), m_random.NextRange(0.35f, 0.7f), 0.13f, 0.1f);
		}
	}
}

void GameView::AddFlash(const Vec2& position, float height, const XMFLOAT3& color, float radius, float lifeSec)
{
	m_flashes.push_back({ ToWorld(position, height), color, radius, 0.0f, lifeSec });
}

void GameView::SetCameraMode(CameraMode mode)
{
	m_cameraMode = mode;
}

void GameView::SetupCamera(Camera& camera, float aspectRatio) const
{
	if (m_cameraMode == CameraMode::Title)
	{
		// 猫は奥（+Z）を向いているので、奥の側へ回り込んで顔を映す。角度をゆっくり振って、止まった絵に見えないようにする
		const float yaw = XM_PI + std::sin(m_timeSec * TITLE_SWAY_SPEED) * TITLE_SWAY_ANGLE_RAD;
		const XMFLOAT3 titleTarget = ToWorld(m_cameraTarget, TITLE_TARGET_HEIGHT);
		const float flat = TITLE_DISTANCE * std::cos(TITLE_PITCH_RAD);
		const XMFLOAT3 titlePosition(
			titleTarget.x + std::sin(yaw) * flat,
			titleTarget.y + TITLE_DISTANCE * std::sin(TITLE_PITCH_RAD),
			titleTarget.z - std::cos(yaw) * flat);
		camera.SetLookAt(titlePosition, titleTarget);
		camera.SetPerspective(CAMERA_FOV_Y_RAD, aspectRatio, 0.5f, 300.0f);
		return;
	}

	XMFLOAT3 target = ToWorld(m_cameraTarget, CAMERA_TARGET_HEIGHT);

	// 揺れ。強さは出来事ごとに違い（リングが当たった＝小さく、食らった＝大きく）、だんだん弱くなる
	const float shake = m_impact.GetShakeAmplitude();
	if (shake > 0.0f)
	{
		target.x += std::sin(m_timeSec * 71.0f) * shake;
		target.z += std::sin(m_timeSec * 53.0f + 1.3f) * shake;
	}

	const float distance = (m_cameraMode == CameraMode::CloseUp) ? CAMERA_CLOSE_UP_DISTANCE : m_cameraDistance;

	// 注視点から手前へ下がり、そこから上へ持ち上げた所にカメラを置く
	// 「画面の奥」の反対側へ下がるので、カメラが回り込むと、下がる向きも一緒に回る
	const Vec2 forward = GetScreenForward();
	const float flat = distance * std::cos(CAMERA_PITCH_RAD);
	XMFLOAT3 position(
		target.x - forward.x * flat,
		target.y + distance * std::sin(CAMERA_PITCH_RAD),
		target.z - forward.y * flat);

	// 敵の登場を見せている間は、「敵に寄ったカメラ」とふだんのカメラの間を、なめらかに行き来する。
	// 寄ったカメラも、回り込みの角度はふだんと同じにしてある（操作の「画面の右」が、途中で変わらないように）
	const float cutsceneAmount = GetCutsceneAmount();
	if (cutsceneAmount > 0.0f)
	{
		const XMFLOAT3 closeTarget = ToWorld(m_cutscene.focus, m_cutscene.focusHeight);
		const float closeFlat = m_cutscene.distance * std::cos(m_cutscene.pitchRad);
		const XMFLOAT3 closePosition(
			closeTarget.x - forward.x * closeFlat,
			closeTarget.y + m_cutscene.distance * std::sin(m_cutscene.pitchRad),
			closeTarget.z - forward.y * closeFlat);
		position = LerpPoint(position, closePosition, cutsceneAmount);
		target = LerpPoint(target, closeTarget, cutsceneAmount);
	}
	camera.SetLookAt(position, target);
	camera.SetPerspective(CAMERA_FOV_Y_RAD, aspectRatio, 0.5f, 300.0f);
}

void GameView::AddToWorld(const Game& game, RenderWorld& world, const Camera& camera) const
{
	// 合体している間は、2体の代わりに、合体した猫を1体だけ描く
	if (game.IsFused())
	{
		AddFusedPlayer(game, world, camera);
	}
	else
	{
		for (int i = 0; i < Game::PLAYER_COUNT; i++)
		{
			AddPlayer(game.GetPlayer(i), i, world);

			// タイトル画面は眺めるだけなので、足元の目印は出さない
			if (m_cameraMode != CameraMode::Title)
			{
				AddPlayerMarker(game.GetPlayer(i), i, world);
			}
		}
	}
	AddShards(game, world, camera);
	AddRing(game, world, camera);
	AddEnemies(game, world);
	AddBullets(game, world, camera);
	AddAoeWarnings(game, world);
	m_bossView.AddToWorld(game, world, camera);
	AddBlasts(world);
	AddBolts(world, camera);
	AddFlashes(world);
	m_particles.AddToWorld(world);
	m_impact.AddToWorld(world, &m_quad, camera);
}

void GameView::AddPlayer(const PlayerState& player, int index, RenderWorld& world) const
{
	const float phase = static_cast<float>(index) * 2.1f;

	// ふわふわ浮いて、進む向きへ少し前のめりになる
	const float bob = std::sin(m_timeSec * 3.2f + phase) * 0.07f;
	const float speedRatio = std::min(player.velocity.Length() / 5.0f, 1.0f);

	// 攻撃を食らった直後：ぽんと跳ね上がって、のけぞりながら横に1回転して、元の姿勢に戻る。
	//   hurtArc … 0→1→0 と山なりに変わる値（跳ねる高さ・のけぞり・つぶれに使う）
	//   hurtSpin … 最初は速く、だんだんゆっくり回って、ちょうど1回転で止まる
	const float hurtProgress = std::min(player.hurtElapsedSec / HURT_MOTION_SEC, 1.0f);
	const float hurtArc = std::sin(hurtProgress * XM_PI);
	const float hurtRemaining = 1.0f - hurtProgress;
	const float hurtSpin = (1.0f - hurtRemaining * hurtRemaining * hurtRemaining) * XM_2PI;
	// タイトル画面は、ロゴやメニューと重ならないよう、前の大きさのまま描く
	const float catScale = (m_cameraMode == CameraMode::Title) ? TITLE_CAT_SCALE : CAT_SCALE;
	const float wide = catScale * (1.0f + 0.14f * hurtArc);
	const float tall = catScale * (1.0f - 0.20f * hurtArc);
	const XMMATRIX body = XMMatrixScaling(wide, tall, wide)
		* XMMatrixRotationX(speedRatio * 0.28f - HURT_LEAN_RAD * hurtArc)
		* XMMatrixRotationY(YawFromDirection(player.facing) + hurtSpin)
		* XMMatrixTranslation(player.position.x, CAT_HOVER_HEIGHT + bob + HURT_HOP_HEIGHT * hurtArc, player.position.y);

	const CatPalette& palette = CAT_PALETTES[index];

	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = palette.fur;
	fur.roughness = 0.62f;
	// 輪郭を、その猫の色（黒猫 = 紫、白猫 = 水色）で光らせる。暗い床・予告の中・演出の光の中でも、形と「どちらの猫か」が読めるように
	fur.rimColor = Scale(palette.glow, CAT_RIM_STRENGTH);

	// 食らった瞬間は体を赤く光らせる。その後、次を食らわない間は白く点滅させる（今は当たらない、と見て分かるように）
	fur.emissive = XMFLOAT3(2.4f * hurtRemaining * hurtRemaining, 0.12f * hurtRemaining, 0.08f * hurtRemaining);
	const bool isInvincible = (player.hurtElapsedSec < Game::INVINCIBLE_SEC);
	const bool isBlinkOn = (std::fmod(player.hurtElapsedSec, HURT_BLINK_SEC) < HURT_BLINK_SEC / 2.0f);
	if (isInvincible && isBlinkOn)
	{
		fur.effectParam = 0.16f;
	}
	world.AddMesh(&m_catBody, body, fur);

	// 耳の内側・鼻・肉球。ピンクはモデルの頂点の色に入っているので、材質は白のまま
	Material skin;
	skin.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	skin.roughness = 0.55f;
	world.AddMesh(&m_catSkin, body, skin, false);

	// ひげ。細いので、少し光らせて黒い毛の上でも見えるようにする
	Material whiskers;
	whiskers.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	whiskers.roughness = 0.5f;
	whiskers.emissive = XMFLOAT3(0.35f, 0.35f, 0.35f);
	world.AddMesh(&m_catWhiskers, body, whiskers, false);

	// 目。虹彩だけが光り、ひとみは黒いまま残る（モデルの頂点の色で塗り分けてある）
	Material eye;
	eye.baseColor = palette.accent;
	eye.roughness = 0.08f;
	eye.emissive = Scale(palette.glow, EYE_GLOW);
	world.AddMesh(&m_catEyes, body, eye, false);

	// 額の冠と首飾りの金属部分
	Material gold;
	gold.baseColor = GOLD_COLOR;
	gold.metallic = 1.0f;
	gold.roughness = 0.30f;
	gold.emissive = GOLD_GLOW;
	world.AddMesh(&m_catGold, body, gold);

	Material gem;
	gem.baseColor = palette.accent;
	gem.roughness = 0.08f;
	gem.emissive = Scale(palette.glow, GEM_GLOW);
	world.AddMesh(&m_catGems, body, gem, false);

	// 胸に広がる葉のような飾り
	Material ruff;
	ruff.baseColor = palette.accent;
	ruff.roughness = 0.45f;
	ruff.emissive = Scale(palette.glow, RUFF_GLOW);
	world.AddMesh(&m_catRuff, body, ruff);

	// 羽。付け根を中心に Z 軸まわりへ回すと、先が上下する。左の羽は逆向きに回す
	Material wing;
	wing.baseColor = palette.accent;
	wing.roughness = 0.40f;
	wing.emissive = Scale(palette.glow, WING_GLOW);
	const float wingAngle = WING_REST_ANGLE + std::sin(m_timeSec * WING_FLAP_SPEED + phase) * WING_FLAP_ANGLE;
	for (int side = 0; side < WING_COUNT; side++)
	{
		const float sign = (side == 0) ? 1.0f : -1.0f;
		const XMMATRIX wingMatrix = XMMatrixRotationZ(sign * wingAngle)
			* XMMatrixTranslation(sign * WING_ROOT.x, WING_ROOT.y, WING_ROOT.z)
			* body;
		world.AddMesh(&m_catWing[side], wingMatrix, wing);
		world.AddMesh(&m_catWingTrim[side], wingMatrix, gold);
	}

	// 羽の光が、足元の地面をほんのり照らす
	world.AddPointLight(XMFLOAT3(player.position.x, CAT_HOVER_HEIGHT + 0.25f, player.position.y - 0.1f), 3.4f, Scale(palette.light, 0.9f));
}

// 合体した猫。体は左半分が黒・右半分が白で、左に紫の羽2枚、右に水色の羽2枚が付く
void GameView::AddFusedPlayer(const Game& game, RenderWorld& world, const Camera& camera) const
{
	const PlayerState& player = game.GetPlayer(0);

	// 合体した瞬間は、小さい所から一気にふくらんで、少し行き過ぎてから元の大きさに落ち着く
	const float appear = std::min(game.GetFusionElapsedSec() / FUSION_APPEAR_SEC, 1.0f);
	const float scale = FUSION_SCALE * appear * (1.0f + std::sin(appear * XM_PI) * 0.3f);
	const float bob = std::sin(m_timeSec * 2.6f) * 0.09f;
	const float speedRatio = std::min(player.velocity.Length() / 5.0f, 1.0f);
	const XMMATRIX body = XMMatrixScaling(scale, scale, scale)
		* XMMatrixRotationX(speedRatio * 0.22f)
		* XMMatrixRotationY(YawFromDirection(player.facing))
		* XMMatrixTranslation(player.position.x, FUSION_HOVER_HEIGHT + bob, player.position.y);

	// 解ける少し前から、白く点滅させて知らせる
	constexpr float BLINK_SEC = 0.16f;
	const float remainingSec = game.GetFusionRemainingSec();
	const bool isBlinkOn = (remainingSec < FUSION_WARN_SEC) && (std::fmod(remainingSec, BLINK_SEC) < BLINK_SEC / 2.0f);

	// 体の色（左が黒・右が白）は、モデルの頂点の色に入っている。材質の色は白のままにする
	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	fur.roughness = 0.6f;
	fur.effectParam = isBlinkOn ? 0.22f : 0.0f;
	world.AddMesh(&m_fusionBody, body, fur);

	Material skin;
	skin.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	skin.roughness = 0.55f;
	world.AddMesh(&m_fusionSkin, body, skin, false);

	// 目・宝石・胸の飾りは、頂点の色（左が紫・右が水色）がそのまま光の色になる。材質には白い光を入れる
	Material eye;
	eye.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	eye.roughness = 0.08f;
	eye.emissive = XMFLOAT3(EYE_GLOW, EYE_GLOW, EYE_GLOW);
	world.AddMesh(&m_fusionEyes, body, eye, false);

	Material gold;
	gold.baseColor = GOLD_COLOR;
	gold.metallic = 1.0f;
	gold.roughness = 0.28f;
	gold.emissive = Scale(GOLD_GLOW, 1.6f);
	world.AddMesh(&m_fusionGold, body, gold);

	Material gem;
	gem.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	gem.roughness = 0.08f;
	gem.emissive = XMFLOAT3(GEM_GLOW, GEM_GLOW, GEM_GLOW);
	world.AddMesh(&m_fusionGems, body, gem, false);

	Material ruff;
	ruff.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	ruff.roughness = 0.45f;
	ruff.emissive = XMFLOAT3(RUFF_GLOW, RUFF_GLOW, RUFF_GLOW);
	world.AddMesh(&m_fusionRuff, body, ruff);

	// 羽は、ふだんの猫の羽を4枚。右の2枚は白猫の水色、左の2枚は黒猫の紫
	for (const FusionWing& fusionWing : FUSION_WINGS)
	{
		const float angle = fusionWing.restAngle + std::sin(m_timeSec * WING_FLAP_SPEED * 0.7f + fusionWing.flapPhase) * WING_FLAP_ANGLE;
		for (int side = 0; side < WING_COUNT; side++)
		{
			// side 0 が右（白猫＝2P の色）、side 1 が左（黒猫＝1P の色）
			const CatPalette& palette = CAT_PALETTES[(side == 0) ? 1 : 0];
			Material wing;
			wing.baseColor = palette.accent;
			wing.roughness = 0.40f;
			wing.emissive = Scale(palette.glow, WING_GLOW * 1.3f);

			const float sign = (side == 0) ? 1.0f : -1.0f;
			const XMMATRIX wingMatrix = XMMatrixScaling(fusionWing.scale, fusionWing.scale, fusionWing.scale)
				* XMMatrixRotationZ(sign * angle)
				* XMMatrixTranslation(sign * fusionWing.root.x, fusionWing.root.y, fusionWing.root.z)
				* body;
			world.AddMesh(&m_catWing[side], wingMatrix, wing);
			world.AddMesh(&m_catWingTrim[side], wingMatrix, gold);
		}
	}

	// 体のまわりの金色の光と、足元の目印（2体ぶんを1つにした、大きい輪）
	const XMFLOAT3 center(player.position.x, FUSION_HOVER_HEIGHT + 0.2f, player.position.y);
	const float pulse = 0.85f + 0.15f * std::sin(m_timeSec * 7.0f);
	world.AddGlow(&m_quad, MakeBillboard(center, 5.0f, 5.0f, camera), Scale(FUSION_COLOR, FUSION_AURA_BRIGHTNESS * pulse), MaterialKind::GlowSoft);
	world.AddPointLight(center, 6.5f, Scale(FUSION_COLOR, 0.9f * pulse));

	const float markerSize = MARKER_SIZE * 1.5f;
	world.AddGlow(&m_quad, XMMatrixScaling(markerSize, 1.0f, markerSize) * XMMatrixRotationY(YawFromDirection(player.aim))
		* XMMatrixTranslation(player.position.x, MARKER_HEIGHT, player.position.y), Scale(FUSION_COLOR, 0.45f), MaterialKind::GlowMarker);
}

// ドロップアイテム「合体のかけら」。回りながら浮いていて、消える少し前から点滅する
void GameView::AddShards(const Game& game, RenderWorld& world, const Camera& camera) const
{
	constexpr float BLINK_SEC = 0.2f;
	constexpr float APPEAR_SEC = 0.3f;

	Material crystal;
	crystal.baseColor = SHARD_COLOR;
	crystal.metallic = 0.6f;
	crystal.roughness = 0.18f;
	crystal.emissive = SHARD_GLOW;

	float phase = 0.0f;
	for (const FusionShard& shard : game.GetShards())
	{
		phase += 1.7f;
		const float remainingSec = Game::SHARD_LIFE_SEC - shard.ageSec;
		if (remainingSec < SHARD_WARN_SEC && std::fmod(remainingSec, BLINK_SEC) < BLINK_SEC / 2.0f)
		{
			continue;
		}

		// 出てきた瞬間は、小さい所からふくらむ
		const float scale = SHARD_SCALE * std::min(shard.ageSec / APPEAR_SEC, 1.0f);
		const XMFLOAT3 position(shard.position.x, SHARD_HEIGHT + std::sin(m_timeSec * 3.0f + phase) * 0.12f, shard.position.y);
		world.AddMesh(&m_shard, XMMatrixScaling(scale, scale, scale) * XMMatrixRotationY(m_timeSec * 2.5f + phase)
			* XMMatrixTranslation(position.x, position.y, position.z), crystal);
		world.AddGlow(&m_quad, MakeBillboard(position, 1.8f, 1.8f, camera), Scale(SHARD_GLOW, 0.3f), MaterialKind::GlowSoft);

		// かけらは小さくて、戦っている最中だと見落としやすい。地面の輪と、細い光の柱で場所を知らせる
		constexpr float RING_DIAMETER = 1.7f;
		constexpr float PILLAR_HEIGHT = 3.2f;
		constexpr float PILLAR_WIDTH = 0.7f;
		// 輪と柱は、ブレイクの知らせの帯が出てから光らせる（全部が同じ瞬間に出て、ため が無かった）
		const float markerAppear = std::clamp((shard.ageSec - SHARD_MARKER_DELAY_SEC) / SHARD_MARKER_FADE_SEC, 0.0f, 1.0f);
		if (markerAppear <= 0.0f)
		{
			continue;
		}
		world.AddGlow(&m_quad, XMMatrixScaling(RING_DIAMETER, 1.0f, RING_DIAMETER) * XMMatrixTranslation(shard.position.x, GROUND_DECAL_HEIGHT, shard.position.y),
			Scale(SHARD_GLOW, 0.55f * markerAppear), MaterialKind::GlowAoe, 0.0f);

		const XMFLOAT3 cameraPosition = camera.GetPosition();
		const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
		const XMVECTOR toCamera = XMVector3Normalize(XMVectorSet(cameraPosition.x - shard.position.x, 0.0f, cameraPosition.z - shard.position.y, 0.0f));
		XMMATRIX pillar;
		pillar.r[0] = up * PILLAR_HEIGHT;
		pillar.r[1] = toCamera;
		pillar.r[2] = XMVector3Cross(up, toCamera) * PILLAR_WIDTH;
		pillar.r[3] = XMVectorSet(shard.position.x, PILLAR_HEIGHT / 2.0f, shard.position.y, 1.0f);
		world.AddGlow(&m_quad, pillar, Scale(SHARD_GLOW, 0.45f * markerAppear), MaterialKind::GlowBeam, 0.0f, phase);
	}
}

// 猫の真下の地面に出す目印。輪が「体のある場所」、三角が「弾の飛ぶ向き」を示す。
// 猫は浮いていて影は斜めに落ちるので、これが無いと、予告円の中にいるのか外にいるのかが分かりにくい
void GameView::AddPlayerMarker(const PlayerState& player, int index, RenderWorld& world) const
{
	// 板は奥（+Z）の側に三角が出る。狙っている向きへ Y 軸まわりに回す
	const XMMATRIX matrix = XMMatrixScaling(MARKER_SIZE, 1.0f, MARKER_SIZE)
		* XMMatrixRotationY(YawFromDirection(player.aim))
		* XMMatrixTranslation(player.position.x, MARKER_HEIGHT, player.position.y);
	world.AddGlow(&m_quad, matrix, Scale(CAT_PALETTES[index].light, MARKER_BRIGHTNESS), MaterialKind::GlowMarker, 0.0f, static_cast<float>(index) * 2.1f);
}

void GameView::AddBlasts(RenderWorld& world) const
{
	for (const Blast& blast : m_blasts)
	{
		// 近くに、自分より新しい爆発がもう 2 つあれば、描かない（古いほうから消える。輪が広がりきる前でも、重なりを減らすほうを優先する）
		int newerNearbyCount = 0;
		for (const Blast& other : m_blasts)
		{
			if (&other != &blast && other.ageSec < blast.ageSec && Vec2::Distance(other.center, blast.center) < BLAST_CROWD_DISTANCE)
			{
				newerNearbyCount++;
			}
		}
		if (newerNearbyCount >= MAX_CROWDED_BLAST_COUNT)
		{
			continue;
		}

		const float diameter = blast.radius * 2.0f;
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(blast.center.x, BLAST_HEIGHT, blast.center.y),
			blast.color, MaterialKind::GlowBlast, blast.ageSec / blast.lifeSec, blast.center.x + blast.center.y);
	}
}

void GameView::AddBolts(RenderWorld& world, const Camera& camera) const
{
	const XMFLOAT3 cameraPosition = camera.GetPosition();
	for (const Bolt& bolt : m_bolts)
	{
		// 縦に立てた板を、カメラのほうへ向ける（上下は傾けない。傾けると、足元が敵からずれて見える）
		const XMFLOAT3 middle = ToWorld(bolt.position, BOLT_HEIGHT / 2.0f);
		const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
		const XMVECTOR toCamera = XMVector3Normalize(XMVectorSet(cameraPosition.x - middle.x, 0.0f, cameraPosition.z - middle.z, 0.0f));
		const XMVECTOR across = XMVector3Cross(up, toCamera);

		XMMATRIX matrix;
		matrix.r[0] = up * BOLT_HEIGHT;
		matrix.r[1] = toCamera;
		matrix.r[2] = across * BOLT_WIDTH;
		matrix.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);

		const float remaining = 1.0f - bolt.ageSec / bolt.lifeSec;
		world.AddGlow(&m_quad, matrix, LIGHTNING_COLOR, MaterialKind::GlowBolt, remaining, bolt.shapePhase);
	}
}

void GameView::AddRing(const Game& game, RenderWorld& world, const Camera& camera) const
{
	const Vec2 position1 = game.GetPlayer(0).position;
	const Vec2 position2 = game.GetPlayer(1).position;
	const Vec2 line = position2 - position1;
	const float lineLength = line.Length();
	const Vec2 ringPosition = game.GetRingPosition();
	const XMFLOAT3 ringWorld = ToWorld(ringPosition, RING_HEIGHT);

	// 輪は、進む向きに穴を向けて立てる（寝ている輪を起こしてから、線の向きへ回す）
	float yaw = (lineLength > 0.0f) ? YawFromDirection(line) : 0.0f;
	if (game.IsFused())
	{
		// 合体している間は、猫のまわりを回っている。回っていく向き（猫からリングへの向きを 90 度回した向き）に穴を向ける
		const Vec2 fromCat = ringPosition - position1;
		yaw = YawFromDirection(Vec2(-fromCat.y, fromCat.x));
	}
	Material ringMaterial;
	ringMaterial.baseColor = XMFLOAT3(1.0f, 0.78f, 0.35f);
	ringMaterial.metallic = 1.0f;
	ringMaterial.roughness = 0.22f;
	ringMaterial.emissive = RING_COLOR;

	// 強化で当たり判定が大きくなったら、見た目も同じ割合で大きくする（モデルは元の大きさで作ってある）
	const float sizeRatio = game.GetRingRadius() / Game::RING_RADIUS;
	world.AddMesh(&m_ringMesh, XMMatrixScaling(sizeRatio, sizeRatio, sizeRatio) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixRotationY(yaw)
		* XMMatrixTranslation(ringWorld.x, ringWorld.y, ringWorld.z), ringMaterial);

	// 輪のまわりのぼんやりした光と、地面を照らす光
	const float pulse = 0.9f + 0.1f * std::sin(m_timeSec * 11.0f);
	const float glowSize = 2.6f * sizeRatio;
	world.AddGlow(&m_quad, MakeBillboard(ringWorld, glowSize, glowSize, camera), Scale(RING_COLOR, 0.30f * pulse), MaterialKind::GlowSoft);
	world.AddPointLight(ringWorld, 5.5f, Scale(RING_COLOR, 1.5f * pulse));

	// 2体を結ぶ光の糸。リングがこの上を往復することを、目で追えるようにする
	if (lineLength > 0.001f)
	{
		const XMFLOAT3 middle = ToWorld(Vec2::Lerp(position1, position2, 0.5f), RING_HEIGHT);
		const XMFLOAT3 cameraPosition = camera.GetPosition();
		const XMVECTOR along = XMVectorSet(line.x, 0.0f, line.y, 0.0f);
		const XMVECTOR toCamera = XMVector3Normalize(XMLoadFloat3(&cameraPosition) - XMLoadFloat3(&middle));

		// 糸の幅の向きは、糸にもカメラへの向きにも垂直に取る（どこから見ても、糸の面がこちらを向く）
		const XMVECTOR across = XMVector3Normalize(XMVector3Cross(along, toCamera));
		constexpr float BEAM_WIDTH = 0.22f;
		XMMATRIX beam;
		beam.r[0] = along;
		beam.r[1] = XMVectorSetW(toCamera, 0.0f);
		beam.r[2] = XMVectorSetW(across * BEAM_WIDTH, 0.0f);
		beam.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);
		world.AddGlow(&m_quad, beam, Scale(RING_COLOR, 0.35f), MaterialKind::GlowBeam, 0.0f, lineLength);
	}
}

void GameView::AddEnemies(const Game& game, RenderWorld& world) const
{
	for (const Enemy& enemy : game.GetEnemies())
	{
		// ボスはスライムではないので、BossView が描く
		if (enemy.GetKind() == EnemyKind::Boss)
		{
			continue;
		}
		const float radius = enemy.GetSpec().radius;

		// 出てくるときは、地面からふくらんで、少し行き過ぎてから元の大きさに戻る（ぽん、と出た感じになる）
		const float spawn = enemy.GetSpawnProgress();
		const float overshoot = 1.0f + std::sin(spawn * XM_PI) * 0.25f;
		const float spawnScale = spawn * overshoot;

		// 倒されたら、つぶれながら小さくなって消える
		const float death = enemy.GetDeathProgress();
		const float size = radius * (1.0f - death) * spawnScale;
		const float squash = 1.0f - death * 0.6f;

		const int look = static_cast<int>(enemy.GetKind());
		const XMFLOAT3 bodyColor = EnemyColor(enemy.GetKind());

		// どの部品にも同じ揺れ（animationPhase）と同じ白い光り方（effectParam）を付ける。
		// ダメージを受けた直後だけ白く光る
		// （残りを3乗して、最初の一瞬だけ強く・すぐ弱くなるようにする。弾は自動で当たり続けるので、
		//   ゆっくり消すと敵がずっと白いままになって、種類を見分ける色が分からなくなる）
		const float hurtRemaining = 1.0f - enemy.GetHurtProgress();
		Material part;
		part.kind = MaterialKind::Slime;
		part.animationPhase = enemy.GetAnimationPhase();
		part.effectParam = hurtRemaining * hurtRemaining * hurtRemaining * HURT_FLASH_STRENGTH;

		// 当たった瞬間に、横へぷるんと広がって縦につぶれ、ゆり戻して元に戻る（やわらかい物をたたいた手ごたえ）
		const float wobble = std::sin(enemy.GetHurtProgress() * XM_2PI) * hurtRemaining * HIT_WOBBLE;

		// 顔（と弾を撃つ筒）は、近いほうのプレイヤーへ向ける。どちらを狙っているのかが、見た目で分かるようにするため
		const Vec2 position = enemy.GetPosition();
		const Vec2 toPlayer1 = game.GetPlayer(0).position - position;
		const Vec2 toPlayer2 = game.GetPlayer(1).position - position;
		const Vec2 facing = ((toPlayer1.LengthSquared() <= toPlayer2.LengthSquared()) ? toPlayer1 : toPlayer2).Normalized();

		// モデルは足元の半径が 1 で、原点が接地面の中心、前が +Z。大きさを掛けて向きを変え、そのまま地面に置く。
		// 部品は全部同じ座標で作ってあるので、同じ行列で重ねれば組み上がる
		const float bodyRadius = size * SLIME_WIDTH_RATIO;
		const XMMATRIX placement = XMMatrixScaling(bodyRadius * (1.0f + wobble), bodyRadius * squash * (1.0f - wobble), bodyRadius * (1.0f + wobble))
			* XMMatrixRotationY(YawFromDirection(facing)) * XMMatrixTranslation(position.x, 0.0f, position.y);

		// ゼリーの体。emissive には、光る核の場所と明るさを入れる（Mesh.hlsl の ShadeSlimeJelly が読む）
		Material jelly = part;
		jelly.baseColor = bodyColor;
		jelly.roughness = 0.12f;
		jelly.textureScale = SLIME_PART_JELLY;
		jelly.emissive = XMFLOAT3(ENEMY_LOOKS[look].coreHeight, ENEMY_LOOKS[look].coreRadius, ENEMY_CORE_BRIGHTNESS);
		world.AddMesh(&m_enemyBody[look], placement, jelly);

		// 目・口。色は頂点の色に入っているので、材質は白
		Material face = part;
		face.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
		face.roughness = 0.08f;
		face.textureScale = SLIME_PART_FACE;
		face.emissive = XMFLOAT3(ENEMY_FACE_GLOW, ENEMY_FACE_GLOW, ENEMY_FACE_GLOW);
		world.AddMesh(&m_enemyFace[look], placement, face, false);

		// 石の部品（よろい・角・つぼ）。色は頂点の色
		if (m_enemyStone[look].IsValid())
		{
			Material stone = part;
			stone.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
			stone.roughness = 0.82f;
			stone.textureScale = SLIME_PART_STONE;
			world.AddMesh(&m_enemyStone[look], placement, stone);
		}

		// 光る水晶。その敵の色で光らせる（色で種類を覚えている人にも、同じ色で見える）
		if (m_enemyCrystal[look].IsValid())
		{
			Material crystal = part;
			crystal.baseColor = bodyColor;
			crystal.roughness = 0.06f;
			crystal.textureScale = SLIME_PART_CRYSTAL;
			crystal.emissive = Scale(bodyColor, ENEMY_CRYSTAL_GLOW);
			world.AddMesh(&m_enemyCrystal[look], placement, crystal, false);
		}
	}
}

void GameView::AddBullets(const Game& game, RenderWorld& world, const Camera& camera) const
{
	size_t lightCount = 0;
	for (const Bullet& bullet : game.GetBullets())
	{
		const XMFLOAT3& color = bullet.isEnemyBullet ? ENEMY_BULLET_COLOR : PLAYER_BULLET_COLOR;
		const XMFLOAT3 position = ToWorld(bullet.position, BULLET_HEIGHT);

		Material core;
		core.baseColor = XMFLOAT3(0.0f, 0.0f, 0.0f);
		core.emissive = Scale(color, 2.0f);
		world.AddMesh(&m_sphere, XMMatrixScaling(0.13f, 0.13f, 0.13f) * XMMatrixTranslation(position.x, position.y, position.z), core, false);
		world.AddGlow(&m_quad, MakeBillboard(position, BULLET_GLOW_SIZE, BULLET_GLOW_SIZE, camera), Scale(color, 0.45f), MaterialKind::GlowSoft);

		if (lightCount < MAX_BULLET_LIGHT_COUNT)
		{
			world.AddPointLight(position, BULLET_LIGHT_RADIUS, Scale(color, 0.8f));
			lightCount++;
		}
	}
}

void GameView::AddAoeWarnings(const Game& game, RenderWorld& world) const
{
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		// 地面のすぐ上に、円を寝かせて置く。進み具合（0～1）は、内側の埋まり方としてシェーダーへ渡す
		const float progress = std::min(warning.elapsedSec / game.GetAoeWarningSec(), 1.0f);
		const float diameter = warning.radius * 2.0f;
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(warning.center.x, GROUND_DECAL_HEIGHT, warning.center.y),
			Scale(AOE_COLOR, 0.6f + progress * 0.6f), MaterialKind::GlowAoe, progress);
	}
}

void GameView::AddFlashes(RenderWorld& world) const
{
	for (const Flash& flash : m_flashes)
	{
		const float remaining = 1.0f - flash.ageSec / flash.lifeSec;
		world.AddPointLight(flash.position, flash.radius, Scale(flash.color, remaining * remaining));
	}
}

XMMATRIX GameView::MakeBillboard(const XMFLOAT3& position, float width, float height, const Camera& camera)
{
	return camera.MakeBillboard(position, width, height);
}

XMFLOAT3 GameView::EnemyColor(EnemyKind kind)
{
	switch (kind)
	{
	case EnemyKind::Tank:
		return XMFLOAT3(0.80f, 0.07f, 0.05f);
	case EnemyKind::Ranged:
		return XMFLOAT3(0.08f, 0.28f, 0.90f);
	case EnemyKind::Turret:
		return XMFLOAT3(0.90f, 0.62f, 0.05f);
	default:
		return XMFLOAT3(0.10f, 0.70f, 0.14f);
	}
}

XMFLOAT3 GameView::Scale(const XMFLOAT3& color, float scale)
{
	return XMFLOAT3(color.x * scale, color.y * scale, color.z * scale);
}
