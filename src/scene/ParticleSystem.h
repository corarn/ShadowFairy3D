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

	// 粒が地面（高さ 0）で跳ね返るかどうか。初めは跳ね返る。
	// 地面より低い所でも出す粒（谷の上の島にただよう光）は、false にすること。true のままだと、低い所の粒が地面の高さへ飛ばされる
	void SetHasGround(bool hasGround);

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

	// 粒の位置と時間から、空気の乱れ（うねり）の加速度を出す
	DirectX::XMFLOAT3 ComputeTurbulence(const Particle& particle) const;

	std::vector<Particle> m_particles;
	bool m_hasGround = true;
	// 空気の乱れを時間で動かすための、経過時間（秒）
	float m_timeSec = 0.0f;

	// 空気の乱れの強さ（m/秒²）と、うねりの細かさ（1m あたりの波の数）・変わる速さ（1秒あたり）
	static constexpr float TURBULENCE_ACCEL = 1.8f;
	static constexpr float TURBULENCE_FREQUENCY = 1.7f;
	static constexpr float TURBULENCE_SPEED = 1.2f;

	// 生まれてから、この割合の間は、粒の色を白のほうへ寄せた熱い色。そこから粒の色へ移る
	static constexpr float HOT_FRACTION = 0.18f;
	// 熱い色を、どれだけ白へ寄せるか（1 だと真っ白）。真っ白にすると、命中や爆発で何十個も一度に出たとき、
	// 画面で 2〜3 ピクセルの白い四角のちらばりに見え、「白 = 当たった瞬間の芯だけ」の色の役割ともぶつかった
	static constexpr float HOT_WHITEN_RATIO = 0.35f;
	// 寿命のこの割合を過ぎたら、色を深く（暗く濃く）していく
	static constexpr float COOL_START_FRACTION = 0.5f;
	// 生まれた瞬間の大きさの倍率（ぱっと大きく光ってから、本来の大きさに落ち着く）
	static constexpr float BIRTH_SIZE_SCALE = 1.4f;

	// これ以上は新しく出さない。粒は全部まとめて1回で描くので、数千あっても軽い
	static constexpr size_t MAX_PARTICLE_COUNT = 6000;

	// 速い粒は、進む向きの後ろへ尾を引かせて、火花に見せる。尾の長さ ＝ 速さ × この秒数（＝この秒数の間に進んだ道のり）
	static constexpr float TAIL_SEC = 0.045f;
	static constexpr float MAX_TAIL_LENGTH = 0.8f;

	// これより遅い粒（m/秒）は、丸いままにする（ただよう粒まで伸びると、きらめきに見えなくなる）
	static constexpr float TAIL_MIN_SPEED = 1.8f;
	static constexpr float GRAVITY = 6.0f;

	// 地面のすぐ上（粒が床にめり込んで見えない高さ）と、跳ね返ったときに残る速さの割合
	static constexpr float GROUND_HEIGHT = 0.03f;
	static constexpr float BOUNCE_RATIO = 0.35f;

	// 空気で減速する速さ（1秒あたりに残る速度の割合を決める）
	static constexpr float DRAG = 2.2f;
};
