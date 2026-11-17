#pragma once
#include <filesystem>
#include <string>
#include "model/ModelFormat.h"

// FBX などのモデルファイルを assimp で読み、この作品の形式（ModelData）にする。
// assimp を使うのは、このクラス（コンバーター）だけ。ゲームは assimp を知らない。
//
// 座標の変換（Blender → FBX → assimp → ゲーム）
//   Blender      右手系・Z が上・単位 m
//   FBX          右手系・Y が上（Blender の書き出しで軸を変えて、形に焼き込んである。make_models.py の export_fbx）
//                 = Blender の (x, y, z) が (x, z, -y) になっている
//   assimp       aiProcess_MakeLeftHanded で Z を反転 → (x, z, y)。左手系・Y が上・+Z が前 = ゲームの座標
//                aiProcess_FlipWindingOrder で三角形の向きを逆にする（鏡に映すと裏表が逆になるため。時計回りが表）
//   単位         FBX の単位（UnitScaleFactor）は assimp が読むときに m に直す（AI_CONFIG_FBX_CONVERT_TO_M）。
//                この作品の FBX は m 単位で、形の数字もそのまま m。さらに倍率を掛けたいときは scale
//   部品の位置   aiProcess_PreTransformVertices で、ノードの行列を頂点に焼き込む（ゲームは部品ごとの行列を持たない）
class AssimpImporter
{
public:
	AssimpImporter() = delete;

	// path のモデルを読んで model に入れる。失敗したら false を返し、理由を error に入れる。
	// scale は形全体に掛ける倍率（ふつうは 1）
	static bool Import(const std::filesystem::path& path, float scale, ModelData& model, std::string& error);
};
