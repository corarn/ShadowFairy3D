#pragma once
#include <string>
#include <d3d11.h>
#include <DirectXMath.h>
#include "render/HudRenderer.h"
#include "render/ImageLoader.h"

// 画面に出す「文字の画像」をまとめて持つ。
// 文字は Cool Text（https://ja.cooltext.com/）の「Fantasy」スタイルで作った画像で、文字ごと・単語ごとに1枚ずつある。
// スコアのように数が変わるものは、0～9 の画像を1桁ずつ並べて作る。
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
	ImageTexture m_slash;

	// 高さを height にそろえたときの、画像の横幅
	static float WidthAt(const ImageTexture& image, float height);

	// number を height の高さで並べたときの横幅を返す。hud が nullptr でなければ、x から右へ実際に描く
	float LayoutNumber(HudRenderer* hud, int number, float x, float y, float height, const DirectX::XMFLOAT4& tint) const;

	// 画像には文字のまわりに影の余白が付いている。そのまま並べると間が空きすぎるので、少し重ねて詰める（高さに対する割合）
	static constexpr float DIGIT_OVERLAP_RATIO = 0.10f;

	// 単語と数の間、数と「/」の間に空けるすき間（高さに対する割合）
	static constexpr float WORD_GAP_RATIO = 0.22f;

	// この書体の数字は、もともと大文字より背が低い形（1 や 2 は小文字くらいの高さ）。
	// 単語と同じ大きさで並べると数字だけ小さくて読みにくいので、単語より大きめに描く（単語の高さに対する割合）
	static constexpr float DIGIT_HEIGHT_RATIO = 1.25f;
};
