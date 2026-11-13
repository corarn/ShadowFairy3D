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

	// 粒を、描くものの一覧に足す（カメラのほうへ向けるのは、描く側がやる）
	void AddToWorld(RenderWorld& world) const;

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

	// これ以上は新しく出さない。粒は全部まとめて1回で描くので、数千あっても軽い
	static constexpr size_t MAX_PARTICLE_COUNT = 6000;

	// 速い粒は、進む向きの後ろへ尾を引かせて、火花に見せる。尾の長さ ＝ 速さ × この秒数（＝この秒数の間に進んだ道のり）
	static constexpr float TAIL_SEC = 0.045f;
	static constexpr float MAX_TAIL_LENGTH = 0.8f;

	// これより遅い粒（m/秒）は、丸いままにする（ただよう粒まで伸びると、きらめきに見えなくなる）
	static constexpr float TAIL_MIN_SPEED = 1.8f;
	static constexpr float GRAVITY = 6.0f;

	// 空気で減速する速さ（1秒あたりに残る速度の割合を決める）
	static constexpr float DRAG = 2.2f;
};
