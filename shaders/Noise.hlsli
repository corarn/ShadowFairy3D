// 模様づくりに使う「でたらめに見えるが、同じ入力には同じ値を返す」関数。
#ifndef NOISE_HLSLI
#define NOISE_HLSLI

// マスの番号を 0 ～ period-1 の範囲に折り返す。
// fmod は割り算の誤差で、ちょうど period のときに 0 へ戻らないことがある（模様の端がつながらなくなる）。
// マスの真ん中（+0.5）で割ることで、誤差があっても必ず同じマスに落ちるようにしている
float2 WrapCell(float2 cell, float period)
{
	return cell - period * floor((cell + 0.5f) / period);
}

float Hash21(float2 p)
{
	p = frac(p * float2(123.34f, 456.21f));
	p += dot(p, p + 45.32f);
	return frac(p.x * p.y);
}

float2 Hash22(float2 p)
{
	const float n = Hash21(p);
	return float2(n, Hash21(p + n * 37.0f));
}

float Hash31(float3 p)
{
	p = frac(p * 0.1031f);
	p += dot(p, p.yzx + 33.33f);
	return frac((p.x + p.y) * p.z);
}

// なめらかにつながる 0～1 のノイズ。period ごとに同じ模様が繰り返すので、タイルにしても継ぎ目が出ない
float ValueNoise(float2 p, float period)
{
	const float2 cell = floor(p);
	float2 f = frac(p);
	f = f * f * (3.0f - 2.0f * f);
	const float a = Hash21(WrapCell(cell + float2(0.0f, 0.0f), period));
	const float b = Hash21(WrapCell(cell + float2(1.0f, 0.0f), period));
	const float c = Hash21(WrapCell(cell + float2(0.0f, 1.0f), period));
	const float d = Hash21(WrapCell(cell + float2(1.0f, 1.0f), period));
	return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

// 細かさの違うノイズを重ねたもの。雲・汚れ・岩肌のような自然なむらになる
float Fbm(float2 p, float period, int octaveCount)
{
	float sum = 0.0f;
	float amplitude = 0.5f;
	float total = 0.0f;
	for (int i = 0; i < octaveCount; i++)
	{
		sum += ValueNoise(p, period) * amplitude;
		total += amplitude;
		p *= 2.0f;
		period *= 2.0f;
		amplitude *= 0.5f;
	}
	return sum / total;
}

float ValueNoise3(float3 p)
{
	const float3 cell = floor(p);
	float3 f = frac(p);
	f = f * f * (3.0f - 2.0f * f);
	const float n000 = Hash31(cell + float3(0, 0, 0));
	const float n100 = Hash31(cell + float3(1, 0, 0));
	const float n010 = Hash31(cell + float3(0, 1, 0));
	const float n110 = Hash31(cell + float3(1, 1, 0));
	const float n001 = Hash31(cell + float3(0, 0, 1));
	const float n101 = Hash31(cell + float3(1, 0, 1));
	const float n011 = Hash31(cell + float3(0, 1, 1));
	const float n111 = Hash31(cell + float3(1, 1, 1));
	return lerp(
		lerp(lerp(n000, n100, f.x), lerp(n010, n110, f.x), f.y),
		lerp(lerp(n001, n101, f.x), lerp(n011, n111, f.x), f.y), f.z);
}

float Fbm3(float3 p, int octaveCount)
{
	float sum = 0.0f;
	float amplitude = 0.5f;
	float total = 0.0f;
	for (int i = 0; i < octaveCount; i++)
	{
		sum += ValueNoise3(p) * amplitude;
		total += amplitude;
		p *= 2.03f;
		amplitude *= 0.5f;
	}
	return sum / total;
}

// いちばん近い点までの距離（x）と、2番目に近い点との差（y）。石の割れ目や敷石の形づくりに使う
float2 Voronoi(float2 p, float period)
{
	const float2 cell = floor(p);
	const float2 f = frac(p);
	float nearest = 8.0f;
	float second = 8.0f;
	for (int y = -1; y <= 1; y++)
	{
		for (int x = -1; x <= 1; x++)
		{
			const float2 neighbor = float2(x, y);
			const float2 seed = Hash22(WrapCell(cell + neighbor, period));
			const float gap = length(neighbor + seed - f);
			if (gap < nearest)
			{
				second = nearest;
				nearest = gap;
			}
			else if (gap < second)
			{
				second = gap;
			}
		}
	}
	return float2(nearest, second - nearest);
}

#endif
