#pragma once
#include <string>
#include <vector>

// 音を鳴らさずに確かめるための道具。
// 全部の効果音と BGM を wav ファイルに書き出して、それぞれの長さ・ピーク・RMS をログに出す。
//   ピーク … 波形の一番大きい所（1 を超えると音が割れる）
//   RMS   … 全体をならした大きさ。耳で感じる音量に近い
// 書き出した wav は tools/check_audio.py で検査する。
class AudioDump
{
public:
	AudioDump() = delete;

	// folder が無ければ作る。1つでも書き出しに失敗したら false
	static bool WriteAll(const std::string& folder);

private:
	static bool WriteOne(const std::string& folder, const std::string& name, const std::vector<float>& samples);

	static constexpr float MS_PER_SEC = 1000.0f;
};
