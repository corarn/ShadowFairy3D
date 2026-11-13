#include "game/Tutorial.h"
#include <algorithm>

namespace
{
	// 練習用の敵を出す場所。2体が最初にいる真ん中あたりから、少し奥へ離してある
	const Vec2 DUMMY_POSITION(0.0f, 3.0f);
	const Vec2 CHASER_POSITION(0.0f, 5.5f);
	const Vec2 SHOOTER_POSITION(7.0f, 4.5f);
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
	case TutorialStep::Shoot:
		game.SpawnEnemyAt(EnemyKind::Ranged, SHOOTER_POSITION, false);
		break;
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
