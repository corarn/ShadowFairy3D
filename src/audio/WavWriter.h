#pragma once
#include <cstdint>
#include <string>
#include <vector>

// 波形を wav ファイル（16bit・モノラル）に書き出す。
// wav は「先頭に 44 バイトの説明書き（1秒に何個の数字か、1個が何ビットか）、その後ろに数字を並べただけ」の単純な形式なので、自前で書ける。
// 音を鳴らさずに、作った波形をファイルにして数値で確かめるために使う。
class WavWriter
{
public:
	WavWriter() = delete;

	// samples は -1～1。範囲を超えた値は端に張り付けて書く（＝音が割れた形のまま残るので、検査で気づける）
	static bool Save(const std::string& path, const std::vector<float>& samples, uint32_t sampleRate);

private:
	static void AppendText(std::vector<uint8_t>& bytes, const char* fourLetters);
	static void AppendLittleEndian16(std::vector<uint8_t>& bytes, uint16_t value);
	static void AppendLittleEndian32(std::vector<uint8_t>& bytes, uint32_t value);

	static constexpr uint16_t FORMAT_PCM = 1;		// 「圧縮していない、整数の並び」を表す番号
	static constexpr uint16_t CHANNEL_COUNT = 1;	// モノラル
	static constexpr uint16_t BITS_PER_SAMPLE = 16;
	static constexpr uint16_t BYTES_PER_SAMPLE = BITS_PER_SAMPLE / 8;

	// 16bit の整数で表せる一番大きい値。-1～1 の float を、これを掛けて整数に直す
	static constexpr float INT16_SCALE = 32767.0f;

	// 説明書き（fmt という区画）の中身のバイト数
	static constexpr uint32_t FORMAT_CHUNK_BYTES = 16;

	// 波形の前に付く説明書き全体のバイト数
	static constexpr uint32_t HEADER_BYTES = 44;

	// 先頭の「RIFF」の4文字と、長さを書く4バイト。ファイルに書く「長さ」には、この 8 バイトを数えない決まり
	static constexpr uint32_t RIFF_NAME_AND_SIZE_BYTES = 8;
};
