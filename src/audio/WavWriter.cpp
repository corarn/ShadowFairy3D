#include "audio/WavWriter.h"
#include <algorithm>
#include <cmath>
#include <fstream>

bool WavWriter::Save(const std::string& path, const std::vector<float>& samples, uint32_t sampleRate)
{
	const uint32_t dataBytes = static_cast<uint32_t>(samples.size()) * BYTES_PER_SAMPLE;

	std::vector<uint8_t> file;
	file.reserve(static_cast<size_t>(HEADER_BYTES) + dataBytes);

	// 入れ物の名札：「RIFF」＋この後ろに続くバイト数＋「WAVE」
	AppendText(file, "RIFF");
	AppendLittleEndian32(file, HEADER_BYTES - RIFF_NAME_AND_SIZE_BYTES + dataBytes);
	AppendText(file, "WAVE");

	// 説明書き：数字の並び方
	AppendText(file, "fmt ");
	AppendLittleEndian32(file, FORMAT_CHUNK_BYTES);
	AppendLittleEndian16(file, FORMAT_PCM);
	AppendLittleEndian16(file, CHANNEL_COUNT);
	AppendLittleEndian32(file, sampleRate);
	AppendLittleEndian32(file, sampleRate * CHANNEL_COUNT * BYTES_PER_SAMPLE);	// 1秒ぶんのバイト数
	AppendLittleEndian16(file, CHANNEL_COUNT * BYTES_PER_SAMPLE);					// 1個（全チャンネルぶん）のバイト数
	AppendLittleEndian16(file, BITS_PER_SAMPLE);

	// 本体：波形そのもの
	AppendText(file, "data");
	AppendLittleEndian32(file, dataBytes);
	for (const float sample : samples)
	{
		// 16bit に入りきらない値を書くと、反対の符号へ回り込んで大きな雑音になる。先に -1～1 へ収める
		const float clamped = std::clamp(sample, -1.0f, 1.0f);
		const int16_t value = static_cast<int16_t>(std::lround(clamped * INT16_SCALE));
		AppendLittleEndian16(file, static_cast<uint16_t>(value));
	}

	std::ofstream stream(path, std::ios::binary);
	if (!stream)
	{
		return false;
	}
	stream.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
	return stream.good();
}

void WavWriter::AppendText(std::vector<uint8_t>& bytes, const char* fourLetters)
{
	constexpr int LETTER_COUNT = 4;
	bytes.insert(bytes.end(), fourLetters, fourLetters + LETTER_COUNT);
}

// wav は png と逆で、数字を「下の桁のバイトから先に」書く決まり（リトルエンディアン）
void WavWriter::AppendLittleEndian16(std::vector<uint8_t>& bytes, uint16_t value)
{
	bytes.push_back(static_cast<uint8_t>(value & 0xFF));
	bytes.push_back(static_cast<uint8_t>(value >> 8));
}

void WavWriter::AppendLittleEndian32(std::vector<uint8_t>& bytes, uint32_t value)
{
	bytes.push_back(static_cast<uint8_t>(value & 0xFF));
	bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
	bytes.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
	bytes.push_back(static_cast<uint8_t>(value >> 24));
}
