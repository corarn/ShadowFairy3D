#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include "model/ModelFormat.h"

// ============================================================================
// .gmdl をファイルに書く・ファイルから読む。assimp にも DirectX にも依存しない。
//
// ファイルの並び（数値はすべてリトルエンディアン。x64 の Windows だけを考えている）
//
//   ヘッダー（16 バイト）
//     char[8]  目印 "SF3DGMDL"（ModelFormat::MAGIC）
//     uint32   形式の版（ModelFormat::VERSION）
//     uint32   かたまり（チャンク）の数
//
//   かたまり × 数（それぞれ 16 バイトの頭 + 中身）
//     char[4]  かたまりの名前
//     uint32   0（予約。後で使えるように空けておく）
//     uint64   中身のバイト数（この頭の 16 バイトは含まない）
//     中身
//
//   かたまりの種類（3 つとも、ちょうど 1 つずつ必要）
//     "VERT"  uint32 頂点の数, uint32 1 頂点のバイト数（48）, 頂点 × 数（ModelVertex と同じ並び）
//     "INDX"  uint32 インデックスの数, uint32 1 つのバイト数（4）, uint32 × 数（三角形のリスト。モデル全体の頂点の番号）
//     "SUBS"  uint32 部品の数, 部品 × 数（uint32 頂点の始まり・頂点の数・インデックスの始まり・インデックスの数,
//             uint32 名前のバイト数, 名前（UTF-8・終わりの 0 なし））
//
//   知らない名前のかたまりは読み飛ばす。だから、後でかたまりを足しても（ボーン・アニメーション・材質など）、
//   古いゲームでもそのまま読める。今あるかたまりの中身を変えるときは、版の番号を上げる。
//
// 壊れたファイル・途中で切れたファイルは、読み進めずに false を返す（理由を error に入れる）。
// 読んだ後の中身の検査（ModelFormat::Validate）は、呼ぶ側でする。
// ============================================================================
class ModelBinary
{
public:
	ModelBinary() = delete;

	// model をファイルに書く。失敗したら false を返し、理由を error に入れる
	static bool WriteToFile(const ModelData& model, const std::filesystem::path& path, std::string& error);

	// ファイルを読んで model に入れる。失敗したら false を返し、理由を error に入れる（model は途中までかもしれない）
	static bool ReadFromFile(const std::filesystem::path& path, ModelData& model, std::string& error);

	// 頂点の書き込み先を、呼ぶ側が用意する読み方。vertexDestination(頂点の数) は、48 バイト × 頂点の数の置き場所を返す。
	// ゲームは MeshVertex の配列を渡して、ファイルから GPU に渡す配列へ直接読む（間で写し直さないため）
	using VertexDestination = std::function<void*(uint32_t vertexCount)>;
	static bool ReadFromFile(const std::filesystem::path& path, const VertexDestination& vertexDestination,
		std::vector<uint32_t>& indices, std::vector<ModelSubset>& subsets, std::string& error);

	// 拡張子（.gmdl）
	static constexpr const char* FILE_EXTENSION = ".gmdl";

private:
	static constexpr uint32_t HEADER_BYTE_COUNT = 16;
	static constexpr uint32_t CHUNK_HEADER_BYTE_COUNT = 16;
	static constexpr uint32_t CHUNK_ID_LENGTH = 4;

	// かたまりの名前
	static constexpr char CHUNK_VERTICES[CHUNK_ID_LENGTH] = { 'V', 'E', 'R', 'T' };
	static constexpr char CHUNK_INDICES[CHUNK_ID_LENGTH] = { 'I', 'N', 'D', 'X' };
	static constexpr char CHUNK_SUBSETS[CHUNK_ID_LENGTH] = { 'S', 'U', 'B', 'S' };

	// 頂点・インデックスのかたまりの、中身の最初にある「数」と「1 つのバイト数」の大きさ
	static constexpr uint64_t ARRAY_PREFIX_BYTE_COUNT = 8;

	// 部品 1 つの、名前より前の大きさ（uint32 × 5）
	static constexpr uint64_t SUBSET_FIXED_BYTE_COUNT = 20;

	// バイト列の後ろに、数値・バイト列を足す（書くときに使う）
	static void AppendUint32(std::vector<uint8_t>& bytes, uint32_t value);
	static void AppendUint64(std::vector<uint8_t>& bytes, uint64_t value);
	static void AppendBytes(std::vector<uint8_t>& bytes, const void* data, size_t byteCount);

	// かたまり 1 つ（頭 + 中身）をバイト列の後ろに足す
	static void AppendChunk(std::vector<uint8_t>& bytes, const char (&id)[CHUNK_ID_LENGTH], const std::vector<uint8_t>& payload);

	// 部品のかたまりの中身（メモリに読んだもの）を解く
	static bool ParseSubsets(const std::vector<uint8_t>& payload, std::vector<ModelSubset>& subsets, std::string& error);

	// エラーの文に入れる、パスの文字列（日本語のフォルダ名でも崩れないように UTF-8 にする）
	static std::string ToUtf8(const std::filesystem::path& path);
};
