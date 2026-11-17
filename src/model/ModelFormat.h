#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// ============================================================================
// この作品の自前のモデル形式 .gmdl の「入れ物」（メモリの上での形）。
//
// モデルの流れ:
//   オフライン（ゲームの外・モデルを変えたときに 1 回）
//     Blender のスクリプト → FBX（assets/models_src）→ tools/modelconverter（中で assimp）→ .gmdl（assets/models）
//   ランタイム（ゲームを動かすたび）
//     .gmdl を読む → 頂点とインデックスがもう GPU に渡す並びになっている → そのままバッファにして描く
//
// 決まり:
//   - このファイルと ModelBinary は、assimp にも DirectX にも依存しない（標準ライブラリだけ）。
//     コンバーター（assimp あり）とゲーム（assimp なし）の両方が、同じソースを使う。
//   - 座標はゲームのもの（左手系・Y が上・+Z が前・単位 m）。時計回りの三角形が表。
//     Blender（右手系・Z が上）からの変換は、FBX の書き出しとコンバーターで済ませてある。
//   - 頂点・インデックスはモデル全体で 1 本に並べ、サブセット（部品）は範囲で切り出す。
//     インデックスは「モデル全体の頂点の番号」なので、DrawIndexed(indexCount, indexOffset, 0) で描ける。
//   - 授業（GM31）の .gmdl と拡張子は同じだが、中身は別物（マジックも違う）。互換は取らない。
//
// ファイルの並び（数値はすべてリトルエンディアン）は ModelBinary.h の先頭に書いてある。
// ============================================================================

// 頂点 1 つ。ゲームの MeshVertex（src/render/Mesh.h）と同じ並び・同じ 48 バイト。
// 読んだら作り変えずに、そのまま頂点バッファにできる（ModelLoader.cpp の static_assert で並びを確かめている）
struct ModelVertex
{
	float position[3] = { 0.0f, 0.0f, 0.0f };
	float normal[3] = { 0.0f, 0.0f, 0.0f };
	float uv[2] = { 0.0f, 0.0f };

	// rgb は面の色（線形の値）。a は部位ごとのマスク（ネズミの毛の量など。使わないモデルは 1）
	float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
};

// 部品 1 つ（= 元の FBX のメッシュ 1 つ）。頂点とインデックスの、どこからどこまでかを持つ
struct ModelSubset
{
	std::string name;
	uint32_t vertexOffset = 0;
	uint32_t vertexCount = 0;
	uint32_t indexOffset = 0;

	// 必ず 3 の倍数（三角形のリスト）
	uint32_t indexCount = 0;
};

// モデル 1 つぶんの中身
struct ModelData
{
	std::vector<ModelVertex> vertices;
	std::vector<uint32_t> indices;
	std::vector<ModelSubset> subsets;
};

// 包む箱（形の中の座標の最小と最大）。--info と比べる道具で使う
struct ModelBounds
{
	float min[3] = { 0.0f, 0.0f, 0.0f };
	float max[3] = { 0.0f, 0.0f, 0.0f };
};

// 形式の決まりと、中身の検査
class ModelFormat
{
public:
	ModelFormat() = delete;

	// ファイルの先頭 8 バイトの目印。授業の形式（"GM31MDL"）とは別にして、取り違えて読まないようにする
	static constexpr char MAGIC[8] = { 'S', 'F', '3', 'D', 'G', 'M', 'D', 'L' };

	// 形式の版。中身の並びを変えたら上げる（かたまりを足すだけなら上げなくてよい）
	static constexpr uint32_t VERSION = 1;

	static constexpr uint32_t VERTEX_STRIDE = 48;
	static constexpr uint32_t INDEX_STRIDE = 4;
	static constexpr uint32_t INDICES_PER_TRIANGLE = 3;

	// これより大きい数は、壊れたファイルとみなす（巨大なメモリを取ろうとして落ちるのを防ぐ）
	static constexpr uint32_t MAX_VERTEX_COUNT = 1000000;
	static constexpr uint32_t MAX_INDEX_COUNT = 3000000;
	static constexpr uint32_t MAX_SUBSET_COUNT = 1024;
	static constexpr uint32_t MAX_NAME_LENGTH = 256;

	// 中身が正しいかを調べる。おかしな所があれば problems に説明を足して false を返す。
	// コンバーターの出口（書く前）と、ゲームの入口（読んだ後）の両方で呼ぶ
	static bool Validate(const ModelData& model, std::vector<std::string>& problems);

	// Validate の頂点の部分。vertices は ModelVertex と同じ並びの頂点の配列（ゲームは MeshVertex の配列をそのまま渡す）
	static bool ValidateVertices(const void* vertices, size_t vertexCount, std::vector<std::string>& problems);

	// Validate のインデックスと部品の部分。部品は頂点とインデックスを前から順にすき間なく分け合い、
	// 部品のインデックスは自分の頂点だけを指すこと
	static bool ValidateTopology(size_t vertexCount, const std::vector<uint32_t>& indices, const std::vector<ModelSubset>& subsets,
		std::vector<std::string>& problems);

	// 全部の頂点を包む箱を求める（頂点が無ければ 0 の箱）
	static ModelBounds ComputeBounds(const ModelData& model);

	// 人が読める要約（--info で出す）
	static std::string Describe(const ModelData& model);

private:
	// 有限の数か（NaN・無限大が入っていると、絵が黒く抜けたり、包む球が壊れたりする）
	static bool IsFinite(float value);

	// 法線の長さが 1 からこれ以上ずれていたら、おかしいとみなす
	static constexpr float NORMAL_LENGTH_TOLERANCE = 0.01f;
};
