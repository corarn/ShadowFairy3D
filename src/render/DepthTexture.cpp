#include "render/DepthTexture.h"

bool DepthTexture::Create(ID3D11Device* device, uint32_t width, uint32_t height)
{
	m_width = width;
	m_height = height;

	// 奥行きとして書き、ふつうの数値として読むので、テクスチャ本体は「型を決めない」形式で作る
	D3D11_TEXTURE2D_DESC description{};
	description.Width = width;
	description.Height = height;
	description.MipLevels = 1;
	description.ArraySize = 1;
	description.Format = DXGI_FORMAT_R32_TYPELESS;
	description.SampleDesc.Count = 1;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(device->CreateTexture2D(&description, nullptr, &m_texture)))
	{
		return false;
	}

	D3D11_DEPTH_STENCIL_VIEW_DESC depthDescription{};
	depthDescription.Format = DXGI_FORMAT_D32_FLOAT;
	depthDescription.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
	if (FAILED(device->CreateDepthStencilView(m_texture.Get(), &depthDescription, &m_depthStencilView)))
	{
		return false;
	}

	depthDescription.Flags = D3D11_DSV_READ_ONLY_DEPTH;
	if (FAILED(device->CreateDepthStencilView(m_texture.Get(), &depthDescription, &m_readOnlyDepthStencilView)))
	{
		return false;
	}

	D3D11_SHADER_RESOURCE_VIEW_DESC resourceDescription{};
	resourceDescription.Format = DXGI_FORMAT_R32_FLOAT;
	resourceDescription.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	resourceDescription.Texture2D.MipLevels = 1;
	return SUCCEEDED(device->CreateShaderResourceView(m_texture.Get(), &resourceDescription, &m_shaderResourceView));
}

ID3D11DepthStencilView* DepthTexture::GetDepthStencilView() const
{
	return m_depthStencilView.Get();
}

ID3D11DepthStencilView* DepthTexture::GetReadOnlyDepthStencilView() const
{
	return m_readOnlyDepthStencilView.Get();
}

ID3D11ShaderResourceView* DepthTexture::GetShaderResourceView() const
{
	return m_shaderResourceView.Get();
}

ID3D11Texture2D* DepthTexture::GetTexture() const
{
	return m_texture.Get();
}

uint32_t DepthTexture::GetWidth() const
{
	return m_width;
}

uint32_t DepthTexture::GetHeight() const
{
	return m_height;
}
