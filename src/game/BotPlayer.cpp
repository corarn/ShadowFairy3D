#include "game/BotPlayer.h"
#include <algorithm>
#include <cmath>

namespace
{
	constexpr float TWO_PI = 6.2831853f;

	// 腕前の一覧。下手なほうから順。
	// 人の反応（見てから指が動くまで）は、速い人で 0.2 秒くらい。2体を同時に動かすぶん、もっと遅れる
	const BotSkill SKILLS[BotPlayer::SKILL_COUNT] =
	{
		// 名前       気づくまで  決め直す間隔  読み違い  動き続ける度合い  タイミング打ちの成功率
		{ "beginner", 0.45f, 0.28f, 0.35f, 0.0f, 0.2f },
		{ "average",  0.30f, 0.18f, 0.20f, 0.5f, 0.5f },
		{ "skilled",  0.18f, 0.10f, 0.08f, 1.0f, 0.8f },
	};

	// 強化を選ぶ順番（先に書いたものほど優先）。人がよく取りそうな順（攻撃が増えるもの → リングを強くするもの → 守り）。
	// いつもこの順だと、後ろのスキルの数字（取ったときのクリア率）が取れないので、UPGRADE_RANDOM_CHANCE の割合で、出ている 3 つからでたらめに選ぶ
	const UpgradeKind UPGRADE_PRIORITY[] =
	{
		UpgradeKind::PincerLightning, UpgradeKind::SecondRing, UpgradeKind::Shockwave, UpgradeKind::RingSpeed,
		UpgradeKind::Tension, UpgradeKind::BindingThread, UpgradeKind::RingSize, UpgradeKind::MaxHp,
	};
	constexpr float UPGRADE_RANDOM_CHANCE = 0.3f;

	// ボスの予告のまわりに余白を取るとき、ずらして調べる8方向
	constexpr int MARGIN_DIRECTION_COUNT = 8;

	// 合体している間、リングは猫のまわり（この半径）を回る。その輪が敵の体を通る距離に立つ
	constexpr float FUSED_STAND_DISTANCE = 2.6f;

	// 敵がいないときに待つ場所（真ん中から左右へ）
	constexpr float HOME_OFFSET_X = 2.5f;

	Vec2 UnitVector(int index, int count)
	{
		const float angle = TWO_PI * static_cast<float>(index) / static_cast<float>(count);
		return Vec2(std::cos(angle), std::sin(angle));
	}
}

BotPlayer::BotPlayer(const BotSkill& skill, uint32_t seed)
	: m_skill(skill)
	, m_random(seed)
{
}

const BotSkill& BotPlayer::GetSkill(int index)
{
	return SKILLS[index];
}

GameInput BotPlayer::MakeInput(const Game& game, float deltaSec)
{
	GameInput input;
	m_timeSec += deltaSec;

	if (game.GetState() == GameState::UpgradeChoice)
	{
		// どれを選ぶかは、選ぶ画面に入った最初の 1 回だけ決める（毎フレーム決め直すと、でたらめに選ぶ分がぶれる）
		if (!m_isChoosing)
		{
			m_isChoosing = true;
			m_wantedUpgradeIndex = DecideUpgrade(game);
		}
		ChooseUpgrade(game, input);
		m_hasGoals = false;
		return input;
	}
	m_isChoosing = false;
	if (game.GetState() != GameState::Playing)
	{
		return input;
	}

	if (!m_hasGoals)
	{
		for (int i = 0; i < Game::PLAYER_COUNT; i++)
		{
			m_goals[i] = game.GetPlayer(i).position;
		}
		m_hasGoals = true;
		m_decisionRemainingSec = 0.0f;
	}

	const float speed = GetMoveSpeed(game);
	m_decisionRemainingSec -= deltaSec;
	if (m_decisionRemainingSec <= 0.0f)
	{
		m_decisionRemainingSec = m_skill.decisionIntervalSec;
		CollectHazards(game);

		if (game.IsFused())
		{
			// 合体している間は1体なので、2体ぶんの行き先を同じにする
			m_goals[0] = PlanGoal(game, 0, speed);
			m_goals[1] = m_goals[0];
		}
		else
		{
			// 危ない猫を先に考える。2体とも危なければ、攻撃が早く来るほう。どちらも安全なら、交互に考える
			int cat = m_nextCat;
			const float urgency0 = GetUrgency(game, 0, speed);
			const float urgency1 = GetUrgency(game, 1, speed);
			if (urgency0 >= 0.0f && (urgency1 < 0.0f || urgency0 <= urgency1))
			{
				cat = 0;
			}
			else if (urgency1 >= 0.0f)
			{
				cat = 1;
			}
			m_goals[cat] = PlanGoal(game, cat, speed);
			m_nextCat = 1 - cat;
		}

		// 予告は Game の中身を指しているので、次のフレームには持ち越さない
		m_hazards.clear();
	}

	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		const Vec2 toGoal = m_goals[i] - game.GetPlayer(i).position;
		if (toGoal.Length() > ARRIVE_DISTANCE)
		{
			input.players[i].move = toGoal.Normalized();
		}

		// タイミング打ち：使える状態で窓が開いた瞬間に、線の近くに敵が TIMING_MIN_LINE_ENEMIES 体以上並んでいれば（ボス戦はボスが線の近くにいれば）、
		// 腕前ごとの割合で「押せる」かを決め、押せるなら窓の間だけ押す。押せないなら押さない（外して待たされることもしない）。
		// 1 回使うと敵を 4 体倒すまで使えない切り札なので、人も「敵が並んだ今」に使う
		const bool isWindowOpen = game.IsTimingWindowOpen(i);
		if (isWindowOpen && !m_wasWindowOpen[i])
		{
			const int neededCount = game.IsBossStage() ? 1 : TIMING_MIN_LINE_ENEMIES;
			m_willHitTiming[i] = (CountEnemiesNearLine(game) >= neededCount) && (m_random.NextFloat() < m_skill.timingSuccessRate);
		}
		m_wasWindowOpen[i] = isWindowOpen;
		input.players[i].isFiring = isWindowOpen && m_willHitTiming[i];

		// 合体している間は、弾のボタンで 3 方向の弾を撃てる（押しっぱなしでよい）
		if (game.IsFused())
		{
			input.players[i].isFiring = (FindTarget(game) != nullptr);
		}
	}

	// 合体は「押した瞬間」しか効かないので、押す・離すをくり返す
	input.isFuseDown = game.CanFuse() && (std::fmod(m_timeSec, PRESS_CYCLE_SEC) < PRESS_CYCLE_SEC / 2.0f);
	return input;
}

int BotPlayer::DecideUpgrade(const Game& game)
{
	// たまに、出ている 3 つからでたらめに選ぶ（ボットの乱数を使うので、毎回同じに進む）
	const bool isRandomPick = (m_random.NextFloat() < UPGRADE_RANDOM_CHANCE);
	const int randomIndex = static_cast<int>(m_random.NextIndex(Game::UPGRADE_CHOICE_COUNT));

	// 出ている3つのうち、優先の順でいちばん先のものを選ぶ
	int wantedIndex = isRandomPick ? randomIndex : 0;
	int bestRank = static_cast<int>(std::size(UPGRADE_PRIORITY));
	for (int i = 0; i < Game::UPGRADE_CHOICE_COUNT && !isRandomPick; i++)
	{
		for (int rank = 0; rank < bestRank; rank++)
		{
			if (game.GetUpgradeOffer(i) == UPGRADE_PRIORITY[rank])
			{
				bestRank = rank;
				wantedIndex = i;
			}
		}
	}

	// HP が半分以下なら、何よりも先に「最大 HP」を取る（増えたぶんだけ回復もするので。人も、危ないときは回復を選ぶ）
	if (game.GetPartyHp() * 2 <= game.GetPartyMaxHp())
	{
		for (int i = 0; i < Game::UPGRADE_CHOICE_COUNT; i++)
		{
			if (game.GetUpgradeOffer(i) == UpgradeKind::MaxHp)
			{
				wantedIndex = i;
			}
		}
	}

	// 比べ方で「必ず取る」と決めた強化が出ていれば、何よりも先にそれを取る（ふだんの遊びでは使わない）
	for (int i = 0; i < Game::UPGRADE_CHOICE_COUNT; i++)
	{
		if (static_cast<int>(game.GetUpgradeOffer(i)) == m_forcedUpgrade)
		{
			wantedIndex = i;
		}
	}
	return wantedIndex;
}

void BotPlayer::SetForcedUpgrade(int upgradeKind)
{
	m_forcedUpgrade = upgradeKind;
}

void BotPlayer::ChooseUpgrade(const Game& game, GameInput& input) const
{
	// 人と同じ手順で選ぶ：カーソルを合わせてから、決定を押す。「押した瞬間」しか効かないので、押す・離すをくり返す
	const bool isPressing = std::fmod(game.GetStateElapsedSec(), PRESS_CYCLE_SEC) < PRESS_CYCLE_SEC / 2.0f;
	const int cursor = game.GetUpgradeCursor();
	const int wantedIndex = m_wantedUpgradeIndex;
	if (cursor != wantedIndex)
	{
		const int direction = (cursor < wantedIndex) ? GameInput::MENU_RIGHT : GameInput::MENU_LEFT;
		input.menuDirection = isPressing ? direction : GameInput::MENU_NONE;
	}
	else
	{
		input.isConfirmDown = isPressing;
	}
}

void BotPlayer::CollectHazards(const Game& game)
{
	m_hazards.clear();

	// 読み違い：決め直すたびに、予告を少し大きめ・小さめに見積もる
	const float error = m_random.NextRange(-m_skill.judgeErrorM, m_skill.judgeErrorM);

	// 敵の円の予告。出てから reactionSec たつまでは、まだ気づいていない
	const float warningSec = game.GetAoeWarningSec();
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		if (warning.elapsedSec < m_skill.reactionSec)
		{
			continue;
		}
		Hazard hazard{};
		hazard.zone = nullptr;
		hazard.center = warning.center;
		hazard.radius = std::max(warning.radius + Game::PLAYER_RADIUS + HAZARD_MARGIN + error, 0.0f);
		hazard.remainingSec = warningSec - warning.elapsedSec;
		m_hazards.push_back(hazard);
	}

	// ボスの予告のうち、「中にいたら当たる」もの（集合・散開・色あわせは、GetGimmickPenalty が見る）
	for (const BossZone& zone : game.GetBoss().GetZones())
	{
		if (zone.rule != ZoneRule::Danger || zone.elapsedSec < m_skill.reactionSec)
		{
			continue;
		}
		Hazard hazard{};
		hazard.zone = &zone;
		hazard.margin = std::max(HAZARD_MARGIN + error, 0.0f);
		hazard.remainingSec = zone.durationSec - zone.elapsedSec;
		m_hazards.push_back(hazard);
	}
}

bool BotPlayer::IsInsideHazard(const Hazard& hazard, const Vec2& point) const
{
	if (hazard.zone == nullptr)
	{
		return (point - hazard.center).LengthSquared() < hazard.radius * hazard.radius;
	}
	if (Boss::IsInside(*hazard.zone, point))
	{
		return true;
	}

	// 余白：まわりの8方向へ余白ぶんずらした点のどれかが中なら、中として扱う（ふちのすぐ外も、危ない所として避ける）
	if (hazard.margin > 0.0f)
	{
		for (int i = 0; i < MARGIN_DIRECTION_COUNT; i++)
		{
			if (Boss::IsInside(*hazard.zone, point + UnitVector(i, MARGIN_DIRECTION_COUNT) * hazard.margin))
			{
				return true;
			}
		}
	}
	return false;
}

bool BotPlayer::WillBeHit(const Game& game, const Vec2& from, const Vec2& goal, float speed) const
{
	const Vec2 path = goal - from;
	const float distance = path.Length();
	const float travelSec = distance / speed;
	const Vec2 direction = (distance > 0.0f) ? path / distance : Vec2();

	// 予告：攻撃が出る瞬間にいる場所（歩いている途中か、着いて待っている所）が、中か
	for (const Hazard& hazard : m_hazards)
	{
		const Vec2 position = (hazard.remainingSec >= travelSec) ? goal : from + direction * (speed * hazard.remainingSec);
		if (IsInsideHazard(hazard, position))
		{
			return true;
		}
	}

	// 敵の弾：少し先まで、同じ時刻の「弾の場所」と「猫の場所」を比べる
	const float hitDistance = Game::PLAYER_RADIUS + Game::BULLET_RADIUS + BULLET_MARGIN;
	for (const Bullet& bullet : game.GetBullets())
	{
		if (!bullet.isEnemyBullet || bullet.ageSec < m_skill.reactionSec)
		{
			continue;
		}
		for (float timeSec = 0.0f; timeSec <= BULLET_LOOKAHEAD_SEC; timeSec += BULLET_STEP_SEC)
		{
			const Vec2 bulletPosition = bullet.position + bullet.direction * (Game::GetBulletSpeed(bullet) * timeSec);
			const Vec2 catPosition = (timeSec >= travelSec) ? goal : from + direction * (speed * timeSec);
			if ((bulletPosition - catPosition).LengthSquared() < hitDistance * hitDistance)
			{
				return true;
			}
		}
	}

	// 構えている敵：構えに気づいたら（構えてから reactionSec たったら）、これから撃たれる弾も、決まった向きに飛ぶものとして予想する。
	// 人も、構えを見てから、線の上をよける
	const float enemyBulletSpeed = Game::ENEMY_BULLET_SPEED;
	for (const Enemy& enemy : game.GetEnemies())
	{
		const float aimedSec = enemy.GetAimProgress() * Enemy::AIM_SEC;
		if (enemy.GetAimProgress() <= 0.0f || aimedSec < m_skill.reactionSec)
		{
			continue;
		}
		const float fireInSec = Enemy::AIM_SEC - aimedSec;
		for (float timeSec = fireInSec; timeSec <= fireInSec + BULLET_LOOKAHEAD_SEC; timeSec += BULLET_STEP_SEC)
		{
			const Vec2 bulletPosition = enemy.GetPosition() + enemy.GetAimDirection() * (enemyBulletSpeed * (timeSec - fireInSec));
			const Vec2 catPosition = (timeSec >= travelSec) ? goal : from + direction * (speed * timeSec);
			if ((bulletPosition - catPosition).LengthSquared() < hitDistance * hitDistance)
			{
				return true;
			}
		}
	}
	return false;
}

float BotPlayer::GetUrgency(const Game& game, int cat, float speed) const
{
	constexpr float NOT_URGENT = -1.0f;

	// 敵の弾は、いつ当たるかまでは数えずに「すぐ来る」として扱う
	constexpr float BULLET_URGENCY_SEC = 0.2f;

	const Vec2 from = game.GetPlayer(cat).position;
	if (!WillBeHit(game, from, m_goals[cat], speed))
	{
		return NOT_URGENT;
	}

	// 今の予定のままだと当たる予告のうち、いちばん早く来るものまでの秒数
	const Vec2 path = m_goals[cat] - from;
	const float distance = path.Length();
	const float travelSec = distance / speed;
	const Vec2 direction = (distance > 0.0f) ? path / distance : Vec2();
	float soonestSec = BULLET_URGENCY_SEC;
	bool isHitByZone = false;
	for (const Hazard& hazard : m_hazards)
	{
		const Vec2 position = (hazard.remainingSec >= travelSec) ? m_goals[cat] : from + direction * (speed * hazard.remainingSec);
		if (IsInsideHazard(hazard, position) && (!isHitByZone || hazard.remainingSec < soonestSec))
		{
			soonestSec = hazard.remainingSec;
			isHitByZone = true;
		}
	}
	return std::max(soonestSec, 0.0f);
}

Vec2 BotPlayer::PlanGoal(const Game& game, int cat, float speed) const
{
	const Vec2 position = game.GetPlayer(cat).position;
	const Enemy* target = FindTarget(game);
	const float maxDistance = Game::ARENA_RADIUS - Game::PLAYER_RADIUS - WALL_MARGIN;

	// まず「動かない」を基準にして、それより点数の高い候補があれば乗り換える
	Vec2 best = position;
	float bestScore = ScoreGoal(game, cat, position, target, speed);
	const auto consider = [&](Vec2 candidate)
	{
		// 壁の外は行き先にしない
		const float fromCenter = candidate.Length();
		if (fromCenter > maxDistance)
		{
			candidate = candidate * (maxDistance / fromCenter);
		}
		const float score = ScoreGoal(game, cat, candidate, target, speed);
		if (score > bestScore)
		{
			bestScore = score;
			best = candidate;
		}
	};

	// 今の場所のまわり（いくつかの距離 × いくつかの向き）
	for (int ring = 1; ring <= CANDIDATE_RING_COUNT; ring++)
	{
		for (int i = 0; i < CANDIDATE_DIRECTION_COUNT; i++)
		{
			consider(position + UnitVector(i, CANDIDATE_DIRECTION_COUNT) * (CANDIDATE_RING_STEP * static_cast<float>(ring)));
		}
	}

	// 今の行き先のまま
	consider(m_goals[cat]);

	// 近くの玉の場所そのもの
	if (!game.IsFused())
	{
		for (const ExpOrb& orb : game.GetExpOrbs())
		{
			if (orb.attractedPlayer < 0 && Vec2::Distance(orb.position, position) < ORB_SEEK_DISTANCE)
			{
				consider(orb.position);
			}
		}
	}

	// 狙った敵を、相手の猫とはさむ場所そのもの（敵をはさんで、相手の猫の反対側）
	if (target != nullptr && !game.IsFused())
	{
		Vec2 away = (target->GetPosition() - m_goals[1 - cat]).Normalized();
		if (away.LengthSquared() <= 0.0f)
		{
			away = Vec2(1.0f, 0.0f);
		}
		consider(target->GetPosition() + away * GetFlankDistance(*target));
	}
	return best;
}

float BotPlayer::GetFlankDistance(const Enemy& target)
{
	// 弾を撃つ敵は、離れてはさむ（近いと、撃たれた弾が気づく前に届く。離れていれば、弾が届くまでに横へよけられる）
	if (target.GetSpec().attack == EnemyAttack::BulletAtNearestPlayer)
	{
		return SHOOTER_FLANK_DISTANCE;
	}
	return target.GetSpec().radius + Game::PLAYER_RADIUS + FLANK_GAP;
}

float BotPlayer::ScoreGoal(const Game& game, int cat, const Vec2& candidate, const Enemy* target, float speed) const
{
	const Vec2 position = game.GetPlayer(cat).position;
	const bool isFused = game.IsFused();
	const Vec2 other = isFused ? candidate : m_goals[1 - cat];
	float score = 0.0f;

	// 当たると分かっている行き先は、ほかの何よりも避ける（合体している間は、何も食らわない）
	if (!isFused && WillBeHit(game, position, candidate, speed))
	{
		score -= HIT_PENALTY;
	}
	score -= GetGimmickPenalty(game, cat, candidate);

	// かけらが落ちていたら、近いほうの猫が拾いに行く（もう片方は、いつもどおり敵を狙う）
	const FusionShard* nearestShard = nullptr;
	if (!isFused && game.GetShardCount() < Game::FUSION_SHARD_COST)
	{
		float nearestDistance = 0.0f;
		for (const FusionShard& shard : game.GetShards())
		{
			const float distance = Vec2::Distance(shard.position, position);
			if (nearestShard == nullptr || distance < nearestDistance)
			{
				nearestDistance = distance;
				nearestShard = &shard;
			}
		}
		if (nearestShard != nullptr && Vec2::Distance(nearestShard->position, game.GetPlayer(1 - cat).position) < nearestDistance)
		{
			nearestShard = nullptr;
		}
	}

	// 玉：自分のほうが近い玉へ寄る。ただし、敵をはさむ線（下の加点）を捨てるほど強くはしない
	// （人も「広がって倒す → 寄って拾う」をくり返す。拾いに行く間も、もう片方の猫は敵を見ている）
	if (!isFused)
	{
		score += ScoreOrbs(game, cat, candidate, speed);
	}

	if (nearestShard != nullptr)
	{
		score += 70.0f - 14.0f * Vec2::Distance(candidate, nearestShard->position);
	}
	else if (target != nullptr)
	{
		const Vec2 targetPosition = target->GetPosition();
		const float targetRadius = target->GetSpec().radius;
		const float distanceToTarget = Vec2::Distance(candidate, targetPosition);
		if (isFused)
		{
			// リングは猫のまわりを回るので、その輪が敵の体を通る距離に立つ
			score -= 10.0f * std::abs(distanceToTarget - FUSED_STAND_DISTANCE);
		}
		else
		{
			// リングは2体を結ぶ線の上を往復する。その線が、敵の体の上を通るほど良い。
			// 敵が線の端（どちらかの猫のすぐそば）にあるより、2体の間にあるほうが、往復のたびに確実に当たる
			float ratio = 0.0f;
			const float lineDistance = DistanceToSegment(targetPosition, candidate, other, ratio);
			const float hitRadius = game.GetRingRadius() + targetRadius;
			float line = LINE_SCORE * std::clamp(1.0f - std::max(lineDistance - hitRadius * 0.5f, 0.0f) / 2.0f, 0.0f, 1.0f);
			if (ratio < 0.12f || ratio > 0.88f)
			{
				line *= 0.3f;
			}
			score += line;

			// 敵から離れすぎると、リングの往復に時間がかかる。近すぎると、敵の足元の範囲攻撃に入る
			score -= 8.0f * std::abs(distanceToTarget - GetFlankDistance(*target));

			// ほかの敵も同じ線の上にいれば、まとめて当たる（串刺し: リングの 1 回の片道でまとめて倒すと、経験値の玉が大きくなる）
			int extraCount = 0;
			for (const Enemy& enemy : game.GetEnemies())
			{
				float extraRatio = 0.0f;
				if (&enemy == target || enemy.IsDying() || extraCount >= EXTRA_LINE_MAX_COUNT)
				{
					continue;
				}
				if (DistanceToSegment(enemy.GetPosition(), candidate, other, extraRatio) < game.GetRingRadius() + enemy.GetSpec().radius
					&& extraRatio > 0.05f && extraRatio < 0.95f)
				{
					score += EXTRA_LINE_SCORE;
					extraCount++;
				}
			}
		}
	}
	else
	{
		// 敵がいない：真ん中の近くで、左右に分かれて待つ
		const Vec2 home((cat == 0) ? -HOME_OFFSET_X : HOME_OFFSET_X, 0.0f);
		score -= 5.0f * Vec2::Distance(candidate, home);
	}

	// 敵が自分の足元に出す範囲攻撃の中には、最初から立たない
	for (const Enemy& enemy : game.GetEnemies())
	{
		const EnemySpec& spec = enemy.GetSpec();
		if (enemy.IsDying() || enemy.GetKind() == EnemyKind::Boss || spec.attack != EnemyAttack::AoeAtSelf)
		{
			continue;
		}
		if (Vec2::Distance(candidate, enemy.GetPosition()) < spec.castRadius + Game::PLAYER_RADIUS + 0.25f)
		{
			score -= 60.0f;
		}
	}

	// 弾を撃つ敵に狙われている間は、撃たれる前から横へ動き続ける（敵は、近いほうの猫を狙う）
	if (!isFused && m_skill.strafeWeight > 0.0f)
	{
		const Vec2 otherPosition = game.GetPlayer(1 - cat).position;
		for (const Enemy& enemy : game.GetEnemies())
		{
			if (enemy.IsDying() || enemy.GetSpec().attack != EnemyAttack::BulletAtNearestPlayer
				|| Vec2::Distance(enemy.GetPosition(), position) > Vec2::Distance(enemy.GetPosition(), otherPosition))
			{
				continue;
			}

			// 動く向きのうち、敵から見て横の成分だけを数える（敵のほうへ・敵から遠ざかる向きに動いても、弾はよけられない）
			const Vec2 fromEnemy = (position - enemy.GetPosition()).Normalized();
			const Vec2 moved = candidate - position;
			const float sideways = (moved - fromEnemy * moved.Dot(fromEnemy)).Length();
			score += STRAFE_SCORE * m_skill.strafeWeight * std::min(sideways, STRAFE_FULL_DISTANCE);
			break;
		}
	}

	// 結びの糸を持っていたら、線で敵を横切る（今の線と、動いた後の線で、敵が反対側になる）行き先を、少しだけ好む
	if (!isFused && game.GetUpgradeLevel(UpgradeKind::BindingThread) > 0)
	{
		score += ScoreThreadSweep(game, cat, candidate, other);
	}

	// 相手の猫に近づきすぎない（リングが往復する長さが要る。足元を狙う範囲攻撃に、2体まとめて入らない）
	if (!isFused)
	{
		constexpr float MIN_SEPARATION = 1.6f;
		const float separation = Vec2::Distance(candidate, other);
		if (separation < MIN_SEPARATION)
		{
			score -= 40.0f * (MIN_SEPARATION - separation);
		}
	}

	// 壁ぎわは、逃げる向きが減るので、少し避ける
	score -= 6.0f * std::max(candidate.Length() - (Game::ARENA_RADIUS - 1.8f), 0.0f);

	// 動く距離が短いほうを、少しだけ好む。今の行き先のままでよければ、変えない（行ったり来たりを防ぐ）
	score -= 1.5f * Vec2::Distance(candidate, position);
	if (Vec2::Distance(candidate, m_goals[cat]) < 0.5f)
	{
		score += 6.0f;
	}
	return score;
}

int BotPlayer::CountEnemiesNearLine(const Game& game)
{
	const Vec2 a = game.GetPlayer(0).position;
	const Vec2 b = game.GetPlayer(1).position;
	int count = 0;
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying())
		{
			continue;
		}
		float ratio = 0.0f;
		const float distance = DistanceToSegment(enemy.GetPosition(), a, b, ratio);
		if (distance <= game.GetRingRadius() * TIMING_RING_REACH_SCALE + enemy.GetSpec().radius && ratio > 0.0f && ratio < 1.0f)
		{
			count++;
		}
	}
	return count;
}

float BotPlayer::ScoreThreadSweep(const Game& game, int cat, const Vec2& candidate, const Vec2& other)
{
	// 外積の符号で、線のどちら側かを決める
	const auto sideOf = [](const Vec2& a, const Vec2& b, const Vec2& point)
	{
		const Vec2 line = b - a;
		const Vec2 toPoint = point - a;
		return (line.x * toPoint.y - line.y * toPoint.x) >= 0.0f;
	};
	const Vec2 nowA = game.GetPlayer(cat).position;
	const Vec2 nowB = game.GetPlayer(1 - cat).position;
	int sweptCount = 0;
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying() || enemy.GetKind() == EnemyKind::Boss || sweptCount >= THREAD_SWEEP_MAX_COUNT)
		{
			continue;
		}

		// 動いた後の線の、端から端の間にいる敵だけ（線の延長で反対側になっても、切れない）
		float ratio = 0.0f;
		DistanceToSegment(enemy.GetPosition(), candidate, other, ratio);
		if (ratio <= 0.0f || ratio >= 1.0f)
		{
			continue;
		}
		if (sideOf(nowA, nowB, enemy.GetPosition()) != sideOf(candidate, other, enemy.GetPosition()))
		{
			sweptCount++;
		}
	}
	return THREAD_SWEEP_SCORE * static_cast<float>(sweptCount);
}

float BotPlayer::ScoreOrbs(const Game& game, int cat, const Vec2& candidate, float speed) const
{
	const Vec2 position = game.GetPlayer(cat).position;
	const Vec2 otherPosition = game.GetPlayer(1 - cat).position;
	const bool isHurt = game.GetPartyHp() < game.GetPartyMaxHp();
	float total = 0.0f;
	for (const ExpOrb& orb : game.GetExpOrbs())
	{
		// もう吸い寄せられている玉・相手の猫のほうが近い玉は、相手に任せる
		if (orb.attractedPlayer >= 0 || Vec2::Distance(orb.position, otherPosition) < Vec2::Distance(orb.position, position))
		{
			continue;
		}

		// 着く前に消える玉は追わない
		const float reachDistance = std::max(Vec2::Distance(position, orb.position) - Game::ORB_ATTRACT_RADIUS, 0.0f);
		if (reachDistance / speed > Game::GetOrbRemainingSec(orb))
		{
			continue;
		}

		// 回復の玉は、HP が減っているときだけ追う（減っていないときに取っても、何も起きない）
		const float worth = orb.isHeal ? (isHurt ? HEAL_ORB_SCORE : 0.0f) : ORB_SCORE_PER_EXP * static_cast<float>(orb.value);

		// 吸い寄せられる距離に入れば取れたのと同じ。そこから遠いほど、点数を下げる
		const float gap = std::max(Vec2::Distance(candidate, orb.position) - Game::ORB_ATTRACT_RADIUS * ORB_REACH_RATIO, 0.0f);
		total += worth * std::clamp(1.0f - gap / ORB_SEEK_DISTANCE, 0.0f, 1.0f);
	}
	return std::min(total, ORB_SCORE_CAP);
}

float BotPlayer::GetGimmickPenalty(const Game& game, int cat, const Vec2& candidate) const
{
	const Vec2 position = game.GetPlayer(cat).position;
	const Vec2 other = m_goals[1 - cat];
	float penalty = 0.0f;
	for (const BossZone& zone : game.GetBoss().GetZones())
	{
		if (zone.rule == ZoneRule::Danger || zone.elapsedSec < m_skill.reactionSec)
		{
			continue;
		}

		// 円のふちぎりぎりではなく、少し内側（外側）を目指す
		constexpr float INNER_MARGIN = 0.8f;
		switch (zone.rule)
		{
		case ZoneRule::Stack:
		{
			// 円は持ち主に付いて動く。持ち主でないほうが、持ち主のそばへ行く。持ち主は、相手が来やすいよう、なるべく動かない
			const float gap = std::max(Vec2::Distance(candidate, other) - (zone.radius - INNER_MARGIN), 0.0f);
			if (zone.ownerPlayer != cat)
			{
				penalty += 150.0f * gap;
			}
			else
			{
				penalty += 45.0f * gap + 25.0f * Vec2::Distance(candidate, position);
			}
			break;
		}

		case ZoneRule::Spread:
			// 2体それぞれの円に、相手が入らないよう離れる
			penalty += 200.0f * std::max((zone.radius + INNER_MARGIN) - Vec2::Distance(candidate, other), 0.0f);
			break;

		case ZoneRule::Tower:
			// 自分の色の円に入る
			if (zone.ownerPlayer == cat)
			{
				penalty += 150.0f * std::max(Vec2::Distance(candidate, zone.center) - (zone.radius - INNER_MARGIN), 0.0f);
			}
			break;

		default:
			break;
		}
	}
	return penalty;
}

const Enemy* BotPlayer::FindTarget(const Game& game)
{
	// 2体の真ん中にいちばん近い、生きている敵を狙う。
	// ただし弾を撃つ敵は、少し遠くても先に狙う（離れたまま撃ち続けるので、放っておくと弾が増え続ける。人も先に片づける）
	const Vec2 middle = Vec2::Lerp(game.GetPlayer(0).position, game.GetPlayer(1).position, 0.5f);
	const Enemy* target = nullptr;
	float bestDistance = 0.0f;
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying())
		{
			continue;
		}
		const bool isShooter = (enemy.GetSpec().attack == EnemyAttack::BulletAtNearestPlayer);
		const float distance = Vec2::Distance(enemy.GetPosition(), middle) - (isShooter ? SHOOTER_PRIORITY_DISTANCE : 0.0f);
		if (target == nullptr || distance < bestDistance)
		{
			bestDistance = distance;
			target = &enemy;
		}
	}
	return target;
}

float BotPlayer::GetMoveSpeed(const Game& game)
{
	return game.GetPlayerMoveSpeed();
}

// 点から線分（a～b）までの距離。outRatio には、いちばん近い点が線分のどこにあるか（0 = a、1 = b）が入る
float BotPlayer::DistanceToSegment(const Vec2& point, const Vec2& a, const Vec2& b, float& outRatio)
{
	const Vec2 line = b - a;
	const float lengthSq = line.LengthSquared();
	outRatio = (lengthSq > 0.0f) ? std::clamp((point - a).Dot(line) / lengthSq, 0.0f, 1.0f) : 0.0f;
	return Vec2::Distance(point, a + line * outRatio);
}
