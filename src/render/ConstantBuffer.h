#pragma once
#include <cstdint>
#include <d3d11.h>
#include <wrl/client.h>

// C++ 側の値（行列・色・時間など）をシェーダーへ渡すための入れ物。
// 中身は毎フレーム・オブジェクトごとに書き換えるので、書き換えが速い種類のバッファで作る。
class ConstantBuffer
{
public:
	// byteSize は 16 の倍数にすること（D3D11 の決まり）
	bool Create(ID3D11Device* device, uint32_t byteSize);
	void Update(ID3D11DeviceContext* context, const void* data, uint32_t byteSize);
	ID3D11Buffer* GetBuffer() const;

private:
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_buffer;
};
