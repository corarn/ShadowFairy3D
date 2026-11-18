#include "game/DemoPilot.h"
#include <cmath>

GameInput DemoPilot::Update(const Game& game) const
{
	GameInput input;
	if (game.GetState() == GameState::UpgradeChoice)
	{
		// 人と同じ手順で選ぶ：カーソルを合わせてから決定を押す。
		// 自動で出る攻撃（はさみ雷・衝撃波）があればそれを優先して、撮影や計測でその演出も通るようにする
		int wantedIndex = game.GetLevel() % Game::UPGRADE_CHOICE_COUNT;
		for (int i = 0; i < Game::UPGRADE_CHOICE_COUNT; i++)
		{
			const UpgradeKind offer = game.GetUpgradeOffer(i);
			if (offer == UpgradeKind::PincerLightning || offer == UpgradeKind::Shockwave)
			{
				wantedIndex = i;
			}
		}

		// 「押した瞬間」しか効かないので、押す・離すを交互にくり返す
		const bool isPressing = std::fmod(game.GetStateElapsedSec(), PRESS_CYCLE_SEC) < PRESS_CYCLE_SEC / 2.0f;
		const int cursor = game.GetUpgradeCursor();
		if (cursor != wantedIndex)
		{
			const int direction = (cursor < wantedIndex) ? GameInput::MENU_RIGHT : GameInput::MENU_LEFT;
			input.menuDirection = isPressing ? direction : GameInput::MENU_NONE;
		}
		else
		{
			input.isConfirmDown = isPressing;
		}
		return input;
	}

	// 2体の真ん中にいちばん近い、生きている敵を狙う。いなければフィールドの真ん中へ戻る
	const Vec2 middle = Vec2::Lerp(game.GetPlayer(0).position, game.GetPlayer(1).position, 0.5f);
	Vec2 target(0.0f, 0.0f);
	float nearestDistanceSq = -1.0f;
	float targetRadius = 0.0f;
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
			targetRadius = enemy.GetSpec().radius;
		}
	}

	const float angle = game.GetElapsedSec() * ORBIT_SPEED;
	const Vec2 axis(std::cos(angle), std::sin(angle));
	// 体の大きい敵（ボス）は、そのぶん離れてはさむ
	const float flankDistance = FLANK_DISTANCE + targetRadius;
	Vec2 goals[Game::PLAYER_COUNT] = { target - axis * flankDistance, target + axis * flankDistance };

	// 経験値の玉が近くに落ちていたら、白猫（2P）が拾いに行く（黒猫はそのまま敵を見る）。
	// 「広がって倒す → 寄って拾う」の流れが、撮影でも見えるように
	// 2 体は重ならない（押し合う）ので、黒猫の行き先のすぐそばの玉は取りに行かない（押し合って止まる絵にしない）
	float nearestOrbDistanceSq = ORB_SEEK_DISTANCE * ORB_SEEK_DISTANCE;
	const float minCatGap = Game::PLAYER_RADIUS * 2.0f + CAT_GAP_MARGIN;
	for (const ExpOrb& orb : game.GetExpOrbs())
	{
		const float distanceSq = (orb.position - game.GetPlayer(1).position).LengthSquared();
		const bool isCrowded = Vec2::Distance(orb.position, goals[0]) < minCatGap;
		if (orb.attractedPlayer < 0 && !isCrowded && distanceSq < nearestOrbDistanceSq)
		{
			nearestOrbDistanceSq = distanceSq;
			goals[1] = orb.position;
		}
	}

	// かけらが落ちていたら、白猫（2P）が近いものから拾いに行く。そろったら合体のボタンを押す
	// （撮影や計測で、合体の演出も通るように）
	float nearestShardDistanceSq = -1.0f;
	for (const FusionShard& shard : game.GetShards())
	{
		const float distanceSq = (shard.position - game.GetPlayer(1).position).LengthSquared();
		if (nearestShardDistanceSq < 0.0f || distanceSq < nearestShardDistanceSq)
		{
			nearestShardDistanceSq = distanceSq;
			goals[1] = shard.position;
		}
	}
	input.isFuseDown = game.CanFuse() && (std::fmod(game.GetElapsedSec(), PRESS_CYCLE_SEC) < PRESS_CYCLE_SEC / 2.0f);

	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		const Vec2 toGoal = goals[i] - game.GetPlayer(i).position;
		if (toGoal.Length() > ARRIVE_DISTANCE)
		{
			input.players[i].move = toGoal;
		}
		// タイミング打ち：リングが猫に着く瞬間にボタンを押す（撮影で、強くなったリングも見えるように）。
		// 使ったあとは敵を倒してためるまで使えない（ためている間は、押しても何も起きない）。
		// ボス戦では押さない（押すとボスの HP の減り方が変わり、ボスの動きの検査に使っている撮影の時刻と絵が、前と変わるため）
		input.players[i].isFiring = !game.IsBossStage() && game.IsTimingWindowOpen(i);

		// 合体している間は、3 方向の弾を撃ち続ける（前と同じ）
		if (game.IsFused())
		{
			input.players[i].isFiring = (nearestDistanceSq >= 0.0f);
		}
	}
	return input;
}
