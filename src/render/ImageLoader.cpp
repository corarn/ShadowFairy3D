#include "render/ImageLoader.h"
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>

bool ImageLoader::Load(ID3D11Device* device, ID3D11DeviceContext* context, const std::wstring& path, ImageTexture& image)
{
	// ログ用に、パスの最後のファイル名だけを英数字で取り出す（フォルダ名に日本語があってもログが崩れないように）
	std::string name;
	const size_t separator = path.find_last_of(L"\\/");
	for (size_t i = (separator == std::wstring::npos) ? 0 : separator + 1; i < path.size(); i++)
	{
		constexpr wchar_t ASCII_END = 128;
		name.push_back((path[i] < ASCII_END) ? static_cast<char>(path[i]) : '?');
	}

	std::ifstream file(path, std::ios::binary | std::ios::ate);
	if (!file)
	{
		std::cout << "[image] " << name << ": file not found" << std::endl;
		return false;
	}
	const uint64_t fileSize = static_cast<uint64_t>(file.tellg());
	if (fileSize < HEADER_BYTE_COUNT)
	{
		std::cout << "[image] " << name << ": too small to be an image" << std::endl;
		return false;
	}

	char magic[sizeof(MAGIC)] = {};
	uint32_t width = 0;
	uint32_t height = 0;
	file.seekg(0);
	file.read(magic, sizeof(magic));
	file.read(reinterpret_cast<char*>(&width), sizeof(width));
	file.read(reinterpret_cast<char*>(&height), sizeof(height));
	if (std::memcmp(magic, MAGIC, sizeof(MAGIC)) != 0)
	{
		std::cout << "[image] " << name << ": not an SFT1 file" << std::endl;
		return false;
	}
	if (width == 0 || height == 0 || width > MAX_SIDE_LENGTH || height > MAX_SIDE_LENGTH)
	{
		std::cout << "[image] " << name << ": invalid size " << width << " x " << height << std::endl;
		return false;
	}

	// 書いてある大きさのぶんだけ、色のデータが本当に入っているか
	const uint64_t pixelByteCount = static_cast<uint64_t>(width) * height * BYTES_PER_PIXEL;
	if (fileSize < HEADER_BYTE_COUNT + pixelByteCount)
	{
		std::cout << "[image] " << name << ": pixel data is cut off" << std::endl;
		return false;
	}
	std::vector<uint8_t> pixels(static_cast<size_t>(pixelByteCount));
	file.read(reinterpret_cast<char*>(pixels.data()), static_cast<std::streamsize>(pixelByteCount));
	if (!file)
	{
		std::cout << "[image] " << name << ": could not read pixel data" << std::endl;
		return false;
	}

	// 縮小版を GPU に作ってもらうには、「描き込み先にもできる」設定でテクスチャを作る決まり。
	// MipLevels = 0 は「1×1 になるまで全部の縮小版を用意する」という意味
	D3D11_TEXTURE2D_DESC description{};
	description.Width = width;
	description.Height = height;
	description.MipLevels = 0;
	description.ArraySize = 1;
	description.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	description.SampleDesc.Count = 1;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	description.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

	Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
	if (FAILED(device->CreateTexture2D(&description, nullptr, &texture))
		|| FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)))
	{
		std::cout << "[image] " << name << ": could not create the texture" << std::endl;
		return false;
	}

	// いちばん大きい段（0 番）に元の絵を入れてから、縮小版を作らせる
	context->UpdateSubresource(texture.Get(), 0, nullptr, pixels.data(), width * BYTES_PER_PIXEL, 0);
	context->GenerateMips(view.Get());

	image.view = view;
	image.width = width;
	image.height = height;
	return true;
}
