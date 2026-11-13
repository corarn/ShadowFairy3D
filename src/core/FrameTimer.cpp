#include "core/FrameTimer.h"
#include <algorithm>
#include <iostream>
#include <Windows.h>

FrameTimer::FrameTimer()
{
	m_lastTickUs = GetNowUs();
}

uint64_t FrameTimer::Tick()
{
	const uint64_t nowUs = GetNowUs();
	const uint64_t deltaUs = nowUs - m_lastTickUs;
	m_lastTickUs = nowUs;

	m_windowElapsedUs += deltaUs;
	m_windowFrameCount++;
	m_windowWorstUs = std::max(m_windowWorstUs, deltaUs);
	m_totalElapsedUs += deltaUs;
	m_totalFrameCount++;
	m_totalWorstUs = std::max(m_totalWorstUs, deltaUs);

	if (m_windowElapsedUs >= LOG_INTERVAL_US)
	{
		if (m_isLogEnabled)
		{
			const uint64_t averageUs = m_windowElapsedUs / m_windowFrameCount;
			std::cout << "[frame] avg " << averageUs << " us, worst " << m_windowWorstUs << " us"
				<< ((m_windowWorstUs > TARGET_FRAME_US) ? "  (over 60fps budget)" : "") << std::endl;
		}
		m_windowElapsedUs = 0;
		m_windowFrameCount = 0;
		m_windowWorstUs = 0;
	}
	return deltaUs;
}

uint64_t FrameTimer::GetNowUs()
{
	LARGE_INTEGER frequency;
	LARGE_INTEGER counter;
	QueryPerformanceFrequency(&frequency);
	QueryPerformanceCounter(&counter);

	// 先に秒と余りに分けてから掛ける。そのまま 100万を掛けると、長く動かしたときに桁があふれるため
	constexpr uint64_t US_PER_SEC = 1000000;
	const uint64_t ticks = static_cast<uint64_t>(counter.QuadPart);
	const uint64_t ticksPerSec = static_cast<uint64_t>(frequency.QuadPart);
	return (ticks / ticksPerSec) * US_PER_SEC + (ticks % ticksPerSec) * US_PER_SEC / ticksPerSec;
}

uint64_t FrameTimer::GetAverageFrameUs() const
{
	return (m_totalFrameCount > 0) ? (m_totalElapsedUs / m_totalFrameCount) : 0;
}

uint64_t FrameTimer::GetWorstFrameUs() const
{
	return m_totalWorstUs;
}

void FrameTimer::SetLogEnabled(bool enabled)
{
	m_isLogEnabled = enabled;
}
