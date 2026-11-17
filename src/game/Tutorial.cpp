#include "game/Tutorial.h"
#include <algorithm>
#include <iterator>

namespace
{
	// 練習用の敵を出す場所。2体が最初にいる真ん中あたりから、少し奥へ離してある
	const Vec2 DUMMY_POSITION(0.0f, 3.0f);
	const Vec2 CHASER_POSITION(0.0f, 5.5f);

	// 玉を拾う手順：練習台（倒すと玉を落とす）と、最初から置いておく玉の場所（2 体の外側。どちらの猫が取りに行くかを決めさせる）
	const Vec2 ORB_DUMMY_POSITION(0.0f, 3.5f);
	const Vec2 TUTORIAL_ORB_POSITIONS[] = { Vec2(-4.5f, -1.5f), Vec2(4.5f, -1.5f) };
}

void Tutorial::Start(Game& game)
{
	game.StartTutorial();
	m_step = TutorialStep::MovePlayer1;
	m_clearedRemainingSec = 0.0f;
	BeginStep(game);
}

void Tutorial::Update(Game& game, float deltaSec)
{
	if (m_step == TutorialStep::Finished)
	{
		return;
	}

	// 「できた！」を見せている間は、次の手順を始めずに待つ
	if (m_clearedRemainingSec > 0.0f)
	{
		m_clearedRemainingSec -= deltaSec;
		if (m_clearedRemainingSec <= 0.0f)
		{
			m_step = static_cast<TutorialStep>(static_cast<int>(m_step) + 1);
			BeginStep(game);
		}
		return;
	}

	bool isDone = false;
	switch (m_step)
	{
	case TutorialStep::MovePlayer1:
		isDone = UpdateMoveStep(game, 0);
		break;
	case TutorialStep::MovePlayer2:
		isDone = UpdateMoveStep(game, 1);
		break;
	case TutorialStep::TimingHit:
		isDone = UpdateTimingStep(game);
		break;
	case TutorialStep::CollectOrbs:
		isDone = UpdateCollectStep(game);
		break;
	default:
		isDone = UpdateEnemyStep(game);
		break;
	}

	if (isDone)
	{
		m_progress = 1.0f;
		m_clearedRemainingSec = CLEARED_SHOW_SEC;
	}
}

TutorialStep Tutorial::GetStep() const
{
	return m_step;
}

float Tutorial::GetProgress() const
{
	return m_progress;
}

bool Tutorial::IsShowingCleared() const
{
	return m_clearedRemainingSec > 0.0f;
}

bool Tutorial::IsFinished() const
{
	return m_step == TutorialStep::Finished;
}

void Tutorial::BeginStep(Game& game)
{
	m_progress = 0.0f;
	m_movedDistance = 0.0f;

	switch (m_step)
	{
	case TutorialStep::MovePlayer1:
		m_lastPosition = game.GetPlayer(0).position;
		break;
	case TutorialStep::MovePlayer2:
		m_lastPosition = game.GetPlayer(1).position;
		break;
	case TutorialStep::RingHit:
		// 動かず攻撃もしない練習台。リングを当てることだけに集中できる
		game.SpawnEnemyAt(EnemyKind::Basic, DUMMY_POSITION, true);
		break;
	case TutorialStep::DodgeAoe:
		game.SpawnEnemyAt(EnemyKind::Basic, CHASER_POSITION, false);
		break;
	case TutorialStep::TimingHit:
		// 動かない練習台を 1 体（リングの往復を見ながら、押す瞬間だけに集中できる）。
		// 玉を拾う手順と同じ場所に置き、残っていれば、そのまま次の手順の練習台にする（2 体が重ならないように）
		m_timingHitCount = 0;
		game.SpawnEnemyAt(EnemyKind::Basic, ORB_DUMMY_POSITION, true);
		break;
	case TutorialStep::CollectOrbs:
	{
		// 動かない練習台（倒すと玉を落とす）と、最初から落ちている玉。
		// 前の手順（タイミング打ち）の練習台が残っていれば、それを使う
		m_collectedOrbCount = 0;
		const std::vector<Enemy>& enemies = game.GetEnemies();
		if (std::none_of(enemies.begin(), enemies.end(), [](const Enemy& enemy) { return !enemy.IsDying(); }))
		{
			game.SpawnEnemyAt(EnemyKind::Basic, ORB_DUMMY_POSITION, true);
		}
		PlaceTutorialOrbs(game, static_cast<int>(std::size(TUTORIAL_ORB_POSITIONS)));
		break;
	}
	case TutorialStep::Finished:
		break;
	}
}

bool Tutorial::UpdateMoveStep(const Game& game, int playerIndex)
{
	// 前のフレームからどれだけ動いたかを足していく。行ったり来たりでも、動かした分だけ進む
	const Vec2 position = game.GetPlayer(playerIndex).position;
	m_movedDistance += Vec2::Distance(position, m_lastPosition);
	m_lastPosition = position;

	m_progress = std::min(m_movedDistance / REQUIRED_MOVE_DISTANCE, 1.0f);
	return m_movedDistance >= REQUIRED_MOVE_DISTANCE;
}

bool Tutorial::UpdateCollectStep(Game& game)
{
	// 経験値の玉を拾った数を数える
	for (const GameEvent& event : game.GetEvents())
	{
		if (event.kind == GameEventKind::OrbCollected && event.detail == 0)
		{
			m_collectedOrbCount++;
		}
	}
	m_progress = std::min(static_cast<float>(m_collectedOrbCount) / static_cast<float>(REQUIRED_ORB_COUNT), 1.0f);
	if (m_collectedOrbCount >= REQUIRED_ORB_COUNT)
	{
		return true;
	}

	// 玉も練習台も無くなったのに足りない（拾う前に消えた）なら、足りない分を置き直す。この手順で詰まらないように
	if (game.GetExpOrbs().empty() && game.GetEnemies().empty())
	{
		PlaceTutorialOrbs(game, REQUIRED_ORB_COUNT - m_collectedOrbCount);
	}
	return false;
}

bool Tutorial::UpdateTimingStep(const Game& game)
{
	// タイミング打ちが決まった回数を数える（どちらの猫で決めてもよい）
	for (const GameEvent& event : game.GetEvents())
	{
		if (event.kind == GameEventKind::TimingHit)
		{
			m_timingHitCount++;
		}
	}
	m_progress = std::min(static_cast<float>(m_timingHitCount) / static_cast<float>(REQUIRED_TIMING_HIT_COUNT), 1.0f);
	return m_timingHitCount >= REQUIRED_TIMING_HIT_COUNT;
}

void Tutorial::PlaceTutorialOrbs(Game& game, int count) const
{
	constexpr int ORB_VALUE = 1;
	const int positionCount = static_cast<int>(std::size(TUTORIAL_ORB_POSITIONS));
	for (int i = 0; i < count; i++)
	{
		game.SpawnOrbAt(TUTORIAL_ORB_POSITIONS[i % positionCount], ORB_VALUE, false);
	}
}

bool Tutorial::UpdateEnemyStep(const Game& game)
{
	// 敵は1体だけ出している。消えきったら（しぼむ演出も終わったら）できたことにする
	const std::vector<Enemy>& enemies = game.GetEnemies();
	if (enemies.empty())
	{
		return true;
	}

	const Enemy& enemy = enemies.front();
	m_progress = 1.0f - static_cast<float>(enemy.GetHp()) / static_cast<float>(enemy.GetSpec().maxHp);
	return false;
}
