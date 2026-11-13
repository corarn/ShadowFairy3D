#include "core/PngWriter.h"
#include <algorithm>
#include <fstream>

bool PngWriter::Save(const std::string& path, uint32_t width, uint32_t height, const std::vector<uint8_t>& pixels)
{
	constexpr uint32_t BYTES_PER_PIXEL = 4;
	if (pixels.size() < static_cast<size_t>(width) * height * BYTES_PER_PIXEL)
	{
		return false;
	}

	// 各行の先頭に「フィルタの種類」を1バイト付ける決まり。0 は「何もしない」
	const size_t rowBytes = static_cast<size_t>(width) * BYTES_PER_PIXEL;
	std::vector<uint8_t> raw;
	raw.reserve((rowBytes + 1) * height);
	for (uint32_t y = 0; y < height; y++)
	{
		raw.push_back(0);
		raw.insert(raw.end(), pixels.begin() + y * rowBytes, pixels.begin() + (y + 1) * rowBytes);
	}

	// zlib の入れ物：先頭2バイト → 無圧縮ブロックの並び → 最後に Adler32
	std::vector<uint8_t> zlib;
	zlib.push_back(0x78);
	zlib.push_back(0x01);
	size_t offset = 0;
	while (offset < raw.size())
	{
		const size_t blockBytes = std::min(MAX_STORED_BLOCK_BYTES, raw.size() - offset);
		const bool isLastBlock = (offset + blockBytes == raw.size());
		const uint16_t length = static_cast<uint16_t>(blockBytes);
		const uint16_t lengthInverted = static_cast<uint16_t>(~length);

		zlib.push_back(isLastBlock ? 1 : 0);
		zlib.push_back(static_cast<uint8_t>(length & 0xFF));
		zlib.push_back(static_cast<uint8_t>(length >> 8));
		zlib.push_back(static_cast<uint8_t>(lengthInverted & 0xFF));
		zlib.push_back(static_cast<uint8_t>(lengthInverted >> 8));
		zlib.insert(zlib.end(), raw.begin() + offset, raw.begin() + offset + blockBytes);
		offset += blockBytes;
	}
	AppendBigEndian32(zlib, ComputeAdler32(raw));

	std::vector<uint8_t> header;
	AppendBigEndian32(header, width);
	AppendBigEndian32(header, height);
	header.push_back(8);	// 1色あたり 8bit
	header.push_back(6);	// RGBA
	header.push_back(0);
	header.push_back(0);
	header.push_back(0);

	std::vector<uint8_t> file = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	AppendChunk(file, "IHDR", header);
	AppendChunk(file, "IDAT", zlib);
	AppendChunk(file, "IEND", {});

	std::ofstream stream(path, std::ios::binary);
	if (!stream)
	{
		return false;
	}
	stream.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
	return stream.good();
}

void PngWriter::AppendChunk(std::vector<uint8_t>& file, const char* type, const std::vector<uint8_t>& data)
{
	AppendBigEndian32(file, static_cast<uint32_t>(data.size()));

	// CRC は「種類の4文字 ＋ 中身」に対して計算する
	const size_t typeOffset = file.size();
	file.insert(file.end(), type, type + 4);
	file.insert(file.end(), data.begin(), data.end());
	const uint32_t crc = ComputeCrc32(file.data() + typeOffset, file.size() - typeOffset, 0xFFFFFFFFu) ^ 0xFFFFFFFFu;
	AppendBigEndian32(file, crc);
}

void PngWriter::AppendBigEndian32(std::vector<uint8_t>& bytes, uint32_t value)
{
	bytes.push_back(static_cast<uint8_t>(value >> 24));
	bytes.push_back(static_cast<uint8_t>(value >> 16));
	bytes.push_back(static_cast<uint8_t>(value >> 8));
	bytes.push_back(static_cast<uint8_t>(value));
}

uint32_t PngWriter::ComputeCrc32(const uint8_t* data, size_t size, uint32_t crc)
{
	constexpr uint32_t POLYNOMIAL = 0xEDB88320u;
	for (size_t i = 0; i < size; i++)
	{
		crc ^= data[i];
		for (int bit = 0; bit < 8; bit++)
		{
			crc = (crc & 1) ? (crc >> 1) ^ POLYNOMIAL : (crc >> 1);
		}
	}
	return crc;
}

uint32_t PngWriter::ComputeAdler32(const std::vector<uint8_t>& data)
{
	constexpr uint32_t MODULO = 65521;
	uint32_t a = 1;
	uint32_t b = 0;
	for (const uint8_t byte : data)
	{
		a = (a + byte) % MODULO;
		b = (b + a) % MODULO;
	}
	return (b << 16) | a;
}
