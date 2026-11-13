#include "scene/GameView.h"
#include <algorithm>
#include <cmath>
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

	XMFLOAT3 ToWorld(const Vec2& position, float height)
	{
		return XMFLOAT3(position.x, height, position.y);
	}

	// 向き（地面の上）から、Y 軸まわりの回転角を出す。0 のとき奥（+Z）を向く
	float YawFromDirection(const Vec2& direction)
	{
		return std::atan2(direction.x, direction.y);
	}
}

bool GameView::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_body.sfm", m_catBody);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat_eyes.sfm", m_catEyes);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/slime.sfm", m_slime);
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
	return isCreated;
}

void GameView::Update(const Game& game, float deltaSec)
{
	m_timeSec += deltaSec;
	HandleEvents(game);
	if (game.GetState() == GameState::Playing && deltaSec > 0.0f)
	{
		EmitRingTrail(game);
	}
	UpdateCamera(game, deltaSec);
	m_bossView.Update(game, deltaSec, m_particles, m_random);
	m_particles.Update(deltaSec);
	m_shakeRemainingSec = std::max(m_shakeRemainingSec - deltaSec, 0.0f);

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

	// 2体の開きを「画面の横」と「画面の奥」に分けて、どちらも画面に入る距離を求める。
	// 画面に映る横幅 = 距離 × tan(画角の半分) × 2 なので、必要な幅から距離を逆算する。
	// 奥行きは、斜めから見ているぶん縮んで映る（sin を掛ける）
	constexpr float ASPECT_RATIO = 16.0f / 9.0f;
	const float halfTan = std::tan(CAMERA_FOV_Y_RAD / 2.0f);
	float spreadRight = std::abs(fromPlayer1ToPlayer2.Dot(GetScreenRight()));
	float spreadForward = std::abs(fromPlayer1ToPlayer2.Dot(GetScreenForward()));

	// ボス戦では、ボスも画面に入るようにする。カメラは2体の真ん中を見ているので、
	// 真ん中からボスまでの開きの2倍（＋体の大きさ）が映る幅なら、ボスが端に収まる
	const Enemy* bossEnemy = game.GetBossEnemy();
	if (bossEnemy != nullptr)
	{
		const Vec2 toBoss = bossEnemy->GetPosition() - middle;
		spreadRight = std::max(spreadRight, (std::abs(toBoss.Dot(GetScreenRight())) + Boss::BODY_RADIUS) * 2.0f - CAMERA_MARGIN_X * 0.5f);
		spreadForward = std::max(spreadForward, (std::abs(toBoss.Dot(GetScreenForward())) + Boss::BODY_RADIUS) * 2.0f - CAMERA_MARGIN_Z * 0.5f);
	}
	const float neededWidth = spreadRight + CAMERA_MARGIN_X;
	const float neededHeight = spreadForward * std::sin(CAMERA_PITCH_RAD) + CAMERA_MARGIN_Z;
	const float distanceForWidth = neededWidth / (2.0f * halfTan * ASPECT_RATIO);
	const float distanceForHeight = neededHeight / (2.0f * halfTan);
	const float goalDistance = std::clamp(std::max(distanceForWidth, distanceForHeight), CAMERA_MIN_DISTANCE, CAMERA_MAX_DISTANCE);

	if (!m_isCameraSnapped)
	{
		m_cameraDistance = goalDistance;
		m_isCameraSnapped = true;
		return;
	}

	// 残りの距離の一定の割合ずつ近づく。フレームの長さが変わっても、同じ速さで追いつくようにしてある
	const float blend = 1.0f - std::exp(-CAMERA_FOLLOW_SPEED * deltaSec);
	m_cameraTarget = Vec2::Lerp(m_cameraTarget, middle, blend);
	m_cameraDistance += (goalDistance - m_cameraDistance) * blend;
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

void GameView::SnapCamera()
{
	m_isCameraSnapped = false;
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
			m_particles.EmitBurst(ToWorld(event.position, 0.7f), Scale(RING_COLOR, 0.9f), 16, 6.0f, 0.5f, 0.16f, m_random);
			AddFlash(event.position, 0.8f, RING_COLOR, 4.5f, 0.18f);
			break;
		case GameEventKind::BulletHit:
			m_particles.EmitBurst(ToWorld(event.position, 0.7f), Scale(PLAYER_BULLET_COLOR, 0.8f), 8, 4.5f, 0.35f, 0.12f, m_random);
			break;
		case GameEventKind::EnemyKilled:
			m_particles.EmitBurst(ToWorld(event.position, 0.5f), XMFLOAT3(6.0f, 6.0f, 5.0f), 36, 8.0f, 0.8f, 0.2f, m_random);
			AddFlash(event.position, 0.9f, XMFLOAT3(14.0f, 12.0f, 9.0f), 7.0f, 0.3f);
			break;
		case GameEventKind::PlayerHurt:
			m_particles.EmitBurst(ToWorld(event.position, 0.8f), XMFLOAT3(9.0f, 0.8f, 0.5f), 20, 6.0f, 0.5f, 0.16f, m_random);
			m_shakeRemainingSec = SHAKE_DURATION_SEC;
			break;
		case GameEventKind::AoeExploded:
			// 予告円が埋まった瞬間。「円の中ぜんぶが攻撃された」と分かるよう、範囲いっぱいに光と火の粉を出す
			m_blasts.push_back({ event.position, event.radius, Scale(AOE_COLOR, AOE_BLAST_BRIGHTNESS), 0.0f, BLAST_LIFE_SEC });
			m_particles.EmitBurst(ToWorld(event.position, 0.2f), Scale(AOE_COLOR, 1.2f), 24, 5.5f, 0.55f, 0.18f, m_random);
			EmitRisingSparks(event.position, event.radius, Scale(AOE_COLOR, 1.3f), 22);
			AddFlash(event.position, 0.9f, Scale(AOE_COLOR, 2.6f), event.radius * 3.0f, 0.3f);
			break;
		case GameEventKind::LightningStruck:
			m_bolts.push_back({ event.position, 0.0f, BOLT_LIFE_SEC, m_random.NextRange(0.0f, 10.0f) });
			m_particles.EmitBurst(ToWorld(event.position, 0.6f), Scale(LIGHTNING_COLOR, 0.9f), 22, 7.5f, 0.45f, 0.14f, m_random);
			AddFlash(event.position, 1.2f, Scale(LIGHTNING_COLOR, 2.0f), 8.0f, 0.22f);
			break;
		case GameEventKind::BossLanded:
			// 着地の衝撃。土ぼこりの色の輪を広げて、画面を揺らす
			m_blasts.push_back({ event.position, event.radius, XMFLOAT3(1.6f, 1.3f, 0.9f), 0.0f, BLAST_LIFE_SEC });
			m_particles.EmitBurst(ToWorld(event.position, 0.3f), XMFLOAT3(3.0f, 2.4f, 1.6f), 40, 9.0f, 0.7f, 0.22f, m_random);
			m_shakeRemainingSec = SHAKE_DURATION_SEC;
			break;
		case GameEventKind::BossRoared:
			m_shakeRemainingSec = SHAKE_DURATION_SEC;
			break;
		case GameEventKind::BossStruck:
			// 大きな攻撃ほど、当たっていなくても画面を揺らして重さを伝える
			if (event.radius >= SHAKE_BLAST_RADIUS)
			{
				m_shakeRemainingSec = SHAKE_DURATION_SEC;
			}
			AddFlash(event.position, 1.0f, Scale(AOE_COLOR, 2.4f), std::min(event.radius * 2.0f, 14.0f), 0.3f);
			break;
		case GameEventKind::BossGimmickCleared:
			AddFlash(event.position, 1.0f, XMFLOAT3(5.0f, 14.0f, 12.0f), event.radius * 3.0f, 0.35f);
			break;
		case GameEventKind::BossBroken:
			// ため咆哮を止めた。金色の粒を大きく散らす
			m_particles.EmitBurst(ToWorld(event.position, 2.2f), Scale(RING_COLOR, 1.2f), 70, 12.0f, 1.0f, 0.24f, m_random);
			AddFlash(event.position, 2.5f, Scale(RING_COLOR, 2.0f), 16.0f, 0.5f);
			m_shakeRemainingSec = SHAKE_DURATION_SEC;
			break;
		case GameEventKind::BossDefeated:
			m_particles.EmitBurst(ToWorld(event.position, 2.0f), XMFLOAT3(9.0f, 8.0f, 6.0f), 90, 13.0f, 1.4f, 0.26f, m_random);
			AddFlash(event.position, 2.5f, XMFLOAT3(16.0f, 14.0f, 10.0f), 18.0f, 0.7f);
			m_shakeRemainingSec = SHAKE_DURATION_SEC;
			break;
		case GameEventKind::ShockwaveBurst:
			m_blasts.push_back({ event.position, event.radius, Scale(RING_COLOR, SHOCKWAVE_BLAST_BRIGHTNESS), 0.0f, BLAST_LIFE_SEC });
			AddFlash(event.position, 0.8f, RING_COLOR, event.radius * 2.5f, 0.2f);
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

// リングが通った後に、ゆっくり落ちる光の粒を残す。リングの動きの速さと向きが、目で追いやすくなる
void GameView::EmitRingTrail(const Game& game)
{
	const Vec2 ringPosition = game.GetRingPosition();
	const XMFLOAT3 position(
		ringPosition.x + m_random.NextRange(-0.25f, 0.25f),
		RING_HEIGHT + m_random.NextRange(-0.3f, 0.3f),
		ringPosition.y + m_random.NextRange(-0.25f, 0.25f));
	const XMFLOAT3 velocity(m_random.NextRange(-0.4f, 0.4f), m_random.NextRange(0.0f, 0.6f), m_random.NextRange(-0.4f, 0.4f));
	m_particles.EmitOne(position, velocity, Scale(RING_COLOR, 0.55f), m_random.NextRange(0.35f, 0.6f), 0.13f, 0.25f);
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

	XMFLOAT3 target = ToWorld(m_cameraTarget, 0.4f);

	// ダメージを受けたときの揺れ。だんだん弱くなる
	if (m_shakeRemainingSec > 0.0f)
	{
		const float strength = SHAKE_AMPLITUDE * (m_shakeRemainingSec / SHAKE_DURATION_SEC);
		target.x += std::sin(m_timeSec * 71.0f) * strength;
		target.z += std::sin(m_timeSec * 53.0f + 1.3f) * strength;
	}

	const float distance = (m_cameraMode == CameraMode::CloseUp) ? CAMERA_CLOSE_UP_DISTANCE : m_cameraDistance;

	// 注視点から手前へ下がり、そこから上へ持ち上げた所にカメラを置く
	// 「画面の奥」の反対側へ下がるので、カメラが回り込むと、下がる向きも一緒に回る
	const Vec2 forward = GetScreenForward();
	const float flat = distance * std::cos(CAMERA_PITCH_RAD);
	const XMFLOAT3 position(
		target.x - forward.x * flat,
		target.y + distance * std::sin(CAMERA_PITCH_RAD),
		target.z - forward.y * flat);
	camera.SetLookAt(position, target);
	camera.SetPerspective(CAMERA_FOV_Y_RAD, aspectRatio, 0.5f, 300.0f);
}

void GameView::AddToWorld(const Game& game, RenderWorld& world, const Camera& camera) const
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
	AddRing(game, world, camera);
	AddEnemies(game, world);
	AddBullets(game, world, camera);
	AddAoeWarnings(game, world);
	m_bossView.AddToWorld(game, world, camera);
	AddBlasts(world);
	AddBolts(world, camera);
	AddFlashes(world);
	m_particles.AddToWorld(world, &m_quad, camera);
}

void GameView::AddPlayer(const PlayerState& player, int index, RenderWorld& world) const
{
	const float phase = static_cast<float>(index) * 2.1f;

	// ふわふわ浮いて、進む向きへ少し前のめりになる
	const float bob = std::sin(m_timeSec * 3.2f + phase) * 0.07f;
	const float speedRatio = std::min(player.velocity.Length() / 5.0f, 1.0f);
	const XMMATRIX body = XMMatrixScaling(CAT_SCALE, CAT_SCALE, CAT_SCALE)
		* XMMatrixRotationX(speedRatio * 0.28f)
		* XMMatrixRotationY(YawFromDirection(player.facing))
		* XMMatrixTranslation(player.position.x, CAT_HOVER_HEIGHT + bob, player.position.y);

	const CatPalette& palette = CAT_PALETTES[index];

	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = palette.fur;
	fur.roughness = 0.62f;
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
	const float yaw = (lineLength > 0.0f) ? YawFromDirection(line) : 0.0f;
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

		Material slime;
		slime.kind = MaterialKind::Slime;
		slime.baseColor = EnemyColor(enemy.GetKind());
		slime.roughness = 0.14f;
		slime.animationPhase = enemy.GetAnimationPhase();

		// ダメージを受けた直後だけ白く光る
		// （残りを3乗して、最初の一瞬だけ強く・すぐ弱くなるようにする。弾は自動で当たり続けるので、
		//   ゆっくり消すと敵がずっと白いままになって、種類を見分ける色が分からなくなる）
		const float hurtRemaining = 1.0f - enemy.GetHurtProgress();
		slime.effectParam = hurtRemaining * hurtRemaining * hurtRemaining * HURT_FLASH_STRENGTH;

		// 球の下 3 割くらいを地面に沈めて、どっしりした半球にする
		const Vec2 position = enemy.GetPosition();
		// モデルは半径 1・高さ 1.3 で、原点が接地面の中心。大きさを掛けて、そのまま地面に置く
		const float bodyRadius = size * SLIME_WIDTH_RATIO;
		world.AddMesh(&m_slime, XMMatrixScaling(bodyRadius, bodyRadius * squash, bodyRadius)
			* XMMatrixTranslation(position.x, 0.0f, position.y), slime);

		// 目は、近いほうのプレイヤーを見る。どちらを狙っているのかが、見た目で分かるようにするため
		const Vec2 toPlayer1 = game.GetPlayer(0).position - position;
		const Vec2 toPlayer2 = game.GetPlayer(1).position - position;
		const Vec2 look = ((toPlayer1.LengthSquared() <= toPlayer2.LengthSquared()) ? toPlayer1 : toPlayer2).Normalized();
		const Vec2 side(look.y, -look.x);

		Material eye;
		eye.baseColor = XMFLOAT3(0.01f, 0.01f, 0.012f);
		eye.roughness = 0.06f;
		const float eyeSize = size * 0.15f;
		const float eyeHeight = bodyRadius * 0.62f * squash;
		for (float sign = -1.0f; sign <= 1.0f; sign += 2.0f)
		{
			// 体の表面より少しだけ外に置く（埋まって見えなくならないように）
			const Vec2 eyePosition = position + look * (bodyRadius * 0.86f) + side * (sign * bodyRadius * 0.30f);
			world.AddMesh(&m_sphere, XMMatrixScaling(eyeSize, eyeSize * 1.25f, eyeSize)
				* XMMatrixTranslation(eyePosition.x, eyeHeight, eyePosition.y), eye, false);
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
		world.AddGlow(&m_quad, MakeBillboard(position, 1.1f, 1.1f, camera), Scale(color, 0.45f), MaterialKind::GlowSoft);

		if (lightCount < MAX_BULLET_LIGHT_COUNT)
		{
			world.AddPointLight(position, 3.2f, Scale(color, 0.8f));
			lightCount++;
		}
	}
}

void GameView::AddAoeWarnings(const Game& game, RenderWorld& world) const
{
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		// 地面のすぐ上に、円を寝かせて置く。進み具合（0～1）は、内側の埋まり方としてシェーダーへ渡す
		const float progress = std::min(warning.elapsedSec / Game::AOE_WARNING_SEC, 1.0f);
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
