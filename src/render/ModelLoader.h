#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <d3d11.h>
#include "render/Mesh.h"

// Blender で作ったモデルのファイル（.sfm）を読んで、描ける形（Mesh）にする。
// .sfm は、このゲーム専用の単純な形式。tools/blender/make_models.py が書き出す。
//
// ファイルの中身（数値はすべてリトルエンディアン）
//   4 バイト      目印の文字 "SFM1"
//   uint32        頂点の数
//   uint32        インデックスの数（3つで三角形1枚）
//   頂点 × 数     MeshVertex と同じ並び（位置 3・法線 3・UV 2・色 4 の float。1つ 48 バイト）
//   uint32 × 数   インデックス
//
// ファイルが無い・壊れているときは、落ちずに false を返して理由をログに出す。
class ModelLoader
{
public:
	ModelLoader() = delete;

	// path のファイルを読んで mesh を作る。失敗したら mesh には触らない
	static bool Load(ID3D11Device* device, const std::wstring& path, Mesh& mesh);

private:
	// ファイルを読んで、中身が正しいかを確かめる。GPU は使わない
	static bool ReadFile(const std::wstring& path, std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices);

	// ログ用に、パスの最後のファイル名だけを英数字で取り出す（フォルダ名に日本語があってもログが崩れないように）
	static std::string GetFileNameForLog(const std::wstring& path);

	static constexpr char MAGIC[4] = { 'S', 'F', 'M', '1' };
	static constexpr uint64_t HEADER_BYTE_COUNT = 12;
	static constexpr uint32_t INDICES_PER_TRIANGLE = 3;

	// これより大きい数が書いてあったら、壊れたファイルとみなす（巨大なメモリを確保しようとして落ちるのを防ぐ）
	static constexpr uint32_t MAX_VERTEX_COUNT = 1000000;
	static constexpr uint32_t MAX_INDEX_COUNT = 3000000;
};
