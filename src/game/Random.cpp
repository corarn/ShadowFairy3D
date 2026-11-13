#include "game/Random.h"

Random::Random(uint32_t seed) : m_state(seed != 0 ? seed : DEFAULT_SEED)
{
}

float Random::NextFloat()
{
	// 上位 24bit だけ使う。float が正確に表せる整数の範囲に収めるため
	constexpr float SCALE = 1.0f / 16777216.0f;
	return static_cast<float>(NextBits() >> 8) * SCALE;
}

float Random::NextRange(float minValue, float maxValue)
{
	return minValue + (maxValue - minValue) * NextFloat();
}

uint32_t Random::NextIndex(uint32_t count)
{
	return (count == 0) ? 0 : (NextBits() % count);
}

// xorshift：ビットをずらして混ぜるだけの、軽くて十分ばらける方法
uint32_t Random::NextBits()
{
	m_state ^= m_state << 13;
	m_state ^= m_state >> 17;
	m_state ^= m_state << 5;
	return m_state;
}
