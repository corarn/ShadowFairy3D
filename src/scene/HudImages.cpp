#include "scene/HudImages.h"
#include <vector>

using namespace DirectX;

bool HudImages::Initialize(ID3D11Device* device, ID3D11DeviceContext* context, const std::wstring& directory)
{
	bool isLoaded = true;
	isLoaded &= ImageLoader::Load(device, context, directory + L"/shadow_fairy.sft", m_title);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/good.sft", m_good);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/stage_clear.sft", m_stageClear);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/game_over.sft", m_gameOver);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/clear.sft", m_clear);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/ready.sft", m_ready);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/hp.sft", m_hp);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/stage.sft", m_stage);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/score.sft", m_score);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/tutorial.sft", m_tutorial);
	isLoaded &= ImageLoader::Load(device, context, directory + L"/slash.sft", m_slash);
	for (int i = 0; i < DIGIT_COUNT; i++)
	{
		isLoaded &= ImageLoader::Load(device, context, directory + L"/digit_" + std::to_wstring(i) + L".sft", m_digits[i]);
		isLoaded &= ImageLoader::Load(device, context, directory + L"/white_digit_" + std::to_wstring(i) + L".sft", m_whiteDigits[i]);
	}
	return isLoaded;
}

void HudImages::AddWord(HudRenderer& hud, const ImageTexture& word, float x, float y, float height,
	const XMFLOAT4& tint, TextAlign align) const
{
	const float width = WidthAt(word, height);
	float left = x;
	if (align == TextAlign::Center) { left = x - width / 2.0f; }
	if (align == TextAlign::Right) { left = x - width; }
	hud.AddImage(word, left, y, width, height, ToWordTint(tint));
}

void HudImages::AddLine(HudRenderer& hud, const ImageTexture* word, int number, int total, float x, float y, float height,
	const XMFLOAT4& tint, TextAlign align) const
{
	const float gap = height * WORD_GAP_RATIO;
	const float digitHeight = height * DIGIT_HEIGHT_RATIO;
	const float digitTop = y + (height - digitHeight) / 2.0f;
	const float wordWidth = (word != nullptr) ? WidthAt(*word, height) : 0.0f;
	const float slashWidth = WidthAt(m_slash, digitHeight);

	// まず全体の横幅を測って、そろえ方（左・真ん中・右）に合わせた左端を決める
	const float totalWidth = MeasureLine(word, number, total, height);
	float cursor = x;
	if (align == TextAlign::Center) { cursor = x - totalWidth / 2.0f; }
	if (align == TextAlign::Right) { cursor = x - totalWidth; }

	// 左から順に置いていく
	if (word != nullptr)
	{
		hud.AddImage(*word, cursor, y, wordWidth, height, ToWordTint(tint));
		cursor += wordWidth + gap;
	}
	if (number >= 0)
	{
		cursor += LayoutNumber(&hud, number, cursor, digitTop, digitHeight, tint, m_digits);
	}
	if (total >= 0)
	{
		cursor += gap;
		hud.AddImage(m_slash, cursor, digitTop, slashWidth, digitHeight, tint);
		cursor += slashWidth + gap;
		LayoutNumber(&hud, total, cursor, digitTop, digitHeight, tint, m_digits);
	}
}

float HudImages::MeasureLine(const ImageTexture* word, int number, int total, float height) const
{
	const XMFLOAT4 unusedTint(0.0f, 0.0f, 0.0f, 0.0f);
	const float gap = height * WORD_GAP_RATIO;
	const float digitHeight = height * DIGIT_HEIGHT_RATIO;

	float totalWidth = (word != nullptr) ? WidthAt(*word, height) : 0.0f;
	if (number >= 0)
	{
		totalWidth += ((word != nullptr) ? gap : 0.0f) + LayoutNumber(nullptr, number, 0.0f, 0.0f, digitHeight, unusedTint, m_digits);
	}
	if (total >= 0)
	{
		totalWidth += gap + WidthAt(m_slash, digitHeight) + gap + LayoutNumber(nullptr, total, 0.0f, 0.0f, digitHeight, unusedTint, m_digits);
	}
	return totalWidth;
}

void HudImages::AddTintedNumber(HudRenderer& hud, int number, float x, float y, float height, const XMFLOAT4& tint, TextAlign align) const
{
	const XMFLOAT4 unusedTint(0.0f, 0.0f, 0.0f, 0.0f);
	const float width = LayoutNumber(nullptr, number, 0.0f, 0.0f, height, unusedTint, m_whiteDigits);
	float left = x;
	if (align == TextAlign::Center) { left = x - width / 2.0f; }
	if (align == TextAlign::Right) { left = x - width; }
	LayoutNumber(&hud, number, left, y, height, tint, m_whiteDigits);
}

const ImageTexture& HudImages::GetTitle() const
{
	return m_title;
}

const ImageTexture& HudImages::GetGood() const
{
	return m_good;
}

const ImageTexture& HudImages::GetStageClear() const
{
	return m_stageClear;
}

const ImageTexture& HudImages::GetGameOver() const
{
	return m_gameOver;
}

const ImageTexture& HudImages::GetClear() const
{
	return m_clear;
}

const ImageTexture& HudImages::GetReady() const
{
	return m_ready;
}

const ImageTexture& HudImages::GetHp() const
{
	return m_hp;
}

const ImageTexture& HudImages::GetStage() const
{
	return m_stage;
}

const ImageTexture& HudImages::GetScore() const
{
	return m_score;
}

const ImageTexture& HudImages::GetTutorial() const
{
	return m_tutorial;
}

XMFLOAT4 HudImages::ToWordTint(const XMFLOAT4& tint)
{
	return XMFLOAT4(tint.x * WORD_TINT_R, tint.y * WORD_TINT_G, tint.z * WORD_TINT_B, tint.w);
}

float HudImages::WidthAt(const ImageTexture& image, float height)
{
	if (image.height == 0)
	{
		return 0.0f;
	}
	return height * static_cast<float>(image.width) / static_cast<float>(image.height);
}

float HudImages::LayoutNumber(HudRenderer* hud, int number, float x, float y, float height, const XMFLOAT4& tint, const ImageTexture* digitImages) const
{
	// 数を1桁ずつに分ける。下の桁から取り出されるので、後で逆順に並べる
	constexpr int DECIMAL_BASE = 10;
	std::vector<int> digits;
	int remaining = (number < 0) ? 0 : number;
	do
	{
		digits.push_back(remaining % DECIMAL_BASE);
		remaining /= DECIMAL_BASE;
	} while (remaining > 0);

	const float overlap = height * DIGIT_OVERLAP_RATIO;
	float cursor = x;
	for (size_t i = digits.size(); i > 0; i--)
	{
		const ImageTexture& digit = digitImages[digits[i - 1]];
		const float width = WidthAt(digit, height);
		if (hud != nullptr)
		{
			hud->AddImage(digit, cursor, y, width, height, tint);
		}
		cursor += width - overlap;
	}

	// 最後の桁の後ろには、重ねる相手がいないので、引いたぶんを戻す
	return cursor - x + overlap;
}
