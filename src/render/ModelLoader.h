#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <d3d11.h>
#include "render/Mesh.h"

// モデルのファイルを読んで、描ける形（Mesh）にする。拡張子で形式を見分ける。
//
// .gmdl（今の形式）
//   FBX（assets/models_src）を、オフラインの道具 tools/modelconverter（中で assimp）が変換したもの。
//   中身の並びは src/model/ModelBinary.h の先頭。頂点は MeshVertex と同じ並びなので、作り変えずにそのままバッファにする。
//   読んだ後に ModelFormat::Validate で検査する（コンバーターの出口でも同じ検査をしている）。
//   部品（サブセット）が複数あっても、今は全部をまとめて 1 回で描く（インデックスはモデル全体の頂点の番号なので、そのまま描ける）。
//   ゲームは assimp を使わない。
//
// .sfm（前の形式。控室 lobby_*.sfm だけが、持ち主の作り直しが済むまでこのまま）
//   tools/blender/make_models.py の export_sfm が書き出す、このゲーム専用の単純な形式。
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
	// .sfm を読んで、中身が正しいかを確かめる。GPU は使わない
	static bool ReadFile(const std::wstring& path, std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices);

	// .gmdl を読んで、中身が正しいかを確かめる。GPU は使わない
	static bool ReadGmdlFile(const std::wstring& path, std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices);

	// 拡張子が .gmdl か（大文字・小文字は区別しない）
	static bool IsGmdlPath(const std::wstring& path);

	// ログ用に、パスの最後のファイル名だけを英数字で取り出す（フォルダ名に日本語があってもログが崩れないように）
	static std::string GetFileNameForLog(const std::wstring& path);

	static constexpr char MAGIC[4] = { 'S', 'F', 'M', '1' };
	static constexpr uint64_t HEADER_BYTE_COUNT = 12;
	static constexpr uint32_t INDICES_PER_TRIANGLE = 3;

	// これより大きい数が書いてあったら、壊れたファイルとみなす（巨大なメモリを確保しようとして落ちるのを防ぐ）
	static constexpr uint32_t MAX_VERTEX_COUNT = 1000000;
	static constexpr uint32_t MAX_INDEX_COUNT = 3000000;
};
