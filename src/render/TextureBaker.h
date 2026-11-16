#pragma once
#include <string>
#include <d3d11.h>
#include <wrl/client.h>
#include "render/RenderTexture.h"
#include "render/ShaderLibrary.h"

// 床と壁の模様を、起動時に HLSL で計算してテクスチャへ焼き込む（画像ファイルを1枚も読まない）。
// 模様ごとに2枚作る：A = 色＋高さ、B = 凹凸の向き＋ざらつき＋くぼみの暗さ。
class TextureBaker
{
public:
	bool Bake(ID3D11Device* device, ID3D11DeviceContext* context, ShaderLibrary* shaders);

	const RenderTexture& GetFloorA() const;
	const RenderTexture& GetFloorB() const;
	const RenderTexture& GetWallA() const;
	const RenderTexture& GetWallB() const;

	// 3D のノイズ（なめらかにつながる、でたらめなむら）を、起動時に 3D テクスチャへ焼く。
	// rgba に、細かさの違う 4 段のノイズ（r がいちばん粗く、a がいちばん細かい）が入っている。上下左右前後がつながるので、繰り返して使える。
	// 霧・岩・石・松などの模様が、毎ピクセル何十回も計算していたノイズを、1 回の読み出しで済ませるために使う（Common.hlsli の SampleNoiseVolume）
	static bool BakeNoiseVolume(ID3D11Device* device, ID3D11DeviceContext* context, ShaderLibrary* shaders,
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& noiseVolume);

	// 3D のノイズの 1 辺のテクセル数。Bake.hlsl の PSBakeNoiseVolume は、この数を定数で受け取る
	static constexpr uint32_t NOISE_VOLUME_SIZE = 64;

private:
	RenderTexture m_floorA;
	RenderTexture m_floorB;
	RenderTexture m_wallA;
	RenderTexture m_wallB;

	void BakePair(ID3D11DeviceContext* context, ShaderLibrary* shaders, const std::string& entryPoint, RenderTexture& textureA, RenderTexture& textureB);

	// Bake.hlsl の BAKE_TEXEL と合わせること
	static constexpr uint32_t TEXTURE_SIZE = 1024;
};
