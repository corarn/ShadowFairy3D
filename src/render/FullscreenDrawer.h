#pragma once
#include <cstdint>
#include <string>
#include <d3d11.h>
#include <DirectXMath.h>
#include "render/ConstantBuffer.h"
#include "render/ShaderLibrary.h"

// 画面全体を1回描く道具。光の計算・霧・ぼけ・映り込みなど、「画面ぜんたいに1回かける処理」が共通で使う。
// 頂点データは使わず、頂点の番号だけで画面を覆う三角形を作る（Fullscreen.hlsl）。
// 準備（Initialize）は SceneRenderer が1回だけやる。使う側は Draw と SetPassConstants を呼ぶだけでよい。
class FullscreenDrawer
{
public:
	// 渡したものは持ち主（SceneRenderer）のものを借りるだけなので、SceneRenderer より長く使わないこと
	void Initialize(ID3D11DeviceContext* context, ShaderLibrary* shaders, ConstantBuffer* passBuffer,
		ID3D11RasterizerState* rasterizerState, ID3D11DepthStencilState* depthDisabledState, ID3D11BlendState* additiveBlendState);

	// シェーダーへ渡す、パスごとの数値（PassConstants。レジスタは b2）。8 つの数の意味は、パスごとに決めてよい
	void SetPassConstants(const DirectX::XMFLOAT4& params0, const DirectX::XMFLOAT4& params1);

	// 画面全体を1回描く。sources は t0 から順に読ませる画像（読ませない番号には nullptr を入れる）。
	// isAdditive が true なら、target にすでにある色に足す。false なら上書きする。
	// 描き終わったら、読ませた画像を全部外す（次のパスで、同じ画像を描き込み先にできるように）
	void Draw(const std::string& shaderFile, const std::string& entryPoint, ID3D11RenderTargetView* target,
		uint32_t targetWidth, uint32_t targetHeight, ID3D11ShaderResourceView* const* sources, uint32_t sourceCount, bool isAdditive = false);

private:
	// Common.hlsli を読み込んだシェーダーの PassConstants と同じ並びにすること
	struct PassConstants
	{
		DirectX::XMFLOAT4 params0;
		DirectX::XMFLOAT4 params1;
	};

	ID3D11DeviceContext* m_context = nullptr;
	ShaderLibrary* m_shaders = nullptr;
	ConstantBuffer* m_passBuffer = nullptr;
	ID3D11RasterizerState* m_rasterizerState = nullptr;
	ID3D11DepthStencilState* m_depthDisabledState = nullptr;
	ID3D11BlendState* m_additiveBlendState = nullptr;

	// 1回の Draw で読ませられる画像の数（t0～t7）
	static constexpr uint32_t SHADER_RESOURCE_SLOT_COUNT = 8;
};
