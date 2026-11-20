#include "scene/GameView.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include "render/MeshFactory.h"
#include "render/ModelLoader.h"

using namespace DirectX;

namespace
{
	// 1P は黒猫に紫の羽、2P は白猫に水色の羽。離れていても、どちらがどちらか分かるようにする
	struct CatPalette
	{
		XMFLOAT3 fur;		// 毛の色
		XMFLOAT3 accent;	// 羽・宝石・胸の飾り・目の色
		XMFLOAT3 glow;		// 上の色で光らせるときの色（明るさ 1 のとき）
		XMFLOAT3 light;		// 足元の地面を照らす光の色
	};
	const CatPalette CAT_PALETTES[Game::PLAYER_COUNT] =
	{
		// 黒猫の light は、青寄りの紫（ねらいは画面で色相 265～275 度）。赤の成分が多いと、トーンマップで桃色・マゼンタに寄り、赤い予告円と近く見えた（前は (2.6, 0.9, 5.2)）
		{ XMFLOAT3(0.035f, 0.030f, 0.045f), XMFLOAT3(0.36f, 0.08f, 0.85f), XMFLOAT3(0.38f, 0.11f, 0.84f), XMFLOAT3(1.1f, 0.30f, 4.6f) },
		{ XMFLOAT3(0.80f, 0.76f, 0.70f), XMFLOAT3(0.06f, 0.46f, 0.92f), XMFLOAT3(0.09f, 0.46f, 0.80f), XMFLOAT3(0.7f, 3.2f, 5.0f) },
	};
	// 黒猫の足元の輪の色。light (1.1, 0.30, 4.6) のままでは白猫の水色の輪より暗く見えた。
	// そのまま 1.6 倍すると、トーンマップで赤が先に伸びて色相が 276 → 282 度（桃色寄り）になったので、赤だけ控えめにして明るくする
	const XMFLOAT3 BLACK_CAT_MARKER_COLOR(1.35f, 0.46f, 7.4f);
	const XMFLOAT3 GOLD_COLOR(1.00f, 0.72f, 0.28f);
	const XMFLOAT3 GOLD_GLOW(0.16f, 0.10f, 0.02f);

	// 光らせる強さ。強くしすぎると白く飛んで、紫・水色に見えなくなる
	constexpr float EYE_GLOW = 4.0f;
	constexpr float GEM_GLOW = 1.75f;
	constexpr float RUFF_GLOW = 0.75f;
	constexpr float WING_GLOW = 1.5f;

	// 羽の付け根の位置（体のモデルの座標）。肩甲骨の後ろ、背骨のすぐ横。make_models.py の ENGINE_WING_ROOT と同じ値
	// （前の 0.031 は前すぎて、羽ばたいて上がった前の葉が耳・頭の後ろに刺さっていた）
	const XMFLOAT3 WING_ROOT(0.050f, 0.165f, -0.030f);

	// 羽の角度（ラジアン）。0 で水平、大きいほど先が上がる。この角度を中心に上下へ羽ばたく
	constexpr float WING_REST_ANGLE = 0.42f;
	constexpr float WING_FLAP_ANGLE = 0.30f;
	constexpr float WING_FLAP_SPEED = 16.0f;

	const XMFLOAT3 RING_COLOR(9.0f, 5.4f, 1.3f);
	// リングの輪そのものの面の光。トーンマップの後で金（白ではない）に見える明るさ
	const XMFLOAT3 RING_SURFACE_COLOR(2.6f, 1.25f, 0.22f);
	const XMFLOAT3 PLAYER_BULLET_COLOR(1.6f, 5.5f, 9.0f);
	// 敵の弾の赤。トーンマップ（ACES）は明るい色ほど白へ寄せるので、赤が白っぽい桃色に飛ばない明るさに抑える
	// （前の (10.0, 1.4, 0.8) は、芯の玉が白っぽいサーモン色に見えた）
	const XMFLOAT3 ENEMY_BULLET_COLOR(4.0f, 0.30f, 0.10f);
	// 敵の弾の芯（明るい黄橙。白にはしない）と、弾の真下の床に落とす赤橙の光の点
	const XMFLOAT3 ENEMY_BULLET_HOT_COLOR(2.6f, 0.95f, 0.06f);
	const XMFLOAT3 ENEMY_BULLET_GROUND_COLOR(1.3f, 0.22f, 0.05f);
	const XMFLOAT3 AOE_COLOR(7.0f, 0.7f, 0.35f);
	// 固定砲台の砲弾（10 回目）：暗い鉄の玉の色・ふちと光の橙（敵の攻撃の色の仲間）・煙の灰色・真下のうすい影の色
	const XMFLOAT3 SHELL_IRON_COLOR(0.06f, 0.055f, 0.06f);
	const XMFLOAT3 SHELL_HOT_GLOW_COLOR(3.2f, 0.85f, 0.10f);
	const XMFLOAT3 SHELL_SMOKE_COLOR(0.22f, 0.20f, 0.22f);
	// 雷は強化（金の役割）なので、淡い金にする（前は青白の (5.0, 7.5, 12.0) で、白い柱が長く残って見えた）。
	// 白は、落ちた瞬間の 1～2 コマ（BOLT_WHITE_SEC）の BOLT_FLASH_COLOR だけ
	const XMFLOAT3 LIGHTNING_COLOR(4.2f, 3.0f, 1.0f);
	const XMFLOAT3 BOLT_FLASH_COLOR(7.0f, 6.6f, 5.6f);
	const XMFLOAT3 FUSION_COLOR(9.0f, 7.0f, 2.4f);
	// 合体した猫の足元の輪。FUSION_COLOR × 0.45 = (4.05, 3.15, 1.08) は、トーンマップでクリーム色・白に見えた。
	// 猫の足元の輪と同じくらいの明るさの、緑の少ない金にする
	const XMFLOAT3 FUSION_MARKER_COLOR(2.2f, 1.15f, 0.18f);
	const XMFLOAT3 SHARD_COLOR(1.0f, 0.86f, 0.42f);
	const XMFLOAT3 SHARD_GLOW(2.4f, 1.7f, 0.5f);

	// 経験値の玉：金（得点・強化の役割）の小さな結晶。リング（金の輪）・敵の弾（赤い丸い玉）と、形で見分ける。
	// 結晶の面の色・自分で光る色・まわりの光の色・きらめき（十字の光）の色
	const XMFLOAT3 EXP_ORB_COLOR(1.0f, 0.80f, 0.32f);
	const XMFLOAT3 EXP_ORB_GLOW(2.4f, 1.45f, 0.30f);
	const XMFLOAT3 EXP_ORB_HALO_COLOR(2.2f, 1.3f, 0.30f);
	const XMFLOAT3 EXP_ORB_TWINKLE_COLOR(4.5f, 2.9f, 0.8f);
	// 回復の玉：桃色がかった白のハート。敵の毛の灰茶・攻撃の赤橙・猫の紫と水色・金のどれとも別の色と形にする
	// （前は大きな黄緑の玉で、そのころの緑の敵（スライム）と紛れた）
	const XMFLOAT3 HEAL_ORB_COLOR(2.3f, 1.25f, 1.45f);


	// 形の部品の色。土煙（足し算で光るので、暗く・黄土色に寄せる）・土煙の粒・石のかけら（光らない、暗い石の色）・芯の白
	const XMFLOAT3 DUST_COLOR(0.75f, 0.57f, 0.38f);
	const XMFLOAT3 DUST_PARTICLE_COLOR(1.1f, 0.85f, 0.55f);
	const XMFLOAT3 STONE_DEBRIS_COLOR(0.20f, 0.17f, 0.15f);
	const XMFLOAT3 CORE_COLOR(9.0f, 8.6f, 8.0f);
	// 敵を倒したときの光る部品の色（月明かりの青灰。明るさ 1 のとき。紫・水色・赤・金・白に見えない鮮やかさ）
	const XMFLOAT3 KILL_LIGHT_COLOR(0.55f, 0.68f, 1.0f);

	// 敵が出てくる印の色（月明かりのような、うすい青灰色。遊びで使う色 = 赤橙・紫・水色・金のどれにも見えない明るさと鮮やかさ）
	// （前の (0.75, 0.80, 1.05) は、白い破線の円に見え、「白 = 当たった瞬間の芯」とまぎれた。(0.30, 0.32, 0.50) でもまだ白っぽかったので、
	// 明るさを約 1/4 に下げ、青紫へ寄せる）
	// 7 回目：(0.15, 0.16, 0.28) は暗すぎて「薄くて小さい」と言われた。白に飛ばない所まで明るくし、大きさと動き（縮む輪・跳ねて着地）で読ませる
	// 10 回目：この色をやめ、出てくる敵の体の色の仲間にした（SPAWN_MARK_PEAK）
	constexpr float SPAWN_MARK_PEAK = 0.44f;

	// 合体した猫に付ける羽（上の組と下の組）。付け根の位置は、合体した猫の体のモデルの座標。
	// tools/blender/make_fusion.py の FUSION_WINGS と同じ値（そこで、羽ばたきの全部の角度で頭・耳・冠・たてがみに刺さらないことを数字で確かめる）。
	// 羽は後ろへ流れる扇なので、付け根を背中の後ろへ置き、上の組と下の組の付け根を前後に離して「4 枚羽」と読ませる
	// （前は付け根が肩の上 (z = 0.040) にあり、上の組が耳・冠を横切っていた）
	// 7 回目：上の組は高く・少しだけ後ろへ、下の組は水平に・大きく後ろへ流し、真上から見て「X」の形に 4 枚が分かれて見えるようにした。
	// 羽ばたきのずれを 1.4 → 0.5 にして、上の組と下の組が羽ばたきの途中で交差しない（前は 2 組が重なって、めり込んで見えた）
	struct FusionWing
	{
		XMFLOAT3 root;		// 右の羽の付け根（左は x の符号を逆にする）
		float scale;		// ふだんの羽の何倍の大きさか
		float restAngle;	// 基本の角度（ラジアン。0 で水平、大きいほど先が上がる）
		float sweepAngle;	// 羽を後ろへ流す角度（ラジアン。上から見て、付け根のまわりに回す）
		float flapPhase;	// 羽ばたきをずらす値（上下の組が少し遅れて動く）
	};
	const FusionWing FUSION_WINGS[] =
	{
		{ XMFLOAT3(0.055f, 0.185f, -0.090f), 1.15f, 0.36f, 0.35f, 0.0f },
		{ XMFLOAT3(0.060f, 0.150f, -0.185f), 0.80f, 0.0f, 0.70f, 0.5f },
	};

	// 敵（ボス「おおネズミ王」の手下のネズミ 4 種類）のモデルのファイル（tools/blender/make_enemies.py で作る）と色。並び順は EnemyKind と同じ。
	// ファイル名が nullptr の部品は、その種類にはない。どの部品も同じ座標で作ってあるので、同じ行列で重ねて置けば組み上がる
	struct EnemyLook
	{
		const wchar_t* bodyFile;		// 毛の体（毛と肌の色は頂点の色。a は毛の量）
		const wchar_t* faceFile;		// 目・鼻・前歯（色は頂点の色）
		const wchar_t* propFile;		// 身に着けた物（かぶと・甲ら・帽子・マント・ヘルメット・木箱。色は頂点の色）
		const wchar_t* heldFile;		// 手に持つ物（まほうつかいの杖。動きの担当が、握る所を中心に回せるよう、別の部品にしてある）
		const wchar_t* glowFile;		// 攻撃の合図の部品（よろいのトゲ・杖の先の玉・ばくだんネズミが手に持った爆弾）
		XMFLOAT3 furColor;				// 毛の色（倒したときのしぶき・出てくるときの輪の色。体そのものの色はモデルの頂点の色）
		XMFLOAT3 glowColor;				// 光る所の、ふだんの色。castColor が黒なら、この色で少し光る（構えの間は赤 → 橙）
		XMFLOAT3 castColor;				// 黒でなければ、光る所はふだん光らず（glowColor）、範囲攻撃の予告の間だけ、この色で光る
		float propShade;				// 持ち物の明るさの倍率
		float propRoughness;			// 持ち物のざらつきと金属っぽさ（塗った鉄は少しつや）
		float propMetallic;
	};
	// 色の役割：赤・橙は敵の攻撃（予告と弾）だけ、金・黄色はリング・得点・強化だけ。紫・水色は猫。白・クリーム・真っ黒も猫とまぎれる。
	// ピンクの毛は回復の玉の色。だから体と持ち物には使わない（耳の内側・鼻・しっぽのピンクだけは、ボスと同じ一族の印として小さく使う）。
	// 13 回目：敵をスライムから、ボスと同じ一族のネズミに作り替えた（w13_plan.md）。
	// 持ち主の注文「stage と色が似ていて見分けがつかないから色を変えて」：灰茶・灰の毛と、灰の鉄・石は、舞台の石（青灰）と同じ色の仲間だった。
	// 毛は、暖かくて色味のはっきりした茶の仲間（床の青灰の反対側）にし、種類ごとに明るさを変える。持ち物は「ネズミ軍の緑」でそろえる
	// （緑は遊びの色のどれにも使っていない。前のスライムの緑は、舞台でよく見えた）。
	// 毛の色 furColor は、make_enemies.py の各 STYLE の fur（画面で見せたい色）を、光の計算の値（リニア）に直した色。
	// よろいネズミのトゲは、ふだんは光らない骨色にし、範囲攻撃の予告の間だけ赤橙に光らせる（橙 = 敵の攻撃。色に意味を持たせる）。
	// まほうつかいネズミの杖の玉は、撃つ前の「構え」（Enemy::GetAimProgress）の間だけ赤 → 橙に光らせ、はさまれて撃てない間（Enemy::IsPressed）は光を消す（AddEnemies）
	const EnemyLook ENEMY_LOOKS[] =
	{
		//  ちびネズミ（Basic）：明るいキャラメル色（きつね色）(0.80, 0.55, 0.32)。持ち物なし
		{ L"/enemy/basic/mouse_basic_body.gmdl", L"/enemy/basic/mouse_basic_face.gmdl", nullptr, nullptr, nullptr,
			XMFLOAT3(0.60f, 0.26f, 0.08f), XMFLOAT3(0.0f, 0.0f, 0.0f), XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f, 0.6f, 0.0f },
		//  よろいネズミ（Tank）：赤みのある濃い栗色 (0.52, 0.27, 0.14)。かぶと・甲らは深い緑の塗った鉄（少しつや）、ふちは骨色
		{ L"/enemy/tank/mouse_tank_body.gmdl", L"/enemy/tank/mouse_tank_face.gmdl", L"/enemy/tank/mouse_tank_armor.gmdl", nullptr, L"/enemy/tank/mouse_tank_spikes.gmdl",
			XMFLOAT3(0.23f, 0.06f, 0.02f), XMFLOAT3(0.85f, 0.78f, 0.62f), XMFLOAT3(0.95f, 0.16f, 0.05f), 1.0f, 0.5f, 0.15f },
		//  まほうつかいネズミ（Ranged）：明るい小麦色 (0.76, 0.62, 0.46)。帽子・マントは葉の緑（つやなし）、杖は明るい木。杖の玉は、ふだんは暗い色
		{ L"/enemy/ranged/mouse_ranged_body.gmdl", L"/enemy/ranged/mouse_ranged_face.gmdl", L"/enemy/ranged/mouse_ranged_robe.gmdl", L"/enemy/ranged/mouse_ranged_staff.gmdl", L"/enemy/ranged/mouse_ranged_orb.gmdl",
			XMFLOAT3(0.54f, 0.34f, 0.18f), XMFLOAT3(0.05f, 0.045f, 0.04f), XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f, 0.85f, 0.0f },
		//  ばくだんネズミ（Turret）：黄土色 (0.70, 0.48, 0.26)。緑のヘルメット・爆弾の入った木箱。手に持った爆弾は、攻撃の合図の部品（glowFile）で、
		//  投げた瞬間に消えて（山なりに飛ぶのは AddShells の砲弾）、着いた後に次の爆弾が手に出る（AddEnemies）。glowColor は爆弾が夜に沈まないための弱い光
		{ L"/enemy/turret/mouse_turret_body.gmdl", L"/enemy/turret/mouse_turret_face.gmdl", L"/enemy/turret/mouse_turret_gear.gmdl", nullptr, L"/enemy/turret/mouse_turret_bomb.gmdl",
			XMFLOAT3(0.45f, 0.20f, 0.055f), XMFLOAT3(0.05f, 0.05f, 0.05f), XMFLOAT3(0.0f, 0.0f, 0.0f), 1.0f, 0.6f, 0.0f },
	};

	// --- 動きの担当のための座標（モデルの座標 = エンジンの座標。足元の半径 1・原点は接地面の中心・前は +Z・上は +Y。
	//     make_enemies.py の Blender の座標 (x, y, z) を (x, z, y) に入れ替えた値。ゲームでは、当たり判定の半径 × ENEMY_WIDTH_RATIO 倍して置く） ---
	// まほうつかいの杖を、右手で握っている所（杖 mouse_ranged_staff と玉 mouse_ranged_orb を、ここを中心に回して掲げる）
	const XMFLOAT3 RANGED_STAFF_GRIP(0.323f, 0.893f, 0.546f);
	// ばくだんネズミの爆弾 mouse_turret_bomb の中心：頭の前上で両手で持っている位置（モデルはこの位置で作ってある）と、
	// 木箱の中から持ち上げ始める位置（木箱の中の爆弾の 1 つ目の中心）。爆弾の半径は 0.40（モデルの座標）
	// まほうつかいの杖の先の玉の中心（make_enemies.py の orb_center を、RANGED_STAFF_GRIP から逆算した杖の大きさ 1.178 で写した値）。チャージで、ここを中心にふくらませる
	const XMFLOAT3 RANGED_ORB_CENTER(0.394f, 1.27f, 1.41f);
	const XMFLOAT3 TURRET_BOMB_HOLD(-0.12f, 2.56f, 0.40f);
	const XMFLOAT3 TURRET_BOMB_PICKUP(0.52f, 0.46f, -0.46f);
	// 後ろ足の接地点（右足の足先の楕円の中心。左は X の符号を逆に）。体を起こす・のしかかる動きの、回す中心の目安
	const XMFLOAT3 BASIC_HIND_FOOT(0.506f, 0.066f, -0.484f);
	const XMFLOAT3 TANK_HIND_FOOT(0.694f, 0.067f, -0.493f);

	// 敵の輪郭の光（月明かりの青白。紫・水色・赤・金にしない。猫の輪郭の光よりずっと弱く）。置き物の敵が石畳・手すりに溶けないように
	const XMFLOAT3 ENEMY_RIM_COLOR(0.16f, 0.19f, 0.27f);

	// 敵の攻撃が当たった瞬間の砂ぼこりの色（床の石になじむ、暗めの淡い灰茶。白・赤・金にしない）
	const XMFLOAT3 ATTACK_DUST_COLOR(0.20f, 0.18f, 0.15f);

	XMFLOAT3 ToWorld(const Vec2& position, float height)
	{
		return XMFLOAT3(position.x, height, position.y);
	}

	// 向き（地面の上）から、Y 軸まわりの回転角を出す。0 のとき奥（+Z）を向く
	float YawFromDirection(const Vec2& direction)
	{
		return std::atan2(direction.x, direction.y);
	}

	// 0→1 へ、最初と最後がゆるやかな S 字で進むカーブ
	float Ease(float t)
	{
		const float clamped = std::clamp(t, 0.0f, 1.0f);
		return clamped * clamped * (3.0f - 2.0f * clamped);
	}

	XMFLOAT3 LerpPoint(const XMFLOAT3& from, const XMFLOAT3& to, float t)
	{
		return XMFLOAT3(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t);
	}

	// 0→1 へ、最初は速く・最後がゆるやかに進むカーブ（飛び出す・振り下ろす動きの「一気に」）
	float EaseOut(float t)
	{
		const float clamped = std::clamp(t, 0.0f, 1.0f);
		return 1.0f - (1.0f - clamped) * (1.0f - clamped);
	}

	// 0→1 へ、最初はゆっくり・最後が速く進むカーブ（倒れ込む・落ちる動き）
	float EaseIn(float t)
	{
		const float clamped = std::clamp(t, 0.0f, 1.0f);
		return clamped * clamped;
	}

	// 敵の攻撃の動きの、体全体の姿勢（モデルの座標）。回す中心 pivot のまわりに、伸び縮み → 左右の傾き（Z）→ 前後の傾き（X。正で前へ倒れる）→ 首振り（Y）をして、
	// 最後に offset だけずらす
	struct BodyPose
	{
		XMFLOAT3 pivot = XMFLOAT3(0.0f, 0.0f, 0.0f);
		XMFLOAT3 offset = XMFLOAT3(0.0f, 0.0f, 0.0f);
		float pitchRad = 0.0f;
		float rollRad = 0.0f;
		float yawRad = 0.0f;
		float scaleX = 1.0f;
		float scaleY = 1.0f;
		float scaleZ = 1.0f;
	};

	XMMATRIX ToMatrix(const BodyPose& pose)
	{
		return XMMatrixTranslation(-pose.pivot.x, -pose.pivot.y, -pose.pivot.z)
			* XMMatrixScaling(pose.scaleX, pose.scaleY, pose.scaleZ)
			* XMMatrixRotationZ(pose.rollRad) * XMMatrixRotationX(pose.pitchRad) * XMMatrixRotationY(pose.yawRad)
			* XMMatrixTranslation(pose.pivot.x + pose.offset.x, pose.pivot.y + pose.offset.y, pose.pivot.z + pose.offset.z);
	}

	// 点 center のまわりに、X 軸で回してから大きさを掛ける行列（杖を握る所で回す・玉をふくらませる）
	XMMATRIX AroundPoint(const XMFLOAT3& center, float pitchRad, float scale)
	{
		return XMMatrixTranslation(-center.x, -center.y, -center.z) * XMMatrixScaling(scale, scale, scale) * XMMatrixRotationX(pitchRad)
			* XMMatrixTranslation(center.x, center.y, center.z);
	}
}

bool GameView::Initialize(ID3D11Device* device, const std::wstring& modelDirectory)
{
	bool isCreated = true;
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_body.gmdl", m_catBody);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_eyes.gmdl", m_catEyes);
	for (int look = 0; look < ENEMY_LOOK_COUNT; look++)
	{
		// その種類にない部品は読み込まない（空のまま。描くときに IsValid で飛ばす）
		const EnemyLook& files = ENEMY_LOOKS[look];
		isCreated &= ModelLoader::Load(device, modelDirectory + files.bodyFile, m_enemyBody[look]);
		isCreated &= ModelLoader::Load(device, modelDirectory + files.faceFile, m_enemyFace[look]);
		if (files.propFile != nullptr)
		{
			isCreated &= ModelLoader::Load(device, modelDirectory + files.propFile, m_enemyProp[look]);
		}
		if (files.heldFile != nullptr)
		{
			isCreated &= ModelLoader::Load(device, modelDirectory + files.heldFile, m_enemyHeld[look]);
		}
		if (files.glowFile != nullptr)
		{
			isCreated &= ModelLoader::Load(device, modelDirectory + files.glowFile, m_enemyGlow[look]);
		}
	}
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_skin.gmdl", m_catSkin);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_gold.gmdl", m_catGold);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_gems.gmdl", m_catGems);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_ruff.gmdl", m_catRuff);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_whiskers.gmdl", m_catWhiskers);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_wing.gmdl", m_catWing[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_wing_left.gmdl", m_catWing[1]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_wing_trim.gmdl", m_catWingTrim[0]);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/cat/cat_wing_trim_left.gmdl", m_catWingTrim[1]);
	isCreated &= MeshFactory::CreatePlane(device, m_quad, 1.0f, 1.0f);
	isCreated &= MeshFactory::CreateSphere(device, m_sphere, 1.0f, 40, 20);
	isCreated &= MeshFactory::CreateTorus(device, m_ringMesh, Game::RING_RADIUS, 0.07f, 48, 14);
	isCreated &= m_bossView.Initialize(device, modelDirectory);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fused_cat/fusion_body.gmdl", m_fusionBody);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fused_cat/fusion_skin.gmdl", m_fusionSkin);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fused_cat/fusion_eyes.gmdl", m_fusionEyes);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fused_cat/fusion_gold.gmdl", m_fusionGold);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fused_cat/fusion_gems.gmdl", m_fusionGems);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/fused_cat/fusion_ruff.gmdl", m_fusionRuff);
	isCreated &= ModelLoader::Load(device, modelDirectory + L"/item/shard.gmdl", m_shard);
	return isCreated;
}

void GameView::Update(const Game& game, float deltaSec)
{
	m_timeSec += deltaSec;

	// ゲームの時間が巻き戻っていたら、最初からやり直したということ。敵の紹介も、また最初からにする
	if (game.GetElapsedSec() < m_lastGameElapsedSec)
	{
		for (bool& isIntroduced : m_isKindIntroduced)
		{
			isIntroduced = false;
		}
		m_cutscene.isActive = false;
		m_delayedEffects.clear();
		m_debris.clear();
		m_cores.clear();
		m_killSquashes.clear();
		m_bulletTracks.clear();
		m_bindMarks.clear();
		m_slashes.clear();
		m_lastAoes.clear();
		m_fadingAoes.clear();
		m_enemyGaits.clear();
		m_secondsSinceBossBroken = NEVER_BROKEN_SEC;
		// やり直した後、前の回で 2 体が同時に食らった時刻を過ぎたときに、のけぞりが出ないように
		m_doubleHurtGameSec = -NEVER_DOUBLE_HURT_SEC;
	}
	m_lastGameElapsedSec = game.GetElapsedSec();
	if (game.GetState() == GameState::Playing)
	{
		m_playElapsedSec = game.GetElapsedSec();
	}

	for (float& hopSec : m_timingHopSec)
	{
		hopSec = std::min(hopSec + deltaSec, NEVER_TIMING_SEC);
	}
	// 待ちの 2 秒が終わって、タイミング打ちがまた使えるようになった瞬間（足元の金の弧を、満ちた瞬間に小さく光らせる）
	m_timingReadyFlashSec = std::min(m_timingReadyFlashSec + deltaSec, NEVER_TIMING_SEC);
	if (m_wasTimingCoolingDown && game.IsTimingReady())
	{
		m_timingReadyFlashSec = 0.0f;
		// 切り札が戻った：2 体の足元から、金の粒を少しだけ立ち昇らせる（一瞬で消える。地面に輪は残さない）
		for (int i = 0; i < Game::PLAYER_COUNT; i++)
		{
			EmitRisingSparks(game.GetPlayer(i).position, TIMING_ARC_RADIUS, Scale(RING_COLOR, 0.5f), TIMING_READY_SPARK_COUNT, 0.10f);
		}
	}
	m_wasTimingCoolingDown = IsTimingRecharging(game);

	for (Slash& slash : m_slashes)
	{
		slash.ageSec += deltaSec;
	}
	m_slashes.erase(std::remove_if(m_slashes.begin(), m_slashes.end(),
		[](const Slash& slash) { return slash.ageSec >= SLASH_LIFE_SEC; }), m_slashes.end());

	// リングの進む向きを測る（倒した敵の破片を、リングが進んでいた向きへ飛ばすため）。止まっている間は前の向きを保つ
	for (int ringIndex = 0; ringIndex < Enemy::MAX_RING_COUNT; ringIndex++)
	{
		const Vec2 ringPosition = (ringIndex < game.GetRingCount()) ? game.GetRingPosition(ringIndex) : Vec2();
		const Vec2 moved = ringPosition - m_lastRingPositions[ringIndex];
		constexpr float MIN_RING_MOVE = 0.001f;
		constexpr float MAX_RING_MOVE = 3.0f;	// これより大きく飛んだら、最初からやり直した・リングが増えた所なので、向きにしない
		const float movedLength = moved.Length();
		if (movedLength > MIN_RING_MOVE && movedLength < MAX_RING_MOVE)
		{
			m_ringDirections[ringIndex] = moved * (1.0f / movedLength);
		}
		m_lastRingPositions[ringIndex] = ringPosition;
	}

	// 手ごたえ（止まり・ゆれ・スロー）を先に決める。倒した敵がはじける時刻を、実際の止まりの明けに合わせるため（HandleEvents が使う）
	m_impact.Update(game, deltaSec, m_random);
	HandleEvents(game);
	UpdateAoeEffects(game, deltaSec);
	UpdateEnemyGaits(game, deltaSec);
	UpdateBindMarks(game, deltaSec);
	UpdateTimingCue(game, deltaSec);
	UpdateBulletOwners(game, deltaSec);
	UpdateDelayedEffects(deltaSec);
	UpdateCutscene(game, deltaSec);
	// 出しっぱなしの粒（リングの尾・猫の羽のきらめき・弾の尾・予告円の火の粉）。
	// フレームの速さで量が変わらないよう、1/60 秒を1回ぶんとして、たまった時間のぶんだけ出す
	if (game.GetState() == GameState::Playing && deltaSec > 0.0f)
	{
		m_emitCarrySec = std::min(m_emitCarrySec + deltaSec, EMIT_STEP_SEC * static_cast<float>(MAX_EMIT_STEPS));
		while (m_emitCarrySec >= EMIT_STEP_SEC)
		{
			m_emitCarrySec -= EMIT_STEP_SEC;
			EmitAmbient(game);
		}
	}
	UpdateCamera(game, deltaSec);
	m_bossView.Update(game, deltaSec, m_particles, m_random);
	m_particles.Update(deltaSec);

	for (Flash& flash : m_flashes)
	{
		flash.ageSec += deltaSec;
	}
	m_flashes.erase(std::remove_if(m_flashes.begin(), m_flashes.end(),
		[](const Flash& flash) { return flash.ageSec >= flash.lifeSec; }), m_flashes.end());

	for (Blast& blast : m_blasts)
	{
		blast.ageSec += deltaSec;
	}
	m_blasts.erase(std::remove_if(m_blasts.begin(), m_blasts.end(),
		[](const Blast& blast) { return blast.ageSec >= blast.lifeSec; }), m_blasts.end());

	for (Bolt& bolt : m_bolts)
	{
		bolt.ageSec += deltaSec;
	}
	m_bolts.erase(std::remove_if(m_bolts.begin(), m_bolts.end(),
		[](const Bolt& bolt) { return bolt.ageSec >= bolt.lifeSec; }), m_bolts.end());

	for (Core& core : m_cores)
	{
		core.ageSec += deltaSec;
	}
	m_cores.erase(std::remove_if(m_cores.begin(), m_cores.end(),
		[](const Core& core) { return core.ageSec >= core.lifeSec; }), m_cores.end());

	// つぶす動きは、敵が消えきるまで覚えておく（早く忘れると、ゲームの時間で消える前に、体がまた見えてしまう）
	for (KillSquash& squash : m_killSquashes)
	{
		squash.ageSec += deltaSec;
	}
	m_killSquashes.erase(std::remove_if(m_killSquashes.begin(), m_killSquashes.end(),
		[](const KillSquash& squash) { return squash.ageSec >= KILL_SQUASH_MEMORY_SEC; }), m_killSquashes.end());
	UpdateDebris(deltaSec);
}

void GameView::UpdateEnemyGaits(const Game& game, float deltaSec)
{
	const std::vector<Enemy>& enemies = game.GetEnemies();
	// いなくなった敵の分を消す（敵は多くて十数体なので、毎回探す）
	m_enemyGaits.erase(std::remove_if(m_enemyGaits.begin(), m_enemyGaits.end(), [&enemies](const EnemyGait& gait)
		{
			return std::none_of(enemies.begin(), enemies.end(), [&gait](const Enemy& enemy) { return enemy.GetId() == gait.id; });
		}), m_enemyGaits.end());

	for (const Enemy& enemy : enemies)
	{
		if (enemy.GetKind() == EnemyKind::Boss)
		{
			continue;
		}
		EnemyGait* gait = nullptr;
		for (EnemyGait& candidate : m_enemyGaits)
		{
			if (candidate.id == enemy.GetId())
			{
				gait = &candidate;
			}
		}
		if (gait == nullptr)
		{
			m_enemyGaits.push_back({ enemy.GetId(), enemy.GetPosition(), 0.0f, 0.0f, NEVER_THROWN_SEC, false, false, 0.0f });
			continue;
		}
		// ばくだんネズミ：自分の山なりの予告が出ている間は「投げて、飛んでいる最中」（手の爆弾は描かない）。消えたら、着いてからの秒数を数える
		bool isBombFlying = false;
		bool hasOwnAoe = false;
		for (const AoeWarning& warning : game.GetAoeWarnings())
		{
			isBombFlying |= (warning.isLobbed && warning.ownerId == enemy.GetId());
			hasOwnAoe |= (!warning.isLobbed && warning.ownerId == enemy.GetId());
		}
		gait->bombReturnSec = isBombFlying ? 0.0f : std::min(gait->bombReturnSec + deltaSec, NEVER_THROWN_SEC);
		// 攻撃の動き：一度でも攻撃したか（余韻はその後だけ出す）・自分の足元の予告が消えた瞬間（攻撃が当たった瞬間の砂ぼこり）
		gait->hasAttacked = gait->hasAttacked || isBombFlying || hasOwnAoe || (enemy.GetAimProgress() > 0.0f);
		if (gait->hadOwnAoe && !hasOwnAoe && !enemy.IsDying())
		{
			EmitAttackLanding(enemy);
		}
		gait->hadOwnAoe = hasOwnAoe;
		// はさまれて撃てない割合は、なめらかに追いかける（杖が下がって、しょんぼりするまでの間）
		if (deltaSec > 0.0f)
		{
			const float pressedFollow = 1.0f - std::exp(-deltaSec / RANGED_PRESSED_SMOOTH_SEC);
			gait->pressedAmount += ((enemy.IsPressed() ? 1.0f : 0.0f) - gait->pressedAmount) * pressedFollow;
		}
		const float step = Vec2::Distance(enemy.GetPosition(), gait->lastPosition);
		gait->lastPosition = enemy.GetPosition();
		// 止まっている間（ヒットストップなど、時間が進まないフレーム）は、走り方を変えない
		if (deltaSec <= 0.0f || step > MOUSE_MAX_STEP)
		{
			continue;
		}
		// 決まった速さで走っていれば 1。速さの無い種類（置き物）は、いつも 0
		const float specSpeed = enemy.GetSpec().moveSpeed;
		const float target = (specSpeed > 0.0f) ? std::min(step / deltaSec / specSpeed, 1.0f) : 0.0f;
		const float follow = 1.0f - std::exp(-deltaSec / MOUSE_RUN_SMOOTH_SEC);
		gait->runAmount += (target - gait->runAmount) * follow;
		gait->strideCycles = std::fmod(gait->strideCycles + step / MOUSE_HOP_LENGTH, 2.0f);
	}
}

const GameView::EnemyGait* GameView::FindEnemyGait(uint32_t id) const
{
	for (const EnemyGait& gait : m_enemyGaits)
	{
		if (gait.id == id)
		{
			return &gait;
		}
	}
	return nullptr;
}

GameView::EnemyAttackPose GameView::ComputeEnemyAttackPose(const Game& game, const Enemy& enemy) const
{
	EnemyAttackPose result;
	result.body = XMMatrixIdentity();
	result.held = XMMatrixIdentity();
	result.bomb = XMMatrixIdentity();
	result.orbScale = 1.0f;
	result.chargeAmount = 0.0f;
	result.isBombShown = true;
	// 倒れている間は、攻撃の姿勢をやめる（白く光ってはじける演出に任せる）
	const EnemyGait* gait = FindEnemyGait(enemy.GetId());
	if (enemy.IsDying() || gait == nullptr)
	{
		return result;
	}

	const EnemySpec& spec = enemy.GetSpec();
	const float warningSec = game.GetAoeWarningSec();
	// 最後に攻撃を出してからの秒数（ゲームの時間）。攻撃を出した瞬間に、残り秒が攻撃の間隔に戻るので、その差
	const float sinceCastSec = spec.castIntervalSec - enemy.GetCastRemainingSec();
	// 自分の足元の予告円が出ていれば、その経過秒（出ていなければ負）
	float ownAoeSec = -1.0f;
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		if (!warning.isLobbed && warning.ownerId == enemy.GetId())
		{
			ownAoeSec = warning.elapsedSec;
		}
	}
	const float bodyRadius = spec.radius * ENEMY_WIDTH_RATIO;
	BodyPose pose;

	if (enemy.GetKind() == EnemyKind::Basic)
	{
		// 体当たり：予告の間 ため（後ろへ引いて低く構え、ふるえる）→ 予告の最後の BASIC_LUNGE_SEC で頭から飛び出し、爆発の瞬間に届く
		// → 余韻（ぶつかってつぶれ、はね返って、小さくはねて、頭を振る）
		pose.pivot = XMFLOAT3(0.0f, 0.0f, MOUSE_LEAN_PIVOT);
		const float reach = BASIC_LUNGE_REACH * spec.castRadius / bodyRadius;
		if (ownAoeSec >= 0.0f)
		{
			const float windupSec = std::max(warningSec - BASIC_LUNGE_SEC, 0.01f);
			const float windup = std::clamp(ownAoeSec / windupSec, 0.0f, 1.0f);
			const float lunge = std::clamp((ownAoeSec - windupSec) / BASIC_LUNGE_SEC, 0.0f, 1.0f);
			const float crouch = Ease(windup) * (1.0f - lunge);
			pose.offset.z = -BASIC_CROUCH_BACK * crouch + reach * EaseOut(lunge);
			pose.pitchRad = BASIC_CROUCH_PITCH_RAD * crouch + BASIC_LUNGE_PITCH_RAD * lunge;
			pose.scaleY = 1.0f - BASIC_CROUCH_SQUASH * crouch - BASIC_CROUCH_SQUASH * lunge;
			pose.scaleZ = 1.0f + BASIC_LUNGE_STRETCH * lunge;
			// ふるえ：ためが進むほど大きく（2 乗）
			const float shiver = std::sin(m_timeSec * BASIC_SHIVER_SPEED) * windup * windup * (1.0f - lunge);
			pose.rollRad = BASIC_SHIVER_RAD * shiver;
			pose.offset.x = BASIC_SHIVER_RAD * 0.5f * shiver;
		}
		else if (gait->hasAttacked)
		{
			const float afterSec = sinceCastSec - warningSec;
			const float recoverSec = BASIC_BOUNCE_START_SEC + BASIC_BOUNCE_SEC + BASIC_SHAKE_SEC;
			if (afterSec >= 0.0f && afterSec < recoverSec)
			{
				// ぶつかった：縦につぶれて横へ広がる（すぐ戻る）
				const float impact = std::max(1.0f - afterSec / BASIC_IMPACT_SEC, 0.0f);
				pose.scaleY = 1.0f - BASIC_IMPACT_SQUASH * impact;
				pose.scaleX = 1.0f + BASIC_IMPACT_SQUASH * 0.6f * impact;
				// はね返る：飛び出した所から元の場所へ、少し浮きながら戻る
				const float bounce = std::clamp((afterSec - BASIC_BOUNCE_START_SEC) / BASIC_BOUNCE_SEC, 0.0f, 1.0f);
				pose.offset.z = reach * (1.0f - Ease(bounce));
				pose.pitchRad = BASIC_LUNGE_PITCH_RAD * (1.0f - Ease(bounce)) - BASIC_LUNGE_PITCH_RAD * 0.5f * std::sin(bounce * XM_PI);
				pose.offset.y = BASIC_BOUNCE_HEIGHT * std::sin(bounce * XM_PI);
				// 小さく 1 回はねて、頭をぷるっと振る（だんだん小さく）
				const float settleStartSec = BASIC_BOUNCE_START_SEC + BASIC_BOUNCE_SEC;
				const float hop = std::clamp((afterSec - settleStartSec) / BASIC_SMALL_HOP_SEC, 0.0f, 1.0f);
				pose.offset.y += BASIC_SMALL_HOP_HEIGHT * std::sin(hop * XM_PI);
				const float shake = std::clamp((afterSec - settleStartSec) / BASIC_SHAKE_SEC, 0.0f, 1.0f);
				pose.yawRad = BASIC_SHAKE_RAD * std::sin(shake * XM_2PI * BASIC_SHAKE_TURNS) * (1.0f - shake);
			}
		}
	}

	else if (enemy.GetKind() == EnemyKind::Tank)
	{
		// のしかかり：後ろ足を中心に回す（負の角度で、前が持ち上がる）
		pose.pivot = XMFLOAT3(0.0f, TANK_HIND_FOOT.y, TANK_HIND_FOOT.z);
		if (ownAoeSec >= 0.0f)
		{
			const float slamStartSec = std::max(warningSec - TANK_SLAM_SEC, 0.01f);
			const float rear = std::clamp(ownAoeSec / (slamStartSec * TANK_REAR_FRACTION), 0.0f, 1.0f);
			const float top = std::clamp((ownAoeSec - slamStartSec * TANK_REAR_FRACTION) / (slamStartSec * (1.0f - TANK_REAR_FRACTION)), 0.0f, 1.0f);
			const float slam = std::clamp((ownAoeSec - slamStartSec) / TANK_SLAM_SEC, 0.0f, 1.0f);
			// 起こす（ゆっくり S 字）→ 起こしきった所で後ろへぐらっと揺れて戻る → 加速しながら倒れ込み、少し前へ行きすぎる
			const float raised = -TANK_REAR_RAD * Ease(rear) - TANK_TOP_SWAY_RAD * std::sin(top * XM_PI);
			pose.pitchRad = raised + (TANK_SLAM_OVERSHOOT_RAD - raised) * EaseIn(slam);
			pose.scaleY = 1.0f - TANK_GATHER_SQUASH * std::sin(std::min(rear * 2.0f, 1.0f) * XM_PI);
		}
		else if (gait->hasAttacked)
		{
			const float afterSec = sinceCastSec - warningSec;
			if (afterSec >= 0.0f && afterSec < TANK_RECOVER_SEC)
			{
				// つぶれ（1 → 0 → 少し伸びる → 0。伸びる所で 1 回だけ小さく浮く）
				const float recover = afterSec / TANK_RECOVER_SEC;
				const float squash = (1.0f - recover) * std::cos(recover * XM_PI * 1.5f);
				pose.pivot = XMFLOAT3(0.0f, 0.0f, 0.0f);
				pose.scaleY = 1.0f - TANK_IMPACT_SQUASH * squash;
				pose.scaleX = 1.0f + TANK_IMPACT_WIDEN * squash;
				pose.scaleZ = 1.0f + TANK_IMPACT_WIDEN * 0.7f * squash;
				pose.offset.y = TANK_RECOVER_HOP * std::max(-squash, 0.0f) / 0.33f;
				pose.pitchRad = TANK_SLAM_OVERSHOOT_RAD * (1.0f - Ease(afterSec / TANK_OVERSHOOT_RELAX_SEC));
			}
		}
	}

	else if (enemy.GetKind() == EnemyKind::Ranged)
	{
		const float aim = enemy.GetAimProgress();
		const float remainingSec = enemy.GetCastRemainingSec();
		// 詠唱の進み具合：構えの RANGED_CHANT_LEAD_SEC 前から 0 → 構えの終わり（撃つ瞬間）で 1
		const float chantSpanSec = Enemy::AIM_SEC + RANGED_CHANT_LEAD_SEC;
		const float chant = std::clamp((chantSpanSec - remainingSec) / chantSpanSec, 0.0f, 1.0f);
		const float lead = std::clamp((chantSpanSec - remainingSec) / RANGED_CHANT_LEAD_SEC, 0.0f, 1.0f);
		const float pressed = gait->pressedAmount;
		float raise = (aim > 0.0f) ? RANGED_LEAD_RAISE + (1.0f - RANGED_LEAD_RAISE) * Ease(aim) : RANGED_LEAD_RAISE * Ease(lead);
		raise *= (1.0f - pressed);
		float staffRad = -RANGED_RAISE_RAD * raise;
		// 唱えるリズム：位相は進み具合の 2 次式（後ほど速い）。揺れの大きさは杖を上げた量に合わせる
		const float chantPhase = XM_2PI * RANGED_CHANT_TURNS * chant * (0.4f + 0.6f * chant);
		pose.offset.y = RANGED_BOB_HEIGHT * raise * std::abs(std::sin(chantPhase));
		pose.pitchRad = RANGED_BOB_SWAY_RAD * raise * std::sin(chantPhase + 1.0f);
		float orbScale = 1.0f + RANGED_ORB_CHARGE_SCALE * Ease(aim) * (1.0f - pressed);
		result.chargeAmount = aim * (1.0f - pressed);

		// 撃った直後：杖を振り下ろして、戻す。体はのけぞって戻る。玉は一瞬しぼむ
		const float sinceShotSec = sinceCastSec;
		if (gait->hasAttacked && aim <= 0.0f && sinceShotSec >= 0.0f && sinceShotSec < RANGED_SWING_SEC + RANGED_RETURN_SEC)
		{
			const float swing = std::clamp(sinceShotSec / RANGED_SWING_SEC, 0.0f, 1.0f);
			const float back = std::clamp((sinceShotSec - RANGED_SWING_SEC) / RANGED_RETURN_SEC, 0.0f, 1.0f);
			const float swungRad = -RANGED_RAISE_RAD + (RANGED_SWING_DOWN_RAD + RANGED_RAISE_RAD) * EaseOut(swing);
			staffRad = swungRad * (1.0f - Ease(back));
			pose.pitchRad = -RANGED_RECOIL_RAD * EaseOut(swing) * (1.0f - Ease(back));
			orbScale = 1.0f - RANGED_ORB_SHRINK * std::sin(swing * XM_PI * 0.5f) * (1.0f - Ease(back));
		}
		// はさまれて撃てない：杖が下がり、前へしょんぼり
		staffRad += RANGED_PRESSED_STAFF_RAD * pressed;
		pose.pitchRad += RANGED_PRESSED_LEAN_RAD * pressed;
		pose.scaleY = 1.0f - RANGED_PRESSED_SQUASH * pressed;
		result.held = AroundPoint(RANGED_STAFF_GRIP, staffRad, 1.0f);
		result.orbScale = orbScale;
	}

	else if (enemy.GetKind() == EnemyKind::Turret)
	{
		bool isBombFlying = false;
		for (const AoeWarning& warning : game.GetAoeWarnings())
		{
			isBombFlying |= (warning.isLobbed && warning.ownerId == enemy.GetId());
		}
		const float remainingSec = enemy.GetCastRemainingSec();
		float holding = 1.0f;	// 頭の上で抱えている割合（よろよろ・ぷるぷるの強さ）
		if (gait->hasAttacked)
		{
			// 投げた直後：一瞬浮いて、前へ倒れかけ、手をばたばた → 一息
			if (sinceCastSec >= 0.0f && sinceCastSec < TURRET_STUMBLE_SEC + TURRET_SIGH_SEC)
			{
				const float stumble = std::clamp(sinceCastSec / TURRET_STUMBLE_SEC, 0.0f, 1.0f);
				pose.pitchRad = (TURRET_THROW_FORWARD_RAD + TURRET_STUMBLE_RAD * std::sin(stumble * XM_PI)) * (1.0f - Ease(stumble));
				pose.offset.y = TURRET_THROW_HOP * std::sin(std::clamp(sinceCastSec / TURRET_THROW_HOP_SEC, 0.0f, 1.0f) * XM_PI);
				pose.rollRad = TURRET_FLAIL_RAD * std::sin(sinceCastSec * TURRET_FLAIL_SPEED) * (1.0f - stumble);
				const float sigh = std::clamp((sinceCastSec - TURRET_STUMBLE_SEC) / TURRET_SIGH_SEC, 0.0f, 1.0f);
				pose.scaleY = 1.0f - TURRET_SIGH_SQUASH * std::sin(sigh * XM_PI);
			}
			if (isBombFlying)
			{
				result.isBombShown = false;
				holding = 0.0f;
			}
			else
			{
				// 着いてから、木箱の爆弾を頭の上へ持ち上げる（次の振りかぶりに間に合う長さで）
				const float landSec = sinceCastSec - warningSec;
				const float pickupSec = std::clamp(spec.castIntervalSec - warningSec - TURRET_WINDUP_SEC, TURRET_PICKUP_MIN_SEC, TURRET_PICKUP_SEC);
				const float pickup = std::clamp(landSec / pickupSec, 0.0f, 1.0f);
				if (pickup < 1.0f)
				{
					const XMFLOAT3 along = LerpPoint(TURRET_BOMB_PICKUP, TURRET_BOMB_HOLD, Ease(pickup));
					const float arc = TURRET_PICKUP_ARC * std::sin(pickup * XM_PI);
					result.bomb = XMMatrixTranslation(along.x - TURRET_BOMB_HOLD.x, along.y - TURRET_BOMB_HOLD.y + arc, along.z - TURRET_BOMB_HOLD.z);
					// 前半で沈んで（ふんばる）、後半で伸び上がる（よいしょ）
					const float dip = std::sin(std::clamp(pickup * 2.0f, 0.0f, 1.0f) * XM_PI);
					const float lift = std::sin(std::clamp(pickup * 2.0f - 1.0f, 0.0f, 1.0f) * XM_PI);
					pose.scaleY *= 1.0f - TURRET_PICKUP_DIP * dip + TURRET_PICKUP_STRETCH * lift;
					holding = pickup;
				}
			}
		}
		if (result.isBombShown)
		{
			// 抱えている間：重くて左右によろよろ・ひざがぷるぷる（個体ごとにずらす）
			const float phase = enemy.GetAnimationPhase();
			pose.rollRad += TURRET_HOLD_SWAY_RAD * holding * std::sin(m_timeSec * TURRET_HOLD_SWAY_SPEED + phase);
			pose.scaleY *= 1.0f + TURRET_KNEE_SHAKE * holding * std::sin(m_timeSec * TURRET_KNEE_SPEED + phase);
			// 振りかぶる：後ろへ反ってから、全身で前へ振る（投げる瞬間 = 残り 0 に、いちばん前）
			if (remainingSec < TURRET_WINDUP_SEC)
			{
				const float back = std::clamp((TURRET_WINDUP_SEC - remainingSec) / (TURRET_WINDUP_SEC - TURRET_SWING_SEC), 0.0f, 1.0f);
				const float swing = std::clamp((TURRET_SWING_SEC - remainingSec) / TURRET_SWING_SEC, 0.0f, 1.0f);
				pose.pitchRad = -TURRET_WINDUP_BACK_RAD * Ease(back) + (TURRET_WINDUP_BACK_RAD + TURRET_THROW_FORWARD_RAD) * EaseIn(swing);
			}
		}
	}

	result.body = ToMatrix(pose);
	return result;
}

void GameView::EmitAttackLanding(const Enemy& enemy)
{
	const int count = (enemy.GetKind() == EnemyKind::Tank) ? TANK_DUST_COUNT : BASIC_DUST_COUNT;
	const float radius = enemy.GetSpec().radius;
	EmitGroundRing(enemy.GetPosition(), radius * 0.8f, ATTACK_DUST_SPEED * radius, ATTACK_DUST_COLOR, count, ATTACK_DUST_LIFE_SEC, ATTACK_DUST_SIZE);
}

void GameView::UpdateDebris(float deltaSec)
{
	for (Debris& piece : m_debris)
	{
		piece.ageSec += deltaSec;
		piece.velocity.y -= DEBRIS_GRAVITY * deltaSec;
		piece.position.x += piece.velocity.x * deltaSec;
		piece.position.y += piece.velocity.y * deltaSec;
		piece.position.z += piece.velocity.z * deltaSec;
		piece.yawRad += piece.yawSpeed * deltaSec;
		piece.pitchRad += piece.pitchSpeed * deltaSec;

		// 地面ではねる。はねるたびに、横の速さと回る速さも落として、転がって止まるように見せる
		const float floorHeight = piece.size * 0.5f;
		if (piece.position.y < floorHeight && piece.velocity.y < 0.0f)
		{
			piece.position.y = floorHeight;
			piece.velocity.y *= -DEBRIS_BOUNCE;
			piece.velocity.x *= DEBRIS_FRICTION;
			piece.velocity.z *= DEBRIS_FRICTION;
			piece.yawSpeed *= DEBRIS_FRICTION;
			piece.pitchSpeed *= DEBRIS_FRICTION;
		}
	}
	m_debris.erase(std::remove_if(m_debris.begin(), m_debris.end(),
		[](const Debris& piece) { return piece.ageSec >= piece.lifeSec; }), m_debris.end());
}

Vec2 GameView::FindRingDirection(const Game& game, const Vec2& position) const
{
	// いちばん近いリングが、そばを通っていれば、その進む向き（そばに無ければ、弾・雷などで倒したとみなして全方向）
	Vec2 direction;
	float bestDistance = RING_KILL_MATCH_DISTANCE;
	for (int ringIndex = 0; ringIndex < std::min(game.GetRingCount(), static_cast<int>(Enemy::MAX_RING_COUNT)); ringIndex++)
	{
		const float distance = Vec2::Distance(game.GetRingPosition(ringIndex), position);
		if (distance < bestDistance)
		{
			bestDistance = distance;
			direction = m_ringDirections[ringIndex];
		}
	}
	return direction;
}

int GameView::FindNearestPlayer(const Game& game, const Vec2& position) const
{
	const float distanceSq0 = (game.GetPlayer(0).position - position).LengthSquared();
	const float distanceSq1 = (game.GetPlayer(1).position - position).LengthSquared();
	return (distanceSq0 <= distanceSq1) ? 0 : 1;
}

XMFLOAT3 GameView::KillGlowColor(const XMFLOAT3& bodyColor, float brightness)
{
	// 色相は保ったまま、鮮やかさを少し落とし（灰色へ寄せる）、いちばん強い成分を brightness にそろえる。
	// 暗い体の色を何倍にもすると、色相が強い成分へ寄って、焦げ茶 → 橙、石色 → 白 に見えるため
	const float gray = (bodyColor.x + bodyColor.y + bodyColor.z) / 3.0f;
	const XMFLOAT3 muted(gray + (bodyColor.x - gray) * KILL_GLOW_SATURATION, gray + (bodyColor.y - gray) * KILL_GLOW_SATURATION,
		gray + (bodyColor.z - gray) * KILL_GLOW_SATURATION);
	const float peak = std::max(std::max(muted.x, muted.y), std::max(muted.z, KILL_GLOW_MIN_PEAK));
	return Scale(muted, brightness / peak);
}

XMFLOAT3 GameView::CatEffectColor(const Game& game, const Vec2& position) const
{
	// 合体中は 2P の位置が合体した時のまま残っているので、近さで選ばず、合体の色にする
	return game.IsFused() ? Scale(FUSION_COLOR, FUSION_LIGHT_RATIO) : CAT_PALETTES[FindNearestPlayer(game, position)].light;
}

void GameView::UpdateBulletOwners(const Game& game, float deltaSec)
{
	// 弾は撃ち手を覚えていないので、見た目の側で覚える。向きは飛んでいる間変わらないので、
	// 「同じ向きで、前のフレームの位置から 1 フレームで進める距離の中にある弾」を同じ弾とみなし、撃ち手を引き継ぐ
	const std::vector<Bullet>& bullets = game.GetBullets();
	const float trackDistance = Game::BULLET_SPEED * deltaSec * BULLET_TRACK_SLACK + BULLET_TRACK_MIN_DISTANCE;
	m_bulletOwners.assign(bullets.size(), -1);
	for (size_t i = 0; i < bullets.size(); i++)
	{
		const Bullet& bullet = bullets[i];
		if (bullet.isEnemyBullet)
		{
			continue;
		}
		// 新しい弾の撃ち手：合体中は合体した猫、そうでなければ、いちばん近い猫
		int owner = game.IsFused() ? FUSED_OWNER : -1;
		float bestDistance = trackDistance;
		for (const BulletTrack& track : m_bulletTracks)
		{
			const float distance = Vec2::Distance(track.position, bullet.position);
			if (track.direction.x == bullet.direction.x && track.direction.y == bullet.direction.y && distance < bestDistance)
			{
				bestDistance = distance;
				owner = track.owner;
			}
		}
		m_bulletOwners[i] = (owner >= 0) ? owner : FindNearestPlayer(game, bullet.position);
	}

	m_bulletTracks.clear();
	for (size_t i = 0; i < bullets.size(); i++)
	{
		if (m_bulletOwners[i] >= 0)
		{
			m_bulletTracks.push_back({ bullets[i].position, bullets[i].direction, m_bulletOwners[i] });
		}
	}
}

XMFLOAT3 GameView::BulletColor(const Bullet& bullet, size_t index) const
{
	if (bullet.isEnemyBullet)
	{
		return ENEMY_BULLET_COLOR;
	}
	// 自分の弾は、撃った猫の色（黒猫 = 紫、白猫 = 水色）。光の粒の白と見分けがつくように
	const int owner = (index < m_bulletOwners.size()) ? m_bulletOwners[index] : -1;
	return OwnerColor(owner, PLAYER_BULLET_LIGHT_SCALE);
}

XMFLOAT3 GameView::OwnerColor(int owner, float scale) const
{
	if (owner == FUSED_OWNER)
	{
		return Scale(FUSION_COLOR, scale * FUSION_LIGHT_RATIO);
	}
	return (owner >= 0 && owner < Game::PLAYER_COUNT) ? Scale(CAT_PALETTES[owner].light, scale) : PLAYER_BULLET_COLOR;
}

void GameView::AddBlast(const Vec2& center, float radius, const XMFLOAT3& color, float lifeSec, BlastStyle style)
{
	m_blasts.push_back({ center, radius, color, 0.0f, lifeSec, style });
}

void GameView::AddCore(const Vec2& position, float height, const XMFLOAT3& color, float size, float lifeSec)
{
	if (m_cores.size() >= MAX_CORE_COUNT)
	{
		m_cores.erase(m_cores.begin());
	}
	m_cores.push_back({ ToWorld(position, height), color, size, 0.0f, lifeSec });
}

void GameView::EmitDebris(const Vec2& center, float spread, const XMFLOAT3& color, int count, float speed, bool isJelly, const Vec2& push)
{
	for (int i = 0; i < count; i++)
	{
		// 上限を超えたら、いちばん古い破片から捨てる（描く数を増やしすぎない）
		if (m_debris.size() >= MAX_DEBRIS_COUNT)
		{
			m_debris.erase(m_debris.begin());
		}
		// 輪の上に等間隔に並べて（少しずらす）、外へ・斜め上へ飛ばす。放物線を描いて落ちる
		const float angle = (static_cast<float>(i) + m_random.NextFloat()) / static_cast<float>(count) * XM_2PI;
		const float flatSpeed = speed * m_random.NextRange(0.55f, 1.0f);
		const float startDistance = spread * m_random.NextRange(0.3f, 1.0f);
		// push（長さ 1 の向き）があれば、全部の破片にその向きの速さを足して、そちらへ寄せて飛ばす
		const Vec2 pushVelocity = push * (speed * DEBRIS_PUSH_RATIO);
		Debris piece;
		piece.position = XMFLOAT3(center.x + std::cos(angle) * startDistance, m_random.NextRange(0.2f, 0.6f), center.y + std::sin(angle) * startDistance);
		piece.velocity = XMFLOAT3(std::cos(angle) * flatSpeed + pushVelocity.x, speed * m_random.NextRange(0.7f, 1.3f), std::sin(angle) * flatSpeed + pushVelocity.y);
		piece.yawRad = m_random.NextRange(0.0f, XM_2PI);
		piece.pitchRad = m_random.NextRange(0.0f, XM_2PI);
		piece.yawSpeed = m_random.NextRange(-DEBRIS_MAX_SPIN, DEBRIS_MAX_SPIN);
		piece.pitchSpeed = m_random.NextRange(-DEBRIS_MAX_SPIN, DEBRIS_MAX_SPIN);
		piece.size = (isJelly ? JELLY_DEBRIS_SIZE : STONE_DEBRIS_SIZE) * m_random.NextRange(0.6f, 1.4f);
		piece.ageSec = 0.0f;
		// 毛のかたまり（ゼリーの破片と同じ作り）は空中ではじけて消える（短く）、石は地面に落ちて転がってから消える（長く）
		piece.lifeSec = isJelly ? m_random.NextRange(JELLY_DEBRIS_MIN_LIFE_SEC, JELLY_DEBRIS_MAX_LIFE_SEC) : m_random.NextRange(STONE_DEBRIS_MIN_LIFE_SEC, STONE_DEBRIS_MAX_LIFE_SEC);
		piece.color = color;
		if (isJelly)
		{
			// ゼリーは体の色を灰色へ寄せて暗くする（敵そのもの・敵の弾とまぎれない、「ちぎれた残り」の色）
			const float gray = (color.x + color.y + color.z) / 3.0f;
			piece.color = Scale(XMFLOAT3(gray + (color.x - gray) * JELLY_DEBRIS_SATURATION, gray + (color.y - gray) * JELLY_DEBRIS_SATURATION,
				gray + (color.z - gray) * JELLY_DEBRIS_SATURATION), JELLY_DEBRIS_SHADE);
		}
		piece.isJelly = isJelly;
		m_debris.push_back(piece);
	}
}

void GameView::EmitArcBurst(const Vec2& center, float height, const XMFLOAT3& color, int count, float speed, float lifeSec, float size)
{
	for (int i = 0; i < count; i++)
	{
		// 外へ、斜め上へ。重力を強めにして、放物線で落ちて地面ではねる（ふわふわ漂う光と見分けがつくように）
		const float angle = m_random.NextRange(0.0f, XM_2PI);
		const float flatSpeed = speed * m_random.NextRange(0.4f, 1.0f);
		const XMFLOAT3 velocity(std::cos(angle) * flatSpeed, speed * m_random.NextRange(0.3f, 0.9f), std::sin(angle) * flatSpeed);
		m_particles.EmitOne(ToWorld(center, height), velocity, color, lifeSec * m_random.NextRange(0.7f, 1.0f), size * m_random.NextRange(0.7f, 1.2f), 2.5f);
	}
}

void GameView::UpdateDelayedEffects(float deltaSec)
{
	m_secondsSinceBossBroken = std::min(m_secondsSinceBossBroken + deltaSec, NEVER_BROKEN_SEC);
	// 時間が来たものを出して、一覧から外す（出す処理の中で一覧が増えることは無いので、出してからまとめて消す）
	for (DelayedEffect& effect : m_delayedEffects)
	{
		effect.remainingSec -= deltaSec;
		if (effect.remainingSec <= 0.0f)
		{
			PlayDelayedEffect(effect);
		}
	}
	m_delayedEffects.erase(std::remove_if(m_delayedEffects.begin(), m_delayedEffects.end(),
		[](const DelayedEffect& effect) { return effect.remainingSec <= 0.0f; }), m_delayedEffects.end());
}

void GameView::PlayDelayedEffect(const DelayedEffect& effect)
{
	switch (effect.kind)
	{
	case DelayedEffectKind::BreakBurst:
		// 金の粒がはじける。よろめくボスと、足元の金の円（次にすることの目印）が見えるよう、数は控えめに（100 → 60）
		m_particles.EmitBurst(ToWorld(effect.position, 2.2f), Scale(RING_COLOR, 1.2f), BREAK_BURST_COUNT, 14.0f, 1.0f, 0.22f, m_random);
		EmitGroundRing(effect.position, 1.5f, 13.0f, Scale(RING_COLOR, 1.0f), 60, 0.8f, 0.18f);
		EmitFountain(effect.position, 2.0f, Scale(RING_COLOR, 1.1f), 30, 12.0f);
		break;
	case DelayedEffectKind::DefeatBurst:
		m_particles.EmitBurst(ToWorld(effect.position, 2.0f), XMFLOAT3(9.0f, 8.0f, 6.0f), 260, 15.0f, 1.5f, 0.24f, m_random);
		EmitGroundRing(effect.position, 2.0f, 15.0f, XMFLOAT3(9.0f, 8.0f, 6.0f), 120, 1.0f, 0.2f);
		break;
	case DelayedEffectKind::DefeatFountain:
		m_particles.EmitBurst(ToWorld(effect.position, 2.0f), Scale(RING_COLOR, 1.1f), 160, 10.0f, 1.2f, 0.2f, m_random);
		EmitFountain(effect.position, 2.0f, Scale(RING_COLOR, 1.2f), 120, 14.0f);
		break;
	case DelayedEffectKind::FusionGoldBurst:
		m_particles.EmitBurst(ToWorld(effect.position, 1.0f), Scale(FUSION_COLOR, 1.2f), 120, 14.0f, 1.1f, 0.24f, m_random);
		EmitGroundRing(effect.position, 0.6f, 12.0f, Scale(FUSION_COLOR, 1.0f), 90, 0.8f, 0.18f);
		EmitFountain(effect.position, 0.6f, Scale(FUSION_COLOR, 1.1f), 80, 12.0f);
		break;
	case DelayedEffectKind::EnemyBurst:
	{
		// つぶれきった敵が、はじける。① 白い芯（一瞬）→ ④ 敵の色のゼリーのかたまりと、しぶき（放物線で落ちる）→ ② 細い輪 → ③ すじ → ⑤ しみ
		// 数字は「明るさ・数・速さ m/秒・寿命 秒・大きさ m」。
		// 光の色は、体の色を何倍にもせず、鮮やかさを少し落としてから「いちばん強い成分 = 決めた明るさ」にそろえる（KillGlowColor）。
		// 何倍にもすると、焦げ茶の体は橙（= 敵の攻撃の色）に、石色の体は白い輪に見えた
		const float radius = effect.radius;
		// 大の段（よろい・置き物・串刺し）は、数・大きさ・速さを effect.scale 倍にする（小は 1 倍のまま）
		const float burstScale = effect.scale;
		const auto scaledCount = [burstScale](int count) { return static_cast<int>(static_cast<float>(count) * burstScale); };
		// 芯：体の中ほどの高さ（0.5 m）に、直径 2.2 m の十字の光を一瞬
		AddCore(effect.position, 0.5f, CORE_COLOR, 2.2f * burstScale, CORE_LIFE_SEC);
		// ゼリーのかたまり（光らない「物」。体の色そのまま）：体の半径の半分の所から、放物線に飛ばす。
		// 7 回目：大きく長く残ると、茶色い豆（弾）や増えたスライムに見えたので、小さく・少なく・短くした（14 個・0.19 m・7.0 m/秒 → 8 個・0.11 m・5.0 m/秒、寿命 0.25～0.35 秒）。
		// 手ごたえは量ではなく、つぶれる → ふくらむ → はじける動きと、1 回だけ速く広がる輪・すじで出す。
		// 9 回目：リングで倒したときは、リングが進んでいた向きへ寄せて飛ばす（「打ち抜いた」感じ）
		EmitDebris(effect.position, radius * 0.5f, effect.color, scaledCount(KILL_DEBRIS_COUNT), KILL_DEBRIS_SPEED * std::sqrt(burstScale), true, effect.direction);
		// 落ちるしぶき 36 粒（かたまりより速く遠くへ）と、まっすぐ飛ぶ速い火花 24 粒（はじけた勢い）
		// 光る部品（しぶき・火花・輪・すじ・床の光）は、種類によらず月明かりの青灰にする。体の色を光らせると、
		// 焦げ茶 → サーモンの橙（敵の攻撃の色）、石色 → 白に近いクリーム（当たった瞬間の芯の色）に見えた。敵の色は、光らないゼリーのかたまりと、しみで見せる
		EmitArcBurst(effect.position, 0.5f, Scale(KILL_LIGHT_COLOR, KILL_SPLASH_BRIGHTNESS), scaledCount(36), 8.5f * std::sqrt(burstScale), 0.6f, 0.16f);
		m_particles.EmitBurst(ToWorld(effect.position, 0.5f), Scale(KILL_LIGHT_COLOR, KILL_SPARK_BRIGHTNESS), scaledCount(24), 12.0f * std::sqrt(burstScale), 0.3f, 0.12f, m_random);
		// 輪とすじ（輪の 9 割の大きさ、輪より先に消える）と、しみ。
		// 10 回目：輪が 0.38 秒残ると、倒した後に灰白の輪が「まだ何かある」ように見えた。輪 0.38 → 0.22 秒・すじ 0.24 → 0.16 秒に短くする（大きさ・明るさは変えない）
		AddBlast(effect.position, radius * KILL_RING_RADIUS_RATIO * burstScale, Scale(KILL_LIGHT_COLOR, KILL_RING_BRIGHTNESS), KILL_RING_LIFE_SEC, BlastStyle::Ring);
		AddBlast(effect.position, radius * KILL_RING_RADIUS_RATIO * 0.9f * burstScale, Scale(KILL_LIGHT_COLOR, KILL_STREAK_BRIGHTNESS), KILL_STREAK_LIFE_SEC, BlastStyle::Streaks);
		AddBlast(effect.position, radius * KILL_STAIN_RADIUS_RATIO, KillGlowColor(effect.color, KILL_STAIN_BRIGHTNESS), KILL_STAIN_LIFE_SEC, BlastStyle::Stain);
		// 床を照らす光は、短く控えめに（強いと床に白い円盤ができる）。
		// 10 回目：小の段（小さい敵 1 体。burstScale = 1）では点光源を足さない（光る板だけ）。続けて倒すと、点光源が上限の 16 個を超えて、遠くの光が点いたり消えたりした
		if (burstScale > 1.0f)
		{
			AddFlash(effect.position, 0.9f, Scale(KILL_LIGHT_COLOR, KILL_FLASH_BRIGHTNESS), 4.0f * burstScale, 0.18f);
		}
		break;
	}
	case DelayedEffectKind::EchoRing:
		AddBlast(effect.position, effect.radius, effect.color, SHOCKWAVE_RING_LIFE_SEC * 1.2f, BlastStyle::Ring);
		break;
	case DelayedEffectKind::EchoDust:
		AddBlast(effect.position, effect.radius, Scale(DUST_COLOR, 0.8f), 1.0f, BlastStyle::Dust);
		break;
	}
}

float GameView::GetSecondsSinceBossBroken() const
{
	return m_secondsSinceBossBroken;
}

float GameView::GetPlayElapsedSec() const
{
	return m_playElapsedSec;
}

// カメラの報告で猫の高さを測るのと同じ線（足の先から耳の先まで）
float GameView::GetCatBodyBottomHeight()
{
	return CAT_HOVER_HEIGHT - CAT_SCALE * CAT_REPORT_BELOW;
}

float GameView::GetCatBodyTopHeight()
{
	return CAT_HOVER_HEIGHT + CAT_SCALE * CAT_REPORT_ABOVE;
}

void GameView::UpdateCamera(const Game& game, float deltaSec)
{
	const Vec2 position1 = game.GetPlayer(0).position;
	const Vec2 position2 = game.GetPlayer(1).position;
	const Vec2 middle = Vec2::Lerp(position1, position2, 0.5f);
	const Vec2 fromPlayer1ToPlayer2 = position2 - position1;

	if (!m_isCameraSnapped)
	{
		// 最初の1回は、追いかけずにその場へ置く（遠くから飛んでくるように見えるのを防ぐ）。回り込みも目標の角度にいきなり合わせる
		m_cameraTarget = middle;
		m_cameraYawVelocity = 0.0f;
		if (fromPlayer1ToPlayer2.Length() >= YAW_MIN_SEPARATION)
		{
			m_cameraYawRad = std::atan2(-fromPlayer1ToPlayer2.y, fromPlayer1ToPlayer2.x);
		}
	}
	else
	{
		UpdateCameraYaw(fromPlayer1ToPlayer2, deltaSec);
	}

	// 収めたい点（猫・近くの脅威）を集め、「画面の右」と「画面の上」の向きで、いちばん端の点を探す。
	// 「画面の上」は、地面の奥行きと高さを、見下ろす角度で 1 本の向きにまとめたもの（高い点は、奥にある点と同じく画面の上に映る）
	CollectFramePoints(game);
	const Vec2 right = GetScreenRight();
	const Vec2 forward = GetScreenForward();
	const float cosPitch = std::cos(CAMERA_PITCH_RAD);
	const float sinPitch = std::sin(CAMERA_PITCH_RAD);
	float minRight = 0.0f;
	float maxRight = 0.0f;
	float minUp = 0.0f;
	float maxUp = 0.0f;
	float softMaxUp = 0.0f;
	for (size_t i = 0; i < m_framePoints.size(); i++)
	{
		const XMFLOAT3& point = m_framePoints[i];
		const Vec2 offset = Vec2(point.x, point.z) - middle;
		const float alongRight = offset.Dot(right);
		const float alongUp = offset.Dot(forward) * sinPitch + point.y * cosPitch;
		if (i >= m_softFramePointStart)
		{
			softMaxUp = std::max(softMaxUp, alongUp);
			continue;
		}
		minRight = (i == 0) ? alongRight : std::min(minRight, alongRight);
		maxRight = (i == 0) ? alongRight : std::max(maxRight, alongRight);
		minUp = (i == 0) ? alongUp : std::min(minUp, alongUp);
		maxUp = (i == 0) ? alongUp : std::max(maxUp, alongUp);
	}

	// 注視点は、収めたい範囲のまん中（2 体のまん中ではなく）。脅威が片側にあれば、そちらへ少し寄せて、引きすぎずに収める。
	// 「なるべく収める点」が上にはみ出すなら、CAMERA_SOFT_MAX_SHIFT まで上へ振る
	const float softShift = std::clamp((softMaxUp - maxUp) * 0.5f, 0.0f, CAMERA_SOFT_MAX_SHIFT);
	const float centerUp = (minUp + maxUp) * 0.5f + softShift;
	// タイトル画面のカメラは、2 体のまん中を基準に置く決まり（猫の正面へ回り込む）なので、まん中のままにする
	const Vec2 framedTarget = middle + right * ((minRight + maxRight) * 0.5f) + forward * (centerUp / sinPitch);
	const Vec2 goalTarget = (m_cameraMode == CameraMode::Title) ? middle : framedTarget;

	// 注視点から見た各点が、画面の安全な枠に入る距離を求める。
	// カメラは注視点から視線の逆向きへ distance 下がった所にあるので、点の「カメラからの奥行き」は depth + distance、
	// 画面の横・縦の位置（right・up）は距離によらない。「横 ÷ 奥行き ≦ tan(画角の半分) × 横長の比 × 枠の割合」を distance について解く
	constexpr float ASPECT_RATIO = 16.0f / 9.0f;
	const float halfTan = std::tan(CAMERA_FOV_Y_RAD / 2.0f);
	const float sideLimit = halfTan * ASPECT_RATIO * (1.0f - CAMERA_SAFE_SIDE);
	const float topLimit = halfTan * (1.0f - CAMERA_SAFE_TOP);
	const float bottomLimit = halfTan * (1.0f - CAMERA_SAFE_BOTTOM);
	// 注視点を target に置いたときに、収めたい点が全部、安全な枠に入る距離を返す
	const auto solveDistance = [&](const Vec2& target)
	{
		// 「必ず収める点」だけで要る距離と、のしかかりの跳んだボス（m_softFramePointStart から後ろ）まで含めて要る距離を、別に求める
		float neededDistance = CAMERA_MIN_DISTANCE;
		float neededSoftDistance = CAMERA_MIN_DISTANCE;
		for (size_t i = 0; i < m_framePoints.size(); i++)
		{
			const XMFLOAT3& point = m_framePoints[i];
			float& needed = (i < m_softFramePointStart) ? neededDistance : neededSoftDistance;
			const Vec2 offset = Vec2(point.x, point.z) - target;
			const float alongRight = offset.Dot(right);
			const float alongForward = offset.Dot(forward);
			const float height = point.y - CAMERA_TARGET_HEIGHT;
			const float screenUp = alongForward * sinPitch + height * cosPitch;
			const float depth = alongForward * cosPitch - height * sinPitch;
			const float verticalLimit = (screenUp > 0.0f) ? topLimit : bottomLimit;
			needed = std::max(needed, std::abs(alongRight) / sideLimit - depth);
			needed = std::max(needed, std::abs(screenUp) / verticalLimit - depth);
		}

		// 跳んだボスのためには、上へ振ったうえで、引くのは CAMERA_SOFT_MAX_EXTRA_PULL までにする（頭まで全部収めようと引くと、猫が豆粒になる）
		neededDistance = std::max(neededDistance, std::min(neededSoftDistance, neededDistance + CAMERA_SOFT_MAX_EXTRA_PULL));
		return std::min(neededDistance, CAMERA_MAX_DISTANCE);
	};
	const float goalDistance = solveDistance(goalTarget);
	m_cameraGoalDistance = goalDistance;

	if (!m_isCameraSnapped)
	{
		m_cameraTarget = goalTarget;
		m_cameraDistance = goalDistance;
		m_cameraDistanceSpeed = 0.0f;
		m_isCameraSnapped = true;
		return;
	}

	// 注視点は、残りの距離の一定の割合ずつ近づく。フレームの長さが変わっても、同じ速さで追いつくようにしてある
	const float blend = 1.0f - std::exp(-CAMERA_FOLLOW_SPEED * deltaSec);
	m_cameraTarget = Vec2::Lerp(m_cameraTarget, goalTarget, blend);

	// 注視点は目標より遅れて動くので、目標の注視点で解いた距離だけだと、追いつくまでの間、収めたい点が枠の外へ出る
	// （猫が速く横へ動いたとき・脅威が片側に急に出たとき）。今の注視点で解いた距離と比べて、大きいほうへ向かう
	// ただし、目標の距離より CAMERA_MAX_LAG_PULL より多くは引かない。猫が横へ動き続けると、遅れた注視点のぶんだけ引き続け、
	// 止まるとゆっくり寄るので、動きに合わせて寄り・引きを繰り返して見えた（撮影の記録で、目標 11.5 m に対して 14.5 m まで引いていた）
	const float liveDistance = std::max(goalDistance, std::min(solveDistance(m_cameraTarget), goalDistance + CAMERA_MAX_LAG_PULL));

	// 距離は、臨界減衰のばねで動かす（動き始めと止まり際がなめらかで、目標が小刻みに動いても画面が震えない）。
	// 引くときは硬いばね（早く危ないものを見せる）、寄るときは柔らかいばね（ゆっくり寄る）。
	// フレームが大きく飛んだときは、ばねが暴れないよう 1 回を YAW_MAX_STEP_SEC までに小分けにして、飛んだ時間ぶんを全部進める
	// （前は 1 回ぶんだけ進めて残りを捨てていたので、fps が落ちたときほど「危ないものを見せるために引く」動きが遅れた）
	float remainingSec = std::min(deltaSec, CAMERA_MAX_CATCH_UP_SEC);
	while (remainingSec > 0.0f)
	{
		const float stepSec = std::min(remainingSec, YAW_MAX_STEP_SEC);
		const float spring = (liveDistance > m_cameraDistance) ? CAMERA_ZOOM_OUT_SPRING : CAMERA_ZOOM_IN_SPRING;
		const float damping = 2.0f * std::sqrt(spring);
		const float acceleration = spring * (liveDistance - m_cameraDistance) - damping * m_cameraDistanceSpeed;
		m_cameraDistanceSpeed += acceleration * stepSec;
		m_cameraDistance = std::clamp(m_cameraDistance + m_cameraDistanceSpeed * stepSec, CAMERA_MIN_DISTANCE, CAMERA_MAX_DISTANCE);
		remainingSec -= stepSec;
	}
}

void GameView::CollectFramePoints(const Game& game)
{
	m_framePoints.clear();

	// 猫 2 体（合体中は 1P の位置に 1 体）。足元の四方に余白をとった点と、羽の先の高さの点
	const int catCount = game.IsFused() ? 1 : Game::PLAYER_COUNT;
	const Vec2 right = GetScreenRight();
	const Vec2 forward = GetScreenForward();
	for (int i = 0; i < catCount; i++)
	{
		const Vec2 position = game.GetPlayer(i).position;
		const Vec2 sideOffset = right * CAMERA_CAT_MARGIN;
		const Vec2 depthOffset = forward * CAMERA_CAT_MARGIN;
		m_framePoints.push_back(ToWorld(position + sideOffset, 0.0f));
		m_framePoints.push_back(ToWorld(position - sideOffset, 0.0f));
		m_framePoints.push_back(ToWorld(position + depthOffset, CAMERA_CAT_TOP_HEIGHT));
		m_framePoints.push_back(ToWorld(position - depthOffset, 0.0f));
	}

	// 雑魚の敵。体の左右と、奥・手前の端。弾を撃つ敵は遠くから撃つので、広めの範囲まで収める
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying() || enemy.IsGone())
		{
			continue;
		}
		const EnemyKind kind = enemy.GetKind();
		const bool isShooter = (kind == EnemyKind::Ranged || kind == EnemyKind::Turret);
		const float nearDistance = isShooter ? THREAT_SHOOTER_NEAR : THREAT_MELEE_NEAR;
		const float farDistance = isShooter ? THREAT_SHOOTER_FAR : THREAT_MELEE_FAR;
		const float radius = enemy.GetSpec().radius;
		const Vec2 position = enemy.GetPosition();
		AddThreatPoint(game, ToWorld(position + right * radius, 0.0f), nearDistance, farDistance);
		AddThreatPoint(game, ToWorld(position - right * radius, 0.0f), nearDistance, farDistance);
		AddThreatPoint(game, ToWorld(position + forward * radius, radius * 2.0f), nearDistance, farDistance);
		AddThreatPoint(game, ToWorld(position - forward * radius, 0.0f), nearDistance, farDistance);
	}

	// 敵の弾
	for (const Bullet& bullet : game.GetBullets())
	{
		if (bullet.isEnemyBullet)
		{
			AddThreatPoint(game, ToWorld(bullet.position, 0.5f), THREAT_BULLET_NEAR, THREAT_BULLET_FAR);
		}
	}

	// 雑魚の範囲攻撃の予告。円の四方の端
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		const Vec2 offsets[] = { right * warning.radius, right * -warning.radius, forward * warning.radius, forward * -warning.radius };
		for (const Vec2& offset : offsets)
		{
			AddThreatPoint(game, ToWorld(warning.center + offset, 0.0f), THREAT_AOE_NEAR, THREAT_AOE_FAR);
		}
	}

	// ボス。体はいつも収める（いちばんの脅威なので）。のしかかりの予備動作に入ったら、跳んだ時の高さまで収める
	const Enemy* bossEnemy = game.GetBossEnemy();
	if (bossEnemy != nullptr)
	{
		const Boss& boss = game.GetBoss();
		const Vec2 position = bossEnemy->GetPosition();
		m_framePoints.push_back(ToWorld(position + right * Boss::BODY_RADIUS, 0.0f));
		m_framePoints.push_back(ToWorld(position - right * Boss::BODY_RADIUS, 0.0f));
		m_framePoints.push_back(ToWorld(position - forward * Boss::BODY_RADIUS, 0.0f));
		m_framePoints.push_back(ToWorld(position, BOSS_TOP_HEIGHT));

		// 出ている予告。形ごとに端の点をとる。大きすぎる予告は、中心から BOSS_ZONE_FRAME_LIMIT までに切る
		for (const BossZone& zone : boss.GetZones())
		{
			if (zone.elapsedSec < 0.0f)
			{
				continue;
			}
			const float reach = std::min(zone.radius, BOSS_ZONE_FRAME_LIMIT);
			switch (zone.shape)
			{
			case ZoneShape::Circle:
			case ZoneShape::Donut:
			{
				const Vec2 offsets[] = { right * reach, right * -reach, forward * reach, forward * -reach };
				for (const Vec2& offset : offsets)
				{
					AddThreatPoint(game, ToWorld(zone.center + offset, 0.0f), THREAT_BOSS_ZONE_NEAR, THREAT_BOSS_ZONE_FAR);
				}
				// 輪は、内側の安全な円の端も必ず収める（逃げ込む先なので）
				if (zone.shape == ZoneShape::Donut)
				{
					const float inner = zone.innerRadius;
					const Vec2 innerOffsets[] = { right * inner, right * -inner, forward * inner, forward * -inner };
					for (const Vec2& offset : innerOffsets)
					{
						m_framePoints.push_back(ToWorld(zone.center + offset, 0.0f));
					}
				}
				break;
			}
			case ZoneShape::Sector:
			{
				// 扇の要と、両端・まん中の先
				const float baseAngle = std::atan2(zone.direction.y, zone.direction.x);
				const float angles[] = { baseAngle - zone.halfAngleRad, baseAngle, baseAngle + zone.halfAngleRad };
				AddThreatPoint(game, ToWorld(zone.center, 0.0f), THREAT_BOSS_ZONE_NEAR, THREAT_BOSS_ZONE_FAR);
				for (float angle : angles)
				{
					const Vec2 tip = zone.center + Vec2(std::cos(angle), std::sin(angle)) * reach;
					AddThreatPoint(game, ToWorld(tip, 0.0f), THREAT_BOSS_ZONE_NEAR, THREAT_BOSS_ZONE_FAR);
				}
				break;
			}
			case ZoneShape::Rect:
			{
				// 長方形の四隅
				const Vec2 side(-zone.direction.y, zone.direction.x);
				const Vec2 tip = zone.center + zone.direction * reach;
				const Vec2 corners[] = { zone.center + side * zone.halfWidth, zone.center - side * zone.halfWidth, tip + side * zone.halfWidth, tip - side * zone.halfWidth };
				for (const Vec2& corner : corners)
				{
					AddThreatPoint(game, ToWorld(corner, 0.0f), THREAT_BOSS_ZONE_NEAR, THREAT_BOSS_ZONE_FAR);
				}
				break;
			}
			}
		}
	}

	// ここから後ろは「なるべく収める点」。のしかかりの予備動作に入ったら、跳んだボスの高さの点を足す（上へ振って、少しだけ引く）
	m_softFramePointStart = m_framePoints.size();
	if (bossEnemy != nullptr)
	{
		const Boss& boss = game.GetBoss();
		if (boss.GetState() == BossState::Casting && boss.GetAttack() == BossAttack::BodySlam)
		{
			m_framePoints.push_back(ToWorld(bossEnemy->GetPosition(), BOSS_SLAM_FRAME_HEIGHT));
		}
	}
}

void GameView::AddThreatPoint(const Game& game, const XMFLOAT3& point, float nearDistance, float farDistance)
{
	// いちばん近い猫を探す
	const Vec2 flat(point.x, point.z);
	const int catCount = game.IsFused() ? 1 : Game::PLAYER_COUNT;
	Vec2 nearestCat = game.GetPlayer(0).position;
	for (int i = 1; i < catCount; i++)
	{
		const Vec2 position = game.GetPlayer(i).position;
		if ((position - flat).Length() < (nearestCat - flat).Length())
		{
			nearestCat = position;
		}
	}

	// 近いほど 1、遠いほど 0。間は Ease でなめらかにつなぐ（敵が範囲を出入りしても、カメラが急に動かないように）
	const float distance = (flat - nearestCat).Length();
	const float weight = 1.0f - Ease((distance - nearDistance) / (farDistance - nearDistance));
	if (weight <= 0.0f)
	{
		return;
	}
	const Vec2 pulled = nearestCat + (flat - nearestCat) * weight;
	m_framePoints.push_back(XMFLOAT3(pulled.x, point.y * weight, pulled.y));
}

// 1P が画面の左、2P が画面の右に見える側へ、カメラをばねで回り込ませる。
// 左右が入れ替わると「左手の猫が右にいる」状態になって操作しにくいので、いつも同じ並びに見えるようにする。
// 考え方は就職作品の FollowCamera と同じ（2体を結ぶ線から目標の角度を出し、臨界減衰のばねで追う）
void GameView::UpdateCameraYaw(const Vec2& fromPlayer1ToPlayer2, float deltaSec)
{
	// 重なっていると線の向きが決まらず、角度が飛ぶ。今の角度を保つ
	const float separation = fromPlayer1ToPlayer2.Length();
	if (separation < YAW_MIN_SEPARATION)
	{
		m_cameraYawVelocity = 0.0f;
		return;
	}

	// 目標の角度：2体を結ぶ線が「画面の右」になる角度
	const float targetYaw = std::atan2(-fromPlayer1ToPlayer2.y, fromPlayer1ToPlayer2.x);

	// 角度は1周でつながっているので、差を -180～180 度に畳んで「近いほうの回り方」を選ぶ
	float difference = targetYaw - m_cameraYawRad;
	while (difference > XM_PI) { difference -= XM_2PI; }
	while (difference < -XM_PI) { difference += XM_2PI; }

	// 2体が近いほど、ばねを弱くしてゆっくり回す
	const float closeness = std::clamp(separation / YAW_FULL_SPEED_SEPARATION, 0.0f, 1.0f);
	const float spring = YAW_SPRING * std::max(closeness * closeness, YAW_MIN_SPEED_RATIO);

	// 離れているほど強く引かれ、速く回っているほど強く止められる。減衰を 2√(ばね) にすると、行き過ぎずに最速で着く
	const float damping = 2.0f * std::sqrt(spring);

	// フレームが大きく飛んだときは、ばねが暴れないよう小分けにして、飛んだ時間ぶんを全部進める（距離のばねと同じ）
	float remainingSec = std::min(deltaSec, CAMERA_MAX_CATCH_UP_SEC);
	while (remainingSec > 0.0f)
	{
		const float stepSec = std::min(remainingSec, YAW_MAX_STEP_SEC);
		const float acceleration = spring * difference - damping * m_cameraYawVelocity;
		m_cameraYawVelocity += acceleration * stepSec;
		const float turnedRad = m_cameraYawVelocity * stepSec;
		m_cameraYawRad += turnedRad;
		difference -= turnedRad;
		remainingSec -= stepSec;
	}
}

void GameView::StartEnemyIntroduction(EnemyKind kind, const Vec2& position, float radius)
{
	const int kindIndex = static_cast<int>(kind);
	if (kindIndex < 0 || kindIndex >= INTRODUCED_KIND_COUNT || m_isKindIntroduced[kindIndex] || m_cutscene.isActive)
	{
		return;
	}
	m_isKindIntroduced[kindIndex] = true;

	m_cutscene = Cutscene();
	m_cutscene.isActive = true;
	m_cutscene.pausesGame = true;
	m_cutscene.focus = position;
	m_cutscene.focusHeight = radius;
	m_cutscene.distance = CUTSCENE_ENEMY_DISTANCE;
	m_cutscene.durationSec = CUTSCENE_IN_SEC + CUTSCENE_HOLD_SEC + CUTSCENE_OUT_SEC;
	m_cutscene.captionKind = kindIndex;
}

void GameView::UpdateCutscene(const Game& game, float deltaSec)
{
	if (!m_cutscene.isActive)
	{
		return;
	}

	// ゲームが止まっている間も、カメラは本当の時間で動かす
	m_cutscene.elapsedSec += deltaSec;
	if (m_cutscene.followsPlayer)
	{
		m_cutscene.focus = game.GetPlayer(0).position;
	}
	if (m_cutscene.followsBoss)
	{
		const Enemy* bossEnemy = game.GetBossEnemy();
		if (bossEnemy != nullptr)
		{
			m_cutscene.focus = bossEnemy->GetPosition();
		}

		// 落ちてくる間は、見る高さをボスの高さの半分くらいまで上げて、空から来るのが画面に入るようにする。
		// 着地に合わせて、見る高さも地面近くまで下りてくる
		const float fallHeight = std::min(BossView::GetIntroFallHeight(game.GetBoss()), CUTSCENE_MAX_LOOK_UP_HEIGHT);
		m_cutscene.focusHeight = CUTSCENE_BOSS_HEIGHT + fallHeight * 0.5f;
	}

	// 終わったら片づける。遊んでいる最中でなくなったとき（ゲームオーバーなど）も、そこでやめる
	if (m_cutscene.elapsedSec >= m_cutscene.durationSec || game.GetState() != GameState::Playing)
	{
		m_cutscene.isActive = false;
	}
}

float GameView::GetGameTimeScale() const
{
	// 大きな敵を倒した・串刺し・ボスを止めた/倒したときだけ、止まりが明けた後に 1 より小さくなり、なめらかに 1 へ戻る（ImpactEffects が決める）
	return m_impact.GetGameTimeScale();
}

bool GameView::IsFreezingGame() const
{
	if (m_impact.IsFreezingGame())
	{
		return true;
	}

	// 敵の紹介は、カメラが寄りきっている間だけ止める。
	// 寄っていく間は止めない（止めると、敵が地面からふくらんで出てくる動きまで止まって、何もいない所を映してしまう）
	const bool isHolding = (m_cutscene.elapsedSec >= CUTSCENE_IN_SEC && m_cutscene.elapsedSec < m_cutscene.durationSec - CUTSCENE_OUT_SEC);
	return m_cutscene.isActive && m_cutscene.pausesGame && isHolding;
}

const ImpactEffects& GameView::GetImpact() const
{
	return m_impact;
}

float GameView::GetCutsceneAmount() const
{
	if (!m_cutscene.isActive)
	{
		return 0.0f;
	}

	// 寄っていく（0→1）と、戻っていく（1→0）を掛け合わせる。どちらもなめらかなカーブにして、急に動いて酔わないようにする
	const float goingIn = Ease(m_cutscene.elapsedSec / CUTSCENE_IN_SEC);
	const float goingOut = 1.0f - Ease((m_cutscene.elapsedSec - (m_cutscene.durationSec - CUTSCENE_OUT_SEC)) / CUTSCENE_OUT_SEC);
	return goingIn * goingOut;
}

int GameView::GetCutsceneCaptionKind() const
{
	return m_cutscene.isActive ? m_cutscene.captionKind : NO_CAPTION;
}

void GameView::SnapCamera()
{
	m_isCameraSnapped = false;
}

std::string GameView::GetCameraReport(const Game& game, const Camera& camera, int screenHeight) const
{
	const XMMATRIX viewProjection = camera.GetViewMatrix() * camera.GetUnjitteredProjectionMatrix();

	// 3D の点を、画面の位置（-1～1。上が +）にする。カメラの後ろにある点は、画面の外として扱う
	auto project = [&viewProjection](const XMFLOAT3& point, XMFLOAT2& screen)
	{
		const XMVECTOR clip = XMVector4Transform(XMVectorSet(point.x, point.y, point.z, 1.0f), viewProjection);
		const float w = XMVectorGetW(clip);
		if (w <= 0.0f)
		{
			return false;
		}
		screen = XMFLOAT2(XMVectorGetX(clip) / w, XMVectorGetY(clip) / w);
		return true;
	};
	auto isOnScreen = [&project](const XMFLOAT3& point)
	{
		XMFLOAT2 screen;
		return project(point, screen) && std::abs(screen.x) <= 1.0f && std::abs(screen.y) <= 1.0f;
	};

	// 猫の画面上の高さ：体の下の端から羽の先までの縦の線を映したときの長さ（ピクセル）。2 体の大きいほう
	float catPixels = 0.0f;
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		const Vec2 position = game.GetPlayer(i).position;
		XMFLOAT2 bottom;
		XMFLOAT2 top;
		if (project(ToWorld(position, CAT_HOVER_HEIGHT - CAT_SCALE * CAT_REPORT_BELOW), bottom)
			&& project(ToWorld(position, CAT_HOVER_HEIGHT + CAT_SCALE * CAT_REPORT_ABOVE), top))
		{
			catPixels = std::max(catPixels, (top.y - bottom.y) * 0.5f * static_cast<float>(screenHeight));
		}
	}

	int enemyOutside = 0;
	int enemyCount = 0;
	std::ostringstream outsideDistances;
	outsideDistances.setf(std::ios::fixed);
	outsideDistances.precision(1);
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.IsDying() || enemy.IsGone())
		{
			continue;
		}
		enemyCount++;
		if (!isOnScreen(ToWorld(enemy.GetPosition(), 0.3f)))
		{
			enemyOutside++;
			// 画面の外の敵が、近いほうの猫からどれだけ離れているか（遠い敵は、外にいてよい）
			const float toCat1 = (enemy.GetPosition() - game.GetPlayer(0).position).Length();
			const float toCat2 = (enemy.GetPosition() - game.GetPlayer(1).position).Length();
			outsideDistances << " " << std::min(toCat1, toCat2);
		}
	}
	int bulletOutside = 0;
	for (const Bullet& bullet : game.GetBullets())
	{
		if (bullet.isEnemyBullet && !isOnScreen(ToWorld(bullet.position, 0.5f)))
		{
			bulletOutside++;
		}
	}
	int aoeOutside = 0;
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		aoeOutside += isOnScreen(ToWorld(warning.center, 0.0f)) ? 0 : 1;
	}
	const Enemy* bossEnemy = game.GetBossEnemy();
	const char* bossText = (bossEnemy == nullptr) ? "none" : (isOnScreen(ToWorld(bossEnemy->GetPosition(), 1.0f)) ? "in" : "OUT");

	const XMFLOAT3 position = camera.GetPosition();
	const XMFLOAT3 target = camera.GetTarget();
	std::ostringstream text;
	text.setf(std::ios::fixed);
	text.precision(2);
	text << "camera pos (" << position.x << ", " << position.y << ", " << position.z << ")"
		<< " target (" << target.x << ", " << target.y << ", " << target.z << ")"
		<< " distance " << m_cameraDistance << " (goal " << m_cameraGoalDistance << ")"
		<< " catPx " << catPixels
		<< " enemiesOut " << enemyOutside << "/" << enemyCount << " (m from cat:" << outsideDistances.str() << ")"
		<< " enemyBulletsOut " << bulletOutside
		<< " aoeOut " << aoeOutside
		<< " boss " << bossText;
	// 手ごたえの数字（止まった絵では分からないので、撮った時刻の値を出す）：ゆれの強さ・画面のずれ（m）・ルールの時間の速さ・止まりの残り（秒）
	const XMFLOAT2 shakeOffset = m_impact.GetShakeOffset();
	text.precision(3);
	text << " shake " << m_impact.GetShakeTrauma()
		<< " offset " << std::sqrt(shakeOffset.x * shakeOffset.x + shakeOffset.y * shakeOffset.y)
		<< " timeScale " << GetGameTimeScale()
		<< " hitStop " << m_impact.GetHitStopRemainingSec();
	return text.str();
}

Vec2 GameView::GetScreenRight() const
{
	return Vec2(std::cos(m_cameraYawRad), -std::sin(m_cameraYawRad));
}

Vec2 GameView::GetScreenForward() const
{
	return Vec2(std::sin(m_cameraYawRad), std::cos(m_cameraYawRad));
}

void GameView::HandleEvents(const Game& game)
{
	// 同じフレームの串刺し（MultiKill）の、いちばん大きい数（倒したときの段を決めるのに使う。ImpactEffects と同じ決め方）
	int frameMultiKill = 0;
	for (const GameEvent& event : game.GetEvents())
	{
		if (event.kind == GameEventKind::MultiKill)
		{
			frameMultiKill = std::max(frameMultiKill, event.value);
		}
	}

	for (const GameEvent& event : game.GetEvents())
	{
		switch (event.kind)
		{
		case GameEventKind::RingHit:
		{
			// いちばん気持ちよくしたい瞬間。十字の光（芯）は ImpactEffects が出す。ここでは、尾を引いて外へ飛ぶ金の火花と、短いすじだけ。
			// 地面には何も塗らない（リングは何度も当たるので、塗ると画面が金色の水たまりになる）
			// 明るさは、金に見える所まで抑える（前は火花 0.9・0.8 倍、すじ 0.5 倍、床の光 1 倍で、白黄色の光が白猫をおおっていた）
			// 粒は少なく・大きく・短く（数 20 → 10、大きさ 0.12 → 0.18 m、寿命 0.32 → 0.2 秒）。小さい粒が遅くなるまで残ると、尾の無い 2～3 ピクセルの点になり、
			// 白く飽和した「白い四角のちらばり」に見えた。速いうちに消えれば、進む向きに尾を引いた金の火花として見える
			// タイミング打ちで強くなった片道の命中は、火花の数・すじ・床の光を大きくする（強くなったのが手ごたえで分かるように）
			const float hitScale = game.IsRingBoosted() ? BOOSTED_HIT_SCALE : 1.0f;
			m_particles.EmitBurst(ToWorld(event.position, RING_HIT_SPARK_HEIGHT), Scale(RING_COLOR, RING_HIT_SPARK_BRIGHTNESS),
				static_cast<int>(static_cast<float>(RING_HIT_SPARK_COUNT) * hitScale), RING_HIT_SPARK_SPEED * std::sqrt(hitScale), RING_HIT_SPARK_LIFE_SEC, RING_HIT_SPARK_SIZE, m_random);
			EmitArcBurst(event.position, RING_HIT_SPARK_HEIGHT, Scale(RING_COLOR, RING_HIT_SPARK_BRIGHTNESS), static_cast<int>(static_cast<float>(RING_HIT_ARC_COUNT) * hitScale),
				RING_HIT_ARC_SPEED, RING_HIT_ARC_LIFE_SEC, RING_HIT_ARC_SIZE);
			AddBlast(event.position, RING_HIT_STREAK_RADIUS * hitScale, Scale(RING_COLOR, RING_HIT_STREAK_BRIGHTNESS), RING_HIT_STREAK_LIFE_SEC, BlastStyle::Streaks);
			AddFlash(event.position, RING_HIT_FLASH_HEIGHT, Scale(RING_COLOR, RING_HIT_FLASH_BRIGHTNESS), RING_HIT_FLASH_RADIUS * hitScale, RING_HIT_FLASH_LIFE_SEC);
			// 9 回目：当たった向き（リングが進んでいた向き）へ、速い金の火花を扇に飛ばす（全方向の火花だけだと「打ち抜いた」向きが読めなかった）
			const Vec2 ringDirection = FindRingDirection(game, event.position);
			if (ringDirection.LengthSquared() > 0.0f)
			{
				const int count = static_cast<int>(static_cast<float>(RING_HIT_DIRECTED_COUNT) * hitScale);
				for (int i = 0; i < count; i++)
				{
					const float spread = m_random.NextRange(-RING_HIT_DIRECTED_SPREAD, RING_HIT_DIRECTED_SPREAD);
					const float cosSpread = std::cos(spread);
					const float sinSpread = std::sin(spread);
					const Vec2 direction(ringDirection.x * cosSpread - ringDirection.y * sinSpread, ringDirection.x * sinSpread + ringDirection.y * cosSpread);
					const float speed = RING_HIT_DIRECTED_SPEED * m_random.NextRange(0.6f, 1.0f);
					m_particles.EmitOne(ToWorld(event.position, RING_HIT_SPARK_HEIGHT), XMFLOAT3(direction.x * speed, m_random.NextRange(0.5f, 2.5f), direction.y * speed),
						Scale(RING_COLOR, RING_HIT_SPARK_BRIGHTNESS), RING_HIT_SPARK_LIFE_SEC * m_random.NextRange(0.8f, 1.2f), RING_HIT_SPARK_SIZE, 1.5f);
				}
			}
			break;
		}
		case GameEventKind::LevelUp:
		{
			// 9 回目：レベルが上がった瞬間（選ぶ画面に入る直前）、2 体の足元から金の光の柱（真上へ噴き上がる粒）と、短い金の光。
			// 地面に残る輪は足さない（一瞬で消える光と粒だけ）
			const int catCount = game.IsFused() ? 1 : Game::PLAYER_COUNT;
			for (int i = 0; i < catCount; i++)
			{
				const Vec2 catPosition = game.GetPlayer(i).position;
				EmitFountain(catPosition, 0.2f, Scale(RING_COLOR, LEVEL_UP_PILLAR_BRIGHTNESS), LEVEL_UP_PILLAR_COUNT, LEVEL_UP_PILLAR_SPEED);
				EmitRisingSparks(catPosition, 0.5f, Scale(RING_COLOR, LEVEL_UP_PILLAR_BRIGHTNESS), LEVEL_UP_PILLAR_COUNT / 2, 0.12f);
				AddFlash(catPosition, 1.5f, Scale(RING_COLOR, 0.8f), 4.0f, 0.35f);
			}
			break;
		}
		case GameEventKind::TimingHit:
		{
			// タイミング打ちが決まった：その猫の足元から、その猫の色の短い輪と、金の火花（強くなったリングの色）。猫は小さくはねる。
			// 外したとき・押さなかったときは何も出さない（罰の演出はしない）
			const int cat = std::clamp(event.value, 0, Game::PLAYER_COUNT - 1);
			const XMFLOAT3 catColor = (cat == 0) ? BLACK_CAT_MARKER_COLOR : CAT_PALETTES[cat].light;
			const Vec2 catPosition = game.GetPlayer(cat).position;
			AddBlast(catPosition, TIMING_RING_RADIUS, Scale(catColor, TIMING_RING_BRIGHTNESS), TIMING_RING_LIFE_SEC, BlastStyle::Ring);
			m_particles.EmitBurst(ToWorld(catPosition, CAT_HOVER_HEIGHT), Scale(RING_COLOR, RING_HIT_SPARK_BRIGHTNESS), TIMING_SPARK_COUNT,
				TIMING_SPARK_SPEED, TIMING_SPARK_LIFE_SEC, TIMING_SPARK_SIZE, m_random);
			EmitGroundRing(catPosition, 0.5f, TIMING_RING_RADIUS * 3.0f, Scale(catColor, 0.45f), 18, 0.3f, 0.10f);
			AddFlash(catPosition, 1.0f, Scale(RING_COLOR, 0.4f), 3.0f, 0.15f);
			m_timingHopSec[cat] = 0.0f;
			break;
		}
		case GameEventKind::BulletHit:
		{
			// 結びの糸で切った（2 体を結ぶ線が、敵を横切った）：線と同じ向きの、短い金の切り傷の光と、金の火花を少し。
			// 弾は飛んでいないので、弾の撃ち手の色の火花は出さない（数字は ImpactEffects がいつもどおり出す）
			if (event.detail == DamageSource::THREAD)
			{
				const Vec2 line = game.GetPlayer(1).position - game.GetPlayer(0).position;
				const Vec2 direction = (line.LengthSquared() > 0.0f) ? line.Normalized() : GetScreenRight();
				m_slashes.push_back({ event.position, direction, 0.0f });
				m_particles.EmitBurst(ToWorld(event.position, RING_HEIGHT), Scale(RING_COLOR, RING_HIT_SPARK_BRIGHTNESS), SLASH_SPARK_COUNT,
					RING_HIT_SPARK_SPEED * 0.7f, RING_HIT_SPARK_LIFE_SEC, RING_HIT_SPARK_SIZE * 0.8f, m_random);
				break;
			}
			// 当たった弾の撃ち手の色（前のフレームの弾のうち、いちばん近いもの）。分からなければ、近いほうの猫の色
			int owner = -1;
			float bestDistance = BULLET_HIT_MATCH_DISTANCE;
			for (const BulletTrack& track : m_bulletTracks)
			{
				const float distance = Vec2::Distance(track.position, event.position);
				if (distance < bestDistance)
				{
					bestDistance = distance;
					owner = track.owner;
				}
			}
			if (owner < 0)
			{
				owner = game.IsFused() ? FUSED_OWNER : FindNearestPlayer(game, event.position);
			}
			// 当たった所に、撃ち手の色の小さな火花（数 10・速さ 7 m/秒・寿命 0.25 秒・大きさ 0.1 m。弾は続けて当たるので、小さく短く）
			m_particles.EmitBurst(ToWorld(event.position, 0.7f), OwnerColor(owner, BULLET_HIT_LIGHT_SCALE), 10, 7.0f, 0.25f, 0.10f, m_random);
			break;
		}
		case GameEventKind::EnemyKilled:
		{
			// 倒した瞬間：体が白く光り、止まっている間は白いままふくらんで震える（ため。AddEnemies）。
			// 止まりが明けた瞬間（ImpactEffects が決めた実際の止まりの残り）に、敵の色ではじけさせる。大の段は、破片・粒・輪を大きく多く
			XMFLOAT3 bodyColor = EnemyColor(EnemyKind::Basic);
			for (const Enemy& enemy : game.GetEnemies())
			{
				if (enemy.IsDying() && Vec2::Distance(enemy.GetPosition(), event.position) < 0.01f)
				{
					bodyColor = EnemyColor(enemy.GetKind());
				}
			}
			const KillTier tier = ImpactEffects::ClassifyKill(game, event, frameMultiKill);
			const float burstSec = std::max(m_impact.GetHitStopRemainingSec(), ImpactEffects::KILL_MIN_BURST_DELAY_SEC);
			DelayedEffect burst = { DelayedEffectKind::EnemyBurst, event.position, burstSec, bodyColor, event.radius };
			burst.scale = (tier == KillTier::Big) ? BIG_KILL_BURST_SCALE * (1.0f + 0.15f * static_cast<float>(std::max(frameMultiKill - 2, 0))) : 1.0f;
			// 破片は、リングが進んでいた向きへ飛ばす（「打ち抜いた」感じ）。リングで倒したときだけ
			burst.direction = FindRingDirection(game, event.position);
			m_delayedEffects.push_back(burst);
			m_killSquashes.push_back({ event.position, 0.0f, burstSec });
			break;
		}
		case GameEventKind::PlayerHurt:
			// 食らった猫のまわりに、赤い粒と、赤い細い輪と、赤い光（足元を赤い円盤で塗らない。自分の位置を見失わないように）
			m_particles.EmitBurst(ToWorld(event.position, 0.8f), XMFLOAT3(9.0f, 0.8f, 0.5f), 50, 9.0f, 0.5f, 0.16f, m_random);
			EmitArcBurst(event.position, 0.8f, XMFLOAT3(8.0f, 0.7f, 0.4f), 14, 6.0f, 0.5f, 0.12f);
			AddBlast(event.position, 2.2f, XMFLOAT3(6.0f, 0.6f, 0.35f), 0.32f, BlastStyle::Ring);
			AddFlash(event.position, 1.0f, XMFLOAT3(16.0f, 2.0f, 1.2f), 5.0f, 0.25f);
			// 2 体が同時に食らった（HP が 2 回分減った）ときは、2 体ともをのけぞらせ、もう 1 体のまわりにも同じ赤い粒と輪を出す
			if (ImpactEffects::IsDoubleHurtEvent(game, event))
			{
				m_doubleHurtGameSec = game.GetElapsedSec();
				for (int i = 0; i < Game::PLAYER_COUNT; i++)
				{
					const Vec2 catPosition = game.GetPlayer(i).position;
					if (Vec2::Distance(catPosition, event.position) > Game::PLAYER_RADIUS)
					{
						m_particles.EmitBurst(ToWorld(catPosition, 0.8f), XMFLOAT3(9.0f, 0.8f, 0.5f), 50, 9.0f, 0.5f, 0.16f, m_random);
						AddBlast(catPosition, 2.2f, XMFLOAT3(6.0f, 0.6f, 0.35f), 0.32f, BlastStyle::Ring);
					}
				}
			}
			break;
		case GameEventKind::EnemySpawned:
		{
			// 出てくる場所に、細い破線の輪（月明かりの色。赤橙でも金でもない）が回りながら縮み、うすい粒が立ち昇る。
			// 攻撃の予告（赤橙・面を塗る・満ちていく・太い外枠）と、形でも色でも別物にする。明るさも予告より下。
			// （前は敵の体の色の輪だったので、赤い敵・黄色い敵では「攻撃の予告」や「金色＝強化」に見えた）
			const EnemyKind kind = static_cast<EnemyKind>(event.value);
			const XMFLOAT3 bodyColor = EnemyColor(kind);
			const float gray = (bodyColor.x + bodyColor.y + bodyColor.z) / 3.0f;
			const XMFLOAT3 mutedBody(gray + (bodyColor.x - gray) * SPAWN_MOTE_SATURATION, gray + (bodyColor.y - gray) * SPAWN_MOTE_SATURATION,
				gray + (bodyColor.z - gray) * SPAWN_MOTE_SATURATION);
			// 10 回目：月明かりの青灰の破線の輪は、絵では「何か分からない白い点線の円」に見えた。
			// 色を、出てくる敵の体の色（緑・茶・灰）の仲間（鮮やかさを落とした体の色）にして、白をやめる。明るさ（いちばん強い成分）は前と同じ
			const float mutedPeak = std::max(std::max(mutedBody.x, mutedBody.y), std::max(mutedBody.z, KILL_GLOW_MIN_PEAK));
			AddBlast(event.position, event.radius * SPAWN_MARK_RADIUS_RATIO, Scale(mutedBody, SPAWN_MARK_PEAK / mutedPeak), SPAWN_MARK_LIFE_SEC, BlastStyle::SpawnMark);
			EmitRisingSparks(event.position, event.radius * 1.2f, Scale(mutedBody, 3.0f), 22);

			// 初めて出てくる種類なら、カメラを寄せて紹介する（練習中は、説明の邪魔になるのでやらない）
			if (!game.IsTutorial())
			{
				StartEnemyIntroduction(kind, event.position, event.radius);
			}
			break;
		}
		case GameEventKind::BossAppeared:
			// ボスの登場は、ゲームを止めずに、落ちてきてほえ終わるまでカメラを寄せ続ける
			m_cutscene = Cutscene();
			m_cutscene.isActive = true;
			m_cutscene.followsBoss = true;
			m_cutscene.focus = event.position;
			m_cutscene.focusHeight = CUTSCENE_BOSS_HEIGHT;
			m_cutscene.distance = CUTSCENE_BOSS_DISTANCE;
			m_cutscene.pitchRad = CUTSCENE_BOSS_PITCH_RAD;
			m_cutscene.durationSec = Boss::INTRO_SEC;
			break;
		case GameEventKind::AoeExploded:
			// 予告円が埋まった瞬間。面を塗らず、中心から範囲のふちまで走る輪と、すじと、範囲のあちこちから上がる火の粉で
			// 「円の中ぜんぶが攻撃された」を見せる（敵の攻撃なので、赤・橙のまま）
			AddBlast(event.position, event.radius * 1.05f, Scale(AOE_COLOR, 1.1f), 0.3f, BlastStyle::Ring);
			AddBlast(event.position, event.radius, Scale(AOE_COLOR, 0.6f), 0.25f, BlastStyle::Streaks);
			// 粒は、白っぽいサーモン色に飛ばない明るさにする（1.2・1.3 倍だと、くすんだサーモン色の玉が漂って見え、敵の弾とまぎれた）
			// 粒は生まれた直後の 2 割の時間だけ白く熱い色になるので、小さい粒がたくさんあると、爆発の瞬間に「白い四角のちらばり」に見えた。
			// 数を減らし（40・50 → 20・24）、1 個を大きく（0.15・0.16 → 0.22 m）、明るさを下げる（0.6 → 0.4）
			m_particles.EmitBurst(ToWorld(event.position, 0.2f), Scale(AOE_COLOR, AOE_BURST_SPARK_BRIGHTNESS), AOE_BURST_SPARK_COUNT, 8.0f, 0.45f, AOE_BURST_SPARK_SIZE, m_random);
			EmitRisingSparks(event.position, event.radius, Scale(AOE_COLOR, AOE_BURST_SPARK_BRIGHTNESS), AOE_RISING_SPARK_COUNT, AOE_BURST_SPARK_SIZE);
			AddSharedFlash(event.position, 0.9f, Scale(AOE_COLOR, 2.0f), event.radius * 2.5f, 0.25f);
			break;
		case GameEventKind::LightningStruck:
			// 縦のすじ（雷）+ 着地点に一瞬の芯、短い放射状のすじ、尾を引く火花、小さな輪
			m_bolts.push_back({ event.position, 0.0f, BOLT_LIFE_SEC, m_random.NextRange(0.0f, 10.0f) });
			AddCore(event.position, 0.4f, BOLT_FLASH_COLOR, 1.6f, CORE_LIFE_SEC);
			AddBlast(event.position, 2.2f, Scale(LIGHTNING_COLOR, 0.45f), 0.22f, BlastStyle::Streaks);
			AddBlast(event.position, 1.5f, Scale(LIGHTNING_COLOR, 0.35f), 0.25f, BlastStyle::Ring);
			m_particles.EmitBurst(ToWorld(event.position, 0.4f), Scale(LIGHTNING_COLOR, 0.9f), 30, 12.0f, 0.3f, 0.11f, m_random);
			EmitArcBurst(event.position, 0.3f, Scale(LIGHTNING_COLOR, 0.8f), 12, 7.0f, 0.5f, 0.10f);
			AddFlash(event.position, 1.2f, Scale(LIGHTNING_COLOR, 2.0f), 7.0f, 0.18f);
			break;
		case GameEventKind::BossLanded:
		{
			// 着地の衝撃。光らせず、地面を低く走る土煙の輪（2 本）と、飛び散る石のかけらと、外へ吹き飛ぶほこりで重さを見せる
			const float dustRadius = std::min(event.radius * 1.3f, MAX_DUST_RADIUS);
			AddBlast(event.position, dustRadius, DUST_COLOR, 0.9f, BlastStyle::Dust);
			m_delayedEffects.push_back({ DelayedEffectKind::EchoDust, event.position, LANDING_ECHO_DELAY_SEC, DUST_COLOR, dustRadius * 0.75f });
			EmitDebris(event.position, 1.5f, STONE_DEBRIS_COLOR, LANDING_DEBRIS_COUNT, 7.5f, false);
			EmitGroundRing(event.position, 2.0f, dustRadius * 2.4f, DUST_PARTICLE_COLOR, 50, 0.7f, 0.2f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			break;
		}
		case GameEventKind::BossRoared:
			// 声が地面を走っていくように、輪を広げる
			EmitGroundRing(event.position, 2.0f, 15.0f, Scale(AOE_COLOR, 1.0f), 80, 0.7f, 0.16f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			break;
		case GameEventKind::BossStruck:
			// 大きな攻撃ほど、当たっていなくても画面を揺らして重さを伝える
			if (event.radius >= SHAKE_BLAST_RADIUS)
			{
				m_impact.Shake(SHAKE_AMPLITUDE);
			}
			AddFlash(event.position, 1.0f, Scale(AOE_COLOR, 1.6f), std::min(event.radius * 1.5f, 10.0f), 0.2f);
			// 当たった瞬間の手ごたえ。予告の範囲は外の輪だけ光らせ（BossView）、ここでは土煙の輪と石のかけらで「地面をたたいた」を見せる
			if (event.radius < Game::ARENA_RADIUS)
			{
				const float dustRadius = std::min(event.radius, MAX_DUST_RADIUS);
				AddBlast(event.position, dustRadius, DUST_COLOR, 0.8f, BlastStyle::Dust);
				EmitDebris(event.position, std::min(event.radius * 0.4f, 2.0f), STONE_DEBRIS_COLOR, STRIKE_DEBRIS_COUNT, 6.5f, false);
				EmitGroundRing(event.position, 0.5f, dustRadius * 2.4f, DUST_PARTICLE_COLOR, 30, 0.6f, 0.18f);
			}
			break;
		case GameEventKind::BossGimmickCleared:
			m_particles.EmitBurst(ToWorld(event.position, 0.8f), XMFLOAT3(2.4f, 8.5f, 7.0f), 60, 8.0f, 0.7f, 0.16f, m_random);
			EmitRisingSparks(event.position, std::max(event.radius, 1.0f), XMFLOAT3(2.4f, 8.5f, 7.0f), 40);
			AddFlash(event.position, 1.0f, XMFLOAT3(5.0f, 14.0f, 12.0f), event.radius * 3.0f, 0.35f);
			break;
		case GameEventKind::BossBroken:
			// ため咆哮を止めた。全部を同じ瞬間に出さず「一瞬止まる（ヒットストップ）→ 光と揺れ → 少し遅れて金の粒 → 知らせの帯」の順に見せる。
			// ここでは光と揺れだけ。金の粒は BREAK_BURST_DELAY_SEC 後、帯は GameHud が BREAK_BANNER_DELAY_SEC 後に出す
			// 白く飛ぶのは最初の 1～2 コマ（BREAK_WHITE_FLASH_SEC）だけ。その後は弱い金の光を残して、ボスの毛・マントの色が見えるようにする
			// （前は RING_COLOR × 2.0 の光が 0.5 秒かけて消えたので、ヒットストップの間ずっとボスがクリーム色〜白っぽい金に飛んで見えた）
			AddFlash(event.position, 2.5f, Scale(RING_COLOR, 2.0f), 16.0f, BREAK_WHITE_FLASH_SEC);
			AddFlash(event.position, 2.5f, Scale(RING_COLOR, BREAK_GOLD_LIGHT_BRIGHTNESS), 12.0f, 0.5f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			m_delayedEffects.push_back({ DelayedEffectKind::BreakBurst, event.position, BREAK_BURST_DELAY_SEC });
			m_secondsSinceBossBroken = 0.0f;
			break;
		case GameEventKind::BossDefeated:
			// 倒した瞬間は、白い光と揺れだけ。止まった後に白い粒と地面の輪、さらに少し遅れて金の噴水を出す
			AddFlash(event.position, 2.5f, XMFLOAT3(16.0f, 14.0f, 10.0f), 18.0f, 0.7f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			m_delayedEffects.push_back({ DelayedEffectKind::DefeatBurst, event.position, DEFEAT_BURST_DELAY_SEC });
			m_delayedEffects.push_back({ DelayedEffectKind::DefeatFountain, event.position, DEFEAT_FOUNTAIN_DELAY_SEC });
			break;
		case GameEventKind::ShardsDropped:
			// ボスから、金色の粒が四方へ飛び散る
			m_particles.EmitBurst(ToWorld(event.position, 2.0f), Scale(FUSION_COLOR, 1.0f), 110, 12.0f, 0.9f, 0.2f, m_random);
			EmitFountain(event.position, 2.0f, Scale(FUSION_COLOR, 1.0f), 50, 10.0f);
			break;
		case GameEventKind::ShardCollected:
			m_particles.EmitBurst(ToWorld(event.position, SHARD_HEIGHT), Scale(FUSION_COLOR, 1.0f), 30, 6.0f, 0.5f, 0.15f, m_random);
			EmitFountain(event.position, SHARD_HEIGHT, Scale(FUSION_COLOR, 0.9f), 12, 6.0f);
			AddFlash(event.position, SHARD_HEIGHT, FUSION_COLOR, 4.0f, 0.25f);
			break;
		case GameEventKind::FusionReady:
			// 2体の足元から金色の粒を立ち昇らせて、「合体できる」と知らせる
			for (int i = 0; i < Game::PLAYER_COUNT; i++)
			{
				EmitRisingSparks(game.GetPlayer(i).position, 0.9f, Scale(FUSION_COLOR, 1.0f), 40);
				EmitGroundRing(game.GetPlayer(i).position, 0.4f, 5.0f, Scale(FUSION_COLOR, 0.9f), 24, 0.5f, 0.13f);
			}
			break;
		case GameEventKind::FusionStarted:
			// 2体の色（紫・水色）と金色の粒を大きく散らし、地面に金色の輪を走らせて、カメラを一瞬寄せる
			m_particles.EmitBurst(ToWorld(event.position, 1.0f), Scale(CAT_PALETTES[0].light, 2.0f), 90, 11.0f, 0.9f, 0.22f, m_random);
			m_particles.EmitBurst(ToWorld(event.position, 1.0f), Scale(CAT_PALETTES[1].light, 2.0f), 90, 11.0f, 0.9f, 0.22f, m_random);
			// 金の粒・地面の輪・噴水は、2 体の色が混ざった後（止まった後）に少し遅らせて出す（全部が同じ瞬間に出ないように）
			m_delayedEffects.push_back({ DelayedEffectKind::FusionGoldBurst, event.position, FUSION_GOLD_DELAY_SEC });
			AddBlast(event.position, 6.0f, Scale(FUSION_COLOR, 0.5f), 0.5f, BlastStyle::Ring);
			AddBlast(event.position, 5.0f, Scale(FUSION_COLOR, 0.35f), 0.35f, BlastStyle::Streaks);
			AddFlash(event.position, 1.5f, Scale(FUSION_COLOR, 2.0f), 16.0f, 0.5f);
			m_impact.Shake(SHAKE_AMPLITUDE);
			m_cutscene = Cutscene();
			m_cutscene.isActive = true;
			m_cutscene.followsPlayer = true;
			m_cutscene.focus = event.position;
			m_cutscene.focusHeight = FUSION_HOVER_HEIGHT;
			m_cutscene.distance = FUSION_CAMERA_DISTANCE;
			m_cutscene.durationSec = FUSION_CAMERA_SEC;
			break;
		case GameEventKind::FusionEnded:
			m_particles.EmitBurst(ToWorld(event.position, 1.0f), Scale(FUSION_COLOR, 0.9f), 80, 9.0f, 0.7f, 0.2f, m_random);
			EmitGroundRing(event.position, 0.5f, 7.0f, Scale(FUSION_COLOR, 0.8f), 40, 0.5f, 0.14f);
			AddBlast(event.position, 3.0f, Scale(FUSION_COLOR, 0.4f), 0.4f, BlastStyle::Ring);
			break;
		case GameEventKind::ShockwaveBurst:
		{
			// 自分の攻撃なので、当てた猫の色（黒猫 = 紫、白猫 = 水色）の細い輪。0.25 秒で半径いっぱいまで走り、少し遅れて 2 本めが追いかける。
			// 面は塗らない（中にいる猫と予告を隠さない）。地面のほこりを外へ吹き飛ばす粒を足す
			const XMFLOAT3 catColor = CatEffectColor(game, event.position);
			AddBlast(event.position, event.radius, Scale(catColor, 0.9f), SHOCKWAVE_RING_LIFE_SEC, BlastStyle::Ring);
			m_delayedEffects.push_back({ DelayedEffectKind::EchoRing, event.position, SHOCKWAVE_ECHO_DELAY_SEC, Scale(catColor, 0.45f), event.radius * 0.92f });
			AddFlash(event.position, 0.8f, Scale(catColor, 0.5f), event.radius * 1.2f, 0.15f);
			// 粒は空気で減速するので、輪の端に届くよう、半径の約 3.3 倍の速さで出す
			EmitGroundRing(event.position, 0.5f, event.radius * 3.3f, Scale(catColor, 0.5f), 36, 0.45f, 0.12f);
			EmitGroundRing(event.position, 0.8f, event.radius * 2.6f, DUST_PARTICLE_COLOR, 30, 0.55f, 0.16f);
			break;
		}
		case GameEventKind::OrbCollected:
			// 拾った瞬間：その場に小さなきらめき（十字の光と、少しの粒）。光は画面の上の経験値の棒へ飛ぶ（ImpactEffects・GameHud）。
			// 玉はたくさん拾うので、小さく短く
			if (event.detail != 0)
			{
				// 回復の玉：桃白の粒が、ふわっと上へ昇る
				EmitRisingSparks(event.position, 0.4f, Scale(HEAL_ORB_COLOR, 0.9f), 10, 0.10f);
				AddCore(event.position, ORB_HEIGHT + 0.2f, Scale(HEAL_ORB_COLOR, 1.4f), 1.0f, 0.12f);
			}
			else
			{
				m_particles.EmitBurst(ToWorld(event.position, ORB_HEIGHT), Scale(EXP_ORB_HALO_COLOR, 0.9f), 6, 3.0f, 0.25f, 0.08f, m_random);
				AddCore(event.position, ORB_HEIGHT, EXP_ORB_TWINKLE_COLOR, 0.8f, 0.10f);
			}
			break;
		case GameEventKind::Dodged:
		{
			// よけた！ よけた猫の色の細い輪と粒を広げて「今のはうまかった」と伝える。足元は塗らない（猫が光に沈まないように）
			const XMFLOAT3 catColor = CatEffectColor(game, event.position);
			m_particles.EmitBurst(ToWorld(event.position, 0.9f), Scale(catColor, 1.4f), 30, 8.0f, 0.45f, 0.13f, m_random);
			EmitFountain(event.position, 0.3f, Scale(catColor, 1.1f), 16, 6.5f);
			AddBlast(event.position, 1.9f, Scale(catColor, 0.9f), 0.35f, BlastStyle::Ring);
			AddSharedFlash(event.position, 1.0f, Scale(catColor, 0.8f), 3.0f, 0.25f);
			break;
		}
		default:
			break;
		}
	}
}

void GameView::EmitRisingSparks(const Vec2& center, float radius, const XMFLOAT3& color, int count, float size)
{
	for (int i = 0; i < count; i++)
	{
		// 円の中に、かたよりなく散らす（半径に平方根を掛けないと、真ん中に集まってしまう）
		const float angle = m_random.NextRange(0.0f, XM_2PI);
		const float distance = radius * std::sqrt(m_random.NextFloat());
		const XMFLOAT3 position(center.x + std::cos(angle) * distance, 0.1f, center.y + std::sin(angle) * distance);
		const XMFLOAT3 velocity(m_random.NextRange(-0.5f, 0.5f), m_random.NextRange(2.5f, 5.5f), m_random.NextRange(-0.5f, 0.5f));
		m_particles.EmitOne(position, velocity, color, m_random.NextRange(0.4f, 0.8f), size, 0.4f);
	}
}

void GameView::EmitGroundRing(const Vec2& center, float radius, float speed, const XMFLOAT3& color, int count, float lifeSec, float size)
{
	for (int i = 0; i < count; i++)
	{
		// 輪の上に等間隔で並べて（少しだけずらす）、中心から外へ向かって走らせる
		const float angle = (static_cast<float>(i) + m_random.NextFloat()) / static_cast<float>(count) * XM_2PI;
		const Vec2 direction(std::cos(angle), std::sin(angle));
		const float particleSpeed = speed * m_random.NextRange(0.75f, 1.0f);
		const XMFLOAT3 position(center.x + direction.x * radius, 0.15f, center.y + direction.y * radius);
		const XMFLOAT3 velocity(direction.x * particleSpeed, m_random.NextRange(0.3f, 1.6f), direction.y * particleSpeed);
		m_particles.EmitOne(position, velocity, color, lifeSec * m_random.NextRange(0.7f, 1.0f), size, 0.25f);
	}
}

void GameView::EmitFountain(const Vec2& center, float height, const XMFLOAT3& color, int count, float speed)
{
	for (int i = 0; i < count; i++)
	{
		// ほぼ真上へ。横へは少しだけ広げる
		const float angle = m_random.NextRange(0.0f, XM_2PI);
		const float flatSpeed = speed * m_random.NextRange(0.05f, 0.4f);
		const XMFLOAT3 velocity(std::cos(angle) * flatSpeed, speed * m_random.NextRange(0.6f, 1.0f), std::sin(angle) * flatSpeed);
		m_particles.EmitOne(ToWorld(center, height), velocity, color, m_random.NextRange(0.6f, 1.1f), 0.16f, 1.0f);
	}
}

void GameView::EmitSparkle(const Vec2& position, float height, float spread, const XMFLOAT3& color)
{
	const XMFLOAT3 start(
		position.x + m_random.NextRange(-spread, spread),
		height + m_random.NextRange(-spread, spread) * 0.6f,
		position.y + m_random.NextRange(-spread, spread));
	const XMFLOAT3 velocity(m_random.NextRange(-0.5f, 0.5f), m_random.NextRange(-0.2f, 0.7f), m_random.NextRange(-0.5f, 0.5f));
	m_particles.EmitOne(start, velocity, color, m_random.NextRange(0.45f, 0.9f), m_random.NextRange(0.07f, 0.13f), 0.12f);
}

void GameView::EmitAmbient(const Game& game)
{
	EmitRingTrail(game);
	EmitCatSparkles(game);
	EmitBulletTrails(game);
	EmitAoeEmbers(game);
	EmitShellTrails(game);
	EmitOrbTrails(game);
	EmitThreadMotes(game);
	EmitChargeMotes(game);
}

// まほうつかいネズミのチャージ：まわりから杖の先の玉へ、赤〜橙の光の粒が吸い込まれる（構えが進むほど多く・速く）
void GameView::EmitChargeMotes(const Game& game)
{
	for (const Enemy& enemy : game.GetEnemies())
	{
		if (enemy.GetKind() != EnemyKind::Ranged || enemy.IsDying() || enemy.IsPressed())
		{
			continue;
		}
		const float aim = enemy.GetAimProgress();
		if (aim <= 0.0f)
		{
			continue;
		}
		// 玉の中心（地面の上）：体の姿勢と杖の回りを掛けて、置く行列（大きさ・向き・場所）で写す。走る はねなどの小さなずれは無視する
		const EnemyAttackPose pose = ComputeEnemyAttackPose(game, enemy);
		const float bodyRadius = enemy.GetSpec().radius * ENEMY_WIDTH_RATIO;
		const XMMATRIX placement = pose.held * pose.body * XMMatrixScaling(bodyRadius, bodyRadius, bodyRadius)
			* XMMatrixRotationY(YawFromDirection(enemy.GetAimDirection())) * XMMatrixTranslation(enemy.GetPosition().x, 0.0f, enemy.GetPosition().y);
		XMFLOAT3 orb;
		XMStoreFloat3(&orb, XMVector3TransformCoord(XMLoadFloat3(&RANGED_ORB_CENTER), placement));
		const XMFLOAT3 color = Scale(LerpPoint(ENEMY_BULLET_COLOR, ENEMY_BULLET_HOT_COLOR, aim), RANGED_CHARGE_MOTE_GLOW);
		const int count = 1 + static_cast<int>(aim * static_cast<float>(RANGED_CHARGE_MOTE_COUNT));
		for (int i = 0; i < count; i++)
		{
			// 玉のまわりの球の上の 1 点から、玉へまっすぐ。着くころに消える寿命にする
			const float angle = m_random.NextRange(0.0f, XM_2PI);
			const float height = m_random.NextRange(-0.6f, 0.8f);
			const float across = std::sqrt(std::max(1.0f - height * height, 0.0f));
			const XMFLOAT3 direction(std::cos(angle) * across, height, std::sin(angle) * across);
			const float distance = RANGED_CHARGE_MOTE_DISTANCE * m_random.NextRange(0.7f, 1.0f);
			const float speed = 1.5f + 3.0f * aim;
			const XMFLOAT3 start(orb.x + direction.x * distance, orb.y + direction.y * distance, orb.z + direction.z * distance);
			const XMFLOAT3 velocity(-direction.x * speed, -direction.y * speed, -direction.z * speed);
			m_particles.EmitOne(start, velocity, color, distance / speed, RANGED_CHARGE_MOTE_SIZE, 0.0f);
		}
	}
}

// 吸い寄せられている玉は、通った所に小さな粒を残す（止めた粒を並べると、猫へ向かう光の尾になる）
void GameView::EmitOrbTrails(const Game& game)
{
	for (const ExpOrb& orb : game.GetExpOrbs())
	{
		if (orb.attractedPlayer < 0 || m_random.NextFloat() > ORB_TRAIL_CHANCE)
		{
			continue;
		}
		const XMFLOAT3 color = orb.isHeal ? Scale(HEAL_ORB_COLOR, 0.8f) : Scale(EXP_ORB_HALO_COLOR, 0.8f);
		const XMFLOAT3 position(orb.position.x + m_random.NextRange(-0.04f, 0.04f), ORB_HEIGHT + m_random.NextRange(-0.04f, 0.04f),
			orb.position.y + m_random.NextRange(-0.04f, 0.04f));
		m_particles.EmitOne(position, XMFLOAT3(0.0f, 0.2f, 0.0f), color, ORB_TRAIL_LIFE_SEC, ORB_TRAIL_SIZE, 0.0f);
	}
}

// リングが通った後に、ゆっくり落ちる光の粒を残す。リングの動きの速さと向きが、目で追いやすくなる
void GameView::EmitRingTrail(const Game& game)
{
	// ゲームオーバーの間はリングを描かないので、尾の粒も出さない
	if (game.GetState() == GameState::GameOver)
	{
		return;
	}
	// リングごと（「ふたつ目の輪」の 2 本目にも、同じ尾を付ける）。タイミング打ちで強くなっている片道は、粒を増やして大きく広く散らす
	const bool isBoosted = game.IsRingBoosted();
	const int trailCount = RING_TRAIL_COUNT + (isBoosted ? BOOSTED_RING_TRAIL_EXTRA : 0);
	const float spread = 0.3f * (game.GetRingRadius() / Game::RING_RADIUS);
	for (int ringIndex = 0; ringIndex < game.GetRingCount(); ringIndex++)
	{
		const Vec2 ringPosition = game.GetRingPosition(ringIndex);
		for (int i = 0; i < trailCount; i++)
		{
			const XMFLOAT3 position(
				ringPosition.x + m_random.NextRange(-spread, spread),
				RING_HEIGHT + m_random.NextRange(-0.35f, 0.35f),
				ringPosition.y + m_random.NextRange(-spread, spread));
			const XMFLOAT3 velocity(m_random.NextRange(-0.5f, 0.5f), m_random.NextRange(0.0f, 0.7f), m_random.NextRange(-0.5f, 0.5f));
			m_particles.EmitOne(position, velocity, Scale(RING_COLOR, 0.55f), m_random.NextRange(0.35f, 0.7f), m_random.NextRange(0.08f, 0.14f), 0.25f);
		}
	}
}

// 猫の羽から、その猫の色のきらめきをこぼす。速く動くほどたくさん出るので、よけた道筋が光の帯になって残る
void GameView::EmitCatSparkles(const Game& game)
{
	if (game.IsFused())
	{
		for (int i = 0; i < FUSED_SPARKLE_COUNT; i++)
		{
			EmitSparkle(game.GetPlayer(0).position, FUSION_HOVER_HEIGHT + 0.3f, 0.9f, Scale(FUSION_COLOR, 0.7f));
		}
		return;
	}

	constexpr float FULL_SPEED = 5.0f;
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		// 出す数の期待値（例：1.7 なら、1 粒は必ず出して、もう 1 粒を 70% の確率で出す）
		const PlayerState& player = game.GetPlayer(i);
		const float speedRatio = std::min(player.velocity.Length() / FULL_SPEED, 1.0f);
		const float expected = SPARKLE_IDLE_RATE + speedRatio * SPARKLE_MOVE_RATE;
		int count = static_cast<int>(expected);
		if (m_random.NextFloat() < expected - static_cast<float>(count))
		{
			count++;
		}
		for (int k = 0; k < count; k++)
		{
			EmitSparkle(player.position, CAT_HOVER_HEIGHT + 0.25f, 0.45f, Scale(CAT_PALETTES[TitleLookIndex(i)].light, SPARKLE_BRIGHTNESS));
		}
	}
}

// 弾の後ろに、短い光の粒を残す。弾の向きと速さが読みやすくなる（敵の弾は赤、自分の弾は撃った猫の色。合体中は合体の色）
void GameView::EmitBulletTrails(const Game& game)
{
	const std::vector<Bullet>& bullets = game.GetBullets();
	for (size_t i = 0; i < bullets.size(); i++)
	{
		const Bullet& bullet = bullets[i];
		if (m_random.NextFloat() > BULLET_TRAIL_CHANCE)
		{
			continue;
		}
		const XMFLOAT3 color = BulletColor(bullet, i);
		const XMFLOAT3 position(
			bullet.position.x + m_random.NextRange(-0.08f, 0.08f),
			BULLET_HEIGHT + m_random.NextRange(-0.08f, 0.08f),
			bullet.position.y + m_random.NextRange(-0.08f, 0.08f));
		const XMFLOAT3 velocity(-bullet.direction.x + m_random.NextRange(-0.4f, 0.4f), m_random.NextRange(-0.2f, 0.4f), -bullet.direction.y + m_random.NextRange(-0.4f, 0.4f));
		m_particles.EmitOne(position, velocity, Scale(color, 0.5f), m_random.NextRange(0.2f, 0.4f), 0.11f, 0.0f);
	}
}

// 予告円のふちから、火の粉を上げ続ける。爆発が近づくほど増やして、「もうすぐ来る」と目で分かるようにする
void GameView::EmitAoeEmbers(const Game& game)
{
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		const float progress = std::min(warning.elapsedSec / game.GetAoeWarningSec(), 1.0f);
		const int count = 1 + static_cast<int>(progress * 2.99f);
		for (int i = 0; i < count; i++)
		{
			const float angle = m_random.NextRange(0.0f, XM_2PI);
			const XMFLOAT3 position(warning.center.x + std::cos(angle) * warning.radius, 0.08f, warning.center.y + std::sin(angle) * warning.radius);
			const XMFLOAT3 velocity(m_random.NextRange(-0.3f, 0.3f), m_random.NextRange(1.2f, 2.6f + progress * 2.0f), m_random.NextRange(-0.3f, 0.3f));
			m_particles.EmitOne(position, velocity, Scale(AOE_COLOR, AOE_SPARK_BRIGHTNESS), m_random.NextRange(0.35f, 0.7f), 0.13f, 0.1f);
		}
	}
}

void GameView::AddFlash(const Vec2& position, float height, const XMFLOAT3& color, float radius, float lifeSec)
{
	m_flashes.push_back({ ToWorld(position, height), color, radius, 0.0f, lifeSec });
}

void GameView::AddSharedFlash(const Vec2& position, float height, const XMFLOAT3& color, float radius, float lifeSec)
{
	const bool hasNearby = std::any_of(m_flashes.begin(), m_flashes.end(), [&](const Flash& flash)
	{
		const float dx = flash.position.x - position.x;
		const float dz = flash.position.z - position.y;
		return (flash.ageSec < flash.lifeSec * FLASH_SHARE_AGE_RATIO) && (dx * dx + dz * dz < FLASH_SHARE_DISTANCE * FLASH_SHARE_DISTANCE);
	});
	if (!hasNearby)
	{
		AddFlash(position, height, color, radius, lifeSec);
	}
}

void GameView::SetCameraMode(CameraMode mode)
{
	m_cameraMode = mode;
}

void GameView::SetupCamera(Camera& camera, float aspectRatio) const
{
	if (m_cameraMode == CameraMode::Title)
	{
		// 猫は奥（+Z）を向いているので、奥の側へ回り込んで顔を映す。角度をゆっくり振って、止まった絵に見えないようにする
		const float yaw = XM_PI + std::sin(m_timeSec * TITLE_SWAY_SPEED) * TITLE_SWAY_ANGLE_RAD;
		const XMFLOAT3 titleTarget = ToWorld(m_cameraTarget, TITLE_TARGET_HEIGHT);
		const float flat = TITLE_DISTANCE * std::cos(TITLE_PITCH_RAD);
		const XMFLOAT3 titlePosition(
			titleTarget.x + std::sin(yaw) * flat,
			titleTarget.y + TITLE_DISTANCE * std::sin(TITLE_PITCH_RAD),
			titleTarget.z - std::cos(yaw) * flat);
		camera.SetLookAt(titlePosition, titleTarget);
		camera.SetPerspective(CAMERA_FOV_Y_RAD, aspectRatio, 0.5f, 300.0f);
		return;
	}

	XMFLOAT3 target = ToWorld(m_cameraTarget, CAMERA_TARGET_HEIGHT);

	// ゆれ。パーリンノイズ（なめらかな乱数）で、画面の横と縦へずらす（回転は入れない。酔いやすいので）。
	// 注視点とカメラを同じだけ動かす（target から position を作るので、target を動かせば両方動く）
	const XMFLOAT2 shake = m_impact.GetShakeOffset();
	if (shake.x != 0.0f || shake.y != 0.0f)
	{
		const Vec2 screenRight = GetScreenRight();
		target.x += screenRight.x * shake.x;
		target.z += screenRight.y * shake.x;
		target.y += shake.y;
	}

	const float distance = (m_cameraMode == CameraMode::CloseUp) ? CAMERA_CLOSE_UP_DISTANCE : m_cameraDistance;

	// 注視点から手前へ下がり、そこから上へ持ち上げた所にカメラを置く
	// 「画面の奥」の反対側へ下がるので、カメラが回り込むと、下がる向きも一緒に回る
	const Vec2 forward = GetScreenForward();
	const float flat = distance * std::cos(CAMERA_PITCH_RAD);
	XMFLOAT3 position(
		target.x - forward.x * flat,
		target.y + distance * std::sin(CAMERA_PITCH_RAD),
		target.z - forward.y * flat);

	// 敵の登場を見せている間は、「敵に寄ったカメラ」とふだんのカメラの間を、なめらかに行き来する。
	// 寄ったカメラも、回り込みの角度はふだんと同じにしてある（操作の「画面の右」が、途中で変わらないように）
	const float cutsceneAmount = GetCutsceneAmount();
	if (cutsceneAmount > 0.0f)
	{
		const XMFLOAT3 closeTarget = ToWorld(m_cutscene.focus, m_cutscene.focusHeight);
		const float closeFlat = m_cutscene.distance * std::cos(m_cutscene.pitchRad);
		const XMFLOAT3 closePosition(
			closeTarget.x - forward.x * closeFlat,
			closeTarget.y + m_cutscene.distance * std::sin(m_cutscene.pitchRad),
			closeTarget.z - forward.y * closeFlat);
		position = LerpPoint(position, closePosition, cutsceneAmount);
		target = LerpPoint(target, closeTarget, cutsceneAmount);
	}
	camera.SetLookAt(position, target);
	camera.SetPerspective(CAMERA_FOV_Y_RAD, aspectRatio, 0.5f, 300.0f);
}

void GameView::AddToWorld(const Game& game, RenderWorld& world, const Camera& camera) const
{
	// 合体している間は、2体の代わりに、合体した猫を1体だけ描く
	if (game.IsFused())
	{
		AddFusedPlayer(game, world, camera);
	}
	else
	{
		// ゲームオーバーの間は、2 体が重なって見えないよう、見た目だけ少し離して置き、力が抜けたように低く沈めて前へうなだれさせる
		// （前は 2 体が重なり、その間のリングが顔を貫いて「事故」に見えた。リングは AddRing で消す）
		const bool isFallen = (game.GetState() == GameState::GameOver);
		PlayerState shown[Game::PLAYER_COUNT] = { game.GetPlayer(0), game.GetPlayer(1) };
		// 2 体が同時に食らった直後は、ルールの上で当たった猫だけでなく、2 体ともをのけぞらせる（見た目だけ）。
		// リトライでゲームの時間が巻き戻ったとき（差がマイナス）と、倒れた後（姿勢が固まったままにならないように）は、のけぞらせない
		const float sinceDoubleHurtSec = game.GetElapsedSec() - m_doubleHurtGameSec;
		if (sinceDoubleHurtSec >= 0.0f && !isFallen)
		{
			for (PlayerState& player : shown)
			{
				player.hurtElapsedSec = std::min(player.hurtElapsedSec, sinceDoubleHurtSec);
			}
		}
		if (isFallen)
		{
			const Vec2 apart = shown[1].position - shown[0].position;
			const float apartLength = apart.Length();
			if (apartLength < GAME_OVER_MIN_SEPARATION)
			{
				// 2 体が同じ場所にいるときは、画面の横の向きへ離す
				const Vec2 direction = (apartLength > YAW_MIN_SEPARATION) ? apart * (1.0f / apartLength) : GetScreenRight();
				const float push = (GAME_OVER_MIN_SEPARATION - apartLength) * 0.5f;
				shown[0].position = shown[0].position - direction * push;
				shown[1].position = shown[1].position + direction * push;
			}
		}
		for (int i = 0; i < Game::PLAYER_COUNT; i++)
		{
			// タイトルのカメラは猫の正面（奥）から見るので、1P が画面の右に映る。遊ぶときは 1P（黒猫）が左なので、
			// タイトルでは見た目（色）を入れ替えて、黒猫が左・白猫が右に見えるようにする（カメラ・光・背景は変えない）
			AddPlayer(shown[i], TitleLookIndex(i), isFallen, world);

			// タイトル画面は眺めるだけなので、足元の目印は出さない
			if (m_cameraMode != CameraMode::Title)
			{
				// 敵の予告円の中にいるか（輪を明るくする）
				bool isInDanger = false;
				for (const AoeWarning& warning : game.GetAoeWarnings())
				{
					isInDanger |= (Vec2::Distance(warning.center, shown[i].position) < warning.radius);
				}
				AddPlayerMarker(shown[i], i, isInDanger, world);
			}
		}
	}
	AddTimingCue(game, world);
	AddTimingArcs(game, world);
	AddShards(game, world, camera);
	AddExpOrbs(game, world, camera);
	AddPincerMarker(game, world);
	AddRing(game, world, camera);
	AddBindMarks(game, world, camera);
	AddAimLines(game, world);
	AddEnemies(game, world);
	AddBullets(game, world, camera);
	AddShells(game, world, camera);
	AddAoeWarnings(game, world);
	m_bossView.AddToWorld(game, world, camera);
	AddBlasts(world);
	AddSlashes(world, camera);
	AddDebris(world);
	AddCores(world, camera);
	AddBolts(world, camera);
	AddFlashes(world);
	m_particles.AddToWorld(world);
	m_impact.AddToWorld(world, &m_quad, camera);
}

int GameView::TitleLookIndex(int index) const
{
	return (m_cameraMode == CameraMode::Title) ? (Game::PLAYER_COUNT - 1 - index) : index;
}

void GameView::AddPlayer(const PlayerState& player, int index, bool isFallen, RenderWorld& world) const
{
	const float phase = static_cast<float>(index) * 2.1f;

	// ふわふわ浮いて、進む向きへ少し前のめりになる（倒れた後は、ゆれを小さく・低く沈めて・前へうなだれる）
	const float bob = std::sin(m_timeSec * 3.2f + phase) * 0.07f * (isFallen ? GAME_OVER_BOB_RATIO : 1.0f);
	const float fallenDrop = isFallen ? GAME_OVER_SINK_HEIGHT : 0.0f;
	const float fallenLean = isFallen ? GAME_OVER_LEAN_RAD : 0.0f;
	const float speedRatio = std::min(player.velocity.Length() / 5.0f, 1.0f);

	// 攻撃を食らった直後：ぽんと跳ね上がって、のけぞりながら横に1回転して、元の姿勢に戻る。
	//   hurtArc … 0→1→0 と山なりに変わる値（跳ねる高さ・のけぞり・つぶれに使う）
	//   hurtSpin … 最初は速く、だんだんゆっくり回って、ちょうど1回転で止まる
	const float hurtProgress = std::min(player.hurtElapsedSec / HURT_MOTION_SEC, 1.0f);
	const float hurtArc = std::sin(hurtProgress * XM_PI);
	const float hurtRemaining = 1.0f - hurtProgress;
	const float hurtSpin = (1.0f - hurtRemaining * hurtRemaining * hurtRemaining) * XM_2PI;
	// タイトル画面は、ロゴやメニューと重ならないよう、前の大きさのまま描く
	const float catScale = (m_cameraMode == CameraMode::Title) ? TITLE_CAT_SCALE : CAT_SCALE;
	const float wide = catScale * (1.0f + 0.14f * hurtArc);
	const float tall = catScale * (1.0f - 0.20f * hurtArc);
	// タイミング打ちが決まった直後は、小さくはねる（山なり 1 回）
	const float timingHopProgress = std::min(m_timingHopSec[index] / TIMING_HOP_SEC, 1.0f);
	const float timingHop = TIMING_HOP_HEIGHT * std::sin(timingHopProgress * XM_PI);
	const XMMATRIX body = XMMatrixScaling(wide, tall, wide)
		* XMMatrixRotationX(speedRatio * 0.28f - HURT_LEAN_RAD * hurtArc + fallenLean)
		* XMMatrixRotationY(YawFromDirection(player.facing) + hurtSpin)
		* XMMatrixTranslation(player.position.x, CAT_HOVER_HEIGHT - fallenDrop + bob + HURT_HOP_HEIGHT * hurtArc + timingHop, player.position.y);

	const CatPalette& palette = CAT_PALETTES[index];

	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = palette.fur;
	fur.roughness = 0.62f;
	// 輪郭を、その猫の色（黒猫 = 紫、白猫 = 水色）で光らせる。暗い床・予告の中・演出の光の中でも、形と「どちらの猫か」が読めるように
	fur.rimColor = Scale(palette.glow, CAT_RIM_STRENGTH);

	// 食らった瞬間は、ほんの一瞬だけ体を白く光らせ（芯）、そのあとは輪郭の光（その猫の色）を強くする。
	// 前は体ぜんたいを赤く塗っていたので、黒猫が桃色〜肌色に染まり、どちらの猫か分からなくなっていた（ゲームオーバーの絵でも残った）。
	// 次を食らわない間は、輪郭の光を点滅させる（体の色は変えないので、黒猫は黒・白猫は白のまま）
	// ゲームオーバーの間は、Game が猫を進めないので、食らってからの時間が「食らった瞬間」のまま止まる。
	// 白い芯の光と輪郭の点滅が出っぱなしになり、黒猫まで白っぽく見えていたので、倒れた後は出さない
	if (!isFallen && player.hurtElapsedSec < HURT_CORE_SEC)
	{
		fur.effectParam = HURT_CORE_FLASH;
	}
	const bool isInvincible = (player.hurtElapsedSec < Game::INVINCIBLE_SEC);
	const bool isBlinkOn = (std::fmod(player.hurtElapsedSec, HURT_BLINK_SEC) < HURT_BLINK_SEC / 2.0f);
	const float rimBoost = isFallen ? 1.0f
		: 1.0f + HURT_RIM_BOOST * hurtRemaining * hurtRemaining + ((isInvincible && isBlinkOn) ? HURT_BLINK_RIM_BOOST : 0.0f);
	fur.rimColor = Scale(palette.glow, CAT_RIM_STRENGTH * rimBoost);
	world.AddMesh(&m_catBody, body, fur);

	// 耳の内側・鼻・肉球。ピンクはモデルの頂点の色に入っているので、材質は白のまま
	Material skin;
	skin.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	skin.roughness = 0.55f;
	world.AddMesh(&m_catSkin, body, skin, false);

	// ひげ。細いので、少し光らせて黒い毛の上でも見えるようにする
	Material whiskers;
	whiskers.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	whiskers.roughness = 0.5f;
	whiskers.emissive = XMFLOAT3(0.35f, 0.35f, 0.35f);
	world.AddMesh(&m_catWhiskers, body, whiskers, false);

	// 目。虹彩だけが光り、ひとみは黒いまま残る（モデルの頂点の色で塗り分けてある）
	Material eye;
	eye.baseColor = palette.accent;
	eye.roughness = 0.08f;
	eye.emissive = Scale(palette.glow, EYE_GLOW);
	world.AddMesh(&m_catEyes, body, eye, false);

	// 額の冠と首飾りの金属部分
	Material gold;
	gold.baseColor = GOLD_COLOR;
	gold.metallic = 1.0f;
	gold.roughness = 0.30f;
	gold.emissive = GOLD_GLOW;
	world.AddMesh(&m_catGold, body, gold);

	Material gem;
	gem.baseColor = palette.accent;
	gem.roughness = 0.08f;
	gem.emissive = Scale(palette.glow, GEM_GLOW);
	world.AddMesh(&m_catGems, body, gem, false);

	// 胸に広がる葉のような飾り
	Material ruff;
	ruff.baseColor = palette.accent;
	ruff.roughness = 0.45f;
	ruff.emissive = Scale(palette.glow, RUFF_GLOW);
	world.AddMesh(&m_catRuff, body, ruff);

	// 羽。付け根を中心に Z 軸まわりへ回すと、先が上下する。左の羽は逆向きに回す
	Material wing;
	wing.baseColor = palette.accent;
	wing.roughness = 0.40f;
	wing.emissive = Scale(palette.glow, WING_GLOW);
	const float wingAngle = WING_REST_ANGLE + std::sin(m_timeSec * WING_FLAP_SPEED + phase) * WING_FLAP_ANGLE;
	for (int side = 0; side < WING_COUNT; side++)
	{
		const float sign = (side == 0) ? 1.0f : -1.0f;
		const XMMATRIX wingMatrix = XMMatrixRotationZ(sign * wingAngle)
			* XMMatrixTranslation(sign * WING_ROOT.x, WING_ROOT.y, WING_ROOT.z)
			* body;
		world.AddMesh(&m_catWing[side], wingMatrix, wing);
		world.AddMesh(&m_catWingTrim[side], wingMatrix, gold);
	}

	// 羽の光が、足元の地面をほんのり照らす
	world.AddPointLight(XMFLOAT3(player.position.x, CAT_HOVER_HEIGHT + 0.25f, player.position.y - 0.1f), 3.4f, Scale(palette.light, 0.9f));
}

// 合体した猫。体は左半分が黒・右半分が白で、左に紫の羽2枚、右に水色の羽2枚が付く
void GameView::AddFusedPlayer(const Game& game, RenderWorld& world, const Camera& camera) const
{
	const PlayerState& player = game.GetPlayer(0);

	// 合体した瞬間は、小さい所から一気にふくらんで、少し行き過ぎてから元の大きさに落ち着く
	const float appear = std::min(game.GetFusionElapsedSec() / FUSION_APPEAR_SEC, 1.0f);
	const float scale = FUSION_SCALE * appear * (1.0f + std::sin(appear * XM_PI) * 0.3f);
	const float bob = std::sin(m_timeSec * 2.6f) * 0.09f;
	const float speedRatio = std::min(player.velocity.Length() / 5.0f, 1.0f);
	const XMMATRIX body = XMMatrixScaling(scale, scale, scale)
		* XMMatrixRotationX(speedRatio * 0.22f)
		* XMMatrixRotationY(YawFromDirection(player.facing))
		* XMMatrixTranslation(player.position.x, FUSION_HOVER_HEIGHT + bob, player.position.y);

	// 解ける少し前から、白く点滅させて知らせる
	constexpr float BLINK_SEC = 0.16f;
	const float remainingSec = game.GetFusionRemainingSec();
	const bool isBlinkOn = (remainingSec < FUSION_WARN_SEC) && (std::fmod(remainingSec, BLINK_SEC) < BLINK_SEC / 2.0f);

	// 体の色（左が黒・右が白）は、モデルの頂点の色に入っている。材質の色は白のままにする
	Material fur;
	fur.kind = MaterialKind::Fur;
	fur.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	fur.roughness = 0.6f;
	fur.effectParam = isBlinkOn ? 0.22f : 0.0f;
	world.AddMesh(&m_fusionBody, body, fur);

	Material skin;
	skin.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	skin.roughness = 0.55f;
	world.AddMesh(&m_fusionSkin, body, skin, false);

	// 目・宝石・胸の飾りは、頂点の色（左が紫・右が水色）がそのまま光の色になる。材質には白い光を入れる
	Material eye;
	eye.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	eye.roughness = 0.08f;
	eye.emissive = XMFLOAT3(EYE_GLOW, EYE_GLOW, EYE_GLOW);
	world.AddMesh(&m_fusionEyes, body, eye, false);

	Material gold;
	gold.baseColor = GOLD_COLOR;
	gold.metallic = 1.0f;
	gold.roughness = 0.28f;
	gold.emissive = Scale(GOLD_GLOW, 1.6f);
	world.AddMesh(&m_fusionGold, body, gold);

	Material gem;
	gem.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	gem.roughness = 0.08f;
	gem.emissive = XMFLOAT3(GEM_GLOW, GEM_GLOW, GEM_GLOW);
	world.AddMesh(&m_fusionGems, body, gem, false);

	Material ruff;
	ruff.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
	ruff.roughness = 0.45f;
	ruff.emissive = XMFLOAT3(RUFF_GLOW, RUFF_GLOW, RUFF_GLOW);
	world.AddMesh(&m_fusionRuff, body, ruff);

	// 羽は、ふだんの猫の羽を4枚。右の2枚は白猫の水色、左の2枚は黒猫の紫
	for (const FusionWing& fusionWing : FUSION_WINGS)
	{
		const float angle = fusionWing.restAngle + std::sin(m_timeSec * WING_FLAP_SPEED * 0.7f + fusionWing.flapPhase) * WING_FLAP_ANGLE;
		for (int side = 0; side < WING_COUNT; side++)
		{
			// side 0 が右（白猫＝2P の色）、side 1 が左（黒猫＝1P の色）
			const CatPalette& palette = CAT_PALETTES[(side == 0) ? 1 : 0];
			Material wing;
			wing.baseColor = palette.accent;
			wing.roughness = 0.40f;
			wing.emissive = Scale(palette.glow, WING_GLOW * 1.3f);

			const float sign = (side == 0) ? 1.0f : -1.0f;
			const XMMATRIX wingMatrix = XMMatrixScaling(fusionWing.scale, fusionWing.scale, fusionWing.scale)
				* XMMatrixRotationZ(sign * angle)
				* XMMatrixRotationY(sign * fusionWing.sweepAngle)
				* XMMatrixTranslation(sign * fusionWing.root.x, fusionWing.root.y, fusionWing.root.z)
				* body;
			world.AddMesh(&m_catWing[side], wingMatrix, wing);
			world.AddMesh(&m_catWingTrim[side], wingMatrix, gold);
		}
	}

	// 体のまわりの金色の光と、足元の目印（2体ぶんを1つにした、大きい輪）
	const XMFLOAT3 center(player.position.x, FUSION_HOVER_HEIGHT + 0.2f, player.position.y);
	const float pulse = 0.85f + 0.15f * std::sin(m_timeSec * 7.0f);
	world.AddGlow(&m_quad, MakeBillboard(center, 5.0f, 5.0f, camera), Scale(FUSION_COLOR, FUSION_AURA_BRIGHTNESS * pulse), MaterialKind::GlowSoft);
	world.AddPointLight(center, 6.5f, Scale(FUSION_COLOR, 0.9f * pulse));

	const float markerSize = MARKER_SIZE * 1.5f;
	world.AddGlow(&m_quad, XMMatrixScaling(markerSize, 1.0f, markerSize) * XMMatrixRotationY(YawFromDirection(player.aim))
		* XMMatrixTranslation(player.position.x, MARKER_HEIGHT, player.position.y), FUSION_MARKER_COLOR, MaterialKind::GlowMarker);
}

// ドロップアイテム「合体のかけら」。回りながら浮いていて、消える少し前から点滅する
void GameView::AddShards(const Game& game, RenderWorld& world, const Camera& camera) const
{
	constexpr float BLINK_SEC = 0.2f;
	constexpr float APPEAR_SEC = 0.3f;

	Material crystal;
	crystal.baseColor = SHARD_COLOR;
	crystal.metallic = 0.6f;
	crystal.roughness = 0.18f;
	crystal.emissive = SHARD_GLOW;

	float phase = 0.0f;
	for (const FusionShard& shard : game.GetShards())
	{
		phase += 1.7f;
		const float remainingSec = Game::SHARD_LIFE_SEC - shard.ageSec;
		if (remainingSec < SHARD_WARN_SEC && std::fmod(remainingSec, BLINK_SEC) < BLINK_SEC / 2.0f)
		{
			continue;
		}

		// 出てきた瞬間は、小さい所からふくらむ
		const float scale = SHARD_SCALE * std::min(shard.ageSec / APPEAR_SEC, 1.0f);
		const XMFLOAT3 position(shard.position.x, SHARD_HEIGHT + std::sin(m_timeSec * 3.0f + phase) * 0.12f, shard.position.y);
		world.AddMesh(&m_shard, XMMatrixScaling(scale, scale, scale) * XMMatrixRotationY(m_timeSec * 2.5f + phase)
			* XMMatrixTranslation(position.x, position.y, position.z), crystal);
		world.AddGlow(&m_quad, MakeBillboard(position, 1.8f, 1.8f, camera), Scale(SHARD_GLOW, 0.3f), MaterialKind::GlowSoft);

		// かけらは小さくて、戦っている最中だと見落としやすい。地面の輪と、細い光の柱で場所を知らせる
		constexpr float RING_DIAMETER = 1.7f;
		constexpr float PILLAR_HEIGHT = 3.2f;
		constexpr float PILLAR_WIDTH = 0.7f;
		// 輪と柱は、ブレイクの知らせの帯が出てから光らせる（全部が同じ瞬間に出て、ため が無かった）
		const float markerAppear = std::clamp((shard.ageSec - SHARD_MARKER_DELAY_SEC) / SHARD_MARKER_FADE_SEC, 0.0f, 1.0f);
		if (markerAppear <= 0.0f)
		{
			continue;
		}
		world.AddGlow(&m_quad, XMMatrixScaling(RING_DIAMETER, 1.0f, RING_DIAMETER) * XMMatrixTranslation(shard.position.x, GROUND_DECAL_HEIGHT, shard.position.y),
			Scale(SHARD_GLOW, 0.55f * markerAppear), MaterialKind::GlowAoe, 0.0f);

		const XMFLOAT3 cameraPosition = camera.GetPosition();
		const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
		const XMVECTOR toCamera = XMVector3Normalize(XMVectorSet(cameraPosition.x - shard.position.x, 0.0f, cameraPosition.z - shard.position.y, 0.0f));
		XMMATRIX pillar;
		pillar.r[0] = up * PILLAR_HEIGHT;
		pillar.r[1] = toCamera;
		pillar.r[2] = XMVector3Cross(up, toCamera) * PILLAR_WIDTH;
		pillar.r[3] = XMVectorSet(shard.position.x, PILLAR_HEIGHT / 2.0f, shard.position.y, 1.0f);
		world.AddGlow(&m_quad, pillar, Scale(SHARD_GLOW, 0.45f * markerAppear), MaterialKind::GlowBeam, 0.0f, phase);
	}
}

// 経験値の玉・回復の玉。
//   経験値の玉 … 金の小さな結晶（かけらのモデルを小さく）。ゆっくり回って、ときどき十字にきらめく。経験値の量（1 / 2 / 3）で少し大きくなる
//   回復の玉   … 桃色がかった白のハート（カメラを向けた板）。ゆっくり左右に揺れる
// 落ちた瞬間は小さく 2 回はねる。消える前の ORB_BLINK_SEC は、だんだん速く点滅しながら小さくなる（赤くはしない。色の役割を壊さない）。
// 吸い寄せられている間は点滅せず、尾（EmitOrbTrails）を引いて猫へ飛ぶ
void GameView::AddExpOrbs(const Game& game, RenderWorld& world, const Camera& camera) const
{
	for (const ExpOrb& orb : game.GetExpOrbs())
	{
		const float remainingSec = Game::GetOrbRemainingSec(orb);
		const float phase = orb.position.x * 1.3f + orb.position.y * 0.7f + static_cast<float>(orb.value) * 0.9f;

		// 消える前の点滅：残りが減るほど速く（周期 ORB_BLINK_SLOW_SEC → ORB_BLINK_FAST_SEC）。消えている半分は、小さく暗く残す（場所は見失わない）
		bool isBlinkOff = false;
		float fadeScale = 1.0f;
		if (remainingSec < Game::ORB_BLINK_SEC && orb.attractedPlayer < 0)
		{
			const float urgency = 1.0f - std::max(remainingSec, 0.0f) / Game::ORB_BLINK_SEC;
			const float period = ORB_BLINK_SLOW_SEC + (ORB_BLINK_FAST_SEC - ORB_BLINK_SLOW_SEC) * urgency;
			isBlinkOff = std::fmod(remainingSec, period) < period * 0.5f;
			fadeScale = 1.0f - ORB_BLINK_SHRINK * urgency;
		}

		// 出てきた瞬間：小さい所からふくらみ、2 回はねて着く（はねる高さは 1 回ごとに半分）
		const float appear = std::min(orb.ageSec / ORB_APPEAR_SEC, 1.0f);
		const float bounceProgress = orb.ageSec / ORB_BOUNCE_SEC;
		float bounce = 0.0f;
		if (bounceProgress < 1.0f)
		{
			const float hop = bounceProgress * 2.0f;
			const float hopIndex = std::floor(hop);
			bounce = ORB_BOUNCE_HEIGHT * std::pow(0.45f, hopIndex) * std::sin((hop - hopIndex) * XM_PI);
		}
		const float bob = std::sin(m_timeSec * ORB_BOB_SPEED + phase) * ORB_BOB_HEIGHT;
		const float height = ORB_HEIGHT + bob + bounce;
		const XMFLOAT3 position(orb.position.x, height, orb.position.y);
		const float dim = isBlinkOff ? ORB_BLINK_DIM : 1.0f;

		if (orb.isHeal)
		{
			// ハートは、カメラを向けた板。ゆっくり左右に傾いて揺れる（止まった絵でも「物」に見える）
			const float heartSize = ORB_HEART_SIZE * appear * fadeScale;
			const XMMATRIX tilt = XMMatrixRotationY(std::sin(m_timeSec * 2.2f + phase) * 0.25f);
			AddShape(world, tilt * MakeBillboard(position, heartSize, heartSize, camera), HEAL_ORB_COLOR, BlastStyle::Heart, dim);
			continue;
		}

		// 経験値の玉：金の結晶。量が多いほど少し大きい
		const float valueScale = 1.0f + ORB_VALUE_SIZE_STEP * static_cast<float>(std::clamp(orb.value, 1, 3) - 1);
		const float crystalScale = ORB_CRYSTAL_SCALE * valueScale * appear * fadeScale;
		Material crystal;
		crystal.baseColor = EXP_ORB_COLOR;
		crystal.metallic = 0.7f;
		crystal.roughness = 0.2f;
		crystal.emissive = Scale(EXP_ORB_GLOW, dim);
		world.AddMesh(&m_shard, XMMatrixScaling(crystalScale, crystalScale, crystalScale) * XMMatrixRotationX(0.35f)
			* XMMatrixRotationY(m_timeSec * ORB_SPIN_SPEED + phase) * XMMatrixTranslation(position.x, position.y, position.z), crystal, false);
		if (isBlinkOff)
		{
			continue;
		}
		// まわりの小さな光（大きな光の玉にしない。結晶の形を見せる）
		const float haloSize = ORB_HALO_SIZE * valueScale * appear;
		world.AddGlow(&m_quad, MakeBillboard(position, haloSize, haloSize, camera), Scale(EXP_ORB_HALO_COLOR, ORB_HALO_BRIGHTNESS), MaterialKind::GlowSoft);
		// ときどき十字にきらめく（玉ごとに時刻をずらす）。きらめいていない間は板を足さない（重くしない）
		const float twinkleWave = std::sin(m_timeSec * ORB_TWINKLE_SPEED + phase * 2.3f);
		if (twinkleWave > ORB_TWINKLE_THRESHOLD)
		{
			const float twinkle = (twinkleWave - ORB_TWINKLE_THRESHOLD) / (1.0f - ORB_TWINKLE_THRESHOLD);
			const float starSize = ORB_TWINKLE_SIZE * valueScale * (0.6f + 0.4f * twinkle);
			world.AddGlow(&m_quad, XMMatrixRotationY(phase) * MakeBillboard(XMFLOAT3(position.x, position.y + 0.05f, position.z), starSize, starSize, camera),
				EXP_ORB_TWINKLE_COLOR, MaterialKind::GlowStar, twinkle * twinkle);
		}
	}
}

bool GameView::IsTimingRecharging(const Game& game)
{
	// 「ためている最中」：使えない・強くなっている片道も残っていない・合体していない。
	// たまりきっている（決まってからリングが着くまでの短い間）は、ためている最中ではない
	return game.GetState() == GameState::Playing && !game.IsFused() && !game.IsTimingReady()
		&& game.GetBoostedTripsRemaining() == 0 && game.GetTimingCooldownProgress() < 1.0f;
}

bool GameView::IsTimingCueAllowed(const Game& game, int index)
{
	// 遊んでいる最中で、タイミング打ちが使える間だけ（IsTimingReady は合体中・強くなっている片道（Game::TIMING_BOOST_TRIPS = 1 回）・そのあと敵を 4 体倒すまで（練習は 2 秒）は false）。
	// 使えない間に押しどきの輪を出すと「押せば決まる」と読めてしまう。index は、ルールの側に猫ごとの「使えるか」が足されたときに使う
	(void)index;
	return game.GetState() == GameState::Playing && game.IsTimingReady();
}

void GameView::UpdateTimingCue(const Game& game, float deltaSec)
{
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		// 1 本目のリング（タイミング打ちが効くリング）から猫までの距離。前のフレームより縮んでいれば、こちらへ向かっている
		const float distance = Vec2::Distance(game.GetRingPosition(0), game.GetPlayer(i).position);
		const float moved = m_lastRingDistance[i] - distance;
		if (std::abs(moved) > CUE_MIN_MOVE && deltaSec > 0.0f)
		{
			m_isRingApproaching[i] = (moved > 0.0f);
			// 着いて折り返した瞬間は距離の変化が大きく跳ぶので、速さは近づいている間だけ測る
			if (moved > 0.0f)
			{
				m_ringSpeedEstimate = moved / deltaSec;
			}
		}
		m_lastRingDistance[i] = distance;
		m_cueArrivalSec[i] = (m_isRingApproaching[i] && m_ringSpeedEstimate > 0.0f) ? distance / m_ringSpeedEstimate : -1.0f;
	}
}

// 押しどきの手がかり：リングが猫に近づくにつれて、足元の輪の外から、その猫の色の細い輪が足元の輪へ縮む（音ゲームの判定の輪と同じ読み方）。
// タイミング打ちが使える間（Game::IsTimingReady）だけ出す。ふだんはうすく、押せば決まる間（Game::IsTimingWindowOpen）だけ少し明るくする。決まったときの派手な演出は TimingHit で出す
void GameView::AddTimingCue(const Game& game, RenderWorld& world) const
{
	if (m_cameraMode == CameraMode::Title)
	{
		return;
	}
	const float markerRingRadius = MARKER_SIZE * 0.5f * MARKER_RING_RATIO;
	const float plateRadius = markerRingRadius * CUE_START_SCALE;
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		// 押せば決まる間は、ルールの窓（Game::IsTimingWindowOpen。ふたつ目の輪がその猫に着くときも見ている）で決める。
		// 窓が開いているのに 1 本目のリングの見込みが外れている（2 本目が着く・着いた直後）ときは、足元の輪の大きさで明るく出す
		const bool isWindowOpen = game.IsTimingWindowOpen(i);
		const float arrivalSec = m_cueArrivalSec[i];
		const bool isApproaching = (arrivalSec >= 0.0f && arrivalSec <= CUE_LEAD_SEC);
		if (!IsTimingCueAllowed(game, i) || (!isApproaching && !isWindowOpen))
		{
			continue;
		}
		const float remaining = isApproaching ? arrivalSec / CUE_LEAD_SEC : 0.0f;
		const float radius = markerRingRadius + (plateRadius - markerRingRadius) * remaining;
		// 出始めは、すっと現れる（いきなり大きな輪が出ないように）
		const float fadeIn = std::clamp((1.0f - remaining) / 0.3f, 0.0f, 1.0f);
		const float brightness = isWindowOpen ? CUE_WINDOW_BRIGHTNESS : CUE_BRIGHTNESS * fadeIn;
		const XMFLOAT3 catColor = (i == 0) ? BLACK_CAT_MARKER_COLOR : CAT_PALETTES[i].light;
		const Vec2 position = game.GetPlayer(i).position;
		const float diameter = plateRadius * 2.0f;
		AddShape(world, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(position.x, MARKER_HEIGHT + 0.005f, position.y),
			Scale(catColor, brightness), BlastStyle::Cue, radius / plateRadius);
	}
}

void GameView::AddShape(RenderWorld& world, const XMMATRIX& matrix, const XMFLOAT3& color, BlastStyle style, float progress) const
{
	world.AddGlow(&m_quad, matrix, color, MaterialKind::GlowBlast, progress, static_cast<float>(style) * BLAST_STYLE_STRIDE);
}

// 猫の足元の輪の外に、細い金の弧（金 = リング・強化の色）。HUD には足さず、目が向いている足元だけで「今タイミング打ちが使えるか」を伝える。
//   使える間：出さない（満ちた瞬間の小さな光だけ）/ 強くなっている間：明るい弧（強くなる片道は 1 回だけ）/
//   待ちの 2 秒：12 時から時計回りに満ちていく弧
void GameView::AddTimingArcs(const Game& game, RenderWorld& world) const
{
	if (m_cameraMode == CameraMode::Title || game.IsFused() || game.GetState() != GameState::Playing)
	{
		return;
	}
	float fill = 1.0f;
	float brightness = 0.0f;
	float sizeScale = 1.0f;
	if (game.IsTimingReady())
	{
		// 使える間は弧を出さない（弧が有る = 今は使えない、弧が無い = 使える、の 2 つに絞る）。
		// たまりきった瞬間（切り札が戻った）は、満ちた弧を明るく光らせ、少し外へ広げながら消す（目の端でも分かるように）
		const float age = std::clamp(m_timingReadyFlashSec / TIMING_ARC_FLASH_SEC, 0.0f, 1.0f);
		const float flash = 1.0f - age;
		brightness = TIMING_ARC_FLASH_BRIGHTNESS * flash * flash;
		sizeScale = 1.0f + TIMING_ARC_FLASH_GROW * age;
		if (brightness <= 0.0f)
		{
			return;
		}
	}
	else if (IsTimingRecharging(game))
	{
		// たまり具合（9 回目：敵を倒してためる。0～1）だけで、12 時から時計回りに満ちる弧
		fill = game.GetTimingCooldownProgress();
		brightness = TIMING_ARC_COOLDOWN_BRIGHTNESS;
	}
	else
	{
		// 強くなっている間（決まってからリングが着くまでの、強くなる直前も含む）。
		// 強くなる片道が 1 回だけになったので、「最後の片道は暗く」はやめた（残すと、本当に強い間のほうが暗くなる）
		brightness = TIMING_ARC_BOOSTED_BRIGHTNESS;
	}
	const float diameter = TIMING_ARC_RADIUS / TIMING_ARC_PLATE_RATIO * 2.0f * sizeScale;
	for (int i = 0; i < Game::PLAYER_COUNT; i++)
	{
		const Vec2 position = game.GetPlayer(i).position;
		AddShape(world, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(position.x, MARKER_HEIGHT + 0.003f, position.y),
			Scale(RING_COLOR, brightness), BlastStyle::TimingArc, fill);
	}
}

// 弾を撃つ敵の「構え」：敵の足元から撃つ向きへ、地面に細い赤～橙の線（敵の攻撃の色）。構えが進むほど濃く・少し太く、先はうすく消える。
// 長さは弾が約 1 秒で飛ぶ距離。予告円（面・満ちる・太い外枠）と見分けがつくよう、円ではなく線にする。白は使わない
void GameView::AddAimLines(const Game& game, RenderWorld& world) const
{
	if (game.GetState() == GameState::GameOver)
	{
		return;
	}
	for (const Enemy& enemy : game.GetEnemies())
	{
		const float progress = enemy.GetAimProgress();
		if (progress <= 0.0f || enemy.GetKind() == EnemyKind::Boss)
		{
			continue;
		}
		const Vec2 direction = enemy.GetAimDirection();
		// 線の根元は敵の体の下（体のふちの少し内側）から出す
		const Vec2 start = enemy.GetPosition() + direction * (enemy.GetSpec().radius * 0.6f);
		const Vec2 center = start + direction * (AIM_LINE_LENGTH * 0.5f);
		const XMMATRIX matrix = XMMatrixScaling(AIM_LINE_WIDTH, 1.0f, AIM_LINE_LENGTH) * XMMatrixRotationY(YawFromDirection(direction))
			* XMMatrixTranslation(center.x, AIM_LINE_HEIGHT, center.y);
		const XMFLOAT3 color = LerpPoint(ENEMY_BULLET_COLOR, ENEMY_BULLET_HOT_COLOR, progress);
		const float brightness = AIM_LINE_BRIGHTNESS_MIN + (AIM_LINE_BRIGHTNESS_MAX - AIM_LINE_BRIGHTNESS_MIN) * progress;
		AddShape(world, matrix, Scale(color, brightness), BlastStyle::Aim, progress);
	}
}

void GameView::UpdateBindMarks(const Game& game, float deltaSec)
{
	// 1 回目ははさまれている敵だけ、2 回目はそれ以外の敵で、前のフレームの輪を追いかける
	// （はさまれていない敵が、すぐ横の「はさまれている敵の輪」を先に取ってしまわないように）
	std::vector<bool> isMatched(m_bindMarks.size(), false);
	for (int pass = 0; pass < 2; pass++)
	{
		for (const Enemy& enemy : game.GetEnemies())
		{
			const bool isBound = enemy.IsPressed() && !enemy.IsDying();
			if (isBound != (pass == 0))
			{
				continue;
			}
			size_t nearest = m_bindMarks.size();
			float nearestDistance = BIND_TRACK_DISTANCE;
			for (size_t i = 0; i < m_bindMarks.size(); i++)
			{
				const float distance = Vec2::Distance(m_bindMarks[i].position, enemy.GetPosition());
				if (!isMatched[i] && distance < nearestDistance)
				{
					nearest = i;
					nearestDistance = distance;
				}
			}
			if (nearest == m_bindMarks.size())
			{
				// 新しくはさまれた敵：外から締まる輪を作る
				if (isBound)
				{
					m_bindMarks.push_back({ enemy.GetPosition(), 0.0f, -1.0f });
					isMatched.push_back(true);
				}
				continue;
			}
			BindMark& mark = m_bindMarks[nearest];
			isMatched[nearest] = true;
			mark.position = enemy.GetPosition();
			if (isBound)
			{
				// ほどけている途中で、またはさまれたら、締め直す
				if (mark.releaseSec >= 0.0f)
				{
					mark.boundSec = 0.0f;
					mark.releaseSec = -1.0f;
				}
				else
				{
					mark.boundSec += deltaSec;
				}
			}
			else
			{
				mark.releaseSec = (mark.releaseSec < 0.0f) ? 0.0f : mark.releaseSec + deltaSec;
			}
		}
	}
	// 追いかける敵がいなくなった輪（倒された・消えた）も、その場でほどいて消す
	for (size_t i = 0; i < m_bindMarks.size(); i++)
	{
		if (!isMatched[i])
		{
			m_bindMarks[i].releaseSec = (m_bindMarks[i].releaseSec < 0.0f) ? 0.0f : m_bindMarks[i].releaseSec + deltaSec;
		}
	}
	m_bindMarks.erase(std::remove_if(m_bindMarks.begin(), m_bindMarks.end(),
		[](const BindMark& mark) { return mark.releaseSec >= BIND_UNRAVEL_SEC; }), m_bindMarks.end());
}

// 「はさまれて撃てない」：敵の足元に金の細い輪（金 = 2 体の線が効いているしるし。赤橙・紫・水色は使わない）。
// はさんだ瞬間に外から縮んで締まり（0.2 秒）、はさんでいる間はゆっくり脈打ち、外れたら切れはしにほどけて消える。
// あわせて、2 体を結ぶ線の、その敵に近い所を少しだけ金に明るくする（線が効いていると分かるように）
void GameView::AddBindMarks(const Game& game, RenderWorld& world, const Camera& camera) const
{
	if (game.GetState() == GameState::GameOver)
	{
		return;
	}
	const float plateRadius = Enemy::GetSpec(EnemyKind::Ranged).radius * BIND_PLATE_RATIO;
	const float diameter = plateRadius * 2.0f;
	const Vec2 position1 = game.GetPlayer(0).position;
	const Vec2 line = game.GetPlayer(1).position - position1;
	const float lineLengthSq = line.LengthSquared();
	for (const BindMark& mark : m_bindMarks)
	{
		float param = 0.0f;
		float brightness = BIND_BRIGHTNESS;
		float threadGlow = 0.0f;
		if (mark.releaseSec < 0.0f)
		{
			// 締まる：外（板のふち）から、締まりきった半径へ。速く縮んで、最後にゆっくり止まる
			const float tighten = std::clamp(mark.boundSec / BIND_TIGHTEN_SEC, 0.0f, 1.0f);
			const float eased = 1.0f - (1.0f - tighten) * (1.0f - tighten);
			param = 1.0f + (BIND_TIGHT_RADIUS - 1.0f) * eased;
			// 締まった瞬間がいちばん明るく、そこから 0.2 秒でふだんの明るさへ。ふだんはゆっくり脈打つ
			const float flash = 1.0f - std::clamp((mark.boundSec - BIND_TIGHTEN_SEC) / BIND_TIGHTEN_SEC, 0.0f, 1.0f);
			const float pulse = 1.0f + BIND_PULSE_DEPTH * std::sin(mark.boundSec * BIND_PULSE_SPEED);
			brightness = BIND_BRIGHTNESS * pulse + (BIND_FLASH_BRIGHTNESS - BIND_BRIGHTNESS) * flash * tighten;
			threadGlow = std::min(tighten * 2.0f, 1.0f);
		}
		else
		{
			param = 1.0f + std::clamp(mark.releaseSec / BIND_UNRAVEL_SEC, 0.0f, 1.0f);
		}
		AddShape(world, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(mark.position.x, MARKER_HEIGHT + 0.006f, mark.position.y),
			Scale(RING_COLOR, brightness), BlastStyle::Bind, param);

		// 線の上の、その敵にいちばん近い点に、小さな金の明るみ
		if (threadGlow > 0.0f && lineLengthSq > 0.0f && !game.IsFused())
		{
			const float ratio = std::clamp((mark.position - position1).Dot(line) / lineLengthSq, 0.0f, 1.0f);
			const XMFLOAT3 onLine = ToWorld(position1 + line * ratio, RING_HEIGHT);
			world.AddGlow(&m_quad, MakeBillboard(onLine, BIND_THREAD_GLOW_SIZE, BIND_THREAD_GLOW_SIZE, camera),
				Scale(RING_COLOR, BIND_THREAD_GLOW_BRIGHTNESS * threadGlow), MaterialKind::GlowSoft);
		}
	}
}

// 結びの糸で切った瞬間：2 体を結ぶ線と同じ向きの、短い金の切り傷の光（カメラを向けた細長い板 1 枚、0.15 秒）
void GameView::AddSlashes(RenderWorld& world, const Camera& camera) const
{
	const XMFLOAT3 cameraPosition = camera.GetPosition();
	for (const Slash& slash : m_slashes)
	{
		const XMFLOAT3 middle = ToWorld(slash.position, RING_HEIGHT);
		const XMVECTOR along = XMVectorSet(slash.direction.x, 0.0f, slash.direction.y, 0.0f);
		const XMVECTOR toCamera = XMVector3Normalize(XMLoadFloat3(&cameraPosition) - XMLoadFloat3(&middle));
		const XMVECTOR acrossRaw = XMVector3Cross(along, toCamera);
		if (XMVectorGetX(XMVector3LengthSq(acrossRaw)) < MIN_RING_CAMERA_SIDE_SQ)
		{
			continue;
		}
		XMMATRIX matrix;
		matrix.r[0] = along * SLASH_LENGTH;
		matrix.r[1] = XMVectorSetW(toCamera, 0.0f);
		matrix.r[2] = XMVectorSetW(XMVector3Normalize(acrossRaw) * SLASH_WIDTH, 0.0f);
		matrix.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);
		AddShape(world, matrix, Scale(RING_COLOR, SLASH_BRIGHTNESS), BlastStyle::Slash, slash.ageSec / SLASH_LIFE_SEC);
	}
}

// はさみ雷の落ちる所：たまりきった間だけ、2 体の真ん中の地面に淡い金の輪を出し、脈打たせる（「敵をこの輪に入れれば落ちる」）。
// たまっている途中は出さない。落ちる瞬間の雷は LightningStruck の演出
// （前は、敵の予告と同じ GlowAoe の板を淡い金で塗っていて、明るさが変わるだけで「たまっている」が読めなかった）
void GameView::AddPincerMarker(const Game& game, RenderWorld& world) const
{
	if (game.GetUpgradeLevel(UpgradeKind::PincerLightning) <= 0 || game.GetState() == GameState::GameOver)
	{
		return;
	}
	// たまっている途中は出さない（2 体の真ん中 = はさんだ敵の赤い予告と同じ所に、金の輪が重なって「赤 = 危ない」が崩れていた）。
	// たまりきって「真ん中に敵が来たら落ちる」間だけ、脈打つ輪を出す
	const float charge = std::clamp(game.GetPincerCharge(), 0.0f, 1.0f);
	if (charge < PINCER_FULL_CHARGE)
	{
		return;
	}
	const Vec2 center = game.GetPincerCenter();
	const float diameter = Game::PINCER_RADIUS * 2.0f;
	AddShape(world, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(center.x, GROUND_DECAL_HEIGHT, center.y),
		Scale(LIGHTNING_COLOR, PINCER_MARK_BRIGHTNESS), BlastStyle::Charge, charge);
}

float GameView::GetTensionAmount(const Game& game) const
{
	// 持っていないとき・合体中は、ルールの側が 0 を返す
	return game.GetTensionAmount();
}

// 猫の真下の地面に出す目印。輪が「体のある場所」、三角が「弾の飛ぶ向き」を示す。
// 猫は浮いていて影は斜めに落ちるので、これが無いと、予告円の中にいるのか外にいるのかが分かりにくい
void GameView::AddPlayerMarker(const PlayerState& player, int index, bool isInDanger, RenderWorld& world) const
{
	// 光は足し算で重なるので、描く順番では上に出せない。予告円の中にいる間は、輪を明るくして、赤い塗りに負けないようにする
	const float brightness = MARKER_BRIGHTNESS * (isInDanger ? MARKER_DANGER_BOOST : 1.0f);
	// 板は奥（+Z）の側に三角が出る。狙っている向きへ Y 軸まわりに回す
	const XMMATRIX matrix = XMMatrixScaling(MARKER_SIZE, 1.0f, MARKER_SIZE)
		* XMMatrixRotationY(YawFromDirection(player.aim))
		* XMMatrixTranslation(player.position.x, MARKER_HEIGHT, player.position.y);
	// 黒猫の青紫は、同じ明るさを掛けても、白猫の水色より暗く・細く見えるので、黒猫の輪だけ明るい色にする（2 体の輪が同じ強さで読めるように）
	const XMFLOAT3 markerColor = (index == 0) ? BLACK_CAT_MARKER_COLOR : CAT_PALETTES[index].light;
	world.AddGlow(&m_quad, matrix, Scale(markerColor, brightness), MaterialKind::GlowMarker, 0.0f, static_cast<float>(index) * 2.1f);
}

void GameView::AddBlasts(RenderWorld& world) const
{
	for (const Blast& blast : m_blasts)
	{
		// 近くに、自分より新しい同じ部品がもう 2 つあれば、描かない（古いほうから消える。輪が広がりきる前でも、重なりを減らすほうを優先する）
		int newerNearbyCount = 0;
		for (const Blast& other : m_blasts)
		{
			if (&other != &blast && other.style == blast.style && other.ageSec < blast.ageSec && Vec2::Distance(other.center, blast.center) < BLAST_CROWD_DISTANCE)
			{
				newerNearbyCount++;
			}
		}
		if (newerNearbyCount >= MAX_CROWDED_BLAST_COUNT)
		{
			continue;
		}

		// 部品の番号と、模様のずらし（場所から作る。0～BLAST_SEED_RANGE）を 1 つの値にまとめてシェーダーへ渡す
		const float seedSource = std::abs(blast.center.x * 7.31f + blast.center.y * 3.17f);
		const float seed = seedSource - std::floor(seedSource / BLAST_SEED_RANGE) * BLAST_SEED_RANGE;
		const float phase = static_cast<float>(blast.style) * BLAST_STYLE_STRIDE + seed;
		// しみは、輪より少し下に置く（重なったときに、ちらつかないように）
		const float height = (blast.style == BlastStyle::Stain) ? BLAST_HEIGHT - 0.01f : BLAST_HEIGHT;
		const float diameter = blast.radius * 2.0f;
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(blast.center.x, height, blast.center.y),
			blast.color, MaterialKind::GlowBlast, blast.ageSec / blast.lifeSec, phase);
	}
}

void GameView::AddCores(RenderWorld& world, const Camera& camera) const
{
	// ① 白い芯：十字の光。出た瞬間がいちばん大きく、すぐ縮んで消える（真ん中をすぐ空ける）
	for (const Core& core : m_cores)
	{
		const float remaining = 1.0f - core.ageSec / core.lifeSec;
		const float size = core.size * (0.5f + 0.5f * remaining);
		world.AddGlow(&m_quad, camera.MakeBillboard(core.position, size, size), core.color, MaterialKind::GlowStar, remaining);
	}
}

void GameView::AddDebris(RenderWorld& world) const
{
	for (const Debris& piece : m_debris)
	{
		// 寿命の終わりに小さくして消す
		const float lifeFraction = piece.ageSec / piece.lifeSec;
		const float shrinkStart = piece.isJelly ? JELLY_DEBRIS_SHRINK_FRACTION : DEBRIS_SHRINK_FRACTION;
		const float shrink = 1.0f - std::clamp((lifeFraction - shrinkStart) / (1.0f - shrinkStart), 0.0f, 1.0f);
		const float size = piece.size * shrink;
		if (size <= 0.0f)
		{
			continue;
		}
		const XMMATRIX placement = XMMatrixRotationX(piece.pitchRad) * XMMatrixRotationY(piece.yawRad)
			* XMMatrixTranslation(piece.position.x, piece.position.y, piece.position.z);
		Material material;
		material.baseColor = piece.color;
		if (piece.isJelly)
		{
			// ゼリーのかたまり：平たくちぎれた形（丸い玉は弾に見える）。つやを消し、光は弱く（敵の色がかすかに読める程度）
			material.roughness = JELLY_DEBRIS_ROUGHNESS;
			material.emissive = Scale(piece.color, JELLY_DEBRIS_GLOW);
			world.AddMesh(&m_sphere, XMMatrixScaling(size * JELLY_DEBRIS_STRETCH_X, size * JELLY_DEBRIS_STRETCH_Y, size * JELLY_DEBRIS_STRETCH_Z) * placement, material, false);
		}
		else
		{
			// 石のかけら：とがった小さなかけら（合体のかけらのモデルを、暗い石の色で使い回す）。光らせない
			material.roughness = 0.9f;
			world.AddMesh(&m_shard, XMMatrixScaling(size, size, size) * placement, material, false);
		}
	}
}

void GameView::AddBolts(RenderWorld& world, const Camera& camera) const
{
	const XMFLOAT3 cameraPosition = camera.GetPosition();
	for (const Bolt& bolt : m_bolts)
	{
		// 縦に立てた板を、カメラのほうへ向ける（上下は傾けない。傾けると、足元が敵からずれて見える）
		const XMFLOAT3 middle = ToWorld(bolt.position, BOLT_HEIGHT / 2.0f);
		const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
		const XMVECTOR toCamera = XMVector3Normalize(XMVectorSet(cameraPosition.x - middle.x, 0.0f, cameraPosition.z - middle.z, 0.0f));
		const XMVECTOR across = XMVector3Cross(up, toCamera);

		XMMATRIX matrix;
		matrix.r[0] = up * BOLT_HEIGHT;
		matrix.r[1] = toCamera;
		matrix.r[2] = across * BOLT_WIDTH;
		matrix.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);

		// 落ちた瞬間の 1～2 コマだけ白く、その後は淡い金で、すぐ暗くなる（雷は強化 = 金の役割。白い柱が 0.2 秒以上残らないように）
		const float remaining = 1.0f - bolt.ageSec / bolt.lifeSec;
		const XMFLOAT3 boltColor = (bolt.ageSec < BOLT_WHITE_SEC) ? BOLT_FLASH_COLOR : Scale(LIGHTNING_COLOR, remaining * remaining);
		world.AddGlow(&m_quad, matrix, boltColor, MaterialKind::GlowBolt, remaining, bolt.shapePhase);
	}
}

void GameView::AddRing(const Game& game, RenderWorld& world, const Camera& camera) const
{
	// ゲームオーバーの間は、リングと光の糸を消す（2 体の力が抜けて、つながりが切れたと見せる。重なった顔をリングが貫かないように）
	if (game.GetState() == GameState::GameOver)
	{
		return;
	}
	const Vec2 position1 = game.GetPlayer(0).position;
	const Vec2 position2 = game.GetPlayer(1).position;
	const Vec2 line = position2 - position1;
	const float lineLength = line.Length();
	// リングの輪（「ふたつ目の輪」を持っていれば 2 本。2 本目は逆向きに走る）
	for (int ringIndex = 0; ringIndex < game.GetRingCount(); ringIndex++)
	{
		AddRingModel(game, ringIndex, world, camera);
	}
	const XMFLOAT3 cameraPosition = camera.GetPosition();

	// 2体を結ぶ光の糸。リングがこの上を往復することを、目で追えるようにする
	if (lineLength > 0.001f)
	{
		const XMFLOAT3 middle = ToWorld(Vec2::Lerp(position1, position2, 0.5f), RING_HEIGHT);
		const XMVECTOR along = XMVectorSet(line.x, 0.0f, line.y, 0.0f);
		const XMVECTOR toCamera = XMVector3Normalize(XMLoadFloat3(&cameraPosition) - XMLoadFloat3(&middle));

		// 糸の幅の向きは、糸にもカメラへの向きにも垂直に取る（どこから見ても、糸の面がこちらを向く）
		const XMVECTOR across = XMVector3Normalize(XMVector3Cross(along, toCamera));
		constexpr float BEAM_WIDTH = 0.22f;
		// 張りつめ：離れるほど、糸を明るく・少し太くする（「離れると強い」を絵で見せる）
		const float tension = GetTensionAmount(game);
		XMMATRIX beam;
		beam.r[0] = along;
		beam.r[1] = XMVectorSetW(toCamera, 0.0f);
		beam.r[2] = XMVectorSetW(across * (BEAM_WIDTH * (1.0f + TENSION_BEAM_WIDEN * tension)), 0.0f);
		beam.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);
		world.AddGlow(&m_quad, beam, Scale(RING_COLOR, 0.35f * (1.0f + TENSION_BEAM_BRIGHTEN * tension)), MaterialKind::GlowBeam, 0.0f, lineLength);

		// 結びの糸：ふだんの光の糸のまわりに、両はしの猫の色から真ん中の金へ移る、太めのうすい 2 本の帯（半分ずつ）を重ねる。
		// 糸に沿って流れる粒（EmitThreadMotes）と合わせて、「ふだんの糸」と見分ける。赤にはしない
		if (game.GetUpgradeLevel(UpgradeKind::BindingThread) > 0 && !game.IsFused())
		{
			for (int half = 0; half < Game::PLAYER_COUNT; half++)
			{
				const Vec2 from = (half == 0) ? position1 : position2;
				const XMFLOAT3 halfMiddle = ToWorld(Vec2::Lerp(from, Vec2::Lerp(position1, position2, 0.5f), 0.5f), RING_HEIGHT);
				const XMVECTOR halfAlong = along * 0.5f;
				XMMATRIX band;
				band.r[0] = halfAlong;
				band.r[1] = XMVectorSetW(toCamera, 0.0f);
				band.r[2] = XMVectorSetW(across * THREAD_BAND_WIDTH, 0.0f);
				band.r[3] = XMVectorSet(halfMiddle.x, halfMiddle.y, halfMiddle.z, 1.0f);
				const XMFLOAT3 catColor = (half == 0) ? BLACK_CAT_MARKER_COLOR : CAT_PALETTES[half].light;
				world.AddGlow(&m_quad, band, Scale(catColor, THREAD_BAND_BRIGHTNESS), MaterialKind::GlowBeam, 0.0f, lineLength * 0.5f + static_cast<float>(half) * 7.0f);
			}
		}
	}
}

// 結びの糸に沿って、両はしの猫から真ん中へ流れていく粒（猫の色 → 金）。糸が「生きている」ように見せる
void GameView::EmitThreadMotes(const Game& game)
{
	if (game.GetUpgradeLevel(UpgradeKind::BindingThread) <= 0 || game.IsFused() || game.GetState() != GameState::Playing)
	{
		return;
	}
	if (m_random.NextFloat() > THREAD_MOTE_CHANCE)
	{
		return;
	}
	const Vec2 position1 = game.GetPlayer(0).position;
	const Vec2 position2 = game.GetPlayer(1).position;
	const Vec2 line = position2 - position1;
	if (line.LengthSquared() < 0.01f)
	{
		return;
	}
	// どちらの猫の側から出すか、と、その猫からの距離の割合（はしの近く）。真ん中へ向かって流す
	const int side = (m_random.NextFloat() < 0.5f) ? 0 : 1;
	const float startRatio = m_random.NextRange(0.05f, 0.2f);
	const float ratio = (side == 0) ? startRatio : 1.0f - startRatio;
	const Vec2 start = position1 + line * ratio;
	const Vec2 toMiddle = (Vec2::Lerp(position1, position2, 0.5f) - start).Normalized();
	const XMFLOAT3 catColor = (side == 0) ? BLACK_CAT_MARKER_COLOR : CAT_PALETTES[side].light;
	// 猫の色と金を半々に混ぜた色（はしは猫の色、真ん中は金に見える）
	const XMFLOAT3 moteColor = LerpPoint(Scale(catColor, 0.55f), Scale(RING_COLOR, 0.45f), m_random.NextFloat());
	const XMFLOAT3 velocity(toMiddle.x * THREAD_MOTE_SPEED, 0.0f, toMiddle.y * THREAD_MOTE_SPEED);
	m_particles.EmitOne(ToWorld(start, RING_HEIGHT + m_random.NextRange(-0.05f, 0.05f)), velocity, moteColor, THREAD_MOTE_LIFE_SEC, THREAD_MOTE_SIZE, 0.0f);
}

// リングの輪 1 本（モデルと、まわりの光）。ringIndex は Game::GetRingPosition と同じ番号
void GameView::AddRingModel(const Game& game, int ringIndex, RenderWorld& world, const Camera& camera) const
{
	const Vec2 position1 = game.GetPlayer(0).position;
	const Vec2 line = game.GetPlayer(1).position - position1;
	const float lineLength = line.Length();
	const Vec2 ringPosition = game.GetRingPosition(ringIndex);
	const XMFLOAT3 ringWorld = ToWorld(ringPosition, RING_HEIGHT);

	// 輪の進む向き（地面の上）。ふだんは 2 体を結ぶ線の向き、合体している間は猫のまわりを回っていく向き（猫からリングへの向きを 90 度回した向き）
	Vec2 travel = (lineLength > 0.0f) ? line * (1.0f / lineLength) : Vec2(0.0f, 1.0f);
	if (game.IsFused())
	{
		const Vec2 fromCat = ringPosition - position1;
		const Vec2 tangent(-fromCat.y, fromCat.x);
		if (tangent.LengthSquared() > 0.0f)
		{
			travel = tangent.Normalized();
		}
	}

	// 輪の軸（穴の向き）は、進む向きから、カメラのほうへ RING_TILT_RAD だけ倒す。
	// カメラはいつも 2 体を結ぶ線を画面の横向きに見るので、進む向きに穴を向けて立てただけでは、輪がいつも真横から見えて「光る縦の棒」になった。
	// カメラへ倒しておけば、どの向きに進んでいても、どのカメラ（遊ぶとき・タイトル）でも、楕円の穴が見える。少しだけ揺らして、回っている感じを出す
	const XMFLOAT3 cameraPosition = camera.GetPosition();
	const XMVECTOR toCameraRaw = XMLoadFloat3(&cameraPosition) - XMLoadFloat3(&ringWorld);
	// 輪は表裏の区別がないので、進む向きがカメラから遠ざかる側なら、逆向きとして扱う（カメラへ倒した軸が、進む向きの成分で打ち消されて、
	// 穴が細くつぶれて見えるのを防ぐ。合体中に、猫のまわりを奥へ回っていくときに起きた）
	XMVECTOR travelDirection = XMVectorSet(travel.x, 0.0f, travel.y, 0.0f);
	if (XMVectorGetX(XMVector3Dot(travelDirection, toCameraRaw)) < 0.0f)
	{
		travelDirection = -travelDirection;
	}
	// カメラへの向きから、進む向きの成分を除く（進む向きと直角な「カメラ側」の向き）。カメラが進む向きの真上・真後ろにいて決まらないときは、真上を使う
	XMVECTOR cameraSide = toCameraRaw - travelDirection * XMVector3Dot(toCameraRaw, travelDirection);
	cameraSide = (XMVectorGetX(XMVector3LengthSq(cameraSide)) > MIN_RING_CAMERA_SIDE_SQ) ? XMVector3Normalize(cameraSide) : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
	const float tiltRad = RING_TILT_RAD + RING_WOBBLE_RAD * std::sin(m_timeSec * RING_WOBBLE_SPEED);
	const XMVECTOR axis = XMVector3Normalize(travelDirection * std::cos(tiltRad) + cameraSide * std::sin(tiltRad));
	// 輪のモデルは Y 軸が穴の向き。行列の 2 行目を軸にして、残りの 2 行を軸に直角な向きで作る（行列式が正になる順で）
	const XMVECTOR ringSide = XMVector3Normalize(XMVector3Cross(travelDirection, cameraSide));
	const XMVECTOR ringThird = XMVector3Cross(ringSide, axis);

	Material ringMaterial;
	ringMaterial.baseColor = XMFLOAT3(1.0f, 0.78f, 0.35f);
	ringMaterial.metallic = 1.0f;
	ringMaterial.roughness = 0.22f;
	// 輪の面の光は、金に見える明るさに抑える（RING_COLOR のままだと、トーンマップで白く飛んで白い棒に見えた）
	// タイミング打ちで強くなっている片道は、金を濃く（大きさはルールが Game::TIMING_SIZE_SCALE = 1.4 倍にしている）
	const bool isBoosted = game.IsRingBoosted();
	ringMaterial.emissive = isBoosted ? Scale(RING_SURFACE_COLOR, BOOSTED_RING_SURFACE_SCALE) : RING_SURFACE_COLOR;

	// 強化で当たり判定が大きくなったら、見た目も同じ割合で大きくする（モデルは元の大きさで作ってある）
	const float sizeRatio = game.GetRingRadius() / Game::RING_RADIUS;
	XMMATRIX ringMatrix;
	ringMatrix.r[0] = ringSide * sizeRatio;
	ringMatrix.r[1] = axis * sizeRatio;
	ringMatrix.r[2] = ringThird * sizeRatio;
	ringMatrix.r[3] = XMVectorSet(ringWorld.x, ringWorld.y, ringWorld.z, 1.0f);
	world.AddMesh(&m_ringMesh, ringMatrix, ringMaterial);

	// 輪のまわりのぼんやりした光と、地面を照らす光
	const float pulse = 0.9f + 0.1f * std::sin(m_timeSec * 11.0f);
	const float glowSize = 2.6f * sizeRatio;
	// 張りつめを持っていれば、離れるほどリングのまわりの光も強くする
	const float haloScale = (isBoosted ? BOOSTED_RING_HALO_SCALE : 1.0f) * (1.0f + TENSION_HALO_BRIGHTEN * GetTensionAmount(game));
	world.AddGlow(&m_quad, MakeBillboard(ringWorld, glowSize, glowSize, camera), Scale(RING_COLOR, RING_HALO_BRIGHTNESS * pulse * haloScale), MaterialKind::GlowSoft);
	world.AddPointLight(ringWorld, 5.5f, Scale(RING_COLOR, RING_LIGHT_BRIGHTNESS * pulse));
}

void GameView::AddEnemies(const Game& game, RenderWorld& world) const
{
	// 予告の間だけ光る水晶を持つ敵（よろいの敵）の、予告の進み具合。予告 1 つにつき、中心にいちばん近い 1 体だけを持ち主とみなす。
	// （前は「半径が同じで、中心が近い敵」を全部光らせたので、くっついた 2 体の両方のトゲが光り、予告を出していない敵まで攻撃するように見えた）
	const std::vector<Enemy>& enemies = game.GetEnemies();
	std::vector<float> castProgressOf(enemies.size(), 0.0f);
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		size_t ownerIndex = enemies.size();
		float ownerDistance = warning.radius;	// 予告の半径より遠い敵は、持ち主とみなさない
		for (size_t i = 0; i < enemies.size(); i++)
		{
			const Enemy& candidate = enemies[i];
			if (candidate.GetKind() == EnemyKind::Boss)
			{
				continue;
			}
			const XMFLOAT3& castColor = ENEMY_LOOKS[static_cast<int>(candidate.GetKind())].castColor;
			const bool glowsOnlyWhenCasting = (castColor.x + castColor.y + castColor.z) > 0.0f;
			const float distance = Vec2::Distance(warning.center, candidate.GetPosition());
			if (glowsOnlyWhenCasting && warning.radius == candidate.GetSpec().castRadius && distance < ownerDistance)
			{
				ownerIndex = i;
				ownerDistance = distance;
			}
		}
		if (ownerIndex < enemies.size())
		{
			castProgressOf[ownerIndex] = std::max(castProgressOf[ownerIndex], std::min(warning.elapsedSec / game.GetAoeWarningSec(), 1.0f));
		}
	}

	for (size_t enemyIndex = 0; enemyIndex < enemies.size(); enemyIndex++)
	{
		const Enemy& enemy = enemies[enemyIndex];
		// ボスは BossView が描く
		if (enemy.GetKind() == EnemyKind::Boss)
		{
			continue;
		}
		const float radius = enemy.GetSpec().radius;

		// 出てくるときは、地面から縦に伸び上がり（前半）、小さく跳ねて、つぶれて着地する（後半）。見た目だけで、当たり判定・出る時刻は変えない。
		// （前は、ふくらんで少し行き過ぎるだけで、「緑の平たい染みから出てくるだけ」に見えた）
		const float spawn = enemy.GetSpawnProgress();
		const float rise = std::min(spawn / SPAWN_RISE_FRACTION, 1.0f);
		const float hopProgress = std::clamp((spawn - SPAWN_RISE_FRACTION) / (1.0f - SPAWN_RISE_FRACTION), 0.0f, 1.0f);
		constexpr float HOP_AIR_FRACTION = 0.7f;	// 跳ねる部分のうち、宙にいる割合（残りで着地してつぶれる）
		const float spawnScale = rise;
		const float spawnHeight = SPAWN_HOP_HEIGHT * std::sin(std::min(hopProgress / HOP_AIR_FRACTION, 1.0f) * XM_PI);
		const float landProgress = std::clamp((hopProgress - HOP_AIR_FRACTION) / (1.0f - HOP_AIR_FRACTION), 0.0f, 1.0f);
		// ネズミは縦に伸ばさない（伸ばすと耳が長くなってウサギに見えた）。全体が同じ割合でふくらんで出て、跳ねて、着地で少しつぶれる
		const float spawnTall = 1.0f - SPAWN_LAND_SQUASH * std::sin(landProgress * XM_PI);

		// 倒されたら、まず 0.05 秒で縦 0.6 倍・横 1.4 倍までつぶれ（溜め）、そこで、はじけてすぐ消える（解放は EnemyBurst の破片と輪）
		const float death = enemy.GetDeathProgress();
		// つぶし方も消え方も、本当の時間（ヒットストップ中も進む。はじける EnemyBurst と同じ時計）とゲームの時間の、進んでいるほうを使う。
		// ゲームの時間だけで消すと、ヒットストップの間は止まるので、破片と輪が出た後も、つぶれた体が残っていた
		float squashAmount = Ease(death / KILL_SQUASH_END);
		float pop = std::clamp((death - KILL_SQUASH_END) / (KILL_POP_END - KILL_SQUASH_END), 0.0f, 1.0f);
		// 9 回目の「ため → はじけ」：倒した瞬間（本当の時間）を覚えていれば、ゲームの時間ではなく、こちらで動かす。
		// 止まっている間（burstSec まで）は白く光ったまま、少しふくらんで横に震え、明けた瞬間に一気に縮んで消える（同じ瞬間に破片がはじける）
		const KillSquash* killMoment = nullptr;
		if (enemy.IsDying())
		{
			for (const KillSquash& squash : m_killSquashes)
			{
				if (Vec2::Distance(squash.position, enemy.GetPosition()) < SAME_PLACE_DISTANCE)
				{
					killMoment = &squash;
				}
			}
		}
		float killWhite = 0.0f;
		Vec2 trembleOffset;
		float popScale = 1.0f;
		if (killMoment != nullptr)
		{
			const float charge = std::clamp(killMoment->ageSec / std::max(killMoment->burstSec, 0.001f), 0.0f, 1.0f);
			// 止まりが明けて破片がはじけた後も、KILL_WHITE_HOLD_SEC だけ白い影絵のまま残してから縮める（小さい敵の止まりは 3 コマしかなく、白い 1 拍が見えなかった）
			const float collapse = std::clamp((killMoment->ageSec - killMoment->burstSec - KILL_WHITE_HOLD_SEC) / KILL_COLLAPSE_SEC, 0.0f, 1.0f);
			// ふくらみは、ための終わりへ向けて強く（Ease）。震えは、ためが進むほど大きく
			popScale = (1.0f + KILL_CHARGE_SWELL * Ease(charge)) * (1.0f - collapse * collapse);
			const float tremble = std::sin(killMoment->ageSec * KILL_TREMBLE_SPEED) * radius * KILL_TREMBLE_RATIO * (0.4f + 0.6f * charge) * (1.0f - collapse);
			trembleOffset = GetScreenRight() * tremble;
			killWhite = KILL_WHITE_FLASH * (1.0f - collapse);
			squashAmount = 0.0f;
		}
		else
		{
			// 倒した瞬間を覚えていない（撮影の途中から始めたなど）ときは、前の作り（ゲームの時間で、つぶれて → ふくらんで → 消える）
			const float swell = std::min(pop / KILL_SWELL_FRACTION, 1.0f);
			const float collapse = std::clamp((pop - KILL_SWELL_FRACTION) / (1.0f - KILL_SWELL_FRACTION), 0.0f, 1.0f);
			popScale = (1.0f + (KILL_SWELL_SCALE - 1.0f) * swell) * (1.0f - collapse * collapse);
			squashAmount *= (1.0f - swell);
		}
		const float widen = 1.0f + (KILL_SQUASH_WIDTH - 1.0f) * squashAmount;
		const float size = radius * widen * popScale * spawnScale;
		const float squash = (1.0f + (KILL_SQUASH_HEIGHT - 1.0f) * squashAmount) / widen;
		if (size <= 0.0f)
		{
			continue;
		}

		const int look = static_cast<int>(enemy.GetKind());
		// どの部品にも同じ白い光り方（effectParam）を付ける。ダメージを受けた直後だけ白く光る
		// （残りを3乗して、最初の一瞬だけ強く・すぐ弱くなるようにする。弾は自動で当たり続けるので、
		//   ゆっくり消すと敵がずっと白いままになって、種類を見分ける色が分からなくなる）
		const float hurtRemaining = 1.0f - enemy.GetHurtProgress();
		Material part;
		part.kind = MaterialKind::Plain;
		part.effectParam = hurtRemaining * hurtRemaining * hurtRemaining * HURT_FLASH_STRENGTH;
		// 倒れた瞬間からはじけるまでは、体の色を残さず白く光らせる（Mesh.hlsl：KILL_FLASH_PARAM_BASE より大きい値は「白い光」と読む）
		if (killWhite > 0.0f)
		{
			part.effectParam = KILL_FLASH_PARAM_BASE + killWhite;
		}
		// 輪郭を、月明かりの青白で弱く光らせる（舞台の石畳・手すりから、形を浮かせる）
		part.rimColor = (enemy.GetKind() == EnemyKind::Ranged) ? Scale(ENEMY_RIM_COLOR, RANGED_RIM_BOOST) : ENEMY_RIM_COLOR;

		// 当たった瞬間に、横へぷるんと広がって縦につぶれ、ゆり戻して元に戻る（やわらかい物をたたいた手ごたえ）
		const float wobble = std::sin(enemy.GetHurtProgress() * XM_2PI) * hurtRemaining * HIT_WOBBLE;

		// 顔（と弾を撃つ筒）は、近いほうのプレイヤーへ向ける。どちらを狙っているのかが、見た目で分かるようにするため
		const Vec2 position = enemy.GetPosition() + trembleOffset;
		const Vec2 toPlayer1 = game.GetPlayer(0).position - position;
		const Vec2 toPlayer2 = game.GetPlayer(1).position - position;
		// 弾を撃つ敵が構えている間は、撃つ向き（構えに入った瞬間に決まり、もう変わらない）へ向ける。顔と発射口の向きが、足元の線と合うように
		const float aimProgress = enemy.GetAimProgress();
		const Vec2 facing = (aimProgress > 0.0f) ? enemy.GetAimDirection()
			: ((toPlayer1.LengthSquared() <= toPlayer2.LengthSquared()) ? toPlayer1 : toPlayer2).Normalized();

		// モデルは足元の半径が 1 で、原点が接地面の中心、前が +Z。大きさを掛けて向きを変え、そのまま地面に置く。
		// 部品は全部同じ座標で作ってあるので、同じ行列で重ねれば組み上がる
		const float bodyRadius = size * ENEMY_WIDTH_RATIO;
		// ネズミの動き（見た目だけ）：走るときは、小さく はねながら前のめりになり、止まっているときは呼吸でふくらむ。
		// 速さは UpdateEnemyGaits が位置の変わり方から測る（その種類の決まった速さで走っているとき 1。置き物の敵はいつも 0）
		const EnemyGait* gait = FindEnemyGait(enemy.GetId());
		const float run = (gait != nullptr) ? gait->runAmount : 0.0f;
		const float hopWave = (gait != nullptr) ? std::abs(std::sin(gait->strideCycles * XM_PI)) : 0.0f;
		const float gaitHop = MOUSE_HOP_HEIGHT_RATIO * bodyRadius * run * hopWave;
		// 宙にいる間は少し縦に伸び、着地でつぶれる。止まっている間は、ゆっくりの呼吸だけ
		const float gaitTall = (1.0f + MOUSE_HOP_STRETCH * run * (hopWave - 0.5f))
			* (1.0f + MOUSE_BREATH_SCALE * (1.0f - run) * std::sin(m_timeSec * MOUSE_BREATH_SPEED + enemy.GetAnimationPhase()));
		const float gaitLean = MOUSE_RUN_LEAN_RAD * run;
		// 前のめりは、前足（モデルの前 MOUSE_LEAN_PIVOT）を中心に倒す。体の真ん中で倒すと、前足が床にもぐる
		const float leanPivot = bodyRadius * MOUSE_LEAN_PIVOT;
		// 攻撃の動き（ため → 攻撃 → 余韻）の姿勢を、モデルの座標で先に掛ける（当たり判定は動かない。飛び出しは予告円の中に収める）
		const EnemyAttackPose attackPose = ComputeEnemyAttackPose(game, enemy);
		const XMMATRIX placement = attackPose.body * XMMatrixScaling(bodyRadius * (1.0f + wobble), bodyRadius * squash * spawnTall * gaitTall * (1.0f - wobble),
			bodyRadius * (1.0f + wobble))
			* XMMatrixTranslation(0.0f, 0.0f, -leanPivot) * XMMatrixRotationX(gaitLean) * XMMatrixTranslation(0.0f, 0.0f, leanPivot)
			* XMMatrixRotationY(YawFromDirection(facing)) * XMMatrixTranslation(position.x, spawnHeight + gaitHop, position.y);

		// 毛の体：ボスと同じ毛並み（Mesh.hlsl の ShadeBossFur）。毛と肌の色はモデルの頂点の色に入っているので、材質の色は白
		Material fur = part;
		fur.kind = MaterialKind::Fur;
		fur.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
		fur.roughness = MOUSE_FUR_ROUGHNESS;
		fur.textureScale = ENEMY_FUR_STYLE;
		world.AddMesh(&m_enemyBody[look], placement, fur);

		// 目・鼻・前歯。色は頂点の色。少しつやを付けて、目の光の点を少し自分で光らせる（夜でも目が読める）
		Material face = part;
		face.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
		face.roughness = MOUSE_FACE_ROUGHNESS;
		face.emissive = XMFLOAT3(ENEMY_FACE_GLOW, ENEMY_FACE_GLOW, ENEMY_FACE_GLOW);
		world.AddMesh(&m_enemyFace[look], placement, face, false);

		const EnemyLook& enemyLook = ENEMY_LOOKS[look];
		// 持ち物（かぶと・甲ら・帽子・杖・大砲・台）。色は頂点の色。
		// 夜の舞台で、月の当たらない側が黒くつぶれないよう、自分の色で少しだけ光らせる（Plain の材質には夜の補助の光が無いため）
		if (m_enemyProp[look].IsValid())
		{
			Material prop = part;
			prop.baseColor = XMFLOAT3(enemyLook.propShade, enemyLook.propShade, enemyLook.propShade);
			prop.roughness = enemyLook.propRoughness;
			prop.metallic = enemyLook.propMetallic;
			prop.emissive = Scale(prop.baseColor, MOUSE_PROP_FILL);
			world.AddMesh(&m_enemyProp[look], placement, prop);
			// 手に持つ物（まほうつかいの杖）も、同じ材質で描く
			// （杖は、握る所を中心に回して掲げる・振り下ろす。attackPose.held）
			if (m_enemyHeld[look].IsValid())
			{
				world.AddMesh(&m_enemyHeld[look], attackPose.held * placement, prop);
			}
		}

		// 攻撃の合図で光る所（よろいのトゲ・杖の先の玉）。光は emissive（頂点の色の明るさが掛かるので、先ほど明るい）
		if (m_enemyGlow[look].IsValid())
		{
			Material glow = part;
			glow.baseColor = enemyLook.glowColor;
			glow.roughness = MOUSE_GLOW_PART_ROUGHNESS;
			const bool glowsOnlyWhenCasting = (enemyLook.castColor.x + enemyLook.castColor.y + enemyLook.castColor.z) > 0.0f;
			if (glowsOnlyWhenCasting)
			{
				// この敵が持ち主の予告（ループの前で決めた）があれば、その進み具合だけ光らせる。
				// 予告の無い間は、夜に黒くつぶれないよう、骨の色で少しだけ光らせる（持ち物と同じ補助の光）
				const float castProgress = castProgressOf[enemyIndex];
				glow.emissive = (castProgress > 0.0f) ? Scale(enemyLook.castColor, ENEMY_CRYSTAL_GLOW * (CAST_GLOW_MIN + (1.0f - CAST_GLOW_MIN) * castProgress))
					: Scale(enemyLook.glowColor, MOUSE_PROP_FILL);
			}
			else if (enemy.GetKind() == EnemyKind::Turret)
			{
				// ばくだんネズミの手の爆弾：材質は白（色は頂点の色）、夜に沈まない弱い光だけ。投げている間（この敵の山なりの予告が出ている間）は描かず、
				// 着いた後は、木箱の中から頭の上へ持ち上げる（attackPose.bomb。ComputeEnemyAttackPose）
				if (!attackPose.isBombShown)
				{
					continue;
				}
				glow.baseColor = XMFLOAT3(1.0f, 1.0f, 1.0f);
				glow.emissive = enemyLook.glowColor;
				world.AddMesh(&m_enemyGlow[look], attackPose.bomb * placement, glow, false);
				continue;
			}
			else if (enemy.IsPressed())
			{
				// 2 体の線にはさまれて撃てない間は、玉の光を消して、さらに暗くする（足元の金の輪と合わせて「封じた」と読ませる）
				glow.baseColor = Scale(enemyLook.glowColor, 0.5f);
				glow.emissive = XMFLOAT3(0.0f, 0.0f, 0.0f);
			}
			else
			{
				// 構えの間は、進み具合に合わせて赤 → 橙に光らせる（撃つ直前がいちばん明るい。白にはしない）
				const XMFLOAT3 aimColor = LerpPoint(ENEMY_BULLET_COLOR, ENEMY_BULLET_HOT_COLOR, aimProgress);
				glow.emissive = LerpPoint(Scale(enemyLook.glowColor, ENEMY_CRYSTAL_GLOW), Scale(aimColor, ENEMY_CRYSTAL_GLOW * AIM_CRYSTAL_GLOW), aimProgress);
			}
			if (enemy.GetKind() == EnemyKind::Ranged)
			{
				// 杖の先の玉：杖と一緒に回し、チャージで大きく・撃った瞬間に一瞬しぼむ（玉の中心でふくらませる）
				const XMMATRIX orbMatrix = AroundPoint(RANGED_ORB_CENTER, 0.0f, attackPose.orbScale) * attackPose.held * placement;
				world.AddMesh(&m_enemyGlow[look], orbMatrix, glow, false);
				// チャージの間だけ、玉のまわりに小さな回る輪（杖の先に。地面には出さない = 地面の赤い輪は範囲攻撃の予告と読まれるため）
				if (attackPose.chargeAmount > RANGED_CHARGE_RING_START)
				{
					const XMFLOAT3 aimColor = LerpPoint(ENEMY_BULLET_COLOR, ENEMY_BULLET_HOT_COLOR, aimProgress);
					Material ring;
					ring.baseColor = XMFLOAT3(0.0f, 0.0f, 0.0f);
					ring.emissive = Scale(aimColor, RANGED_CHARGE_RING_GLOW * (0.5f + 0.5f * attackPose.chargeAmount));
					// 輪の大きさ（m）を、モデルの単位に直す（置く行列が bodyRadius 倍するため）。チャージが進むほど、外から玉へ縮まる
					const float ringScale = RANGED_CHARGE_RING_RADIUS * (1.6f - 0.6f * attackPose.chargeAmount) / Game::RING_RADIUS / bodyRadius;
					const XMMATRIX ringLocal = XMMatrixScaling(ringScale, ringScale, ringScale) * XMMatrixRotationY(m_timeSec * RANGED_CHARGE_RING_SPIN)
						* XMMatrixRotationX(XM_PIDIV2 * 0.6f) * XMMatrixTranslation(RANGED_ORB_CENTER.x, RANGED_ORB_CENTER.y, RANGED_ORB_CENTER.z);
					world.AddMesh(&m_ringMesh, ringLocal * attackPose.held * placement, ring, false);
				}
				continue;
			}
			world.AddMesh(&m_enemyGlow[look], placement, glow, false);
		}
	}
}

void GameView::AddBullets(const Game& game, RenderWorld& world, const Camera& camera) const
{
	size_t lightCount = 0;
	const XMFLOAT3 cameraPosition = camera.GetPosition();
	const std::vector<Bullet>& bullets = game.GetBullets();
	for (size_t i = 0; i < bullets.size(); i++)
	{
		const Bullet& bullet = bullets[i];
		const XMFLOAT3 color = BulletColor(bullet, i);
		const XMFLOAT3 position = ToWorld(bullet.position, BULLET_HEIGHT);

		// 芯の玉は、色を保つ明るさにする（明るすぎると白く飛んで、白い粒の演出と見分けがつかない）
		Material core;
		core.baseColor = XMFLOAT3(0.0f, 0.0f, 0.0f);
		core.emissive = Scale(color, bullet.isEnemyBullet ? ENEMY_BULLET_SHELL_GLOW : PLAYER_BULLET_CORE_GLOW);
		const float coreSize = bullet.isEnemyBullet ? ENEMY_BULLET_SHELL_SIZE : PLAYER_BULLET_CORE_SIZE;
		world.AddMesh(&m_sphere, XMMatrixScaling(coreSize, coreSize, coreSize) * XMMatrixTranslation(position.x, position.y, position.z), core, false);
		if (bullet.isEnemyBullet)
		{
			// 敵の弾は「黄橙の芯 → 鮮やかな赤の殻 → 暗いふち」の 3 層にする（火の玉の読み方。どの床・数字・火花の上でも赤い弾と分かるように）。
			// 芯：小さな黄橙の玉を、殻の中心からカメラのほうへずらして置き、殻の表から少し顔を出させる（カメラからは、赤い玉の真ん中の黄橙の円に見える）
			const XMVECTOR toCameraFromBullet = XMVector3Normalize(XMLoadFloat3(&cameraPosition) - XMLoadFloat3(&position));
			XMFLOAT3 hotPosition;
			XMStoreFloat3(&hotPosition, XMLoadFloat3(&position) + toCameraFromBullet * (ENEMY_BULLET_SHELL_SIZE - ENEMY_BULLET_HOT_SIZE * 0.55f));
			Material hot;
			hot.baseColor = XMFLOAT3(0.0f, 0.0f, 0.0f);
			hot.emissive = ENEMY_BULLET_HOT_COLOR;
			world.AddMesh(&m_sphere, XMMatrixScaling(ENEMY_BULLET_HOT_SIZE, ENEMY_BULLET_HOT_SIZE, ENEMY_BULLET_HOT_SIZE)
				* XMMatrixTranslation(hotPosition.x, hotPosition.y, hotPosition.z), hot, false);

			// 暗いふち：平たい黒い円盤を、玉の少し下に敷く。上から見ると、赤い玉が黒いふちで囲まれる
			Material rim;
			rim.baseColor = XMFLOAT3(0.02f, 0.01f, 0.01f);
			rim.roughness = 1.0f;
			world.AddMesh(&m_sphere, XMMatrixScaling(ENEMY_BULLET_RIM_SIZE, ENEMY_BULLET_RIM_SIZE * 0.25f, ENEMY_BULLET_RIM_SIZE)
				* XMMatrixTranslation(position.x, position.y - coreSize * 0.6f, position.z), rim, false);

			// 弾の真下の床に、小さな赤橙の光の点（弾の高さと、床の上の位置が読める）
			world.AddGlow(&m_quad, XMMatrixScaling(ENEMY_BULLET_GROUND_SIZE, 1.0f, ENEMY_BULLET_GROUND_SIZE)
				* XMMatrixTranslation(position.x, GROUND_DECAL_HEIGHT, position.z), ENEMY_BULLET_GROUND_COLOR, MaterialKind::GlowSoft);
		}
		world.AddGlow(&m_quad, MakeBillboard(position, BULLET_GLOW_SIZE, BULLET_GLOW_SIZE, camera), Scale(color, 0.45f), MaterialKind::GlowSoft);

		// 色の付いた短い尾。弾の後ろへ、向きに沿って伸ばした板を、面がカメラを向くように立てる（uv.x = 1 が弾の頭）
		const XMVECTOR along = XMVectorSet(bullet.direction.x, 0.0f, bullet.direction.y, 0.0f);
		const XMFLOAT3 middle(position.x - bullet.direction.x * BULLET_TAIL_LENGTH * 0.5f, position.y, position.z - bullet.direction.y * BULLET_TAIL_LENGTH * 0.5f);
		const XMVECTOR toCamera = XMVector3Normalize(XMLoadFloat3(&cameraPosition) - XMLoadFloat3(&middle));
		const XMVECTOR acrossRaw = XMVector3Cross(along, toCamera);
		// 弾がほぼカメラへまっすぐ飛ぶときは、尾の幅の向きが決まらない（外積が 0 に近い）ので、尾を描かない
		if (XMVectorGetX(XMVector3LengthSq(acrossRaw)) >= MIN_TAIL_CROSS_SQ)
		{
			const XMVECTOR across = XMVector3Normalize(acrossRaw);
			XMMATRIX tail;
			tail.r[0] = along * BULLET_TAIL_LENGTH;
			tail.r[1] = XMVectorSetW(toCamera, 0.0f);
			tail.r[2] = XMVectorSetW(across * BULLET_TAIL_WIDTH, 0.0f);
			tail.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);
			world.AddGlow(&m_quad, tail, Scale(color, 0.55f), MaterialKind::GlowBlast, 1.0f, static_cast<float>(BlastStyle::Tail) * BLAST_STYLE_STRIDE);
		}

		if (lightCount < MAX_BULLET_LIGHT_COUNT)
		{
			world.AddPointLight(position, BULLET_LIGHT_RADIUS, Scale(color, bullet.isEnemyBullet ? ENEMY_BULLET_LIGHT_SCALE : 0.8f));
			lightCount++;
		}
	}
}

void GameView::AddAoeWarnings(const Game& game, RenderWorld& world) const
{
	const auto& warnings = game.GetAoeWarnings();
	for (const AoeWarning& warning : warnings)
	{
		// 地面のすぐ上に、円を寝かせて置く。進み具合（0～1）は、内側の埋まり方としてシェーダーへ渡す
		const float progress = std::min(warning.elapsedSec / game.GetAoeWarningSec(), 1.0f);
		const float diameter = warning.radius * 2.0f;

		// この円と重なっている円の数（自分を入れて）。面の塗りをその数で割り、光を足し算で重ねても、
		// 重なった所の塗りが 1 枚ぶんを超えないようにする（敵が固まると、円 4 枚の塗りが足されて、中の白猫が見えなかった）。
		// 外枠の線は割らない（何枚あるかは、線の数で読める）
		int overlapCount = 1;
		for (const AoeWarning& other : warnings)
		{
			if (&other != &warning && Vec2::Distance(other.center, warning.center) < other.radius + warning.radius)
			{
				overlapCount++;
			}
		}
		// シェーダーへは「MINOR_AOE_PHASE（1）+ (1 - 面の倍率)」で渡す（1 枚なら 1 のまま）
		const float facePhase = MINOR_AOE_PHASE + (1.0f - 1.0f / static_cast<float>(overlapCount));

		// 明るさは控えめに（0.6～1.2 倍だと、小さな円では太い外枠の光が中までにじんで、桃色に塗った円盤に見えた）。
		// 外枠が時間とともに太く・明るくなるのは、シェーダー（ZoneGlow）がやる
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(warning.center.x, GROUND_DECAL_HEIGHT, warning.center.y),
			Scale(AOE_COLOR, AOE_WARNING_BRIGHTNESS + progress * AOE_WARNING_BRIGHTNESS_GAIN), MaterialKind::GlowAoe, progress, facePhase);
	}

	// 持ち主が倒れて消された予告円：ぱっと消さず、外枠が切れ切れにほどけながら AOE_UNRAVEL_SEC（0.10 秒）で消える（シェーダーの GLOW_AOE がほどけ方を描く）
	for (const FadingAoe& fading : m_fadingAoes)
	{
		const float unravel = std::min(fading.ageSec / AOE_UNRAVEL_SEC, 1.0f);
		const float diameter = fading.radius * 2.0f;
		world.AddGlow(&m_quad, XMMatrixScaling(diameter, 1.0f, diameter) * XMMatrixTranslation(fading.center.x, GROUND_DECAL_HEIGHT, fading.center.y),
			Scale(AOE_COLOR, AOE_UNRAVEL_BRIGHTNESS), MaterialKind::GlowAoe, AOE_UNRAVEL_PARAM_BASE + unravel, MINOR_AOE_PHASE);
	}
}

XMFLOAT3 GameView::ShellPosition(const Vec2& origin, const Vec2& center, float progress)
{
	// 横は口から予告の真ん中へまっすぐ、高さは「口の高さから地面へ下がる線」に、山なり（放物線 4t(1-t)）を足す。
	// progress = 1（予告が終わる瞬間）に、ちょうど真ん中の地面に着く
	const float t = std::clamp(progress, 0.0f, 1.0f);
	const Vec2 flat = Vec2::Lerp(origin, center, t);
	const float arc = std::min(Vec2::Distance(origin, center) * SHELL_ARC_RATIO, SHELL_MAX_ARC);
	const float height = TURRET_MUZZLE_HEIGHT * (1.0f - t) + arc * 4.0f * t * (1.0f - t);
	return XMFLOAT3(flat.x, height, flat.y);
}

XMFLOAT3 GameView::ShellDirection(const Vec2& origin, const Vec2& center, float progress)
{
	// 位置の式を progress で微分した向き（横の進み・高さの変わり）
	const float t = std::clamp(progress, 0.0f, 1.0f);
	const Vec2 along = center - origin;
	const float arc = std::min(along.Length() * SHELL_ARC_RATIO, SHELL_MAX_ARC);
	const float rise = -TURRET_MUZZLE_HEIGHT + arc * 4.0f * (1.0f - 2.0f * t);
	const float length = std::sqrt(along.LengthSquared() + rise * rise);
	if (length < 0.0001f)
	{
		return XMFLOAT3(0.0f, -1.0f, 0.0f);
	}
	return XMFLOAT3(along.x / length, rise / length, along.y / length);
}

void GameView::UpdateAoeEffects(const Game& game, float deltaSec)
{
	for (FadingAoe& fading : m_fadingAoes)
	{
		fading.ageSec += deltaSec;
	}
	m_fadingAoes.erase(std::remove_if(m_fadingAoes.begin(), m_fadingAoes.end(),
		[](const FadingAoe& fading) { return fading.ageSec >= AOE_UNRAVEL_SEC; }), m_fadingAoes.end());

	for (const GameEvent& event : game.GetEvents())
	{
		if (event.kind == GameEventKind::AoeStarted)
		{
			// ばくだんネズミが投げた：手元から火の粉を少しだけ散らす（口の光は無くした。飛ぶ爆弾の導火線の火花で足りる。投げる体の動きは ComputeEnemyAttackPose）
			for (const AoeWarning& warning : game.GetAoeWarnings())
			{
				if (!warning.isLobbed || warning.ownerId != static_cast<uint32_t>(event.detail))
				{
					continue;
				}
				const XMFLOAT3 muzzle = ToWorld(warning.origin, TURRET_MUZZLE_HEIGHT);
				m_particles.EmitBurst(muzzle, Scale(AOE_COLOR, AOE_BURST_SPARK_BRIGHTNESS), 6, 3.0f, 0.25f, 0.10f, m_random);
				break;
			}
		}
		else if (event.kind == GameEventKind::AoeCancelled)
		{
			// 持ち主が倒れて予告が消えた：円はほどけて消え、飛んでいた砲弾は空中で小さくはじける
			m_fadingAoes.push_back({ event.position, event.radius, 0.0f });
			for (const AoeSnapshot& last : m_lastAoes)
			{
				if (!last.isLobbed || last.ownerId != static_cast<uint32_t>(event.detail))
				{
					continue;
				}
				const XMFLOAT3 shell = ShellPosition(last.origin, last.center, last.progress);
				AddCore(Vec2(shell.x, shell.z), shell.y, Scale(ENEMY_BULLET_HOT_COLOR, 1.6f), 1.1f, 0.08f);
				m_particles.EmitBurst(shell, Scale(AOE_COLOR, AOE_BURST_SPARK_BRIGHTNESS), 16, 4.0f, 0.3f, 0.12f, m_random);
				break;
			}
		}
	}

	// 今のフレームの予告を覚える（次のフレームに消えたとき、どこを飛んでいたかを引くため）
	m_lastAoes.clear();
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		const float progress = std::min(warning.elapsedSec / game.GetAoeWarningSec(), 1.0f);
		m_lastAoes.push_back({ warning.center, warning.radius, warning.origin, progress, warning.isLobbed, warning.ownerId });
	}
}

void GameView::EmitShellTrails(const Game& game)
{
	// 砲弾の通った後に、赤橙の火の粉を 1 粒ずつ残す（山なりの道筋が、光の点の列で読める）
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		if (!warning.isLobbed)
		{
			continue;
		}
		const float progress = std::min(warning.elapsedSec / game.GetAoeWarningSec(), 1.0f);
		const XMFLOAT3 position = ShellPosition(warning.origin, warning.center, progress);
		const XMFLOAT3 jittered(position.x + m_random.NextRange(-0.06f, 0.06f), position.y + m_random.NextRange(-0.06f, 0.06f), position.z + m_random.NextRange(-0.06f, 0.06f));
		m_particles.EmitOne(jittered, XMFLOAT3(m_random.NextRange(-0.3f, 0.3f), m_random.NextRange(0.0f, 0.5f), m_random.NextRange(-0.3f, 0.3f)),
			Scale(AOE_COLOR, AOE_SPARK_BRIGHTNESS), m_random.NextRange(0.25f, 0.45f), 0.12f, 0.2f);
	}
}

void GameView::AddShells(const Game& game, RenderWorld& world, const Camera& camera) const
{
	const XMFLOAT3 cameraPosition = camera.GetPosition();
	for (const AoeWarning& warning : game.GetAoeWarnings())
	{
		if (!warning.isLobbed)
		{
			continue;
		}
		const float progress = std::min(warning.elapsedSec / game.GetAoeWarningSec(), 1.0f);
		const XMFLOAT3 position = ShellPosition(warning.origin, warning.center, progress);
		const XMFLOAT3 direction = ShellDirection(warning.origin, warning.center, progress);

		// 10 回目：赤い殻＋黄橙の芯は、弾を撃つ敵の弾と同じ形で見分けがつかなかった。
		// 砲弾は「大きい・丸い・暗い鉄の玉」にして、ふちだけ橙に光らせ、まわりに橙の光、後ろに煙の尾を引く（色は敵の攻撃の赤・橙の仲間のまま）。
		// 着く直前の SHELL_LANDING_GLOW_SEC 秒は、玉ぜんたいを熱く光らせて、落ちてくるのが分かるようにする
		const float remainingSec = (1.0f - progress) * game.GetAoeWarningSec();
		const float landing = 1.0f - std::clamp(remainingSec / SHELL_LANDING_GLOW_SEC, 0.0f, 1.0f);
		Material shell;
		shell.baseColor = SHELL_IRON_COLOR;
		shell.metallic = SHELL_IRON_METALLIC;
		shell.roughness = SHELL_IRON_ROUGHNESS;
		shell.emissive = Scale(SHELL_HOT_GLOW_COLOR, SHELL_EMBER_GLOW + (1.0f - SHELL_EMBER_GLOW) * landing * landing);
		shell.rimColor = Scale(SHELL_HOT_GLOW_COLOR, SHELL_RIM_GLOW);
		world.AddMesh(&m_sphere, XMMatrixScaling(SHELL_SIZE, SHELL_SIZE, SHELL_SIZE) * XMMatrixTranslation(position.x, position.y, position.z), shell, false);
		// 導火線の火花：玉の真上で、ちらつく橙の光（爆弾に見せる。橙 = 敵の攻撃の色）
		const XMFLOAT3 fuse(position.x, position.y + SHELL_SIZE * 1.1f, position.z);
		const float flicker = 0.75f + 0.25f * std::sin(m_timeSec * SHELL_FUSE_FLICKER_SPEED + warning.origin.x * 3.0f);
		world.AddGlow(&m_quad, MakeBillboard(fuse, SHELL_FUSE_SPARK_SIZE * flicker, SHELL_FUSE_SPARK_SIZE * flicker, camera),
			Scale(ENEMY_BULLET_HOT_COLOR, SHELL_FUSE_SPARK_GLOW * flicker), MaterialKind::GlowSoft);
		const float haloSize = SHELL_HALO_SIZE * (1.0f + SHELL_LANDING_HALO_GROW * landing);
		world.AddGlow(&m_quad, MakeBillboard(position, haloSize, haloSize, camera), Scale(SHELL_HOT_GLOW_COLOR, SHELL_HALO_GLOW + SHELL_LANDING_HALO_GLOW * landing), MaterialKind::GlowSoft);

		// 煙の尾：少し前の時刻の位置に、月明かりに照らされたうすい灰色の煙の玉を並べる（後ろほど大きく・うすく）。
		// 暗い色は光の板では描けないので、夜の床の上で浮いて見える、ごく暗い灰色の光にする（白・金・水色に見えない明るさ）
		const float smokeStep = SHELL_SMOKE_SPACING_SEC / std::max(game.GetAoeWarningSec(), 0.01f);
		for (int puff = 1; puff <= SHELL_SMOKE_COUNT; ++puff)
		{
			const float puffProgress = progress - smokeStep * static_cast<float>(puff);
			if (puffProgress <= 0.0f)
			{
				break;
			}
			const float age = static_cast<float>(puff) / static_cast<float>(SHELL_SMOKE_COUNT);
			const XMFLOAT3 puffPosition = ShellPosition(warning.origin, warning.center, puffProgress);
			const float puffRadius = SHELL_SIZE * (SHELL_SMOKE_START_SCALE + (SHELL_SMOKE_END_SCALE - SHELL_SMOKE_START_SCALE) * age);
			const float puffDiameter = puffRadius * 2.0f * SHELL_SMOKE_GLOW_SPREAD;
			world.AddGlow(&m_quad, MakeBillboard(puffPosition, puffDiameter, puffDiameter, camera), Scale(SHELL_SMOKE_COLOR, 1.0f - age), MaterialKind::GlowSoft);
		}

		// 尾：進む向きの後ろへ伸ばした板を、面がカメラを向くように立てる（uv.x = 1 が砲弾の頭）
		const XMVECTOR along = XMLoadFloat3(&direction);
		const XMFLOAT3 middle(position.x - direction.x * SHELL_TAIL_LENGTH * 0.5f, position.y - direction.y * SHELL_TAIL_LENGTH * 0.5f,
			position.z - direction.z * SHELL_TAIL_LENGTH * 0.5f);
		const XMVECTOR toCamera = XMVector3Normalize(XMLoadFloat3(&cameraPosition) - XMLoadFloat3(&middle));
		const XMVECTOR acrossRaw = XMVector3Cross(along, toCamera);
		if (XMVectorGetX(XMVector3LengthSq(acrossRaw)) >= MIN_TAIL_CROSS_SQ)
		{
			const XMVECTOR across = XMVector3Normalize(acrossRaw);
			XMMATRIX tail;
			tail.r[0] = XMVectorSetW(along * SHELL_TAIL_LENGTH, 0.0f);
			tail.r[1] = XMVectorSetW(toCamera, 0.0f);
			tail.r[2] = XMVectorSetW(across * SHELL_TAIL_WIDTH, 0.0f);
			tail.r[3] = XMVectorSet(middle.x, middle.y, middle.z, 1.0f);
			world.AddGlow(&m_quad, tail, Scale(SHELL_HOT_GLOW_COLOR, SHELL_TAIL_GLOW), MaterialKind::GlowBlast, 1.0f, static_cast<float>(BlastStyle::Tail) * BLAST_STYLE_STRIDE);
		}

		// 真下の地面に、うすい暗い楕円の影。本物の影と同じく、高いほど大きくうすく、低いほど小さく濃い（高さと、いつ着くかが読める）。
		// 前は不透明な黒い円盤で、床に開いた穴に見えた。楕円は、飛ぶ向きに少し長い（光を足さず、床の色に掛け算して暗くする。下の PSGlowShade）
		const float highness = std::clamp(position.y / SHELL_MAX_ARC, 0.0f, 1.0f);
		const float shadowSize = SHELL_SHADOW_SIZE * (SHELL_SHADOW_LOW_SCALE + (SHELL_SHADOW_HIGH_SCALE - SHELL_SHADOW_LOW_SCALE) * highness);
		const float shadowDensity = SHELL_SHADOW_LOW_DENSITY + (SHELL_SHADOW_HIGH_DENSITY - SHELL_SHADOW_LOW_DENSITY) * highness;
		const float groundLength = std::sqrt(direction.x * direction.x + direction.z * direction.z);
		const float shadowYaw = (groundLength > 1.0e-4f) ? std::atan2(direction.x, direction.z) : 0.0f;
		// 光は足さず、床を掛け算で暗くする（Mesh.hlsl の PSGlowShade。予告の範囲の床を暗くするのと同じ描き方。色 0・animationPhase が SHELL_SHADOW_PHASE の GlowAoe）
		world.AddGlow(&m_quad, XMMatrixScaling(shadowSize, 1.0f, shadowSize * SHELL_SHADOW_STRETCH) * XMMatrixRotationY(shadowYaw)
			* XMMatrixTranslation(position.x, GROUND_DECAL_HEIGHT, position.z), XMFLOAT3(0.0f, 0.0f, 0.0f), MaterialKind::GlowAoe, shadowDensity, SHELL_SHADOW_PHASE);
	}
}

void GameView::AddFlashes(RenderWorld& world) const
{
	for (const Flash& flash : m_flashes)
	{
		const float remaining = 1.0f - flash.ageSec / flash.lifeSec;
		world.AddPointLight(flash.position, flash.radius, Scale(flash.color, remaining * remaining));
	}
}

XMMATRIX GameView::MakeBillboard(const XMFLOAT3& position, float width, float height, const Camera& camera)
{
	return camera.MakeBillboard(position, width, height);
}

XMFLOAT3 GameView::EnemyColor(EnemyKind kind)
{
	// 見た目の表にない種類（ボス）は、ちびネズミの毛の色にする
	const int look = static_cast<int>(kind);
	return (look < ENEMY_LOOK_COUNT) ? ENEMY_LOOKS[look].furColor : ENEMY_LOOKS[0].furColor;
}

XMFLOAT3 GameView::Scale(const XMFLOAT3& color, float scale)
{
	return XMFLOAT3(color.x * scale, color.y * scale, color.z * scale);
}
