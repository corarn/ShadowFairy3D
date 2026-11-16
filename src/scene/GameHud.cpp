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

	XMFLOAT4 LerpColor(const XMFLOAT4& from, const XMFLOAT4& to, float amount)
	{
		return XMFLOAT4(from.x + (to.x - from.x) * amount, from.y + (to.y - from.y) * amount,
			from.z + (to.z - from.z) * amount, from.w + (to.w - from.w) * amount);
	}

	// 0～1 を、終わりぎわがゆっくりになる形に曲げる（出てくる動きを、すっと止めるため）
	float EaseOut(float amount)
	{
		const float clamped = std::clamp(amount, 0.0f, 1.0f);
		const float remaining = 1.0f - clamped;
		return 1.0f - remaining * remaining * remaining;
	}

	// --- 板の見た目（どの表示も、この調子にそろえる） ---
	// 板の色は、夜空に合わせた青みのある黒。ふちの線は、ロゴと同じ くすんだ金色
	const XMFLOAT4 PANEL_FILL(0.045f, 0.040f, 0.075f, 0.80f);
	const XMFLOAT4 PANEL_BORDER(0.86f, 0.70f, 0.40f, 0.55f);
	const XMFLOAT4 PANEL_BORDER_STRONG(1.0f, 0.80f, 0.38f, 1.0f);
	const XMFLOAT4 PANEL_BORDER_DANGER(1.0f, 0.42f, 0.16f, 0.95f);
	const XMFLOAT4 SLOT_COLOR(0.015f, 0.012f, 0.03f, 0.90f);
	constexpr float PANEL_RADIUS = 8.0f;
	constexpr float PANEL_BORDER_PX = 1.5f;
	constexpr float PANEL_SHADOW_PX = 10.0f;

	// 飾りの板を、倍率と濃さに合わせて描く
	void AddStyledPanel(HudRenderer& hud, float x, float y, float width, float height, float scale, float alpha,
		const XMFLOAT4& border = PANEL_BORDER, const XMFLOAT4& fill = PANEL_FILL)
	{
		hud.AddPanel(x, y, width, height, WithAlpha(fill, alpha), WithAlpha(border, alpha),
			PANEL_RADIUS * scale, std::max(PANEL_BORDER_PX * scale, 1.0f), PANEL_SHADOW_PX * scale);
	}

	// 画面の下の帯（操作の早見表を置く）。上のふちに、細い金色の線を引いて、板と同じ調子にする
	void AddBottomBand(HudRenderer& hud, float width, float height, float bandHeight, float scale)
	{
		const float lineThickness = std::max(1.0f * scale, 1.0f);
		hud.AddRect(0.0f, height - bandHeight, width, bandHeight, XMFLOAT4(0.02f, 0.015f, 0.04f, 0.70f));
		hud.AddRect(0.0f, height - bandHeight, width, lineThickness, WithAlpha(PANEL_BORDER, 0.8f));
	}

	// 見出しの両わきに置く、細い線とひし形の飾り（「ここからが一つのまとまり」と分かるように）
	void AddHeadingOrnament(HudRenderer& hud, float centerX, float centerY, float halfGap, float lineLength, float scale, const XMFLOAT4& color)
	{
		const float diamondSize = 9.0f * scale;
		const float lineThickness = std::max(1.5f * scale, 1.0f);
		const XMFLOAT4 noBorder(0.0f, 0.0f, 0.0f, 0.0f);
		for (const float side : { -1.0f, 1.0f })
		{
			const float diamondX = centerX + side * halfGap;
			hud.AddDiamond(diamondX, centerY, diamondSize, diamondSize, color, noBorder, 0.0f);
			const float lineLeft = (side < 0.0f) ? diamondX - diamondSize - lineLength : diamondX + diamondSize;
			hud.AddRect(lineLeft, centerY - lineThickness / 2.0f, lineLength, lineThickness, WithAlpha(color, 0.6f));
		}
	}

	// 強化の選択肢。並び順は UpgradeKind と同じにすること
	struct UpgradeLabel
	{
		const wchar_t* name;
		const wchar_t* description;
	};
	const UpgradeLabel UPGRADE_LABELS[Game::UPGRADE_KIND_COUNT] =
	{
		{ L"最大HP +3", L"受けられるダメージが増える" },
		{ L"移動 +15%", L"2体とも速く動ける" },
		{ L"リング速度 +25%", L"リングが速く往復する" },
		{ L"リング拡大 +35%", L"リングが大きくなり、当てやすい" },
		{ L"雷", L"近くの敵に、自動で雷が落ちる" },
		{ L"衝撃波", L"リングが猫に届くたび、まわりの敵を攻撃" },
	};

	// 強化の選択画面の文字と大きさ。起動時に先に作っておく（Prewarm）ので、出す所と同じものを使えるよう、ここにまとめてある
	const wchar_t* const UPGRADE_TITLE_TEXT = L"強化を1つ選ぼう";
	const wchar_t* const UPGRADE_HINT_TEXT = L"← →（A / D ・十字キー・スティック）：えらぶ　　　Enter / ×：決定";
	const wchar_t* const UPGRADE_NEW_TEXT = L"NEW";
	const wchar_t* const UPGRADE_CURSOR_TEXT = L"▼";
	constexpr float UPGRADE_TITLE_SIZE = 24.0f;
	constexpr float UPGRADE_HINT_SIZE = 20.0f;
	constexpr float UPGRADE_LEVEL_SIZE = 20.0f;
	constexpr float UPGRADE_NAME_SIZE = 30.0f;
	constexpr float UPGRADE_DESCRIPTION_SIZE = 17.0f;
	constexpr float UPGRADE_CURSOR_SIZE = 26.0f;

	// --- 敵の紹介（初めて出てくる種類に、カメラが寄ったときに出す）。並び順は EnemyKind と同じにすること ---
	struct EnemyCaption
	{
		const wchar_t* name;
		const wchar_t* description;
	};
	const EnemyCaption ENEMY_CAPTIONS[] =
	{
		{ L"スライム", L"近づいてきて、足元に赤い円を出す" },
		{ L"タンクスライム", L"大きくてかたい。赤い円も広い" },
		{ L"シュータースライム", L"はなれた所から弾を撃ってくる" },
		{ L"タレットスライム", L"動かずに、猫の足元をねらう" },
	};
	constexpr float CAPTION_NAME_SIZE = 36.0f;
	constexpr float CAPTION_DESCRIPTION_SIZE = 22.0f;

	// --- 難しさ（並び順は Difficulty と同じにすること） ---
	struct DifficultyText
	{
		const wchar_t* name;
		const wchar_t* description;
	};
	const DifficultyText DIFFICULTY_TEXTS[static_cast<int>(Difficulty::Count)] =
	{
		{ L"やさしい", L"予告がゆっくり ・ 敵は少なめ ・ HP 12" },
		{ L"ふつう", L"標準の難しさ ・ HP 10" },
		{ L"むずかしい", L"予告が速い ・ 敵が多く、混ざって出る ・ HP 8" },
	};

	// --- 控室 ---
	const wchar_t* const LOBBY_TITLE_TEXT = L"ひかえの庭";
	const wchar_t* const LOBBY_GUIDE_TEXT = L"ふたりで奥のポータルの前に立つと、戦いが始まる";
	const wchar_t* const LOBBY_ONE_MORE_TEXT = L"もうひとりも、円の中へ！";
	const wchar_t* const LOBBY_DEPART_TEXT = L"出発！";
	const wchar_t* const LOBBY_BACK_TEXT = L"Esc ／ OPTIONS：タイトルへ";

	// --- 合体 ---
	const wchar_t* const FUSION_LABEL_TEXT = L"合体";
	const wchar_t* const FUSION_READY_TEXT = L"△ / Space で 合体！";
	const wchar_t* const FUSION_ACTIVE_TEXT = L"合体中";
	constexpr float FUSION_LABEL_SIZE = 20.0f;
	constexpr float FUSION_READY_SIZE = 28.0f;

	// --- ボス戦 ---
	const wchar_t* const BOSS_NAME_TEXT = L"おおネズミ王";
	const wchar_t* const BOSS_INTRO_TEXT = L"おおネズミ王が あらわれた！";
	const wchar_t* const BOSS_BREAK_TEXT = L"ブレイク！　今がチャンス";
	const wchar_t* const BOSS_RETRY_TEXT = L"R / Enter / × でボス戦をもう一度　　　Esc / OPTIONS：タイトルへ";
	constexpr float BOSS_NAME_SIZE = 20.0f;
	constexpr float BOSS_CAST_SIZE = 22.0f;
	constexpr float BOSS_HINT_SIZE = 26.0f;
	constexpr float BOSS_BANNER_SIZE = 40.0f;

	// 攻撃の名前と、ギミックの案内。並び順は BossAttack と同じにすること。案内が無い攻撃は nullptr
	struct BossAttackText
	{
		const wchar_t* name;
		const wchar_t* hint;
	};
	const BossAttackText BOSS_ATTACK_TEXTS[static_cast<int>(BossAttack::Count)] =
	{
		{ L"", nullptr },
		{ L"ねずみパンチ", nullptr },
		{ L"かみつき", nullptr },
		{ L"しっぽなぎ払い", nullptr },
		{ L"右うでなぎ払い", nullptr },
		{ L"左うでなぎ払い", nullptr },
		{ L"のしかかり", nullptr },
		{ L"大声の輪", nullptr },
		{ L"とっしん", nullptr },
		{ L"チーズの雨", nullptr },
		{ L"あつまれの術", L"ふたりで同じ円に入れ！" },
		{ L"ちらばれの術", L"はなれろ！" },
		{ L"色あわせの術", L"自分の色の円に入れ！（黒猫＝紫　白猫＝水色）" },
		{ L"ため咆哮", nullptr },
	};

	std::wstring MakeBarrierText(int remaining)
	{
		return L"リングを当てて止めろ！　あと " + std::to_wstring(remaining) + L" 回";
	}

	std::wstring MakeLevelText(int level)
	{
		return L"Lv " + std::to_wstring(level) + L" → " + std::to_wstring(level + 1);
	}
}

void GameHud::Build(const Game& game, const Tutorial* tutorial, const GameView& view, const Camera& camera, const HudImages& images, HudRenderer& hud,
	uint32_t screenWidth, uint32_t screenHeight)
{
	const float width = static_cast<float>(screenWidth);
	const float height = static_cast<float>(screenHeight);
	const float scale = height / REFERENCE_HEIGHT;
	const bool isTutorial = (tutorial != nullptr);

	// 敵の紹介の帯と、命中の数字は、ほかの表示の下に敷く（HP などを隠さないように、先に描く）
	AddCutscene(view, hud, width, height, scale);
	AddHitPopups(view, camera, images, hud, width, height, scale);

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
		AddHurtFlash(view, hud, width, height);
		return;
	}
	AddStatus(game, images, hud, width, scale, view.GetImpact().GetHurtFlash());
	if (game.GetState() == GameState::Playing)
	{
		AddBossStatus(game, hud, width, height, scale);
		AddFusionGauge(game, hud, width, height, scale);
	}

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
	AddHurtFlash(view, hud, width, height);
}

// 敵の紹介：映画のように上下へ黒い帯を出し、下に敵の名前と特徴を出す
void GameHud::AddCutscene(const GameView& view, HudRenderer& hud, float width, float height, float scale)
{
	const float amount = view.GetCutsceneAmount();
	if (amount <= 0.0f)
	{
		return;
	}
	const float barHeight = height * CUTSCENE_BAR_RATIO * amount;
	const XMFLOAT4 black(0.0f, 0.0f, 0.0f, 1.0f);
	hud.AddRect(0.0f, 0.0f, width, barHeight, black);
	hud.AddRect(0.0f, height - barHeight, width, barHeight, black);

	// 名前は、カメラが半分以上寄ってから出す（寄っている途中で出すと、何の名前か分からない）
	const int kind = view.GetCutsceneCaptionKind();
	constexpr int CAPTION_COUNT = static_cast<int>(sizeof(ENEMY_CAPTIONS) / sizeof(ENEMY_CAPTIONS[0]));
	constexpr float CAPTION_START_AMOUNT = 0.5f;
	if (kind < 0 || kind >= CAPTION_COUNT || amount <= CAPTION_START_AMOUNT)
	{
		return;
	}
	const float alpha = (amount - CAPTION_START_AMOUNT) / (1.0f - CAPTION_START_AMOUNT);
	const float centerX = width / 2.0f;
	const float top = height * 0.70f;
	const float plateWidth = 620.0f * scale;
	AddStyledPanel(hud, centerX - plateWidth / 2.0f, top - 10.0f * scale, plateWidth, 100.0f * scale, scale, alpha);
	hud.AddText(ENEMY_CAPTIONS[kind].name, centerX, top, ToPixels(CAPTION_NAME_SIZE, scale), WithAlpha(GOLD, alpha), TextAlign::Center);
	hud.AddText(ENEMY_CAPTIONS[kind].description, centerX, top + 52.0f * scale, ToPixels(CAPTION_DESCRIPTION_SIZE, scale), WithAlpha(WHITE, alpha), TextAlign::Center);
}

// 命中の数字：当てた敵の頭の上に、与えたダメージ（倒したときは得点）を飛び出させる
void GameHud::AddHitPopups(const GameView& view, const Camera& camera, const HudImages& images, HudRenderer& hud, float width, float height, float scale)
{
	for (const HitPopup& popup : view.GetImpact().GetPopups())
	{
		XMFLOAT2 screen;
		if (!ProjectToScreen(camera, popup.position, width, height, screen))
		{
			continue;
		}

		// 出た瞬間だけ大きくして「ぽん」と弾ませ、最後の 4 割の時間で消す
		const float pop = 1.0f + 0.7f * std::max(1.0f - popup.ageSec / POPUP_POP_SEC, 0.0f);
		const float progress = popup.ageSec / popup.lifeSec;
		constexpr float FADE_START = 0.6f;
		const float alpha = (progress < FADE_START) ? 1.0f : 1.0f - (progress - FADE_START) / (1.0f - FADE_START);
		const float textHeight = POPUP_TEXT_HEIGHT * scale * popup.sizeScale * pop;
		const float top = screen.y - textHeight / 2.0f;

		// 明るい床の上でも読めるように、少しずらしたやわらかい影を先に描き、数字そのものには暗いふち取りを付ける
		const float shadowOffset = 3.0f * scale;
		images.AddLine(hud, nullptr, popup.value, NO_NUMBER, screen.x + shadowOffset, top + shadowOffset, textHeight,
			XMFLOAT4(0.0f, 0.0f, 0.0f, 0.55f * alpha), TextAlign::Center);
		hud.SetImageOutline(POPUP_OUTLINE_PX * scale * popup.sizeScale, XMFLOAT4(0.05f, 0.02f, 0.06f, 0.9f));
		images.AddLine(hud, nullptr, popup.value, NO_NUMBER, screen.x, top, textHeight,
			XMFLOAT4(popup.tint.x, popup.tint.y, popup.tint.z, alpha), TextAlign::Center);
		hud.SetImageOutline(0.0f, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));
	}
}

// 攻撃を食らった瞬間に、画面ぜんたいを一瞬赤くする（どこを見ていても「食らった」と分かるように）
void GameHud::AddHurtFlash(const GameView& view, HudRenderer& hud, float width, float height)
{
	const float flash = view.GetImpact().GetHurtFlash();
	if (flash > 0.0f)
	{
		constexpr float MAX_ALPHA = 0.30f;
		hud.AddRect(0.0f, 0.0f, width, height, XMFLOAT4(0.9f, 0.04f, 0.02f, MAX_ALPHA * flash * flash));
	}
}

void GameHud::Prewarm(HudRenderer& hud, uint32_t screenHeight)
{
	const float scale = static_cast<float>(screenHeight) / REFERENCE_HEIGHT;
	hud.PrepareText(UPGRADE_TITLE_TEXT, ToPixels(UPGRADE_TITLE_SIZE, scale));
	hud.PrepareText(UPGRADE_HINT_TEXT, ToPixels(UPGRADE_HINT_SIZE, scale));
	hud.PrepareText(UPGRADE_NEW_TEXT, ToPixels(UPGRADE_LEVEL_SIZE, scale));
	hud.PrepareText(UPGRADE_CURSOR_TEXT, ToPixels(UPGRADE_CURSOR_SIZE, scale));
	for (const UpgradeLabel& label : UPGRADE_LABELS)
	{
		hud.PrepareText(label.name, ToPixels(UPGRADE_NAME_SIZE, scale));
		hud.PrepareText(label.description, ToPixels(UPGRADE_DESCRIPTION_SIZE, scale));
	}

	for (const EnemyCaption& caption : ENEMY_CAPTIONS)
	{
		hud.PrepareText(caption.name, ToPixels(CAPTION_NAME_SIZE, scale));
		hud.PrepareText(caption.description, ToPixels(CAPTION_DESCRIPTION_SIZE, scale));
	}

	hud.PrepareText(FUSION_LABEL_TEXT, ToPixels(FUSION_LABEL_SIZE, scale));
	hud.PrepareText(FUSION_ACTIVE_TEXT, ToPixels(FUSION_LABEL_SIZE, scale));
	hud.PrepareText(FUSION_READY_TEXT, ToPixels(FUSION_READY_SIZE, scale));

	// ボス戦の文字。攻撃の名前は、予備動作が始まった瞬間に出すので、作るのが遅れると最初の1フレームが遅くなる
	hud.PrepareText(BOSS_NAME_TEXT, ToPixels(BOSS_NAME_SIZE, scale));
	hud.PrepareText(BOSS_INTRO_TEXT, ToPixels(BOSS_BANNER_SIZE, scale));
	hud.PrepareText(BOSS_BREAK_TEXT, ToPixels(BOSS_BANNER_SIZE, scale));
	hud.PrepareText(BOSS_RETRY_TEXT, ToPixels(24.0f, scale));
	for (const BossAttackText& text : BOSS_ATTACK_TEXTS)
	{
		hud.PrepareText(text.name, ToPixels(BOSS_CAST_SIZE, scale));
		if (text.hint != nullptr)
		{
			hud.PrepareText(text.hint, ToPixels(BOSS_HINT_SIZE, scale));
		}
	}
	for (int remaining = 1; remaining <= Boss::MAX_BARRIER_HIT_COUNT; remaining++)
	{
		hud.PrepareText(MakeBarrierText(remaining), ToPixels(BOSS_HINT_SIZE, scale));
	}

	// 「Lv 1 → 2」のような段階の表示。ステージは 5 までなので、選べる回数ぶんだけ用意すれば足りる
	for (int level = 1; level < Game::CLEAR_STAGE; level++)
	{
		hud.PrepareText(MakeLevelText(level), ToPixels(UPGRADE_LEVEL_SIZE, scale));
	}
}

void GameHud::BuildLobby(const Lobby& lobby, HudRenderer& hud, uint32_t screenWidth, uint32_t screenHeight, float timeSec, Difficulty difficulty)
{
	const float width = static_cast<float>(screenWidth);
	const float height = static_cast<float>(screenHeight);
	const float scale = height / REFERENCE_HEIGHT;
	const float centerX = width / 2.0f;

	// 上の真ん中：部屋の名前と、何をすればよいか
	const float panelWidth = 640.0f * scale;
	const float top = 14.0f * scale;
	AddStyledPanel(hud, centerX - panelWidth / 2.0f, top, panelWidth, 84.0f * scale, scale, 1.0f);
	AddHeadingOrnament(hud, centerX, top + 25.0f * scale, 92.0f * scale, 60.0f * scale, scale, GOLD);
	hud.AddText(LOBBY_TITLE_TEXT, centerX, top + 8.0f * scale, ToPixels(28.0f, scale), GOLD, TextAlign::Center);
	hud.AddText(LOBBY_GUIDE_TEXT, centerX, top + 48.0f * scale, ToPixels(19.0f, scale), WHITE, TextAlign::Center);

	// 左上：選んだ難しさ
	const std::wstring difficultyText = std::wstring(L"むずかしさ：") + DIFFICULTY_TEXTS[static_cast<int>(difficulty)].name;
	AddStyledPanel(hud, MARGIN * scale, top, 230.0f * scale, 38.0f * scale, scale, 1.0f);
	hud.AddText(difficultyText, MARGIN * scale + 14.0f * scale, top + 8.0f * scale, ToPixels(18.0f, scale), SOFT_WHITE, TextAlign::Left);

	// 1体だけ円に入っているときは、もう1体を呼ぶ。2体そろったら、出発までの進み具合を棒で出す
	const float bannerY = height * 0.74f;
	const float pulse = 0.75f + 0.25f * std::sin(timeSec * 8.0f);
	const float plateWidth = 420.0f * scale;
	if (lobby.GetPlayersInPortal() == 1)
	{
		AddStyledPanel(hud, centerX - plateWidth / 2.0f, bannerY - 8.0f * scale, plateWidth, 48.0f * scale, scale, 1.0f);
		hud.AddText(LOBBY_ONE_MORE_TEXT, centerX, bannerY, ToPixels(26.0f, scale), WithAlpha(WHITE, pulse), TextAlign::Center);
	}
	else if (lobby.GetPortalProgress() > 0.0f)
	{
		const float barWidth = 360.0f * scale;
		const float barTop = bannerY + 42.0f * scale;
		AddStyledPanel(hud, centerX - plateWidth / 2.0f, bannerY - 8.0f * scale, plateWidth, 70.0f * scale, scale, 1.0f, PANEL_BORDER_STRONG);
		hud.AddText(LOBBY_DEPART_TEXT, centerX, bannerY, ToPixels(28.0f, scale), GOLD, TextAlign::Center);
		hud.AddRect(centerX - barWidth / 2.0f, barTop, barWidth, 10.0f * scale, SLOT_COLOR, 5.0f * scale);
		hud.AddBar(centerX - barWidth / 2.0f, barTop, barWidth * lobby.GetPortalProgress(), 10.0f * scale, XMFLOAT4(0.72f, 0.45f, 1.0f, 1.0f), 5.0f * scale);
	}

	// 下の帯：操作の早見表
	const float bandHeight = 44.0f * scale;
	AddBottomBand(hud, width, height, bandHeight, scale);
	hud.AddText(L"1P（黒猫）：W A S D ／ 左スティック　　　2P（白猫）：矢印キー ／ 右スティック",
		centerX, height - bandHeight + 10.0f * scale, ToPixels(18.0f, scale), SOFT_WHITE, TextAlign::Center);
	hud.AddText(LOBBY_BACK_TEXT, width - MARGIN * scale, height - bandHeight + 11.0f * scale, ToPixels(16.0f, scale), SOFT_WHITE, TextAlign::Right);
}

void GameHud::BuildTitle(const HudImages& images, HudRenderer& hud, uint32_t screenWidth, uint32_t screenHeight, float timeSec, Difficulty difficulty)
{
	const float width = static_cast<float>(screenWidth);
	const float height = static_cast<float>(screenHeight);
	const float scale = height / REFERENCE_HEIGHT;
	const float centerX = width / 2.0f;

	// 上のほうを少し暗くして、明るい空の上でも文字が読めるようにする
	hud.AddRect(0.0f, 0.0f, width, height * 0.56f, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.38f));
	hud.AddRect(0.0f, height * 0.56f, width, height * 0.06f, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.19f));

	// 画面を開いた直後は、ロゴと項目を少し下からふわっと出す
	const float appear = EaseOut(timeSec / TITLE_APPEAR_SEC);
	const float rise = (1.0f - appear) * 18.0f * scale;

	// ロゴ：暗いふち取りで、明るい月や空の上でも形がくっきり見えるようにする
	hud.SetImageOutline(3.0f * scale, XMFLOAT4(0.06f, 0.03f, 0.10f, 0.75f));
	images.AddWord(hud, images.GetTitle(), centerX, height * 0.045f + rise, 150.0f * scale, WithAlpha(WHITE, appear), TextAlign::Center);
	hud.SetImageOutline(0.0f, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));
	const float subtitleY = height * 0.258f + rise;
	AddHeadingOrnament(hud, centerX, subtitleY + 16.0f * scale, 318.0f * scale, 70.0f * scale, scale, WithAlpha(GOLD, appear));
	hud.AddText(L"ふたりの妖精猫を同時にあやつり、往復するリングで敵をたおす", centerX, subtitleY, ToPixels(22.0f, scale), WithAlpha(WHITE, appear), TextAlign::Center);

	// 「押してね」の行は、金色のふちの板に入れて、ゆっくり明るくなったり暗くなったりさせて目を引く
	const float pulse = 0.70f + 0.30f * std::sin(timeSec * 3.0f);
	const float playTop = height * 0.300f + rise;
	const float playWidth = 300.0f * scale;
	const float playHeight = 50.0f * scale;
	AddStyledPanel(hud, centerX - playWidth / 2.0f, playTop, playWidth, playHeight, scale, appear,
		WithAlpha(PANEL_BORDER_STRONG, pulse), XMFLOAT4(0.10f, 0.075f, 0.05f, 0.86f));
	hud.AddText(L"Enter ／ ×：あそぶ", centerX, playTop + 4.0f * scale, ToPixels(32.0f, scale), WithAlpha(WHITE, appear), TextAlign::Center);

	// 難しさ：3つを横に並べ、選んでいるものだけ金色の板にする（今どれかが、ひと目で分かるように）。
	// 左右で選ぶ。選べる向きにだけ、三角を出す
	const int difficultyIndex = static_cast<int>(difficulty);
	const int difficultyCount = static_cast<int>(Difficulty::Count);
	const DifficultyText& difficultyText = DIFFICULTY_TEXTS[difficultyIndex];
	const float labelY = height * 0.385f + rise;
	hud.AddText(L"むずかしさ", centerX, labelY, ToPixels(15.0f, scale), WithAlpha(GOLD, appear * 0.9f), TextAlign::Center);
	const float tabWidth = 120.0f * scale;
	const float tabHeight = 34.0f * scale;
	const float tabGap = 10.0f * scale;
	const float tabsWidth = tabWidth * static_cast<float>(difficultyCount) + tabGap * static_cast<float>(difficultyCount - 1);
	const float tabTop = labelY + 24.0f * scale;
	for (int i = 0; i < difficultyCount; i++)
	{
		const bool isSelected = (i == difficultyIndex);
		const float tabLeft = centerX - tabsWidth / 2.0f + static_cast<float>(i) * (tabWidth + tabGap);
		if (isSelected)
		{
			AddStyledPanel(hud, tabLeft, tabTop, tabWidth, tabHeight, scale, appear, PANEL_BORDER_STRONG, XMFLOAT4(0.42f, 0.30f, 0.10f, 0.92f));
		}
		else
		{
			AddStyledPanel(hud, tabLeft, tabTop, tabWidth, tabHeight, scale, appear * 0.85f, WithAlpha(PANEL_BORDER, 0.6f));
		}
		hud.AddText(DIFFICULTY_TEXTS[i].name, tabLeft + tabWidth / 2.0f, tabTop + 4.0f * scale, ToPixels(19.0f, scale),
			WithAlpha(isSelected ? WHITE : SOFT_WHITE, appear * (isSelected ? 1.0f : 0.6f)), TextAlign::Center);
	}
	const float arrowY = tabTop + 3.0f * scale;
	const float arrowOffset = tabsWidth / 2.0f + 26.0f * scale;
	if (difficultyIndex > 0)
	{
		hud.AddText(L"◀", centerX - arrowOffset, arrowY, ToPixels(22.0f, scale), WithAlpha(GOLD, pulse * appear), TextAlign::Center);
	}
	if (difficultyIndex < difficultyCount - 1)
	{
		hud.AddText(L"▶", centerX + arrowOffset, arrowY, ToPixels(22.0f, scale), WithAlpha(GOLD, pulse * appear), TextAlign::Center);
	}
	hud.AddText(difficultyText.description, centerX, tabTop + tabHeight + 6.0f * scale, ToPixels(17.0f, scale), WithAlpha(WHITE, appear), TextAlign::Center);
	hud.AddText(L"← → ／ 十字キー：むずかしさを変える", centerX, tabTop + tabHeight + 30.0f * scale, ToPixels(14.0f, scale), WithAlpha(SOFT_WHITE, appear * 0.85f), TextAlign::Center);

	hud.AddText(L"T ／ △：チュートリアル（はじめての人はこちら）", centerX, height * 0.535f + rise, ToPixels(20.0f, scale), WithAlpha(GOLD, appear), TextAlign::Center);
	hud.AddText(L"Esc：おわる", centerX, height * 0.574f + rise, ToPixels(15.0f, scale), WithAlpha(SOFT_WHITE, appear), TextAlign::Center);

	// 下の帯：操作の早見表
	const float bandHeight = 44.0f * scale;
	AddBottomBand(hud, width, height, bandHeight, scale);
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
		{ L"遠い敵には弾。左 Shift / L1（1P）・右 Shift / R1（2P）", L"弾は、いちばん近い敵へ自動で飛ぶ（足元の三角が狙っている向き）。リングでも倒せる" },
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

void GameHud::AddStatus(const Game& game, const HudImages& images, HudRenderer& hud, float width, float scale, float hurtFlash)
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

	// 食らった瞬間は、HP の板を横にゆらして、赤いふちを光らせる（減ったことに目が行くように）
	const float hpLeft = margin + std::sin(hurtFlash * 28.0f) * 8.0f * scale * hurtFlash;
	if (hurtFlash > 0.0f)
	{
		const float border = 4.0f * scale;
		hud.AddRect(hpLeft - border, margin - border, panelWidth + border * 2.0f, 40.0f * scale + border * 2.0f, WithAlpha(RED, hurtFlash), 13.0f * scale);
	}
	hud.AddRect(hpLeft, margin, panelWidth, 40.0f * scale, PANEL, 10.0f * scale);
	images.AddWord(hud, images.GetHp(), hpLeft + 8.0f * scale, margin + 3.0f * scale, 34.0f * scale, WHITE, TextAlign::Left);

	constexpr int LOW_HP_THRESHOLD = 3;
	const XMFLOAT4& filled = (hp <= LOW_HP_THRESHOLD) ? RED : GOLD;
	for (int i = 0; i < maxHp; i++)
	{
		const float x = hpLeft + labelWidth + static_cast<float>(i) * (segmentWidth + segmentGap);
		hud.AddRect(x, margin + 12.0f * scale, segmentWidth, segmentHeight, (i < hp) ? filled : EMPTY_SEGMENT, 4.0f * scale);
	}

	// 明るい床の上でも文字が沈まないよう、ステージとスコアの後ろにも HP と同じ暗い板を敷く
	const float statusHeight = STATUS_TEXT_HEIGHT * scale;
	const float statusTop = margin - 2.0f * scale;
	const float platePadding = 14.0f * scale;
	const float plateHeight = 40.0f * scale;

	// 真ん中上：ステージ。ボス戦では、同じ場所にボスの HP を出すので、こちらは出さない
	if (!game.IsBossStage())
	{
		const int stage = std::min(game.GetStage(), Game::CLEAR_STAGE);
		const float stageWidth = images.MeasureLine(&images.GetStage(), stage, Game::CLEAR_STAGE, statusHeight);
		hud.AddRect((width - stageWidth) / 2.0f - platePadding, margin, stageWidth + platePadding * 2.0f, plateHeight, PANEL, 10.0f * scale);
		images.AddLine(hud, &images.GetStage(), stage, Game::CLEAR_STAGE, width / 2.0f, statusTop, statusHeight, WHITE, TextAlign::Center);
	}

	// 右上：スコア
	const float scoreWidth = images.MeasureLine(&images.GetScore(), game.GetScore(), NO_NUMBER, statusHeight);
	hud.AddRect(width - margin - scoreWidth - platePadding, margin, scoreWidth + platePadding * 2.0f, plateHeight, PANEL, 10.0f * scale);
	images.AddLine(hud, &images.GetScore(), game.GetScore(), NO_NUMBER, width - margin, statusTop, statusHeight, WHITE, TextAlign::Right);
}

// ボス戦の表示。MMORPG のボス戦と同じように、名前と HP を画面の上に、今ためている攻撃の名前と進み具合をその下に出す。
// 攻撃の名前が見えるので、何度か戦えば「この名前のときはこう動く」と覚えられる
void GameHud::AddBossStatus(const Game& game, HudRenderer& hud, float width, float height, float scale)
{
	const Boss& boss = game.GetBoss();
	const Enemy* body = game.GetBossEnemy();
	if (!boss.IsActive() || body == nullptr)
	{
		return;
	}
	const float centerX = width / 2.0f;
	const float margin = MARGIN * scale;

	// 名前と HP
	const float barWidth = BOSS_BAR_WIDTH * scale;
	const float barHeight = 16.0f * scale;
	const float barLeft = centerX - barWidth / 2.0f;
	const float barTop = margin + 24.0f * scale;
	const float ratio = static_cast<float>(body->GetHp()) / static_cast<float>(body->GetMaxHp());
	hud.AddRect(barLeft - 14.0f * scale, margin - 6.0f * scale, barWidth + 28.0f * scale, 56.0f * scale, PANEL, 10.0f * scale);
	hud.AddText(BOSS_NAME_TEXT, centerX, margin - 4.0f * scale, ToPixels(BOSS_NAME_SIZE, scale), WHITE, TextAlign::Center);
	hud.AddRect(barLeft, barTop, barWidth, barHeight, EMPTY_SEGMENT, 5.0f * scale);
	hud.AddRect(barLeft, barTop, barWidth * ratio, barHeight, XMFLOAT4(0.95f, 0.22f, 0.14f, 1.0f), 5.0f * scale);

	// 段階が変わる所（ここまで減らすと「ため咆哮」が来る）に、目印の線を入れる
	for (const float phaseRatio : Boss::PHASE_HP_RATIOS)
	{
		hud.AddRect(barLeft + barWidth * phaseRatio - 1.0f * scale, barTop - 3.0f * scale, 2.0f * scale, barHeight + 6.0f * scale, WithAlpha(WHITE, 0.85f));
	}

	const float progress = boss.GetStateProgress();
	const float bannerY = height * 0.27f;
	switch (boss.GetState())
	{
	case BossState::Intro:
		// 着地してから名前を出す
		if (progress >= Boss::INTRO_LANDING_RATIO)
		{
			hud.AddText(BOSS_INTRO_TEXT, centerX, bannerY, ToPixels(BOSS_BANNER_SIZE, scale), GOLD, TextAlign::Center);
		}
		break;

	case BossState::Casting:
	{
		// 詠唱バー：攻撃の名前と、出るまでの進み具合
		const BossAttackText& text = BOSS_ATTACK_TEXTS[static_cast<int>(boss.GetAttack())];
		const float castWidth = BOSS_CAST_BAR_WIDTH * scale;
		const float castLeft = centerX - castWidth / 2.0f;
		const float castTop = barTop + 34.0f * scale;
		hud.AddRect(castLeft - 12.0f * scale, castTop, castWidth + 24.0f * scale, 50.0f * scale, PANEL, 10.0f * scale);
		hud.AddText(text.name, centerX, castTop + 2.0f * scale, ToPixels(BOSS_CAST_SIZE, scale), GOLD, TextAlign::Center);
		hud.AddRect(castLeft, castTop + 34.0f * scale, castWidth, 8.0f * scale, EMPTY_SEGMENT, 4.0f * scale);
		hud.AddRect(castLeft, castTop + 34.0f * scale, castWidth * progress, 8.0f * scale, XMFLOAT4(1.0f, 0.55f, 0.12f, 1.0f), 4.0f * scale);

		// ギミックは、何をすればよいかを言葉でも出す（初めての人は、円の色だけでは分からないため）
		const float pulse = 0.75f + 0.25f * std::sin(game.GetElapsedSec() * 9.0f);
		if (boss.GetAttack() == BossAttack::BigRoar || text.hint != nullptr)
		{
			// 明るい床や予告の色の上でも読めるように、暗い板を敷く
			const float plateWidth = BOSS_HINT_PLATE_WIDTH * scale;
			hud.AddRect(centerX - plateWidth / 2.0f, bannerY - 8.0f * scale, plateWidth, 48.0f * scale, PANEL, 12.0f * scale);
		}
		if (boss.GetAttack() == BossAttack::BigRoar)
		{
			hud.AddText(MakeBarrierText(boss.GetBarrierRemaining()), centerX, bannerY, ToPixels(BOSS_HINT_SIZE, scale), WithAlpha(GOLD, pulse), TextAlign::Center);
		}
		else if (text.hint != nullptr)
		{
			hud.AddText(text.hint, centerX, bannerY, ToPixels(BOSS_HINT_SIZE, scale), WithAlpha(WHITE, pulse), TextAlign::Center);
		}
		break;
	}

	case BossState::Stunned:
		hud.AddText(BOSS_BREAK_TEXT, centerX, bannerY, ToPixels(BOSS_BANNER_SIZE, scale), GOLD, TextAlign::Center);
		break;

	default:
		break;
	}
}

// 合体ゲージ：画面の下の真ん中に、集めた「合体のかけら」の数を出す。そろったら、押すボタンを大きく出す。
// 合体している間は、同じ場所に残り時間を出す
void GameHud::AddFusionGauge(const Game& game, HudRenderer& hud, float width, float height, float scale)
{
	// かけらはボス戦でしか手に入らないので、ボス戦の間だけ出す
	if (!game.IsBossStage())
	{
		return;
	}
	const float centerX = width / 2.0f;
	const float panelWidth = FUSION_PANEL_WIDTH * scale;
	const float panelHeight = FUSION_PANEL_HEIGHT * scale;
	const float panelLeft = centerX - panelWidth / 2.0f;
	const float panelTop = height - panelHeight - MARGIN * scale;
	const float labelWidth = 74.0f * scale;
	const float pulse = 0.75f + 0.25f * std::sin(game.GetElapsedSec() * 9.0f);

	if (game.IsFused())
	{
		// 合体中：残り時間の棒。少なくなったら赤くする
		constexpr float LOW_RATIO = 0.25f;
		const float ratio = std::clamp(game.GetFusionRemainingSec() / Game::FUSION_SEC, 0.0f, 1.0f);
		const float barLeft = panelLeft + labelWidth + 12.0f * scale;
		const float barWidth = panelWidth - labelWidth - 26.0f * scale;
		const float barTop = panelTop + 17.0f * scale;
		hud.AddRect(panelLeft - 3.0f * scale, panelTop - 3.0f * scale, panelWidth + 6.0f * scale, panelHeight + 6.0f * scale, WithAlpha(GOLD, pulse), 13.0f * scale);
		hud.AddRect(panelLeft, panelTop, panelWidth, panelHeight, XMFLOAT4(0.05f, 0.04f, 0.02f, 0.92f), 10.0f * scale);
		hud.AddText(FUSION_ACTIVE_TEXT, panelLeft + 12.0f * scale, panelTop + 9.0f * scale, ToPixels(FUSION_LABEL_SIZE, scale), GOLD, TextAlign::Left);
		hud.AddRect(barLeft, barTop, barWidth, 12.0f * scale, EMPTY_SEGMENT, 6.0f * scale);
		hud.AddRect(barLeft, barTop, barWidth * ratio, 12.0f * scale, (ratio < LOW_RATIO) ? RED : GOLD, 6.0f * scale);
		return;
	}

	// ふだん：かけらの数だけ印を金色にする。そろったら、板のふちを光らせて、押すボタンを上に出す
	const bool isReady = game.CanFuse();
	if (isReady)
	{
		hud.AddRect(panelLeft - 3.0f * scale, panelTop - 3.0f * scale, panelWidth + 6.0f * scale, panelHeight + 6.0f * scale, WithAlpha(GOLD, pulse), 13.0f * scale);
		const float plateWidth = 360.0f * scale;
		const float readyTop = panelTop - 58.0f * scale;
		hud.AddRect(centerX - plateWidth / 2.0f, readyTop - 6.0f * scale, plateWidth, 48.0f * scale, PANEL, 12.0f * scale);
		hud.AddText(FUSION_READY_TEXT, centerX, readyTop, ToPixels(FUSION_READY_SIZE, scale), WithAlpha(GOLD, pulse), TextAlign::Center);
	}
	hud.AddRect(panelLeft, panelTop, panelWidth, panelHeight, PANEL, 10.0f * scale);
	hud.AddText(FUSION_LABEL_TEXT, panelLeft + 14.0f * scale, panelTop + 9.0f * scale, ToPixels(FUSION_LABEL_SIZE, scale), isReady ? GOLD : SOFT_WHITE, TextAlign::Left);

	const float pipSize = FUSION_PIP_SIZE * scale;
	const float pipGap = FUSION_PIP_GAP * scale;
	const float pipTop = panelTop + (panelHeight - pipSize) / 2.0f;
	for (int i = 0; i < Game::FUSION_SHARD_COST; i++)
	{
		const float x = panelLeft + labelWidth + static_cast<float>(i) * (pipSize + pipGap);
		hud.AddRect(x, pipTop, pipSize, pipSize, (i < game.GetShardCount()) ? GOLD : EMPTY_SEGMENT, 6.0f * scale);
	}
}

void GameHud::AddEnemyHpBars(const Game& game, const Camera& camera, HudRenderer& hud, float width, float height, float scale)
{
	const float barWidth = ENEMY_BAR_WIDTH * scale;
	const float barHeight = ENEMY_BAR_HEIGHT * scale;

	for (const Enemy& enemy : game.GetEnemies())
	{
		// 無傷の敵と、倒れかけの敵には出さない（画面がバーだらけになるのを防ぐ）。ボスの HP は、画面の上に大きく出す
		const int maxHp = enemy.GetSpec().maxHp;
		if (enemy.IsDying() || enemy.GetHp() >= maxHp || enemy.GetKind() == EnemyKind::Boss)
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
	hud.AddText(UPGRADE_TITLE_TEXT, width / 2.0f, height * 0.32f, ToPixels(UPGRADE_TITLE_SIZE, scale), WithAlpha(WHITE, fade), TextAlign::Center);

	const float cardWidth = 300.0f * scale;
	const float cardHeight = 170.0f * scale;
	const float cardGap = 30.0f * scale;
	const float totalWidth = cardWidth * Game::UPGRADE_CHOICE_COUNT + cardGap * (Game::UPGRADE_CHOICE_COUNT - 1);
	const float top = height * 0.44f;
	const int cursor = game.GetUpgradeCursor();
	for (int i = 0; i < Game::UPGRADE_CHOICE_COUNT; i++)
	{
		const UpgradeKind kind = game.GetUpgradeOffer(i);
		const UpgradeLabel& label = UPGRADE_LABELS[static_cast<int>(kind)];
		const bool isSelected = (i == cursor);

		// カーソルが合っているカードは、少し持ち上げて金色の枠を太くする。ほかは暗くして、どれを選んでいるかを一目で分かるようにする
		const float lift = isSelected ? UPGRADE_SELECTED_LIFT * scale : 0.0f;
		const float border = (isSelected ? 5.0f : 2.0f) * scale;
		const float brightness = isSelected ? 1.0f : 0.55f;
		const float left = (width - totalWidth) / 2.0f + static_cast<float>(i) * (cardWidth + cardGap);
		const float cardTop = top - lift;
		const float centerX = left + cardWidth / 2.0f;

		// 枠は、ゆっくり明るくなったり暗くなったりさせる（選んでいるものだけ）
		const float pulse = isSelected ? (0.80f + 0.20f * std::sin(game.GetStateElapsedSec() * 6.0f)) : 0.40f;
		hud.AddRect(left - border, cardTop - border, cardWidth + border * 2.0f, cardHeight + border * 2.0f, WithAlpha(GOLD, pulse * fade), 16.0f * scale);
		hud.AddRect(left, cardTop, cardWidth, cardHeight,
			isSelected ? XMFLOAT4(0.07f, 0.06f, 0.03f, 0.96f * fade) : XMFLOAT4(0.02f, 0.025f, 0.04f, 0.94f * fade), 14.0f * scale);

		// いま何段階目か。初めて取るものは NEW と出す
		const int level = game.GetUpgradeLevel(kind);
		const std::wstring levelText = (level == 0) ? std::wstring(UPGRADE_NEW_TEXT) : MakeLevelText(level);
		hud.AddText(levelText, centerX, cardTop + 18.0f * scale, ToPixels(UPGRADE_LEVEL_SIZE, scale), WithAlpha(GOLD, brightness * fade), TextAlign::Center);
		hud.AddText(label.name, centerX, cardTop + 58.0f * scale, ToPixels(UPGRADE_NAME_SIZE, scale), WithAlpha(WHITE, brightness * fade), TextAlign::Center);
		hud.AddText(label.description, centerX, cardTop + 116.0f * scale, ToPixels(UPGRADE_DESCRIPTION_SIZE, scale), WithAlpha(SOFT_WHITE, brightness * fade), TextAlign::Center);

		if (isSelected)
		{
			hud.AddText(UPGRADE_CURSOR_TEXT, centerX, cardTop - 40.0f * scale, ToPixels(UPGRADE_CURSOR_SIZE, scale), WithAlpha(GOLD, fade), TextAlign::Center);
		}
	}

	// 出てすぐは操作を受け付けないので、受け付けるようになってから案内を出す
	if (game.GetStateElapsedSec() >= Game::UPGRADE_ACCEPT_DELAY_SEC)
	{
		hud.AddText(UPGRADE_HINT_TEXT, width / 2.0f, top + cardHeight + 34.0f * scale, ToPixels(UPGRADE_HINT_SIZE, scale), SOFT_WHITE, TextAlign::Center);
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
		// ボス戦で倒れたときは、ボス戦の最初からやり直せる
		const bool isBossRetry = (!isCleared && game.IsBossStage());
		hud.AddText(isBossRetry ? BOSS_RETRY_TEXT : L"R / Enter / × でもう一度　　　Esc / OPTIONS：タイトルへ",
			width / 2.0f, height * 0.62f, ToPixels(24.0f, scale), SOFT_WHITE, TextAlign::Center);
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
