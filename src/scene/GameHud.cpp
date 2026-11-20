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
	// （HUD の色は「光の強さ」の値なので、画面ではかなり明るく見える。暗く見せたいときは小さめの値にする）
	const XMFLOAT4 PANEL_FILL(0.016f, 0.013f, 0.032f, 0.82f);
	// ふだんの板のふちは控えめにする（0.55 だと、どの板も同じ強さの金の枠で、強弱が無かった）。目立たせたい板は PANEL_BORDER_STRONG を使う
	const XMFLOAT4 PANEL_BORDER(0.86f, 0.70f, 0.40f, 0.30f);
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
	// icon は、Hud.hlsl の記号の番号（0 = ハート・1 = 速いリング・2 = 大きいリング・3 = 衝撃波・4 = 2 点の間の雷・5 = 2 点を結ぶ糸・
	// 6 = 線の上の 2 つの輪・7 = ぴんと張った線と外向きの矢じり）。並び順は UpgradeKind と同じ。
	// 2 体の位置関係で効くスキル（4～7）は、どれも「左右に 2 つの点」を描いて、同じ仲間だと読めるようにした
	struct UpgradeLabel
	{
		const wchar_t* name;
		const wchar_t* description;
		const wchar_t* shortName;	// 画面の左の「持っているスキル」の一覧に出す、短い名前
		int icon;
	};
	const UpgradeLabel UPGRADE_LABELS[Game::UPGRADE_KIND_COUNT] =
	{
		// 数字はルールの Game::UPGRADE_MAX_HP_AMOUNT（2）・UPGRADE_RING_SPEED_STEP（25%）・UPGRADE_RING_SIZE_STEP（35%）と合わせること
		{ L"最大HP +2", L"受けられるダメージが増える", L"最大HP", 0 },
		{ L"リング速度 +25%", L"リングが速く往復する", L"リング速度", 1 },
		{ L"リング拡大 +35%", L"リングが大きくなり、当てやすい", L"リング拡大", 2 },
		{ L"衝撃波", L"リングが猫に届くたび、まわりの敵を攻撃", L"衝撃波", 3 },
		{ L"はさみ雷", L"2体の真ん中に、雷が落ちる。敵をはさもう", L"はさみ雷", 4 },
		{ L"結びの糸", L"2体を結ぶ線で敵を横切ると、切りつける", L"結びの糸", 5 },
		{ L"ふたつ目の輪", L"逆向きに走るリングが、もう1本ふえる", L"ふたつ目の輪", 6 },
		{ L"張りつめ", L"2体がはなれているほど、リングが強い", L"張りつめ", 7 },
	};


	// 強化の選択画面の文字と大きさ。起動時に先に作っておく（Prewarm）ので、出す所と同じものを使えるよう、ここにまとめてある
	const wchar_t* const UPGRADE_TITLE_TEXT = L"強化を1つ選ぼう";
	// 小見出しの後ろに「あと何回でボスか」を付ける（「Lv 3 / 8」の 8 がボスまでの回数だと読めなかった）。
	// remaining はこの強化の後、ボスまでに残っている強化の回数（0 なら「このあとボス」）。8 通りを Prewarm で先に作る
	std::wstring MakeUpgradeTitleText(int remaining)
	{
		if (remaining <= 0)
		{
			return std::wstring(UPGRADE_TITLE_TEXT) + L" ― このあとボス";
		}
		return std::wstring(UPGRADE_TITLE_TEXT) + L" ― あと " + std::to_wstring(remaining) + L" 回でボス";
	}
	const wchar_t* const LEVEL_UP_TEXT = L"レベルアップ！";
	constexpr float LEVEL_UP_SIZE = 64.0f;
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
		{ L"ちびネズミ", L"近づいてきて、足元に赤い円を出す" },
		{ L"よろいネズミ", L"大きくてかたい。赤い円も広い" },
		{ L"まほうつかいネズミ", L"はなれた所から、杖で弾を撃ってくる" },
		{ L"ばくだんネズミ", L"動かずに、爆弾を投げて猫の足元をねらう" },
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
		{ L"むずかしい", L"予告が速い ・ 敵が多く、混ざって出る ・ HP 7" },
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
	const wchar_t* const BOSS_INCOMING_TEXT = L"おおネズミ王が 来る！";
	// 「ボスが来る」の 5 秒間に起きていることの説明（帯の下に小さく）
	const wchar_t* const BOSS_INCOMING_SUB_TEXT = L"落ちている玉が集まり、残った敵は退いていく";
	constexpr float BOSS_INCOMING_SUB_SIZE = 18.0f;

	// 遊び始めの操作の案内（2 行）
	const wchar_t* const CONTROLS_MOVE_TEXT = L"1P：W A S D　2P：矢印 で動かし、敵を 2 体ではさんで リングを当てよう";
	const wchar_t* const CONTROLS_TIMING_TEXT = L"リングが猫に着く瞬間に Shift / L1・R1 で、次の 1 回だけリングが 2 倍強くなる";
	constexpr float CONTROLS_HINT_SIZE = 18.0f;
	constexpr float CONTROLS_LINE_HEIGHT = 26.0f;
	constexpr float BOSS_NAME_SIZE = 20.0f;
	// ボスの HP の棒の色（深い紅。攻撃の赤橙とは色みを変える）
	const XMFLOAT4 BOSS_HP_COLOR(0.66f, 0.05f, 0.17f, 1.0f);
	constexpr float BOSS_CAST_SIZE = 26.0f;
	// 「あらわれた！」「ブレイク！」の帯の板の幅（720 の画面のとき）
	constexpr float BOSS_BANNER_PLATE_WIDTH = 560.0f;
	constexpr float BOSS_HINT_SIZE = 26.0f;
	constexpr float BOSS_BANNER_SIZE = 40.0f;
	// 登場の演出で、下の黒い帯の中に出す名前の大きさ（帯の太さ 61px に収まる）
	constexpr float BOSS_INTRO_SIZE = 32.0f;

	// --- ゲームオーバー・クリアの、次の操作の札（左に押すボタン、右にすること） ---
	const wchar_t* const RESULT_RETRY_KEY_TEXT = L"R ／ Enter ／ ×";
	const wchar_t* const RESULT_TITLE_KEY_TEXT = L"Esc ／ OPTIONS";
	const wchar_t* const RESULT_RETRY_TEXT = L"もう一度";
	const wchar_t* const RESULT_BOSS_RETRY_TEXT = L"ボス戦をもう一度";
	const wchar_t* const RESULT_TITLE_TEXT = L"タイトルへ";
	// 控室の題・出発の帯と、チュートリアルの指示の、文字の大きさ（出す所と、起動時に先に作る所で、同じ値を使う）
	constexpr float LOBBY_HEADING_SIZE = 28.0f;
	constexpr float TUTORIAL_INSTRUCTION_SIZE = 30.0f;
	constexpr float TUTORIAL_HINT_SIZE = 18.0f;
	// 指示の文と、金で見せるキーの名前の間（ひし形の飾りを置く。ピクセル。縦 720 のとき）
	constexpr float TUTORIAL_KEY_GAP = 30.0f;

	// チュートリアルの手順ごとの文。並び順は TutorialStep と同じにすること。
	// 指示は「すること（白）」と「使うキー（金）」に分けて 1 行に並べる（前は語の間に空白を入れて強調していて、間延びしていた）。
	// keysShift は、2 つを合わせた行が真ん中に来るように、境目を右へずらす量（ピクセル。縦 720 のとき）。
	// HudRenderer には文字の幅を測る関数が無いので、撮った絵で 2 つの文の幅を測り、(すること の幅 − キーの幅) ÷ 2 にした
	struct TutorialStepText
	{
		const wchar_t* lead;
		const wchar_t* keys;	// キーを出さない手順は nullptr
		const wchar_t* hint;
		float keysShift;
	};
	const TutorialStepText TUTORIAL_STEP_TEXTS[] =
	{
		{ L"1P（黒猫）を動かそう", L"WASD ／ 左スティック", L"まずは左手だけ。ゲージがいっぱいになるまで動かしてみよう", 0.0f },
		{ L"2P（白猫）を動かそう", L"矢印キー ／ 右スティック", L"こんどは右手だけ。カメラは、黒猫が左・白猫が右に見えるように回り込む", -5.0f },
		{ L"2体で敵をはさんで、リングを当てよう", nullptr, L"リングは、2体の間をいつも往復している。2回当てると倒せる", 0.0f },
		{ L"赤い円は攻撃の予告。埋まる前に外へ逃げよう", nullptr, L"逃げながら、リングを当てて倒そう（練習中は HP が減らない）", 0.0f },
		{ L"リングが猫に着く瞬間に押そう", L"Shift ／ L1・R1", L"決まると、次の 1 回だけリングが 2 倍強い。本番では、敵を 4 体倒すとまた使える（練習は 2 秒）", 0.0f },
		{ L"玉を拾おう", nullptr, L"倒した敵は玉を落とす。猫が近づくと吸い寄せられる。たまるとレベルアップ（ハートは HP 回復）", 0.0f },
		{ L"準備完了！", nullptr, L"Enter ／ ×：本番をはじめる　　　Esc ／ OPTIONS：タイトルへもどる", 0.0f },
	};
	constexpr float RESULT_KEY_SIZE = 17.0f;
	constexpr float RESULT_LABEL_SIZE = 22.0f;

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

	// 猫たちのレベル（「Lv 3 / 8」）。8 回上がるとボス戦
	std::wstring MakePlayerLevelText(int level)
	{
		return L"Lv " + std::to_wstring(level) + L" / " + std::to_wstring(Game::MAX_LEVEL);
	}
	constexpr float RESULT_LEVEL_SIZE = 32.0f;
	// 結果の板の 2 行目：「TIME 3:42」（文字は Prewarm で作っておく。数は数字の画像）と、組んだスキルの記号の列。大きさは縦 720 のとき
	const wchar_t* const RESULT_TIME_LABEL_TEXT = L"TIME";
	constexpr float RESULT_TIME_LABEL_SIZE = 20.0f;
	// 「TIME」の幅（文字の幅を測る関数が無いので、撮った絵で決めた値）と、数字との間
	constexpr float RESULT_TIME_LABEL_WIDTH = 52.0f;
	constexpr float RESULT_TIME_LABEL_GAP = 10.0f;
	constexpr float RESULT_TIME_DIGIT_HEIGHT = 32.0f;
	// 結果の板（1 行）の高さ・板と札の間・いちばん下の札の下の余白・板の左右に空ける最小の余白
	constexpr float RESULT_ROW_HEIGHT = 74.0f;
	constexpr float RESULT_CHIP_GAP = 18.0f;
	constexpr float RESULT_BOTTOM_MARGIN = 24.0f;
	constexpr float RESULT_SIDE_MARGIN = 24.0f;
	// 結果の板のスキルの記号と段階の点を、HUD（HP の板の下の札）の何倍で描くか（TIME の数字の高さくらい）
	constexpr float RESULT_SKILL_SCALE = 1.6f;

	// 画面の上の真ん中のレベルの板：「Lv」（ゴシックの金の小さな文字）と、「3 / 8」（数字の画像）。大きさは縦 720 のとき。
	// 文字の幅を測る関数が無いので、「Lv」の幅は撮った絵で測った値
	const wchar_t* const LEVEL_LABEL_TEXT = L"Lv";
	// むずかしいの残り時間の札の「ボスまで」（遊ぶ前に Prewarm で文字の画像を作っておく）。
	// 串刺しの印の「×」は、数に合わせて大きさを変えるので、文字の画像ではなく Hud.hlsl の式の記号で描く
	const wchar_t* const FIELD_TIMER_LABEL_TEXT = L"ボスまで";
	// Hud.hlsl の ICON_MULTI_CROSS / ICON_MULTI_CROSS_BACK と同じ番号
	constexpr int ICON_MULTI_CROSS = 8;
	constexpr int ICON_MULTI_CROSS_BACK = 9;
	constexpr float LEVEL_LABEL_SIZE = 20.0f;
	constexpr float LEVEL_LABEL_WIDTH = 21.0f;
	constexpr float LEVEL_LABEL_GAP = 6.0f;
	constexpr float LEVEL_LABEL_TOP = 9.0f;
	constexpr float LEVEL_DIGIT_HEIGHT = 36.0f;
	// 経験値の光が着いた瞬間の、棒の明るい金（白にはしない）と、回復の光が着いた瞬間の HP の板のまわりの桃白（回復の玉の色）
	const XMFLOAT4 EXP_BAR_FLASH_COLOR(1.0f, 0.90f, 0.55f, 1.0f);
	const XMFLOAT4 HEAL_COLOR(1.0f, 0.70f, 0.80f, 1.0f);
	// 玉の光（拾った場所から HUD へ飛ぶ）の大きさ（縦 720 のとき）と、飛ぶ道の上へのふくらみ
	constexpr float ORB_LIGHT_SIZE = 18.0f;
	constexpr float ORB_LIGHT_ARC = 40.0f;

	// 大きな知らせ（ボスの登場・ブレイク）：横に長い板に、両わきの飾りを付けて出す。
	// appear（0～1）に合わせて、横に広がりながら出てくる
	void AddBanner(HudRenderer& hud, const wchar_t* text, float centerX, float top, float scale, float appear, const XMFLOAT4& color)
	{
		const float plateWidth = BOSS_BANNER_PLATE_WIDTH * scale * (0.80f + 0.20f * appear);
		const float plateHeight = 58.0f * scale;
		// 出た瞬間から文字は読めるように、濃さは半分から始める（広がる動きで「出てきた」と分かる）
		appear = 0.5f + 0.5f * appear;
		AddStyledPanel(hud, centerX - plateWidth / 2.0f, top - 8.0f * scale, plateWidth, plateHeight, scale, appear, PANEL_BORDER_STRONG);
		AddHeadingOrnament(hud, centerX, top - 8.0f * scale + plateHeight / 2.0f, plateWidth / 2.0f + 6.0f * scale, 34.0f * scale, scale, WithAlpha(GOLD, appear));
		const int fontPx = static_cast<int>(BOSS_BANNER_SIZE * scale + 0.5f);
		hud.AddText(text, centerX, top, fontPx, WithAlpha(color, appear), TextAlign::Center, TextStyle::Heading);
	}
}

void GameHud::Build(const Game& game, const Tutorial* tutorial, const GameView& view, const Camera& camera, const HudImages& images, HudRenderer& hud,
	uint32_t screenWidth, uint32_t screenHeight)
{
	const float width = static_cast<float>(screenWidth);
	const float height = static_cast<float>(screenHeight);
	const float scale = height / REFERENCE_HEIGHT;
	const bool isTutorial = (tutorial != nullptr);

	// 食らったときのふちの赤は、HUD のどれよりも先に塗る（後に塗ると、HP の板・SCORE・下の文字まで赤く染まった）
	AddHurtFlash(view, hud, width, height);

	// 敵の紹介の帯と、命中の数字は、ほかの表示の下に敷く（HP などを隠さないように、先に描く）
	AddCutscene(view, hud, width, height, scale);
	// 強化を選ぶ画面の間は、命中の数字とまとめ倒しの「×5」を出さない（暗い幕ごしに「レベルアップ！」の文字の後ろへ透けていた）。
	// どちらも本当の時間で進んで消える（0.9 秒以内）ので、選び終わって戻ったときに古い文字がまた出ることはほぼ無い
	if (game.GetState() != GameState::UpgradeChoice)
	{
		const bool isBossStunned = game.GetBoss().IsActive() && (game.GetBoss().GetState() == BossState::Stunned);
		AddHitPopups(view, camera, images, hud, width, height, scale, isBossStunned);
		AddMultiKillMarks(view, camera, images, hud, width, height, scale);
	}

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
	// ボスの登場の演出の間は、HUD（HP・スコア・ボスの札・合体ゲージ）を隠して、下の黒い帯の中に名前だけを 1 行で出す
	// （前は、黒い帯と文字の帯が二重になり、HUD も出たままで、演出の絵が散らかっていた）
	const Boss& boss = game.GetBoss();
	if (game.GetState() == GameState::Playing && boss.IsActive() && boss.GetState() == BossState::Intro)
	{
		AddBossIntro(game, view, hud, width, height, scale);
		return;
	}
	// ゲームオーバー・クリアの画面では、結果の板に同じ得点とステージを出すので、上の HUD は出さない（同じ数が 2 か所に並んでいた）
	const bool isResult = (game.GetState() == GameState::GameOver) || (game.GetState() == GameState::Cleared);
	if (!isResult)
	{
		AddStatus(game, view, images, hud, width, scale, view.GetImpact().GetHurtFlash());
		AddScoreOrbs(view, camera, hud, width, height, scale);
		AddOrbLights(game, view, camera, hud, width, height, scale);
	}
	if (game.GetState() == GameState::Playing)
	{
		AddBossStatus(game, view, hud, width, height, scale);
		AddFusionGauge(game, hud, width, height, scale);

		// 「ボスが来る」の予告の帯。出た瞬間に横へ広がる。命中の数字（敵の頭の上・画面の上のほう）と重ならないよう、画面の下に出し、
		// その下に、5 秒の間に起きること（玉が集まる・敵が退く）を小さく添える
		if (game.IsBossIncoming())
		{
			const float sinceSec = Game::BOSS_INCOMING_SEC - game.GetBossIncomingRemainingSec();
			const float appear = EaseOut(sinceSec / BANNER_APPEAR_SEC);
			const float bannerTop = height * BOSS_INCOMING_BANNER_Y_RATIO;
			AddBanner(hud, BOSS_INCOMING_TEXT, width / 2.0f, bannerTop, scale, appear, GOLD);
			const float subTop = bannerTop + BOSS_INCOMING_SUB_OFFSET * scale;
			const XMFLOAT4 subShadow(0.0f, 0.0f, 0.02f, 0.85f * appear);
			hud.AddText(BOSS_INCOMING_SUB_TEXT, width / 2.0f + 1.5f * scale, subTop + 1.5f * scale, ToPixels(BOSS_INCOMING_SUB_SIZE, scale), subShadow, TextAlign::Center);
			hud.AddText(BOSS_INCOMING_SUB_TEXT, width / 2.0f, subTop, ToPixels(BOSS_INCOMING_SUB_SIZE, scale), WithAlpha(SOFT_WHITE, appear), TextAlign::Center);
		}
	}

	switch (game.GetState())
	{
	case GameState::UpgradeChoice:
		AddUpgradeChoice(game, view, hud, width, height, scale);
		break;
	case GameState::Cleared:
		AddResult(game, view, images, hud, width, height, scale, true);
		break;
	case GameState::GameOver:
		AddResult(game, view, images, hud, width, height, scale, false);
		break;
	default:
		break;
	}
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
	hud.AddText(ENEMY_CAPTIONS[kind].name, centerX, top, ToPixels(CAPTION_NAME_SIZE, scale), WithAlpha(GOLD, alpha), TextAlign::Center, TextStyle::Heading);
	hud.AddText(ENEMY_CAPTIONS[kind].description, centerX, top + 52.0f * scale, ToPixels(CAPTION_DESCRIPTION_SIZE, scale), WithAlpha(WHITE, alpha), TextAlign::Center);
}

// ボスの登場：着地してから、下の黒い帯の中に「おおネズミ王が あらわれた！」を 1 行で出す（帯の板は重ねない）
void GameHud::AddBossIntro(const Game& game, const GameView& view, HudRenderer& hud, float width, float height, float scale)
{
	const float progress = game.GetBoss().GetStateProgress();
	if (progress < Boss::INTRO_LANDING_RATIO)
	{
		return;
	}
	const float appear = EaseOut((progress - Boss::INTRO_LANDING_RATIO) / 0.1f);
	// 帯がまだ出ていない（寄っていない）ときは、帯の太さぶんだけ自分で敷く
	const float bandHeight = height * CUTSCENE_BAR_RATIO;
	const float amount = view.GetCutsceneAmount();
	if (amount < 1.0f)
	{
		const float missing = bandHeight * (1.0f - amount);
		hud.AddRect(0.0f, height - bandHeight, width, missing, XMFLOAT4(0.0f, 0.0f, 0.0f, appear));
	}
	const float centerX = width / 2.0f;
	const int fontPx = ToPixels(BOSS_INTRO_SIZE, scale);
	const float textTop = height - bandHeight / 2.0f - static_cast<float>(fontPx) * 0.62f;
	// 名前の両わきに、細い金の線とひし形（帯の中で「題名」に見えるように）
	AddHeadingOrnament(hud, centerX, height - bandHeight / 2.0f, 230.0f * scale, 120.0f * scale, scale, WithAlpha(GOLD, appear * 0.9f));
	hud.AddText(BOSS_INTRO_TEXT, centerX, textTop, fontPx, WithAlpha(GOLD, appear), TextAlign::Center, TextStyle::Heading);
}

// 命中の数字：当てた敵の頭の上に、与えたダメージを飛び出させる（得点は、SCORE へ飛ばす）
void GameHud::AddHitPopups(const GameView& view, const Camera& camera, const HudImages& images, HudRenderer& hud, float width, float height, float scale, bool isBossStunned)
{
	// カメラが寄っている演出（敵の紹介など）の最中は、数字を出さない
	if (view.GetCutsceneAmount() > 0.0f)
	{
		return;
	}
	const XMFLOAT3 cameraRight = camera.GetRightAxis();
	const float stunRingRadius = BossView::GetDizzyRingOuterRadius();
	for (const HitPopup& popup : view.GetImpact().GetPopups())
	{
		XMFLOAT2 screen;
		if (!ProjectToScreen(camera, popup.position, width, height, screen))
		{
			continue;
		}

		// 出た瞬間（と、足された瞬間）は大きく出して、0.08 秒で 1 倍へすっと縮める（「ぽん」と勢いよく出る）。
		// 寿命の最後の 3 割弱で、さっと消す（うすいまま残さない）
		const float popAmount = 1.0f - EaseOut(popup.bounceSec / POPUP_POP_SEC);
		const float pop = 1.0f + (popup.popStartScale - 1.0f) * popup.bounceStrength * popAmount;
		const float progress = popup.ageSec / popup.lifeSec;
		const float fadeAlpha = (progress < POPUP_FADE_START) ? 1.0f : 1.0f - (progress - POPUP_FADE_START) / (1.0f - POPUP_FADE_START);
		const float textHeight = POPUP_TEXT_HEIGHT * scale * popup.sizeScale * pop;
		// 出てからの通しの時間で、上へ流す（足されても下へ戻らないよう、足されるたびに 0 へ戻る ageSec は使わない）
		const float rise = POPUP_RISE_PX * scale * EaseOut(std::min(popup.totalSec / POPUP_RISE_SEC, 1.0f));

		// 続けて出た数字は、列ごとに左右へ分け、左右の列は少し上へ積む（縦に重ならず、横に並んで 1 つの数に見えないように）。
		// 右の列は左ぞろえ・左の列は右ぞろえにして、大きく出た瞬間も、外側へだけ広がるようにする
		float x = screen.x;
		TextAlign align = TextAlign::Center;
		XMFLOAT2 ringEdge;
		const XMFLOAT3 ringEdgeWorld(popup.position.x + cameraRight.x * stunRingRadius, popup.position.y + cameraRight.y * stunRingRadius,
			popup.position.z + cameraRight.z * stunRingRadius);
		if (popup.isOnBoss && isBossStunned && ProjectToScreen(camera, ringEdgeWorld, width, height, ringEdge))
		{
			// 気絶の間のボスへの数字は、星の輪（金の星 5 つ）の中に出すと、星と数字が同じ金で混ざる。輪の外の左右へ出す。
			// 左の列は左へ、真ん中と右の列は右へ（続けて当たっても、列ごとに場所が分かれて重ならない）。外側へだけ広がるようにそろえる
			const float ringPx = std::abs(ringEdge.x - screen.x) + POPUP_STUN_GAP * scale;
			const float laneShift = std::abs(static_cast<float>(popup.lane)) * POPUP_LANE_GAP * scale;
			if (popup.lane < 0)
			{
				x -= ringPx + laneShift;
				align = TextAlign::Right;
			}
			else
			{
				x += ringPx + laneShift;
				align = TextAlign::Left;
			}
		}
		else if (popup.lane > 0)
		{
			x += POPUP_LANE_GAP * scale;
			align = TextAlign::Left;
		}
		else if (popup.lane < 0)
		{
			x -= POPUP_LANE_GAP * scale;
			align = TextAlign::Right;
		}
		// 数字の下端を、出た所（敵の体力の棒より上）にそろえる。大きく出た瞬間も、上へだけ広がり、体力の棒にかからない
		const float bottom = screen.y - std::abs(static_cast<float>(popup.lane)) * POPUP_LANE_RISE * scale;
		float top = bottom - textHeight;

		// 画面の上の HUD（HP・ボスの札）の所まで上がった数字は、HUD に入る手前で消す（ボスの札の中に数字が透けていた）。
		// ボスへの数字は、頭の上に出すので、HUD の帯に入る所は消さずに、帯の下へ押し戻す（上へ流れる分も、帯にかからないよう空けておく）
		const float hudBottom = POPUP_HUD_LIMIT * scale;
		if (popup.isOnBoss)
		{
			top = std::max(top, hudBottom + (POPUP_BOSS_GAP + POPUP_RISE_PX) * scale);
		}
		top -= rise;
		const float hudFade = popup.isOnBoss ? 1.0f : std::clamp((top - hudBottom) / (POPUP_HUD_FADE * scale), 0.0f, 1.0f);
		const float alpha = fadeAlpha * hudFade;
		if (alpha <= 0.0f)
		{
			continue;
		}

		// どの色の上でも読めるように、少しずらしたやわらかい影を先に描き、数字そのものには濃く太い暗い縁取りを付ける。
		// 大きい当たり（リング・雷）は、縁取りをさらに太くする。
		// 色を掛ける数字（弾・雷・衝撃波）は白い数字の画像に、リングとかけらは金の数字の画像のまま描く
		const float shadowOffset = 3.0f * scale;
		const XMFLOAT4 shadowColor(0.0f, 0.0f, 0.0f, 0.55f * alpha);
		const XMFLOAT4 color(popup.tint.x, popup.tint.y, popup.tint.z, alpha);
		images.AddLine(hud, nullptr, popup.value, NO_NUMBER, x + shadowOffset, top + shadowOffset, textHeight, shadowColor, align);
		const float outlinePx = (popup.isBig ? POPUP_BIG_OUTLINE_PX : POPUP_OUTLINE_PX) * scale * std::max(popup.sizeScale, POPUP_OUTLINE_MIN_SIZE);
		hud.SetImageOutline(outlinePx, XMFLOAT4(0.02f, 0.01f, 0.03f, alpha));
		if (popup.isTinted)
		{
			images.AddTintedNumber(hud, popup.value, x, top, textHeight, color, align);
		}
		else
		{
			images.AddLine(hud, nullptr, popup.value, NO_NUMBER, x, top, textHeight, color, align);
		}
		hud.SetImageOutline(0.0f, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));
	}
}

// むずかしいの残り時間「ボスまで 1:23」。レベルの板と同じ幅の板に、金の文字と金の数字の画像で出す。
// 残り 30 秒からは、色を変えずに（赤・橙は敵の攻撃の色）金のまま大きく脈打たせ、残り 10 秒は 1 秒ごとに「どくん」と大きく脈打つ
void GameHud::AddFieldTimer(const Game& game, const HudImages& images, HudRenderer& hud, float width, float top, float scale)
{
	const float remainingSec = std::max(game.GetFieldRemainingSec(), 0.0f);
	const int shownSec = static_cast<int>(std::ceil(remainingSec));
	const int minutes = shownSec / 60;
	const int seconds = shownSec % 60;

	// 脈打ちの強さ（0～1）と、数字を大きくする割合
	float pulse = 0.0f;
	float pulseScale = 0.0f;
	if (remainingSec <= FIELD_TIMER_FINAL_SEC && remainingSec > 0.0f)
	{
		// 1 秒の区切り（表示の数が減った瞬間）がいちばん大きく、次の区切りまでにすっと戻る
		const float withinSecond = remainingSec - std::floor(remainingSec);
		pulse = withinSecond * withinSecond * withinSecond;
		pulseScale = FIELD_TIMER_FINAL_PULSE_SCALE;
	}
	else if (remainingSec <= FIELD_TIMER_WARN_SEC && remainingSec > 0.0f)
	{
		constexpr float WARN_PULSE_SPEED = 6.0f;	// ラジアン/秒（約 1 秒に 1 回）
		pulse = 0.5f + 0.5f * std::sin(game.GetElapsedSec() * WARN_PULSE_SPEED);
		pulseScale = FIELD_TIMER_PULSE_SCALE;
	}

	const float plateWidth = LEVEL_PLATE_WIDTH * scale;
	const float plateHeight = FIELD_TIMER_PLATE_HEIGHT * scale;
	const float plateLeft = (width - plateWidth) / 2.0f;
	if (pulse > 0.0f)
	{
		const float spread = 6.0f * scale * (1.0f + pulse);
		hud.AddRect(plateLeft - spread, top - spread, plateWidth + spread * 2.0f, plateHeight + spread * 2.0f, WithAlpha(GOLD, 0.5f * pulse), 12.0f * scale);
	}
	AddStyledPanel(hud, plateLeft, top, plateWidth, plateHeight, scale, 1.0f, LerpColor(PANEL_BORDER, PANEL_BORDER_STRONG, pulse));

	// 「ボスまで」は板の真ん中の左に右ぞろえ、時間は真ん中の右に左ぞろえ（文字の幅を測る関数が無いので、真ん中を境に分ける）
	const float centerX = width / 2.0f;
	const int labelPx = ToPixels(FIELD_TIMER_LABEL_SIZE, scale);
	hud.AddText(FIELD_TIMER_LABEL_TEXT, centerX - 2.0f * scale, top + (plateHeight - static_cast<float>(labelPx)) * 0.5f - 2.0f * scale, labelPx, GOLD, TextAlign::Right);

	// 数字：分・「:」・秒の 10 の位・1 の位を、数字の画像で並べる（「:」の画像は無いので、小さな金の点 2 つ）。脈打つときは、縦の真ん中を保って大きくする
	const float digitHeight = FIELD_TIMER_DIGIT_HEIGHT * scale * (1.0f + pulseScale * pulse);
	const float digitTop = top + (plateHeight - digitHeight) * 0.5f;
	float x = centerX + 4.0f * scale;
	hud.SetImageOutline(2.0f * scale, XMFLOAT4(0.02f, 0.01f, 0.03f, 1.0f));
	images.AddLine(hud, nullptr, minutes, NO_NUMBER, x, digitTop, digitHeight, WHITE, TextAlign::Left);
	x += images.MeasureLine(nullptr, minutes, NO_NUMBER, digitHeight);
	const float dotSize = std::max(digitHeight * 0.11f, 2.0f);
	const float colonWidth = digitHeight * 0.28f;
	const float dotX = x + (colonWidth - dotSize) * 0.5f;
	hud.AddRect(dotX, digitTop + digitHeight * 0.40f, dotSize, dotSize, GOLD, dotSize * 0.5f);
	hud.AddRect(dotX, digitTop + digitHeight * 0.66f, dotSize, dotSize, GOLD, dotSize * 0.5f);
	x += colonWidth;
	images.AddLine(hud, nullptr, seconds / 10, NO_NUMBER, x, digitTop, digitHeight, WHITE, TextAlign::Left);
	x += images.MeasureLine(nullptr, seconds / 10, NO_NUMBER, digitHeight);
	images.AddLine(hud, nullptr, seconds % 10, NO_NUMBER, x, digitTop, digitHeight, WHITE, TextAlign::Left);
	hud.SetImageOutline(0.0f, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));
}

int GameHud::CountOwnedSkills(const Game& game)
{
	int ownedCount = 0;
	for (int kind = 0; kind < Game::UPGRADE_KIND_COUNT; kind++)
	{
		ownedCount += (game.GetUpgradeLevel(static_cast<UpgradeKind>(kind)) > 0) ? 1 : 0;
	}
	return ownedCount;
}

void GameHud::AddSkillIcons(const Game& game, HudRenderer& hud, float left, float slotWidth, float iconCenterY, float pipCenterY, float scale, float alpha)
{
	const float iconSize = SKILL_ICON_SIZE * scale;
	const float pipSize = SKILL_PIP_SIZE * scale;
	const float pipGap = SKILL_PIP_GAP * scale;
	const XMFLOAT4 iconOutline(0.02f, 0.015f, 0.04f, 0.9f * alpha);
	const XMFLOAT4 pipEmpty(0.05f, 0.04f, 0.07f, 0.9f * alpha);
	int slot = 0;
	for (int kind = 0; kind < Game::UPGRADE_KIND_COUNT; kind++)
	{
		const UpgradeKind upgrade = static_cast<UpgradeKind>(kind);
		const int level = game.GetUpgradeLevel(upgrade);
		if (level <= 0)
		{
			continue;
		}
		const float centerX = left + slotWidth * (static_cast<float>(slot) + 0.5f);
		hud.AddIcon(UPGRADE_LABELS[kind].icon, centerX, iconCenterY, iconSize, WithAlpha(GOLD, alpha), iconOutline, SKILL_ICON_GLOW);
		// 段階の点：取った数だけ金で埋め、上限までの残りは、暗い中身に金のふち
		const int cap = Game::GetUpgradeCap(upgrade);
		const float pipsWidth = static_cast<float>(cap) * pipSize + static_cast<float>(cap - 1) * pipGap;
		for (int pip = 0; pip < cap; pip++)
		{
			const float pipX = centerX - pipsWidth * 0.5f + pipSize * 0.5f + static_cast<float>(pip) * (pipSize + pipGap);
			const bool isFilled = (pip < level);
			hud.AddDiamond(pipX, pipCenterY, pipSize, pipSize, isFilled ? WithAlpha(GOLD, alpha) : pipEmpty, WithAlpha(GOLD, isFilled ? 0.0f : 0.7f * alpha),
				std::max(1.0f * scale, 1.0f));
		}
		slot++;
	}
}

// 串刺し（リングの 1 回の片道で 2 体以上倒した）の数「×2」「×3」を、倒れた所に小さく金で出す。
// 数は数字の画像（金）、「×」は Prewarm で作っておいた金の文字。出た瞬間は大きく、すっと縮んで、少し上へ流れて消える
void GameHud::AddMultiKillMarks(const GameView& view, const Camera& camera, const HudImages& images, HudRenderer& hud, float width, float height, float scale)
{
	if (view.GetCutsceneAmount() > 0.0f)
	{
		return;
	}
	for (const MultiKillMark& mark : view.GetImpact().GetMultiKillMarks())
	{
		XMFLOAT2 screen;
		if (!ProjectToScreen(camera, mark.position, width, height, screen))
		{
			continue;
		}
		const float progress = mark.ageSec / ImpactEffects::MULTI_KILL_MARK_SEC;
		constexpr float FADE_START = 0.65f;
		const float alpha = (progress < FADE_START) ? 1.0f : std::max(1.0f - (progress - FADE_START) / (1.0f - FADE_START), 0.0f);
		const float pop = 1.0f + (MULTI_KILL_POP_SCALE - 1.0f) * (1.0f - EaseOut(std::min(mark.ageSec / MULTI_KILL_POP_SEC, 1.0f)));
		// 数が大きいほど少し大きく（×2 < ×3 < ×4 < ×5 以上）。いちばん小さい ×2 でも、リングのダメージの数字の 1.6 倍以上
		const int sizeStep = std::clamp(mark.count, MULTI_KILL_MIN_COUNT, MULTI_KILL_MAX_SIZE_COUNT) - MULTI_KILL_MIN_COUNT;
		const float digitHeight = (MULTI_KILL_DIGIT_HEIGHT + MULTI_KILL_DIGIT_STEP * static_cast<float>(sizeStep)) * scale * pop;
		const float rise = MULTI_KILL_RISE_PX * scale * EaseOut(progress);
		// 倒れた所（白い閃光の芯）にも、その上に出るダメージの数字にも重ねず、数字の列のさらに上に出す。
		// 下端をそろえて、出た瞬間に大きくなるときも上へだけ広げる（下のダメージの数字にかぶらない）
		const float bottom = screen.y - MULTI_KILL_LIFT_PX * scale - rise;
		const float centerY = bottom - digitHeight * 0.5f;
		// 「×」（式で描く記号）と数を、合わせた幅の真ん中が出た所に来るよう並べる
		const float crossSize = digitHeight * MULTI_KILL_CROSS_SIZE_RATIO;
		const float crossWidth = digitHeight * MULTI_KILL_CROSS_WIDTH_RATIO;
		const float numberWidth = images.MeasureLine(nullptr, mark.count, NO_NUMBER, digitHeight);
		const float left = screen.x - (crossWidth + numberWidth) * 0.5f;
		const XMFLOAT4 dark(0.02f, 0.01f, 0.03f, alpha);
		// 「×」：太った暗い下敷きの上に、金の「×」（暗い縁取り付き）
		const float crossX = left + crossWidth * 0.5f;
		const float crossY = centerY + digitHeight * MULTI_KILL_CROSS_DROP_RATIO;
		hud.AddIcon(ICON_MULTI_CROSS_BACK, crossX, crossY, crossSize, dark, dark, 0.0f);
		hud.AddIcon(ICON_MULTI_CROSS, crossX, crossY, crossSize, WithAlpha(GOLD, alpha), dark, 0.0f);
		// 数：ずらした影を敷き、太い暗い縁取りを付けた金の数字（白い閃光の上でも形が読める）
		const float digitTop = centerY - digitHeight * 0.55f;
		const float shadowOffset = MULTI_KILL_SHADOW_PX * scale;
		images.AddLine(hud, nullptr, mark.count, NO_NUMBER, left + crossWidth + shadowOffset, digitTop + shadowOffset, digitHeight, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.6f * alpha), TextAlign::Left);
		hud.SetImageOutline(MULTI_KILL_OUTLINE_PX * scale, dark);
		images.AddLine(hud, nullptr, mark.count, NO_NUMBER, left + crossWidth, digitTop, digitHeight, WithAlpha(WHITE, alpha), TextAlign::Left);
		hud.SetImageOutline(0.0f, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));
	}
}

// 攻撃を食らった瞬間に、画面のふちを一瞬赤くする（どこを見ていても「食らった」と分かるように）
void GameHud::AddHurtFlash(const GameView& view, HudRenderer& hud, float width, float height)
{
	const float flash = view.GetImpact().GetHurtEdge();
	if (flash > 0.0f)
	{
		// 赤は、画面のふちにだけ出す。全面を赤く塗ると、食らった直後（いちばん状況を見たい瞬間）に、猫・敵・予告の色が読めなくなる。
		// ふちの赤は濃くし、内側へは急に消す（Hud.hlsl で 3 乗）。真ん中は染めない。
		// （前は 0.5・高さの 22% まで届き、画面全体が赤っぽく見えて、赤・橙の予告とぶつかった）
		// 0.75 だと、食らった最初のコマで、太い真っ赤な額縁に見えた（猫と予告は読めるが、絵としてきつい）。0.6 に
		constexpr float EDGE_ALPHA = 0.6f;			// いちばん外のふちの濃さ（0.5 → 0.6）
		constexpr float EDGE_DEPTH_RATIO = 0.14f;	// 赤が届く深さ（画面の高さに対する割合。0.22 → 0.14）
		// 2 体が同時に食らった（HP が 2 回分減った）ときは、ふちの赤を一段濃く・少し深くする（長さは同じ。真ん中は染めない）
		constexpr float DOUBLE_EDGE_ALPHA = 0.8f;
		constexpr float DOUBLE_EDGE_DEPTH_RATIO = 0.18f;
		const bool isDouble = view.GetImpact().IsDoubleHurt();
		const float edgeAlpha = isDouble ? DOUBLE_EDGE_ALPHA : EDGE_ALPHA;
		const float edgeDepth = isDouble ? DOUBLE_EDGE_DEPTH_RATIO : EDGE_DEPTH_RATIO;
		hud.AddEdgeGlow(0.0f, 0.0f, width, height, XMFLOAT4(0.9f, 0.04f, 0.02f, edgeAlpha * flash * flash), height * edgeDepth);
	}
}

void GameHud::Prewarm(HudRenderer& hud, uint32_t screenHeight)
{
	const float scale = static_cast<float>(screenHeight) / REFERENCE_HEIGHT;
	// 「強化を1つ選ぼう ― あと n 回でボス」（n = 0～MAX_LEVEL - 1 の 8 通り）
	for (int remaining = 0; remaining < Game::MAX_LEVEL; remaining++)
	{
		hud.PrepareText(MakeUpgradeTitleText(remaining), ToPixels(UPGRADE_TITLE_SIZE, scale), TextStyle::Heading);
	}
	hud.PrepareText(LEVEL_UP_TEXT, ToPixels(LEVEL_UP_SIZE, scale), TextStyle::Heading);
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
		hud.PrepareText(caption.name, ToPixels(CAPTION_NAME_SIZE, scale), TextStyle::Heading);
		hud.PrepareText(caption.description, ToPixels(CAPTION_DESCRIPTION_SIZE, scale));
	}

	// 控室の題と出発の帯
	hud.PrepareText(LOBBY_TITLE_TEXT, ToPixels(LOBBY_HEADING_SIZE, scale), TextStyle::Heading);
	hud.PrepareText(LOBBY_DEPART_TEXT, ToPixels(LOBBY_HEADING_SIZE, scale), TextStyle::Heading);
	// チュートリアルの文（指示を「すること」と「キー」に分けたので、手順が変わった瞬間に作ると遅れる）
	for (const TutorialStepText& step : TUTORIAL_STEP_TEXTS)
	{
		hud.PrepareText(step.lead, ToPixels(TUTORIAL_INSTRUCTION_SIZE, scale));
		if (step.keys != nullptr)
		{
			hud.PrepareText(step.keys, ToPixels(TUTORIAL_INSTRUCTION_SIZE, scale));
		}
		hud.PrepareText(step.hint, ToPixels(TUTORIAL_HINT_SIZE, scale));
	}

	hud.PrepareText(FUSION_LABEL_TEXT, ToPixels(FUSION_LABEL_SIZE, scale));
	hud.PrepareText(FUSION_ACTIVE_TEXT, ToPixels(FUSION_LABEL_SIZE, scale));
	hud.PrepareText(FUSION_READY_TEXT, ToPixels(FUSION_READY_SIZE, scale));

	// ボス戦の文字。攻撃の名前は、予備動作が始まった瞬間に出すので、作るのが遅れると最初の1フレームが遅くなる
	hud.PrepareText(BOSS_NAME_TEXT, ToPixels(BOSS_NAME_SIZE, scale), TextStyle::Heading);
	hud.PrepareText(BOSS_INTRO_TEXT, ToPixels(BOSS_INTRO_SIZE, scale), TextStyle::Heading);
	hud.PrepareText(BOSS_BREAK_TEXT, ToPixels(BOSS_BANNER_SIZE, scale), TextStyle::Heading);
	hud.PrepareText(BOSS_INCOMING_TEXT, ToPixels(BOSS_BANNER_SIZE, scale), TextStyle::Heading);
	hud.PrepareText(BOSS_INCOMING_SUB_TEXT, ToPixels(BOSS_INCOMING_SUB_SIZE, scale));
	hud.PrepareText(CONTROLS_MOVE_TEXT, ToPixels(CONTROLS_HINT_SIZE, scale));
	hud.PrepareText(CONTROLS_TIMING_TEXT, ToPixels(CONTROLS_HINT_SIZE, scale));
	// ゲームオーバー・クリアの札の文字
	for (const wchar_t* const text : { RESULT_RETRY_TEXT, RESULT_BOSS_RETRY_TEXT, RESULT_TITLE_TEXT })
	{
		hud.PrepareText(text, ToPixels(RESULT_LABEL_SIZE, scale));
	}
	hud.PrepareText(RESULT_RETRY_KEY_TEXT, ToPixels(RESULT_KEY_SIZE, scale));
	hud.PrepareText(RESULT_TITLE_KEY_TEXT, ToPixels(RESULT_KEY_SIZE, scale));
	for (const BossAttackText& text : BOSS_ATTACK_TEXTS)
	{
		hud.PrepareText(text.name, ToPixels(BOSS_CAST_SIZE, scale), TextStyle::Heading);
		if (text.hint != nullptr)
		{
			hud.PrepareText(text.hint, ToPixels(BOSS_HINT_SIZE, scale));
		}
	}
	for (int remaining = 1; remaining <= Boss::MAX_BARRIER_HIT_COUNT; remaining++)
	{
		hud.PrepareText(MakeBarrierText(remaining), ToPixels(BOSS_HINT_SIZE, scale));
	}

	// 「Lv 1 → 2」のような段階の表示。強化を選べるのは MAX_LEVEL 回までなので、その数だけ用意すれば足りる
	for (int level = 1; level < Game::MAX_LEVEL; level++)
	{
		hud.PrepareText(MakeLevelText(level), ToPixels(UPGRADE_LEVEL_SIZE, scale));
	}

	// 画面の上のレベルの板の「Lv」と、結果の板の「Lv 3 / 8」
	hud.PrepareText(LEVEL_LABEL_TEXT, ToPixels(LEVEL_LABEL_SIZE, scale));
	hud.PrepareText(FIELD_TIMER_LABEL_TEXT, ToPixels(FIELD_TIMER_LABEL_SIZE, scale));
	for (int level = 0; level <= Game::MAX_LEVEL; level++)
	{
		hud.PrepareText(MakePlayerLevelText(level), ToPixels(RESULT_LEVEL_SIZE, scale), TextStyle::Heading);
	}
	hud.PrepareText(RESULT_TIME_LABEL_TEXT, ToPixels(RESULT_TIME_LABEL_SIZE, scale), TextStyle::Heading);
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
	hud.AddText(LOBBY_TITLE_TEXT, centerX, top + 8.0f * scale, ToPixels(LOBBY_HEADING_SIZE, scale), GOLD, TextAlign::Center, TextStyle::Heading);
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
		hud.AddText(LOBBY_DEPART_TEXT, centerX, bannerY, ToPixels(LOBBY_HEADING_SIZE, scale), GOLD, TextAlign::Center, TextStyle::Heading);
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

	// ロゴ：後ろに暗いかげりを敷き、太めの暗いふち取りも付けて、明るい月や空から浮かせる。
	// かげりは、外ほど大きく薄い丸い四角を何枚も重ねて、ふちへ向かって透明へ消えるようにする（形が「箱」に見えないように。
	// 前は 2 枚だけで、角の丸い箱がはっきり見えていた）
	const float logoTop = height * 0.045f + rise;
	const float logoHeight = 150.0f * scale;
	const float logoCenterY = logoTop + logoHeight * 0.5f;
	for (int i = 0; i < LOGO_SHADE_LAYERS; i++)
	{
		// 0 = いちばん外（大きく薄い）、最後 = いちばん内（小さい）。重なった所ほど濃くなる
		const float shrink = static_cast<float>(i) / static_cast<float>(LOGO_SHADE_LAYERS - 1);
		const float shadeWidth = width * (0.98f - 0.40f * shrink);
		const float shadeHeight = logoHeight * (1.45f - 0.75f * shrink);
		hud.AddRect(centerX - shadeWidth / 2.0f, logoCenterY - shadeHeight / 2.0f, shadeWidth, shadeHeight,
			XMFLOAT4(0.01f, 0.0f, 0.03f, LOGO_SHADE_LAYER_ALPHA * appear), shadeHeight * 0.5f);
	}
	hud.SetImageOutline(4.5f * scale, XMFLOAT4(0.05f, 0.02f, 0.09f, 0.90f));
	images.AddWord(hud, images.GetTitle(), centerX, logoTop, logoHeight, WithAlpha(WHITE, appear), TextAlign::Center);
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
	// メニューは、猫（画面の下 4 割）にかぶらないよう、ロゴのすぐ下にまとめて詰める（前は 7 行を真ん中に積み、「Esc：おわる」が猫の頭にかぶっていた）。
	// 「むずかしさ」の見出しは、札の左の三角の外に小さく出す（1 行減らす）
	const float tabWidth = 120.0f * scale;
	const float tabHeight = 34.0f * scale;
	const float tabGap = 10.0f * scale;
	const float tabsWidth = tabWidth * static_cast<float>(difficultyCount) + tabGap * static_cast<float>(difficultyCount - 1);
	// 行の間は TITLE_MENU_SPACING 倍に広げる（前は少し窮屈だった）。いちばん下の「おわる」が猫の頭（画面の 55% あたり）にかからない範囲
	const float tabTop = playTop + playHeight + 11.0f * scale * TITLE_MENU_SPACING;
	hud.AddText(L"むずかしさ", centerX - tabsWidth / 2.0f - 56.0f * scale, tabTop + 8.0f * scale, ToPixels(15.0f, scale), WithAlpha(GOLD, appear * 0.9f), TextAlign::Right);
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
			// 選んでいない札は、後ろの景色が透けて文字がまぎれないよう、板を濃いめにする
			AddStyledPanel(hud, tabLeft, tabTop, tabWidth, tabHeight, scale, appear, WithAlpha(PANEL_BORDER, 0.6f), WithAlpha(PANEL_FILL, 1.12f));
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
	// 難しさの説明と、変え方を 1 行にまとめる
	hud.AddText(std::wstring(difficultyText.description) + L"　（← → ／ 十字キーで変える）", centerX, tabTop + tabHeight + 6.0f * scale * TITLE_MENU_SPACING,
		ToPixels(16.0f, scale), WithAlpha(WHITE, appear), TextAlign::Center);

	// チュートリアルの行と、その下の真ん中に小さく「おわる」。猫の頭より上に収める
	// （「おわる」を右に 1 つだけ置くと、浮いて見えた）
	hud.AddText(L"T ／ △：チュートリアル（はじめての人はこちら）", centerX, tabTop + tabHeight + 30.0f * scale * TITLE_MENU_SPACING, ToPixels(19.0f, scale), WithAlpha(GOLD, appear), TextAlign::Center);
	hud.AddText(L"Esc：おわる", centerX, tabTop + tabHeight + 56.0f * scale * TITLE_MENU_SPACING, ToPixels(14.0f, scale), WithAlpha(SOFT_WHITE, appear * 0.85f), TextAlign::Center);

	// 下の帯：操作の早見表
	const float bandHeight = 44.0f * scale;
	AddBottomBand(hud, width, height, bandHeight, scale);
	hud.AddText(L"1P（黒猫）：W A S D＋左 Shift ／ 左スティック＋L1　　　2P（白猫）：矢印キー＋右 Shift ／ 右スティック＋R1",
		centerX, height - bandHeight + 10.0f * scale, ToPixels(18.0f, scale), SOFT_WHITE, TextAlign::Center);
}

void GameHud::AddTutorial(const Tutorial& tutorial, const HudImages& images, HudRenderer& hud, float width, float height, float scale)
{
	const int stepIndex = static_cast<int>(tutorial.GetStep());
	const TutorialStepText& stepText = TUTORIAL_STEP_TEXTS[stepIndex];
	const float centerX = width / 2.0f;

	const float panelWidth = 860.0f * scale;
	const float panelHeight = 132.0f * scale;
	const float top = 14.0f * scale;
	AddStyledPanel(hud, centerX - panelWidth / 2.0f, top, panelWidth, panelHeight, scale, 1.0f);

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
		// 指示は本文なのでゴシック。キーがある手順は、境目にひし形を置いて、左に「すること」（白）、右に「使うキー」（金）を並べる
		const int fontPx = ToPixels(TUTORIAL_INSTRUCTION_SIZE, scale);
		const float rowTop = top + 32.0f * scale;
		if (stepText.keys == nullptr)
		{
			hud.AddText(stepText.lead, centerX, rowTop, fontPx, WHITE, TextAlign::Center);
		}
		else
		{
			const float anchorX = centerX + stepText.keysShift * scale;
			const float halfGap = TUTORIAL_KEY_GAP * scale / 2.0f;
			const float diamondSize = 10.0f * scale;
			hud.AddText(stepText.lead, anchorX - halfGap, rowTop, fontPx, WHITE, TextAlign::Right);
			hud.AddDiamond(anchorX, rowTop + static_cast<float>(fontPx) * 0.75f, diamondSize, diamondSize, GOLD, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f), 0.0f);
			hud.AddText(stepText.keys, anchorX + halfGap, rowTop, fontPx, GOLD, TextAlign::Left);
		}
	}
	hud.AddText(stepText.hint, centerX, top + 76.0f * scale, ToPixels(TUTORIAL_HINT_SIZE, scale), SOFT_WHITE, TextAlign::Center);

	// 進み具合のゲージ。できたら緑にして「できた！」と出す
	if (!tutorial.IsFinished())
	{
		const float barWidth = 520.0f * scale;
		const float barHeight = 10.0f * scale;
		const float barLeft = centerX - barWidth / 2.0f;
		const float barTop = top + 110.0f * scale;
		const XMFLOAT4 doneColor(0.35f, 1.0f, 0.45f, 1.0f);
		hud.AddRect(barLeft, barTop, barWidth, barHeight, SLOT_COLOR, 5.0f * scale);
		hud.AddBar(barLeft + 1.5f * scale, barTop + 1.5f * scale, (barWidth - 3.0f * scale) * tutorial.GetProgress(), barHeight - 3.0f * scale,
			tutorial.IsShowingCleared() ? doneColor : GOLD, 4.0f * scale);
		if (tutorial.IsShowingCleared())
		{
			images.AddWord(hud, images.GetGood(), centerX, height * 0.33f, 150.0f * scale, WHITE, TextAlign::Center);
		}
	}

	hud.AddText(L"Esc：タイトルへ", width - MARGIN * scale, height - 40.0f * scale, ToPixels(17.0f, scale), SOFT_WHITE, TextAlign::Right);
}

void GameHud::AddStatus(const Game& game, const GameView& view, const HudImages& images, HudRenderer& hud, float width, float scale, float hurtFlash)
{
	const float margin = MARGIN * scale;
	// 左上：HP。1マスが 1 ぶん。残りが少なくなると赤くする
	const int maxHp = game.GetPartyMaxHp();
	// マスが上限より多いとき（やさしい 12・最大 HP のスキル）は、幅と間を同じ割合で縮めて、板の長さを上限に収める
	// （伸びた板が、ボス戦の体力の板の左端の飾りにかかっていた）
	const float fitScale = (maxHp > HP_SEGMENT_FIT_COUNT) ? static_cast<float>(HP_SEGMENT_FIT_COUNT) / static_cast<float>(maxHp) : 1.0f;
	const float segmentWidth = HP_SEGMENT_WIDTH * scale * fitScale;
	const float segmentHeight = HP_SEGMENT_HEIGHT * scale;
	const float segmentGap = HP_SEGMENT_GAP * scale * fitScale;

	const int hp = game.GetPartyHp();
	const float labelWidth = 52.0f * scale;
	const float panelWidth = labelWidth + static_cast<float>(maxHp) * (segmentWidth + segmentGap) + 20.0f * scale;

	// 残りが少ないときは、板のふちとマスを、心臓の鼓動のように脈打たせる（目のはしでも「危ない」と分かるように）
	constexpr int LOW_HP_THRESHOLD = 3;
	const bool isLowHp = (hp <= LOW_HP_THRESHOLD);
	const float heartbeat = isLowHp ? 0.5f + 0.5f * std::sin(game.GetElapsedSec() * LOW_HP_PULSE_SPEED) : 0.0f;

	// 食らった瞬間は、HP の板を横にゆらして、赤いふちを光らせる（減ったことに目が行くように）
	const float hpLeft = margin + std::sin(hurtFlash * 28.0f) * 8.0f * scale * hurtFlash;
	const float panelHeight = 40.0f * scale;
	if (hurtFlash > 0.0f || isLowHp)
	{
		// 板のまわりに、赤い光のにじみを敷く
		const float glow = std::max(hurtFlash, heartbeat * 0.55f);
		const float spread = 5.0f * scale;
		hud.AddRect(hpLeft - spread, margin - spread, panelWidth + spread * 2.0f, panelHeight + spread * 2.0f, WithAlpha(RED, 0.45f * glow), 13.0f * scale);
	}
	// 回復の玉の光が着いた瞬間は、HP の板のまわりを、回復の玉と同じ桃白に光らせる
	const float healFlash = view.GetImpact().GetHealFlash();
	if (healFlash > 0.0f)
	{
		const float spread = 6.0f * scale;
		hud.AddRect(hpLeft - spread, margin - spread, panelWidth + spread * 2.0f, panelHeight + spread * 2.0f, WithAlpha(HEAL_COLOR, 0.5f * healFlash), 13.0f * scale);
	}
	const XMFLOAT4 hpBorder = isLowHp ? LerpColor(PANEL_BORDER, PANEL_BORDER_DANGER, heartbeat) : PANEL_BORDER;
	AddStyledPanel(hud, hpLeft, margin, panelWidth, panelHeight, scale, 1.0f, (hurtFlash > 0.0f) ? PANEL_BORDER_DANGER : hpBorder);
	images.AddWord(hud, images.GetHp(), hpLeft + 8.0f * scale, margin + 3.0f * scale, 34.0f * scale, WHITE, TextAlign::Left);

	// マス：暗いくぼみ（受け皿）の上に、つやのある棒を置く。残りが少ないときは赤にして、明るさを脈打たせる
	const XMFLOAT4 filled = isLowHp ? LerpColor(RED, XMFLOAT4(1.0f, 0.55f, 0.40f, 1.0f), heartbeat * 0.6f) : GOLD;
	const float segmentTop = margin + 12.0f * scale;
	const float inset = 2.0f * scale;
	for (int i = 0; i < maxHp; i++)
	{
		const float x = hpLeft + labelWidth + static_cast<float>(i) * (segmentWidth + segmentGap);
		hud.AddRect(x, segmentTop, segmentWidth, segmentHeight, SLOT_COLOR, 4.0f * scale);
		if (i < hp)
		{
			hud.AddBar(x + inset, segmentTop + inset, segmentWidth - inset * 2.0f, segmentHeight - inset * 2.0f, filled, 3.0f * scale);
		}
		else if (i < hp + view.GetImpact().GetHurtAmount() && hurtFlash > 0.0f)
		{
			// 今なくなったマスは、白く光ってから縮んで消える（どこが減ったかが分かるように）。
			// 2 回分減ったとき（2 体が同時に食らった・重い攻撃）は、減ったマスを全部光らせる（「−2」がマスの数で読める）
			const float shrink = (1.0f - hurtFlash) * (segmentHeight - inset * 2.0f) * 0.5f;
			hud.AddRect(x + inset, segmentTop + inset + shrink, segmentWidth - inset * 2.0f, segmentHeight - inset * 2.0f - shrink * 2.0f,
				XMFLOAT4(1.0f, 0.95f, 0.85f, hurtFlash), 3.0f * scale);
		}
	}

	// HP の板の下に、持っているスキルを「記号 + 段階の点（◆◆◇）」の小さな札で横に並べる（取った順ではなく、種類の順）。
	// 文字の列（「はさみ雷 Lv2」）は、左上に縦に長くのびて遊ぶ場所を隠したので、HP の板と同じ作法の、低い 1 段の板にした。
	// 名前は、選ぶ画面のカードで記号と一緒に覚える
	{
		const int ownedCount = CountOwnedSkills(game);
		if (ownedCount > 0)
		{
			const float slotWidth = SKILL_SLOT_WIDTH * scale;
			const float rowHeight = SKILL_ROW_HEIGHT * scale;
			const float rowPadding = SKILL_ROW_PADDING * scale;
			const float rowTop = margin + panelHeight + SKILL_ROW_GAP * scale;
			const float rowWidth = slotWidth * static_cast<float>(ownedCount) + rowPadding * 2.0f;
			AddStyledPanel(hud, hpLeft, rowTop, rowWidth, rowHeight, scale, SKILL_ROW_ALPHA);
			const float pipSize = SKILL_PIP_SIZE * scale;
			const float iconCenterY = rowTop + rowHeight * 0.40f;
			const float pipCenterY = rowTop + rowHeight - pipSize * 0.5f - 5.0f * scale;
			AddSkillIcons(game, hud, hpLeft + rowPadding, slotWidth, iconCenterY, pipCenterY, scale, 1.0f);
		}
	}

	// 明るい床の上でも文字が沈まないよう、ステージとスコアの後ろにも HP と同じ暗い板を敷く
	const float statusHeight = STATUS_TEXT_HEIGHT * scale;
	const float statusTop = margin - 2.0f * scale;
	const float platePadding = 14.0f * scale;
	const float plateHeight = SCORE_PLATE_HEIGHT * scale;

	// 真ん中上：レベル（「Lv 3 / 8」）。ボス戦では、同じ場所にボスの HP を出すので、こちらは出さない。
	// 数は SCORE と同じ英字の飾り書体の数字の画像、「Lv」は画像が無いのでゴシックの小さな金の文字（数字が主役）。
	// レベルが上がった瞬間は板のまわりを金に光らせ、経験値の光が棒に着いた瞬間は棒を明るくする
	if (!game.IsBossStage())
	{
		const float levelPlateWidth = LEVEL_PLATE_WIDTH * scale;
		const float plateLeft = (width - levelPlateWidth) / 2.0f;
		const float levelUpFlash = view.GetImpact().GetLevelUpFlash();
		if (levelUpFlash > 0.0f)
		{
			const float spread = 7.0f * scale;
			hud.AddRect(plateLeft - spread, margin - spread, levelPlateWidth + spread * 2.0f, plateHeight + spread * 2.0f,
				WithAlpha(GOLD, 0.6f * levelUpFlash), 14.0f * scale);
		}
		AddStyledPanel(hud, plateLeft, margin, levelPlateWidth, plateHeight, scale, 1.0f, LerpColor(PANEL_BORDER, PANEL_BORDER_STRONG, levelUpFlash));
		const float digitHeight = LEVEL_DIGIT_HEIGHT * scale;
		const float numberWidth = images.MeasureLine(nullptr, game.GetLevel(), Game::MAX_LEVEL, digitHeight);
		const float lvLabelWidth = LEVEL_LABEL_WIDTH * scale;
		const float labelGap = LEVEL_LABEL_GAP * scale;
		const float rowLeft = width / 2.0f - (lvLabelWidth + labelGap + numberWidth) / 2.0f;
		hud.AddText(LEVEL_LABEL_TEXT, rowLeft, margin + LEVEL_LABEL_TOP * scale, ToPixels(LEVEL_LABEL_SIZE, scale), GOLD, TextAlign::Left);
		images.AddLine(hud, nullptr, game.GetLevel(), Game::MAX_LEVEL, rowLeft + lvLabelWidth + labelGap, margin + (plateHeight - digitHeight) * 0.5f, digitHeight,
			WHITE, TextAlign::Left);

		// 板のすぐ下に、次のレベルまでの経験値の棒（金 = 強化の役割）。上がりきったら満タン
		const float barTop = margin + plateHeight + EXP_BAR_GAP * scale;
		const float barHeight = EXP_BAR_HEIGHT * scale;
		const float barLeft = plateLeft;
		const float ratio = (game.GetExpToNext() > 0)
			? std::clamp(static_cast<float>(game.GetExp()) / static_cast<float>(game.GetExpToNext()), 0.0f, 1.0f) : 1.0f;
		const float barFlash = std::max(view.GetImpact().GetExpBarFlash(), levelUpFlash);
		if (barFlash > 0.0f)
		{
			const float spread = 4.0f * scale;
			hud.AddRect(barLeft - spread, barTop - spread, levelPlateWidth + spread * 2.0f, barHeight + spread * 2.0f, WithAlpha(GOLD, 0.45f * barFlash), barHeight);
		}
		hud.AddRect(barLeft - 1.0f, barTop - 1.0f, levelPlateWidth + 2.0f, barHeight + 2.0f, WithAlpha(PANEL_BORDER, 0.9f), barHeight * 0.5f);
		hud.AddRect(barLeft, barTop, levelPlateWidth, barHeight, SLOT_COLOR, barHeight * 0.5f);
		hud.AddBar(barLeft, barTop, levelPlateWidth * ratio, barHeight, LerpColor(GOLD, EXP_BAR_FLASH_COLOR, barFlash), barHeight * 0.5f);

		// むずかしいの広場だけ、経験値の棒のすぐ下に「ボスまで 1:23」（時間切れなら、その時点のスキルでボス戦）
		if (game.IsFieldTimerShown())
		{
			AddFieldTimer(game, images, hud, width, barTop + barHeight + FIELD_TIMER_GAP * scale, scale);
		}
	}

	// 右上：スコア。入った得点は、倒した場所から光が飛んできて着いた瞬間に足す（光と数字の増え方がつながって見えるように）。
	// まだ飛んでいる光のぶんは、表示から引いておく
	int pendingScore = 0;
	int arrivedScore = 0;
	float bump = 0.0f;
	float youngestArrivedSec = ImpactEffects::SCORE_SHOW_SEC;
	for (const ScoreGain& gain : view.GetImpact().GetScoreGains())
	{
		const float arrivedSec = gain.ageSec - ImpactEffects::SCORE_FLY_SEC;
		if (arrivedSec < 0.0f)
		{
			pendingScore += gain.value;
			continue;
		}
		arrivedScore += gain.value;
		youngestArrivedSec = std::min(youngestArrivedSec, arrivedSec);
		const float remaining = std::max(1.0f - arrivedSec / SCORE_BUMP_SEC, 0.0f);
		bump = std::max(bump, remaining * remaining);
	}
	const int shownScore = std::max(game.GetScore() - pendingScore, 0);

	// 板の幅は、弾ませて大きくした文字に合わせる（文字が板からはみ出さないように）
	const float scoreWidth = images.MeasureLine(&images.GetScore(), shownScore, NO_NUMBER, statusHeight * (1.0f + SCORE_BUMP_SCALE * bump));
	const float scorePlateLeft = width - margin - scoreWidth - platePadding;
	// 着いた瞬間は、板のまわりを金色に光らせる
	if (bump > 0.0f)
	{
		const float spread = 6.0f * scale;
		hud.AddRect(scorePlateLeft - spread, margin - spread, scoreWidth + platePadding * 2.0f + spread * 2.0f, plateHeight + spread * 2.0f,
			WithAlpha(GOLD, 0.55f * bump), 14.0f * scale);
	}
	AddStyledPanel(hud, scorePlateLeft, margin, scoreWidth + platePadding * 2.0f, plateHeight, scale, 1.0f,
		LerpColor(PANEL_BORDER, PANEL_BORDER_STRONG, bump));
	// 数字を弾ませる（右端と縦の真ん中はそのままで、大きくする）
	const float bumpedHeight = statusHeight * (1.0f + SCORE_BUMP_SCALE * bump);
	images.AddLine(hud, &images.GetScore(), shownScore, NO_NUMBER, width - margin, statusTop - (bumpedHeight - statusHeight) * 0.5f, bumpedHeight,
		LerpColor(WHITE, XMFLOAT4(1.25f, 1.15f, 0.9f, 1.0f), bump), TextAlign::Right);

	// SCORE の板のすぐ下（右寄せ）に「+100」。続けて入ったときは足して 1 つにする。
	// （板の左に置くと、弾んだ SCORE の文字とぶつかり、STAGE の板にも近かった）
	if (arrivedScore > 0)
	{
		const float showProgress = youngestArrivedSec / ImpactEffects::SCORE_SHOW_SEC;
		constexpr float GAIN_FADE_START = 0.6f;
		const float gainAlpha = (showProgress < GAIN_FADE_START) ? 1.0f : std::max(1.0f - (showProgress - GAIN_FADE_START) / (1.0f - GAIN_FADE_START), 0.0f);
		const float gainHeight = SCORE_GAIN_TEXT_HEIGHT * scale * (1.0f + 0.25f * bump);
		const float gainRight = width - margin - 2.0f * scale;
		const float gainTop = margin + plateHeight + 2.0f * scale;
		const float numberWidth = images.MeasureLine(nullptr, arrivedScore, NO_NUMBER, gainHeight);
		hud.SetImageOutline(2.5f * scale, XMFLOAT4(0.02f, 0.01f, 0.03f, gainAlpha));
		images.AddLine(hud, nullptr, arrivedScore, NO_NUMBER, gainRight, gainTop, gainHeight, WithAlpha(WHITE, gainAlpha), TextAlign::Right);
		hud.SetImageOutline(0.0f, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));

		// 「+」は、数字の画像に無いので、金の棒 2 本で描く（暗い縁を先に敷く）
		const float plusSize = gainHeight * 0.42f;
		const float plusThickness = std::max(plusSize * 0.26f, 2.0f);
		const float plusCenterX = gainRight - numberWidth - plusSize * 0.5f - 2.0f * scale;
		const float plusCenterY = gainTop + gainHeight * 0.52f;
		const float edge = 2.0f * scale;
		const XMFLOAT4 plusEdge(0.02f, 0.01f, 0.03f, gainAlpha);
		hud.AddRect(plusCenterX - plusSize / 2.0f - edge, plusCenterY - plusThickness / 2.0f - edge, plusSize + edge * 2.0f, plusThickness + edge * 2.0f, plusEdge, edge);
		hud.AddRect(plusCenterX - plusThickness / 2.0f - edge, plusCenterY - plusSize / 2.0f - edge, plusThickness + edge * 2.0f, plusSize + edge * 2.0f, plusEdge, edge);
		hud.AddRect(plusCenterX - plusSize / 2.0f, plusCenterY - plusThickness / 2.0f, plusSize, plusThickness, WithAlpha(GOLD, gainAlpha), 1.0f);
		hud.AddRect(plusCenterX - plusThickness / 2.0f, plusCenterY - plusSize / 2.0f, plusThickness, plusSize, WithAlpha(GOLD, gainAlpha), 1.0f);
	}
}

void GameHud::AddScoreOrbs(const GameView& view, const Camera& camera, HudRenderer& hud, float width, float height, float scale)
{
	// 行き先：SCORE の板のすぐ下、「+100」が出る所（着いた瞬間にそこへ「+100」が出るので、光と数がつながって見える）。
	// 前は SCORE の数字そのものをねらっていて、上へふくらむ道の途中で、光が SCORE の「S」の字の上を横切っていた
	const float plateBottom = (MARGIN + SCORE_PLATE_HEIGHT) * scale;
	const XMFLOAT2 target(width - (MARGIN + SCORE_ORB_TARGET_INSET) * scale, plateBottom + SCORE_GAIN_TEXT_HEIGHT * scale * 0.5f);
	// 光の中心は、この高さより上へ行かせない（上の HUD の板・文字に重ならないように）
	const float topLimit = plateBottom + SCORE_ORB_SIZE * scale * 0.5f;
	for (const ScoreGain& gain : view.GetImpact().GetScoreGains())
	{
		// 着いた後と、まだ飛び立っていない（待っている）間は描かない
		if (gain.ageSec >= ImpactEffects::SCORE_FLY_SEC || gain.ageSec < 0.0f)
		{
			continue;
		}
		XMFLOAT2 start;
		if (!ProjectToScreen(camera, gain.position, width, height, start))
		{
			continue;
		}

		// 光の玉と、少し後ろに 2 つの小さな尾。飛び立ちはゆっくり、着く手前で速くなる（吸い込まれるように）
		constexpr int TRAIL_COUNT = 3;
		constexpr float TRAIL_STEP = 0.07f;
		for (int i = TRAIL_COUNT - 1; i >= 0; i--)
		{
			const float t = std::clamp(gain.ageSec / ImpactEffects::SCORE_FLY_SEC - TRAIL_STEP * static_cast<float>(i), 0.0f, 1.0f);
			const float eased = t * t;
			const float x = start.x + (target.x - start.x) * eased;
			// 道を上へふくらませて、弧を描いて飛ぶ
			const float y = std::max(start.y + (target.y - start.y) * eased - std::sin(t * XM_PI) * SCORE_ORB_ARC * scale, topLimit);
			// 着く直前の 2 割で、小さくしぼんで「+100」に吸い込まれる
			const float arriveShrink = 1.0f - SCORE_ORB_ARRIVE_SHRINK * std::clamp((t - SCORE_ORB_ARRIVE_START) / (1.0f - SCORE_ORB_ARRIVE_START), 0.0f, 1.0f);
			const float sizeRatio = (1.0f - 0.3f * static_cast<float>(i)) * arriveShrink;
			const float alpha = 1.0f - 0.35f * static_cast<float>(i);
			const float glow = SCORE_ORB_SIZE * scale * sizeRatio;
			hud.AddRect(x - glow / 2.0f, y - glow / 2.0f, glow, glow, WithAlpha(GOLD, 0.30f * alpha), glow / 2.0f);
			const float mid = glow * 0.55f;
			hud.AddRect(x - mid / 2.0f, y - mid / 2.0f, mid, mid, WithAlpha(GOLD, 0.75f * alpha), mid / 2.0f);
			const float core = glow * 0.28f;
			hud.AddRect(x - core / 2.0f, y - core / 2.0f, core, core, XMFLOAT4(1.0f, 0.97f, 0.85f, alpha), core / 2.0f);
		}
	}
}

// 拾った玉の光：拾った場所から、経験値の玉は経験値の棒へ、回復の玉は HP の板へ、小さな光が弧を描いて飛ぶ（得点の光と同じ作法・小さめ）。
// 着いた瞬間に、行き先の棒・板が光る（AddStatus）
void GameHud::AddOrbLights(const Game& game, const GameView& view, const Camera& camera, HudRenderer& hud, float width, float height, float scale)
{
	const XMFLOAT2 expTarget(width / 2.0f, (MARGIN + SCORE_PLATE_HEIGHT + EXP_BAR_GAP + EXP_BAR_HEIGHT * 0.5f) * scale);
	const XMFLOAT2 healTarget((MARGIN + HP_HEAL_TARGET_X) * scale, (MARGIN + SCORE_PLATE_HEIGHT * 0.5f) * scale);
	for (const OrbGain& gain : view.GetImpact().GetOrbGains())
	{
		// ボス戦ではレベルの板が無いので、経験値の光は飛ばさない
		if (!gain.isHeal && game.IsBossStage())
		{
			continue;
		}
		XMFLOAT2 start;
		if (!ProjectToScreen(camera, gain.position, width, height, start))
		{
			continue;
		}
		const XMFLOAT2 target = gain.isHeal ? healTarget : expTarget;
		const XMFLOAT4 color = gain.isHeal ? HEAL_COLOR : GOLD;
		constexpr int TRAIL_COUNT = 3;
		constexpr float TRAIL_STEP = 0.08f;
		for (int i = TRAIL_COUNT - 1; i >= 0; i--)
		{
			// 飛び立ちはゆっくり、着く手前で速くなる（吸い込まれるように）。道を上へふくらませる
			const float t = std::clamp(gain.ageSec / ImpactEffects::ORB_FLY_SEC - TRAIL_STEP * static_cast<float>(i), 0.0f, 1.0f);
			const float eased = t * t;
			const float x = start.x + (target.x - start.x) * eased;
			const float y = start.y + (target.y - start.y) * eased - std::sin(t * XM_PI) * ORB_LIGHT_ARC * scale;
			const float sizeRatio = (1.0f - 0.3f * static_cast<float>(i)) * (1.0f - 0.5f * t);
			const float alpha = 1.0f - 0.35f * static_cast<float>(i);
			const float glow = ORB_LIGHT_SIZE * scale * sizeRatio;
			hud.AddRect(x - glow / 2.0f, y - glow / 2.0f, glow, glow, WithAlpha(color, 0.30f * alpha), glow / 2.0f);
			const float core = glow * 0.45f;
			hud.AddRect(x - core / 2.0f, y - core / 2.0f, core, core, WithAlpha(color, 0.9f * alpha), core / 2.0f);
		}
	}
}

// ボス戦の表示。MMORPG のボス戦と同じように、名前と HP を画面の上に、今ためている攻撃の名前と進み具合をその下に出す。
// 攻撃の名前が見えるので、何度か戦えば「この名前のときはこう動く」と覚えられる
void GameHud::AddBossStatus(const Game& game, const GameView& view, HudRenderer& hud, float width, float height, float scale)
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
	// 飾りの板：金色のふちに、左右のはしへ ひし形の飾りを付けて「ボスの札」らしくする
	const float plateLeft = barLeft - 18.0f * scale;
	const float plateTop = margin - 6.0f * scale;
	const float plateWidth = barWidth + 36.0f * scale;

	// 攻撃をためている間は、同じ札を下へのばして、攻撃の名前と進み具合を HP の棒のすぐ下に入れる。
	// （前は別の板を下に出していて、ボスの頭にかぶっていた。札を 1 つにまとめて、上に寄せる）
	const float progress = boss.GetStateProgress();
	const bool isCasting = (boss.GetState() == BossState::Casting);
	const float castAppear = isCasting ? EaseOut(progress / 0.08f) : 0.0f;
	constexpr float CAST_WARNING_PROGRESS = 0.8f;
	const bool isImminent = isCasting && (progress >= CAST_WARNING_PROGRESS);
	const float imminentFlash = isImminent ? 0.5f + 0.5f * std::sin(game.GetElapsedSec() * 22.0f) : 0.0f;
	const float plateHeight = (56.0f + BOSS_CAST_SECTION_HEIGHT * castAppear) * scale;
	// 出る直前（残り 2 割）は、札のふちを明るく点滅させて「もう来る」と知らせる
	const XMFLOAT4 plateBorder = isCasting ? LerpColor(PANEL_BORDER_STRONG, LerpColor(PANEL_BORDER_DANGER, XMFLOAT4(1.0f, 0.95f, 0.75f, 1.0f), imminentFlash), castAppear)
		: PANEL_BORDER_STRONG;
	AddStyledPanel(hud, plateLeft, plateTop, plateWidth, plateHeight, scale, 1.0f, plateBorder);
	const XMFLOAT4 noBorder(0.0f, 0.0f, 0.0f, 0.0f);
	const float cornerDiamond = 14.0f * scale;
	const float diamondY = plateTop + 28.0f * scale;
	hud.AddDiamond(plateLeft, diamondY, cornerDiamond, cornerDiamond * 1.6f, PANEL_BORDER_STRONG, noBorder, 0.0f);
	hud.AddDiamond(plateLeft + plateWidth, diamondY, cornerDiamond, cornerDiamond * 1.6f, PANEL_BORDER_STRONG, noBorder, 0.0f);
	AddHeadingOrnament(hud, centerX, margin + 9.0f * scale, 74.0f * scale, 40.0f * scale, scale, GOLD);
	hud.AddText(BOSS_NAME_TEXT, centerX, margin - 4.0f * scale, ToPixels(BOSS_NAME_SIZE, scale), WHITE, TextAlign::Center, TextStyle::Heading);

	// HP：暗い受け皿の上に、つやのある深い紅（えんじ）の棒。残りの端には、明るい切り口の線を入れる。
	// （前はサーモン色の赤で、攻撃の予告・溜めの帯の赤橙と同じ色みだった。紫寄りの紅にして、「赤橙 = 敵の攻撃」と見分ける）
	const float inset = 2.0f * scale;
	hud.AddRect(barLeft, barTop, barWidth, barHeight, SLOT_COLOR, 5.0f * scale);
	const float fillWidth = (barWidth - inset * 2.0f) * ratio;
	hud.AddBar(barLeft + inset, barTop + inset, fillWidth, barHeight - inset * 2.0f, BOSS_HP_COLOR, 4.0f * scale);
	if (ratio > 0.0f && ratio < 1.0f)
	{
		hud.AddRect(barLeft + inset + fillWidth - 1.0f * scale, barTop + inset, 2.0f * scale, barHeight - inset * 2.0f, XMFLOAT4(1.0f, 0.85f, 0.70f, 0.9f));
	}

	// 段階が変わる所（ここまで減らすと「ため咆哮」が来る）に、ひし形の目印を入れる。もう越えた段階は暗くする
	for (const float phaseRatio : Boss::PHASE_HP_RATIOS)
	{
		const float markerX = barLeft + barWidth * phaseRatio;
		const bool isPassed = (ratio <= phaseRatio);
		hud.AddRect(markerX - 1.0f * scale, barTop, 2.0f * scale, barHeight, XMFLOAT4(0.02f, 0.01f, 0.03f, 0.9f));
		hud.AddDiamond(markerX, barTop + barHeight + 1.0f * scale, 11.0f * scale, 13.0f * scale,
			isPassed ? XMFLOAT4(0.35f, 0.30f, 0.25f, 1.0f) : PANEL_BORDER_STRONG, XMFLOAT4(0.02f, 0.01f, 0.03f, 1.0f), 1.5f * scale);
	}

	// 知らせの帯（「あらわれた！」「ブレイク！」・ギミックの案内）は、ボスより下・合体ゲージより上に出す
	// （0.27 だと、ボスの頭にかぶっていた）
	const float bannerY = height * BOSS_BANNER_Y_RATIO;
	switch (boss.GetState())
	{
	case BossState::Casting:
	{
		// 詠唱：攻撃の名前と、出るまでの進み具合。ボスの札の中、HP の棒のすぐ下に入れる（札は上で、そのぶん下へのばしてある）
		const BossAttackText& text = BOSS_ATTACK_TEXTS[static_cast<int>(boss.GetAttack())];
		const float castWidth = BOSS_CAST_BAR_WIDTH * scale;
		float castLeft = centerX - castWidth / 2.0f;
		// 札が縦に長くならないよう、名前（左）と進み具合の棒（右）を 1 行に並べる
		const float castTop = barTop + barHeight + 10.0f * scale;
		const float castGap = 10.0f * scale;
		hud.AddText(text.name, centerX - castGap, castTop, ToPixels(BOSS_CAST_SIZE, scale), WithAlpha(WHITE, castAppear), TextAlign::Right, TextStyle::Heading);
		const float castBarHeight = 10.0f * scale;
		const float castBarTop = castTop + (BOSS_CAST_SIZE * scale - castBarHeight) / 2.0f + 2.0f * scale;
		castLeft = centerX + castGap;
		// 空の溝：細い金のふちと暗い下地を、いつも全部の長さで描く（前は下地が札の色にまぎれ、短い金の棒だけが浮いて「ゴミの線」に見えた）
		const float grooveBorder = std::max(1.0f * scale, 1.0f);
		hud.AddRect(castLeft - grooveBorder, castBarTop - grooveBorder, castWidth + grooveBorder * 2.0f, castBarHeight + grooveBorder * 2.0f,
			WithAlpha(XMFLOAT4(0.86f, 0.70f, 0.40f, 0.65f), castAppear), 6.0f * scale);
		hud.AddRect(castLeft, castBarTop, castWidth, castBarHeight, WithAlpha(XMFLOAT4(0.0f, 0.0f, 0.0f, 0.95f), castAppear), 5.0f * scale);
		const XMFLOAT4 castColor = LerpColor(XMFLOAT4(1.0f, 0.55f, 0.12f, 1.0f), XMFLOAT4(1.0f, 0.92f, 0.70f, 1.0f), imminentFlash);
		hud.AddBar(castLeft + 1.5f * scale, castBarTop + 1.5f * scale, (castWidth - 3.0f * scale) * progress, castBarHeight - 3.0f * scale,
			WithAlpha(castColor, castAppear), 4.0f * scale);

		// ギミックは、何をすればよいかを言葉でも出す（初めての人は、円の色だけでは分からないため）
		const float pulse = 0.75f + 0.25f * std::sin(game.GetElapsedSec() * 9.0f);
		if (boss.GetAttack() == BossAttack::BigRoar || text.hint != nullptr)
		{
			// 明るい床や予告の色の上でも読めるように、暗い板を敷く
			const float hintPlateWidth = BOSS_HINT_PLATE_WIDTH * scale;
			AddStyledPanel(hud, centerX - hintPlateWidth / 2.0f, bannerY - 8.0f * scale, hintPlateWidth, 48.0f * scale, scale, 1.0f, WithAlpha(PANEL_BORDER_STRONG, pulse));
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
	{
		// ブレイクの帯は、一瞬止まって粒がはじけた後（BREAK_BANNER_DELAY_SEC 後）に出す。
		// 場所は、ボスの尾や足元の金の円と重ならない、合体ゲージのすぐ上
		const float sinceBreakSec = view.GetSecondsSinceBossBroken() - GameView::BREAK_BANNER_DELAY_SEC;
		if (sinceBreakSec >= 0.0f)
		{
			AddBanner(hud, BOSS_BREAK_TEXT, centerX, height * BOSS_BREAK_BANNER_Y_RATIO, scale, EaseOut(sinceBreakSec / BANNER_APPEAR_SEC), GOLD);
		}
		break;
	}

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
		const float spread = 4.0f * scale;
		hud.AddRect(panelLeft - spread, panelTop - spread, panelWidth + spread * 2.0f, panelHeight + spread * 2.0f, WithAlpha(GOLD, 0.35f * pulse), 13.0f * scale);
		AddStyledPanel(hud, panelLeft, panelTop, panelWidth, panelHeight, scale, 1.0f, WithAlpha(PANEL_BORDER_STRONG, pulse), XMFLOAT4(0.10f, 0.075f, 0.05f, 0.90f));
		hud.AddText(FUSION_ACTIVE_TEXT, panelLeft + 12.0f * scale, panelTop + 9.0f * scale, ToPixels(FUSION_LABEL_SIZE, scale), GOLD, TextAlign::Left);
		hud.AddRect(barLeft, barTop, barWidth, 12.0f * scale, SLOT_COLOR, 6.0f * scale);
		hud.AddBar(barLeft + 1.5f * scale, barTop + 1.5f * scale, (barWidth - 3.0f * scale) * ratio, 9.0f * scale, (ratio < LOW_RATIO) ? RED : GOLD, 5.0f * scale);
		return;
	}

	// ふだん：かけらの数だけ印を金色にする。そろったら、板のふちを光らせて、押すボタンを上に出す
	const bool isReady = game.CanFuse();
	if (isReady)
	{
		const float spread = 4.0f * scale;
		hud.AddRect(panelLeft - spread, panelTop - spread, panelWidth + spread * 2.0f, panelHeight + spread * 2.0f, WithAlpha(GOLD, 0.35f * pulse), 13.0f * scale);
		const float plateWidth = 360.0f * scale;
		const float readyTop = panelTop - 58.0f * scale;
		AddStyledPanel(hud, centerX - plateWidth / 2.0f, readyTop - 6.0f * scale, plateWidth, 48.0f * scale, scale, 1.0f, WithAlpha(PANEL_BORDER_STRONG, pulse));
		hud.AddText(FUSION_READY_TEXT, centerX, readyTop, ToPixels(FUSION_READY_SIZE, scale), WithAlpha(GOLD, pulse), TextAlign::Center);
	}
	AddStyledPanel(hud, panelLeft, panelTop, panelWidth, panelHeight, scale, 1.0f, isReady ? WithAlpha(PANEL_BORDER_STRONG, pulse) : PANEL_BORDER);
	hud.AddText(FUSION_LABEL_TEXT, panelLeft + 14.0f * scale, panelTop + 9.0f * scale, ToPixels(FUSION_LABEL_SIZE, scale), isReady ? GOLD : SOFT_WHITE, TextAlign::Left);

	// かけらの印は、ひし形の宝石にする（集めたものは金色に光り、まだのものは暗いくぼみ）
	const float pipSize = FUSION_PIP_SIZE * scale;
	const float pipGap = FUSION_PIP_GAP * scale;
	const float pipCenterY = panelTop + panelHeight / 2.0f;
	for (int i = 0; i < Game::FUSION_SHARD_COST; i++)
	{
		const float x = panelLeft + labelWidth + static_cast<float>(i) * (pipSize + pipGap) + pipSize / 2.0f;
		const bool isFilled = (i < game.GetShardCount());
		hud.AddDiamond(x, pipCenterY, pipSize, pipSize * 1.25f, isFilled ? GOLD : SLOT_COLOR,
			isFilled ? XMFLOAT4(1.0f, 0.95f, 0.75f, 1.0f) : WithAlpha(PANEL_BORDER, 0.8f), 1.5f * scale);
	}
}

void GameHud::AddEnemyHpBars(const Game& game, const Camera& camera, HudRenderer& hud, float width, float height, float scale)
{
	// 出す棒を先に集める（重なりを調べてから、奥の物から描くため）
	struct EnemyBar
	{
		float left;
		float top;
		float width;
		float height;
		float ratio;
		float catFade;	// 猫に重なるほど 0（猫の体を棒で隠さないため）
	};

	// 猫（合体中は合体した 1 体）の体の真ん中の画面の位置と、内側の半径（画面上の猫の大きさに合わせる。カメラの寄り引きで変わるため）
	struct CatSpot
	{
		XMFLOAT2 center;
		float innerRadius;
	};
	CatSpot cats[Game::PLAYER_COUNT];
	int catSpotCount = 0;
	const int catCount = game.IsFused() ? 1 : Game::PLAYER_COUNT;
	for (int i = 0; i < catCount; i++)
	{
		const Vec2 position = game.GetPlayer(i).position;
		XMFLOAT2 foot;
		XMFLOAT2 head;
		if (!ProjectToScreen(camera, XMFLOAT3(position.x, GameView::GetCatBodyBottomHeight(), position.y), width, height, foot) ||
			!ProjectToScreen(camera, XMFLOAT3(position.x, GameView::GetCatBodyTopHeight(), position.y), width, height, head))
		{
			continue;
		}
		const float dx = head.x - foot.x;
		const float dy = head.y - foot.y;
		const float catPx = std::sqrt(dx * dx + dy * dy);
		const XMFLOAT2 body((foot.x + head.x) * 0.5f, (foot.y + head.y) * 0.5f);
		cats[catSpotCount] = { body, catPx * ENEMY_BAR_CAT_CLEAR_RATIO };
		catSpotCount++;
	}

	std::vector<EnemyBar> bars;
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

		// 小さい敵（追いかける敵・弾を撃つ敵）の棒は、細く短くする（固まったとき、棒が積み重なって猫と予告を隠した）
		const bool isSmall = (enemy.GetKind() == EnemyKind::Basic || enemy.GetKind() == EnemyKind::Ranged);
		const float barWidth = (isSmall ? ENEMY_SMALL_BAR_WIDTH : ENEMY_BAR_WIDTH) * scale;
		const float barHeight = (isSmall ? ENEMY_SMALL_BAR_HEIGHT : ENEMY_BAR_HEIGHT) * scale;
		// 棒の真ん中が猫に近いほど、うすくする（内側の半径より近ければ 0、外側より遠ければ 1、間はなめらかに）
		float catFade = 1.0f;
		for (int i = 0; i < catSpotCount; i++)
		{
			const float dx = screen.x - cats[i].center.x;
			const float dy = screen.y + barHeight * 0.5f - cats[i].center.y;
			const float distance = std::sqrt(dx * dx + dy * dy);
			const float inner = cats[i].innerRadius;
			const float outer = inner * ENEMY_BAR_CAT_FADE_RATIO;
			const float t = std::clamp((distance - inner) / std::max(outer - inner, 1.0f), 0.0f, 1.0f);
			catFade = std::min(catFade, t * t * (3.0f - 2.0f * t));
		}
		if (catFade <= 0.0f)
		{
			continue;
		}
		bars.push_back({ screen.x - barWidth / 2.0f, screen.y, barWidth, barHeight,
			static_cast<float>(enemy.GetHp()) / static_cast<float>(maxHp), catFade });
	}

	// 画面の上ほど奥（遊ぶときのカメラは斜め上から見下ろす）。奥の物から描き、手前の棒と重なる奥の棒はうすくする
	std::sort(bars.begin(), bars.end(), [](const EnemyBar& a, const EnemyBar& b) { return a.top < b.top; });
	const float frameMargin = 2.0f;
	for (size_t i = 0; i < bars.size(); i++)
	{
		const EnemyBar& bar = bars[i];
		bool isCovered = false;
		for (size_t j = i + 1; j < bars.size(); j++)
		{
			const EnemyBar& front = bars[j];
			const bool overlapsX = (bar.left - frameMargin < front.left + front.width + frameMargin) && (front.left - frameMargin < bar.left + bar.width + frameMargin);
			const bool overlapsY = (bar.top - frameMargin < front.top + front.height + frameMargin) && (front.top - frameMargin < bar.top + bar.height + frameMargin);
			isCovered |= (overlapsX && overlapsY);
		}
		const float alpha = (isCovered ? ENEMY_BAR_COVERED_ALPHA : 1.0f) * bar.catFade;

		// 減っても元の長さが分かるよう、下地はいつも全部の幅で描く
		// 暗い受け皿に、細い金色のふちを付けて、ほかの表示と同じ調子にする
		hud.AddRect(bar.left - 2.0f, bar.top - 2.0f, bar.width + 4.0f, bar.height + 4.0f, WithAlpha(PANEL_BORDER, 0.7f * alpha), 4.0f * scale);
		hud.AddRect(bar.left - 1.0f, bar.top - 1.0f, bar.width + 2.0f, bar.height + 2.0f, WithAlpha(SLOT_COLOR, SLOT_COLOR.w * alpha), 3.0f * scale);
		hud.AddBar(bar.left, bar.top, bar.width * bar.ratio, bar.height, XMFLOAT4(1.0f - bar.ratio * 0.8f, 0.25f + bar.ratio * 0.65f, 0.12f, 0.95f * alpha), 3.0f * scale);
	}
}

void GameHud::AddControlsHint(const Game& game, HudRenderer& hud, float width, float height, float scale)
{
	// 最初のステージの始めだけ出して、だんだん消す。
	// ボス戦の間は出さない（ボス戦から直接始めたとき、「おおネズミ王があらわれた！」の帯や「合体」の板に重なって読めなかった）
	const float elapsedSec = game.GetElapsedSec();
	if (game.IsBossStage() || game.GetLevel() > 0 || elapsedSec >= CONTROLS_HINT_SEC)
	{
		return;
	}
	const float alpha = std::min((CONTROLS_HINT_SEC - elapsedSec) / 2.0f, 1.0f);

	// 大きな板（幅 1010px）は、遊ぶ場所の下の 1 割を隠していた。板をやめて、影を付けた 1 行の文字にする。
	// 影は、少しずらした暗い文字を先に重ねて作る（明るい床の上でも読めるように、上下左右にも薄く敷く）
	// 1 行に全部（移動・弾のキー・すること・タイミング打ち）を詰めた長い文は、読み切れなかった。
	// 「すること」（白）と「タイミング打ち」（金。キーボードとコントローラーの両方）の 2 行に分けて短くする
	const float centerX = width / 2.0f;
	const float secondTop = height - CONTROLS_LINE_HEIGHT * scale - MARGIN * scale;
	const float firstTop = secondTop - CONTROLS_LINE_HEIGHT * scale;
	const XMFLOAT4 shadow(0.0f, 0.0f, 0.02f, 0.85f * alpha);
	const float offset = 1.5f * scale;
	const int fontPx = ToPixels(CONTROLS_HINT_SIZE, scale);
	const struct { const wchar_t* text; float top; XMFLOAT4 color; } lines[] =
	{
		{ CONTROLS_MOVE_TEXT, firstTop, WithAlpha(WHITE, alpha) },
		{ CONTROLS_TIMING_TEXT, secondTop, WithAlpha(GOLD, alpha) },
	};
	for (const auto& line : lines)
	{
		for (const XMFLOAT2 direction : { XMFLOAT2(-1.0f, 0.0f), XMFLOAT2(1.0f, 0.0f), XMFLOAT2(0.0f, -1.0f), XMFLOAT2(0.0f, 1.0f), XMFLOAT2(1.5f, 1.5f) })
		{
			hud.AddText(line.text, centerX + direction.x * offset, line.top + direction.y * offset, fontPx, shadow, TextAlign::Center);
		}
		hud.AddText(line.text, centerX, line.top, fontPx, line.color, TextAlign::Center);
	}
}

void GameHud::AddUpgradeChoice(const Game& game, const GameView& view, HudRenderer& hud, float width, float height, float scale)
{
	// 幕がすっと下りるように、少しずつ暗くする
	const float fade = std::min(game.GetStateElapsedSec() / 0.3f, 1.0f);
	// （0.55 だと、後ろの床の紋章や予告の線が透けて、カードの文字とまざった。選ぶ間は遊びが止まっているので、しっかり暗くする）
	hud.AddRect(0.0f, 0.0f, width, height, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.78f * fade));

	// 見出し「レベルアップ！」（大・金・明朝）と、その下の「強化を1つ選ぼう」（小・白）を 1 つのまとまりにする。
	// 前は 2 つの間が広く（0.17 と 0.32）、別々の 2 つの見出しに見えたので、大見出しを下げて間を詰めた
	hud.AddText(LEVEL_UP_TEXT, width / 2.0f, height * 0.20f, ToPixels(LEVEL_UP_SIZE, scale), WithAlpha(GOLD, fade), TextAlign::Center, TextStyle::Heading);
	// 両わきの飾りの内側の間（縦 720 のとき）。小見出しに「― あと n 回でボス」が付いて長くなったので、130 → 215 に広げた（文字に線がかからないように）
	constexpr float UPGRADE_TITLE_ORNAMENT_GAP = 215.0f;
	AddHeadingOrnament(hud, width / 2.0f, height * 0.32f + 16.0f * scale, UPGRADE_TITLE_ORNAMENT_GAP * scale, 80.0f * scale, scale, WithAlpha(GOLD, fade));
	// 今選んでいるのが何レベル目の強化か（LevelUp の知らせの value）。知らせをまだ受けていなければ、今のレベルで代わりにする
	const int reportedLevel = view.GetImpact().GetChoosingUpgradeLevel();
	const int choosingLevel = (reportedLevel > 0) ? reportedLevel : game.GetLevel();
	const int remainingToBoss = std::clamp(Game::MAX_LEVEL - choosingLevel, 0, Game::MAX_LEVEL - 1);
	hud.AddText(MakeUpgradeTitleText(remainingToBoss), width / 2.0f, height * 0.32f, ToPixels(UPGRADE_TITLE_SIZE, scale), WithAlpha(WHITE, fade), TextAlign::Center, TextStyle::Heading);

	const float cardWidth = 300.0f * scale;
	const float cardHeight = 216.0f * scale;
	const float cardGap = 30.0f * scale;
	const float totalWidth = cardWidth * Game::UPGRADE_CHOICE_COUNT + cardGap * (Game::UPGRADE_CHOICE_COUNT - 1);
	const float top = height * 0.44f;
	const int cursor = game.GetUpgradeCursor();

	// 3 枚とも初めて取るものなら、「NEW」は情報にならないので出さない。混ざっているときだけ、初めてのカードに「NEW」の札を付ける
	bool isAllNew = true;
	for (int i = 0; i < Game::UPGRADE_CHOICE_COUNT; i++)
	{
		isAllNew = isAllNew && (game.GetUpgradeLevel(game.GetUpgradeOffer(i)) == 0);
	}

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

		// カードは、少しずつ時間をずらして下からすっと出す（左から順に並ぶ）
		const float cardAppear = EaseOut((game.GetStateElapsedSec() - 0.08f * static_cast<float>(i)) / 0.35f);
		const float cardRise = (1.0f - cardAppear) * 30.0f * scale;
		const float cardAlpha = fade * cardAppear;

		// 選んでいるカードだけ、外側に金色の光をにじませ、ふちをゆっくり明滅させる
		const float pulse = isSelected ? (0.80f + 0.20f * std::sin(game.GetStateElapsedSec() * 6.0f)) : 0.40f;
		if (isSelected)
		{
			hud.AddRect(left - border * 2.0f, cardTop + cardRise - border * 2.0f, cardWidth + border * 4.0f, cardHeight + border * 4.0f,
				WithAlpha(GOLD, 0.22f * pulse * cardAlpha), 20.0f * scale);
		}
		hud.AddPanel(left, cardTop + cardRise, cardWidth, cardHeight,
			isSelected ? XMFLOAT4(0.11f, 0.085f, 0.05f, 0.96f * cardAlpha) : WithAlpha(PANEL_FILL, 1.1f * cardAlpha),
			WithAlpha(isSelected ? PANEL_BORDER_STRONG : PANEL_BORDER, pulse * cardAlpha * (isSelected ? 1.0f : 1.4f)),
			12.0f * scale, border * 0.6f, PANEL_SHADOW_PX * scale);
		// 内側の細い金の線（二重の枠）と、その 4 つの角の小さなひし形。HUD の金の縁の板と同じ作法で、平たい板を「札」に見せる。
		// 選んでいないカードは線を薄くして、選んでいるカードとの差を保つ
		{
			const float inset = UPGRADE_INNER_FRAME_INSET * scale;
			const float innerLeft = left + inset;
			const float innerTop = cardTop + cardRise + inset;
			const float innerWidth = cardWidth - inset * 2.0f;
			const float innerHeight = cardHeight - inset * 2.0f;
			const float frameAlpha = (isSelected ? 0.55f * pulse : 0.22f) * cardAlpha;
			hud.AddPanel(innerLeft, innerTop, innerWidth, innerHeight, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f), WithAlpha(PANEL_BORDER_STRONG, frameAlpha),
				8.0f * scale, std::max(1.0f * scale, 1.0f), 0.0f);
			const float cornerSize = 7.0f * scale;
			const XMFLOAT4 cornerColor = WithAlpha(isSelected ? GOLD : PANEL_BORDER, cardAlpha * (isSelected ? 1.0f : 1.6f));
			for (const float cornerX : { innerLeft, innerLeft + innerWidth })
			{
				for (const float cornerY : { innerTop, innerTop + innerHeight })
				{
					hud.AddDiamond(cornerX, cornerY, cornerSize, cornerSize, cornerColor, XMFLOAT4(0.02f, 0.01f, 0.03f, cardAlpha), 1.0f * scale);
				}
			}
		}
		// カードの上のはしに、小さなひし形の飾り
		hud.AddDiamond(centerX, cardTop + cardRise, 12.0f * scale, 12.0f * scale, WithAlpha(isSelected ? GOLD : PANEL_BORDER, cardAlpha),
			XMFLOAT4(0.02f, 0.01f, 0.03f, cardAlpha), 1.5f * scale);
		const float textTop = cardTop + cardRise;

		// 強化の記号：金のふちの丸い台の上に、Hud.hlsl の式で描く（画像は使えない）。
		// 選んでいるカードは金に光らせ、ほかはくすんだ色にする（どれを選んでいるかが、記号の色でも分かる）
		const float medallionCenterY = textTop + UPGRADE_MEDALLION_Y * scale;
		const float medallionRadius = UPGRADE_MEDALLION_RADIUS * scale;
		const float rim = 2.5f * scale;
		hud.AddRect(centerX - medallionRadius - rim, medallionCenterY - medallionRadius - rim, (medallionRadius + rim) * 2.0f, (medallionRadius + rim) * 2.0f,
			WithAlpha(isSelected ? PANEL_BORDER_STRONG : PANEL_BORDER, cardAlpha * (isSelected ? 0.95f : 1.2f)), medallionRadius + rim);
		hud.AddRect(centerX - medallionRadius, medallionCenterY - medallionRadius, medallionRadius * 2.0f, medallionRadius * 2.0f,
			isSelected ? XMFLOAT4(0.17f, 0.11f, 0.05f, cardAlpha) : XMFLOAT4(0.03f, 0.025f, 0.05f, cardAlpha), medallionRadius);
		const XMFLOAT4 iconColor = isSelected ? XMFLOAT4(1.0f, 0.80f, 0.32f, cardAlpha) : XMFLOAT4(0.55f, 0.50f, 0.44f, cardAlpha);
		hud.AddIcon(label.icon, centerX, medallionCenterY, UPGRADE_ICON_SIZE * scale, iconColor,
			XMFLOAT4(0.02f, 0.01f, 0.03f, 0.9f * cardAlpha), isSelected ? 0.45f * pulse : 0.0f);

		// 名前と、区切りの線と、説明。名前も本文と同じゴシックにする（明朝の名前とゴシックの説明が 1 枚の中で混ざっていた）
		hud.AddText(label.name, centerX, textTop + 106.0f * scale, ToPixels(UPGRADE_NAME_SIZE, scale), WithAlpha(WHITE, brightness * cardAlpha), TextAlign::Center);
		const float dividerWidth = cardWidth * 0.5f;
		hud.AddRect(centerX - dividerWidth / 2.0f, textTop + 152.0f * scale, dividerWidth, std::max(1.0f * scale, 1.0f), WithAlpha(PANEL_BORDER, cardAlpha * brightness));
		hud.AddText(label.description, centerX, textTop + 162.0f * scale, ToPixels(UPGRADE_DESCRIPTION_SIZE, scale), WithAlpha(SOFT_WHITE, brightness * cardAlpha), TextAlign::Center);

		// 持っている強化は、下に段階を出す。初めてのものは、ほかに持っている強化が並んでいるときだけ、右上に「NEW」の札
		const int level = game.GetUpgradeLevel(kind);
		if (level > 0)
		{
			hud.AddText(MakeLevelText(level), centerX, textTop + 186.0f * scale, ToPixels(UPGRADE_LEVEL_SIZE, scale), WithAlpha(GOLD, brightness * cardAlpha), TextAlign::Center);
		}
		else if (!isAllNew)
		{
			const float badgeWidth = 58.0f * scale;
			const float badgeHeight = 26.0f * scale;
			const float badgeLeft = left + cardWidth - badgeWidth - 10.0f * scale;
			const float badgeTop = textTop + 10.0f * scale;
			AddStyledPanel(hud, badgeLeft, badgeTop, badgeWidth, badgeHeight, scale, cardAlpha, PANEL_BORDER_STRONG, XMFLOAT4(0.30f, 0.20f, 0.06f, 0.95f));
			hud.AddText(UPGRADE_NEW_TEXT, badgeLeft + badgeWidth / 2.0f, badgeTop + 1.0f * scale, ToPixels(UPGRADE_LEVEL_SIZE, scale), WithAlpha(GOLD, cardAlpha), TextAlign::Center);
		}

		if (isSelected)
		{
			// カーソルの▼は、上下に小さくはずませて「ここを選んでいる」と目を引く
			const float bob = std::sin(game.GetStateElapsedSec() * 5.0f) * 4.0f * scale;
			hud.AddText(UPGRADE_CURSOR_TEXT, centerX, textTop - 44.0f * scale + bob, ToPixels(UPGRADE_CURSOR_SIZE, scale), WithAlpha(GOLD, cardAlpha), TextAlign::Center);
		}
	}

	// 出てすぐは操作を受け付けないので、受け付けるようになってから案内を出す
	if (game.GetStateElapsedSec() >= Game::UPGRADE_ACCEPT_DELAY_SEC)
	{
		hud.AddText(UPGRADE_HINT_TEXT, width / 2.0f, top + cardHeight + 34.0f * scale, ToPixels(UPGRADE_HINT_SIZE, scale), SOFT_WHITE, TextAlign::Center);
	}
}

void GameHud::AddResult(const Game& game, const GameView& view, const HudImages& images, HudRenderer& hud, float width, float height, float scale, bool isCleared)
{
	// 1 枚の画面として組む：上 = 題（GAME OVER / CLEAR）、真ん中 = 猫（カメラが写す。何も重ねない）、下 = 結果の板と、次の操作の札。
	// （前は、暗くした画面の真ん中に文字を積んだだけで、画面の構成が無かった）
	const float elapsedSec = game.GetStateElapsedSec();
	const float fade = std::min(elapsedSec / RESULT_FADE_SEC, 1.0f);
	const float centerX = width / 2.0f;

	// 全体を少し暗くし、上と下をさらに暗くして、題と結果の帯を作る（真ん中の猫は明るいまま残す）
	hud.AddRect(0.0f, 0.0f, width, height, XMFLOAT4(0.0f, 0.0f, 0.01f, (isCleared ? 0.30f : 0.45f) * fade));
	constexpr int BAND_LAYERS = 6;
	for (int i = 0; i < BAND_LAYERS; i++)
	{
		// 外ほど濃く、内へ向かって薄く消える帯を重ねる（境目が線に見えないように）
		const float ratio = static_cast<float>(i + 1) / static_cast<float>(BAND_LAYERS);
		hud.AddRect(0.0f, 0.0f, width, height * 0.36f * ratio, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.10f * fade));
		hud.AddRect(0.0f, height * (1.0f - 0.40f * ratio), width, height * 0.40f * ratio, XMFLOAT4(0.0f, 0.0f, 0.02f, 0.11f * fade));
	}

	// 題：上から少し下りてきて止まる。ゲームオーバーは、色の役割（赤・橙 = 敵の攻撃だけ）に従い、赤ではなく、夜の色に沈めた銀にする
	const float titleAppear = EaseOut(elapsedSec / 0.6f);
	const float titleTop = height * 0.06f - (1.0f - titleAppear) * 20.0f * scale;
	const float titleHeight = 150.0f * scale;
	// （金の画像に掛けるので、青をかなり上げないと銀に見えない）
	const XMFLOAT4 gameOverTint(0.66f, 0.80f, 2.8f, 1.0f);
	hud.SetImageOutline(4.0f * scale, XMFLOAT4(0.02f, 0.01f, 0.05f, 0.85f * fade));
	images.AddWord(hud, isCleared ? images.GetClear() : images.GetGameOver(), centerX, titleTop, titleHeight,
		WithAlpha(isCleared ? WHITE : gameOverTint, fade), TextAlign::Center);
	hud.SetImageOutline(0.0f, XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f));
	// 題の下に、横へ伸びる細い線とひし形
	const float ruleY = titleTop + titleHeight + 6.0f * scale;
	const float ruleLength = 300.0f * scale * EaseOut((elapsedSec - 0.2f) / 0.5f);
	AddHeadingOrnament(hud, centerX, ruleY, 14.0f * scale, ruleLength, scale, WithAlpha(isCleared ? GOLD : SOFT_WHITE, fade * 0.8f));

	// 結果の板：左に到達したステージ、右に得点。少し遅れて下からすっと出す
	const float resultAppear = EaseOut((elapsedSec - 0.4f) / 0.5f) * fade;
	const float resultRise = (1.0f - resultAppear) * 16.0f * scale;
	const float lineHeight = 46.0f * scale;
	// 左の欄はレベル（「Lv 3 / 8」）。【仮の表示】文字の画像に「Lv」が無いので、パソコンの書体で出している
	const float stageWidth = RESULT_LEVEL_WIDTH * scale;
	const float scoreWidth = images.MeasureLine(&images.GetScore(), game.GetScore(), NO_NUMBER, lineHeight);
	const float columnGap = 56.0f * scale;
	const float padding = 34.0f * scale;
	// 2 行目：「TIME 3:42」と、組んだスキルの記号の列（「別の組み方で、もう 1 回」へ誘う）。幅を先に測る
	const float playSec = (view.GetPlayElapsedSec() >= 0.0f) ? view.GetPlayElapsedSec() : game.GetElapsedSec();
	const int shownSec = static_cast<int>(playSec);
	const int minutes = shownSec / 60;
	const int seconds = shownSec % 60;
	const float timeDigitHeight = RESULT_TIME_DIGIT_HEIGHT * scale;
	const float colonWidth = timeDigitHeight * 0.28f;
	const float timeLabelWidth = (RESULT_TIME_LABEL_WIDTH + RESULT_TIME_LABEL_GAP) * scale;
	const float timeWidth = timeLabelWidth + images.MeasureLine(nullptr, minutes, NO_NUMBER, timeDigitHeight) + colonWidth
		+ images.MeasureLine(nullptr, seconds / 10, NO_NUMBER, timeDigitHeight) + images.MeasureLine(nullptr, seconds % 10, NO_NUMBER, timeDigitHeight);
	// 板は 1 行：左から「Lv 8 / 8 ｜ SCORE 27150 ｜ TIME 3:06 ｜ スキルの記号の列」。
	// （前は 2 行で、画面の縦の 68% から始まり、ボス戦で倒れたときの猫 2 体を隠していた。スキルの記号も HUD と同じ大きさで、何のスキルか読めなかった）
	// スキルの記号は HUD の RESULT_SKILL_SCALE 倍。板が画面の横に収まらないときは、収まるまで小さくし（HUD と同じ大きさまで）、それでも収まらなければ列を出さない
	int ownedCount = CountOwnedSkills(game);
	const float baseRowWidth = stageWidth + columnGap + scoreWidth + columnGap + timeWidth;
	const float maxPlateWidth = width - RESULT_SIDE_MARGIN * scale * 2.0f;
	float skillScale = RESULT_SKILL_SCALE;
	if (ownedCount > 0)
	{
		const float roomForSkills = maxPlateWidth - padding * 2.0f - baseRowWidth - columnGap;
		const float fitScale = roomForSkills / (SKILL_SLOT_WIDTH * scale * static_cast<float>(ownedCount));
		skillScale = std::min(skillScale, fitScale);
		if (skillScale < 1.0f)
		{
			ownedCount = 0;
		}
	}
	const float skillSlotWidth = SKILL_SLOT_WIDTH * scale * skillScale;
	const float skillsWidth = skillSlotWidth * static_cast<float>(ownedCount);
	const float rowWidth = baseRowWidth + ((ownedCount > 0) ? columnGap + skillsWidth : 0.0f);
	const float rowHeight = RESULT_ROW_HEIGHT * scale;

	const float plateWidth = rowWidth + padding * 2.0f;
	const float plateHeight = rowHeight;
	// 板と札 2 つを、まとめて画面の下へ寄せる（下から：余白・札・すき間・板）。真ん中の猫には何も重ねない
	const float chipHeight = 40.0f * scale;
	const float plateTop = height - (RESULT_BOTTOM_MARGIN + RESULT_CHIP_GAP + RESULT_ROW_HEIGHT) * scale - chipHeight + resultRise;
	const float plateLeft = centerX - plateWidth / 2.0f;
	AddStyledPanel(hud, plateLeft, plateTop, plateWidth, plateHeight, scale, resultAppear, isCleared ? PANEL_BORDER_STRONG : PANEL_BORDER);
	const XMFLOAT4 noBorder(0.0f, 0.0f, 0.0f, 0.0f);
	hud.AddDiamond(plateLeft, plateTop + rowHeight / 2.0f, 12.0f * scale, 18.0f * scale, WithAlpha(PANEL_BORDER_STRONG, resultAppear), noBorder, 0.0f);
	hud.AddDiamond(plateLeft + plateWidth, plateTop + rowHeight / 2.0f, 12.0f * scale, 18.0f * scale, WithAlpha(PANEL_BORDER_STRONG, resultAppear), noBorder, 0.0f);
	const float rowCenterY = plateTop + rowHeight / 2.0f;
	const float lineThickness = std::max(1.0f * scale, 1.0f);
	// 欄と欄の間の、縦の区切り線（細い線。今までと同じ形）
	const auto addDivider = [&](float dividerX)
	{
		hud.AddRect(dividerX, plateTop + 14.0f * scale, lineThickness, rowHeight - 28.0f * scale, WithAlpha(PANEL_BORDER, resultAppear * 1.5f));
	};

	// レベルと得点
	float x = centerX - rowWidth / 2.0f;
	const float lineTop = plateTop + (rowHeight - lineHeight) / 2.0f + 2.0f * scale;
	hud.AddText(MakePlayerLevelText(game.GetLevel()), x + stageWidth / 2.0f, lineTop + 4.0f * scale, ToPixels(RESULT_LEVEL_SIZE, scale),
		WithAlpha(WHITE, resultAppear * 0.8f), TextAlign::Center, TextStyle::Heading);
	x += stageWidth;
	addDivider(x + columnGap / 2.0f);
	x += columnGap;
	images.AddLine(hud, &images.GetScore(), game.GetScore(), NO_NUMBER, x, lineTop, lineHeight, WithAlpha(WHITE, resultAppear), TextAlign::Left);
	x += scoreWidth;
	addDivider(x + columnGap / 2.0f);
	x += columnGap;

	// 「TIME 3:42」
	const int timeLabelPx = ToPixels(RESULT_TIME_LABEL_SIZE, scale);
	hud.AddText(RESULT_TIME_LABEL_TEXT, x, rowCenterY - static_cast<float>(timeLabelPx) * 0.55f, timeLabelPx, WithAlpha(GOLD, resultAppear), TextAlign::Left, TextStyle::Heading);
	x += timeLabelWidth;
	// 数：分・「:」・秒の 10 の位・1 の位を、数字の画像で並べる（「:」の画像は無いので、小さな金の点 2 つ。ボスまでの時計と同じ作り）
	const float digitTop = rowCenterY - timeDigitHeight * 0.55f;
	const XMFLOAT4 digitTint = WithAlpha(WHITE, resultAppear);
	images.AddLine(hud, nullptr, minutes, NO_NUMBER, x, digitTop, timeDigitHeight, digitTint, TextAlign::Left);
	x += images.MeasureLine(nullptr, minutes, NO_NUMBER, timeDigitHeight);
	const float dotSize = std::max(timeDigitHeight * 0.11f, 2.0f);
	const float dotX = x + (colonWidth - dotSize) * 0.5f;
	hud.AddRect(dotX, digitTop + timeDigitHeight * 0.40f, dotSize, dotSize, WithAlpha(GOLD, resultAppear), dotSize * 0.5f);
	hud.AddRect(dotX, digitTop + timeDigitHeight * 0.66f, dotSize, dotSize, WithAlpha(GOLD, resultAppear), dotSize * 0.5f);
	x += colonWidth;
	images.AddLine(hud, nullptr, seconds / 10, NO_NUMBER, x, digitTop, timeDigitHeight, digitTint, TextAlign::Left);
	x += images.MeasureLine(nullptr, seconds / 10, NO_NUMBER, timeDigitHeight);
	images.AddLine(hud, nullptr, seconds % 10, NO_NUMBER, x, digitTop, timeDigitHeight, digitTint, TextAlign::Left);
	x += images.MeasureLine(nullptr, seconds % 10, NO_NUMBER, timeDigitHeight);
	if (ownedCount > 0)
	{
		// 時間とスキルの間の、縦の区切り線。記号と段階の点を合わせた高さを、板の縦の真ん中にそろえる
		addDivider(x + columnGap / 2.0f);
		const float iconToPip = (SKILL_ICON_SIZE + SKILL_PIP_SIZE) * 0.5f * scale * skillScale;
		// （0.45 では、雷の記号の上の端が板のふちに触れた）
		const float iconCenterY = rowCenterY - iconToPip * 0.30f;
		AddSkillIcons(game, hud, x + columnGap, skillSlotWidth, iconCenterY, iconCenterY + iconToPip, scale * skillScale, resultAppear);
	}

	// 演出が落ち着いてから、次の操作を 2 つの札で出す（ルールの側も、この時間までは受け付けない）
	if (elapsedSec >= RETRY_HINT_DELAY_SEC)
	{
		// ボス戦で倒れたときは、ボス戦の最初からやり直せる
		const bool isBossRetry = (!isCleared && game.IsBossStage());
		const float hintAlpha = EaseOut((elapsedSec - RETRY_HINT_DELAY_SEC) / 0.4f);
		const float chipTop = plateTop + plateHeight + RESULT_CHIP_GAP * scale;
		// 札の中は「キーの名前｜何をするか」。キーの欄の幅を決めて区切りの線を引き、説明は残りの欄の真ん中に置く
		// （前は、キーを左端・説明を右端に寄せていて、間が大きく空き、2 つの別の物に見えた）
		const float keyAreaWidth = 150.0f * scale;
		const float labelAreaWidth = (isBossRetry ? 200.0f : 130.0f) * scale;
		const float chipWidth = keyAreaWidth + labelAreaWidth;
		const float chipGap = 24.0f * scale;
		const wchar_t* const labels[2] = { isBossRetry ? RESULT_BOSS_RETRY_TEXT : RESULT_RETRY_TEXT, RESULT_TITLE_TEXT };
		const wchar_t* const keys[2] = { RESULT_RETRY_KEY_TEXT, RESULT_TITLE_KEY_TEXT };
		for (int i = 0; i < 2; i++)
		{
			// 左の札（もう一度）を主の操作として、金のふちで目立たせる
			const float chipLeft = centerX - chipWidth - chipGap / 2.0f + static_cast<float>(i) * (chipWidth + chipGap);
			const bool isPrimary = (i == 0);
			AddStyledPanel(hud, chipLeft, chipTop, chipWidth, chipHeight, scale, hintAlpha, isPrimary ? PANEL_BORDER_STRONG : PANEL_BORDER,
				isPrimary ? XMFLOAT4(0.10f, 0.075f, 0.05f, 0.88f) : PANEL_FILL);
			hud.AddText(keys[i], chipLeft + 14.0f * scale, chipTop + 9.0f * scale, ToPixels(RESULT_KEY_SIZE, scale), WithAlpha(GOLD, hintAlpha), TextAlign::Left);
			hud.AddRect(chipLeft + keyAreaWidth, chipTop + 9.0f * scale, std::max(1.0f * scale, 1.0f), chipHeight - 18.0f * scale, WithAlpha(PANEL_BORDER, hintAlpha * 1.5f));
			hud.AddText(labels[i], chipLeft + keyAreaWidth + labelAreaWidth / 2.0f, chipTop + 6.0f * scale, ToPixels(RESULT_LABEL_SIZE, scale),
				WithAlpha(isPrimary ? WHITE : SOFT_WHITE, hintAlpha), TextAlign::Center);
		}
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
