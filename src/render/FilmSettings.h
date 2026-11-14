#pragma once
#include <cstdint>

// 仕上げ（光のにじみ・色の調整・画面の四すみの暗さ・露出）の調整値。SceneRenderer が読む。
// SceneRenderer.h に並べておくと、ほかの調整値（影・霧など）と同じ場所を別の人が同時に直すことになるので、ファイルを分けてある。
struct FilmSettings
{
	// 光のにじみ（ブルーム）：重ねる段の数と、足す強さ
	static constexpr uint32_t BLOOM_MIP_COUNT = 6;
	static constexpr float BLOOM_STRENGTH = 0.12f;

	// 画面の四すみを暗くする強さ
	static constexpr float VIGNETTE_STRENGTH = 0.55f;

	// 露出（絵ぜんたいの明るさ）の初めの値
	static constexpr float DEFAULT_EXPOSURE = 0.85f;
};
