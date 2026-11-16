#pragma once
#include <cstdint>

// 光・影・くぼみの暗さ・霧の調整値。SceneRenderer が読む。
// SceneRenderer.h に並べておくと、ほかの調整値（ブルームなど）と同じ場所を別の人が同時に直すことになるので、ファイルを分けてある。
struct LightingSettings
{
	// 影の画像の1辺（ピクセル）
	static constexpr uint32_t SHADOW_MAP_SIZE = 4096;

	// くぼみの暗さ（SSAO）：画面の何分の1の大きさで計算するか・調べる半径（m）・暗くする強さ
	static constexpr uint32_t AMBIENT_OCCLUSION_DOWNSCALE = 2;
	static constexpr float AMBIENT_OCCLUSION_RADIUS = 0.7f;
	// 面の正面にある物ほど強く数える計算に変えて、平均の暗さが少し弱まったので、そのぶん強くしてある
	static constexpr float AMBIENT_OCCLUSION_STRENGTH = 2.0f;

	// 遠くをかすませる霧：濃さ・高い所ほど薄くなる速さ・かすみ始める距離（m）
	static constexpr float FOG_DENSITY = 0.007f;
	static constexpr float FOG_HEIGHT_FALLOFF = 0.12f;
	static constexpr float FOG_START_DISTANCE = 22.0f;
};
