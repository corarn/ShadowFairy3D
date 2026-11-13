#pragma once
#include <cstdint>
#include <string>
#include <DirectXMath.h>
#include "game/Game.h"
#include "game/Tutorial.h"
#include "render/Camera.h"
#include "render/HudRenderer.h"
#include "scene/HudImages.h"

// ゲームの状態を見て、画面の上に重ねる表示を HudRenderer にためる。
// 英語の見出し（SHADOW FAIRY・STAGE・SCORE・Good ! など）と数字は、Cool Text で作った画像（HudImages）で出す。
// 日本語の説明文は画像にできないので、パソコンのフォントで出す。
// いつも出すもの：HP・ステージ・スコア・敵の HP バー。
// 場面ごとに出すもの：操作の説明（最初だけ）・強化の選択・ゲームオーバー・クリア。
class GameHud
{
public:
	GameHud() = delete;

	// tutorial は、チュートリアル中だけ渡す（ふだんは nullptr）。渡すと、HP・ステージ・スコアの代わりに練習の説明を出す
	static void Build(const Game& game, const Tutorial* tutorial, const Camera& camera, const HudImages& images, HudRenderer& hud,
		uint32_t screenWidth, uint32_t screenHeight);

	// タイトル画面の文字。timeSec は、文字をゆっくり明滅させるのに使う
	static void BuildTitle(const HudImages& images, HudRenderer& hud, uint32_t screenWidth, uint32_t screenHeight, float timeSec);

private:
	static void AddStatus(const Game& game, const HudImages& images, HudRenderer& hud, float width, float scale);
	static void AddTutorial(const Tutorial& tutorial, const HudImages& images, HudRenderer& hud, float width, float height, float scale);
	static void AddEnemyHpBars(const Game& game, const Camera& camera, HudRenderer& hud, float width, float height, float scale);
	static void AddControlsHint(const Game& game, HudRenderer& hud, float width, float height, float scale);
	static void AddUpgradeChoice(const Game& game, const HudImages& images, HudRenderer& hud, float width, float height, float scale);
	static void AddResult(const Game& game, const HudImages& images, HudRenderer& hud, float width, float height, float scale, bool isCleared);

	// 3D 空間の点が、画面のどこ（ピクセル）に映るか。カメラの後ろなら false
	static bool ProjectToScreen(const Camera& camera, const DirectX::XMFLOAT3& position, float width, float height, DirectX::XMFLOAT2& screen);

	static int ToPixels(float size, float scale);

	// 表示の大きさは、縦 720 ピクセルの画面を基準に決めてある。画面が大きければ同じ割合で大きくする
	static constexpr float REFERENCE_HEIGHT = 720.0f;

	// 画面の上に並べる「STAGE 2 / 5」「SCORE 300」の、文字の画像の高さ
	static constexpr float STATUS_TEXT_HEIGHT = 44.0f;

	// HudImages::AddLine に渡す「この数は出さない」の印
	static constexpr int NO_NUMBER = -1;
	static constexpr float MARGIN = 24.0f;
	static constexpr float HP_SEGMENT_WIDTH = 22.0f;
	static constexpr float HP_SEGMENT_HEIGHT = 16.0f;
	static constexpr float HP_SEGMENT_GAP = 4.0f;
	static constexpr float ENEMY_BAR_WIDTH = 52.0f;
	static constexpr float ENEMY_BAR_HEIGHT = 6.0f;
	static constexpr float CONTROLS_HINT_SEC = 9.0f;
	static constexpr float RESULT_FADE_SEC = 1.2f;
	static constexpr float RETRY_HINT_DELAY_SEC = 1.5f;
};
