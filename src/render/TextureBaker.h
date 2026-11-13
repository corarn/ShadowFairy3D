#pragma once
#include <string>
#include <d3d11.h>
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

private:
	RenderTexture m_floorA;
	RenderTexture m_floorB;
	RenderTexture m_wallA;
	RenderTexture m_wallB;

	void BakePair(ID3D11DeviceContext* context, ShaderLibrary* shaders, const std::string& entryPoint, RenderTexture& textureA, RenderTexture& textureB);

	// Bake.hlsl の BAKE_TEXEL と合わせること
	static constexpr uint32_t TEXTURE_SIZE = 1024;
};
