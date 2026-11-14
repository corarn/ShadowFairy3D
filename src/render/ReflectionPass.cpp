#include "render/ReflectionPass.h"

namespace
{
	const char* SHADER_FILE = "Reflection.hlsl";
}

bool ReflectionPass::Initialize(ID3D11Device* device, uint32_t width, uint32_t height)
{
	// まだ、途中で使う画像は無い
	(void)device;
	(void)width;
	(void)height;
	return true;
}

void ReflectionPass::Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target)
{
	// まだ何もしない：今の絵を、そのまま写す
	(void)world;
	ID3D11ShaderResourceView* sources[] = { inputs.color };
	drawer.Draw(SHADER_FILE, "PSMain", target, inputs.width, inputs.height, sources, 1);
}
