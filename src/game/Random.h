#pragma once
#include <cstdint>

// でたらめな数を作る。同じ種（seed）からは毎回同じ並びが出るので、撮影モードで何度撮っても同じ絵になる。
class Random
{
public:
	explicit Random(uint32_t seed = DEFAULT_SEED);

	// 0 以上 1 未満
	float NextFloat();
	float NextRange(float minValue, float maxValue);

	// 0 以上 count 未満の整数
	uint32_t NextIndex(uint32_t count);

private:
	uint32_t m_state;

	uint32_t NextBits();

	static constexpr uint32_t DEFAULT_SEED = 20261113;
};
