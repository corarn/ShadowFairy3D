#pragma once
#include <string>
#include <d3d11.h>
#include "render/RenderTexture.h"

// GPU の上にある絵を CPU 側へ読み戻して、png に保存する（撮影モード用）。
class ScreenCapture
{
public:
	ScreenCapture() = delete;

	// texture は 1ピクセル 4バイト（R8G8B8A8）の形式であること
	static bool SaveToPng(ID3D11Device* device, ID3D11DeviceContext* context, const RenderTexture& texture, const std::string& path);
};
