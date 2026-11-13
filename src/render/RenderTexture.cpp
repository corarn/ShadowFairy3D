#include "render/RenderTexture.h"
#include <algorithm>

bool RenderTexture::Create(ID3D11Device* device, uint32_t width, uint32_t height, DXGI_FORMAT format, uint32_t mipCount, bool isCube)
{
	m_width = width;
	m_height = height;
	m_faceCount = isCube ? CUBE_FACE_COUNT : 1;

	if (mipCount == 0)
	{
		// 半分にしていって 1×1 になるまでの枚数を数える
		mipCount = 1;
		for (uint32_t size = std::max(width, height); size > 1; size /= 2)
		{
			mipCount++;
		}
	}
	m_mipCount = mipCount;

	D3D11_TEXTURE2D_DESC description{};
	description.Width = width;
	description.Height = height;
	description.MipLevels = m_mipCount;
	description.ArraySize = m_faceCount;
	description.Format = format;
	description.SampleDesc.Count = 1;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	description.MiscFlags = (isCube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u)
		| ((m_mipCount > 1) ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0u);
	if (FAILED(device->CreateTexture2D(&description, nullptr, &m_texture)))
	{
		return false;
	}

	if (FAILED(device->CreateShaderResourceView(m_texture.Get(), nullptr, &m_shaderResourceView)))
	{
		return false;
	}

	m_renderTargetViews.clear();
	m_mipShaderResourceViews.clear();
	for (uint32_t mip = 0; mip < m_mipCount; mip++)
	{
		for (uint32_t face = 0; face < m_faceCount; face++)
		{
			D3D11_RENDER_TARGET_VIEW_DESC viewDescription{};
			viewDescription.Format = format;
			if (isCube)
			{
				viewDescription.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
				viewDescription.Texture2DArray.MipSlice = mip;
				viewDescription.Texture2DArray.FirstArraySlice = face;
				viewDescription.Texture2DArray.ArraySize = 1;
			}
			else
			{
				viewDescription.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
				viewDescription.Texture2D.MipSlice = mip;
			}

			Microsoft::WRL::ComPtr<ID3D11RenderTargetView> view;
			if (FAILED(device->CreateRenderTargetView(m_texture.Get(), &viewDescription, &view)))
			{
				return false;
			}
			m_renderTargetViews.push_back(view);
		}

		if (!isCube)
		{
			D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
			viewDescription.Format = format;
			viewDescription.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
			viewDescription.Texture2D.MostDetailedMip = mip;
			viewDescription.Texture2D.MipLevels = 1;

			Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
			if (FAILED(device->CreateShaderResourceView(m_texture.Get(), &viewDescription, &view)))
			{
				return false;
			}
			m_mipShaderResourceViews.push_back(view);
		}
	}
	return true;
}

void RenderTexture::GenerateMips(ID3D11DeviceContext* context)
{
	if (m_mipCount > 1)
	{
		context->GenerateMips(m_shaderResourceView.Get());
	}
}

ID3D11RenderTargetView* RenderTexture::GetRenderTargetView(uint32_t mip, uint32_t face) const
{
	return m_renderTargetViews[mip * m_faceCount + face].Get();
}

ID3D11ShaderResourceView* RenderTexture::GetShaderResourceView() const
{
	return m_shaderResourceView.Get();
}

ID3D11ShaderResourceView* RenderTexture::GetMipShaderResourceView(uint32_t mip) const
{
	return m_mipShaderResourceViews[mip].Get();
}

ID3D11Texture2D* RenderTexture::GetTexture() const
{
	return m_texture.Get();
}

uint32_t RenderTexture::GetWidth(uint32_t mip) const
{
	return std::max(m_width >> mip, 1u);
}

uint32_t RenderTexture::GetHeight(uint32_t mip) const
{
	return std::max(m_height >> mip, 1u);
}

uint32_t RenderTexture::GetMipCount() const
{
	return m_mipCount;
}
