#pragma once

// 経験値とレベル。玉を拾ってたまった経験値で、レベルが上がる（上がるたびに、強化を 1 つ選ぶ）。
// 「次のレベルまでの量の表」と「たまった量」だけの小さな決まりなので、Game から分けて、表を合わせ直しやすくした。
// 描画・音・入力は知らない。
class Progression
{
public:
	void Reset();

	// 経験値を足す。上がったレベルの数を返す（1 回で 2 つ上がることもある）。もう上がりきっていたら、何もしない
	int AddExp(int amount);

	// 今のレベル（0～MAX_LEVEL）
	int GetLevel() const;

	// 今のレベルで、たまっている経験値と、次のレベルまでに要る量。上がりきっていたら、どちらも 0
	int GetExp() const;
	int GetExpToNext() const;

	bool IsMaxLevel() const;

	// レベルの上限。ここまで上がったらボス戦
	static constexpr int MAX_LEVEL = 8;

private:
	int m_level = 0;
	int m_exp = 0;
};
