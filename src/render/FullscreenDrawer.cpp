#include "render/FullscreenDrawer.h"

using namespace DirectX;

namespace
{
	const char* FULLSCREEN_SHADER_FILE = "Fullscreen.hlsl";
}

void FullscreenDrawer::Initialize(ID3D11DeviceContext* context, ShaderLibrary* shaders, ConstantBuffer* passBuffer,
	ID3D11RasterizerState* rasterizerState, ID3D11DepthStencilState* depthDisabledState, ID3D11BlendState* additiveBlendState)
{
	m_context = context;
	m_shaders = shaders;
	m_passBuffer = passBuffer;
	m_rasterizerState = rasterizerState;
	m_depthDisabledState = depthDisabledState;
	m_additiveBlendState = additiveBlendState;
}

void FullscreenDrawer::SetPassConstants(const XMFLOAT4& params0, const XMFLOAT4& params1)
{
	PassConstants constants{};
	constants.params0 = params0;
	constants.params1 = params1;
	m_passBuffer->Update(m_context, &constants, sizeof(constants));
}

void FullscreenDrawer::Draw(const std::string& shaderFile, const std::string& entryPoint, ID3D11RenderTargetView* target,
	uint32_t targetWidth, uint32_t targetHeight, ID3D11ShaderResourceView* const* sources, uint32_t sourceCount, bool isAdditive)
{
	m_context->OMSetRenderTargets(1, &target, nullptr);

	D3D11_VIEWPORT viewport{};
	viewport.Width = static_cast<float>(targetWidth);
	viewport.Height = static_cast<float>(targetHeight);
	viewport.MaxDepth = 1.0f;
	m_context->RSSetViewports(1, &viewport);

	m_context->RSSetState(m_rasterizerState);
	m_context->OMSetDepthStencilState(m_depthDisabledState, 0);
	m_context->OMSetBlendState(isAdditive ? m_additiveBlendState : nullptr, nullptr, 0xFFFFFFFF);

	// 頂点データを使わず、頂点の番号だけで三角形を作る（Fullscreen.hlsl）
	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_context->VSSetShader(m_shaders->GetVertexShader(FULLSCREEN_SHADER_FILE, "VSMain"), nullptr, 0);
	m_context->PSSetShader(m_shaders->GetPixelShader(shaderFile, entryPoint), nullptr, 0);
	if (sourceCount > 0)
	{
		m_context->PSSetShaderResources(0, sourceCount, sources);
	}

	constexpr UINT FULLSCREEN_TRIANGLE_VERTEX_COUNT = 3;
	m_context->Draw(FULLSCREEN_TRIANGLE_VERTEX_COUNT, 0);

	// 描き込み先にする画像を、読むほうにも付けたままにすると D3D11 のエラーになるので、毎回外す
	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	ID3D11ShaderResourceView* empty[SHADER_RESOURCE_SLOT_COUNT] = {};
	m_context->PSSetShaderResources(0, SHADER_RESOURCE_SLOT_COUNT, empty);
}
