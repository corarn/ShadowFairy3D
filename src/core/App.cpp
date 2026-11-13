#include "core/App.h"
#include <iostream>
#include <Windows.h>
#include <wrl/client.h>
#include "core/FrameTimer.h"
#include "core/Window.h"
#include "render/ScreenCapture.h"

int App::Run(const CommandLine& commandLine)
{
	if (!Initialize(commandLine))
	{
		m_graphics.ReportDebugMessages();
		std::cout << "[app] initialize failed" << std::endl;
		return EXIT_INITIALIZE_FAILED;
	}

	if (commandLine.IsBenchmarkMode())
	{
		return RunBenchmark(commandLine);
	}
	if (commandLine.IsCaptureMode())
	{
		return RunCapture(commandLine);
	}
	return RunWindowed();
}

bool App::Initialize(const CommandLine& commandLine)
{
	m_width = commandLine.GetWidth();
	m_height = commandLine.GetHeight();

	const std::wstring root = FindProjectRoot();
	if (root.empty())
	{
		std::cout << "[app] shaders folder not found" << std::endl;
		return false;
	}

	if (!m_graphics.Initialize())
	{
		return false;
	}

	ID3D11Device* device = m_graphics.GetDevice();
	ID3D11DeviceContext* context = m_graphics.GetContext();
	m_shaders.Initialize(device, root + L"/shaders");

	const uint64_t bakeStartUs = FrameTimer::GetNowUs();
	if (!m_textureBaker.Bake(device, context, &m_shaders))
	{
		return false;
	}
	std::cout << "[app] baked surface textures in " << (FrameTimer::GetNowUs() - bakeStartUs) / 1000 << " ms" << std::endl;

	if (!m_renderer.Initialize(device, context, &m_shaders, m_width, m_height))
	{
		return false;
	}
	m_renderer.SetSurfaceTextures(
		m_textureBaker.GetFloorA().GetShaderResourceView(), m_textureBaker.GetFloorB().GetShaderResourceView(),
		m_textureBaker.GetWallA().GetShaderResourceView(), m_textureBaker.GetWallB().GetShaderResourceView());
	m_renderer.SetDebugView(commandLine.GetDebugView());

	return m_materialTestScene.Initialize(device);
}

void App::BuildFrame(const std::string& /*sceneName*/, float timeSec)
{
	const float aspectRatio = static_cast<float>(m_width) / static_cast<float>(m_height);
	m_world.Clear();
	m_world.SetTimeSec(timeSec);
	m_materialTestScene.Build(m_world, m_camera, aspectRatio, timeSec);
}

int App::RunCapture(const CommandLine& commandLine)
{
	BuildFrame(commandLine.GetCaptureScene(), commandLine.GetSimulateSec());
	m_renderer.Render(m_world, m_camera);

	// 模様そのものを確かめたいときは、焼き込んだテクスチャをそのまま保存する
	const std::string& scene = commandLine.GetCaptureScene();
	const RenderTexture* image = &m_renderer.GetOutput();
	if (scene == "floorA") { image = &m_textureBaker.GetFloorA(); }
	if (scene == "floorB") { image = &m_textureBaker.GetFloorB(); }
	if (scene == "wallA") { image = &m_textureBaker.GetWallA(); }
	if (scene == "wallB") { image = &m_textureBaker.GetWallB(); }

	const bool isSaved = ScreenCapture::SaveToPng(m_graphics.GetDevice(), m_graphics.GetContext(), *image, commandLine.GetOutputPath());
	const int messageCount = m_graphics.ReportDebugMessages();
	std::cout << "[capture] " << (isSaved ? "saved " : "FAILED to save ") << commandLine.GetOutputPath()
		<< "  (d3d11 warnings/errors: " << messageCount << ", shader errors: " << (m_shaders.HasErrors() ? "yes" : "no") << ")" << std::endl;

	if (!isSaved || m_shaders.HasErrors())
	{
		return EXIT_INITIALIZE_FAILED;
	}
	return (messageCount > 0) ? EXIT_GRAPHICS_ERRORS : EXIT_OK;
}

int App::RunBenchmark(const CommandLine& commandLine)
{
	// GPU は「描け」と頼まれた後も裏で作業を続けるので、頼んだ時点の時間を測っても意味がない。
	// 「ここまで終わったら知らせて」という目印を置いて、終わるまで待ってから時間を測る
	D3D11_QUERY_DESC queryDescription{};
	queryDescription.Query = D3D11_QUERY_EVENT;
	Microsoft::WRL::ComPtr<ID3D11Query> finishedQuery;
	if (FAILED(m_graphics.GetDevice()->CreateQuery(&queryDescription, &finishedQuery)))
	{
		return EXIT_INITIALIZE_FAILED;
	}

	ID3D11DeviceContext* context = m_graphics.GetContext();
	constexpr uint32_t WARM_UP_FRAME_COUNT = 10;
	constexpr float FRAME_SEC = 1.0f / 60.0f;
	FrameTimer timer;
	timer.SetLogEnabled(false);

	const uint32_t frameCount = commandLine.GetBenchmarkFrames();
	for (uint32_t frame = 0; frame < frameCount + WARM_UP_FRAME_COUNT; frame++)
	{
		// 最初の数フレームはシェーダーの準備などで遅いので、測り始める前に捨てる
		if (frame == WARM_UP_FRAME_COUNT)
		{
			timer = FrameTimer();
			timer.SetLogEnabled(false);
		}

		BuildFrame(commandLine.GetCaptureScene(), static_cast<float>(frame) * FRAME_SEC);
		m_renderer.Render(m_world, m_camera);

		context->End(finishedQuery.Get());
		BOOL isFinished = FALSE;
		while (context->GetData(finishedQuery.Get(), &isFinished, sizeof(isFinished), 0) != S_OK)
		{
		}
		timer.Tick();
	}

	const int messageCount = m_graphics.ReportDebugMessages();
	const uint64_t averageUs = timer.GetAverageFrameUs();
	const uint64_t worstUs = timer.GetWorstFrameUs();
	std::cout << "[benchmark] " << frameCount << " frames at " << m_width << "x" << m_height
		<< ": avg " << averageUs << " us, worst " << worstUs << " us  (60fps budget = " << TARGET_FRAME_US << " us) -> "
		<< ((worstUs <= TARGET_FRAME_US) ? "OK" : "OVER BUDGET") << std::endl;
	std::cout << "[benchmark] d3d11 warnings/errors: " << messageCount << std::endl;
	return (messageCount > 0) ? EXIT_GRAPHICS_ERRORS : EXIT_OK;
}

int App::RunWindowed()
{
	Window window;
	if (!window.Create(L"ShadowFairy 3D", m_width, m_height) || !m_graphics.CreateSwapChain(window.GetHandle(), m_width, m_height))
	{
		return EXIT_INITIALIZE_FAILED;
	}

	FrameTimer timer;
	uint64_t elapsedUs = 0;
	while (window.PumpMessages())
	{
		elapsedUs += timer.Tick();
		constexpr float US_PER_SEC = 1000000.0f;
		BuildFrame("", static_cast<float>(elapsedUs) / US_PER_SEC);
		m_renderer.Render(m_world, m_camera);

		// できあがった絵を、ウィンドウに映す画像へ写して表示する
		m_graphics.GetContext()->CopyResource(m_graphics.GetBackBuffer(), m_renderer.GetOutput().GetTexture());
		m_graphics.Present();
		m_graphics.ReportDebugMessages();
	}
	return EXIT_OK;
}

std::wstring App::FindProjectRoot()
{
	wchar_t exePath[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	std::wstring directory = exePath;

	for (int depth = 0; depth < MAX_PARENT_SEARCH_DEPTH; depth++)
	{
		const size_t separator = directory.find_last_of(L"\\/");
		if (separator == std::wstring::npos)
		{
			break;
		}
		directory = directory.substr(0, separator);

		const std::wstring marker = directory + L"/shaders/Common.hlsli";
		if (GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES)
		{
			return directory;
		}
	}
	return L"";
}
