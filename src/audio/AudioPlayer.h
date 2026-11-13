#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include "audio/SoundId.h"

// XAudio2 の型。ここでは「こういう名前の型がある」とだけ伝えて、本体（xaudio2.h）は .cpp でだけ読み込む。
// こうすると、AudioPlayer.h を読み込んだファイルまで Windows の大きなヘッダーを抱え込まずに済む
struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

// 効果音と BGM を鳴らす係。XAudio2（Windows に入っている、音を鳴らすための仕組み）を使う。
// 使い方：起動時に Initialize() → 鳴らしたい時に Play() / StartMusic() → 終了時に Shutdown()。
// 音の出る機器が無い PC では Initialize() が false を返し、その後は何を呼んでも何もしない（ゲームは音なしで動き続ける）。
//
// 用語：ボイス ＝ XAudio2 の中の「再生機」1台。1台で同時に鳴らせるのは1つの音だけなので、
//       効果音用に何台か用意しておき、空いている1台を選んで鳴らす（使い回す）。
//
// 波形は Initialize() で全部いちどに作って持っておく。鳴らすたびに計算すると、その分だけフレームが遅れるため。
// XAudio2 は波形の「置き場所」を覚えるだけで、中身をコピーしない。鳴っている途中で波形を消したり作り直したりすると壊れるので、
// m_effectWaves と m_musicWave は、Shutdown() でボイスを全部片付け終わるまで絶対に書き換えない。
class AudioPlayer
{
public:
	AudioPlayer();
	~AudioPlayer();

	// XAudio2 の持ち物は複製できないので、コピーを禁止する
	AudioPlayer(const AudioPlayer&) = delete;
	AudioPlayer& operator=(const AudioPlayer&) = delete;

	// 成功したら true。Shutdown() は、Initialize() を呼んだのと同じスレッドから呼ぶこと
	bool Initialize();
	void Shutdown();

	// 効果音を1回鳴らす。volume は 0～1
	void Play(SoundId id, float volume = 1.0f);

	// BGM を頭からループで鳴らす。すでに鳴っていれば何もしない
	void StartMusic();
	void StopMusic();

	// 全体の音量（0～1）。Initialize() の前に呼んでもよい
	void SetMasterVolume(float volume);

private:
	static constexpr size_t SOUND_COUNT = static_cast<size_t>(SoundId::Count);

	// 同時に鳴らせる効果音の数。これを超えたら、一番古くから鳴っている音を止めて場所を空ける
	static constexpr size_t EFFECT_VOICE_COUNT = 16;

	IXAudio2* m_engine = nullptr;

	// 全部の音が最後に集まる出口（ここからスピーカーへ出ていく）
	IXAudio2MasteringVoice* m_masteringVoice = nullptr;
	IXAudio2SourceVoice* m_effectVoices[EFFECT_VOICE_COUNT] = {};
	IXAudio2SourceVoice* m_musicVoice = nullptr;

	std::vector<float> m_effectWaves[SOUND_COUNT];
	std::vector<float> m_musicWave;

	// それぞれのボイスが最後に鳴り始めた時刻。一番古いボイスを探すのに使う
	uint64_t m_effectVoiceStartedUs[EFFECT_VOICE_COUNT] = {};

	// それぞれの音を最後に鳴らした時刻。同じ音の鳴らしすぎを防ぐのに使う
	uint64_t m_lastPlayedUs[SOUND_COUNT] = {};

	float m_masterVolume = DEFAULT_MASTER_VOLUME;
	bool m_isComInitialized = false;
	bool m_isInitialized = false;
	bool m_isMusicPlaying = false;

	bool CreateEngine();
	void GenerateWaves();
	bool CreateVoices();

	// 次の効果音を鳴らすボイスの番号。空きがあればそれを、無ければ一番古いものを返す
	size_t ChooseEffectVoice() const;

	static bool IsVoiceIdle(IXAudio2SourceVoice* voice);
	static bool SubmitWave(IXAudio2SourceVoice* voice, const std::vector<float>& wave, bool isLooping);

	// 同じ音は、前に鳴らしてからこの時間が経つまで鳴らさない（約 2 フレームぶん）。
	// まったく同じ波形を同時に重ねると、音色は変わらず音量だけが倍々になって割れるため
	static constexpr uint64_t MIN_REPEAT_INTERVAL_US = 30000;

	// 効果音が何個か重なっても割れにくいよう、全体を少し控えめにしておく
	static constexpr float DEFAULT_MASTER_VOLUME = 0.8f;

	// BGM は効果音のじゃまをしないよう、小さめに流す
	static constexpr float MUSIC_VOLUME = 0.6f;
	static constexpr float MIN_VOLUME = 0.0f;
	static constexpr float MAX_VOLUME = 1.0f;

	static constexpr uint32_t CHANNEL_COUNT = 1;	// モノラル
	static constexpr uint64_t US_PER_MS = 1000;
};
