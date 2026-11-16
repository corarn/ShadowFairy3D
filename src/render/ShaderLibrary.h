#pragma once
#include <map>
#include <string>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

// shaders フォルダの HLSL を起動時にコンパイルして持っておく。
// 同じ「ファイル＋関数名」は1回だけコンパイルし、2回目からは作ったものを返す。
// コンパイルに失敗したらエラーをログに出して nullptr を返し、HasErrors が true になる。
class ShaderLibrary
{
public:
	void Initialize(ID3D11Device* device, const std::wstring& shaderDirectory);

	ID3D11VertexShader* GetVertexShader(const std::string& fileName, const std::string& entryPoint);
	ID3D11PixelShader* GetPixelShader(const std::string& fileName, const std::string& entryPoint);

	// メッシュの頂点（位置・法線・UV・色）をシェーダーへ渡すための対応表
	ID3D11InputLayout* GetMeshInputLayout();

	bool HasErrors() const;

	// コンパイルは通ったが、警告が出たシェーダーの数（警告の中身は、コンパイルしたときにログへ出している）
	uint32_t GetWarningCount() const;

	// 起動時の準備が終わったことを知らせる。これより後のコンパイルは「遊んでいる最中のコンパイル」として数え、ログに出す。
	// コンパイルは 1 回 1 秒以上かかることがあり、遊んでいる最中に起きると画面が止まる。起動時に済ませ忘れたシェーダーを見つけるための仕組み
	void SetWarmUpFinished();
	uint32_t GetLateCompileCount() const;

private:
	ID3D11Device* m_device = nullptr;
	std::wstring m_shaderDirectory;
	std::map<std::string, Microsoft::WRL::ComPtr<ID3D11VertexShader>> m_vertexShaders;
	std::map<std::string, Microsoft::WRL::ComPtr<ID3D11PixelShader>> m_pixelShaders;
	Microsoft::WRL::ComPtr<ID3D11InputLayout> m_meshInputLayout;
	bool m_hasErrors = false;
	bool m_isWarmUpFinished = false;
	uint32_t m_lateCompileCount = 0;
	uint32_t m_warningCount = 0;

	Microsoft::WRL::ComPtr<ID3DBlob> Compile(const std::string& fileName, const std::string& entryPoint, const char* target);
};
