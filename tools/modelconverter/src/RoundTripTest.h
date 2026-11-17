#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include "model/ModelFormat.h"

// .gmdl の読み書きの試験（assimp は使わない）。ModelConverter --test で動かす。
//   1. 手で組んだモデルを書いて読み、全部の値が同じになるか
//   2. 壊れたファイル（目印が違う・版が違う・途中で切れた）を、読み進めずに断るか
//   3. 知らないかたまりを読み飛ばせるか（後でかたまりを足しても、古い読み手で読めるか）
//   4. 検査（Validate）が、範囲の外を指すインデックスや NaN を見つけるか
class RoundTripTest
{
public:
	RoundTripTest() = delete;

	// 全部の試験を動かす。全部通れば true
	static bool Run();

private:
	// 三角形 2 つと、部品 2 つの、小さなモデルを作る
	static ModelData MakeSampleModel();

	// 2 つのモデルが、ビットまで同じか
	static bool IsSame(const ModelData& a, const ModelData& b);

	static std::vector<uint8_t> ReadBytes(const std::filesystem::path& path);
	static void WriteBytes(const std::filesystem::path& path, const std::vector<uint8_t>& bytes);

	// 結果を 1 行出して、失敗を数える
	static void Check(bool condition, const std::string& label, int& failureCount);
};
