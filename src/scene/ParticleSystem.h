#pragma once
#include <vector>
#include <DirectXMath.h>
#include "game/Random.h"
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/RenderWorld.h"

// 光の粒。当たったとき・倒したとき・爆発したときに、ぱっと散らす。
// 粒は見た目だけのもので、ゲームのルールには関係しない。
class ParticleSystem
{
public:
	// position から四方へ count 個散らす。speed は飛び出す速さ（m/秒）、size は粒の大きさ（m）
	void EmitBurst(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& color, int count, float speed, float lifeSec, float size, Random& random);
	// 1粒だけ出す。gravityScale は落ちる強さ（1 = ふつうに落ちる、0 = 落ちない、負 = 上へ昇る）
	void EmitOne(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& velocity, const DirectX::XMFLOAT3& color, float lifeSec, float size, float gravityScale);
	void Update(float deltaSec);

	// quad は 1×1 の板。粒はいつもカメラのほうを向くように置く
	void AddToWorld(RenderWorld& world, const Mesh* quad, const Camera& camera) const;

private:
	struct Particle
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 velocity;
		DirectX::XMFLOAT3 color;
		float ageSec;
		float lifeSec;
		float size;
		float gravityScale;
	};

	std::vector<Particle> m_particles;

	// 粒が多すぎると重くなるので、これ以上は新しく出さない
	static constexpr size_t MAX_PARTICLE_COUNT = 400;
	static constexpr float GRAVITY = 6.0f;

	// 空気で減速する速さ（1秒あたりに残る速度の割合を決める）
	static constexpr float DRAG = 2.2f;
};
