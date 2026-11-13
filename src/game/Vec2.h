#pragma once

// 地面の上の位置や向き。ゲームのルール（移動・当たり判定）は全部、この平らな面の上で計算する。
// x は右、y は奥。3D 空間に置くときは (x, 高さ, y) になる。
struct Vec2
{
	float x = 0.0f;
	float y = 0.0f;

	Vec2() = default;
	Vec2(float xValue, float yValue);

	Vec2 operator+(const Vec2& other) const;
	Vec2 operator-(const Vec2& other) const;
	Vec2 operator*(float scale) const;
	Vec2 operator/(float divisor) const;
	Vec2& operator+=(const Vec2& other);

	float Length() const;
	float LengthSquared() const;
	float Dot(const Vec2& other) const;

	// 長さを 1 にそろえたもの。長さが 0 のときは (0, 0) のまま返す
	Vec2 Normalized() const;

	static float Distance(const Vec2& a, const Vec2& b);
	static Vec2 Lerp(const Vec2& a, const Vec2& b, float t);
};
