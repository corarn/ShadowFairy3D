#include "scene/BossView.h"
#include <algorithm>
#include <cmath>
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

namespace
{
	// 予告の色。危ない所は赤、ギミックは「何をすればよいか」が色で分かるように変える
	const XMFLOAT3 DANGER_COLOR(8.0f, 1.6f, 0.15f);
	const XMFLOAT3 STACK_COLOR(7.5f, 5.5f, 1.0f);	// 集合：金色（リングと同じ色＝2体で1つ）
	const XMFLOAT3 SPREAD_COLOR(7.0f, 1.0f, 5.5f);	// 散開：赤紫
	const XMFLOAT3 CLEARED_COLOR(2.5f, 7.0f, 6.0f);	// ギミックをこなせたときの光

	// 色あわせの円の色。GameView の、猫の足元の目印と同じ色にしてある（黒猫＝紫、白猫＝水色）
	const XMFLOAT3 TOWER_COLORS[Game::PLAYER_COUNT] =
	{
		XMFLOAT3(2.6f, 0.9f, 5.2f),
		XMFLOAT3(0.7f, 3.2f, 5.0f),
	};

	const XMFLOAT3 EYE_COLOR(1.0f, 0.10f, 0.05f);
	const XMFLOAT3 EYE_GLOW(5.0f, 0.5f, 0.25f);
	const XMFLOAT3 GOLD_COLOR(1.00f, 0.72f, 0.28f);
	const XMFLOAT3 GOLD_GLOW(0.16f, 0.10f, 0.02f);
	const XMFLOAT3 AURA_COLOR(8.0f, 1.6f, 0.5f);
	// 腕の残像の色（敵の攻撃＝赤・橙。猫・予告を隠さないよう弱め）
	const XMFLOAT3 TRAIL_COLOR(2.0f, 0.6f, 0.1f);
	// 気絶の星の色（黄〜金。金 = 「今がチャンス」の色）
	const XMFLOAT3 DIZZY_STAR_COLOR(5.0f, 3.9f, 0.9f);
	// 気絶の星の形の番号。Mesh.hlsl（GlowShapes.hlsli）の GLOW_BLAST の部品の番号・GameView の BlastStyle::DizzyStar と同じにすること。
	// 番号と模様のずらしを、phase に「番号 × BLAST_STYLE_STRIDE + ずらし」で入れる
	constexpr float DIZZY_STAR_STYLE = 14.0f;
	constexpr float BLAST_STYLE_STRIDE = 1000.0f;

	// 宝石とぬれた鼻の、自分で光る強さ（頂点の色が掛かる）。夜の舞台でも色が沈まないように
	const XMFLOAT3 GEM_GLOW(0.9f, 0.9f, 0.9f);
	const XMFLOAT3 NOSE_GLOW(0.10f, 0.10f, 0.10f);

	// 腕を何もしていないときの角度。腕を大きくしたので、真下に下ろすと手が床にもぐる。
	// 前へ約 50 度・外へ約 6 度出して、こぶしを体の前に構えた形にする
	constexpr float REST_ARM_PITCH = -0.85f;
	constexpr float REST_ARM_SPREAD = 0.10f;

	// 腕（前足）を置くときの拡大率。遊ぶときの斜め上のカメラから、振りかぶり・振り抜きが読めるように大きくする。
	// 腕のモデルの原点が肩の関節（回す中心）なので、大きくしても回す中心は動かない
	constexpr float ARM_SCALE = 1.3f;

	// 頭の、ふだんの上向きの角度（ラジアン。マイナスで上）。斜め上のカメラから、目・鼻・前歯が見えるようにする
	constexpr float HEAD_REST_PITCH = -0.25f;

	// ---- 構えの段取り（予備動作の進み具合の割合） ----
	// ここまでゆっくり構える → ここまで構えの頂点で止まる → 残りで、さらに少し深く引く（「打つぞ」の合図）
	constexpr float WINDUP_END_RATIO = 0.60f;
	constexpr float HOLD_END_RATIO = 0.85f;
	// 最後に深く引く量（構えの大きさに対する割合）
	constexpr float WINDUP_EXTRA_PULL = 0.25f;
	// 構えの頂点で止まっている間の合図：目の光の強さ・体のふくらみ・ふるえ（m）
	constexpr float HOLD_EYE_GLOW = 1.6f;
	constexpr float HOLD_INFLATE = 0.035f;
	constexpr float HOLD_SHAKE = 0.018f;
	// 頂点で止まっている間に、ためが進むほど足す量：縦に沈める割合・横へふくらむ割合・ふるえ（m）
	constexpr float HOLD_CHARGE_CROUCH = 0.08f;
	constexpr float HOLD_CHARGE_WIDEN = 0.10f;
	constexpr float HOLD_CHARGE_SHAKE = 0.02f;
	// 構えの時間ぜんたいで、上から見て輪郭が変わる量：体を縦に縮める割合・肩を張る角度・頭を下げる角度
	constexpr float CAST_CROUCH = 0.08f;
	constexpr float CAST_SHOULDER_SPREAD = 0.22f;
	constexpr float CAST_HEAD_DROP = 0.20f;
	// 打つ直前の、細かいふるえ（秒・m）
	constexpr float TREMOR_SEC = 0.10f;
	constexpr float TREMOR_SHAKE = 0.035f;
	// 構えの前半で、体を縦に伸ばす割合（反って伸び上がる。後半のためで沈むのと合わせて、上から輪郭の大きさが変わって見える）
	constexpr float CAST_RISE_STRETCH = 0.10f;
	// 振り始める直前の SNAP_SEC 秒で、一瞬ぐっと縮む（「来る」の合図）：縦に縮める割合・横へ広がる割合・さらに後ろへ引く量（m）
	constexpr float SNAP_SEC = 0.10f;
	constexpr float SNAP_SQUASH = 0.12f;
	constexpr float SNAP_WIDEN = 0.08f;
	constexpr float SNAP_PULL = -0.15f;

	// ---- 振り抜き ----
	// 振り抜く秒数。行き過ぎる量（振りの大きさに対する割合）と、行き過ぎから戻る秒数。元の姿勢へ戻り始める秒
	// （0.05 秒だと、0.08 秒ごとのコマでは 1 コマで飛んで見えた）
	// （0.11 秒だと、60fps の 1 コマで腕が 50 度ほど進み、構え → 振り抜き がつながって見えなかった）
	constexpr float STRIKE_SEC = 0.14f;
	// 腕の角度（いちばん最後に動く関節）を、判定の瞬間よりこの秒数だけ前から振り始める（振り抜きの山が、判定の瞬間〜少し後に来るように）
	constexpr float STRIKE_LEAD_SEC = 0.08f;
	// 関節ごとの振り始めのずれ（秒）。体の前のめり・ひねり → 突き出し → 腕の開き → 腕の角度、の順に、この秒数ずつ先に動く
	// （全部が同じ時刻・同じ曲線で動くと、途中の絵がほとんど無く、1 コマで飛んで見えた）
	constexpr float JOINT_STAGGER_SEC = 0.025f;
	// 振り抜きの曲線の、「ゆっくり動き出す S 字」を混ぜる割合（0 = 最初が速い 2 乗の曲線だけ）。動き出しの 1〜2 コマの絵を増やす
	constexpr float STRIKE_EASE_IN_MIX = 0.5f;
	// 振り抜く間に、振る向きへ体や腕を伸ばす割合（スミア）
	constexpr float SMEAR_STRETCH = 0.15f;
	constexpr float OVERSHOOT_RATIO = 0.18f;
	// 振り抜いた後、行き過ぎた形で止める秒数と、その間に戻り始める少しの量（完全に止めると、固まった絵に見える）
	constexpr float OVERSHOOT_HOLD_SEC = 0.20f;
	constexpr float OVERSHOOT_HOLD_DRIFT = 0.15f;
	// 行き過ぎから戻る秒数（ゆっくり）
	constexpr float OVERSHOOT_SETTLE_SEC = 0.22f;
	constexpr float RECOVER_START_SEC = 0.45f;
	// 振り抜きに入ってから、構えで足した差分（肩の張り・目の光・ため咆哮の光など）を抜ききるまでの秒数。
	// 0 だと、構え → 振り抜きの 1 コマで、腕・頭・目の光がまとめて飛んで見えた
	constexpr float CAST_RELEASE_SEC = 0.2f;
	// 振り始めてから、構えの最後のふるえを消しきるまでの秒数（60fps の 2〜3 コマ）
	constexpr float SHAKE_RELEASE_SEC = 0.04f;
	// 振り始めの時刻を「構えの進み具合」に直すとき、構えの秒数を、先に振り始める秒数よりこれだけは長いとみなす（0 で割らないため）
	constexpr float MIN_CAST_BEYOND_LEAD_SEC = 0.01f;
	// 状態の全体の秒数を「経過秒 ÷ 進み具合」で求めるときの、進み具合の下限（これより前は、決まった値を使う）
	constexpr float MIN_PROGRESS_FOR_DURATION = 0.05f;
	// 攻撃の後のすきの秒数と、ブレイクで動けない秒数。Boss の RECOVER_SEC・STUN_SEC と同じ値にすること
	// （Boss では private で読めないため、ここに同じ値を置いている。段階が進んだときの速さの倍率は入っていない。
	//  すきの長さは、状態に入ってからの秒数と進み具合から求めるので、これは状態に入った直後の仮の値にだけ使う）
	constexpr float BOSS_RECOVER_SEC = 0.9f;
	constexpr float BOSS_STUN_SEC = 5.0f;
	// 段階 2 からの、2 発目のパンチの判定が、1 発目の何秒後か。Boss.cpp の SECOND_PUNCH_DELAY_SEC と同じ値にすること
	// （Boss では関数の中の定数で読めないため。Boss では「予備動作の秒数 + この秒数」なので、速さの倍率は掛からない）
	constexpr float SECOND_PUNCH_DELAY_SEC = 0.45f;

	// ---- なぐる ----
	// 構え：腕を体の横から後ろへ大きく引く（＋で後ろ）。振り抜き：前へまっすぐ突き出す。
	// （頭の上へ振りかぶる形は、遊ぶときの斜め上のカメラからは、腕がカメラの方を向いて縮んで見え、大きな頭にも隠れて読めなかった）
	// （1.3 / 0.55 で腕を真後ろへ引くと、上からは体と頭の陰になって見えなかった。外側・上へ大きく開き、上から見て腕が輪郭から出る形にする）
	constexpr float PUNCH_WINDUP_PITCH = 0.55f;
	constexpr float PUNCH_STRIKE_PITCH = -1.45f;
	constexpr float PUNCH_ARM_SPREAD = 1.35f;
	constexpr float PUNCH_WINDUP_TWIST = -0.32f;
	constexpr float PUNCH_WINDUP_LEAN = -0.25f;
	// 構えで、体を攻撃の向きと反対へ引く量（m。見た目だけ。振り抜きで前へ出て、すきの間に元の位置へ戻る）
	constexpr float PUNCH_WINDUP_LUNGE = -0.40f;
	// 振り抜いたときの前のめり（0.40 だと、反った構えから一気に倒れて、上から見て急に背中と冠の後ろだけになった）
	constexpr float PUNCH_STRIKE_LEAN = 0.22f;
	// 振り抜いたときに、体ごと前へ出る量（m。見た目だけ）
	constexpr float PUNCH_LUNGE = 0.5f;

	// ---- かみつき ----
	// のけぞり（頭・体の傾き）と、後ろへ引く量（m）
	// （-1.10 / -0.50 だと、上からのカメラに顔とおなかが向き、かむ瞬間に前へ倒れて背中が見えると、
	//  1 コマで体の向きが 180 度変わったように見えた。体の向き（yaw）は、すきの間は変えていない）
	// （-0.80 / -0.30 でも、構えの頂点で顔が真上を向いてカメラに見え、かむ瞬間に背中へ変わる 2 コマが「振り向き」に見えた）
	constexpr float BITE_WINDUP_HEAD = -0.50f;
	constexpr float BITE_WINDUP_LEAN = -0.25f;
	constexpr float BITE_WINDUP_LUNGE = -0.45f;
	// かむ瞬間：扇形の先のほうへ、頭と体を一気に突き出す（m・ラジアン。見た目だけで、当たり判定は動かさない）
	constexpr float BITE_LUNGE = 1.4f;
	// （前へ倒しすぎると、上から見て急に背中だけになった）
	constexpr float BITE_STRIKE_HEAD = 0.30f;
	constexpr float BITE_STRIKE_LEAN = 0.15f;
	constexpr float BITE_LUNGE_SEC = 0.14f;
	// かみついた形で止める秒数と、ゆっくり戻る秒数（0.08 / 0.30 だと、余韻が無く、すぐ元へ戻って見えた）
	constexpr float BITE_HOLD_SEC = 0.20f;
	constexpr float BITE_RETURN_SEC = 0.40f;
	// 構えの間、頭を左右へゆっくり振って狙いを付ける（ラジアン・ラジアン毎秒）。止まった絵に見えないように
	constexpr float BITE_AIM_SWAY = 0.12f;
	constexpr float BITE_AIM_SPEED = 5.0f;
	// 打つ直前に、頭の振れ幅を絞る割合と、構えで腕を外へ開く角度（ラジアン）
	constexpr float BITE_AIM_NARROW = 0.5f;
	constexpr float BITE_WINDUP_ARM_SPREAD = 0.5f;

	// ---- なぎ払い ----
	constexpr float CLEAVE_WINDUP_SPREAD = 2.1f;
	constexpr float CLEAVE_WINDUP_PITCH = -0.4f;
	constexpr float CLEAVE_WINDUP_TWIST = 0.5f;
	// 構えで体を後ろへ引く量と、振り抜きで前へ出る量（m。見た目だけ）
	constexpr float CLEAVE_WINDUP_LUNGE = -0.30f;
	constexpr float CLEAVE_STRIKE_LUNGE = 0.20f;
	// ---- しっぽなぎ払い：攻撃は後ろなので、構えで体を前へ出し（反対向きへ引く）、振り抜きで後ろへ戻る（m） ----
	constexpr float TAIL_WINDUP_LUNGE = 0.35f;
	constexpr float TAIL_STRIKE_LUNGE = -0.20f;
	// ---- とっしん：構えで、走り出す前に後ろへ引く量（m） ----
	constexpr float CHARGE_WINDUP_LUNGE = -0.40f;

	// ---- のしかかり ----
	// 頂点で止まる秒数と、落ちる秒数。着地の時刻（予備動作の終わり）から逆算して決める
	constexpr float SLAM_HANG_SEC = 0.20f;
	constexpr float SLAM_FALL_SEC = 0.12f;
	constexpr float SLAM_AIR_ARM_PITCH = -2.6f;
	constexpr float SLAM_LAND_ARM_PITCH = -0.4f;
	// 着地のつぶれ（縦・横の倍率）と、つぶれたまま止める秒数。そのあと行き過ぎて（縦に伸びて）戻る
	constexpr float SLAM_LAND_SQUASH = 0.82f;
	constexpr float SLAM_LAND_WIDEN = 1.18f;
	constexpr float SLAM_LAND_HOLD_SEC = 0.09f;
	constexpr float SLAM_REBOUND_SEC = 0.14f;
	constexpr float SLAM_SETTLE_SEC = 0.25f;
	constexpr float SLAM_REBOUND_SQUASH = 1.08f;
	constexpr float SLAM_REBOUND_WIDEN = 0.95f;
	// 空中で腕をばたつかせる速さ（ラジアン毎秒）と角度
	constexpr float SLAM_FLAIL_SPEED = 9.0f;
	constexpr float SLAM_FLAIL_ANGLE = 0.30f;
	// 左うでのばたつきを、右うでからずらす量（ラジアン。左右がそろうと、ぎこちなく見える）
	constexpr float SLAM_FLAIL_LEFT_PHASE = 1.6f;
	// 空中の腕の開き（ラジアン）と、その開きをゆらす幅・速さ（ばたつきの速さに対する割合）・左右のずれ
	constexpr float SLAM_AIR_ARM_SPREAD = 0.35f;
	constexpr float SLAM_AIR_SPREAD_FLAIL = 0.15f;
	constexpr float SLAM_SPREAD_SPEED_RATIO = 0.7f;
	constexpr float SLAM_SPREAD_LEFT_PHASE = 1.0f;
	// 空中の尻尾の振れ幅（ラジアン）・振る速さ（ばたつきの速さに対する割合）・巻き
	constexpr float SLAM_AIR_TAIL_SWING = 0.8f;
	constexpr float SLAM_TAIL_SPEED_RATIO = 0.8f;
	constexpr float SLAM_AIR_TAIL_CURL = 0.4f;
	// 着地の瞬間に、腕を左右へ開く角度（ラジアン。どすんと手をついた形）
	constexpr float SLAM_LAND_ARM_SPREAD = 0.9f;

	// ---- ブレイク（ため咆哮を止められた） ----
	// 白く光る秒数・尻もちをつくまでの秒数・ふらふらへ移り始める秒と、移り終わるまでの秒数
	// （白く光る秒数は、60fps の 2〜3 コマ。本当の時間で数える）
	constexpr float BREAK_FLASH_SEC = 0.05f;
	constexpr float BREAK_SIT_SEC = 0.30f;
	constexpr float BREAK_DIZZY_START_SEC = 0.45f;
	constexpr float BREAK_DIZZY_BLEND_SEC = 0.70f;
	// 冠を傾ける角度（約 30 度）と、白く光る強さ
	constexpr float BREAK_CROWN_TILT = 0.52f;
	// 目を回している間の、頭がぐるぐる回る速さ（ラジアン毎秒）
	constexpr float BREAK_DIZZY_SPEED = 3.5f;
	// 尻もち：縦のつぶれ・横の広がり・後ろへの傾き・頭の前への傾き・腕の振り上げ（ラジアン）・腕の開き・目の光
	constexpr float BREAK_SIT_SQUASH = 0.72f;
	constexpr float BREAK_SIT_WIDEN = 1.14f;
	constexpr float BREAK_SIT_LEAN = -0.12f;
	constexpr float BREAK_SIT_HEAD = 0.05f;
	constexpr float BREAK_SIT_ARM_PITCH = -1.3f;
	constexpr float BREAK_SIT_ARM_SPREAD = 1.1f;
	constexpr float BREAK_SIT_EYE_GLOW = 0.2f;
	// へたり込んで目を回す：縦のつぶれ・横の広がり・傾き・頭の前への傾きと、ぐるぐるの振れ幅（ラジアン）・腕・尻尾・目のちかちか・冠のぐらつき
	constexpr float BREAK_DIZZY_SQUASH = 0.80f;
	constexpr float BREAK_DIZZY_WIDEN = 1.08f;
	constexpr float BREAK_DIZZY_LEAN = -0.08f;
	constexpr float BREAK_DIZZY_HEAD = 0.05f;
	constexpr float BREAK_DIZZY_HEAD_CIRCLE = 0.12f;
	constexpr float BREAK_DIZZY_HEAD_ROLL = 0.28f;
	constexpr float BREAK_DIZZY_HEAD_YAW = 0.18f;
	constexpr float BREAK_DIZZY_BODY_ROLL = 0.05f;
	constexpr float BREAK_DIZZY_ARM_PITCH = -0.35f;
	constexpr float BREAK_DIZZY_ARM_SPREAD = 0.95f;
	constexpr float BREAK_DIZZY_TAIL_SWING = 0.3f;
	// 尻もちで尻尾を横へ振る角度と、巻き込む強さ（ラジアン）
	constexpr float BREAK_TAIL_SWING = 0.9f;
	// （1.0 では、カメラに背を向けたとき、尻尾の先が画面の左下まで伸びた）
	constexpr float BREAK_TAIL_CURL = 1.6f;
	// ため咆哮の構えの、この割合（7 秒の 15% = 約 1 秒）までに尻尾を巻き込み終える（早くブレイクされても、尻尾が飛ばないように）
	constexpr float BIG_ROAR_TAIL_RATIO = 0.15f;
	constexpr float BREAK_DIZZY_EYE_GLOW = 0.35f;
	constexpr float BREAK_DIZZY_EYE_FLICKER = 0.25f;
	constexpr float BREAK_EYE_FLICKER_SPEED = 11.0f;
	constexpr float BREAK_CROWN_WOBBLE = 0.08f;
	// （0.30 だと体の色も輪郭も消えて、真っ白なベタ塗りの板に見えた。体の色が残る強さにする）
	constexpr float BREAK_FLASH_STRENGTH = 0.12f;
	// 冠の回す中心（頭の座標。冠の底の中心。tools/blender/make_rat.py の CROWN_BASE をエンジンの座標に直したもの）と、傾いたときに横へずれる量
	const XMFLOAT3 CROWN_PIVOT(0.02f, 1.08f, 0.42f);
	constexpr float CROWN_SLIDE = 0.14f;

	// 毛の材質の「模様の繰り返し」に入れる値。Mesh.hlsl の BOSS_FUR_STYLE_THRESHOLD（1.5）以上で、ボスだけの毛の描き方になる
	constexpr float BOSS_FUR_STYLE = 2.0f;

	// 登場でほえるときの腕：前・上へ構える角度と、外への開き（ラジアン）
	constexpr float INTRO_ROAR_ARM_PITCH = -1.25f;
	constexpr float INTRO_ROAR_ARM_SPREAD = 0.65f;

	// のしかかりの空中：上る間の縦の伸び・横の細り、頂点で丸まる縦・横、落ちる間の縦の伸び・横の細り、空中で前へ回る角度（ラジアン）
	constexpr float SLAM_RISE_STRETCH = 1.16f;
	constexpr float SLAM_RISE_NARROW = 0.92f;
	constexpr float SLAM_HANG_SQUASH = 0.86f;
	constexpr float SLAM_HANG_WIDEN = 1.12f;
	constexpr float SLAM_FALL_STRETCH = 1.20f;
	constexpr float SLAM_FALL_NARROW = 0.90f;
	constexpr float SLAM_AIR_SPIN = 0.35f;
	// 頂点で腕を左右へ大きく広げる角度（上から見て、体の輪郭から腕が出る）
	constexpr float SLAM_HANG_ARM_SPREAD = 1.1f;

	// 頭（目・冠・鼻も）を置くときの拡大率。遊ぶときの斜め上のカメラから、顔の向きと何の生き物かが読めるように大きくする。
	// 模型の側で大きくすると、首の玉・目・冠・鼻の位置をすべて作り直すことになるので、置くときに拡大する
	constexpr float HEAD_SCALE = 1.25f;

	// 0→1 へ、最初と最後がゆるやかな S 字で進むカーブ
	float Ease(float t)
	{
		const float clamped = std::clamp(t, 0.0f, 1.0f);
		return clamped * clamped * (3.0f - 2.0f * clamped);
	}

	float Lerp(float from, float to, float t)
	{
		return from + (to - from) * t;
	}

	// 0→1 へ、最初が速く、最後がゆるやかに止まるカーブ（2 乗。振り抜き・跳び上がり）。GameHud の EaseOut（3 乗）とは別のカーブ
	float EaseOutQuad(float t)
	{
		const float clamped = std::clamp(t, 0.0f, 1.0f);
		return 1.0f - (1.0f - clamped) * (1.0f - clamped);
	}

	// 構えの深さ。0 = ふだん、1 = 構えの頂点、1 + WINDUP_EXTRA_PULL = 打つ直前（最後に深く引いた所）
	float WindupAmount(float progress)
	{
		// 頂点の間も、少しずつ深く構え続ける（止まった絵の並びに見えないように）
		// （0.85 だと、頂点で止まっている間の変化が、上からのカメラでは「同じポーズのまま」に見えた）
		// （0.75 でも、上からのカメラでは止まっている間の変化が読めなかった）
		constexpr float BUILD_SHARE = 0.6f;
		const float build = Ease(progress / WINDUP_END_RATIO) * BUILD_SHARE;
		const float creep = std::clamp((progress - WINDUP_END_RATIO) / (HOLD_END_RATIO - WINDUP_END_RATIO), 0.0f, 1.0f) * (1.0f - BUILD_SHARE);
		const float pull = Ease((progress - HOLD_END_RATIO) / (1.0f - HOLD_END_RATIO));
		return build + creep + WINDUP_EXTRA_PULL * pull;
	}

	// 構えの頂点に着いてからの合図の強さ（0～1）。頂点に着くころから強くなり、打つまで続く
	float HoldAmount(float progress)
	{
		constexpr float FADE_IN = 0.08f;
		return Ease((progress - (WINDUP_END_RATIO - FADE_IN)) / FADE_IN);
	}

	// 打つ直前（最後に深く引いた所）の値。rest から peak（構えの頂点）への動きを、WINDUP_EXTRA_PULL だけ先まで伸ばす
	float Deep(float rest, float peak)
	{
		return Lerp(rest, peak, 1.0f + WINDUP_EXTRA_PULL);
	}

	// 攻撃を出した直後の値。構えの値（windup）から STRIKE_SEC で一気に振り抜いて、振り抜いた値（strike）を少し行き過ぎ、
	// strike へ戻ってから、RECOVER_START_SEC の後にゆっくりふだんの値（rest）へ戻る。timeSec は判定の瞬間からの秒数。
	// 振り抜きは、判定の leadSec 前（timeSec がマイナス）から始まる（先に振り始めない攻撃では leadSec = 0）
	float Swing(float windup, float strike, float rest, float timeSec, float durationSec, float leadSec)
	{
		const float overshoot = strike + (strike - windup) * OVERSHOOT_RATIO;
		const float swingSec = timeSec + leadSec;
		// 行き過ぎた形で OVERSHOOT_HOLD_SEC 止め（少しだけ戻り始める）、そのあとゆっくり strike へ戻る
		const float drift = OVERSHOOT_HOLD_DRIFT * std::clamp((swingSec - STRIKE_SEC) / OVERSHOOT_HOLD_SEC, 0.0f, 1.0f);
		const float settle = Ease((swingSec - STRIKE_SEC - OVERSHOOT_HOLD_SEC) / OVERSHOOT_SETTLE_SEC);
		const float struck = (swingSec < STRIKE_SEC)
			? Lerp(windup, overshoot, Lerp(EaseOutQuad(swingSec / STRIKE_SEC), Ease(swingSec / STRIKE_SEC), STRIKE_EASE_IN_MIX))
			: Lerp(overshoot, strike, drift + (1.0f - drift) * settle);
		// すきが短いとき（2 発目のパンチなど）も、すきの終わりまでに rest へ戻りきるよう、戻り始めを早める
		const float recoverStartSec = std::min(RECOVER_START_SEC, durationSec * 0.5f);
		return Lerp(struck, rest, Ease((timeSec - recoverStartSec) / std::max(durationSec - recoverStartSec, 0.1f)));
	}

	// 振り抜いている間の、体や腕を伸ばす強さ（0～1）。振り始めから山になり、振り抜いたら消える
	float SmearAmount(float timeSec, float leadSec)
	{
		const float swing = (timeSec + leadSec) / (STRIKE_SEC + OVERSHOOT_SETTLE_SEC * 0.5f);
		return (swing > 0.0f && swing < 1.0f) ? std::sin(swing * XM_PI) : 0.0f;
	}

	// 判定の直前から振り抜きを始める攻撃か（のしかかり・とっしんは、判定の瞬間に体ごと動くので、前から振らない）
	bool LeadsStrike(BossAttack attack)
	{
		return attack != BossAttack::BodySlam && attack != BossAttack::Charge && attack != BossAttack::None;
	}

	// 判定の何秒前から振り抜きを始めるか（いちばん先に動く関節＝体の前のめり・ひねりの振り始め。先に振り始めない攻撃では 0）
	float StrikeLeadSec(BossAttack attack)
	{
		return LeadsStrike(attack) ? STRIKE_LEAD_SEC + 2.0f * JOINT_STAGGER_SEC : 0.0f;
	}

	// 状態の全体の秒数を、入ってからの秒数と進み具合から求める（段階・難しさの倍率が入った本当の秒数）。
	// 入った直後は割り算が不安定なので、決まった値（fallbackSec）を使う
	float EstimateDurationSec(float stateSec, float progress, float fallbackSec)
	{
		return (progress >= MIN_PROGRESS_FOR_DURATION) ? stateSec / progress : fallbackSec;
	}

	// 向き（地面の上）から、Y 軸まわりの回転角を出す。0 のとき奥（+Z）を向く
	float YawFromDirection(const Vec2& direction)
	{
		return std::atan2(direction.x, direction.y);
	}
}

bool BossView::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_body.gmdl", m_body);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_head.gmdl", m_head);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_eyes.gmdl", m_eyes);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_crown.gmdl", m_crown);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_cape.gmdl", m_cape);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_regalia.gmdl", m_regalia);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_regalia_gems.gmdl", m_regaliaGems);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_crown_gems.gmdl", m_crownGems);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_nose.gmdl", m_nose);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_arm_right.gmdl", m_arms[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_arm_left.gmdl", m_arms[1]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/rat_tail_segment.gmdl", m_tailSegment);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/boss/cheese.gmdl", m_cheese);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);
	return isCreated;
}

void BossView::Update(const Game& game, float deltaSec, ParticleSystem& particles, Random& random)
{
	m_timeSec += deltaSec;

	// ゲームの時間が進んだフレームか。ヒットストップの間は Game が止まり（Boss も進まない）、判定が済んだ予告が残ったままになる。
	// ボスがいないときも更新しておく（ボスが出た最初のフレームを「進んだ」と正しく見分けるため）
	const float gameElapsedSec = game.GetElapsedSec();
	const bool hasGameAdvanced = (gameElapsedSec != m_lastGameElapsedSec);
	// 最初のフレームは前の値が無いので、進んだ秒数は 0 とする
	const float gameDeltaSec = (m_lastGameElapsedSec < 0.0f) ? 0.0f : gameElapsedSec - m_lastGameElapsedSec;
	m_lastGameElapsedSec = gameElapsedSec;

	const Boss& boss = game.GetBoss();
	if (!boss.IsActive())
	{
		m_zoneFlashes.clear();
		m_isYawSnapped = false;
		m_yawVelocity = 0.0f;
		// 次にボスが出たとき、必ず「状態が変わった」と見分けて数え直すように、ありえない攻撃にしておく
		m_lastAttack = BossAttack::Count;
		m_stateSec = 0.0f;
		return;
	}

	// 今の状態に入ってからの秒数を、ゲームの時間で数える。状態・攻撃が変わったら 0 から。
	// リトライでゲームの時間が巻き戻ったとき（差分がマイナス）も 0 から数え直す
	const BossState state = boss.GetState();
	const BossAttack attack = boss.GetAttack();
	if (state != m_lastState || attack != m_lastAttack || gameDeltaSec < 0.0f)
	{
		// 構えが終わったら、その本当の秒数を覚えておく（すきの間に、構えの最後の姿勢を作り直すのに使う）
		if (m_lastState == BossState::Casting && gameDeltaSec >= 0.0f)
		{
			m_lastCastSec = m_stateSec + gameDeltaSec;
		}
		m_stateSec = 0.0f;
		if (state == BossState::Stunned)
		{
			m_stunStartTimeSec = m_timeSec;
		}
		m_lastState = state;
		m_lastAttack = attack;
	}
	else if (game.GetState() == GameState::Playing)
	{
		// 遊んでいる間だけ数える。ゲームオーバー・クリアの遅回しの間は、ゲームの時間は進むが Boss は止まっていて
		// 進み具合が変わらないので、ここで数えると「経過秒 ÷ 進み具合」がふくらんで、止まったボスの姿勢が動き出した
		m_stateSec += gameDeltaSec;
	}


	// 体の向きを、Boss の向きへなめらかに近づける。角度は1周でつながっているので、近いほうの回り方を選ぶ
	const float targetYaw = YawFromDirection(boss.GetFacing());
	if (!m_isYawSnapped)
	{
		m_yawRad = targetYaw;
		m_isYawSnapped = true;
	}
	float difference = targetYaw - m_yawRad;
	while (difference > XM_PI) { difference -= XM_2PI; }
	while (difference < -XM_PI) { difference += XM_2PI; }
	if (boss.GetState() == BossState::Casting)
	{
		// 予備動作の間は、ばねで振り向く：0.3 秒ほどで向き終え、少し行き過ぎてから戻る。
		// （向きへ近づく速さだけで動かすと、0.2 秒で背中 → 正面へ跳んで見えた。Boss の向きは構えの始めに 1 回だけ変わるので、
		//  構え（1 秒以上）の間に向き終わり、判定の瞬間にはルール上の向きに合っている）
		// 大きく飛んだフレームでも暴れないよう、細かい刻みに分けて進める
		const int stepCount = std::max(1, static_cast<int>(std::ceil(deltaSec / YAW_SPRING_STEP_SEC)));
		const float stepSec = deltaSec / static_cast<float>(stepCount);
		for (int step = 0; step < stepCount; step++)
		{
			float error = targetYaw - m_yawRad;
			while (error > XM_PI) { error -= XM_2PI; }
			while (error < -XM_PI) { error += XM_2PI; }
			const float acceleration = YAW_SPRING_FREQUENCY * YAW_SPRING_FREQUENCY * error
				- 2.0f * YAW_SPRING_DAMPING * YAW_SPRING_FREQUENCY * m_yawVelocity;
			m_yawVelocity += acceleration * stepSec;
			m_yawRad += m_yawVelocity * stepSec;
		}
	}
	else
	{
		// 振り抜いた後のすきの間は向きを変えない（振り抜きが「振り向き」に見えないように）。それ以外は、なめらかに追いかける
		const float followSpeed = (boss.GetState() == BossState::Recovering) ? 0.0f : YAW_FOLLOW_SPEED;
		m_yawRad += difference * (1.0f - std::exp(-followSpeed * deltaSec));
		m_yawVelocity = 0.0f;
	}

	for (ZoneFlash& flash : m_zoneFlashes)
	{
		flash.ageSec += deltaSec;
	}
	m_zoneFlashes.erase(std::remove_if(m_zoneFlashes.begin(), m_zoneFlashes.end(),
		[](const ZoneFlash& flash) { return flash.ageSec >= ZONE_FLASH_SEC; }), m_zoneFlashes.end());

	// 判定が済んだ予告は、形ぜんたいを一瞬強く光らせて、火の粉を上げる。
	// ゲームが止まっている間（ゲームオーバー・ヒットストップ）は Boss が進まず、同じ結果が残ったままなので、拾わない
	if (game.GetState() == GameState::Playing && hasGameAdvanced)
	{
		for (const BossZone& zone : boss.GetResolvedZones())
		{
			m_zoneFlashes.push_back({ zone, 0.0f });
			const bool isGimmickCleared = (zone.rule != ZoneRule::Danger && zone.wasAvoided);
			EmitZoneSparks(zone, isGimmickCleared ? CLEARED_COLOR : Scale(ZoneColor(zone), 1.2f), STRIKE_SPARK_COUNT, particles, random);
		}
	}

	if (game.GetState() == GameState::Playing && deltaSec > 0.0f)
	{
		// 予告が出ている間は、形の中から火の粉を上げ続ける。判定が近づくほど増やして、「もうすぐ来る」と目で分かるようにする
		m_emberCarrySec = std::min(m_emberCarrySec + deltaSec, EMBER_STEP_SEC * static_cast<float>(MAX_EMBER_STEPS));
		while (m_emberCarrySec >= EMBER_STEP_SEC)
		{
			m_emberCarrySec -= EMBER_STEP_SEC;
			for (const BossZone& zone : boss.GetZones())
			{
				if (zone.elapsedSec < 0.0f)
				{
					continue;
				}
				const float progress = std::clamp(zone.elapsedSec / zone.durationSec, 0.0f, 1.0f);
				EmitZoneSparks(zone, Scale(ZoneColor(zone), 0.7f), 1 + static_cast<int>(progress * 2.99f), particles, random);
			}
		}
	}
}

float BossView::GetIntroFallHeight(const Boss& boss)
{
	if (boss.GetState() != BossState::Intro || boss.GetStateProgress() >= Boss::INTRO_LANDING_RATIO)
	{
		return 0.0f;
	}

	// だんだん速くなる（残りの高さ = 全体 ×（1 − 進み具合の2乗））
	const float fall = boss.GetStateProgress() / Boss::INTRO_LANDING_RATIO;
	return INTRO_FALL_HEIGHT * (1.0f - fall * fall);
}

BossView::Pose BossView::MakeRestPose(float timeSec)
{
	// 何もしていないときも、息づかいと尻尾のゆれで生きているように見せる
	Pose pose;
	pose.squash = 1.0f + std::sin(timeSec * 2.2f) * 0.02f;
	pose.tailSwing = std::sin(timeSec * 1.7f) * 0.35f;
	pose.armPitch[0] = REST_ARM_PITCH + std::sin(timeSec * 2.2f) * 0.05f;
	pose.armPitch[1] = REST_ARM_PITCH + std::sin(timeSec * 2.2f + 1.0f) * 0.05f;
	pose.armSpread[0] = REST_ARM_SPREAD;
	pose.armSpread[1] = -REST_ARM_SPREAD;
	return pose;
}

bool BossView::GetStrikeTiming(const Boss& boss, float& strikeSec, float& recoverSec, float& castSec) const
{
	const BossAttack attack = boss.GetAttack();
	const float progress = boss.GetStateProgress();
	if (boss.GetState() == BossState::Casting)
	{
		// 予備動作の本当の秒数（段階・難しさの倍率が入ったもの）。Boss::GetCastSec は倍率なしの値なので、入った直後の仮の値にだけ使う
		castSec = EstimateDurationSec(m_stateSec, progress, Boss::GetCastSec(attack));
		recoverSec = BOSS_RECOVER_SEC;
		// 判定の直前から、振り抜きを始める（振り抜きの山が、判定の瞬間に来るように）
		const float remainingSec = (1.0f - progress) * castSec;
		strikeSec = -remainingSec;
		const float leadSec = StrikeLeadSec(attack);
		return leadSec > 0.0f && remainingSec < leadSec;
	}
	if (boss.GetState() == BossState::Recovering)
	{
		recoverSec = EstimateDurationSec(m_stateSec, progress, BOSS_RECOVER_SEC);
		castSec = (m_lastCastSec > 0.0f) ? m_lastCastSec : Boss::GetCastSec(attack);
		strikeSec = m_stateSec;
		return true;
	}
	return false;
}

BossView::Pose BossView::MakePose(const Boss& boss, const Enemy& body) const
{
	Pose pose = MakeRestPose(m_timeSec);
	const float progress = boss.GetStateProgress();

	// 動きの段取りの秒は、ゲームの時間（progress）だけから出す。本当の時間で数えると、ヒットストップの間だけずれて、
	// 落ちている途中のボスが上へ戻ったり、振り抜きが伸び縮みしたりする

	switch (boss.GetState())
	{
	case BossState::Intro:
		if (progress < Boss::INTRO_LANDING_RATIO)
		{
			// 落ちてくる
			pose.height = GetIntroFallHeight(boss);
			pose.armPitch[0] = -2.8f;
			pose.armPitch[1] = -2.8f;
			pose.armSpread[0] = 0.6f;
			pose.armSpread[1] = -0.6f;
		}
		else
		{
			// 着地で深く沈み込んでから、のけぞってほえる
			const float after = (progress - Boss::INTRO_LANDING_RATIO) / (1.0f - Boss::INTRO_LANDING_RATIO);
			const float roar = Ease((after - 0.15f) / 0.2f) * (1.0f - Ease((after - 0.85f) / 0.15f));
			pose.squash = 1.0f - 0.35f * std::max(1.0f - after * 5.0f, 0.0f);
			pose.lean = -0.30f * roar;
			pose.headPitch = -0.60f * roar;
			// 腕は、真横へまっすぐ伸ばさず、前・上へ構えて開く（真横へ 1.1 ラジアン開くと、1 本の長い腕がゴムのように伸びて見えた）
			pose.armPitch[0] = Lerp(REST_ARM_PITCH, INTRO_ROAR_ARM_PITCH, roar);
			pose.armPitch[1] = pose.armPitch[0];
			pose.armSpread[0] = Lerp(REST_ARM_SPREAD, INTRO_ROAR_ARM_SPREAD, roar);
			pose.armSpread[1] = -pose.armSpread[0];
			pose.inflate = 1.0f + 0.08f * roar;
			pose.shake = 0.05f * roar;
			pose.eyeGlow = 1.0f + 2.0f * roar;
		}
		break;

	case BossState::Casting:
	case BossState::Recovering:
	{
		// 構えの間、判定の直前からと、すきの間は、振り抜きの姿勢。それ以外の構えの間は、構えの姿勢
		float strikeSec = 0.0f;
		float recoverSec = 0.0f;
		float castSec = 0.0f;
		if (GetStrikeTiming(boss, strikeSec, recoverSec, castSec))
		{
			pose = MakeStrikePose(pose, boss.GetAttack(), boss.GetPhase(), strikeSec, recoverSec, castSec, m_timeSec);
		}
		else
		{
			ApplyCastPose(pose, boss.GetAttack(), boss.GetPhase(), progress, m_timeSec, castSec);
		}
		break;
	}

	case BossState::Stunned:
	{
		ApplyBrokenPose(pose, progress * BOSS_STUN_SEC, m_timeSec);
		// 白く光るのは「当たった瞬間の芯」だけ。ブレイクのヒットストップ（ゲームの時間が止まる）の間も消えていくよう、本当の時間で数える。
		// （ゲームの時間で数えると、止まっている 0.16 秒 + 0.12 秒の間、真っ白な影絵が 2 コマ以上続いた）
		const float flashLeft = std::max(1.0f - (m_timeSec - m_stunStartTimeSec) / BREAK_FLASH_SEC, 0.0f);
		pose.flash = flashLeft * flashLeft;
		break;
	}

	default:
		break;
	}

	// 倒されたら、横へどさっと倒れて、最後に小さくなって消える
	const float death = body.GetDeathProgress();
	if (death > 0.0f)
	{
		pose = Pose();
		pose.roll = Ease(death / 0.3f) * 1.45f;
		pose.headPitch = 0.5f;
		pose.armPitch[0] = 0.3f;
		pose.armPitch[1] = 0.3f;
		pose.eyeGlow = 0.0f;
		pose.inflate = 1.0f - Ease((death - 0.7f) / 0.3f) * 0.97f;
	}
	return pose;
}

// 予備動作（構え）。どの攻撃も「ゆっくり構える → 構えの頂点で止まる（体がふるえ、目が光る）→ 最後に一瞬さらに深く引く」の段取りにする。
// 構えの形だけで、どの攻撃か見分けられるようにしてある。castSec は予備動作の全体の秒数（のしかかりの空中の段取りに使う）
void BossView::ApplyCastPose(Pose& pose, BossAttack attack, int phase, float progress, float timeSec, float castSec)
{
	const float windup = WindupAmount(progress);
	const float hold = HoldAmount(progress);

	switch (attack)
	{
	case BossAttack::Punch:
		// 右うでを頭の後ろまで振りかぶる。段階 2 からは、少し遅れて左うでも
		// （まっすぐ上げると手が顔にかぶるので、外へ開きながら上げる）
		pose.armPitch[0] = Lerp(REST_ARM_PITCH, PUNCH_WINDUP_PITCH, windup);
		pose.armSpread[0] = Lerp(REST_ARM_SPREAD, PUNCH_ARM_SPREAD, windup);
		pose.twist = PUNCH_WINDUP_TWIST * windup;
		pose.lean = PUNCH_WINDUP_LEAN * windup;
		pose.lunge = PUNCH_WINDUP_LUNGE * windup;
		if (phase >= 1)
		{
			const float secondWindup = WindupAmount(progress * 1.3f - 0.3f);
			pose.armPitch[1] = Lerp(REST_ARM_PITCH, PUNCH_WINDUP_PITCH, secondWindup);
			pose.armSpread[1] = -Lerp(REST_ARM_SPREAD, PUNCH_ARM_SPREAD, secondWindup);
		}
		break;

	case BossAttack::Bite:
		// 頭を体の後ろまで大きく引いて、のけぞる（上からでも、頭が背中側へ下がるのが見える量）
		pose.headPitch = BITE_WINDUP_HEAD * windup;
		pose.lean = BITE_WINDUP_LEAN * windup;
		pose.lunge = BITE_WINDUP_LUNGE * windup;
		// 腕は体の外へ開いて、上から見ても「飛びかかる前」に見えるように
		pose.armPitch[0] = 0.3f * windup;
		pose.armPitch[1] = 0.3f * windup;
		pose.armSpread[0] = REST_ARM_SPREAD + BITE_WINDUP_ARM_SPREAD * windup;
		pose.armSpread[1] = -REST_ARM_SPREAD - BITE_WINDUP_ARM_SPREAD * windup;
		// 頂点で止まっている間は、頭を左右へゆっくり振って狙う（打つ直前の深く引く間は、振れ幅を半分まで絞る）
		pose.headYaw = std::sin(timeSec * BITE_AIM_SPEED) * BITE_AIM_SWAY * HoldAmount(progress)
			* (1.0f - BITE_AIM_NARROW * std::clamp((progress - HOLD_END_RATIO) / (1.0f - HOLD_END_RATIO), 0.0f, 1.0f));
		break;

	case BossAttack::TailSweep:
		// 尻尾を片側へ巻き込み、体をひねって後ろを見る。体は前へ出して（攻撃と反対へ引いて）、尻尾を振る余地を作る
		pose.tailSwing = 1.7f * windup;
		pose.tailCurl = 0.9f * windup;
		pose.twist = 0.45f * windup;
		pose.headYaw = 0.5f * windup;
		pose.lunge = TAIL_WINDUP_LUNGE * windup;
		break;

	case BossAttack::CleaveRight:
		// 右うでを真横から上へ高く上げる
		pose.armSpread[0] = Lerp(REST_ARM_SPREAD, CLEAVE_WINDUP_SPREAD, windup);
		pose.armPitch[0] = Lerp(REST_ARM_PITCH, CLEAVE_WINDUP_PITCH, windup);
		pose.twist = CLEAVE_WINDUP_TWIST * windup;
		pose.lunge = CLEAVE_WINDUP_LUNGE * windup;
		break;

	case BossAttack::CleaveLeft:
		pose.armSpread[1] = -Lerp(REST_ARM_SPREAD, CLEAVE_WINDUP_SPREAD, windup);
		pose.armPitch[1] = Lerp(REST_ARM_PITCH, CLEAVE_WINDUP_PITCH, windup);
		pose.twist = -CLEAVE_WINDUP_TWIST * windup;
		pose.lunge = CLEAVE_WINDUP_LUNGE * windup;
		break;

	case BossAttack::BodySlam:
	{
		// まず深くしゃがみ、跳び上がって、頂点で止まり、最後に速く落ちる。着地は予備動作の終わり（予告が埋まりきった瞬間）
		constexpr float CROUCH_RATIO = Boss::SLAM_CROUCH_RATIO;
		if (progress < CROUCH_RATIO)
		{
			pose.squash = 1.0f - 0.3f * Ease(progress / CROUCH_RATIO);
			pose.armPitch[0] = Lerp(REST_ARM_PITCH, -0.2f, Ease(progress / CROUCH_RATIO));
			pose.armPitch[1] = pose.armPitch[0];
		}
		else
		{
			const float airSec = (1.0f - CROUCH_RATIO) * castSec;
			const float remainingSec = (1.0f - progress) * castSec;
			const float riseSec = std::max(airSec - SLAM_HANG_SEC - SLAM_FALL_SEC, 0.1f);
			// 「上がる（縦に伸びる）→ 頂点で丸まって腕を広げる → 落ちる（縦に伸びる）」を、体の伸び縮みと腕で見せる。
			// 体は空中の間じゅう、少しずつ前へ回る（たたきつける向きへ）。（高さだけを変えると、上からのカメラでは空中の 0.5 秒がほぼ同じ絵だった）
			const float airProgress = std::clamp((airSec - remainingSec) / std::max(airSec, MIN_CAST_BEYOND_LEAD_SEC), 0.0f, 1.0f);
			pose.lean = 0.1f + SLAM_AIR_SPIN * Ease(airProgress);
			pose.armPitch[0] = SLAM_AIR_ARM_PITCH;
			float hangWeight = 0.0f;
			if (remainingSec < SLAM_FALL_SEC)
			{
				// 速く落ちる（落ちるほど速く）。腕は頭の上から、たたきつける向きへ。体は丸まりから、縦に伸びる
				const float fall = remainingSec / SLAM_FALL_SEC;
				const float stretch = Ease((1.0f - fall) * 2.0f);
				pose.height = SLAM_JUMP_HEIGHT * fall * fall;
				pose.armPitch[0] = Lerp(SLAM_LAND_ARM_PITCH, SLAM_AIR_ARM_PITCH, fall);
				pose.squash = Lerp(SLAM_HANG_SQUASH, SLAM_FALL_STRETCH, stretch);
				pose.widen = Lerp(SLAM_HANG_WIDEN, SLAM_FALL_NARROW, stretch);
				hangWeight = 1.0f - stretch;
			}
			else if (remainingSec < SLAM_FALL_SEC + SLAM_HANG_SEC)
			{
				// 頂点で止まる。腕をさらに振り上げて左右へ広げ、体を丸める
				pose.height = SLAM_JUMP_HEIGHT;
				pose.armPitch[0] = SLAM_AIR_ARM_PITCH - 0.3f;
				pose.squash = SLAM_HANG_SQUASH;
				pose.widen = SLAM_HANG_WIDEN;
				hangWeight = 1.0f;
			}
			else
			{
				// 上がる。縦に伸びて細く、頂点が近づくと丸まり始める
				const float rise = (airSec - remainingSec) / riseSec;
				const float tuck = Ease((rise - 0.6f) / 0.4f);
				pose.height = SLAM_JUMP_HEIGHT * EaseOutQuad(rise);
				pose.squash = Lerp(SLAM_RISE_STRETCH, SLAM_HANG_SQUASH, tuck);
				pose.widen = Lerp(SLAM_RISE_NARROW, SLAM_HANG_WIDEN, tuck);
				hangWeight = tuck;
			}
			// 空中でも同じ姿勢で固まらないよう、腕をばたつかせ、尻尾を振る（左右で少しずらす）
			pose.armPitch[1] = pose.armPitch[0] + std::sin(timeSec * SLAM_FLAIL_SPEED + SLAM_FLAIL_LEFT_PHASE) * SLAM_FLAIL_ANGLE;
			pose.armPitch[0] += std::sin(timeSec * SLAM_FLAIL_SPEED) * SLAM_FLAIL_ANGLE;
			const float airSpread = Lerp(SLAM_AIR_ARM_SPREAD, SLAM_HANG_ARM_SPREAD, hangWeight);
			pose.armSpread[0] = airSpread + std::sin(timeSec * SLAM_FLAIL_SPEED * SLAM_SPREAD_SPEED_RATIO) * SLAM_AIR_SPREAD_FLAIL;
			pose.armSpread[1] = -airSpread - std::sin(timeSec * SLAM_FLAIL_SPEED * SLAM_SPREAD_SPEED_RATIO + SLAM_SPREAD_LEFT_PHASE) * SLAM_AIR_SPREAD_FLAIL;
			pose.tailSwing = std::sin(timeSec * SLAM_FLAIL_SPEED * SLAM_TAIL_SPEED_RATIO) * SLAM_AIR_TAIL_SWING;
			pose.tailCurl = SLAM_AIR_TAIL_CURL;
		}
		break;
	}

	case BossAttack::RoarRing:
		// 胸をふくらませて、のけぞる
		pose.lean = -0.38f * windup;
		pose.headPitch = -0.55f * windup;
		pose.inflate = 1.0f + 0.14f * windup;
		pose.armSpread[0] = 0.7f * windup;
		pose.armSpread[1] = -0.7f * windup;
		pose.shake = 0.02f * windup;
		break;

	case BossAttack::Charge:
		// 頭を下げて前のめりになり、足ぶみして体をゆらす
		pose.lean = 0.5f * windup;
		pose.headPitch = 0.25f * windup;
		pose.armPitch[0] = 0.7f * windup;
		pose.armPitch[1] = 0.7f * windup;
		pose.shake = 0.05f * windup;
		pose.lunge = CHARGE_WINDUP_LUNGE * windup;
		break;

	case BossAttack::CheeseRain:
	{
		// 両うでを高く上げてから、最後に前へ投げる
		constexpr float THROW_START_RATIO = 0.8f;
		const float raised = Lerp(REST_ARM_PITCH, -3.0f, Ease(progress / THROW_START_RATIO));
		const float thrown = EaseOutQuad((progress - THROW_START_RATIO) / (1.0f - THROW_START_RATIO));
		pose.armPitch[0] = Lerp(raised, -1.2f, thrown);
		pose.armPitch[1] = pose.armPitch[0];
		pose.headPitch = -0.3f * windup;
		break;
	}

	case BossAttack::Stack:
	case BossAttack::Spread:
	case BossAttack::Towers:
		// 両うでを前へ突き出して、目を強く光らせる（術をかけている）
		pose.armPitch[0] = Lerp(REST_ARM_PITCH, -1.5f, windup);
		pose.armPitch[1] = pose.armPitch[0];
		pose.armSpread[0] = 0.35f * windup;
		pose.armSpread[1] = -0.35f * windup;
		pose.headPitch = 0.2f * windup;
		pose.eyeGlow = 1.0f + 2.5f * windup;
		pose.shake = 0.015f;
		break;

	case BossAttack::BigRoar:
		// 息を吸い込んで、どんどんふくらむ。ふるえも光も、時間がたつほど強くなる
		pose.inflate = 1.0f + 0.22f * progress;
		pose.lean = -0.30f * windup;
		pose.headPitch = -0.50f * windup;
		pose.armSpread[0] = 1.2f * windup;
		pose.armSpread[1] = -1.2f * windup;
		pose.shake = 0.03f + 0.07f * progress;
		pose.eyeGlow = 1.0f + 3.0f * progress;
		pose.aura = progress;
		// 尻尾を体の横へ巻き込んで、力をためる（後ろへまっすぐ伸ばしたままだと、カメラに背を向けたとき、画面の下まで一直線に伸びて、
		// 合体の枠を横切った）。ブレイクの尻もちは、この形から続ける
		pose.tailSwing = BREAK_TAIL_SWING * Ease(progress / BIG_ROAR_TAIL_RATIO);
		pose.tailCurl = BREAK_TAIL_CURL * Ease(progress / BIG_ROAR_TAIL_RATIO);
		break;

	default:
		break;
	}

	// 構えの頂点で止まっている間の合図（上から見ても分かるように）：目が強く光り、体が少しふくらみ（毛が逆立つ）、小さくふるえる
	if (attack != BossAttack::BodySlam)
	{
		pose.eyeGlow = std::max(pose.eyeGlow, 1.0f + HOLD_EYE_GLOW * hold);
		pose.inflate *= 1.0f + HOLD_INFLATE * hold;
		pose.shake = std::max(pose.shake, HOLD_SHAKE * hold);

		// 構えの時間ぜんたいで、肩を張り・頭を下げる。斜め上のカメラから、輪郭が少しずつ変わって見える
		const float gather = Ease(progress);
		pose.armSpread[0] += CAST_SHOULDER_SPREAD * gather;
		pose.armSpread[1] -= CAST_SHOULDER_SPREAD * gather;
		pose.headPitch += CAST_HEAD_DROP * gather;

		// 前半は縦に伸び上がり（反る）、後半のためで、伸びを抜きながら沈めて横へふくらませ、ふるえを強める。
		// （構えの間じゅう縮め続けるだけだと、上から見て「同じ形のまま」に見えた）
		const float rise = Ease(progress / WINDUP_END_RATIO);
		const float charge = std::clamp((progress - WINDUP_END_RATIO) / (1.0f - WINDUP_END_RATIO), 0.0f, 1.0f);
		pose.squash *= 1.0f + CAST_RISE_STRETCH * rise * (1.0f - Ease(charge));
		pose.squash *= 1.0f - (CAST_CROUCH * gather + HOLD_CHARGE_CROUCH * charge) * Ease(charge);
		pose.widen *= 1.0f + HOLD_CHARGE_WIDEN * charge;
		pose.shake = std::max(pose.shake, HOLD_SHAKE + HOLD_CHARGE_SHAKE * charge);

		// 振り始める直前の SNAP_SEC 秒で、一瞬ぐっと縮んで、さらに後ろへ引く（「来る」の合図）。
		// 先に振り始める攻撃では、振り始め（判定の StrikeLeadSec 前）に合わせる
		const float untilSwingSec = (1.0f - progress) * castSec - StrikeLeadSec(attack);
		const float snap = Ease(1.0f - untilSwingSec / SNAP_SEC);
		pose.squash *= 1.0f - SNAP_SQUASH * snap;
		pose.widen *= 1.0f + SNAP_WIDEN * snap;
		pose.lunge += SNAP_PULL * snap;

		// 打つ直前は、細かくふるえる
		if ((1.0f - progress) * castSec < TREMOR_SEC)
		{
			pose.shake = std::max(pose.shake, TREMOR_SHAKE);
		}
	}

	// 足ぶみ・術のふるえは、時間で向きを変える（timeSec を使うのはここだけ）
	pose.shake *= 0.7f + 0.3f * std::sin(timeSec * 9.0f);
}

// 振り抜き（すき）の姿勢。振り抜きの式だけで作ると、式が上書きしない値（構えで足した肩の張り・頭の下げ・目の光・ため咆哮の光・
// 反対の腕など）が、振り始めの 1 フレームで元に戻って飛んで見える。そこで「振り始めた瞬間の構えの姿勢」と
// 「振り抜きの式の、振り始めた瞬間の姿勢」の差を求め、それを CAST_RELEASE_SEC かけて 0 にしながら振り抜きに足す。
// こうすると、振り始めの姿勢は構えの姿勢とぴったり同じになり、全部の値がつながる
BossView::Pose BossView::MakeStrikePose(const Pose& rest, BossAttack attack, int phase, float strikeSec, float recoverSec, float castSec, float timeSec)
{
	const float leadSec = StrikeLeadSec(attack);

	// 振り始めた瞬間の、構えの姿勢（先に振り始めない攻撃では、構えの最後）
	Pose castEnd = rest;
	const float castEndProgress = std::clamp(1.0f - leadSec / std::max(castSec, leadSec + MIN_CAST_BEYOND_LEAD_SEC), 0.0f, 1.0f);
	ApplyCastPose(castEnd, attack, phase, castEndProgress, timeSec, castSec);

	// 振り抜きの式の、振り始めた瞬間の姿勢と、今の姿勢
	Pose strikeStart = rest;
	ApplyStrikePose(strikeStart, attack, phase, -leadSec, recoverSec);
	Pose strike = rest;
	ApplyStrikePose(strike, attack, phase, strikeSec, recoverSec);

	const float keep = 1.0f - Ease((strikeSec + leadSec) / CAST_RELEASE_SEC);
	Pose pose = AddPoseDifference(strike, castEnd, strikeStart, keep);

	// 構えの最後のふるえは、振り始めたら SHAKE_RELEASE_SEC（60fps の 2〜3 コマ）で消す。
	// （ほかの値と同じ CAST_RELEASE_SEC で抜くと、振り抜きの間もふるえが残って、振りがぶれて見えた）
	const float shakeKeep = std::max(1.0f - (strikeSec + leadSec) / SHAKE_RELEASE_SEC, 0.0f);
	pose.shake = strike.shake + std::max(castEnd.shake - strikeStart.shake, 0.0f) * shakeKeep;

	// のしかかりの着地は、1 フレームでどすんとつぶれるのが手ごたえなので、つぶれ・広がり・高さは振り抜きの式のままにする
	if (attack == BossAttack::BodySlam)
	{
		pose.squash = strike.squash;
		pose.widen = strike.widen;
		pose.height = strike.height;
	}
	return pose;
}

BossView::Pose BossView::AddPoseDifference(const Pose& pose, const Pose& from, const Pose& to, float amount)
{
	// 1 つの値に、(from - to) × amount を足す
	const auto add = [amount](float value, float fromValue, float toValue) { return value + (fromValue - toValue) * amount; };

	Pose result = pose;
	result.height = add(pose.height, from.height, to.height);
	result.squash = add(pose.squash, from.squash, to.squash);
	result.inflate = add(pose.inflate, from.inflate, to.inflate);
	result.lean = add(pose.lean, from.lean, to.lean);
	result.roll = add(pose.roll, from.roll, to.roll);
	result.twist = add(pose.twist, from.twist, to.twist);
	result.headPitch = add(pose.headPitch, from.headPitch, to.headPitch);
	result.headYaw = add(pose.headYaw, from.headYaw, to.headYaw);
	result.tailSwing = add(pose.tailSwing, from.tailSwing, to.tailSwing);
	result.tailCurl = add(pose.tailCurl, from.tailCurl, to.tailCurl);
	result.shake = add(pose.shake, from.shake, to.shake);
	result.eyeGlow = add(pose.eyeGlow, from.eyeGlow, to.eyeGlow);
	result.aura = add(pose.aura, from.aura, to.aura);
	result.lunge = add(pose.lunge, from.lunge, to.lunge);
	result.flash = add(pose.flash, from.flash, to.flash);
	result.crownTilt = add(pose.crownTilt, from.crownTilt, to.crownTilt);
	result.widen = add(pose.widen, from.widen, to.widen);
	result.bodyStretch = add(pose.bodyStretch, from.bodyStretch, to.bodyStretch);
	result.headRoll = add(pose.headRoll, from.headRoll, to.headRoll);
	for (int side = 0; side < 2; side++)
	{
		result.armPitch[side] = add(pose.armPitch[side], from.armPitch[side], to.armPitch[side]);
		result.armSpread[side] = add(pose.armSpread[side], from.armSpread[side], to.armSpread[side]);
		result.armStretch[side] = add(pose.armStretch[side], from.armStretch[side], to.armStretch[side]);
	}
	return result;
}

// 攻撃を出した直後。構えた形から STRIKE_SEC で一気に振り抜き、行き過ぎてから少し戻り、ゆっくり元の姿勢へ戻る。
// elapsedSec は判定の瞬間からの秒数（先に振り始める攻撃では、マイナスから始まる）、durationSec はすきの全体の秒数
void BossView::ApplyStrikePose(Pose& pose, BossAttack attack, int phase, float elapsedSec, float durationSec)
{
	const float t = elapsedSec;
	const float d = durationSec;
	// 関節ごとの振り始め（判定の何秒前か）。体の前のめり・ひねり → 突き出し → 腕の開き → 腕の角度、の順に動き出す（重なり合う動き）。
	// 先に振り始めない攻撃（のしかかり・とっしん）は、全部 0
	const bool leads = LeadsStrike(attack);
	const float lead = leads ? STRIKE_LEAD_SEC : 0.0f;
	const float spreadLead = leads ? lead + 0.5f * JOINT_STAGGER_SEC : 0.0f;
	const float lungeLead = leads ? lead + JOINT_STAGGER_SEC : 0.0f;
	const float bodyLead = leads ? lead + 2.0f * JOINT_STAGGER_SEC : 0.0f;
	switch (attack)
	{
	case BossAttack::Punch:
		pose.armStretch[0] = 1.0f + SMEAR_STRETCH * SmearAmount(t, lead);
		pose.bodyStretch = 1.0f + SMEAR_STRETCH * 0.5f * SmearAmount(t, lungeLead);
		pose.armPitch[0] = Swing(Deep(REST_ARM_PITCH, PUNCH_WINDUP_PITCH), PUNCH_STRIKE_PITCH, REST_ARM_PITCH, t, d, lead);
		pose.armSpread[0] = Swing(Deep(REST_ARM_SPREAD, PUNCH_ARM_SPREAD), 0.05f, REST_ARM_SPREAD, t, d, spreadLead);
		pose.twist = Swing(Deep(0.0f, PUNCH_WINDUP_TWIST), 0.06f, 0.0f, t, d, bodyLead);
		pose.lean = Swing(Deep(0.0f, PUNCH_WINDUP_LEAN), PUNCH_STRIKE_LEAN, 0.0f, t, d, bodyLead);
		pose.lunge = Swing(Deep(0.0f, PUNCH_WINDUP_LUNGE), PUNCH_LUNGE, 0.0f, t, d, lungeLead);
		if (phase >= 1)
		{
			// 段階 2 から：振りかぶったままの左うでを、2 発目の判定（SECOND_PUNCH_DELAY_SEC 後）に合わせて振り抜く
			const float secondSec = t - SECOND_PUNCH_DELAY_SEC;
			const float secondDurationSec = std::max(d - SECOND_PUNCH_DELAY_SEC, 0.1f);
			pose.armStretch[1] = 1.0f + SMEAR_STRETCH * SmearAmount(secondSec, lead);
			pose.armPitch[1] = Swing(Deep(REST_ARM_PITCH, PUNCH_WINDUP_PITCH), PUNCH_STRIKE_PITCH, REST_ARM_PITCH, secondSec, secondDurationSec, lead);
			pose.armSpread[1] = -Swing(Deep(REST_ARM_SPREAD, PUNCH_ARM_SPREAD), 0.05f, REST_ARM_SPREAD, secondSec, secondDurationSec, lead);
		}
		break;

	case BossAttack::Bite:
	{
		// 扇形の先のほうへ、頭と体を一気に突き出して（BITE_LUNGE_SEC）、ゆっくり戻る（BITE_RETURN_SEC）。見た目だけで、当たり判定は動かさない
		// 判定の lead 秒前から、2～3 コマかけて突き出す（急に後ろ向きに見えないように）
		// 体が先に起き上がって前へ出て、頭（かみつく口）が最後に追いつく
		const float bodyOut = EaseOutQuad((t + bodyLead) / BITE_LUNGE_SEC);
		const float lungeOut = EaseOutQuad((t + lungeLead) / BITE_LUNGE_SEC);
		const float headOut = EaseOutQuad((t + lead) / BITE_LUNGE_SEC);
		pose.bodyStretch = 1.0f + SMEAR_STRETCH * SmearAmount(t, lungeLead);
		const float back = Ease((t - BITE_LUNGE_SEC - BITE_HOLD_SEC) / BITE_RETURN_SEC);
		pose.lunge = Lerp(Lerp(Deep(0.0f, BITE_WINDUP_LUNGE), BITE_LUNGE, lungeOut), 0.0f, back);
		pose.headPitch = Lerp(Lerp(Deep(0.0f, BITE_WINDUP_HEAD), BITE_STRIKE_HEAD, headOut), 0.0f, back);
		pose.lean = Lerp(Lerp(Deep(0.0f, BITE_WINDUP_LEAN), BITE_STRIKE_LEAN, bodyOut), 0.0f, back);
		break;
	}

	case BossAttack::TailSweep:
		// 体のひねりが先、尻尾はムチのように後から
		pose.tailSwing = Swing(Deep(0.0f, 1.7f), -1.7f, 0.0f, t, d, lead);
		pose.tailCurl = Swing(Deep(0.0f, 0.9f), 0.2f, 0.0f, t, d, lungeLead);
		pose.twist = Swing(Deep(0.0f, 0.45f), -0.6f, 0.0f, t, d, bodyLead);
		pose.lunge = Swing(Deep(0.0f, TAIL_WINDUP_LUNGE), TAIL_STRIKE_LUNGE, 0.0f, t, d, bodyLead);
		break;

	case BossAttack::CleaveRight:
		// 体のひねりが先、腕の上下、最後に腕の横の振り
		pose.armStretch[0] = 1.0f + SMEAR_STRETCH * SmearAmount(t, lead);
		pose.armSpread[0] = Swing(Deep(REST_ARM_SPREAD, CLEAVE_WINDUP_SPREAD), 1.5f, REST_ARM_SPREAD, t, d, lead);
		pose.armPitch[0] = Swing(Deep(REST_ARM_PITCH, CLEAVE_WINDUP_PITCH), -1.5f, REST_ARM_PITCH, t, d, spreadLead);
		pose.twist = Swing(Deep(0.0f, CLEAVE_WINDUP_TWIST), -0.9f, 0.0f, t, d, bodyLead);
		pose.lunge = Swing(Deep(0.0f, CLEAVE_WINDUP_LUNGE), CLEAVE_STRIKE_LUNGE, 0.0f, t, d, lungeLead);
		break;

	case BossAttack::CleaveLeft:
		pose.armStretch[1] = 1.0f + SMEAR_STRETCH * SmearAmount(t, lead);
		pose.armSpread[1] = Swing(-Deep(REST_ARM_SPREAD, CLEAVE_WINDUP_SPREAD), -1.5f, -REST_ARM_SPREAD, t, d, lead);
		pose.armPitch[1] = Swing(Deep(REST_ARM_PITCH, CLEAVE_WINDUP_PITCH), -1.5f, REST_ARM_PITCH, t, d, spreadLead);
		pose.twist = Swing(-Deep(0.0f, CLEAVE_WINDUP_TWIST), 0.9f, 0.0f, t, d, bodyLead);
		pose.lunge = Swing(Deep(0.0f, CLEAVE_WINDUP_LUNGE), CLEAVE_STRIKE_LUNGE, 0.0f, t, d, lungeLead);
		break;

	case BossAttack::BodySlam:
	{
		// 着地：横に広がってつぶれ、そのまま少し止まり、縦に伸びる側へ行き過ぎてから戻る（0.1 秒ごとのコマで見えるように）
		const float rebound = EaseOutQuad((t - SLAM_LAND_HOLD_SEC) / SLAM_REBOUND_SEC);
		const float settle = Ease((t - SLAM_LAND_HOLD_SEC - SLAM_REBOUND_SEC) / SLAM_SETTLE_SEC);
		pose.squash = Lerp(Lerp(SLAM_LAND_SQUASH, SLAM_REBOUND_SQUASH, rebound), 1.0f, settle);
		pose.widen = Lerp(Lerp(SLAM_LAND_WIDEN, SLAM_REBOUND_WIDEN, rebound), 1.0f, settle);
		pose.armSpread[0] = Lerp(SLAM_LAND_ARM_SPREAD, REST_ARM_SPREAD, settle);
		pose.armSpread[1] = -pose.armSpread[0];
		pose.armPitch[0] = Swing(SLAM_LAND_ARM_PITCH, 0.2f, REST_ARM_PITCH, t, d, lead);
		pose.armPitch[1] = pose.armPitch[0];
		pose.lean = Lerp(0.30f, 0.0f, settle);
		break;
	}

	case BossAttack::RoarRing:
		pose.lean = Swing(Deep(0.0f, -0.38f), 0.3f, 0.0f, t, d, lead);
		pose.headPitch = Swing(Deep(0.0f, -0.55f), 0.1f, 0.0f, t, d, lead);
		pose.inflate = Swing(Deep(1.0f, 1.14f), 0.95f, 1.0f, t, d, lead);
		pose.shake = 0.08f * std::max(1.0f - t / d, 0.0f);
		break;

	case BossAttack::Charge:
	{
		// 走り抜ける間は前のめりのまま。止まってから体を起こす
		const float settle = Ease((t - RECOVER_START_SEC) / std::max(d - RECOVER_START_SEC, 0.1f));
		pose.lean = 0.5f * (1.0f - settle);
		pose.headPitch = 0.25f * (1.0f - settle);
		break;
	}

	case BossAttack::CheeseRain:
		pose.armPitch[0] = Swing(-1.2f, -0.3f, REST_ARM_PITCH, t, d, lead);
		pose.armPitch[1] = pose.armPitch[0];
		break;

	case BossAttack::Stack:
	case BossAttack::Spread:
	case BossAttack::Towers:
		pose.armPitch[0] = Swing(Deep(REST_ARM_PITCH, -1.5f), -1.2f, REST_ARM_PITCH, t, d, lead);
		pose.armPitch[1] = pose.armPitch[0];
		pose.eyeGlow = 1.0f + 2.5f * std::max(1.0f - t / d, 0.0f);
		break;

	case BossAttack::BigRoar:
		// 止められなかったとき。ためた息を一気に吐き出す
		pose.inflate = Swing(1.22f, 0.9f, 1.0f, t, d, lead);
		pose.lean = Swing(Deep(0.0f, -0.30f), 0.45f, 0.0f, t, d, lead);
		pose.headPitch = Swing(Deep(0.0f, -0.50f), 0.2f, 0.0f, t, d, lead);
		pose.shake = 0.12f * std::max(1.0f - t / d, 0.0f);
		break;

	default:
		break;
	}
}

// ため咆哮を止められた（ブレイク）。当たった瞬間に白く光り → のけぞって尻もちをつき → ふらふらの姿勢へなめらかに移る。
// 冠を傾けて落ちかけさせ、ひと目で「崩れた」と分かるようにする。elapsedSec はブレイクしてからの秒数
void BossView::ApplyBrokenPose(Pose& pose, float elapsedSec, float timeSec)
{
	const float sit = EaseOutQuad(elapsedSec / BREAK_SIT_SEC);
	const float dizzy = Ease((elapsedSec - BREAK_DIZZY_START_SEC) / BREAK_DIZZY_BLEND_SEC);

	// 尻もち：横に広がってどすんとつぶれ、腕が左右へはね上がる。
	// （大きく後ろへ倒すと、カメラに背を向けたボスでは、上から見て顔が逆さまに見えた。倒れる向きは、つぶれと腕で見せる）
	const float sitSquash = Lerp(1.0f, BREAK_SIT_SQUASH, sit);
	const float sitLean = BREAK_SIT_LEAN * sit;
	const float sitHead = BREAK_SIT_HEAD * sit;
	const float sitArm = Lerp(REST_ARM_PITCH, BREAK_SIT_ARM_PITCH, sit);

	// へたり込んで目を回す：お尻を落として少し後ろへもたれ、腕を左右へだらりと開き、頭をぐるぐる回す。
	// 頭は前へ垂らさない（前へ垂らすと、上から見て冠が顔の下に来て、ひっくり返って見えた）
	const float circle = timeSec * BREAK_DIZZY_SPEED;
	pose.squash = Lerp(sitSquash, BREAK_DIZZY_SQUASH, dizzy);
	pose.widen = Lerp(Lerp(1.0f, BREAK_SIT_WIDEN, sit), BREAK_DIZZY_WIDEN, dizzy);
	pose.lean = Lerp(sitLean, BREAK_DIZZY_LEAN, dizzy);
	// 頭のぐるぐる：上下（pitch）・左右の傾き（roll）・左右の向き（yaw）を、90 度ずつずらした波で回す
	constexpr float QUARTER_TURN = XM_PIDIV2;
	pose.headPitch = Lerp(sitHead, BREAK_DIZZY_HEAD + std::cos(circle) * BREAK_DIZZY_HEAD_CIRCLE, dizzy);
	pose.headRoll = std::sin(circle) * BREAK_DIZZY_HEAD_ROLL * dizzy;
	pose.headYaw = std::sin(circle + QUARTER_TURN) * BREAK_DIZZY_HEAD_YAW * dizzy;
	pose.roll = std::sin(circle * 0.5f) * BREAK_DIZZY_BODY_ROLL * dizzy;	// 体は頭の半分の速さで、小さくゆれる
	pose.armPitch[0] = Lerp(sitArm, BREAK_DIZZY_ARM_PITCH, dizzy);
	pose.armPitch[1] = pose.armPitch[0];
	pose.armSpread[0] = Lerp(REST_ARM_SPREAD + BREAK_SIT_ARM_SPREAD * sit, BREAK_DIZZY_ARM_SPREAD, dizzy);
	pose.armSpread[1] = -pose.armSpread[0];
	// 尻もちで、尻尾を体の横へ巻き込む（まっすぐ後ろへ伸ばすと、画面の下まで一直線に伸びて、合体の枠を横切った）
	// （ため咆哮の構えで巻き込んだ形のまま。ブレイクは、ため咆哮の途中からしか起きない）
	pose.tailSwing = BREAK_TAIL_SWING + std::sin(circle * 0.5f) * BREAK_DIZZY_TAIL_SWING * dizzy;
	pose.tailCurl = BREAK_TAIL_CURL;
	// 目は光が弱まって、ちかちかする（飾りの揺れなので、本当の時間で動かす）
	pose.eyeGlow = Lerp(Lerp(1.0f, BREAK_SIT_EYE_GLOW, sit), BREAK_DIZZY_EYE_GLOW + BREAK_DIZZY_EYE_FLICKER * std::sin(timeSec * BREAK_EYE_FLICKER_SPEED), dizzy);
	pose.flash = std::max(1.0f - elapsedSec / BREAK_FLASH_SEC, 0.0f);
	// 冠は頭の上に残したまま、傾いてずれ、頭の回りに合わせてぐらつく
	pose.crownTilt = BREAK_CROWN_TILT * sit + std::sin(circle) * BREAK_CROWN_WOBBLE * dizzy;
}

void BossView::AddToWorld(const Game& game, RenderWorld& world, const Camera& camera) const
{
	if (!game.GetBoss().IsActive())
	{
		return;
	}
	AddZones(game, world, camera);
	AddRat(game, world, camera);
}

void BossView::AddRat(const Game& game, RenderWorld& world, const Camera& camera) const
{
	const Boss& boss = game.GetBoss();
	const Enemy* body = game.GetBossEnemy();
	if (body == nullptr)
	{
		return;
	}
	const Pose pose = MakePose(boss, *body);

	// ふるえは、周期の違う2つの波で前後左右に細かく動かす
	const Vec2 position = body->GetPosition();
	const float shakeX = std::sin(m_timeSec * 47.0f) * pose.shake;
	const float shakeZ = std::sin(m_timeSec * 61.0f + 1.3f) * pose.shake;

	// 胴体：ふくらみ・しゃがみ → 前のめり → 横倒し → 向き → 置く場所、の順に掛ける
	// 突き出し（lunge）は、体の向きの前へ動かす。見た目だけで、当たり判定の位置は動かさない
	// 横の広がり（widen）は着地・尻もちのつぶれ、前への伸び（bodyStretch）は振り抜きのスミア
	const XMMATRIX bodyMatrix = MakeBodyMatrix(pose, m_yawRad, Vec2(position.x + shakeX, position.y + shakeZ));

	// 毛の色・ピンクの肌・歯の色は、モデルの頂点の色に入っている。材質の色は白のままにする
	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	fur.roughness = 0.72f;
	// ボスだけの毛の描き方（Mesh.hlsl の ShadeBossFur）に切り替える。猫は 1 のままなので変わらない
	fur.textureScale = BOSS_FUR_STYLE;
	const float hurtRemaining = 1.0f - body->GetHurtProgress();
	fur.effectParam = std::max(hurtRemaining * hurtRemaining * hurtRemaining * HURT_FLASH_STRENGTH, pose.flash * BREAK_FLASH_STRENGTH);
	world.AddMesh(&m_body, bodyMatrix, fur);
	// マントも同じ毛の材質で描く（布の所は頂点色の a が 0 なので毛すじは付かず、ふちの白い毛皮にだけ付く）
	world.AddMesh(&m_cape, bodyMatrix, fur);

	// 頭・目・王冠は、首の関節を中心に回す（3つとも同じ座標で作ってあるので、同じ行列で重なる）
	// 頭は HEAD_SCALE 倍にしてから回す。頭のモデルの原点が首の関節（回す中心）なので、大きくしても回す中心は動かない
	const XMMATRIX headMatrix = XMMatrixScaling(HEAD_SCALE, HEAD_SCALE, HEAD_SCALE)
		* XMMatrixRotationZ(pose.headRoll) * XMMatrixRotationX(pose.headPitch + HEAD_REST_PITCH) * XMMatrixRotationY(pose.headYaw)
		* XMMatrixTranslation(0.0f, NECK_Y, NECK_Z) * bodyMatrix;
	world.AddMesh(&m_head, headMatrix, fur);

	Material eye;
	eye.baseColor = EYE_COLOR;
	eye.roughness = 0.08f;
	eye.emissive = Scale(EYE_GLOW, pose.eyeGlow);
	world.AddMesh(&m_eyes, headMatrix, eye, false);

	Material gold;
	gold.baseColor = GOLD_COLOR;
	gold.metallic = 1.0f;
	gold.roughness = 0.30f;
	gold.emissive = GOLD_GLOW;
	// 冠は、ブレイクで傾いて落ちかける。冠の底の中心を回す中心にして、傾けた側へ少しずらす
	const XMMATRIX crownMatrix = XMMatrixTranslation(-CROWN_PIVOT.x, -CROWN_PIVOT.y, -CROWN_PIVOT.z)
		* XMMatrixRotationZ(pose.crownTilt)
		* XMMatrixTranslation(CROWN_PIVOT.x - CROWN_SLIDE * pose.crownTilt / BREAK_CROWN_TILT, CROWN_PIVOT.y, CROWN_PIVOT.z)
		* headMatrix;
	world.AddMesh(&m_crown, crownMatrix, gold);
	world.AddMesh(&m_regalia, bodyMatrix, gold);

	// 宝石。色は頂点の色（王冠は赤と青、胸は赤）。つるつるにして、少し光らせる
	Material gem;
	gem.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	gem.roughness = 0.06f;
	gem.emissive = GEM_GLOW;
	world.AddMesh(&m_crownGems, crownMatrix, gem, false);
	world.AddMesh(&m_regaliaGems, bodyMatrix, gem, false);

	// ぬれた鼻。つやつやにして、月の光をきらっと返す。色は頂点の色
	Material nose;
	nose.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	nose.roughness = 0.12f;
	nose.emissive = NOSE_GLOW;
	world.AddMesh(&m_nose, headMatrix, nose, false);

	// スタンの間は、頭の上で気絶の星が回る（倒されて消えていく間は出さない）
	if (boss.GetState() == BossState::Stunned && body->GetDeathProgress() <= 0.0f)
	{
		AddDizzyStars(boss, headMatrix, world, camera);
	}

	// 腕は、肩の関節を中心に回す。前後に振ってから、横へ開く
	for (int side = 0; side < 2; side++)
	{
		world.AddMesh(&m_arms[side], MakeArmMatrix(pose, side, bodyMatrix), fur);
	}

	AddTail(pose, bodyMatrix, m_yawRad + pose.twist, fur, world);
	AddSwingTrail(boss, position, world, camera);

	// ため咆哮の間は、体のまわりに赤い光がふくらんでいく
	if (pose.aura > 0.0f)
	{
		const XMFLOAT3 center(position.x, 2.0f, position.y);
		const float size = 6.0f + 6.0f * pose.aura;
		world.AddGlow(&m_quad, camera.MakeBillboard(center, size, size), Scale(AURA_COLOR, 0.25f + 0.45f * pose.aura), MaterialKind::GlowSoft);
		world.AddPointLight(center, 9.0f, Scale(AURA_COLOR, 0.6f * pose.aura));
	}
}

// 気絶の星：頭の上（冠の上）に、黄〜金の星を輪にして、ゆっくり回す。スタンの始めに輪ごとぽんと広がって出て、
// 残りが DIZZY_FADE_START_SEC を切ったら 1 つずつ縮んで消える（全部消えたら動き出す）
void BossView::AddDizzyStars(const Boss& boss, const XMMATRIX& headMatrix, RenderWorld& world, const Camera& camera) const
{
	// スタンに入ってからの秒と、残りの秒（ゲームの時間。ヒットストップの間は進まない）
	const float elapsedSec = boss.GetStateProgress() * BOSS_STUN_SEC;
	const float remainingSec = BOSS_STUN_SEC - elapsedSec;

	// 出るときの「ぽん」：少し行き過ぎてから戻る（後ろへ戻る 3 乗の曲線）
	constexpr float POP_OVERSHOOT = 1.70f;
	const float pop = std::clamp(elapsedSec / DIZZY_POP_SEC, 0.0f, 1.0f) - 1.0f;
	const float popScale = 1.0f + (POP_OVERSHOOT + 1.0f) * pop * pop * pop + POP_OVERSHOOT * pop * pop;
	if (popScale <= 0.0f)
	{
		return;
	}

	// 輪の中心は、頭の座標の点を頭の行列で動かした所（頭のぐるぐる・尻もちに合わせて動く）
	XMFLOAT3 center;
	XMStoreFloat3(&center, XMVector3TransformCoord(XMVectorSet(0.0f, DIZZY_CENTER_Y, DIZZY_CENTER_Z, 1.0f), headMatrix));

	const float ringRadius = DIZZY_RING_RADIUS * popScale;
	for (int star = 0; star < DIZZY_STAR_COUNT; star++)
	{
		// 残り 1 秒を、星の数で等分した時刻に、1 つずつ縮んで消える（最初の星が残り 1 秒、最後の星が残り 0.2 秒）
		const float vanishStartSec = DIZZY_FADE_START_SEC * (1.0f - static_cast<float>(star) / static_cast<float>(DIZZY_STAR_COUNT));
		const float vanish = std::clamp((vanishStartSec - remainingSec) / DIZZY_STAR_VANISH_SEC, 0.0f, 1.0f);
		const float keep = 1.0f - vanish;
		if (keep <= 0.0f)
		{
			continue;
		}

		// 輪の上の場所：ゆっくり回し、星ごとに上下へゆらす（飾りの動きなので、本当の時間で動かす）
		const float angle = m_timeSec * DIZZY_SPIN_SPEED + XM_2PI * static_cast<float>(star) / static_cast<float>(DIZZY_STAR_COUNT);
		const float bob = std::sin(m_timeSec * DIZZY_BOB_SPEED + static_cast<float>(star) * 1.3f) * DIZZY_BOB_HEIGHT;
		const XMFLOAT3 position(center.x + std::cos(angle) * ringRadius, center.y + bob, center.z + std::sin(angle) * ringRadius);

		// 消えるときは、縮みながら暗くする
		const float size = DIZZY_STAR_SIZE * popScale * keep;
		const float phase = DIZZY_STAR_STYLE * BLAST_STYLE_STRIDE + static_cast<float>(star);
		world.AddGlow(&m_quad, camera.MakeBillboard(position, size, size), DIZZY_STAR_COLOR, MaterialKind::GlowBlast, keep, phase);
	}
}

float BossView::GetDizzyRingOuterRadius()
{
	return DIZZY_RING_RADIUS + DIZZY_STAR_SIZE * 0.5f;
}

XMMATRIX BossView::MakeBodyMatrix(const Pose& pose, float yawRad, const Vec2& position)
{
	return XMMatrixScaling(pose.inflate * pose.widen, pose.inflate * pose.squash, pose.inflate * pose.widen * pose.bodyStretch)
		* XMMatrixRotationX(pose.lean)
		* XMMatrixRotationZ(pose.roll)
		* XMMatrixTranslation(0.0f, 0.0f, pose.lunge)
		* XMMatrixRotationY(yawRad + pose.twist)
		* XMMatrixTranslation(position.x, pose.height, position.y);
}

XMMATRIX BossView::MakeArmMatrix(const Pose& pose, int side, const XMMATRIX& bodyMatrix)
{
	// 腕は、肩の関節を中心に回す。前後に振ってから、横へ開く。
	// 腕のモデルは下（-Y）へ伸びているので、Y を伸ばすと腕が長く伸びる（振り抜きのスミア）
	const float sign = (side == 0) ? 1.0f : -1.0f;
	return XMMatrixScaling(ARM_SCALE, ARM_SCALE * pose.armStretch[side], ARM_SCALE)
		* XMMatrixRotationX(pose.armPitch[side]) * XMMatrixRotationZ(pose.armSpread[side])
		* XMMatrixTranslation(sign * SHOULDER_X, SHOULDER_Y, SHOULDER_Z) * bodyMatrix;
}

// 腕の残像：パンチ・なぎ払いの振り抜きの間だけ、少し前の時刻の手の位置を数か所求め、その間を小さな光の粒でつないで、
// 手の通った道を短い帯にする。色は敵の攻撃の赤・橙で、弱め。振り抜き（SmearAmount）が消えると一緒に消える
void BossView::AddSwingTrail(const Boss& boss, const Vec2& position, RenderWorld& world, const Camera& camera) const
{
	const BossAttack attack = boss.GetAttack();
	float strikeSec = 0.0f;
	float recoverSec = 0.0f;
	float castSec = 0.0f;
	if (!GetStrikeTiming(boss, strikeSec, recoverSec, castSec))
	{
		return;
	}

	// どちらの腕に、判定から何秒遅れて出すか。段階 2 からのパンチは、2 発目（左うで）にも出す
	if (attack == BossAttack::Punch)
	{
		AddArmTrail(boss, 0, strikeSec, 0.0f, recoverSec, castSec, position, world, camera);
		if (boss.GetPhase() >= 1)
		{
			AddArmTrail(boss, 1, strikeSec, SECOND_PUNCH_DELAY_SEC, recoverSec, castSec, position, world, camera);
		}
	}
	else if (attack == BossAttack::CleaveRight)
	{
		AddArmTrail(boss, 0, strikeSec, 0.0f, recoverSec, castSec, position, world, camera);
	}
	else if (attack == BossAttack::CleaveLeft)
	{
		AddArmTrail(boss, 1, strikeSec, 0.0f, recoverSec, castSec, position, world, camera);
	}
}

void BossView::AddArmTrail(const Boss& boss, int side, float strikeSec, float delaySec, float recoverSec, float castSec,
	const Vec2& position, RenderWorld& world, const Camera& camera) const
{
	const BossAttack attack = boss.GetAttack();
	// 腕の角度が振り抜いている間（STRIKE_SEC）だけ。振り終わった後まで出すと、止まった手が光る玉に見えた
	const float swing = (strikeSec - delaySec + STRIKE_LEAD_SEC) / STRIKE_SEC;
	if (swing <= 0.0f || swing >= 1.0f)
	{
		return;
	}
	const float strength = std::sin(swing * XM_PI);

	// 手の先（腕のモデルの座標。tools/blender/make_rat.py の手の中心より少し先）
	const XMVECTOR handLocal = XMVectorSet(0.0f, TRAIL_HAND_Y, 0.0f, 1.0f);
	const Pose rest = MakeRestPose(m_timeSec);
	XMVECTOR previous = XMVectorZero();
	for (int sample = 0; sample <= TRAIL_SAMPLE_COUNT; sample++)
	{
		// 今の時刻から、少しずつ前の時刻へさかのぼって、手の位置を求める
		const float sampleSec = strikeSec - static_cast<float>(sample) * TRAIL_SAMPLE_STEP_SEC;
		const Pose pose = MakeStrikePose(rest, attack, boss.GetPhase(), sampleSec, recoverSec, castSec, m_timeSec);
		const XMVECTOR hand = XMVector3TransformCoord(handLocal, MakeArmMatrix(pose, side, MakeBodyMatrix(pose, m_yawRad, position)));
		if (sample > 0)
		{
			// 前の点との間を、粒でうめる。古い所ほど小さく、暗くする
			for (int dot = 0; dot < TRAIL_DOTS_PER_SAMPLE; dot++)
			{
				const float along = (static_cast<float>(sample - 1) + static_cast<float>(dot) / static_cast<float>(TRAIL_DOTS_PER_SAMPLE)) / static_cast<float>(TRAIL_SAMPLE_COUNT);
				const float fade = 1.0f - along;
				XMFLOAT3 center;
				XMStoreFloat3(&center, XMVectorLerp(previous, hand, static_cast<float>(dot) / static_cast<float>(TRAIL_DOTS_PER_SAMPLE)));
				const float size = TRAIL_DOT_SIZE * (0.5f + 0.5f * fade);
				world.AddGlow(&m_quad, camera.MakeBillboard(center, size, size), Scale(TRAIL_COLOR, strength * fade), MaterialKind::GlowSoft);
			}
		}
		previous = hand;
	}
}

// 尻尾は、同じ節のモデルを少しずつ細くしながら、数珠つなぎに置いて作る。
// 節ごとに向きを少しずつ変えれば、曲がる・振る・巻くが全部できる。
// 付け根の位置だけを胴体から受け取り、その先は「世界の中で」組み立てる。
// 胴体の子にしてしまうと、胴体がのけぞったときに尻尾が床にもぐり、前のめりになったときに空へ持ち上がってしまう
void BossView::AddTail(const Pose& pose, const XMMATRIX& bodyMatrix, float bodyYawRad, const Material& material, RenderWorld& world) const
{
	// 見た目の長さを、攻撃の届く範囲に近づけるため、長さの方向だけ引き伸ばす
	// （付け根を細くしたぶん、伸ばし方を大きくして、長さを約 6m に保つ。なぎ払いの届く範囲は 8.5m）
	constexpr float LENGTH_STRETCH = 2.8f;

	// 床との間に空けるすき間。ぴったり付けると、床と重なってちらつく
	constexpr float GROUND_CLEARANCE = 0.03f;

	// 尻尾の先を持ち上げる高さ（m）と、1節で上下できる高さ（節の長さに対する割合）
	constexpr float TIP_LIFT = 0.45f;
	constexpr float MAX_RISE_RATIO = 0.6f;

	// ムチのように、付け根から先へ伝わる波（1 秒あたりの速さ・節ごとの遅れ・振れ幅）
	constexpr float TAIL_WAVE_SPEED = 2.6f;
	constexpr float TAIL_WAVE_LAG = 0.55f;
	constexpr float TAIL_WAVE_AMPLITUDE = 0.22f;

	// ゆるい S 字のうねり：振れ幅（ラジアン）・長さの中の波の数・ゆっくり流れる速さ（ラジアン毎秒）・付け根での振れ幅の割合
	constexpr float TAIL_S_AMPLITUDE = 0.55f;
	constexpr float TAIL_S_WAVES = 1.0f;
	constexpr float TAIL_S_SPEED = 1.8f;
	constexpr float TAIL_S_ROOT_SHARE = 0.3f;

	XMVECTOR position = XMVector3TransformCoord(XMVectorSet(0.0f, TAIL_ROOT_Y, TAIL_ROOT_Z, 1.0f), bodyMatrix);
	const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
	// 最後の節の付け根までの長さの合計（節 1 つめの長さを 1 とした割合。節の長さは 1 つごとに TAIL_TAPER_RATIO 倍）。長さの割合を出すのに使う
	const float tailLengthSum = 1.0f - std::pow(TAIL_TAPER_RATIO, static_cast<float>(TAIL_SEGMENT_COUNT - 1));

	for (int i = 0; i < TAIL_SEGMENT_COUNT; i++)
	{
		const float along = static_cast<float>(i) / static_cast<float>(TAIL_SEGMENT_COUNT - 1);
		const float thickness = TAIL_ROOT_SCALE * pose.inflate * std::pow(TAIL_TAPER_RATIO, static_cast<float>(i));
		const float length = thickness * LENGTH_STRETCH;

		// 横の向き：体の後ろ（体の向き＋180 度）を基準に、振りと巻きを足す。先へ行くほど大きく曲がり、波も伝わっていく
		// ゆるい S 字：節の向きを、長さの割合と時間の sin で左右へ振る（向きの振れは、ちょうど 1 波ぶんなので、全体の向きは変わらない）。
		// 付け根は小さく、先ほど大きく振る。（波だけだと振れが小さく、太さの変わらないまっすぐな筒に見えた）
		// 曲げは「長さの割合」で掛ける。節は先ほど短いので、節の番号の割合で掛けると、長さの大半を占める付け根側がほとんど曲がらず、
		// 巻き込んでも、まっすぐな棒が後ろへ伸びて見えた
		const float lengthAlong = (1.0f - std::pow(TAIL_TAPER_RATIO, static_cast<float>(i))) / tailLengthSum;
		const float sCurve = std::sin(lengthAlong * TAIL_S_WAVES * XM_2PI - m_timeSec * TAIL_S_SPEED)
			* TAIL_S_AMPLITUDE * (TAIL_S_ROOT_SHARE + (1.0f - TAIL_S_ROOT_SHARE) * lengthAlong);
		const float yaw = bodyYawRad + XM_PI + pose.tailSwing * (0.35f + 0.65f * along) + pose.tailCurl * lengthAlong * lengthAlong * 1.8f
			+ std::sin(m_timeSec * TAIL_WAVE_SPEED - static_cast<float>(i) * TAIL_WAVE_LAG) * TAIL_WAVE_AMPLITUDE * along
			+ sCurve;

		// 縦の向き：「この節の先が、次の節の太さぶんだけ床から浮いた高さ」に来るように傾ける。
		// こうすると、付け根から床へなめらかに下りて、その先は床に沿う。先のほうだけ、少し持ち上げる。
		// 1節で下りられる（上がれる）高さには限りを付けて、急に折れ曲がらないようにする
		const float nextRadius = thickness * TAIL_TAPER_RATIO * 0.5f;
		const float targetHeight = nextRadius + GROUND_CLEARANCE + TIP_LIFT * Ease((along - 0.7f) / 0.3f);
		const float maxRise = length * MAX_RISE_RATIO;
		const float rise = std::clamp(targetHeight - XMVectorGetY(position), -maxRise, maxRise);
		const float pitch = std::asin(rise / length);

		const XMVECTOR forward = XMVectorSet(std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch), 0.0f);
		const XMVECTOR right = XMVector3Normalize(XMVector3Cross(up, forward));
		const XMVECTOR segmentUp = XMVector3Cross(forward, right);

		// 節のモデルは +Z へ伸びているので、モデルの X・Y・Z を、右・上・進む向きに合わせる
		XMMATRIX segmentMatrix;
		segmentMatrix.r[0] = right * thickness;
		segmentMatrix.r[1] = segmentUp * thickness;
		segmentMatrix.r[2] = forward * length;
		segmentMatrix.r[3] = position;
		world.AddMesh(&m_tailSegment, segmentMatrix, material);

		position += forward * (length * TAIL_OVERLAP);
	}
}

void BossView::AddZones(const Game& game, RenderWorld& world, const Camera& camera) const
{
	const Boss& boss = game.GetBoss();

	for (const BossZone& zone : boss.GetZones())
	{
		// まだ出番の来ていない予告（時間をずらして落ちるチーズ）は描かない
		if (zone.elapsedSec < 0.0f)
		{
			continue;
		}
		const float progress = std::min(zone.elapsedSec / zone.durationSec, 1.0f);
		// 舞台の大半をおおう大きな予告は、暗めに塗る（同じ明るさだと画面ぜんたいが白っぽくなって、猫が見えにくい）
		const float sizeDim = (zone.radius >= LARGE_ZONE_RADIUS) ? LARGE_ZONE_BRIGHTNESS : 1.0f;
		const XMFLOAT3 color = ZoneColor(zone);
		AddZoneGlow(zone, progress, Scale(color, (0.6f + progress * 0.6f) * sizeDim), world);

		// チーズは、だんだん速くなりながら落ちてくる
		if (zone.hasFallingCheese)
		{
			AddCheese(zone.center, CHEESE_FALL_HEIGHT * (1.0f - progress * progress), 1.0f, progress * 7.0f, world);
		}

		// 色あわせの円には光の柱を立てて、遠くからでも場所と色が分かるようにする
		if (zone.rule == ZoneRule::Tower)
		{
			constexpr float PILLAR_HEIGHT = 7.0f;
			const XMFLOAT3 cameraPosition = camera.GetPosition();
			const XMFLOAT3 middle(zone.center.x, PILLAR_HEIGHT / 2.0f, zone.center.y);
			const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
			const XMVECTOR toCamera = XMVector3Normalize(XMVectorSet(cameraPosition.x - middle.x, 0.0f, cameraPosition.z - middle.z, 0.0f));

			XMMATRIX pillar;
			pillar.r[0] = up * PILLAR_HEIGHT;
			pillar.r[1] = toCamera;
			pillar.r[2] = XMVector3Cross(up, toCamera) * (zone.radius * 1.6f);
			pillar.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);
			world.AddGlow(&m_quad, pillar, Scale(color, 0.35f), MaterialKind::GlowBeam, 0.0f, PILLAR_HEIGHT);
		}
	}

	// 判定が済んだ予告：外の輪（ふちの線）だけを 0.15 秒光らせて消す。
	// 範囲ぜんたいを塗って光らせると、着弾の瞬間に画面が白く飛んで、中の猫とボスが見えなくなっていた。
	// 当たった手ごたえは、GameView の土煙の輪と石のかけらで出す。進み具合を負（ZONE_OUTLINE_ONLY）にして渡すと、ふちの線だけを描く（GlowShapes.hlsli の ZoneGlow）
	constexpr float ZONE_OUTLINE_FLASH_SEC = 0.15f;
	constexpr float ZONE_OUTLINE_FLASH_BRIGHTNESS = 1.8f;
	constexpr float ZONE_OUTLINE_ONLY = -1.0f;
	for (const ZoneFlash& flash : m_zoneFlashes)
	{
		const float remaining = 1.0f - flash.ageSec / ZONE_FLASH_SEC;
		const bool isGimmickCleared = (flash.zone.rule != ZoneRule::Danger && flash.zone.wasAvoided);
		const XMFLOAT3 color = isGimmickCleared ? CLEARED_COLOR : ZoneColor(flash.zone);
		const float outlineRemaining = std::max(1.0f - flash.ageSec / ZONE_OUTLINE_FLASH_SEC, 0.0f);
		if (outlineRemaining > 0.0f)
		{
			AddZoneGlow(flash.zone, ZONE_OUTLINE_ONLY, Scale(color, ZONE_OUTLINE_FLASH_BRIGHTNESS * outlineRemaining), world);
		}

		// 落ちたチーズは、つぶれながら小さくなって消える
		if (flash.zone.hasFallingCheese)
		{
			AddCheese(flash.zone.center, 0.0f, remaining, 7.0f, world);
		}
	}
}

void BossView::AddZoneGlow(const BossZone& zone, float progress, const XMFLOAT3& color, RenderWorld& world) const
{
	// 舞台より大きい予告は、舞台のいちばん遠いふちまでの大きさに縮めて描く。
	// 「中心から外へ埋まっていく」表示が、ちょうど攻撃の瞬間に見えている範囲の端まで届くようにするため
	const float reach = Game::ARENA_RADIUS + zone.center.Length();
	const float radius = std::min(zone.radius, reach);
	const float diameter = radius * 2.0f;
	const XMMATRIX place = XMMatrixTranslation(zone.center.x, ZONE_HEIGHT, zone.center.y);

	switch (zone.shape)
	{
	case ZoneShape::Circle:
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * place, color, MaterialKind::GlowAoe, progress);
		break;

	case ZoneShape::Donut:
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * place, color, MaterialKind::GlowDonut, progress, zone.innerRadius / radius);
		break;

	case ZoneShape::Sector:
		// 板の奥側（+Z）が扇の真ん中になるので、扇の向きへ回す
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixRotationY(YawFromDirection(zone.direction)) * place,
			color, MaterialKind::GlowSector, progress, zone.halfAngleRad);
		break;

	case ZoneShape::Rect:
	{
		// 板の中心を、長方形の真ん中（ボスから長さの半分だけ進んだ所）に置く
		const Vec2 middle = zone.center + zone.direction * (radius / 2.0f);
		world.AddGlow(&m_quad, XMMatrixScaling(zone.halfWidth * 2.0f, 1.0f, radius) * XMMatrixRotationY(YawFromDirection(zone.direction))
			* XMMatrixTranslation(middle.x, ZONE_HEIGHT, middle.y), color, MaterialKind::GlowRect, progress);
		break;
	}
	}
}

void BossView::AddCheese(const Vec2& center, float height, float squash, float spinRad, RenderWorld& world) const
{
	Material cheese;
	cheese.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	cheese.roughness = 0.45f;
	cheese.emissive = XMFLOAT3(0.10f, 0.07f, 0.0f);
	world.AddMesh(&m_cheese, XMMatrixScaling(CHEESE_SIZE * squash, CHEESE_SIZE * squash, CHEESE_SIZE * squash)
		* XMMatrixRotationY(spinRad) * XMMatrixTranslation(center.x, height, center.y), cheese);
}

void BossView::EmitZoneSparks(const BossZone& zone, const XMFLOAT3& color, int count, ParticleSystem& particles, Random& random) const
{
	// 形の中の、でたらめな場所から火の粉を上げる。舞台の中の点をでたらめに選び、形の中に入ったものだけを使う。
	// 細い形（扇・帯）は外れることが多いので、欲しい数の 4 倍まで試す
	constexpr int TRIES_PER_SPARK = 4;
	const int MAX_SPARK_COUNT = count;
	const int MAX_TRY_COUNT = count * TRIES_PER_SPARK;

	const float reach = std::min(zone.radius, Game::ARENA_RADIUS * 2.0f);
	int sparkCount = 0;
	for (int i = 0; i < MAX_TRY_COUNT && sparkCount < MAX_SPARK_COUNT; i++)
	{
		const Vec2 point(zone.center.x + random.NextRange(-reach, reach), zone.center.y + random.NextRange(-reach, reach));
		if (point.LengthSquared() > Game::ARENA_RADIUS * Game::ARENA_RADIUS || !Boss::IsInside(zone, point))
		{
			continue;
		}
		const XMFLOAT3 velocity(random.NextRange(-0.5f, 0.5f), random.NextRange(2.5f, 5.5f), random.NextRange(-0.5f, 0.5f));
		particles.EmitOne(XMFLOAT3(point.x, 0.1f, point.y), velocity, color, random.NextRange(0.4f, 0.8f), 0.18f, 0.4f);
		sparkCount++;
	}
}

XMFLOAT3 BossView::ZoneColor(const BossZone& zone)
{
	switch (zone.rule)
	{
	case ZoneRule::Stack:
		return STACK_COLOR;
	case ZoneRule::Spread:
		return SPREAD_COLOR;
	case ZoneRule::Tower:
		return TOWER_COLORS[zone.ownerPlayer];
	default:
		return DANGER_COLOR;
	}
}

XMFLOAT3 BossView::Scale(const XMFLOAT3& color, float scale)
{
	return XMFLOAT3(color.x * scale, color.y * scale, color.z * scale);
}
