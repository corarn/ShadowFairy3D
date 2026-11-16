#pragma once
#include <cstdint>
#include <DirectXMath.h>

// 3D 空間を「どこから・どこを見て・どのくらいの広さで」映すか。
// ここからビュー行列（世界 → カメラから見た位置）とプロジェクション行列（遠近を付けて画面へ）を作る。
class Camera
{
public:
	void SetLookAt(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& target);

	// fovYRad は縦の画角。aspectRatio は 横 ÷ 縦
	void SetPerspective(float fovYRad, float aspectRatio, float nearClip, float farClip);

	// 射影を、ピクセルの大きさより細かくずらす（時間方向のアンチエイリアス TAA 用）。
	// offsetPixels はピクセル単位（-0.5～0.5。x は右、y は下が正）。width・height は描く画面の大きさ。0, 0 を渡すとずらさない
	void SetProjectionJitter(const DirectX::XMFLOAT2& offsetPixels, uint32_t width, uint32_t height);

	// フレーム番号から、Halton(2,3) の 8 点のずらし量（ピクセル、-0.5～0.5）を返す。8 フレームで画素の中を満遍なく埋める
	static DirectX::XMFLOAT2 GetHaltonJitter(uint32_t frameIndex);

	DirectX::XMMATRIX GetViewMatrix() const;

	// ずらしを含む射影（描くときに使う）
	DirectX::XMMATRIX GetProjectionMatrix() const;

	// ずらしを含まない射影（前のフレームとの位置合わせに使う）
	DirectX::XMMATRIX GetUnjitteredProjectionMatrix() const;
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

	// 射影のずらし量（クリップ空間の x・y。画面の端から端が 2）
	DirectX::XMFLOAT2 m_jitterClip = DirectX::XMFLOAT2(0.0f, 0.0f);

	static constexpr uint32_t HALTON_SAMPLE_COUNT = 8;
};
