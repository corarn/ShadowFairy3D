#include "render/ConstantBuffer.h"
#include <cstring>

bool ConstantBuffer::Create(ID3D11Device* device, uint32_t byteSize)
{
	D3D11_BUFFER_DESC description{};
	description.ByteWidth = byteSize;
	description.Usage = D3D11_USAGE_DYNAMIC;
	description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	return SUCCEEDED(device->CreateBuffer(&description, nullptr, &m_buffer));
}

void ConstantBuffer::Update(ID3D11DeviceContext* context, const void* data, uint32_t byteSize)
{
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (SUCCEEDED(context->Map(m_buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
	{
		std::memcpy(mapped.pData, data, byteSize);
		context->Unmap(m_buffer.Get(), 0);
	}
}

ID3D11Buffer* ConstantBuffer::GetBuffer() const
{
	return m_buffer.Get();
}
