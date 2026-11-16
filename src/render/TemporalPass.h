#pragma once
#include <cstdint>
#include <d3d11.h>
#include <wrl/client.h>
#include "render/FullscreenDrawer.h"
#include "render/PostPassInputs.h"
#include "render/RenderTexture.h"
#include "render/RenderWorld.h"

// 時間方向のアンチエイリアス（TAA）。ぼけ（DoF）の後・ブルームの前（HDR のまま）にかける。
// 毎フレーム、射影をピクセルより細かくずらして描いた絵を、前のフレームまでにためた絵（履歴）と少しずつ混ぜて、
// 細い線のギザギザと、影のふち・映り込み・SSAO・ぼけのざらつきを、何フレームぶんかの平均で消す。
// 履歴の位置合わせはカメラの動きだけで行う（動く物の速度は持たない）。動く物が尾を引かないよう、
// 履歴の色は、今のフレームのまわりの色の範囲へ押し込んでから混ぜる。
// シェーダーは shaders/Temporal.hlsl。
class TemporalPass
{
public:
	// 履歴の画像（画面と同じ大きさの HDR を 2 枚）を作る。width・height は画面の大きさ（ピクセル）
	bool Initialize(ID3D11Device* device, uint32_t width, uint32_t height);

	// inputs.color（今の絵）と履歴を混ぜて、結果を自分の履歴の画像に描き、その画像（読む用）を返す。
	// 結果は次のフレームの履歴にもなるので、後のパス（ブルーム・トーンマップ）は、返した画像をそのまま読む
	// （別の画像へ写すと、1080p で毎フレーム約 16 MB の読み書きになるため）。次の Render までは中身が変わらない
	ID3D11ShaderResourceView* Render(FullscreenDrawer& drawer, const PostPassInputs& inputs, const RenderWorld& world);

	// 履歴を捨てる（画面の切り替え・カメラが飛んだとき）。次の1フレームは、今の絵をそのまま使う
	void ResetHistory();

	// 「動く光るもの（予告・弾・線・目印・リングの光・粒）」の印を描く画像（R16F。光の明るさそのもの。重なりは大きいほう）。
	// SceneRenderer::RenderGlow が、光るものの色と一緒に 2 枚目の描き込み先として付けて描く（Mesh.hlsl の PSGlow）。
	// 光るものは奥行きを書かないので、カメラの動きでは位置合わせができない。印の所では、前のフレームの絵を混ぜない
	ID3D11RenderTargetView* GetGlowMaskTarget() const;

	// 「舞台の光るもの（ランタンの光・水晶・滝・光の幕・床の魔法陣）」の印を描く画像（R16F。光の明るさそのもの。重なりは大きいほう）。
	// 動かないのでずらしは打ち消さないが、奥行きを書かないので、TAA は後ろの景色の動きで位置を合わせてしまい、
	// 流れる滝が溶けたようにぼやけたり、カメラの動きに光の玉が遅れて付いてきたりする。光が明るさの多くを占める所では、前の絵を混ぜる割合を下げる
	ID3D11RenderTargetView* GetStaticGlowMaskTarget() const;

	// 印の画像そのもの（ちらつきの計測 --flicker で、光の下を分けるのに使う）
	const RenderTexture& GetGlowMask() const;

	// 光るものを描くときのブレンド：1 枚目（色）は足し算、2・3 枚目（印）は大きいほうを残す
	ID3D11BlendState* GetGlowBlendState() const;

private:
	RenderTexture m_glowMask;
	RenderTexture m_staticGlowMask;
	Microsoft::WRL::ComPtr<ID3D11BlendState> m_glowBlendState;

	// 2 枚を毎フレーム入れ替える。片方を読んで（前のフレームの結果）、もう片方へ描く
	RenderTexture m_history[2];
	uint32_t m_writeIndex = 0;
	bool m_hasHistory = false;
};
