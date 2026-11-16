#pragma once
#include <cstdint>
#include <d3d11.h>

// 光の計算が済んだ後にかける処理（映り込み・霧・ぼけ）が、読める画像の一覧。
// SceneRenderer が毎フレーム詰めて、各パスの Render に渡す。
// どのパスでも、FrameConstants（b0。カメラ・月の向き・点光源など。Common.hlsli）と、サンプラー（s0～s3）は、もう付いている。
struct PostPassInputs
{
	// 今の絵（HDR。明るさに上限のない色）。パスはこれを読んで、結果を別の画像（Render に渡される target）に描く
	ID3D11ShaderResourceView* color = nullptr;

	// 奥行き（0 = 手前、1 = いちばん奥。何も描かれていない空は 1）。Common.hlsli の ReconstructWorldPosition で、3D 空間の位置に直せる
	ID3D11ShaderResourceView* depth = nullptr;

	// rgb = 面の向き（3D 空間。長さ 1）、a = ざらつき（0 = 鏡、1 = ざらざら）
	ID3D11ShaderResourceView* normalRoughness = nullptr;

	// rgb = 表面の色、a = 金属っぽさ
	ID3D11ShaderResourceView* albedoMetallic = nullptr;

	// 月（太陽）から見た奥行き。g_shadowViewProj（Common.hlsli）で影の中かどうかを調べられる
	ID3D11ShaderResourceView* shadowMap = nullptr;

	// 空の画像（立方体。縮小版はぼけた空）
	ID3D11ShaderResourceView* skyCube = nullptr;

	// rgb = 自分で光る色、a = 模型に焼き込んだくぼみの暗さ（G バッファ。光の計算の occlusion の片方）
	ID3D11ShaderResourceView* emissiveOcclusion = nullptr;

	// 画面から求めたくぼみの暗さ（SSAO。画面の半分の大きさ・R8。光の計算の occlusion のもう片方）
	ID3D11ShaderResourceView* ambientOcclusion = nullptr;

	// 動くキャラクター（猫・敵・ボス・リング）が写っているピクセルが 1、それ以外が 0（R8。時間方向のアンチエイリアスだけが使う）
	ID3D11ShaderResourceView* dynamicMask = nullptr;

	// 画面の大きさ（ピクセル）
	uint32_t width = 0;
	uint32_t height = 0;
};
