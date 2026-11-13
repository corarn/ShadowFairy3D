#include "render/Mesh.h"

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
	return true;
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
