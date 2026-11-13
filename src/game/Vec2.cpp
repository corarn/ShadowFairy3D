#include "game/Vec2.h"
#include <cmath>

Vec2::Vec2(float xValue, float yValue) : x(xValue), y(yValue)
{
}

Vec2 Vec2::operator+(const Vec2& other) const
{
	return Vec2(x + other.x, y + other.y);
}

Vec2 Vec2::operator-(const Vec2& other) const
{
	return Vec2(x - other.x, y - other.y);
}

Vec2 Vec2::operator*(float scale) const
{
	return Vec2(x * scale, y * scale);
}

Vec2 Vec2::operator/(float divisor) const
{
	return Vec2(x / divisor, y / divisor);
}

Vec2& Vec2::operator+=(const Vec2& other)
{
	x += other.x;
	y += other.y;
	return *this;
}

float Vec2::Length() const
{
	return std::sqrt(LengthSquared());
}

float Vec2::LengthSquared() const
{
	return x * x + y * y;
}

float Vec2::Dot(const Vec2& other) const
{
	return x * other.x + y * other.y;
}

Vec2 Vec2::Normalized() const
{
	const float length = Length();
	if (length <= 0.0f)
	{
		return Vec2(0.0f, 0.0f);
	}
	return Vec2(x / length, y / length);
}

float Vec2::Distance(const Vec2& a, const Vec2& b)
{
	return (a - b).Length();
}

Vec2 Vec2::Lerp(const Vec2& a, const Vec2& b, float t)
{
	return a + (b - a) * t;
}
