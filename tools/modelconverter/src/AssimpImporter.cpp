#include "AssimpImporter.h"
#include <cmath>
#include <iostream>
#include <assimp/Importer.hpp>
#include <assimp/config.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

bool AssimpImporter::Import(const std::filesystem::path& path, float scale, ModelData& model, std::string& error)
{
	// assimp は Windows で UTF-8 のパスを受け取る（日本語のフォルダ名でも開けるように）
	const auto pathUtf8 = path.u8string();
	const std::string pathText(reinterpret_cast<const char*>(pathUtf8.data()), pathUtf8.size());

	Assimp::Importer importer;

	// FBX の単位（UnitScaleFactor。1 = cm、100 = m）を見て、m に直して読む。
	// この作品の FBX は m 単位（make_models.py の write_fbx が FBX_SCALE_UNITS で書く）なので、そのまま。
	// Maya の既定（cm）で保存した FBX を入れても、大きさが 100 倍にならない
	importer.SetPropertyBool(AI_CONFIG_FBX_CONVERT_TO_M, true);

	// 点と線だけのメッシュは捨てる（三角形だけを描く）
	importer.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE, aiPrimitiveType_POINT | aiPrimitiveType_LINE);
	importer.SetPropertyFloat(AI_CONFIG_GLOBAL_SCALE_FACTOR_KEY, scale);

	// 使う後処理は、形を変えないものだけ。
	// 三角形を減らす・縮んだ三角形を消す・法線を作り直す、などはしない（Blender で作った形と法線をそのまま運ぶ）
	unsigned int flags = aiProcess_Triangulate         // 四角形などを三角形に分ける（書き出し側で三角形にしてあるので、念のため）
		| aiProcess_JoinIdenticalVertices              // 中身の同じ頂点を 1 つにまとめる（FBX は角ごとに頂点を持つため）
		| aiProcess_PreTransformVertices               // ノードの行列を頂点に焼き込む（ゲームは部品の行列を持たない）
		| aiProcess_MakeLeftHanded                     // 右手系 → 左手系（Z を反転）
		| aiProcess_FlipWindingOrder                   // 鏡に映したので、三角形の向きも逆にする（時計回りが表）
		| aiProcess_SortByPType                        // 点・線を三角形と分ける（上の設定で捨てる）
		| aiProcess_ValidateDataStructure;             // 壊れたファイルを見つける
	if (scale != 1.0f)
	{
		flags |= aiProcess_GlobalScale;
	}

	const aiScene* scene = importer.ReadFile(pathText, flags);
	if (scene == nullptr || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) != 0 || scene->mRootNode == nullptr)
	{
		error = std::string("assimp: ") + importer.GetErrorString();
		return false;
	}
	if (scene->mNumMeshes == 0)
	{
		error = "the file has no meshes";
		return false;
	}

	model = ModelData();
	for (unsigned int meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex)
	{
		const aiMesh* mesh = scene->mMeshes[meshIndex];
		const std::string meshName(mesh->mName.C_Str(), mesh->mName.length);
		if ((mesh->mPrimitiveTypes & aiPrimitiveType_TRIANGLE) == 0 || mesh->mNumVertices == 0)
		{
			continue;
		}

		// 法線が無いと、ゲームの陰影が付けられない。assimp に作らせると Blender の法線と変わるので、止める
		if (!mesh->HasNormals())
		{
			error = "mesh '" + meshName + "' has no normals (export the FBX with normals)";
			return false;
		}
		const bool hasColors = mesh->HasVertexColors(0);
		const bool hasUvs = mesh->HasTextureCoords(0);
		if (!hasColors)
		{
			std::cout << "warning: mesh '" << meshName << "' has no vertex colors; using white" << std::endl;
		}

		ModelSubset subset;
		subset.name = meshName;
		subset.vertexOffset = static_cast<uint32_t>(model.vertices.size());
		subset.vertexCount = mesh->mNumVertices;
		subset.indexOffset = static_cast<uint32_t>(model.indices.size());

		for (unsigned int v = 0; v < mesh->mNumVertices; ++v)
		{
			ModelVertex vertex;
			const aiVector3D& position = mesh->mVertices[v];
			// 長さがほぼ 1 の法線は、そのまま運ぶ（正規化し直すと最後の 1 ビットが変わり、絵がわずかに変わるため）。
			// 大きくずれているものだけ、長さを 1 に直す
			constexpr float NORMAL_RENORMALIZE_TOLERANCE = 1e-4f;
			aiVector3D normal = mesh->mNormals[v];
			if (std::fabs(normal.SquareLength() - 1.0f) > NORMAL_RENORMALIZE_TOLERANCE)
			{
				normal.Normalize();
			}
			vertex.position[0] = position.x;
			vertex.position[1] = position.y;
			vertex.position[2] = position.z;
			vertex.normal[0] = normal.x;
			vertex.normal[1] = normal.y;
			vertex.normal[2] = normal.z;
			if (hasUvs)
			{
				vertex.uv[0] = mesh->mTextureCoords[0][v].x;
				vertex.uv[1] = mesh->mTextureCoords[0][v].y;
			}
			if (hasColors)
			{
				const aiColor4D& color = mesh->mColors[0][v];
				vertex.color[0] = color.r;
				vertex.color[1] = color.g;
				vertex.color[2] = color.b;
				vertex.color[3] = color.a;
			}
			model.vertices.push_back(vertex);
		}

		for (unsigned int f = 0; f < mesh->mNumFaces; ++f)
		{
			const aiFace& face = mesh->mFaces[f];
			if (face.mNumIndices != ModelFormat::INDICES_PER_TRIANGLE)
			{
				continue;
			}
			for (unsigned int corner = 0; corner < face.mNumIndices; ++corner)
			{
				// モデル全体の頂点の番号にする（DrawIndexed の baseVertex を 0 で描けるように）
				model.indices.push_back(subset.vertexOffset + face.mIndices[corner]);
			}
		}
		subset.indexCount = static_cast<uint32_t>(model.indices.size()) - subset.indexOffset;
		model.subsets.push_back(subset);
	}
	return true;
}
