#pragma once
#include <cstdint>

// 光・影・くぼみの暗さ・霧の調整値。SceneRenderer が読む。
// SceneRenderer.h に並べておくと、ほかの調整値（ブルームなど）と同じ場所を別の人が同時に直すことになるので、ファイルを分けてある。
struct LightingSettings
{
	// 影の画像の1辺（ピクセル）
	static constexpr uint32_t SHADOW_MAP_SIZE = 4096;

	// 動くキャラクター（猫・敵・ボス・リング）だけを描く、影の地図の1辺（ピクセル）。
	// 月から見た地図は、舞台の地図と同じ範囲を半分の細かさで描く（キャラクターの影は、やわらかくぼかして薄く掛けるので、細かさは要らない）
	static constexpr uint32_t CHARACTER_SHADOW_MAP_SIZE = 2048;
	// 真上から見た地図（キャラクターの真下に落とす、丸いやわらかい影のため）。ぼかして使うので、さらに粗くてよい
	static constexpr uint32_t CHARACTER_GROUND_MAP_SIZE = 1024;
	// 真上から見るカメラを、影の範囲の中心から何 m 上に置くか（舞台でいちばん高い所にいるキャラクターより上）。奥行きはその 2 倍まで取る
	static constexpr float CHARACTER_GROUND_EYE_HEIGHT = 40.0f;

	// くぼみの暗さ（SSAO）：画面の何分の1の大きさで計算するか・調べる半径（m）・暗くする強さ
	static constexpr uint32_t AMBIENT_OCCLUSION_DOWNSCALE = 2;
	static constexpr float AMBIENT_OCCLUSION_RADIUS = 0.7f;
	// 面の正面にある物ほど強く数える計算に変えて、平均の暗さが少し弱まったので、そのぶん強くしてある
	// （2.0 だと、石畳の目地が黒い細かい格子になって、猫や敵と同じ強さで目に入った）
	static constexpr float AMBIENT_OCCLUSION_STRENGTH = 1.5f;

	// 遠くをかすませる霧：濃さ・高い所ほど薄くなる速さ・かすみ始める距離（m）
	// （背景が手前と同じ濃さで遊ぶ場所と競っていたので、近めからかすませる。35 m で約 2 割、60 m で約 4 割）
	static constexpr float FOG_DENSITY = 0.012f;
	static constexpr float FOG_HEIGHT_FALLOFF = 0.08f;
	static constexpr float FOG_START_DISTANCE = 17.0f;
};
