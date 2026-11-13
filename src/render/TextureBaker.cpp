#include "render/TextureBaker.h"

namespace
{
	const char* FULLSCREEN_SHADER_FILE = "Fullscreen.hlsl";
	const char* BAKE_SHADER_FILE = "Bake.hlsl";
}

bool TextureBaker::Bake(ID3D11Device* device, ID3D11DeviceContext* context, ShaderLibrary* shaders)
{
	// 遠くの床がちらつかないよう、縮小版も全部作る（mipCount = 0）
	constexpr uint32_t FULL_MIP_CHAIN = 0;
	bool isCreated = true;
	isCreated &= m_floorA.Create(device, TEXTURE_SIZE, TEXTURE_SIZE, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, FULL_MIP_CHAIN);
	isCreated &= m_floorB.Create(device, TEXTURE_SIZE, TEXTURE_SIZE, DXGI_FORMAT_R8G8B8A8_UNORM, FULL_MIP_CHAIN);
	isCreated &= m_wallA.Create(device, TEXTURE_SIZE, TEXTURE_SIZE, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, FULL_MIP_CHAIN);
	isCreated &= m_wallB.Create(device, TEXTURE_SIZE, TEXTURE_SIZE, DXGI_FORMAT_R8G8B8A8_UNORM, FULL_MIP_CHAIN);
	if (!isCreated)
	{
		return false;
	}

	BakePair(context, shaders, "PSBakeFloor", m_floorA, m_floorB);
	BakePair(context, shaders, "PSBakeWall", m_wallA, m_wallB);
	return !shaders->HasErrors();
}

const RenderTexture& TextureBaker::GetFloorA() const
{
	return m_floorA;
}

const RenderTexture& TextureBaker::GetFloorB() const
{
	return m_floorB;
}

const RenderTexture& TextureBaker::GetWallA() const
{
	return m_wallA;
}

const RenderTexture& TextureBaker::GetWallB() const
{
	return m_wallB;
}

void TextureBaker::BakePair(ID3D11DeviceContext* context, ShaderLibrary* shaders, const std::string& entryPoint, RenderTexture& textureA, RenderTexture& textureB)
{
	// 1回の描画で A と B の2枚へ同時に書き出す
	ID3D11RenderTargetView* targets[] = { textureA.GetRenderTargetView(), textureB.GetRenderTargetView() };
	context->OMSetRenderTargets(2, targets, nullptr);

	D3D11_VIEWPORT viewport{};
	viewport.Width = static_cast<float>(TEXTURE_SIZE);
	viewport.Height = static_cast<float>(TEXTURE_SIZE);
	viewport.MaxDepth = 1.0f;
	context->RSSetViewports(1, &viewport);

	// 状態はすべて初期値（重ね合わせなし・奥行きの判定なし）でよい
	context->RSSetState(nullptr);
	context->OMSetDepthStencilState(nullptr, 0);
	context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	context->IASetInputLayout(nullptr);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->VSSetShader(shaders->GetVertexShader(FULLSCREEN_SHADER_FILE, "VSMain"), nullptr, 0);
	context->PSSetShader(shaders->GetPixelShader(BAKE_SHADER_FILE, entryPoint), nullptr, 0);

	constexpr UINT FULLSCREEN_TRIANGLE_VERTEX_COUNT = 3;
	context->Draw(FULLSCREEN_TRIANGLE_VERTEX_COUNT, 0);

	context->OMSetRenderTargets(0, nullptr, nullptr);
	textureA.GenerateMips(context);
	textureB.GenerateMips(context);
}
