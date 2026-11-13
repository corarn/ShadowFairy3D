#include "scene/GameHud.h"
#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace
{
	const XMFLOAT4 WHITE(1.0f, 1.0f, 1.0f, 1.0f);
	const XMFLOAT4 SOFT_WHITE(0.85f, 0.85f, 0.85f, 1.0f);
	const XMFLOAT4 GOLD(1.0f, 0.72f, 0.22f, 1.0f);
	const XMFLOAT4 RED(1.0f, 0.16f, 0.10f, 1.0f);
	const XMFLOAT4 PANEL(0.01f, 0.012f, 0.02f, 0.72f);
	const XMFLOAT4 EMPTY_SEGMENT(0.08f, 0.08f, 0.10f, 0.85f);

	XMFLOAT4 WithAlpha(const XMFLOAT4& color, float alpha)
	{
		return XMFLOAT4(color.x, color.y, color.z, color.w * alpha);
	}

	// 強化の選択肢。並び順は UpgradeKind と同じにすること
	struct UpgradeLabel
	{
		const wchar_t* name;
		const wchar_t* description;
	};
	const UpgradeLabel UPGRADE_LABELS[Game::UPGRADE_CHOICE_COUNT] =
	{
		{ L"最大HP +3", L"受けられるダメージが増える" },
		{ L"移動 +15%", L"2体とも速く動ける" },
		{ L"リング +25%", L"リングが速く往復する" },
	};
}

void GameHud::Build(const Game& game, const Tutorial* tutorial, const Camera& camera, const HudImages& images, HudRenderer& hud,
	uint32_t screenWidth, uint32_t screenHeight)
{
	const float width = static_cast<float>(screenWidth);
	const float height = static_cast<float>(screenHeight);
	const float scale = height / REFERENCE_HEIGHT;
	const bool isTutorial = (tutorial != nullptr);

	// 強化を選んでいる間や演出中は、敵の HP バーを出さない（選択肢の文字と重なって読みにくいため）
	if (game.GetState() == GameState::Playing)
	{
		AddEnemyHpBars(game, camera, hud, width, height, scale);
		if (!isTutorial)
		{
			AddControlsHint(game, hud, width, height, scale);
		}
	}
	// 練習中は HP が減らないので、HP・ステージ・スコアは出さず、同じ場所に練習の説明を出す
	if (isTutorial)
	{
		AddTutorial(*tutorial, images, hud, width, height, scale);
		return;
	}
	AddStatus(game, images, hud, width, scale);

	switch (game.GetState())
	{
	case GameState::UpgradeChoice:
		AddUpgradeChoice(game, images, hud, width, height, scale);
		break;
	case GameState::Cleared:
		AddResult(game, images, hud, width, height, scale, true);
		break;
	case GameState::GameOver:
		AddResult(game, images, hud, width, height, scale, false);
		break;
	default:
		break;
	}
}

void GameHud::BuildTitle(const HudImages& images, HudRenderer& hud, uint32_t screenWidth, uint32_t screenHeight, float timeSec)
{
	const float width = static_cast<float>(screenWidth);
	const float height = static_cast<float>(screenHeight);
	const float scale = height / REFERENCE_HEIGHT;
	const float centerX = width / 2.0f;

	// 上のほうを少し暗くして、明るい空の上でも文字が読めるようにする
	hud.AddRect(0.0f, 0.0f, width, height * 0.50f, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.38f));
	hud.AddRect(0.0f, height * 0.50f, width, height * 0.06f, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.19f));

	images.AddWord(hud, images.GetTitle(), centerX, height * 0.045f, 150.0f * scale, WHITE, TextAlign::Center);
	hud.AddText(L"ふたりの妖精猫を同時にあやつり、往復するリングで敵をたおす", centerX, height * 0.26f, ToPixels(24.0f, scale), WHITE, TextAlign::Center);

	// 「押してね」の行は、ゆっくり明るくなったり暗くなったりさせて目を引く
	const float pulse = 0.70f + 0.30f * std::sin(timeSec * 3.0f);
	hud.AddText(L"Enter ／ ×：あそぶ", centerX, height * 0.345f, ToPixels(34.0f, scale), WithAlpha(WHITE, pulse), TextAlign::Center);
	hud.AddText(L"T ／ △：チュートリアル（はじめての人はこちら）", centerX, height * 0.415f, ToPixels(24.0f, scale), GOLD, TextAlign::Center);
	hud.AddText(L"Esc：おわる", centerX, height * 0.465f, ToPixels(18.0f, scale), SOFT_WHITE, TextAlign::Center);

	// 下の帯：操作の早見表
	const float bandHeight = 44.0f * scale;
	hud.AddRect(0.0f, height - bandHeight, width, bandHeight, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.55f));
	hud.AddText(L"1P（黒猫）：W A S D＋左 Shift ／ 左スティック＋L1　　　2P（白猫）：矢印キー＋右 Shift ／ 右スティック＋R1",
		centerX, height - bandHeight + 10.0f * scale, ToPixels(18.0f, scale), SOFT_WHITE, TextAlign::Center);
}

void GameHud::AddTutorial(const Tutorial& tutorial, const HudImages& images, HudRenderer& hud, float width, float height, float scale)
{
	// 手順ごとの説明。並び順は TutorialStep と同じにすること
	struct StepText
	{
		const wchar_t* instruction;
		const wchar_t* hint;
	};
	static const StepText STEP_TEXTS[] =
	{
		{ L"1P（黒猫）を W A S D か 左スティック で動かそう", L"まずは左手だけ。ゲージがいっぱいになるまで動かしてみよう" },
		{ L"2P（白猫）を 矢印キー か 右スティック で動かそう", L"こんどは右手だけ。カメラは、黒猫が左・白猫が右に見えるように回り込む" },
		{ L"2体で敵をはさんで、リングを当てよう", L"リングは、2体の間をいつも往復している。4回当てると倒せる" },
		{ L"赤い円は攻撃の予告。埋まる前に外へ逃げよう", L"逃げながら、リングを当てて倒そう（練習中は HP が減らない）" },
		{ L"遠い敵には弾。左 Shift / L1（1P）・右 Shift / R1（2P）", L"弾は、猫が向いているほうへ飛ぶ。リングでも倒せる" },
		{ L"準備完了！", L"Enter ／ ×：本番をはじめる　　　Esc ／ OPTIONS：タイトルへもどる" },
	};
	const int stepIndex = static_cast<int>(tutorial.GetStep());
	const StepText& stepText = STEP_TEXTS[stepIndex];
	const float centerX = width / 2.0f;

	const float panelWidth = 860.0f * scale;
	const float panelHeight = 132.0f * scale;
	const float top = 14.0f * scale;
	hud.AddRect(centerX - panelWidth / 2.0f, top, panelWidth, panelHeight, PANEL, 14.0f * scale);

	if (!tutorial.IsFinished())
	{
		images.AddLine(hud, &images.GetTutorial(), stepIndex + 1, Tutorial::STEP_COUNT, centerX, top + 4.0f * scale, 28.0f * scale, WHITE, TextAlign::Center);
	}
	if (tutorial.IsFinished())
	{
		images.AddWord(hud, images.GetReady(), centerX, top + 6.0f * scale, 70.0f * scale, WHITE, TextAlign::Center);
	}
	else
	{
		hud.AddText(stepText.instruction, centerX, top + 32.0f * scale, ToPixels(30.0f, scale), WHITE, TextAlign::Center);
	}
	hud.AddText(stepText.hint, centerX, top + 76.0f * scale, ToPixels(18.0f, scale), SOFT_WHITE, TextAlign::Center);

	// 進み具合のゲージ。できたら緑にして「できた！」と出す
	if (!tutorial.IsFinished())
	{
		const float barWidth = 520.0f * scale;
		const float barHeight = 10.0f * scale;
		const float barLeft = centerX - barWidth / 2.0f;
		const float barTop = top + 110.0f * scale;
		const XMFLOAT4 doneColor(0.35f, 1.0f, 0.45f, 1.0f);
		hud.AddRect(barLeft, barTop, barWidth, barHeight, EMPTY_SEGMENT, 5.0f * scale);
		hud.AddRect(barLeft, barTop, barWidth * tutorial.GetProgress(), barHeight, tutorial.IsShowingCleared() ? doneColor : GOLD, 5.0f * scale);
		if (tutorial.IsShowingCleared())
		{
			images.AddWord(hud, images.GetGood(), centerX, height * 0.33f, 150.0f * scale, WHITE, TextAlign::Center);
		}
	}

	hud.AddText(L"Esc：タイトルへ", width - MARGIN * scale, height - 40.0f * scale, ToPixels(17.0f, scale), SOFT_WHITE, TextAlign::Right);
}

void GameHud::AddStatus(const Game& game, const HudImages& images, HudRenderer& hud, float width, float scale)
{
	const float margin = MARGIN * scale;
	const float segmentWidth = HP_SEGMENT_WIDTH * scale;
	const float segmentHeight = HP_SEGMENT_HEIGHT * scale;
	const float segmentGap = HP_SEGMENT_GAP * scale;

	// 左上：HP。1マスが 1 ぶん。残りが少なくなると赤くする
	const int maxHp = game.GetPartyMaxHp();
	const int hp = game.GetPartyHp();
	const float labelWidth = 52.0f * scale;
	const float panelWidth = labelWidth + static_cast<float>(maxHp) * (segmentWidth + segmentGap) + 20.0f * scale;
	hud.AddRect(margin, margin, panelWidth, 40.0f * scale, PANEL, 10.0f * scale);
	images.AddWord(hud, images.GetHp(), margin + 8.0f * scale, margin + 3.0f * scale, 34.0f * scale, WHITE, TextAlign::Left);

	constexpr int LOW_HP_THRESHOLD = 3;
	const XMFLOAT4& filled = (hp <= LOW_HP_THRESHOLD) ? RED : GOLD;
	for (int i = 0; i < maxHp; i++)
	{
		const float x = margin + labelWidth + static_cast<float>(i) * (segmentWidth + segmentGap);
		hud.AddRect(x, margin + 12.0f * scale, segmentWidth, segmentHeight, (i < hp) ? filled : EMPTY_SEGMENT, 4.0f * scale);
	}

	// 明るい床の上でも文字が沈まないよう、ステージとスコアの後ろにも HP と同じ暗い板を敷く
	const float statusHeight = STATUS_TEXT_HEIGHT * scale;
	const float statusTop = margin - 2.0f * scale;
	const float platePadding = 14.0f * scale;
	const float plateHeight = 40.0f * scale;

	// 真ん中上：ステージ
	const int stage = std::min(game.GetStage(), Game::CLEAR_STAGE);
	const float stageWidth = images.MeasureLine(&images.GetStage(), stage, Game::CLEAR_STAGE, statusHeight);
	hud.AddRect((width - stageWidth) / 2.0f - platePadding, margin, stageWidth + platePadding * 2.0f, plateHeight, PANEL, 10.0f * scale);
	images.AddLine(hud, &images.GetStage(), stage, Game::CLEAR_STAGE, width / 2.0f, statusTop, statusHeight, WHITE, TextAlign::Center);

	// 右上：スコア
	const float scoreWidth = images.MeasureLine(&images.GetScore(), game.GetScore(), NO_NUMBER, statusHeight);
	hud.AddRect(width - margin - scoreWidth - platePadding, margin, scoreWidth + platePadding * 2.0f, plateHeight, PANEL, 10.0f * scale);
	images.AddLine(hud, &images.GetScore(), game.GetScore(), NO_NUMBER, width - margin, statusTop, statusHeight, WHITE, TextAlign::Right);
}

void GameHud::AddEnemyHpBars(const Game& game, const Camera& camera, HudRenderer& hud, float width, float height, float scale)
{
	const float barWidth = ENEMY_BAR_WIDTH * scale;
	const float barHeight = ENEMY_BAR_HEIGHT * scale;

	for (const Enemy& enemy : game.GetEnemies())
	{
		// 無傷の敵と、倒れかけの敵には出さない（画面がバーだらけになるのを防ぐ）
		const int maxHp = enemy.GetSpec().maxHp;
		if (enemy.IsDying() || enemy.GetHp() >= maxHp)
		{
			continue;
		}

		// 頭の少し上の点を、画面の位置に直す
		const Vec2 position = enemy.GetPosition();
		const XMFLOAT3 headTop(position.x, enemy.GetSpec().radius * 2.0f + 0.35f, position.y);
		XMFLOAT2 screen;
		if (!ProjectToScreen(camera, headTop, width, height, screen))
		{
			continue;
		}

		// 減っても元の長さが分かるよう、下地はいつも全部の幅で描く
		const float ratio = static_cast<float>(enemy.GetHp()) / static_cast<float>(maxHp);
		const float left = screen.x - barWidth / 2.0f;
		hud.AddRect(left - 2.0f, screen.y - 2.0f, barWidth + 4.0f, barHeight + 4.0f, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.65f), 4.0f * scale);
		hud.AddRect(left, screen.y, barWidth * ratio, barHeight, XMFLOAT4(1.0f - ratio * 0.8f, 0.25f + ratio * 0.65f, 0.12f, 0.95f), 3.0f * scale);
	}
}

void GameHud::AddControlsHint(const Game& game, HudRenderer& hud, float width, float height, float scale)
{
	// 最初のステージの始めだけ出して、だんだん消す
	const float elapsedSec = game.GetElapsedSec();
	if (game.GetStage() > 1 || elapsedSec >= CONTROLS_HINT_SEC)
	{
		return;
	}
	const float alpha = std::min((CONTROLS_HINT_SEC - elapsedSec) / 2.0f, 1.0f);

	const float panelWidth = 1010.0f * scale;
	const float panelHeight = 76.0f * scale;
	const float top = height - panelHeight - MARGIN * scale;
	hud.AddRect((width - panelWidth) / 2.0f, top, panelWidth, panelHeight, WithAlpha(PANEL, alpha), 12.0f * scale);
	hud.AddText(L"1P（黒猫）：W A S D / 左スティック・弾は左 Shift / L1　　2P（白猫）：矢印 / 右スティック・弾は右 Shift / R1",
		width / 2.0f, top + 10.0f * scale, ToPixels(18.0f, scale), WithAlpha(WHITE, alpha), TextAlign::Center);
	hud.AddText(L"2体の間を往復するリングを、敵に当てて倒そう",
		width / 2.0f, top + 40.0f * scale, ToPixels(18.0f, scale), WithAlpha(GOLD, alpha), TextAlign::Center);
}

void GameHud::AddUpgradeChoice(const Game& game, const HudImages& images, HudRenderer& hud, float width, float height, float scale)
{
	// 幕がすっと下りるように、少しずつ暗くする
	const float fade = std::min(game.GetStateElapsedSec() / 0.3f, 1.0f);
	hud.AddRect(0.0f, 0.0f, width, height, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.55f * fade));

	images.AddWord(hud, images.GetStageClear(), width / 2.0f, height * 0.14f, 110.0f * scale, WithAlpha(WHITE, fade), TextAlign::Center);
	hud.AddText(L"強化を1つ選ぶ（1 / 2 / 3 キー　または　□ / △ / ○）", width / 2.0f, height * 0.32f, ToPixels(24.0f, scale), WithAlpha(WHITE, fade), TextAlign::Center);

	const float cardWidth = 300.0f * scale;
	const float cardHeight = 170.0f * scale;
	const float cardGap = 30.0f * scale;
	const float totalWidth = cardWidth * Game::UPGRADE_CHOICE_COUNT + cardGap * (Game::UPGRADE_CHOICE_COUNT - 1);
	const float top = height * 0.44f;
	for (int i = 0; i < Game::UPGRADE_CHOICE_COUNT; i++)
	{
		const float left = (width - totalWidth) / 2.0f + static_cast<float>(i) * (cardWidth + cardGap);
		const float centerX = left + cardWidth / 2.0f;
		hud.AddRect(left - 2.0f, top - 2.0f, cardWidth + 4.0f, cardHeight + 4.0f, WithAlpha(GOLD, 0.55f * fade), 16.0f * scale);
		hud.AddRect(left, top, cardWidth, cardHeight, XMFLOAT4(0.02f, 0.025f, 0.04f, 0.94f * fade), 14.0f * scale);
		images.AddLine(hud, nullptr, i + 1, NO_NUMBER, centerX, top + 12.0f * scale, 50.0f * scale, WithAlpha(WHITE, fade), TextAlign::Center);
		hud.AddText(UPGRADE_LABELS[i].name, centerX, top + 78.0f * scale, ToPixels(28.0f, scale), WithAlpha(WHITE, fade), TextAlign::Center);
		hud.AddText(UPGRADE_LABELS[i].description, centerX, top + 124.0f * scale, ToPixels(17.0f, scale), WithAlpha(SOFT_WHITE, fade), TextAlign::Center);
	}
}

void GameHud::AddResult(const Game& game, const HudImages& images, HudRenderer& hud, float width, float height, float scale, bool isCleared)
{
	const float elapsedSec = game.GetStateElapsedSec();
	const float fade = std::min(elapsedSec / RESULT_FADE_SEC, 1.0f);
	hud.AddRect(0.0f, 0.0f, width, height, XMFLOAT4(0.0f, 0.0f, 0.01f, (isCleared ? 0.45f : 0.68f) * fade));

	// 画像は金色なので、ゲームオーバーのときだけ赤い色を掛ける。
	// 金色は緑の成分も強いので、緑と青をかなり絞らないと赤ではなくオレンジに見える
	const XMFLOAT4 gameOverTint(1.0f, 0.13f, 0.10f, 1.0f);
	images.AddWord(hud, isCleared ? images.GetClear() : images.GetGameOver(), width / 2.0f, height * 0.18f, 160.0f * scale,
		WithAlpha(isCleared ? WHITE : gameOverTint, fade), TextAlign::Center);
	images.AddLine(hud, &images.GetScore(), game.GetScore(), NO_NUMBER, width / 2.0f, height * 0.48f, 58.0f * scale, WithAlpha(WHITE, fade), TextAlign::Center);

	// 演出が落ち着いてから、操作の案内を出す（ルールの側も、この時間までは受け付けない）
	if (elapsedSec >= RETRY_HINT_DELAY_SEC)
	{
		hud.AddText(L"R / Enter / × でもう一度　　　Esc / OPTIONS：タイトルへ", width / 2.0f, height * 0.62f, ToPixels(24.0f, scale), SOFT_WHITE, TextAlign::Center);
	}
}

bool GameHud::ProjectToScreen(const Camera& camera, const XMFLOAT3& position, float width, float height, XMFLOAT2& screen)
{
	const XMVECTOR clip = XMVector4Transform(XMVectorSet(position.x, position.y, position.z, 1.0f), camera.GetViewMatrix() * camera.GetProjectionMatrix());
	const float w = XMVectorGetW(clip);
	if (w <= 0.0f)
	{
		return false;
	}

	// w で割ると画面の中が -1～1 になる。それをピクセルに直す（画面は下向きが＋なので、縦だけ逆にする）
	screen.x = (XMVectorGetX(clip) / w * 0.5f + 0.5f) * width;
	screen.y = (0.5f - XMVectorGetY(clip) / w * 0.5f) * height;
	return true;
}

int GameHud::ToPixels(float size, float scale)
{
	return static_cast<int>(size * scale + 0.5f);
}
