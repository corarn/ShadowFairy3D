#include "render/Camera.h"

using namespace DirectX;

void Camera::SetLookAt(const XMFLOAT3& position, const XMFLOAT3& target)
{
	m_position = position;
	m_target = target;
}

void Camera::SetPerspective(float fovYRad, float aspectRatio, float nearClip, float farClip)
{
	m_fovYRad = fovYRad;
	m_aspectRatio = aspectRatio;
	m_nearClip = nearClip;
	m_farClip = farClip;
}

XMMATRIX Camera::GetViewMatrix() const
{
	const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
	return XMMatrixLookAtLH(XMLoadFloat3(&m_position), XMLoadFloat3(&m_target), up);
}

XMMATRIX Camera::GetProjectionMatrix() const
{
	return XMMatrixPerspectiveFovLH(m_fovYRad, m_aspectRatio, m_nearClip, m_farClip);
}

XMFLOAT3 Camera::GetPosition() const
{
	return m_position;
}

XMFLOAT3 Camera::GetTarget() const
{
	return m_target;
}
