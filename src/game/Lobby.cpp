#include "game/Lobby.h"
#include <algorithm>

void Lobby::Start(Game& game)
{
	// 練習用の状態（敵が出ない・HP が減らない）を借りる
	game.StartTutorial();
	game.SetPlayerBounds(HALF_WIDTH, HALF_DEPTH);
	game.PlacePlayers(Vec2(-START_OFFSET_X, START_Z), Vec2(START_OFFSET_X, START_Z));
	m_portalProgress = 0.0f;
	m_playersInPortal = 0;
}

void Lobby::Update(const Game& game, float deltaSec)
{
	const Vec2 portalCenter(PORTAL_X, PORTAL_Z);
	m_playersInPortal = 0;
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		if (Vec2::Distance(game.GetPlayer(i).position, portalCenter) <= PORTAL_RADIUS)
		{
			m_playersInPortal++;
		}
	}

	// 2体ともそろっている間だけ進む。1体でも出たら、ゆっくり元に戻る
	const float step = deltaSec / CHARGE_SEC;
	if (m_playersInPortal == Game::PLAYER_COUNT)
	{
		m_portalProgress = std::min(m_portalProgress + step, 1.0f);
	}
	else
	{
		m_portalProgress = std::max(m_portalProgress - step * DISCHARGE_RATE, 0.0f);
	}
}

float Lobby::GetPortalProgress() const
{
	return m_portalProgress;
}

int Lobby::GetPlayersInPortal() const
{
	return m_playersInPortal;
}

bool Lobby::IsDeparting() const
{
	return m_portalProgress >= 1.0f;
}
