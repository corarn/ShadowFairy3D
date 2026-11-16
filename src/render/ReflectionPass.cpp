#include "render/ReflectionPass.h"
#include <iterator>

using namespace DirectX;

namespace
{
	const char* SHADER_FILE = "Reflection.hlsl";

	// 映り込みの強さ（1 = 物理的に正しい強さ）。本物どおりだと、真上から見た水たまりはほとんど何も映さないので、少し強める。
	// 遊んでいる最中は、猫・敵・予告が見やすいことが最優先なので控えめにし、タイトルやカットシーンでは強くする
	const float TRACED_STRENGTH_GAMEPLAY = 2.5f;
	const float TRACED_STRENGTH_CINEMATIC = 4.0f;

	// 点光源（リング・弾・ランタンの火）の映り込みの強さ
	const float LIGHT_STRENGTH_GAMEPLAY = 3.0f;
	const float LIGHT_STRENGTH_CINEMATIC = 5.0f;
}

bool ReflectionPass::Initialize(ID3D11Device* device, uint32_t width, uint32_t height)
{
	// 途中で使う画像は無い。今の絵から直接読んで、1回で描く
	(void)device;
	(void)width;
	(void)height;
	return true;
}

void ReflectionPass::Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world, ID3D11RenderTargetView* target)
{
	// 映画らしさに合わせて、強さを決める
	const float cinematicAmount = world.GetCinematicAmount();
	const float tracedStrength = TRACED_STRENGTH_GAMEPLAY + (TRACED_STRENGTH_CINEMATIC - TRACED_STRENGTH_GAMEPLAY) * cinematicAmount;
	const float lightStrength = LIGHT_STRENGTH_GAMEPLAY + (LIGHT_STRENGTH_CINEMATIC - LIGHT_STRENGTH_GAMEPLAY) * cinematicAmount;
	drawer.SetPassConstants(XMFLOAT4(tracedStrength, lightStrength, cinematicAmount, 0.0f), XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));

	// t0 = 今の絵、t1 = 奥行き、t2 = 面の向きとざらつき、t3 = 表面の色と金属っぽさ、t4 = 空の画像、
	// t5 = 自分で光る色とくぼみの暗さ、t6 = SSAO（光の計算と同じ「映り込みのくぼみの暗さ」を出して、空を引く量をそろえるため）
	ID3D11ShaderResourceView* sources[] = { inputs.color, inputs.depth, inputs.normalRoughness, inputs.albedoMetallic, inputs.skyCube,
		inputs.emissiveOcclusion, inputs.ambientOcclusion };
	drawer.Draw(SHADER_FILE, "PSMain", target, inputs.width, inputs.height, sources, static_cast<uint32_t>(std::size(sources)));
}
