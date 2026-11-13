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

XMFLOAT3 Camera::GetRightAxis() const
{
	// ビュー行列の縦の並び（列）が、カメラの右・上・前を 3D 空間の向きで表している
	XMFLOAT4X4 view;
	XMStoreFloat4x4(&view, GetViewMatrix());
	return XMFLOAT3(view._11, view._21, view._31);
}

XMFLOAT3 Camera::GetUpAxis() const
{
	XMFLOAT4X4 view;
	XMStoreFloat4x4(&view, GetViewMatrix());
	return XMFLOAT3(view._12, view._22, view._32);
}

XMFLOAT3 Camera::GetForwardAxis() const
{
	XMFLOAT4X4 view;
	XMStoreFloat4x4(&view, GetViewMatrix());
	return XMFLOAT3(view._13, view._23, view._33);
}

XMMATRIX Camera::MakeBillboard(const XMFLOAT3& position, float width, float height) const
{
	const XMFLOAT3 right = GetRightAxis();
	const XMFLOAT3 up = GetUpAxis();
	const XMFLOAT3 forward = GetForwardAxis();

	// 板（XZ 平面に寝ている 1×1）の横をカメラの右、縦をカメラの上に合わせる。板の表はカメラのほうを向く
	XMMATRIX matrix;
	matrix.r[0] = XMVectorSet(right.x * width, right.y * width, right.z * width, 0.0f);
	matrix.r[1] = XMVectorSet(-forward.x, -forward.y, -forward.z, 0.0f);
	matrix.r[2] = XMVectorSet(up.x * height, up.y * height, up.z * height, 0.0f);
	matrix.r[3] = XMVectorSet(position.x, position.y, position.z, 1.0f);
	return matrix;
}
