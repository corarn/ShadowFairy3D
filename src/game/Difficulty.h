#pragma once

// 難しさ。敵の HP は変えずに、「敵の数と混ざり方」「予告を見てから動ける時間」「受けられるダメージ」で変える
enum class Difficulty
{
	Easy,
	Normal,
	Hard,

	Count,	// 種類の数。配列の大きさを決めるための印
};
