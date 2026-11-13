#pragma once
#include <DirectXMath.h>

// 3D 空間を「どこから・どこを見て・どのくらいの広さで」映すか。
// ここからビュー行列（世界 → カメラから見た位置）とプロジェクション行列（遠近を付けて画面へ）を作る。
class Camera
{
public:
	void SetLookAt(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& target);

	// fovYRad は縦の画角。aspectRatio は 横 ÷ 縦
	void SetPerspective(float fovYRad, float aspectRatio, float nearClip, float farClip);

	DirectX::XMMATRIX GetViewMatrix() const;
	DirectX::XMMATRIX GetProjectionMatrix() const;
	DirectX::XMFLOAT3 GetPosition() const;
	DirectX::XMFLOAT3 GetTarget() const;

private:
	DirectX::XMFLOAT3 m_position = DirectX::XMFLOAT3(0.0f, 5.0f, -10.0f);
	DirectX::XMFLOAT3 m_target = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	float m_fovYRad = DirectX::XM_PIDIV4;
	float m_aspectRatio = 16.0f / 9.0f;
	float m_nearClip = 0.1f;
	float m_farClip = 200.0f;
};
