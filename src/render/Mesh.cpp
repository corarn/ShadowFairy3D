#include "render/Mesh.h"
#include <algorithm>
#include <cmath>

bool Mesh::Create(ID3D11Device* device, const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices)
{
	if (vertices.empty() || indices.empty())
	{
		return false;
	}

	D3D11_BUFFER_DESC vertexDescription{};
	vertexDescription.ByteWidth = static_cast<UINT>(vertices.size() * sizeof(MeshVertex));
	vertexDescription.Usage = D3D11_USAGE_IMMUTABLE;
	vertexDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	D3D11_SUBRESOURCE_DATA vertexData{};
	vertexData.pSysMem = vertices.data();
	if (FAILED(device->CreateBuffer(&vertexDescription, &vertexData, &m_vertexBuffer)))
	{
		return false;
	}

	D3D11_BUFFER_DESC indexDescription{};
	indexDescription.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint32_t));
	indexDescription.Usage = D3D11_USAGE_IMMUTABLE;
	indexDescription.BindFlags = D3D11_BIND_INDEX_BUFFER;
	D3D11_SUBRESOURCE_DATA indexData{};
	indexData.pSysMem = indices.data();
	if (FAILED(device->CreateBuffer(&indexDescription, &indexData, &m_indexBuffer)))
	{
		return false;
	}

	m_indexCount = static_cast<uint32_t>(indices.size());

	// 包む球：頂点の範囲（箱）の真ん中を中心にして、いちばん遠い頂点までを半径にする（箱の角までより小さく済む）
	DirectX::XMFLOAT3 minimum = vertices[0].position;
	DirectX::XMFLOAT3 maximum = vertices[0].position;
	for (const MeshVertex& vertex : vertices)
	{
		minimum.x = std::min(minimum.x, vertex.position.x);
		minimum.y = std::min(minimum.y, vertex.position.y);
		minimum.z = std::min(minimum.z, vertex.position.z);
		maximum.x = std::max(maximum.x, vertex.position.x);
		maximum.y = std::max(maximum.y, vertex.position.y);
		maximum.z = std::max(maximum.z, vertex.position.z);
	}
	const DirectX::XMVECTOR center = DirectX::XMVectorScale(DirectX::XMVectorAdd(DirectX::XMLoadFloat3(&minimum), DirectX::XMLoadFloat3(&maximum)), 0.5f);
	float radiusSquared = 0.0f;
	for (const MeshVertex& vertex : vertices)
	{
		const DirectX::XMVECTOR offset = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&vertex.position), center);
		radiusSquared = std::max(radiusSquared, DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(offset)));
	}
	DirectX::XMStoreFloat3(&m_bounds.Center, center);
	m_bounds.Radius = std::sqrt(radiusSquared);
	return true;
}

const DirectX::BoundingSphere& Mesh::GetBounds() const
{
	return m_bounds;
}

void Mesh::Draw(ID3D11DeviceContext* context) const
{
	const UINT stride = sizeof(MeshVertex);
	const UINT offset = 0;
	context->IASetVertexBuffers(0, 1, m_vertexBuffer.GetAddressOf(), &stride, &offset);
	context->IASetIndexBuffer(m_indexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->DrawIndexed(m_indexCount, 0, 0);
}

bool Mesh::IsValid() const
{
	return m_indexCount > 0;
}
