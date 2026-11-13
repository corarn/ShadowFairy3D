#include "render/ScreenCapture.h"
#include <cstring>
#include <vector>
#include <wrl/client.h>
#include "core/PngWriter.h"

bool ScreenCapture::SaveToPng(ID3D11Device* device, ID3D11DeviceContext* context, const RenderTexture& texture, const std::string& path)
{
	// 描き込み先のテクスチャは CPU から直接読めないので、読み戻し専用のテクスチャへ写してから読む
	D3D11_TEXTURE2D_DESC description{};
	texture.GetTexture()->GetDesc(&description);
	description.Usage = D3D11_USAGE_STAGING;
	description.BindFlags = 0;
	description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	description.MiscFlags = 0;

	Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device->CreateTexture2D(&description, nullptr, &staging)))
	{
		return false;
	}
	context->CopyResource(staging.Get(), texture.GetTexture());

	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
	{
		return false;
	}

	// GPU 側は1行の終わりに余白が入ることがあるので、1行ずつ必要な分だけ写す
	constexpr uint32_t BYTES_PER_PIXEL = 4;
	const uint32_t rowBytes = description.Width * BYTES_PER_PIXEL;
	std::vector<uint8_t> pixels(static_cast<size_t>(rowBytes) * description.Height);
	for (uint32_t y = 0; y < description.Height; y++)
	{
		std::memcpy(pixels.data() + static_cast<size_t>(y) * rowBytes,
			static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, rowBytes);
	}
	context->Unmap(staging.Get(), 0);

	// 透けた png にならないよう、不透明にそろえる
	for (size_t i = 3; i < pixels.size(); i += BYTES_PER_PIXEL)
	{
		pixels[i] = 255;
	}
	return PngWriter::Save(path, description.Width, description.Height, pixels);
}
