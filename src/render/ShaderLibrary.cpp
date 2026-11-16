#include "render/ShaderLibrary.h"
#include <iostream>

using Microsoft::WRL::ComPtr;

namespace
{
	const char* MESH_SHADER_FILE = "Mesh.hlsl";
	const char* MESH_VERTEX_ENTRY = "VSMain";
}

void ShaderLibrary::Initialize(ID3D11Device* device, const std::wstring& shaderDirectory)
{
	m_device = device;
	m_shaderDirectory = shaderDirectory;
}

ID3D11VertexShader* ShaderLibrary::GetVertexShader(const std::string& fileName, const std::string& entryPoint)
{
	const std::string key = fileName + ":" + entryPoint;
	auto found = m_vertexShaders.find(key);
	if (found != m_vertexShaders.end())
	{
		return found->second.Get();
	}

	ComPtr<ID3D11VertexShader> shader;
	const ComPtr<ID3DBlob> blob = Compile(fileName, entryPoint, "vs_5_0");
	if (blob != nullptr)
	{
		m_device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader);
	}
	m_vertexShaders[key] = shader;
	return shader.Get();
}

ID3D11PixelShader* ShaderLibrary::GetPixelShader(const std::string& fileName, const std::string& entryPoint)
{
	const std::string key = fileName + ":" + entryPoint;
	auto found = m_pixelShaders.find(key);
	if (found != m_pixelShaders.end())
	{
		return found->second.Get();
	}

	ComPtr<ID3D11PixelShader> shader;
	const ComPtr<ID3DBlob> blob = Compile(fileName, entryPoint, "ps_5_0");
	if (blob != nullptr)
	{
		m_device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader);
	}
	m_pixelShaders[key] = shader;
	return shader.Get();
}

ID3D11InputLayout* ShaderLibrary::GetMeshInputLayout()
{
	if (m_meshInputLayout != nullptr)
	{
		return m_meshInputLayout.Get();
	}

	// 対応表は「頂点シェーダーがどんな入力を受け取るか」と照らし合わせて作るので、コンパイル結果が要る
	const ComPtr<ID3DBlob> blob = Compile(MESH_SHADER_FILE, MESH_VERTEX_ENTRY, "vs_5_0");
	if (blob == nullptr)
	{
		return nullptr;
	}

	const D3D11_INPUT_ELEMENT_DESC elements[] =
	{
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	};
	m_device->CreateInputLayout(elements, static_cast<UINT>(std::size(elements)),
		blob->GetBufferPointer(), blob->GetBufferSize(), &m_meshInputLayout);
	return m_meshInputLayout.Get();
}

bool ShaderLibrary::HasErrors() const
{
	return m_hasErrors;
}

void ShaderLibrary::SetWarmUpFinished()
{
	m_isWarmUpFinished = true;
}

uint32_t ShaderLibrary::GetLateCompileCount() const
{
	return m_lateCompileCount;
}

uint32_t ShaderLibrary::GetWarningCount() const
{
	return m_warningCount;
}

ComPtr<ID3DBlob> ShaderLibrary::Compile(const std::string& fileName, const std::string& entryPoint, const char* target)
{
	const std::wstring path = m_shaderDirectory + L"/" + std::wstring(fileName.begin(), fileName.end());

	// 起動時の準備の後にここへ来たら、遊んでいる最中にコンパイルしている（画面が止まる）。数えて、ログに出す
	if (m_isWarmUpFinished)
	{
		m_lateCompileCount++;
		std::cout << "[shader] compiled late (after start-up): " << fileName << " (" << entryPoint << ")" << std::endl;
	}

	ComPtr<ID3DBlob> blob;
	ComPtr<ID3DBlob> errors;
	const HRESULT result = D3DCompileFromFile(path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
		entryPoint.c_str(), target, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &errors);

	if (errors != nullptr)
	{
		std::cout << "[shader] " << fileName << " (" << entryPoint << "):" << std::endl
			<< static_cast<const char*>(errors->GetBufferPointer()) << std::endl;
	}
	if (FAILED(result))
	{
		std::cout << "[shader] FAILED to compile " << fileName << " (" << entryPoint << ")" << std::endl;
		m_hasErrors = true;
		return nullptr;
	}
	// 通ったのにメッセージがあるなら、警告
	if (errors != nullptr)
	{
		m_warningCount++;
	}
	return blob;
}
