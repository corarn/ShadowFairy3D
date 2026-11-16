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

bool TextureBaker::BakeNoiseVolume(ID3D11Device* device, ID3D11DeviceContext* context, ShaderLibrary* shaders,
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& noiseVolume)
{
	// 縮小版も全部作る（遠くの岩や松で、細かいノイズがちらつかないように）。GenerateMips を使うので、描き込み先にもできる形にする
	D3D11_TEXTURE3D_DESC description{};
	description.Width = NOISE_VOLUME_SIZE;
	description.Height = NOISE_VOLUME_SIZE;
	description.Depth = NOISE_VOLUME_SIZE;
	description.MipLevels = 0;
	description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	description.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	Microsoft::WRL::ComPtr<ID3D11Texture3D> texture;
	if (FAILED(device->CreateTexture3D(&description, nullptr, &texture)))
	{
		return false;
	}
	if (FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &noiseVolume)))
	{
		return false;
	}

	// 何枚目の層を描いているかを、シェーダーへ渡す箱（Bake.hlsl の BakeConstants。x = 層の番号, y = 1 辺のテクセル数）
	D3D11_BUFFER_DESC bufferDescription{};
	constexpr UINT BAKE_CONSTANT_COUNT = 4;
	bufferDescription.ByteWidth = sizeof(float) * BAKE_CONSTANT_COUNT;
	bufferDescription.Usage = D3D11_USAGE_DEFAULT;
	bufferDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	Microsoft::WRL::ComPtr<ID3D11Buffer> constantBuffer;
	if (FAILED(device->CreateBuffer(&bufferDescription, nullptr, &constantBuffer)))
	{
		return false;
	}
	constexpr UINT BAKE_CONSTANT_SLOT = 2;
	context->PSSetConstantBuffers(BAKE_CONSTANT_SLOT, 1, constantBuffer.GetAddressOf());

	D3D11_VIEWPORT viewport{};
	viewport.Width = static_cast<float>(NOISE_VOLUME_SIZE);
	viewport.Height = static_cast<float>(NOISE_VOLUME_SIZE);
	viewport.MaxDepth = 1.0f;
	context->RSSetViewports(1, &viewport);
	context->RSSetState(nullptr);
	context->OMSetDepthStencilState(nullptr, 0);
	context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	context->IASetInputLayout(nullptr);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->VSSetShader(shaders->GetVertexShader(FULLSCREEN_SHADER_FILE, "VSMain"), nullptr, 0);
	context->PSSetShader(shaders->GetPixelShader(BAKE_SHADER_FILE, "PSBakeNoiseVolume"), nullptr, 0);

	// 3D テクスチャは、1 層ずつ「その層だけの描き込み先」を作って、画面全体の三角形を描く
	for (uint32_t slice = 0; slice < NOISE_VOLUME_SIZE; slice++)
	{
		D3D11_RENDER_TARGET_VIEW_DESC targetDescription{};
		targetDescription.Format = description.Format;
		targetDescription.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE3D;
		targetDescription.Texture3D.MipSlice = 0;
		targetDescription.Texture3D.FirstWSlice = slice;
		targetDescription.Texture3D.WSize = 1;
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
		if (FAILED(device->CreateRenderTargetView(texture.Get(), &targetDescription, &target)))
		{
			return false;
		}

		const float constants[BAKE_CONSTANT_COUNT] = { static_cast<float>(slice), static_cast<float>(NOISE_VOLUME_SIZE), 0.0f, 0.0f };
		context->UpdateSubresource(constantBuffer.Get(), 0, nullptr, constants, 0, 0);
		context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
		constexpr UINT FULLSCREEN_TRIANGLE_VERTEX_COUNT = 3;
		context->Draw(FULLSCREEN_TRIANGLE_VERTEX_COUNT, 0);
	}

	context->OMSetRenderTargets(0, nullptr, nullptr);
	ID3D11Buffer* emptyBuffer = nullptr;
	context->PSSetConstantBuffers(BAKE_CONSTANT_SLOT, 1, &emptyBuffer);
	context->GenerateMips(noiseVolume.Get());
	return !shaders->HasErrors();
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
