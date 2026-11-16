#pragma once
#include <cstdint>
#include <vector>
#include <d3d11.h>
#include <DirectXCollision.h>
#include <DirectXMath.h>
#include <wrl/client.h>

// メッシュの頂点1つぶん。ShaderLibrary の対応表と、Mesh.hlsl の VSInput と同じ並びにすること
struct MeshVertex
{
	DirectX::XMFLOAT3 position;
	DirectX::XMFLOAT3 normal;
	DirectX::XMFLOAT2 uv;

	// rgb は面の色。a は部位ごとのマスクとして使う（羽ばたかせる部分の強さなど）
	DirectX::XMFLOAT4 color;
};

// 三角形の集まり（頂点と、頂点をつなぐ順番）を GPU に置いて描く。
class Mesh
{
public:
	bool Create(ID3D11Device* device, const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices);
	void Draw(ID3D11DeviceContext* context) const;
	bool IsValid() const;

	// 全部の頂点を包む球（形の中の座標）。画面や影の範囲の外にある物を、描く前に見分けるのに使う
	const DirectX::BoundingSphere& GetBounds() const;

private:
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_vertexBuffer;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_indexBuffer;
	uint32_t m_indexCount = 0;
	DirectX::BoundingSphere m_bounds;
};
