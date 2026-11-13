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

	// カメラから見た右・上・前（3D 空間の向き、長さ1）。板をカメラへ向けて置くのに使う
	DirectX::XMFLOAT3 GetRightAxis() const;
	DirectX::XMFLOAT3 GetUpAxis() const;
	DirectX::XMFLOAT3 GetForwardAxis() const;

	// 1×1 の板を、position に、いつもカメラのほうを向くように置く行列を作る（光の粒・炎などに使う）
	DirectX::XMMATRIX MakeBillboard(const DirectX::XMFLOAT3& position, float width, float height) const;

private:
	DirectX::XMFLOAT3 m_position = DirectX::XMFLOAT3(0.0f, 5.0f, -10.0f);
	DirectX::XMFLOAT3 m_target = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	float m_fovYRad = DirectX::XM_PIDIV4;
	float m_aspectRatio = 16.0f / 9.0f;
	float m_nearClip = 0.1f;
	float m_farClip = 200.0f;
};
