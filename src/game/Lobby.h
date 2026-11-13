#pragma once
#include "game/Game.h"
#include "game/Vec2.h"

// 戦いの前の控室の進行役。
// 敵のいない部屋で、2体を自由に動かせる。奥のポータルの前に2体とも入って少し待つと、戦いへ出発する。
// 「ここで操作に慣れてから、自分のタイミングで戦いを始める」ための場所。
// 決まりだけを持ち、部屋の見た目や文は知らない（見た目は LobbyScene、文は GameHud が出す）。
class Lobby
{
public:
	// game を、敵の出ない状態にして、2体を部屋の入口に立たせる
	void Start(Game& game);

	// game を1回進めた後に呼ぶ。2体がポータルの前にいるかを調べて、出発までの進み具合を進める
	void Update(const Game& game, float deltaSec);

	// 出発までの進み具合（0～1）。2体ともポータルの前にいる間だけ増え、離れると減る
	float GetPortalProgress() const;

	// ポータルの前にいる猫の数（0～2）
	int GetPlayersInPortal() const;

	// 進み具合がいっぱいになって、戦いへ出発するとき true
	bool IsDeparting() const;

	// 猫が動ける範囲の半分の大きさ（m）。まわりに家具を並べるので、戦いの舞台より狭い
	static constexpr float HALF_WIDTH = 8.5f;
	static constexpr float HALF_DEPTH = 5.5f;

	// ポータルの前の、2体が入る円（中心と半径）。x は左右、z は前後
	static constexpr float PORTAL_X = 0.0f;
	static constexpr float PORTAL_Z = 3.7f;
	static constexpr float PORTAL_RADIUS = 1.7f;

private:
	float m_portalProgress = 0.0f;
	int m_playersInPortal = 0;

	// 入口（手前）に立たせる場所
	static constexpr float START_OFFSET_X = 1.6f;
	static constexpr float START_Z = -3.6f;

	// 2体がそろってから出発するまでの秒数。通りかかっただけで出発しないよう、少し待たせる
	static constexpr float CHARGE_SEC = 1.6f;

	// 離れたときに、進み具合が減っていく速さ（増える速さの何倍か）
	static constexpr float DISCHARGE_RATE = 2.0f;
};
