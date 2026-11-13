#pragma once
#include <cstdint>
#include <vector>
#include <d3d11.h>
#include <wrl/client.h>

// 描き込み先にも、シェーダーから読む画像にもなるテクスチャ。
// 画面の代わりの描き込み先（G バッファ・HDR の絵など）と、起動時に模様を焼き込む先の両方に使う。
// 立方体（6面）にもできる。空の映り込み用の画像はこれで持つ。
class RenderTexture
{
public:
	// mipCount: 1 なら縮小版なし。0 なら 1×1 まで全部作る
	bool Create(ID3D11Device* device, uint32_t width, uint32_t height, DXGI_FORMAT format, uint32_t mipCount = 1, bool isCube = false);

	// 0 番の大きさから、縮小版を全部作り直す（焼き込んだ後に1回呼ぶ）
	void GenerateMips(ID3D11DeviceContext* context);

	// face は立方体のときだけ使う（0～5 = +X, -X, +Y, -Y, +Z, -Z）
	ID3D11RenderTargetView* GetRenderTargetView(uint32_t mip = 0, uint32_t face = 0) const;

	// 全部の縮小版をまとめて読む
	ID3D11ShaderResourceView* GetShaderResourceView() const;

	// 縮小版を1枚だけ読む（ぼかしを段階的に重ねるブルームで使う）
	ID3D11ShaderResourceView* GetMipShaderResourceView(uint32_t mip) const;

	ID3D11Texture2D* GetTexture() const;
	uint32_t GetWidth(uint32_t mip = 0) const;
	uint32_t GetHeight(uint32_t mip = 0) const;
	uint32_t GetMipCount() const;

private:
	Microsoft::WRL::ComPtr<ID3D11Texture2D> m_texture;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_shaderResourceView;
	std::vector<Microsoft::WRL::ComPtr<ID3D11RenderTargetView>> m_renderTargetViews;
	std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> m_mipShaderResourceViews;
	uint32_t m_width = 0;
	uint32_t m_height = 0;
	uint32_t m_mipCount = 1;
	uint32_t m_faceCount = 1;

	static constexpr uint32_t CUBE_FACE_COUNT = 6;
};
