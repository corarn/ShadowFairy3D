#pragma once
#include <cstdint>

// 光・影・くぼみの暗さ・霧の調整値。SceneRenderer が読む。
// SceneRenderer.h に並べておくと、ほかの調整値（ブルームなど）と同じ場所を別の人が同時に直すことになるので、ファイルを分けてある。
struct LightingSettings
{
	// 影の画像の1辺（ピクセル）
	static constexpr uint32_t SHADOW_MAP_SIZE = 4096;

	// 動くキャラクター（猫・敵・ボス・リング）だけを描く、月から見た影の地図の1辺（ピクセル）。
	// 舞台の地図と同じ範囲・同じ細かさ（半分の 2048 では、キャラクターの体に落ちる自分の影が粗く、止めた絵でもふちがちらついた）
	static constexpr uint32_t CHARACTER_SHADOW_MAP_SIZE = 4096;

	// キャラクターの真下の丸い影。体の部品の包む球を、横（xz）に重なるものどうしで 1 体ぶんにまとめ、まとめた広さ × これを半径にする
	// （包む球は体より大きめなので、少し小さくする）。半径はこの間に収める（m）
	static constexpr float GROUND_BLOB_RADIUS_SCALE = 0.7f;
	static constexpr float GROUND_BLOB_MIN_RADIUS = 0.3f;
	static constexpr float GROUND_BLOB_MAX_RADIUS = 1.6f;
	// 丸い影を作る高さの範囲。体のいちばん下が、床（高さ 0）よりこれ以上下（床に座っている敵・ボス）か、これ以上上の物は作らない
	// （光の計算は、床より 0.2 m 以上下の物の丸い影を描かず、3.5 m 上で消しきる。Lighting.hlsl の GROUND_SHADOW_ABOVE_TOLERANCE・GROUND_SHADOW_FADE_END と合わせる。
	// 描かれない影で 16 の枠を使わないため）
	static constexpr float GROUND_BLOB_FLOOR_HEIGHT = 0.0f;
	static constexpr float GROUND_BLOB_BELOW_FLOOR_LIMIT = 0.2f;
	static constexpr float GROUND_BLOB_ABOVE_FLOOR_LIMIT = 3.5f;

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
