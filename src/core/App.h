#pragma once
#include <cstdint>
#include <string>
#include "core/CommandLine.h"
#include "render/Camera.h"
#include "render/GraphicsDevice.h"
#include "render/RenderWorld.h"
#include "render/SceneRenderer.h"
#include "render/ShaderLibrary.h"
#include "render/TextureBaker.h"
#include "scene/MaterialTestScene.h"

// アプリ全体の流れ。起動の引数によって3つの動かし方に分かれる。
//   ふつうに起動     … ウィンドウを出して遊ぶ
//   --capture        … ウィンドウを出さずに1枚描いて png に保存し、すぐ終了する（撮影モード）
//   --benchmark      … ウィンドウを出さずに何回も描いて、1フレームの時間を測る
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
	RenderWorld m_world;
	Camera m_camera;
	uint32_t m_width = 0;
	uint32_t m_height = 0;

	bool Initialize(const CommandLine& commandLine);
	void BuildFrame(const std::string& sceneName, float timeSec);
	int RunCapture(const CommandLine& commandLine);
	int RunBenchmark(const CommandLine& commandLine);
	int RunWindowed();

	// shaders フォルダのある場所を、実行ファイルの場所から上へたどって探す
	static std::wstring FindProjectRoot();

	static constexpr int EXIT_OK = 0;
	static constexpr int EXIT_INITIALIZE_FAILED = 1;
	static constexpr int EXIT_GRAPHICS_ERRORS = 2;
	static constexpr int MAX_PARENT_SEARCH_DEPTH = 5;
	static constexpr uint64_t TARGET_FRAME_US = 16667;
};
