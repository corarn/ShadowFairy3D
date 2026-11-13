#pragma once
#include <cstdint>
#include <string>
#include <vector>

// RGBA 8bit の画像を png ファイルに書き出す。
// 外部ライブラリを使わない決まりなので、圧縮は「無圧縮のまま詰める」形式（png の仕様で認められている）にしている。
// ファイルは大きくなるが、どのビューアでも普通に開ける。
class PngWriter
{
public:
	PngWriter() = delete;

	// pixels は左上から右へ、1ピクセル4バイト（R, G, B, A）で width × height 個
	static bool Save(const std::string& path, uint32_t width, uint32_t height, const std::vector<uint8_t>& pixels);

private:
	static void AppendChunk(std::vector<uint8_t>& file, const char* type, const std::vector<uint8_t>& data);
	static void AppendBigEndian32(std::vector<uint8_t>& bytes, uint32_t value);
	static uint32_t ComputeCrc32(const uint8_t* data, size_t size, uint32_t crc);
	static uint32_t ComputeAdler32(const std::vector<uint8_t>& data);

	// 無圧縮ブロック1つに入れられる最大のバイト数（長さを 16bit で書く決まりのため）
	static constexpr size_t MAX_STORED_BLOCK_BYTES = 65535;
};
