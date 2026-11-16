#pragma once
#include <string>
#include <d3d11.h>
#include <DirectXMath.h>
#include "render/HudRenderer.h"
#include "render/ImageLoader.h"

// 画面に出す「文字の画像」をまとめて持つ。
// 単語は Cool Text（https://ja.cooltext.com/）の「Fantasy」スタイルで作った画像で、単語ごとに1枚ずつある。
// スコアのように数が変わるものは、0～9 の画像を1桁ずつ並べて作る。数字だけは、「1」が「I」に・「0」が「O」に見えないよう、
// パソコンの書体（Cambria Bold）で描き直してある（tools/make_digit_images.py）。
class HudImages
{
public:
	// directory は、変換済みの画像（.sft）が入っているフォルダ
	bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context, const std::wstring& directory);

	// 単語の画像を1枚描く。x は align に応じて左端・真ん中・右端、y は上端、height は表示する高さ（ピクセル）
	void AddWord(HudRenderer& hud, const ImageTexture& word, float x, float y, float height,
		const DirectX::XMFLOAT4& tint, TextAlign align) const;

	// 「単語 数 / 数」のように、単語と数を横に並べて描く。使わない部分は nullptr や負の数を渡す。
	//   例：AddLine(hud, &GetStage(), 2, 5, …) → 「STAGE 2 / 5」
	//       AddLine(hud, &GetScore(), 300, -1, …) → 「SCORE 300」
	void AddLine(HudRenderer& hud, const ImageTexture* word, int number, int total, float x, float y, float height,
		const DirectX::XMFLOAT4& tint, TextAlign align) const;

	// 数だけを、白い数字の画像に tint を掛けて描く（命中の数字の色分け用）。x は align に応じた位置、y は上端。
	// 金の数字の画像に色を掛けると、金 × 水色 = にごったオリーブ色になる。色を変えたいときは、こちらを使う
	void AddTintedNumber(HudRenderer& hud, int number, float x, float y, float height, const DirectX::XMFLOAT4& tint, TextAlign align) const;

	// AddLine で描いたときの横幅（ピクセル）。後ろに下地の板を敷くときに、先に幅を知るために使う
	float MeasureLine(const ImageTexture* word, int number, int total, float height) const;

	const ImageTexture& GetTitle() const;
	const ImageTexture& GetGood() const;
	const ImageTexture& GetStageClear() const;
	const ImageTexture& GetGameOver() const;
	const ImageTexture& GetClear() const;
	const ImageTexture& GetReady() const;
	const ImageTexture& GetHp() const;
	const ImageTexture& GetStage() const;
	const ImageTexture& GetScore() const;
	const ImageTexture& GetTutorial() const;

private:
	static constexpr int DIGIT_COUNT = 10;

	ImageTexture m_title;
	ImageTexture m_good;
	ImageTexture m_stageClear;
	ImageTexture m_gameOver;
	ImageTexture m_clear;
	ImageTexture m_ready;
	ImageTexture m_hp;
	ImageTexture m_stage;
	ImageTexture m_score;
	ImageTexture m_tutorial;
	ImageTexture m_digits[DIGIT_COUNT];
	ImageTexture m_whiteDigits[DIGIT_COUNT];
	ImageTexture m_slash;

	// 高さを height にそろえたときの、画像の横幅
	static float WidthAt(const ImageTexture& image, float height);

	// 英字の画像に掛ける色。渡された色に、WORD_TINT を掛ける
	static DirectX::XMFLOAT4 ToWordTint(const DirectX::XMFLOAT4& tint);

	// 英字の画像（Fantasy 書体）は緑がかった黄色で、隣に並ぶ数字の画像（HUD の金色）と、同じ行に 2 つの金色が並んでいた。
	// 形は持ち主が選んだものなので変えず、描くときに赤を上げ・緑を少し落として、数字と同じ金色に寄せる（タイトルのロゴにも掛かる）。
	// 撮った画面の画素で、英字の真ん中の色が数字の真ん中の色とそろう値にしてある
	static constexpr float WORD_TINT_R = 1.4f;
	static constexpr float WORD_TINT_G = 0.9f;
	static constexpr float WORD_TINT_B = 1.05f;

	// number を height の高さで並べたときの横幅を返す。hud が nullptr でなければ、x から右へ実際に描く
	// digits は使う数字の画像（金 = m_digits、白 = m_whiteDigits。形と大きさは同じ）
	float LayoutNumber(HudRenderer* hud, int number, float x, float y, float height, const DirectX::XMFLOAT4& tint, const ImageTexture* digits) const;

	// 画像には文字のまわりに影の余白が付いている。そのまま並べると間が空きすぎるので、少し重ねて詰める（高さに対する割合）
	static constexpr float DIGIT_OVERLAP_RATIO = 0.07f;

	// 単語と数の間、数と「/」の間に空けるすき間（高さに対する割合）
	static constexpr float WORD_GAP_RATIO = 0.16f;

	// 数字の画像（tools/make_digit_images.py で作る）は、単語の画像と同じ高さ 176 で、数字の下端を単語の文字の下端にそろえてある。
	// なので、単語と同じ高さで並べればよい（前の Fantasy 書体の数字は背が低く、1.25 倍に大きくしていた）
	static constexpr float DIGIT_HEIGHT_RATIO = 1.0f;
};
