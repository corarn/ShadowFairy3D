#pragma once
#include <cstdint>
#include <string>
#include <DirectXMath.h>
#include "game/Game.h"
#include "game/Lobby.h"
#include "game/Tutorial.h"
#include "render/Camera.h"
#include "render/HudRenderer.h"
#include "scene/GameView.h"
#include "scene/HudImages.h"

// ゲームの状態を見て、画面の上に重ねる表示を HudRenderer にためる。
// 英語の見出し（SHADOW FAIRY・STAGE・SCORE・Good ! など）と数字は、Cool Text で作った画像（HudImages）で出す。
// 日本語の説明文は画像にできないので、パソコンのフォントで出す。
// 書体の決まり：本文・説明・操作の案内・ボタン・カードの名前 = ゴシック（TextStyle::Body）。
// 明朝（TextStyle::Heading）は、英字の飾り書体と並ぶ大きな見出し（画面の題・ボスや敵の名前・ボスの攻撃名・大きな知らせの帯）だけに使う。
// 本文の中で強調したい語（キーの名前など）は、書体や空白ではなく、色（金）で見せる。
// いつも出すもの：HP・ステージ・スコア・敵の HP バー。
// 場面ごとに出すもの：操作の説明（最初だけ）・強化の選択・ゲームオーバー・クリア。
class GameHud
{
public:
	GameHud() = delete;

	// tutorial は、チュートリアル中だけ渡す（ふだんは nullptr）。渡すと、HP・ステージ・スコアの代わりに練習の説明を出す
	// view は、命中の数字・食らったときの赤い光・敵の紹介の帯を出すのに使う
	static void Build(const Game& game, const Tutorial* tutorial, const GameView& view, const Camera& camera, const HudImages& images, HudRenderer& hud,
		uint32_t screenWidth, uint32_t screenHeight);

	// 強化の選択画面で使う文字の画像を、先に作っておく（起動時に1回呼ぶ）。
	// 文字の画像は初めて出すときに作るので、何もしないと、選択画面が出た瞬間のフレームだけ遅くなる
	static void Prewarm(HudRenderer& hud, uint32_t screenHeight);

	// タイトル画面の文字。timeSec は、文字をゆっくり明滅させるのに使う
	// difficulty は、今選んでいる難しさ（左右で選ぶ）
	static void BuildTitle(const HudImages& images, HudRenderer& hud, uint32_t screenWidth, uint32_t screenHeight, float timeSec, Difficulty difficulty);

	// 控室の表示（何をすれば戦いが始まるかの案内と、出発までの進み具合）
	static void BuildLobby(const Lobby& lobby, HudRenderer& hud, uint32_t screenWidth, uint32_t screenHeight, float timeSec, Difficulty difficulty);

private:
	static void AddStatus(const Game& game, const GameView& view, const HudImages& images, HudRenderer& hud, float width, float scale, float hurtFlash);
	// 得点の光を、倒した場所から右上の SCORE へ飛ばす
	static void AddScoreOrbs(const GameView& view, const Camera& camera, HudRenderer& hud, float width, float height, float scale);
	// 拾った玉の光を、拾った場所から経験値の棒（回復の玉は HP の板）へ飛ばす
	static void AddOrbLights(const Game& game, const GameView& view, const Camera& camera, HudRenderer& hud, float width, float height, float scale);
	static void AddCutscene(const GameView& view, HudRenderer& hud, float width, float height, float scale);
	static void AddBossIntro(const Game& game, const GameView& view, HudRenderer& hud, float width, float height, float scale);
	// isBossStunned が true（ボスが気絶している）の間は、ボスへの数字を、頭の上の星の輪の外（左右）へ出す
	static void AddHitPopups(const GameView& view, const Camera& camera, const HudImages& images, HudRenderer& hud, float width, float height, float scale, bool isBossStunned);
	static void AddHurtFlash(const GameView& view, HudRenderer& hud, float width, float height);
	static void AddTutorial(const Tutorial& tutorial, const HudImages& images, HudRenderer& hud, float width, float height, float scale);
	static void AddEnemyHpBars(const Game& game, const Camera& camera, HudRenderer& hud, float width, float height, float scale);
	static void AddBossStatus(const Game& game, const GameView& view, HudRenderer& hud, float width, float height, float scale);
	static void AddFusionGauge(const Game& game, HudRenderer& hud, float width, float height, float scale);
	static void AddControlsHint(const Game& game, HudRenderer& hud, float width, float height, float scale);
	static void AddUpgradeChoice(const Game& game, const GameView& view, HudRenderer& hud, float width, float height, float scale);
	static void AddResult(const Game& game, const GameView& view, const HudImages& images, HudRenderer& hud, float width, float height, float scale, bool isCleared);
	// 串刺しの数「×2」「×3」（倒れた所に、小さく金で）
	static void AddMultiKillMarks(const GameView& view, const Camera& camera, const HudImages& images, HudRenderer& hud, float width, float height, float scale);
	// むずかしいの広場の「ボスまで 1:23」（レベルの板のすぐ下）。top は置く高さ
	static void AddFieldTimer(const Game& game, const HudImages& images, HudRenderer& hud, float width, float top, float scale);
	// 持っているスキルの数（段階が 1 以上の種類の数）
	static int CountOwnedSkills(const Game& game);
	// 持っているスキルを「記号 + 段階の点（◆◆◇）」で、left から右へ slotWidth ずつ並べる（HP の板の下の札・結果の板で同じ形）。
	// iconCenterY は記号の真ん中、pipCenterY は点の真ん中の高さ。alpha は全体の濃さ
	static void AddSkillIcons(const Game& game, HudRenderer& hud, float left, float slotWidth, float iconCenterY, float pipCenterY, float scale, float alpha);

	// 串刺しの印：×2 の数字の高さと、数が 1 増えるごとに足す高さ（×5 以上は同じ）・出た瞬間の大きさ・上へ流れる距離（縦 720 のとき）。
	// リングのダメージの数字は 34 × 1.15 ≒ 39 なので、×2 の 64 で 1.6 倍（前は 30 で、ダメージの数字より小さかった）
	static constexpr float MULTI_KILL_DIGIT_HEIGHT = 64.0f;
	static constexpr float MULTI_KILL_DIGIT_STEP = 8.0f;
	static constexpr int MULTI_KILL_MIN_COUNT = 2;
	static constexpr int MULTI_KILL_MAX_SIZE_COUNT = 5;
	static constexpr float MULTI_KILL_POP_SCALE = 1.7f;
	static constexpr float MULTI_KILL_POP_SEC = 0.12f;
	static constexpr float MULTI_KILL_RISE_PX = 22.0f;
	// 印の下端を、出た所（ダメージの数字の下端と同じ高さ）から上へずらす量 = ダメージの数字の高さ（約 39）＋上へ流れる分（34）＋すき間。
	// 太い暗い縁取り・影のずれ（縦 720 のとき）
	static constexpr float MULTI_KILL_LIFT_PX = 80.0f;
	static constexpr float MULTI_KILL_OUTLINE_PX = 6.0f;
	static constexpr float MULTI_KILL_SHADOW_PX = 4.0f;
	// 「×」の記号の四角形の一辺・並べる幅・上下のずれ（数字の高さに対する割合。記号は四角形の 6 割ほどに描かれる）
	static constexpr float MULTI_KILL_CROSS_SIZE_RATIO = 0.9f;
	static constexpr float MULTI_KILL_CROSS_WIDTH_RATIO = 0.62f;
	static constexpr float MULTI_KILL_CROSS_DROP_RATIO = 0.05f;
	// 残り時間：「ボスまで」の文字の大きさ・数字の高さ・板の高さ・経験値の棒からのすき間（縦 720 のとき）
	static constexpr float FIELD_TIMER_LABEL_SIZE = 15.0f;
	static constexpr float FIELD_TIMER_DIGIT_HEIGHT = 30.0f;
	static constexpr float FIELD_TIMER_PLATE_HEIGHT = 32.0f;
	static constexpr float FIELD_TIMER_GAP = 6.0f;
	// 残りこの秒数から、金のまま大きく脈打たせる（赤・橙は敵の攻撃の色なので使わない）。残り FIELD_TIMER_FINAL_SEC 秒は 1 秒ごとに大きく脈打つ
	static constexpr float FIELD_TIMER_WARN_SEC = 30.0f;
	static constexpr float FIELD_TIMER_FINAL_SEC = 10.0f;
	static constexpr float FIELD_TIMER_PULSE_SCALE = 0.12f;
	static constexpr float FIELD_TIMER_FINAL_PULSE_SCALE = 0.30f;

	// 3D 空間の点が、画面のどこ（ピクセル）に映るか。カメラの後ろなら false
	static bool ProjectToScreen(const Camera& camera, const DirectX::XMFLOAT3& position, float width, float height, DirectX::XMFLOAT2& screen);

	static int ToPixels(float size, float scale);

	// 表示の大きさは、縦 720 ピクセルの画面を基準に決めてある。画面が大きければ同じ割合で大きくする
	static constexpr float REFERENCE_HEIGHT = 720.0f;

	// 画面の上に並べる「SCORE 300」の、文字の画像の高さ
	static constexpr float STATUS_TEXT_HEIGHT = 44.0f;

	// 画面の上の真ん中の「Lv 3 / 8」の板の幅（縦 720 のとき）
	static constexpr float LEVEL_PLATE_WIDTH = 150.0f;

	// 「Lv 3 / 8」の板の下の、経験値の棒の高さと、板からのすき間（縦 720 のとき）
	static constexpr float EXP_BAR_HEIGHT = 8.0f;
	static constexpr float EXP_BAR_GAP = 4.0f;

	// 「持っているスキル」の札の列（HP の板の下に横 1 段）：1 つぶんの幅・板の高さ・左右の余白・HP の板とのすき間（縦 720 のとき）・板の濃さ
	static constexpr float SKILL_SLOT_WIDTH = 40.0f;
	static constexpr float SKILL_ROW_HEIGHT = 44.0f;
	static constexpr float SKILL_ROW_PADDING = 4.0f;
	static constexpr float SKILL_ROW_GAP = 6.0f;
	static constexpr float SKILL_ROW_ALPHA = 0.85f;
	// 記号の大きさ・光の強さ、段階の点（ひし形）の大きさとすき間（縦 720 のとき）
	static constexpr float SKILL_ICON_SIZE = 32.0f;
	static constexpr float SKILL_ICON_GLOW = 0.25f;
	static constexpr float SKILL_PIP_SIZE = 7.0f;
	static constexpr float SKILL_PIP_GAP = 2.5f;

	// 結果の板の、レベルの欄の幅（縦 720 のとき）
	static constexpr float RESULT_LEVEL_WIDTH = 150.0f;

	// HudImages::AddLine に渡す「この数は出さない」の印
	static constexpr int NO_NUMBER = -1;
	static constexpr float MARGIN = 24.0f;
	static constexpr float HP_SEGMENT_WIDTH = 22.0f;
	static constexpr float HP_SEGMENT_HEIGHT = 16.0f;
	static constexpr float HP_SEGMENT_GAP = 4.0f;
	// HP のマスを並べる長さの上限（マス何個ぶんか）。これより多いときは、マスの幅と間を同じ割合で縮める。
	// ふつうの最初の 10 マスぶん（12 マスでも、ボス戦の体力の板の左端の飾りにかかった）
	static constexpr int HP_SEGMENT_FIT_COUNT = 10;
	// 回復の玉の光が飛んでいく先（HP の板の左のふちからの横の位置。HP のマスの左寄り）
	static constexpr float HP_HEAL_TARGET_X = 110.0f;
	// 残り HP が少ないときに、板とマスが脈打つ速さ（ラジアン／秒。だいたい 1 秒に 1.5 回）
	static constexpr float LOW_HP_PULSE_SPEED = 9.5f;
	static constexpr float ENEMY_BAR_WIDTH = 52.0f;
	static constexpr float ENEMY_BAR_HEIGHT = 6.0f;
	// 小さい敵（追いかける敵・弾を撃つ敵）の棒の幅と高さ（ピクセル。基準の高さ 720 のとき）
	static constexpr float ENEMY_SMALL_BAR_WIDTH = 36.0f;
	static constexpr float ENEMY_SMALL_BAR_HEIGHT = 4.0f;
	// 手前の棒と重なる、奥の棒の濃さ（積み重なって読めなくならないよう、うすくする）
	static constexpr float ENEMY_BAR_COVERED_ALPHA = 0.35f;
	// 猫に重なる敵の体力の棒をうすくする範囲。猫の体の下の端・上の端は GameView の値を使う。
	// 内側の半径（画面上の猫の大きさに対する割合。これより近い棒は消す）と、外側の半径（内側の何倍から前と同じ濃さか）
	// （猫の足の先から耳の先までの長さが基準。羽は体より上・横へ広がるので、0.8 では羽の上の棒が残った。1.0 に）
	static constexpr float ENEMY_BAR_CAT_CLEAR_RATIO = 1.0f;
	static constexpr float ENEMY_BAR_CAT_FADE_RATIO = 1.6f;
	static constexpr float BOSS_BAR_WIDTH = 520.0f;
	// 攻撃の進み具合の棒の長さ（名前の右に並べる）
	static constexpr float BOSS_CAST_BAR_WIDTH = 220.0f;
	static constexpr float BOSS_HINT_PLATE_WIDTH = 640.0f;
	// 攻撃をためている間に、ボスの札を下へのばす高さ（攻撃の名前と、進み具合の棒が 1 行に入る）。
	// （名前と棒を縦に並べていた 56 では、札がボスの冠のすぐ上まで来ていたので、1 行にして詰めた）
	static constexpr float BOSS_CAST_SECTION_HEIGHT = 36.0f;
	// ボス戦の知らせの帯を出す高さ（画面の高さに対する割合）
	static constexpr float BOSS_BANNER_Y_RATIO = 0.72f;
	// ブレイクの帯を出す高さ。0.72 だと、手前の金の円（かけら）とボスの尾に重なったので、合体ゲージ（下端から 70px）のすぐ上へ
	static constexpr float BOSS_BREAK_BANNER_Y_RATIO = 0.815f;
	// 「ボスが来る」の予告の帯を出す高さ（画面の高さに対する割合）。
	// 0.20（上の HUD と猫の間）では、敵の頭の上に出る命中の数字と重なったので、画面の下（猫より下、合体ゲージはボス戦だけ）へ移した
	static constexpr float BOSS_INCOMING_BANNER_Y_RATIO = 0.77f;
	// 帯の下の説明の文の、帯の上端からの位置（ピクセル。縦 720 のとき。帯の板の高さ 58 の下）
	static constexpr float BOSS_INCOMING_SUB_OFFSET = 58.0f;
	// 知らせの帯が広がって出てくるまでの秒数
	static constexpr float BANNER_APPEAR_SEC = 0.15f;
	// 左右の列の数字の、内側の端を、真ん中からどれだけ離すか（ピクセル。縦 720 のとき）。
	// 右の列は左ぞろえ・左の列は右ぞろえで描くので、出た瞬間に大きくなっても、外側へだけ広がり、真ん中の数字に重ならない。
	// （前は列の真ん中を 88px ずらしていたが、大きく出た瞬間の「25」が、となりの「64」に重なった）
	static constexpr float POPUP_LANE_GAP = 60.0f;
	// 左右の列は、少し上へずらして積む（同じ高さに並ぶと、3 つの数字が 1 つの長い数字に読めた。
	// 前は下へずらしていて、敵の体力の棒に近づいた）
	static constexpr float POPUP_LANE_RISE = 20.0f;
	// 数字が出てから上へ流れる距離（ピクセル。縦 720 のとき）と、その時間（秒。出た瞬間が速く、だんだんゆっくり）
	static constexpr float POPUP_RISE_PX = 34.0f;
	static constexpr float POPUP_RISE_SEC = 0.5f;
	// 寿命のこの割合から、さっと消す（前は 0.6 で、うすい数字が長く残った）
	static constexpr float POPUP_FADE_START = 0.72f;

	// 合体ゲージ（画面の下の真ん中）の板の大きさと、かけら1つぶんの印の大きさ
	static constexpr float FUSION_PANEL_WIDTH = 300.0f;
	static constexpr float FUSION_PANEL_HEIGHT = 46.0f;
	static constexpr float FUSION_PIP_SIZE = 22.0f;
	static constexpr float FUSION_PIP_GAP = 10.0f;

	// 敵の紹介のときに上下へ出す黒い帯の太さ（画面の高さに対する割合）
	static constexpr float CUTSCENE_BAR_RATIO = 0.085f;

	// 命中の数字の高さ（ピクセル。倍率 1 のとき）と、出た瞬間に大きく見せる秒数
	static constexpr float POPUP_TEXT_HEIGHT = 34.0f;
	static constexpr float POPUP_POP_SEC = 0.08f;
	// 命中の数字のまわりに付ける、暗い縁取りの太さ（ピクセル。倍率 1 のとき）。大きい当たり（リング・雷）は太くする。
	// 小さい数字（弾）でも、縁取りがこの倍率より細くならないようにする（細いと、明るい床や光の上で形が溶けた）
	static constexpr float POPUP_OUTLINE_PX = 3.0f;
	static constexpr float POPUP_BIG_OUTLINE_PX = 4.2f;
	static constexpr float POPUP_OUTLINE_MIN_SIZE = 0.85f;
	// ボスへの数字を、HUD の帯の下端からどれだけ離して置くか（ピクセル）
	static constexpr float POPUP_BOSS_GAP = 6.0f;
	// 気絶の間、ボスへの数字を、星の輪の外の端からさらに横へ離す長さ（ピクセル。縦 720 のとき）。
	// 輪の中心は頭（ボスの立つ位置より少し前）なので、そのずれの分も空けておく
	static constexpr float POPUP_STUN_GAP = 24.0f;

	// 得点の光（倒した場所から SCORE へ飛ぶ）の大きさと、飛ぶ道の、上へのふくらみ（ピクセル。縦 720 のとき）
	static constexpr float SCORE_ORB_SIZE = 32.0f;
	static constexpr float SCORE_ORB_ARC = 70.0f;
	// SCORE の板の高さ（ピクセル。縦 720 のとき）。得点の光は、この板より下を飛ぶ
	static constexpr float SCORE_PLATE_HEIGHT = 40.0f;
	// 得点の光の行き先を、画面の右のふちからどれだけ内へ入れるか（「+100」の数字の真ん中あたり）
	static constexpr float SCORE_ORB_TARGET_INSET = 34.0f;
	// 飛ぶ道のこの割合から、光をしぼませ始める。最後にどれだけ小さくするか（1 = 消える）
	static constexpr float SCORE_ORB_ARRIVE_START = 0.8f;
	static constexpr float SCORE_ORB_ARRIVE_SHRINK = 0.6f;
	// SCORE の横に出す「+100」の高さと、着いた瞬間に SCORE を弾ませる秒数・大きさ
	static constexpr float SCORE_GAIN_TEXT_HEIGHT = 30.0f;
	static constexpr float SCORE_BUMP_SEC = 0.25f;
	static constexpr float SCORE_BUMP_SCALE = 0.18f;
	// 命中の数字を出さない、画面の上の HUD の帯の下端（ピクセル。縦 720 のとき。ボスの札がのびたときの下端より少し下）と、
	// その手前で薄れて消えるまでの幅（ピクセル）
	static constexpr float POPUP_HUD_LIMIT = 118.0f;
	static constexpr float POPUP_HUD_FADE = 24.0f;
	// タイトル画面を開いたとき、ロゴと項目が下からふわっと出てくるまでの秒数
	static constexpr float TITLE_APPEAR_SEC = 0.6f;
	// タイトルのメニュー（難しさ・説明・チュートリアル・おわる）の行の間を広げる倍率
	static constexpr float TITLE_MENU_SPACING = 1.15f;
	// タイトルのロゴの後ろのかげり：重ねる枚数と、1 枚の濃さ（全部重なる真ん中で、約 0.45 の濃さになる）
	static constexpr int LOGO_SHADE_LAYERS = 14;
	static constexpr float LOGO_SHADE_LAYER_ALPHA = 0.042f;
	static constexpr float CONTROLS_HINT_SEC = 9.0f;
	// 強化の選択で、カーソルが合っているカードを持ち上げる高さ
	static constexpr float UPGRADE_SELECTED_LIFT = 14.0f;
	// 強化のカードの記号：丸い台の中心の高さ（カードの上端から）と半径、記号の大きさ（ピクセル。縦 720 のとき）
	static constexpr float UPGRADE_MEDALLION_Y = 56.0f;
	static constexpr float UPGRADE_MEDALLION_RADIUS = 38.0f;
	static constexpr float UPGRADE_ICON_SIZE = 86.0f;
	// 強化のカードの内側の細い金の線（二重の枠）を、外のふちからどれだけ内へ入れるか（ピクセル。縦 720 のとき）
	static constexpr float UPGRADE_INNER_FRAME_INSET = 7.0f;
	static constexpr float RESULT_FADE_SEC = 1.2f;
	static constexpr float RETRY_HINT_DELAY_SEC = 1.5f;
};
