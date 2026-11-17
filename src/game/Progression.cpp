#include "game/Progression.h"

namespace
{
	// 次のレベルまでに要る経験値（Basic・Ranged = 1、Turret = 2、Tank = 3）。
	// 仕様の出発点は 5, 7, 9, 11, 13, 15, 17, 19（合計 96）だったが、ボット（ふつう/ふつう）でボスが 2:23 に出た（狙いは 3:30～4:30）。
	// 最初のレベルアップ（15 秒前後）は合っていたので最初の 5 は残し、後ろほど大きく増やした（敵が増え、スキルがそろうほど、倒す速さが上がるため）
	const int EXP_TABLE[Progression::MAX_LEVEL] = { 5, 9, 14, 19, 25, 31, 38, 46 };
}

void Progression::Reset()
{
	m_level = 0;
	m_exp = 0;
}

int Progression::AddExp(int amount)
{
	if (IsMaxLevel())
	{
		return 0;
	}
	m_exp += amount;

	// あふれた分は、次のレベルへ持ち越す
	int gained = 0;
	while (!IsMaxLevel() && m_exp >= EXP_TABLE[m_level])
	{
		m_exp -= EXP_TABLE[m_level];
		m_level++;
		gained++;
	}
	if (IsMaxLevel())
	{
		m_exp = 0;
	}
	return gained;
}

int Progression::GetLevel() const
{
	return m_level;
}

int Progression::GetExp() const
{
	return m_exp;
}

int Progression::GetExpToNext() const
{
	return IsMaxLevel() ? 0 : EXP_TABLE[m_level];
}

bool Progression::IsMaxLevel() const
{
	return m_level >= MAX_LEVEL;
}
