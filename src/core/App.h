#pragma once
#include <cstdint>
#include <string>
#include "core/CommandLine.h"
#include "game/DemoPilot.h"
#include "game/Game.h"
#include "render/Camera.h"
#include "render/GraphicsDevice.h"
#include "render/RenderWorld.h"
#include "render/SceneRenderer.h"
#include "render/ShaderLibrary.h"
#include "render/TextureBaker.h"
#include "scene/ArenaScene.h"
#include "scene/GameView.h"
#include "scene/MaterialTestScene.h"

// アプリ全体の流れ。起動の引数によって3つの動かし方に分かれる。
//   ふつうに起動     … ウィンドウを出して遊ぶ
//   --capture        … ウィンドウを出さずに1枚描いて png に保存し、すぐ終了する（撮影モード）
//   --benchmark      … ウィンドウを出さずに何回も描いて、1フレームの時間を測る
//
// 撮影できる画面（--capture の後ろに書く名前）
//   game             … 自動操縦で --time 秒だけ遊ばせた後のゲーム画面
//   arena / arena_low … 舞台だけ（ゲームと同じ見下ろし / 地面に近い高さ）
//   materials        … 球を並べた、光と材質の確認画面
//   floorA / floorB / wallA / wallB … 起動時に焼き込んだ模様そのもの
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
	MaterialTestScene m_materialTestScene;
	ArenaScene m_arenaScene;
	GameView m_gameView;
	Game m_game;
	DemoPilot m_demoPilot;
	RenderWorld m_world;
	Camera m_camera;
	uint32_t m_width = 0;
	uint32_t m_height = 0;

	bool Initialize(const CommandLine& commandLine);

	// ゲームを1回進める（ルール → 演出の順）
	void StepGame(const GameInput& input, uint64_t deltaUs);

	// 今のゲームの状態から、描くものの一覧を作る
	void BuildGameFrame();

	// ゲームを動かさない確認用の画面を作る
	void BuildStaticFrame(const std::string& sceneName, float timeSec);

	int RunCapture(const CommandLine& commandLine);
	int RunBenchmark(const CommandLine& commandLine);
	int RunWindowed();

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

	// ステージ全体（柱の先まで）が入る球の半径。この中だけ影を作る
	static constexpr float ARENA_SHADOW_RADIUS = 18.0f;
};
