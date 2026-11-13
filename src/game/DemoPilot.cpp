#include "game/DemoPilot.h"
#include <cmath>

GameInput DemoPilot::Update(const Game& game) const
{
	GameInput input;
	if (game.GetState() == GameState::UpgradeChoice)
	{
		// 強化は毎回違うものを順番に選ぶ
		input.upgradeChoice = game.GetStage() % Game::UPGRADE_CHOICE_COUNT;
		return input;
	}

	// 2体の真ん中にいちばん近い、生きている敵を狙う。いなければフィールドの真ん中へ戻る
	const Vec2 middle = Vec2::Lerp(game.GetPlayer(0).position, game.GetPlayer(1).position, 0.5f);
	Vec2 target(0.0f, 0.0f);
	float nearestDistanceSq = -1.0f;
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying())
		{
			continue;
		}
		const float distanceSq = (enemy.GetPosition() - middle).LengthSquared();
		if (nearestDistanceSq < 0.0f || distanceSq < nearestDistanceSq)
		{
			nearestDistanceSq = distanceSq;
			target = enemy.GetPosition();
		}
	}

	const float angle = game.GetElapsedSec() * ORBIT_SPEED;
	const Vec2 axis(std::cos(angle), std::sin(angle));
	const Vec2 goals[Game::PLAYER_COUNT] = { target - axis * FLANK_DISTANCE, target + axis * FLANK_DISTANCE };

	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		const Vec2 toGoal = goals[i] - game.GetPlayer(i).position;
		if (toGoal.Length() > ARRIVE_DISTANCE)
		{
			input.players[i].move = toGoal;
		}
		input.players[i].isFiring = (nearestDistanceSq >= 0.0f);
	}
	return input;
}
