#pragma once
#include <cstdint>

// 仕上げ（光のにじみ・色の調整・画面の四すみの暗さ・露出）の調整値。SceneRenderer が読む。
// SceneRenderer.h に並べておくと、ほかの調整値（影・霧など）と同じ場所を別の人が同時に直すことになるので、ファイルを分けてある。
// 絵ぜんたいの明るさを合わせ直すときは、まず DEFAULT_EXPOSURE、次に BLOOM_STRENGTH と GRADE_BLACK_LIFT を見る。
struct FilmSettings
{
	// ---------- 光のにじみ（ブルーム） ----------
	// 重ねる段の数と、足す強さ（段の重みの平均で割ってから掛けるので、重みを変えても全体の明るさはほぼ変わらない）
	static constexpr uint32_t BLOOM_MIP_COUNT = 6;
	static constexpr float BLOOM_STRENGTH = 0.12f;

	// 段ごとの重み（[0] が画面の半分の大きさ＝いちばん細かい段、後ろほど縮めた段＝広いにじみ）。
	// 細かい段（芯の強い小さなにじみ）と粗い段（広くやわらかいにじみ）を強め、中間を弱めて、2種類のにじみを重ねた見た目にする
	static constexpr float BLOOM_MIP_WEIGHTS[BLOOM_MIP_COUNT] = { 1.25f, 0.85f, 0.55f, 0.6f, 0.9f, 1.2f };

	// ---------- 光のすじ（アナモルフィック：横長レンズで強い光から横に伸びるすじ） ----------
	// すじを作る画像の大きさ（画面の何分の1か）。縦を横より小さくして、すじを細く・軽くする
	static constexpr uint32_t STREAK_WIDTH_DIVISOR = 4;
	static constexpr uint32_t STREAK_HEIGHT_DIVISOR = 8;
	// すじを作る元にするブルームの段（1 = 画面の 1/4 の大きさ。少しぼけているので、細い光でもちらつかない）
	static constexpr uint32_t STREAK_SOURCE_MIP = 1;
	// 露出をかけた明るさがこれを超えた所だけがすじになる（1 で画面の白。光る羽や弾の芯だけが超える）
	static constexpr float STREAK_THRESHOLD = 2.5f;
	// 1回目・2回目に読む間隔（すじの画像の1ピクセルが何個ぶんか）。2回目を広げて長く伸ばす
	static constexpr float STREAK_FIRST_SPACING = 1.0f;
	static constexpr float STREAK_SECOND_SPACING = 7.0f;
	// すじを足す強さ（ごく控えめに）
	static constexpr float STREAK_STRENGTH = 0.5f;

	// ---------- 色の調整（トーンマップの後、0～1 の色にかける） ----------
	// コントラスト（1 で変えない。上げると明暗の差がつく）
	static constexpr float GRADE_CONTRAST = 1.12f;
	// 彩度の上げ幅（色の薄い所ほど効く。0 で変えない）
	static constexpr float GRADE_SATURATION = 0.14f;
	// 暗い所を青緑へ、明るい所を暖色へ寄せる強さ（0 で寄せない、1 で FilmSettings の色そのもの）
	// （0.5 だと、月の光・床の色の青に、さらに青緑が足されて、床が青紫一色になっていた）
	static constexpr float GRADE_SHADOW_TINT = 0.3f;
	static constexpr float GRADE_HIGHLIGHT_TINT = 0.4f;
	// いちばん暗い所に足す明るさ（黒がつぶれて黒猫が見えなくならないように。0.002 で画面の値にして 7/255 くらい）
	static constexpr float GRADE_BLACK_LIFT = 0.002f;

	// ---------- レンズとフィルムの感じ（どれも「言われないと気づかない」くらい） ----------
	// 色収差：画面の四すみで赤と青がずれる量（画面の幅に対する割合）
	static constexpr float CHROMATIC_ABERRATION = 0.0025f;
	// 画面の四すみを暗くする強さ（四すみで 1 - 0.5 × これ だけ暗くなる）
	// （0.3 では、画面の端も真ん中と同じ明るさで、目線が遊ぶ範囲へ集まらなかった）
	static constexpr float VIGNETTE_STRENGTH = 0.45f;
	// フィルムの粒の強さ（人の目の感じ方に近い明るさで、どれだけ揺らすか）
	static constexpr float GRAIN_STRENGTH = 0.018f;
	// FXAA でぼやけたぶんを戻すシャープの強さ（0 でかけない）
	static constexpr float SHARPEN_STRENGTH = 0.35f;
	// 時間方向のアンチエイリアス（TAA）が入のときのシャープの強さ。TAA は何フレームかを混ぜるぶん絵が少し甘くなるので、強めに戻す
	static constexpr float SHARPEN_STRENGTH_WITH_TEMPORAL = 0.5f;

	// ---------- 露出 ----------
	// 露出（絵ぜんたいの明るさ）の初めの値
	static constexpr float DEFAULT_EXPOSURE = 0.85f;
};
