#include "game/Progression.h"

namespace
{
	// 次のレベルまでに要る経験値（Basic・Ranged = 1、Turret = 2、Tank = 3）。
	// 仕様の出発点は 5, 7, 9, 11, 13, 15, 17, 19（合計 96）だったが、ボット（ふつう/ふつう）でボスが 2:23 に出た（狙いは 3:30～4:30）。
	// 最初のレベルアップ（15 秒前後）は合っていたので最初の 5 は残し、後ろほど大きく増やした（敵が増え、スキルがそろうほど、倒す速さが上がるため）。
	// 2 回目の合わせ直し（敵を 2 体まとめて出す・ふたつ目の輪を弱くした・難しさの合わせ直し）の後、ふつう/ふつうでボスが 3:54（狙いは 3:20～4:00）に出るように合わせた（合計 169）
	const int EXP_TABLE[Progression::MAX_LEVEL] = { 6, 11, 16, 21, 28, 35, 43, 51 };
}

void Progression::Reset(int expPercent)
{
	m_level = 0;
	m_exp = 0;
	m_expPercent = expPercent;
}

int Progression::GetRequiredExp(int level) const
{
	// 表の値 × 割合（切り上げ）
	constexpr int PERCENT = 100;
	return (EXP_TABLE[level] * m_expPercent + PERCENT - 1) / PERCENT;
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
	while (!IsMaxLevel() && m_exp >= GetRequiredExp(m_level))
	{
		m_exp -= GetRequiredExp(m_level);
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
	return IsMaxLevel() ? 0 : GetRequiredExp(m_level);
}

bool Progression::IsMaxLevel() const
{
	return m_level >= MAX_LEVEL;
}
