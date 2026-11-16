#pragma once
#include <cstdint>
#include <d3d11.h>
#include <wrl/client.h>

// 奥行きを書き込むテクスチャ。描くときの前後の判定と、後からシェーダーで奥行きを読むことの両方に使う
// （位置の復元・SSAO・影の判定）。
class DepthTexture
{
public:
	bool Create(ID3D11Device* device, uint32_t width, uint32_t height);

	ID3D11DepthStencilView* GetDepthStencilView() const;

	// 奥行きを書き換えずに判定だけする用。シェーダーで奥行きを読みながら、同時に前後の判定にも使える
	ID3D11DepthStencilView* GetReadOnlyDepthStencilView() const;

	ID3D11ShaderResourceView* GetShaderResourceView() const;

	// テクスチャ本体（同じ大きさの DepthTexture どうしで、中身を丸ごと写す CopyResource に使う）
	ID3D11Texture2D* GetTexture() const;
	uint32_t GetWidth() const;
	uint32_t GetHeight() const;

private:
	Microsoft::WRL::ComPtr<ID3D11Texture2D> m_texture;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilView> m_depthStencilView;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilView> m_readOnlyDepthStencilView;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_shaderResourceView;
	uint32_t m_width = 0;
	uint32_t m_height = 0;
};
