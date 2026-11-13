#include "audio/AudioPlayer.h"
#include <algorithm>
#include <iostream>
#include <Windows.h>
#include <objbase.h>
#include <xaudio2.h>
#include "audio/SoundSynth.h"
#include "core/FrameTimer.h"

AudioPlayer::AudioPlayer()
{
}

AudioPlayer::~AudioPlayer()
{
	// Shutdown() を呼び忘れても、鳴っている途中で波形が先に消えることがないようにする
	Shutdown();
}

bool AudioPlayer::Initialize()
{
	if (m_isInitialized)
	{
		return true;
	}

	// 音の出口が作れるかを先に確かめる。音の出ない PC で、使わない波形の計算に時間をかけないため
	if (!CreateEngine())
	{
		Shutdown();
		return false;
	}

	GenerateWaves();

	if (!CreateVoices())
	{
		std::cout << "[audio] failed to create voices. running without sound" << std::endl;
		Shutdown();
		return false;
	}

	m_isInitialized = true;
	std::cout << "[audio] ready (" << EFFECT_VOICE_COUNT << " effect voices, " << SoundSynth::SAMPLE_RATE << " Hz)" << std::endl;
	return true;
}

void AudioPlayer::Shutdown()
{
	// 片付けは、作ったのと逆の順にする：ボイス → エンジン → 波形 → COM。
	// まずエンジンを止めて、裏で動いている「音を混ぜるスレッド」が波形を読みに来ないようにする
	if (m_engine != nullptr)
	{
		m_engine->StopEngine();
	}

	for (IXAudio2SourceVoice*& voice : m_effectVoices)
	{
		if (voice != nullptr)
		{
			voice->DestroyVoice();
			voice = nullptr;
		}
	}
	if (m_musicVoice != nullptr)
	{
		m_musicVoice->DestroyVoice();
		m_musicVoice = nullptr;
	}

	// 出口は、そこへ音を送っているボイスが全部いなくなってからでないと壊せない
	if (m_masteringVoice != nullptr)
	{
		m_masteringVoice->DestroyVoice();
		m_masteringVoice = nullptr;
	}
	if (m_engine != nullptr)
	{
		m_engine->Release();
		m_engine = nullptr;
	}

	// ここまで来れば、もう誰も波形を読んでいないので消してよい
	for (std::vector<float>& wave : m_effectWaves)
	{
		wave = std::vector<float>();
	}
	m_musicWave = std::vector<float>();

	// CoInitializeEx が成功した回数だけ CoUninitialize を呼ぶ決まり。XAudio2 を全部手放した後に呼ぶ
	if (m_isComInitialized)
	{
		CoUninitialize();
		m_isComInitialized = false;
	}

	m_isInitialized = false;
	m_isMusicPlaying = false;
}

void AudioPlayer::Play(SoundId id, float volume)
{
	const size_t soundIndex = static_cast<size_t>(id);
	if (!m_isInitialized || soundIndex >= SOUND_COUNT)
	{
		return;
	}

	// 同じ音が一瞬のうちに何回も頼まれたら（リングが同じフレームで3体に当たった、など）、最初の1回だけ鳴らす
	const uint64_t nowUs = FrameTimer::GetNowUs();
	if (nowUs - m_lastPlayedUs[soundIndex] < MIN_REPEAT_INTERVAL_US)
	{
		return;
	}

	const size_t voiceIndex = ChooseEffectVoice();
	IXAudio2SourceVoice* voice = m_effectVoices[voiceIndex];
	if (!IsVoiceIdle(voice))
	{
		// 空きが無くて、鳴っている途中のボイスを使う場合。止めて、残りの波形を捨ててから新しい音を入れる
		voice->Stop();
		voice->FlushSourceBuffers();
	}

	voice->SetVolume(std::clamp(volume, MIN_VOLUME, MAX_VOLUME));
	if (!SubmitWave(voice, m_effectWaves[soundIndex], false))
	{
		return;
	}
	voice->Start();

	m_lastPlayedUs[soundIndex] = nowUs;
	m_effectVoiceStartedUs[voiceIndex] = nowUs;
}

void AudioPlayer::StartMusic()
{
	if (!m_isInitialized || m_isMusicPlaying)
	{
		return;
	}

	if (!SubmitWave(m_musicVoice, m_musicWave, true))
	{
		return;
	}
	m_musicVoice->SetVolume(MUSIC_VOLUME);
	m_musicVoice->Start();
	m_isMusicPlaying = true;
}

void AudioPlayer::StopMusic()
{
	if (!m_isInitialized || !m_isMusicPlaying)
	{
		return;
	}

	// Stop だけだと「一時停止」で、波形は中に残る。次の StartMusic() が頭から鳴るよう、残りも捨てておく
	m_musicVoice->Stop();
	m_musicVoice->FlushSourceBuffers();
	m_isMusicPlaying = false;
}

void AudioPlayer::SetMasterVolume(float volume)
{
	// Initialize() の前に呼ばれた場合は、覚えておいて CreateEngine() の中で反映する
	m_masterVolume = std::clamp(volume, MIN_VOLUME, MAX_VOLUME);
	if (m_masteringVoice != nullptr)
	{
		m_masteringVoice->SetVolume(m_masterVolume);
	}
}

bool AudioPlayer::CreateEngine()
{
	// XAudio2 は COM（Windows の部品を呼び出すための共通の仕組み）の上で動くので、先に COM を使えるようにする。
	// RPC_E_CHANGED_MODE は「ほかの誰かが、別の設定で先に初期化していた」という意味。COM は使えるので先へ進むが、
	// 自分が初期化したわけではないので、後で CoUninitialize を呼んではいけない（m_isComInitialized は false のまま）
	const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	m_isComInitialized = SUCCEEDED(comResult);
	if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE)
	{
		std::cout << "[audio] CoInitializeEx failed. running without sound" << std::endl;
		return false;
	}

	if (FAILED(XAudio2Create(&m_engine, 0, XAUDIO2_DEFAULT_PROCESSOR)))
	{
		m_engine = nullptr;
		std::cout << "[audio] XAudio2Create failed. running without sound" << std::endl;
		return false;
	}

	// スピーカーもイヤホンもつながっていない PC では、ここで失敗する
	if (FAILED(m_engine->CreateMasteringVoice(&m_masteringVoice)))
	{
		m_masteringVoice = nullptr;
		std::cout << "[audio] no audio output device. running without sound" << std::endl;
		return false;
	}
	m_masteringVoice->SetVolume(m_masterVolume);
	return true;
}

void AudioPlayer::GenerateWaves()
{
	const uint64_t startUs = FrameTimer::GetNowUs();
	for (size_t i = 0; i < SOUND_COUNT; i++)
	{
		m_effectWaves[i] = SoundSynth::Generate(static_cast<SoundId>(i));
	}
	const uint64_t effectsDoneUs = FrameTimer::GetNowUs();
	m_musicWave = SoundSynth::GenerateMusicLoop();
	const uint64_t musicDoneUs = FrameTimer::GetNowUs();

	std::cout << "[audio] generated " << SOUND_COUNT << " effects in " << (effectsDoneUs - startUs) / US_PER_MS
		<< " ms, music loop in " << (musicDoneUs - effectsDoneUs) / US_PER_MS << " ms" << std::endl;
}

bool AudioPlayer::CreateVoices()
{
	// 「これから渡す波形は、こういう並びの数字です」という説明。SoundSynth が作る形（float・モノラル）をそのまま書く
	const uint32_t bytesPerSample = static_cast<uint32_t>(sizeof(float));
	constexpr uint32_t BITS_PER_BYTE = 8;
	WAVEFORMATEX format{};
	format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
	format.nChannels = static_cast<WORD>(CHANNEL_COUNT);
	format.nSamplesPerSec = SoundSynth::SAMPLE_RATE;
	format.wBitsPerSample = static_cast<WORD>(bytesPerSample * BITS_PER_BYTE);
	format.nBlockAlign = static_cast<WORD>(CHANNEL_COUNT * bytesPerSample);
	format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

	// 波形はどれも同じ形なので、どのボイスでもどの音でも鳴らせる
	for (IXAudio2SourceVoice*& voice : m_effectVoices)
	{
		if (FAILED(m_engine->CreateSourceVoice(&voice, &format)))
		{
			voice = nullptr;
			return false;
		}
	}
	if (FAILED(m_engine->CreateSourceVoice(&m_musicVoice, &format)))
	{
		m_musicVoice = nullptr;
		return false;
	}
	return true;
}

size_t AudioPlayer::ChooseEffectVoice() const
{
	size_t oldestIndex = 0;
	for (size_t i = 0; i < EFFECT_VOICE_COUNT; i++)
	{
		if (IsVoiceIdle(m_effectVoices[i]))
		{
			return i;
		}
		if (m_effectVoiceStartedUs[i] < m_effectVoiceStartedUs[oldestIndex])
		{
			oldestIndex = i;
		}
	}

	// 全部ふさがっていた。一番古い音は、もう余韻しか残っていないことが多いので、止めても目立たない
	return oldestIndex;
}

bool AudioPlayer::IsVoiceIdle(IXAudio2SourceVoice* voice)
{
	// 中に残っている波形が 0 個なら、鳴り終わっている。
	// XAUDIO2_VOICE_NOSAMPLESPLAYED は「何サンプル鳴らしたかは要らない」という指定で、その分だけ速く返ってくる
	XAUDIO2_VOICE_STATE state{};
	voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
	return state.BuffersQueued == 0;
}

bool AudioPlayer::SubmitWave(IXAudio2SourceVoice* voice, const std::vector<float>& wave, bool isLooping)
{
	if (wave.empty())
	{
		return false;
	}

	XAUDIO2_BUFFER buffer{};
	buffer.AudioBytes = static_cast<UINT32>(wave.size() * sizeof(float));
	buffer.pAudioData = reinterpret_cast<const BYTE*>(wave.data());

	// 「この後ろに続きの波形は無い」という印。付けないと、鳴り終わるたびに XAudio2 が「波形が途切れた」という異常として扱う
	buffer.Flags = XAUDIO2_END_OF_STREAM;

	// ループの範囲（LoopBegin / LoopLength）は 0 のままにしておくと、「波形の頭から終わりまで全部」になる
	buffer.LoopCount = isLooping ? XAUDIO2_LOOP_INFINITE : 0;
	return SUCCEEDED(voice->SubmitSourceBuffer(&buffer));
}
