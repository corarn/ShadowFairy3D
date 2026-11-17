#include "core/CommandLine.h"
#include <cstdlib>

void CommandLine::Parse(int argc, char** argv)
{
	for (int i = 1; i < argc; i++)
	{
		const std::string option = argv[i];

		// 値を持たない切り替え
		if (option == "--no-taa")
		{
			m_isTemporalEnabled = false;
			continue;
		}

		// ほかの引数は「名前 値」の2つ1組なので、値が無ければ読み飛ばす
		if (i + 1 >= argc)
		{
			break;
		}
		const std::string value = argv[i + 1];
		i++;

		if (option == "--capture") { m_captureScene = value; }
		else if (option == "--view") { m_debugView = value; }
		else if (option == "--out") { m_outputPath = value; }
		else if (option == "--width") { m_width = static_cast<uint32_t>(std::atoi(value.c_str())); }
		else if (option == "--height") { m_height = static_cast<uint32_t>(std::atoi(value.c_str())); }
		else if (option == "--time") { m_simulateSec = static_cast<float>(std::atof(value.c_str())); }
		else if (option == "--benchmark") { m_benchmarkFrames = static_cast<uint32_t>(std::atoi(value.c_str())); }
		else if (option == "--smoke") { m_smokeFrames = static_cast<uint32_t>(std::atoi(value.c_str())); }
		else if (option == "--volume") { m_volume = static_cast<float>(std::atof(value.c_str())); }
		else if (option == "--dump-audio") { m_audioDumpFolder = value; }
		else if (option == "--pad-test") { m_padTestSec = static_cast<float>(std::atof(value.c_str())); }
		else if (option == "--start") { m_startScene = value; }
		else if (option == "--difficulty") { m_difficultyName = value; }
		else if (option == "--bot-test") { m_botTestGames = static_cast<uint32_t>(std::atoi(value.c_str())); }
		else if (option == "--bot-mode") { m_botTestMode = value; }
		else if (option == "--flicker") { m_flickerFrames = static_cast<uint32_t>(std::atoi(value.c_str())); }
	}
}

bool CommandLine::IsCaptureMode() const
{
	return !m_captureScene.empty() && m_benchmarkFrames == 0;
}

bool CommandLine::IsBenchmarkMode() const
{
	return m_benchmarkFrames > 0;
}

const std::string& CommandLine::GetCaptureScene() const
{
	return m_captureScene;
}

const std::string& CommandLine::GetDebugView() const
{
	return m_debugView;
}

const std::string& CommandLine::GetOutputPath() const
{
	return m_outputPath;
}

uint32_t CommandLine::GetWidth() const
{
	return m_width;
}

uint32_t CommandLine::GetHeight() const
{
	return m_height;
}

float CommandLine::GetSimulateSec() const
{
	return m_simulateSec;
}

uint32_t CommandLine::GetBenchmarkFrames() const
{
	return m_benchmarkFrames;
}

uint32_t CommandLine::GetSmokeFrames() const
{
	return m_smokeFrames;
}

float CommandLine::GetVolume() const
{
	return m_volume;
}

float CommandLine::GetPadTestSec() const
{
	return m_padTestSec;
}

const std::string& CommandLine::GetDifficultyName() const
{
	return m_difficultyName;
}

uint32_t CommandLine::GetBotTestGames() const
{
	return m_botTestGames;
}

const std::string& CommandLine::GetBotTestMode() const
{
	return m_botTestMode;
}

bool CommandLine::StartsAtBoss() const
{
	return m_startScene == "boss";
}

bool CommandLine::IsTemporalEnabled() const
{
	return m_isTemporalEnabled;
}

uint32_t CommandLine::GetFlickerFrames() const
{
	return m_flickerFrames;
}

const std::string& CommandLine::GetAudioDumpFolder() const
{
	return m_audioDumpFolder;
}
