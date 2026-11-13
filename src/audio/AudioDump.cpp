#include "audio/AudioDump.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <system_error>
#include "audio/SoundId.h"
#include "audio/SoundSynth.h"
#include "audio/WavWriter.h"
#include "core/FrameTimer.h"

bool AudioDump::WriteAll(const std::string& folder)
{
	// 失敗しても例外を投げない形で呼ぶ。作れなかった場合は、この後の書き出しが失敗して false になる
	std::error_code error;
	std::filesystem::create_directories(folder, error);

	const uint64_t startUs = FrameTimer::GetNowUs();
	bool isAllSaved = true;

	const int soundCount = static_cast<int>(SoundId::Count);
	for (int i = 0; i < soundCount; i++)
	{
		const SoundId id = static_cast<SoundId>(i);
		isAllSaved &= WriteOne(folder, SoundSynth::GetName(id), SoundSynth::Generate(id));
	}
	isAllSaved &= WriteOne(folder, "music_loop", SoundSynth::GenerateMusicLoop());

	std::cout << "[audio-dump] " << (isAllSaved ? "wrote" : "FAILED to write") << " " << (soundCount + 1) << " files to " << folder
		<< " in " << (FrameTimer::GetNowUs() - startUs) / 1000 << " ms" << std::endl;
	return isAllSaved;
}

bool AudioDump::WriteOne(const std::string& folder, const std::string& name, const std::vector<float>& samples)
{
	float peak = 0.0f;
	float squareSum = 0.0f;
	for (const float sample : samples)
	{
		peak = std::max(peak, std::abs(sample));
		squareSum += sample * sample;
	}

	// RMS ＝ 2乗して平均して、ルートを取る。プラスとマイナスが打ち消し合わないよう、先に2乗する
	const float rms = samples.empty() ? 0.0f : std::sqrt(squareSum / static_cast<float>(samples.size()));
	const float lengthMs = static_cast<float>(samples.size()) / static_cast<float>(SoundSynth::SAMPLE_RATE) * MS_PER_SEC;

	const std::string path = folder + "/" + name + ".wav";
	const bool isSaved = !samples.empty() && WavWriter::Save(path, samples, SoundSynth::SAMPLE_RATE);

	std::cout << "[audio-dump] " << std::left << std::setw(16) << name << std::right
		<< std::fixed << std::setprecision(0) << std::setw(7) << lengthMs << " ms"
		<< std::setprecision(3) << "  peak " << peak << "  rms " << rms
		<< (isSaved ? "" : "  FAILED to save") << std::endl;

	// 小数の表示の設定は std::cout に残り続けるので、他のログに影響しないよう元へ戻す
	std::cout << std::defaultfloat << std::setprecision(6);
	return isSaved;
}
