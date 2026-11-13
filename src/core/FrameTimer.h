#pragma once
#include <cstdint>

// 1フレームにかかった時間を測り、1秒ごとに平均と最大をログに出す。
// 60fps を保つには、1フレームが 16667 マイクロ秒以内に収まっている必要がある。
class FrameTimer
{
public:
	FrameTimer();

	// 前に呼んでからの経過時間（マイクロ秒）を返し、統計に足す
	uint64_t Tick();

	// 今の時刻（マイクロ秒）。起動してからの時間ではなく、差を取って使う
	static uint64_t GetNowUs();

	uint64_t GetAverageFrameUs() const;
	uint64_t GetWorstFrameUs() const;
	void SetLogEnabled(bool enabled);

private:
	uint64_t m_lastTickUs = 0;
	uint64_t m_windowElapsedUs = 0;
	uint64_t m_windowFrameCount = 0;
	uint64_t m_windowWorstUs = 0;
	uint64_t m_totalElapsedUs = 0;
	uint64_t m_totalFrameCount = 0;
	uint64_t m_totalWorstUs = 0;
	bool m_isLogEnabled = true;

	static constexpr uint64_t LOG_INTERVAL_US = 1000000;
	static constexpr uint64_t TARGET_FRAME_US = 16667;
};
