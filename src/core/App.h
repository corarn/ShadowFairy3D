#pragma once
#include <cstdint>
#include <string>
#include "audio/AudioPlayer.h"
#include "core/CommandLine.h"
#include "core/GamepadInput.h"
#include "core/KeyboardInput.h"
#include "core/Window.h"
#include "game/DemoPilot.h"
#include "game/Game.h"
#include "game/Lobby.h"
#include "game/Tutorial.h"
#include "render/Camera.h"
#include "render/GraphicsDevice.h"
#include "render/HudRenderer.h"
#include "render/RenderWorld.h"
#include "render/SceneRenderer.h"
#include "render/ShaderLibrary.h"
#include "render/TextureBaker.h"
#include "scene/ArenaScene.h"
#include "scene/LobbyScene.h"
#include "scene/GameView.h"
#include "scene/HudImages.h"
#include "scene/MaterialTestScene.h"

// アプリ全体の流れ。起動の引数によって3つの動かし方に分かれる。
//   ふつうに起動     … ウィンドウを出して遊ぶ
//   --capture        … ウィンドウを出さずに1枚描いて png に保存し、すぐ終了する（撮影モード）
//   --benchmark      … ウィンドウを出さずに何回も描いて、1フレームの時間を測る
//
// 撮影できる画面（--capture の後ろに書く名前）
//   game             … 自動操縦で --time 秒だけ遊ばせた後のゲーム画面
//   game_upgrade     … 自動操縦でステージ1を終わらせた直後（強化の選択画面）
//   game_over        … 何も操作せずに HP が尽きた後（ゲームオーバー画面）
//   game_close       … game と同じだが、カメラをぐっと近づける（猫の見た目の確認用）
//   game_wide        … game と同じだが、舞台のまわりの浮き島や滝まで入る、高くて遠いカメラ
//   game_powers      … game と同じだが、雷・衝撃波・リング拡大の強化を最初から持たせる（その演出の確認用）
//   game_boss        … ボス戦を最初から、自動操縦で --time 秒だけ進めた所（HP が減らない設定で撮る）
//   game_fusion      … 最初から合体させた所（game_fusion_close は、カメラをぐっと近づける。合体した姿の確認用）
//   lobby            … 控室を、自動操縦で --time 秒だけ進めた所（lobby_wide は、部屋ぜんたいが入る高いカメラ。
//                      lobby_portal は、2体をポータルの前に立たせて、出発の少し前まで進めた所）
//   game_boss_over   … ボス戦で、何も操作せずに倒れた所（ゲームオーバー画面）
//   game_boss_retry  … 上の続きで「もう一度」を押し、ボス戦がやり直しになった所
//   title            … タイトル画面（--time 秒だけ進めた所）
//   tutorial         … 自動操縦で --time 秒だけ進めたチュートリアル
//   arena / arena_low … 舞台だけ（ゲームと同じ見下ろし / 地面に近い高さ）
//   model_cats / model_fusion / model_enemy / model_rat … モデルを近くから見る（画面の文字は出さない。モデルの作りの確認用）。
//                      名前の後ろに _side / _back を付けると、横・後ろから見る。_top は、遊ぶときに近い斜め上から。
//                      model_enemy は --time 秒だけ進めて、最初の敵を見る。model_enemies は、敵 4 種類を横に並べて見る
//   materials        … 球を並べた、光と材質の確認画面
//   floorA / floorB / wallA / wallB … 起動時に焼き込んだ模様そのもの
// 今どの画面を出しているか
enum class AppScreen
{
	Title,
	Tutorial,
	Lobby,		// 戦いの前の控室。ポータルに2体で入ると、戦いが始まる
	Game,
};

class App
{
public:
	// 戻り値はプログラムの終了コード。0 = 成功
	int Run(const CommandLine& commandLine);

private:
	GraphicsDevice m_graphics;
	ShaderLibrary m_shaders;
	TextureBaker m_textureBaker;
	SceneRenderer m_renderer;
	HudRenderer m_hud;
	HudImages m_hudImages;
	MaterialTestScene m_materialTestScene;
	ArenaScene m_arenaScene;
	LobbyScene m_lobbyScene;
	GameView m_gameView;
	Game m_game;
	DemoPilot m_demoPilot;
	Tutorial m_tutorial;
	Lobby m_lobby;

	// true の間、部屋ぜんたいが入る高い位置のカメラで描く（撮影モードで、控室の並びを確かめる用）
	bool m_usesOverviewCamera = false;

	// true の間、モデルを近くから見るカメラで描く（撮影モードの model_… で、キャラクターの作りを確かめる用）。画面の文字は描かない
	bool m_usesInspectCamera = false;
	DirectX::XMFLOAT3 m_inspectEye = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
	DirectX::XMFLOAT3 m_inspectTarget = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);

	// 撮影・計測モードは、タイトルを通らずに直接ゲームから始める
	AppScreen m_screen = AppScreen::Game;

	// 前のフレームのメニュー用のキー。「押した瞬間」を見分けるために覚えておく
	MenuInput m_previousMenu;

	// 画面を切り替えた直後に、黒い幕をすっと消すための残り時間と、今の画面になってからの時間
	float m_fadeRemainingSec = 0.0f;
	float m_screenElapsedSec = 0.0f;

	// 経験値の玉を続けて拾ったときに、音を 1 段ずつ高くするためのもの。
	// 今、何段目まで上がっているか（0 = いちばん低い音）と、「続けて拾った」とみなす残り時間
	int m_orbChainStep = 0;
	float m_orbChainRemainingSec = 0.0f;

	// 前のフレームに、タイミング打ちをためなおしている最中だったか（たまった瞬間に、音を鳴らすため）と、
	// 前のフレームのゲームの経過秒（巻き戻った = やり直した、を見分けるため）
	bool m_wasTimingRecharging = false;
	float m_lastGameElapsedSec = 0.0f;

	// 選んでいる難しさ。タイトル画面で、左右で選ぶ（--difficulty でも決められる）
	Difficulty m_difficulty = Difficulty::Normal;

	// true なら、ステージを飛ばしてボス戦から始める（--start boss）
	bool m_startsAtBoss = false;
	AudioPlayer m_audio;
	GamepadInput m_gamepad;
	RenderWorld m_world;
	Camera m_camera;
	uint32_t m_width = 0;
	uint32_t m_height = 0;

	bool Initialize(const CommandLine& commandLine);

	// キーボードとコントローラーの操作を合わせて、「画面の上下左右」から「地面の上の向き」に直す。
	// カメラが回り込むので、直さないと「上に倒したのに右へ進む」ことになる
	GameInput ReadPlayerInput() const;

	// 見えないウィンドウで、コントローラーから届いたデータをログに出す（--pad-test）
	int RunPadTest(float durationSec);

	// --- 画面の切り替え ---
	void ShowTitle();
	void StartTutorial();
	void StartLobby();
	void StartGame();

	// メニュー用のキーが「押された瞬間」に、今の画面に合った切り替えをする
	void HandleMenu(const MenuInput& menu, Window& window);

	// 今の画面を1回進める（タイトルでは操作を渡さず、チュートリアルでは手順も進める）
	void StepScreen(const GameInput& input, uint64_t deltaUs);

	// ゲームを1回進める（ルール → 演出の順）
	void StepGame(const GameInput& input, uint64_t deltaUs);

	// このフレームに起きた出来事に合わせて、効果音を鳴らす（音を用意していないときは何もしない）。
	// deltaSec は、玉を「続けて拾った」かどうかの時間を数えるために使う
	void PlayEventSounds(float deltaSec);

	// 今のゲームの状態から、描くものの一覧を作る
	void BuildGameFrame();

	// ゲーム画面を1枚描く（3D の絵 → その上に HP などの表示）
	void RenderGameFrame();

	// 指定の状態になるまでゲームを進め、その後 holdStepCount 回だけ操作なしで進める（画面の演出が落ち着くのを待つ）
	void SimulateUntil(GameState state, bool usesPilot, uint64_t holdStepCount);

	// 撮影の場面 game_powers 用：2 体の位置関係で効くスキルを、最初から持たせる（見た目を確かめる用）
	void GrantShowcasePowers();

	// 一瞬で消える演出（爆発・雷・衝撃波）が起きた時刻をログに出す。
	// 撮影モードで「その瞬間」を撮りたいときに、--time に何秒を指定すればよいかが分かる
	void LogShortLivedEvents(float timeSec) const;

	// ゲームを動かさない確認用の画面を作る
	void BuildStaticFrame(const std::string& sceneName, float timeSec);

	// モデルを近くから見る画面（model_…）の用意をする。見たい相手を出して、カメラの位置を決める
	void PrepareInspectScene(const std::string& sceneName, float simulateSec);

	int RunCapture(const CommandLine& commandLine);
	int RunBenchmark(const CommandLine& commandLine);

	// smokeFrameCount が 0 ならふつうに遊ぶ。1 以上なら、見えないウィンドウで自動操縦のままその回数だけ動かして終了する
	int RunWindowed(uint32_t smokeFrameCount, float volume);

	float GetAspectRatio() const;

	// shaders フォルダのある場所を、実行ファイルの場所から上へたどって探す
	static std::wstring FindProjectRoot();
	static bool IsGameScene(const std::string& sceneName);

	static constexpr int EXIT_OK = 0;
	static constexpr int EXIT_INITIALIZE_FAILED = 1;
	static constexpr int EXIT_GRAPHICS_ERRORS = 2;
	static constexpr int MAX_PARENT_SEARCH_DEPTH = 5;
	static constexpr uint64_t TARGET_FRAME_US = 16667;

	// 撮影・計測のときにゲームを進める刻み（60fps の1フレームぶん）
	static constexpr uint64_t FIXED_STEP_US = 16667;
	static constexpr float US_PER_SEC = 1000000.0f;

	// SimulateUntil が、目的の状態にならなくてもあきらめる回数（60fps で 5 分ぶん）
	static constexpr uint64_t MAX_SIMULATE_STEP_COUNT = 60 * 300;

	static constexpr float FADE_SEC = 0.45f;

	// 確認モード（--smoke）で、タイトルを何フレーム見せてからチュートリアルへ進むか
	static constexpr uint32_t SMOKE_TITLE_FRAME_COUNT = 45;

	// 確認モードで、タイトルの途中から控室を見せ始めるフレーム
	static constexpr uint32_t SMOKE_LOBBY_FRAME_COUNT = 15;

	// ステージ全体（柱の先まで）が入る球の半径。この中だけ影を作る
	static constexpr float ARENA_SHADOW_RADIUS = 18.0f;
};
