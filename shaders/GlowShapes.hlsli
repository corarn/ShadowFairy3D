// 光るものの形。光の計算はせず、ここで返した強さ × 光の色を、そのまま画面に足す。形は板（uv が 0～1）に、式で描く。
// Mesh.hlsl が、VSOutput と ObjectConstants を決めた後に読み込む（単独では使えない）。

// 光るもの（PSGlow で使う）。RenderWorld.h の MaterialKind と番号を合わせること
#define GLOW_SOFT 10
#define GLOW_FLAME 11
#define GLOW_AOE 12
#define GLOW_WING 13
#define GLOW_BEAM 14
#define GLOW_SHELL 15
#define GLOW_MARKER 16
#define GLOW_BLAST 17
#define GLOW_BOLT 18
#define GLOW_SECTOR 19
#define GLOW_DONUT 20
#define GLOW_RECT 21
#define GLOW_STAR 22
#define GLOW_CIRCLE 23
#define GLOW_PAW 24
#define GLOW_PORTAL 25
#define GLOW_WATERFALL 26
#define GLOW_MOON 27
#define GLOW_VEIL 28

// atan2 の、ちょうど中心（0, 0）で NaN を出さない版。中心では 0 を返す（そのあと何を掛けても NaN は消えないので、入口で止める）
float SafeAtan2(float y, float x)
{
	return atan2(y, (abs(x) + abs(y) < 1e-6f) ? 1.0f : x);
}

// 「白く熱い」光を足すための、色ごとの掛け算の値を返す。
// 出す色は 光の色（g_emissive）× この値 なので、光の色の弱い成分ほど大きく掛けると、3つの成分に同じだけ足したこと（= 白を足したこと）になる。
// amount は足す白の明るさ（光の色のいちばん強い成分を 1 としたときの割合）
float3 WhiteHot(float amount)
{
	const float3 color = max(g_emissive.rgb, 0.0001f);
	const float peak = max(color.r, max(color.g, color.b));
	return amount * peak / max(color, peak * 0.03f);
}

// 敵の予告（円・扇・輪・直線）の、共通の塗り方。光の強さ（intensity）と、そこに足す白の明るさ（white）を返す。
//   inside       … 形の中なら 1、外なら 0
//   edgePixels   … 形のふちまでの距離（画面のピクセル数）。ふちの線を、形の大きさに関係なく同じ太さで描くのに使う
//   fillCoord    … 埋まっていく向きの座標（0 = 埋まり始める所、1 = 最後に埋まる所）
//   fillFront    … いま埋まっている所の先頭（fillCoord がこれより小さい所が「埋まった」所）
//   progress     … 攻撃までの進み具合（0 = 予告が出た瞬間、1 = 攻撃が出る瞬間）。近づくほど速く・強く脈打たせる
//   sizeMeters   … 形の面積を、同じ面積の円の半径（m）に直した値。大きな予告ほど面の塗りを薄くするのに使う
// ふちの線（= 当たり判定のふち）は、いつも細くくっきり描く。形の大きさは変えない
// 出る直前の点滅（2 拍）の値
static const float ZONE_BEAT_START = 0.70f;				// 進み具合のこの割合から、2 拍の点滅を始める
static const float ZONE_BEAT_GAP_GAIN = 0.55f;			// 拍と拍の間の、外枠の明るさの倍率（暗くして、明るい拍との差を大きくする）
static const float ZONE_BEAT_ON_GAIN = 2.6f;			// 拍の間の、外枠の明るさの倍率
static const float ZONE_BEAT_EXTRA_WIDTH_PX = 2.5f;		// 拍の間に、外枠を太くする量（ピクセル）
static const float ZONE_BEAT_WHITE = 1.2f;				// 拍の間に、外枠に足す白の明るさ
// 予告の大きさ（同じ面積の円の半径）で、面の塗りを薄くする。小さい円（敵の範囲攻撃 約 2 m・パンチ 2.4 m）はそのまま、
// のしかかり（6 m）・なぎ払い（片側ぜんぶ）・吠える輪・突進の直線は、面の塗りを ZONE_LARGE_FACE_SCALE 倍にする
static const float ZONE_SMALL_SIZE = 3.0f;				// これ以下の大きさは、面の塗りを変えない
static const float ZONE_LARGE_SIZE = 6.0f;				// これ以上の大きさは、面の塗りをいちばん薄くする
static const float ZONE_LARGE_FACE_SCALE = 0.3f;		// 大きな予告の、面の塗り（うすい色・斜めの縞・出た直後の光）の倍率
static const float ZONE_LARGE_BAND_SCALE = 0.5f;		// 大きな予告の、満ちた所の先頭の後ろに伸びる明るさの坂の倍率
static const float ZONE_LARGE_HATCH_SPEED_SCALE = 0.4f;	// 大きな予告の、斜めの縞が流れる速さの倍率（広い面で縞が速く流れると、目がちらつく）
// 雑魚の敵の円い予告の、満ちる帯の先頭の線の倍率（外枠 1 本を主役にする。先頭の線は 2.6 → 約 1.4 で、外枠の始めの明るさ 1.6 より少し下）。
// 外枠・先頭・帯で赤が 2～3 本に見え、金の輪と重なって的のように見えた（AD のレビュー 8 回目）。ボスの予告には使わない
static const float ZONE_MINOR_FRONT_LINE_SCALE = 0.55f;
// 消された予告円がほどける絵（GLOW_AOE の param がこの値以上なら、param - AOE_UNRAVEL_BASE が 0～1 のほどけた割合）と、切れ切れの弧の数
static const float AOE_UNRAVEL_BASE = 2.0f;
static const float AOE_UNRAVEL_DASHES = 10.0f;
//   frontLineScale … 先頭の線の明るさ（白も含む）の倍率。ふつうは 1
//   faceGain       … 面の塗りの倍率。ふつうは 1。雑魚の敵の円が重なったときは、重なった枚数で割った値（足し算で濃くならないように）
void ZoneGlow(float inside, float edgePixels, float fillCoord, float fillFront, float progress, float time, float2 worldXZ, float sizeMeters, float frontLineScale, float faceGain, out float intensity, out float white)
{
	// 0 = 小さい予告、1 = 大きな予告
	const float largeness = smoothstep(ZONE_SMALL_SIZE, ZONE_LARGE_SIZE, sizeMeters);
	const float faceScale = lerp(1.0f, ZONE_LARGE_FACE_SCALE, largeness);

	// 形の外では、ふちまでの距離が負になる。そのまま exp(-距離) に入れると、遠い所（数百ピクセル以上）であふれて無限大になり、
	// 「形の外 = 0」と掛けたときに NaN（壊れた値）になる（カメラが寄って予告が大きく映ると、画面の一部が 1 コマ真っ黒に抜けた）。
	// 形の外は、どのみち inside = 0 で消すので、距離は 0 で止めておく
	edgePixels = max(edgePixels, 0.0f);

	// 進み具合が負なら「攻撃が当たった直後」：ふちの線だけを光らせる（範囲の中は塗らない。中の猫やボスを白く飛ばさないように）
	if (progress < 0.0f)
	{
		const float outlineOnly = 1.0f - smoothstep(1.5f, 3.5f, edgePixels);
		intensity = inside * (outlineOnly * 2.2f + exp(-min(edgePixels, 200.0f) * 0.15f) * 0.25f);
		white = inside * outlineOnly * 0.5f;
		return;
	}
	const float urgency = saturate(progress);

	// 脈打ち：攻撃が近づくほど、速く・深くする（6 回/秒 → 24 回/秒、ゆれ幅 10% → 35%）
	const float pulseSpeed = lerp(6.0f, 24.0f, urgency * urgency);
	const float pulseDepth = lerp(0.10f, 0.35f, urgency);
	// 出る直前の「今だ」の合図：進み具合の最後の 3 割（BEAT_START～1）を 2 つに分け、それぞれの前半だけ、外枠をはっきり明るく・太くする（2 拍の点滅）。
	// 渡ってくるのは進み具合（割合）だけなので、秒ではなく割合で決める（敵の小さい円 0.78 秒でも、1 拍が約 0.12 秒あって目で数えられる）
	const float beatPhase = saturate((progress - ZONE_BEAT_START) / (1.0f - ZONE_BEAT_START)) * 2.0f;
	const float inBeatWindow = step(ZONE_BEAT_START, progress);
	const float beat = inBeatWindow * step(beatPhase, 1.999f) * (1.0f - smoothstep(0.40f, 0.60f, frac(beatPhase)));
	// 拍と拍の間は、外枠を少し暗くする（明るい拍との差を大きくして、2 拍をはっきり数えられるようにする）
	const float beatGain = lerp(1.0f, lerp(ZONE_BEAT_GAP_GAIN, ZONE_BEAT_ON_GAIN, beat), inBeatWindow);

	// 点滅している間は、細かい脈打ちを止める（2 拍が、24 回/秒のちらつきに埋もれない）
	const float pulse = lerp(1.0f - pulseDepth * (0.5f + 0.5f * sin(time * pulseSpeed)), 1.0f, beat);

	// 外枠：時間とともに太く・明るくする（1.5 → 4 ピクセル、明るさ 1.6 → 3.0）。「もうすぐ来る」が外枠だけで読める。
	// 点滅の拍の間は、さらに 2.5 ピクセル太く・2.6 倍明るくする（塗りは変えない。小さい円が「塗りつぶした円」に見えないように）
	const float outlineWidth = lerp(1.5f, 4.0f, urgency) + beat * ZONE_BEAT_EXTRA_WIDTH_PX;
	const float outline = 1.0f - smoothstep(outlineWidth, outlineWidth + 1.5f, edgePixels);
	const float outlineStrength = lerp(1.6f, 3.0f, urgency) * beatGain;
	const float edgeHalo = exp(-min(edgePixels, 200.0f) * 0.08f) * 0.16f;

	// 出た直後（最初の 1 割）は、面ぜんたいを少し強く光らせて、「どこが危ないか」を 0.2 秒以内に読ませる
	const float appear = 1.0f - smoothstep(0.0f, 0.12f, urgency);

	// 面：うすい塗り（外枠の約 5%）と、斜めの縞（世界の座標で 1 m に約 1 本。予告の大きさに関係なく同じ細かさ）。
	// 縞は「危ない面」の印。同心円の縞（前の形）は、時間が経っても絵が変わらず、床の模様とも混ざった
	const float hatchCoord = (worldXZ.x + worldXZ.y) * 1.1f - time * 0.9f * lerp(1.0f, ZONE_LARGE_HATCH_SPEED_SCALE, largeness);
	const float hatchBand = frac(hatchCoord);
	const float hatchPixels = min(hatchBand, 1.0f - hatchBand) / max(fwidth(hatchCoord), 0.00001f);
	const float hatch = 1.0f - smoothstep(1.0f, 2.2f, hatchPixels);
	// （0.08 + 0.10 だと、予告の色が明るい（6～9）ので、面が橙一色に塗られて「塗りつぶした円盤」に戻った。床を暗くする処理と合わせて、面は読める）
	// 大きな予告は、面を faceScale 倍に薄くする（舞台の半分を橙一色に塗りつぶして、中の猫と床が沈んだ）。危ない所は、ふちの線で読ませる
	const float face = (0.025f + 0.05f * hatch + appear * 0.08f) * faceScale;

	// 満ちていく帯 1 本：中心から外へ、先頭の線と、その後ろに伸びる明るさの坂。満ちた所 = 過ぎた時間、残り = 残り時間
	const float filled = step(fillCoord, fillFront);
	const float pixelsPerUnit = 1.0f / max(fwidth(fillCoord), 0.00001f);
	const float frontPixels = abs(fillCoord - fillFront) * pixelsPerUnit;
	// 先頭の線は、細く（約 1～2 ピクセル）明るく。「今ここまで来た」をひと目で読ませる
	const float frontLine = (1.0f - smoothstep(1.0f, 2.2f, frontPixels)) * step(0.001f, fillFront) * step(fillCoord, 0.999f);
	const float frontBand = filled * smoothstep(fillFront - 0.10f, fillFront, fillCoord) * 0.22f * lerp(1.0f, ZONE_LARGE_BAND_SCALE, largeness);
	const float fillBody = filled * 0.02f * faceScale;

	// 面の塗り（内側のにじみ・うすい塗り・満ちた所・帯）には faceGain を掛ける。外枠と先頭の線は、そのまま
	intensity = inside * ((outline * outlineStrength + edgeHalo * faceGain) * pulse + (face + fillBody + frontBand) * faceGain + frontLine * 2.6f * frontLineScale);
	white = inside * (outline * (0.30f * pulse * urgency + beat * ZONE_BEAT_WHITE) + frontLine * 0.8f * frontLineScale);
}

// --- 演出の「形の部品」（GLOW_BLAST の中で、phase で選ぶ） ---
// pow の底は、必ず saturate で 0～1 に収める（進み具合が 1 を少しでも超えると底が負になり、pow が NaN を返して、画面が黒く抜ける）
// 「光る円盤」ではなく、輪・しみ・土煙・すじ・尾、という形で出来事を描き分ける。面を塗らないので、中の猫や敵を隠さない
#define BLAST_STYLE_STRIDE 1000.0f

// ① 細い輪。outward が true なら中心から外へ走り（衝撃・撃破・よけた）、false なら外から内へ縮む（敵が出てくる）。
// 幅は今の半径の 8%（ただし画面で 3～4 ピクセルまで）。内側の塗りは輪の明るさの 1 割以下。白いのは出た直後の輪の芯だけ
void BlastRing(float2 centered, float radius, float radiusPerPixel, float progress, float seed, bool isInward, out float intensity, out float white)
{
	const float2 direction = centered / max(radius, 0.001f);
	float front;
	float strength;
	if (!isInward)
	{
		// 速く出て、ゆっくり止まる（3 乗の減速）。最初の 3 割で半径の 66% まで走る
		front = lerp(0.05f, 0.97f, 1.0f - pow(saturate(1.0f - progress), 3.0f));
		// すぐ消える（2 乗。前の 1.3 乗だと、半分過ぎても 4 割の明るさが残り、敵の予告の輪と同じ明るさで重なって見えた）
		strength = pow(saturate(1.0f - progress), 2.0f);
	}
	else
	{
		// 外から内へ、だんだん速く縮む。最初にふっと現れて、縮みきる直前に消える
		front = lerp(0.97f, 0.12f, progress * progress);
		strength = smoothstep(0.0f, 0.12f, progress) * (1.0f - smoothstep(0.8f, 1.0f, progress));
	}
	// 線の半分の幅。小さすぎると消えるので、最低 1.5 ピクセルは残す。
	// 大きい輪（衝撃波など）は半径の 4% だと画面で太い線になり、敵の予告の太い外枠と見分けがつかなかったので、2 ピクセルで頭打ちにする（細い線 = 自分の演出）
	const float halfWidth = clamp(front * 0.04f, radiusPerPixel * 1.5f, radiusPerPixel * 2.0f);
	const float distanceToFront = abs(radius - front);
	const float band = 1.0f - smoothstep(halfWidth * 0.5f, halfWidth, distanceToFront);

	// 走ってきた側に、うすい尾（内側の塗り）。輪の明るさ 1.6 に対して 0.12 まで
	const float behind = isInward ? (radius - front) : (front - radius);
	const float trail = step(0.0f, behind) * exp(-max(behind, 0.0f) / max(front * 0.18f, 0.02f)) * 0.12f;

	// 輪の明るさを、ちぎれたようにむらにする（きれいな円より、衝撃に見える）
	const float tear = 0.55f + 0.9f * Fbm(direction * 3.0f + float2(seed, progress * 2.0f) + 90.0f, 1024.0f, 2);
	intensity = (band * 1.6f * tear + trail) * strength;
	white = band * 0.6f * pow(saturate(1.0f - progress * 3.0f), 2.0f) * strength;
}

// 敵が出てくる印。攻撃の予告（赤橙・面・満ちる・太い外枠）と形で見分けがつくよう、
// 細い「破線」の輪を 2 本、ゆっくり回しながら内へ縮める。面は塗らない。明るさは予告の外枠より下
void BlastSpawnMark(float2 centered, float radius, float radiusPerPixel, float progress, out float intensity)
{
	const float DASH_COUNT = 18.0f;
	const float turn = SafeAtan2(centered.y, centered.x) / (2.0f * PI);
	const float appear = smoothstep(0.0f, 0.15f, progress) * (1.0f - smoothstep(0.75f, 1.0f, progress));
	intensity = 0.0f;
	[unroll] for (int ringIndex = 0; ringIndex < 2; ringIndex++)
	{
		// 2 本めは少し内側で、逆向きに回る
		const float spin = (ringIndex == 0) ? progress * 0.6f : -progress * 0.6f;
		const float front = lerp(0.95f - ringIndex * 0.22f, 0.45f - ringIndex * 0.15f, progress);
		const float halfWidth = radiusPerPixel * 1.2f;
		const float band = 1.0f - smoothstep(halfWidth, halfWidth * 2.0f, abs(radius - front));
		const float dashPhase = frac((turn + spin) * DASH_COUNT);
		const float dash = smoothstep(0.05f, 0.12f, dashPhase) * (1.0f - smoothstep(0.50f, 0.57f, dashPhase));
		intensity += band * dash * ((ringIndex == 0) ? 1.0f : 0.6f);
	}
	intensity *= appear;
}

// ⑤ 地面に残るしみ。ふちがぎざぎざの、はねた形。真ん中より、ふちを明るく（乾いたしみの輪）。最後の 45% で消える
void BlastStain(float2 centered, float radius, float progress, float seed, out float intensity)
{
	const float2 direction = centered / max(radius, 0.001f);
	const float edgeNoise = Fbm(direction * 2.4f + seed + 10.0f, 1024.0f, 3);
	const float splatRadius = 0.38f + 0.34f * edgeNoise;
	const float body = 1.0f - smoothstep(splatRadius - 0.05f, splatRadius, radius);
	const float rim = smoothstep(splatRadius - 0.14f, splatRadius - 0.03f, radius) * body;
	const float mottled = 0.45f + 0.55f * Fbm(centered * 4.0f + seed + 30.0f, 1024.0f, 2);

	// まわりに飛んだ小さなしずく。外向きの格子のマスごとに、乱数で 1 粒置くかどうかを決める
	const float2 dropCoord = float2(direction.x * 5.0f + direction.y * 2.0f + seed, radius * 7.0f);
	const float2 dropCell = floor(dropCoord);
	const float2 dropLocal = frac(dropCoord) - 0.5f - (Hash22(dropCell + seed) - 0.5f) * 0.5f;
	const float drops = (1.0f - smoothstep(0.10f, 0.16f, length(dropLocal))) * step(0.72f, Hash21(dropCell + 7.0f)) * step(splatRadius, radius) * step(radius, 0.95f);

	const float appear = smoothstep(0.0f, 0.04f, progress);
	const float fade = 1.0f - smoothstep(0.55f, 1.0f, progress);
	intensity = (body * mottled * 0.30f + rim * 0.45f + drops * 0.5f) * appear * fade;
}

// ⑥ 土煙の輪。地面を低く広がる、太くてもこもこした帯。外のふちだけくっきり、内側はふわっと残る
void BlastDust(float2 centered, float radius, float progress, float seed, out float intensity)
{
	const float2 direction = centered / max(radius, 0.001f);
	const float front = lerp(0.12f, 1.0f, 1.0f - pow(saturate(1.0f - progress), 2.2f));
	const float outside = radius - front;
	const float behind = -outside;
	const float band = (outside > 0.0f) ? exp(-outside * outside / 0.0009f) : exp(-behind * behind / (0.06f * front * front + 0.002f));
	// もこもこのかたまり。外へ流れるように、模様を半径方向へずらす
	const float puffs = Fbm(direction * 3.5f + float2(radius * 4.0f - progress * 3.0f, seed) + 150.0f, 1024.0f, 3);
	intensity = band * (0.25f + 1.1f * puffs * puffs) * pow(saturate(1.0f - progress), 1.2f) * 0.8f;
}

// ③ 放射状のすじ。中心から外へ、長さのばらばらな細い線が飛び出していく。真ん中は空ける（出来事の点を隠さない）
void BlastStreaks(float2 centered, float radius, float radiusPerPixel, float progress, float seed, out float intensity, out float white)
{
	const float RAY_COUNT = 14.0f;
	const float turn = SafeAtan2(centered.y, centered.x) / (2.0f * PI) * RAY_COUNT;
	const float cell = floor(turn);
	const float local = frac(turn) - 0.5f;
	const float offsetHash = Hash21(float2(cell, seed));
	const float lengthHash = Hash21(float2(cell + 31.0f, seed + 3.0f));
	const float rayCenter = (offsetHash - 0.5f) * 0.6f;
	const float alive = step(0.2f, lengthHash);
	const float rayLength = 0.45f + 0.55f * lengthHash;

	// 線までの距離（ピクセル）。根元ほど太く、先ほど細い
	const float pixelDistance = abs(local - rayCenter) * (2.0f * PI / RAY_COUNT) * radius / radiusPerPixel;
	const float widthPixels = lerp(2.6f, 0.9f, saturate(radius / rayLength));
	const float rayLine = 1.0f - smoothstep(widthPixels * 0.5f, widthPixels, pixelDistance);

	// 線の切れはし（頭と尾）を、外へ走らせる。頭がいちばん明るい
	const float head = rayLength * saturate(0.25f + 1.6f * progress);
	const float tail = head * saturate(0.15f + progress * 1.1f);
	const float segment = smoothstep(tail, tail + 0.03f, radius) * (1.0f - smoothstep(head - 0.02f, head, radius));
	const float towardHead = saturate((radius - tail) / max(head - tail, 0.01f));
	intensity = rayLine * segment * (0.35f + 0.9f * towardHead) * alive * pow(saturate(1.0f - progress), 1.5f) * 2.0f;
	white = intensity * 0.35f * pow(saturate(1.0f - progress), 3.0f);
}

// 弾の尾。板の uv.x = 1 が弾の頭、0 が尾の先。頭ほど太く明るく、先へ向かって細く消える
void BlastTail(float2 uv, float strength, out float intensity, out float white)
{
	const float along = uv.x;
	const float across = abs(uv.y * 2.0f - 1.0f);
	const float halfWidth = 0.15f + 0.85f * along;
	const float shape = saturate(1.0f - across / halfWidth);
	intensity = shape * shape * pow(saturate(along), 1.6f) * strength;
	white = 0.0f;
}

// ハートまでの距離（下の先が原点、上のふくらみが高さ 1 あたり。中では負）。Hud.hlsl の HeartDistance と同じ式（Inigo Quilez さんの式）
float GlowHeartDistance(float2 p)
{
	p.x = abs(p.x);
	if (p.y + p.x > 1.0f)
	{
		return length(p - float2(0.25f, 0.75f)) - 0.35355339f;
	}
	const float2 toTop = p - float2(0.0f, 1.0f);
	const float2 toMiddle = p - 0.5f * max(p.x + p.y, 0.0f);
	return sqrt(min(dot(toTop, toTop), dot(toMiddle, toMiddle))) * sign(p.x - p.y);
}

// 回復の玉：カメラを向いた板に、ふっくらしたハート。面はうすく、ふちを明るく、まわりにやわらかい光。
// param は明るさの倍率（消える前の点滅に使う）。白は使わない（白 = 当たった瞬間の芯だけ）
void BlastHeart(float2 centered, float param, out float intensity)
{
	// 板の uv.y = 0 が画面の上なので、上を +y にした座標にする
	const float2 p = float2(centered.x, -centered.y);
	const float HEART_SCALE = 0.62f;
	const float distance = GlowHeartDistance((p + float2(0.0f, 0.58f)) / HEART_SCALE) * HEART_SCALE;
	const float pixel = max(fwidth(distance), 0.00001f);
	const float fill = 1.0f - smoothstep(-pixel, pixel, distance);
	// ふちの内側の明るい線（形を、暗い床の上でもくっきり読ませる）
	const float edge = (1.0f - smoothstep(pixel, pixel * 3.0f, abs(distance + pixel * 2.0f))) * fill;
	// 左上に、ふくらみのつや（同じ色を少し強く。白にはしない）
	const float gloss = (1.0f - smoothstep(0.0f, 0.16f, length(p - float2(-0.20f, 0.30f)))) * fill;
	const float halo = exp(-min(max(distance, 0.0f), 4.0f) * 9.0f) * 0.35f * saturate(1.0f - length(centered));
	intensity = (fill * 0.55f + edge * 0.9f + gloss * 0.5f + halo) * param;
}

// はさみ雷の「たまり具合」の輪（地面）。param は、たまり具合（0～1）。
// 外の細い輪はいつも見せ、たまった分だけ、12 時の向きから時計回りに太い弧が満ちる。満ちきったら、輪全体が脈打つ（敵を入れれば落ちる）
void BlastCharge(float2 centered, float radius, float radiusPerPixel, float param, float time, out float intensity)
{
	const float RING_RADIUS = 0.94f;
	const float distanceToRing = abs(radius - RING_RADIUS);
	const float thin = 1.0f - smoothstep(radiusPerPixel * 0.8f, radiusPerPixel * 1.8f, distanceToRing);
	const float thick = 1.0f - smoothstep(radiusPerPixel * 3.0f, radiusPerPixel * 4.4f, distanceToRing);
	// 12 時（板の奥 = -y）から時計回りの角度の割合（0～1）
	const float turn = frac(SafeAtan2(centered.x, -centered.y) / (2.0f * PI) + 1.0f);
	const float charged = saturate(param);
	const float arc = step(turn, charged) * step(0.001f, charged);
	const float isFull = step(0.999f, charged);
	const float pulse = 0.75f + 0.25f * sin(time * 9.0f);
	// 内側のうすい塗りは、満ちたときだけ（落ちる場所を面で示す。ふだんは塗らない）
	const float face = (1.0f - smoothstep(RING_RADIUS - 0.02f, RING_RADIUS, radius)) * 0.06f * isFull * pulse;
	// 満ちる先頭に、小さな明るい点（今どこまで来たか）
	const float headTurn = abs(turn - charged);
	const float head = (1.0f - smoothstep(0.0f, 0.025f, min(headTurn, 1.0f - headTurn))) * thick * (1.0f - isFull) * step(0.001f, charged);
	intensity = thin * 0.30f + thick * arc * lerp(1.1f, 1.6f * pulse, isFull) + head * 1.2f + face;
}

// タイミング打ちの「押しどき」の輪（地面）。param は輪の半径（板の半分を 1 とした割合）。1 本の細い線だけ（うるさくしない）
void BlastCue(float radius, float radiusPerPixel, float param, out float intensity)
{
	const float distanceToRing = abs(radius - param);
	intensity = 1.0f - smoothstep(radiusPerPixel * 0.7f, radiusPerPixel * 1.7f, distanceToRing);
}

// 弾を撃つ敵の「構え」の線（地面）。板の uv.y = 1 が敵の足元、0 が線の先（撃つ向き）。param は構えの進み具合（0～1。1 で撃つ）。
// 細い線 1 本と、先へ流れる小さな「く」の字（どちらへ飛ぶかを、止まった絵でも動きでも読ませる）。先はうすく消す。
// 予告円（面・満ちる・太い外枠）と見分けがつくよう、面は塗らない。plateSize は板の大きさ（m。x = 幅、y = 長さ）
void BlastAim(float2 uv, float2 plateSize, float param, float time, out float intensity)
{
	const float progress = saturate(param);
	const float along = 1.0f - uv.y;
	const float alongMeters = along * plateSize.y;
	const float acrossMeters = (uv.x - 0.5f) * plateSize.x;
	// 線の太さ（片側のピクセル数）：うすく細い（0.7）→ 少し太い（1.8）
	const float acrossPixels = abs(uv.x - 0.5f) / max(fwidth(uv.x), 0.00001f);
	const float halfWidthPixels = lerp(0.7f, 1.8f, progress);
	const float aimLine = 1.0f - smoothstep(halfWidthPixels, halfWidthPixels + 1.0f, acrossPixels);
	// 構えに入った瞬間は短く、すぐ（進み具合の 3 割で）いっぱいまで伸びる。先の 4 割で、うすく消す。根元は敵の体の下から出す
	const float reach = lerp(0.35f, 1.0f, saturate(progress * 3.3f));
	const float lengthFade = smoothstep(0.0f, 0.05f, along) * (1.0f - smoothstep(reach * 0.55f, reach, along));
	// 先へ流れる「く」の字（頂点が撃つ向き）。間は 1.1 m、速さ 4 m/秒。腕の長さ（片側）は 0.18 m
	const float CHEVRON_SPACING = 1.1f;
	const float CHEVRON_SPEED = 4.0f;
	const float CHEVRON_ARM = 0.18f;
	const float chevronCoord = (alongMeters + abs(acrossMeters) - time * CHEVRON_SPEED) / CHEVRON_SPACING;
	const float chevronBand = frac(chevronCoord);
	const float chevronPixels = min(chevronBand, 1.0f - chevronBand) / max(fwidth(chevronCoord), 0.00001f);
	const float chevron = (1.0f - smoothstep(0.8f, 1.8f, chevronPixels)) * (1.0f - smoothstep(CHEVRON_ARM * 0.8f, CHEVRON_ARM, abs(acrossMeters)));
	intensity = (aimLine * lerp(0.7f, 1.6f, progress) + chevron * lerp(0.25f, 0.8f, progress)) * lengthFade;
}

// 「はさまれて撃てない」敵の足元の金の輪。param が 0～1 の間は、締まった輪の半径（板の半分を 1 とした割合）。
// 締まっている間は、5 か所に切れ目のある輪（鎖・かんぬきの感じ）にして、切れ目をゆっくり回す。
// （前は細い実線の輪で、猫の足元の輪・リングと同じ形のため「封じている」ではなく「狙っている的」に見えた）
// param が 1 を超えたら「ほどける」途中（param - 1 = 0～1）：輪が少しゆるんで広がりながら、12 本の切れはしに分かれ、短くなって消える
void BlastBind(float2 centered, float radius, float radiusPerPixel, float param, float time, out float intensity)
{
	// 先に 0 を入れておく（途中で return する道があるので、コンパイラーの「値が入っていないかも」の警告を出さない）
	intensity = 0.0f;
	const float halfWidth = radiusPerPixel * 1.1f;
	if (param <= 1.0f)
	{
		const float LINK_COUNT = 5.0f;
		// 切れ目の幅（1 つの鎖の何割か）と、回る速さ（1 秒に何周か）
		const float GAP_FRACTION = 0.16f;
		const float SPIN_TURNS_PER_SEC = 0.06f;
		// 実線より少し太く（締まった輪の線を、猫の足元の細い線と見分ける）
		const float linkHalfWidth = radiusPerPixel * 1.6f;
		const float distanceToRing = abs(radius - param);
		const float band = 1.0f - smoothstep(linkHalfWidth, linkHalfWidth * 1.8f, distanceToRing);
		const float turn = SafeAtan2(centered.y, centered.x) / (2.0f * PI) + frac(time * SPIN_TURNS_PER_SEC);
		const float linkPhase = frac(turn * LINK_COUNT);
		// 切れ目は、鎖の端（0 と 1 の近く）。ふちは 1～2 ピクセルぶんぼかす
		const float edgeSoft = 0.02f;
		const float link = smoothstep(GAP_FRACTION * 0.5f, GAP_FRACTION * 0.5f + edgeSoft, linkPhase)
			* (1.0f - smoothstep(1.0f - GAP_FRACTION * 0.5f - edgeSoft, 1.0f - GAP_FRACTION * 0.5f, linkPhase));
		intensity = band * link;
		return;
	}
	const float unravel = saturate(param - 1.0f);
	const float SEGMENT_COUNT = 12.0f;
	const float ringRadius = lerp(0.62f, 0.85f, unravel);
	const float band = 1.0f - smoothstep(halfWidth, halfWidth * 2.0f, abs(radius - ringRadius));
	// 切れはし：少し回りながら、残る割合が 1 → 0 へ短くなる
	const float turn = SafeAtan2(centered.y, centered.x) / (2.0f * PI) + unravel * 0.08f;
	const float segmentPhase = frac(turn * SEGMENT_COUNT);
	const float keep = 1.0f - unravel;
	const float segment = 1.0f - smoothstep(keep * 0.9f, keep * 0.9f + 0.06f, segmentPhase);
	intensity = band * segment * (1.0f - unravel);
}

// タイミング打ちの「使えるか」の金の弧（猫の足元の輪の外）。param は満ちた割合（0～1）。12 時（板の奥 = -y）から時計回りに満ちる。
// 細い線 1 本だけ。明るさ（使える・強くなっている・待ち・満ちた瞬間の光）は、色の明るさで GameView が決める
void BlastTimingArc(float2 centered, float radius, float radiusPerPixel, float param, out float intensity)
{
	const float ARC_RADIUS = 0.9f;
	const float band = 1.0f - smoothstep(radiusPerPixel * 0.8f, radiusPerPixel * 1.8f, abs(radius - ARC_RADIUS));
	const float turn = frac(SafeAtan2(centered.x, -centered.y) / (2.0f * PI) + 1.0f);
	const float filled = saturate(param);
	// 満ちきっていれば 1 周つなげる（継ぎ目に 1 ピクセルの切れ目が出ないように）
	const float arc = max(step(turn, filled) * step(0.001f, filled), step(0.999f, filled));
	intensity = band * arc;
}

// 結びの糸で切った瞬間の、細長い切り傷の光。板の uv.x が線の向き（0 → 1 へ走る）、uv.y が幅。param は進み具合（0～1）。
// 光の頭が端から端へ速く走り、後ろから消えていく。真ん中ほど太い、細い三日月形
void BlastSlash(float2 uv, float param, out float intensity)
{
	const float progress = saturate(param);
	const float head = saturate(progress * 2.5f);
	const float tail = saturate(progress * 2.5f - 0.7f);
	const float along = uv.x;
	const float segment = smoothstep(tail, tail + 0.08f, along) * (1.0f - smoothstep(head - 0.02f, head, along));
	const float halfWidth = 0.08f + 0.42f * sin(saturate(along) * PI);
	const float across = abs(uv.y * 2.0f - 1.0f);
	const float shape = 1.0f - smoothstep(halfWidth * 0.35f, halfWidth, across);
	intensity = shape * segment * pow(saturate(1.0f - progress), 1.5f) * 1.8f;
}

// ボスの気絶の星（カメラを向けた板）。角の丸い 5 つ角の星を、面＋ふちの内側の明るい線＋まわりのにじみで描く。
// param は明るさの倍率（1 = ふつう、消えるとき 0 へ）。seed（星の番号）ごとに、ゆっくり自分も回す
static const float DIZZY_STAR_OUTER = 0.62f;	// 角の先までの半径（板の半分を 1 とした割合）
static const float DIZZY_STAR_INNER = 0.48f;	// 角のくぼみの深さ（1 に近いほど浅い）
static const float DIZZY_STAR_ROUND = 0.10f;	// 角を丸める量
static const float DIZZY_STAR_SPIN = 1.4f;		// 星が自分で回る速さ（ラジアン毎秒）
// 5 つ角の星までの距離（中は負）。p は上を +y にした座標。r は角の先の半径、innerRatio は角のくぼみの深さ
float DizzyStarDistance(float2 p, float r, float innerRatio)
{
	const float2 k1 = float2(0.809016994f, -0.587785252f);
	const float2 k2 = float2(-k1.x, k1.y);
	p.x = abs(p.x);
	p -= 2.0f * max(dot(k1, p), 0.0f) * k1;
	p -= 2.0f * max(dot(k2, p), 0.0f) * k2;
	p.x = abs(p.x);
	p.y -= r;
	const float2 ba = innerRatio * float2(-k1.y, k1.x) - float2(0.0f, 1.0f);
	const float h = clamp(dot(p, ba) / dot(ba, ba), 0.0f, r);
	return length(p - ba * h) * sign(p.y * ba.x - p.x * ba.y);
}

void BlastDizzyStar(float2 centered, float param, float seed, float time, out float intensity, out float white)
{
	const float angle = time * DIZZY_STAR_SPIN + seed * 1.3f;
	const float s = sin(angle);
	const float c = cos(angle);
	const float2 p = float2(centered.x * c - centered.y * s, -(centered.x * s + centered.y * c));
	const float distance = DizzyStarDistance(p, DIZZY_STAR_OUTER - DIZZY_STAR_ROUND, DIZZY_STAR_INNER) - DIZZY_STAR_ROUND;
	const float pixel = max(fwidth(distance), 0.00001f);
	const float fill = 1.0f - smoothstep(-pixel, pixel, distance);
	// ふちの内側の明るい線（暗い夜の床や、ボスの毛の上でも形がくっきり読める）
	const float edge = (1.0f - smoothstep(pixel, pixel * 3.0f, abs(distance + pixel * 2.0f))) * fill;
	// 真ん中は少し白っぽく（金の星のつや）。まわりに短いにじみ
	const float core = (1.0f - smoothstep(0.0f, 0.30f, length(centered))) * fill;
	const float halo = exp(-min(max(distance, 0.0f), 4.0f) * 7.0f) * 0.30f * saturate(1.0f - length(centered));
	intensity = (fill * 0.60f + edge * 0.9f + halo) * param;
	white = core * 0.35f * param;
}

// 板の、uv の 0～1 にあたる世界の長さ（m。x = uv.x の向き、y = uv.y の向き）を返す。
// uv も世界の位置も板の上で一次の式なので、画面の 1 ピクセルの差どうしの比から、ちょうどの値が出る（カメラの向きに関係しない）
float2 PlateSizeMeters(float2 uv, float2 worldXZ)
{
	const float2 uvX = ddx(uv);
	const float2 uvY = ddy(uv);
	const float2 worldX = ddx(worldXZ);
	const float2 worldY = ddy(worldXZ);
	// 2x2 の行列 [uvX uvY] の逆を掛けて、uv の 1 あたりの世界の変化を出す。板が真横から見えて行列式が 0 に近いときも、0 で割らない
	const float determinant = uvX.x * uvY.y - uvY.x * uvX.y;
	const float safeDeterminant = (abs(determinant) < 1.0e-12f) ? 1.0e-12f : determinant;
	const float2 perU = (worldX * uvY.y - worldY * uvX.y) / safeDeterminant;
	const float2 perV = (worldY * uvX.x - worldX * uvY.x) / safeDeterminant;
	return float2(length(perU), length(perV));
}

// 光の強さを、色ごと（rgb）に返す。ふつうは3つとも同じ値だが、形の中で色を変えたいときは、ここで変えてよい。
//   kind  … 光るものの種類（上の GLOW_ の番号）
//   time  … 時間（秒）
//   phase … 動きのずらし（Material::animationPhase）
//   param … 種類ごとに意味の変わる値（Material::effectParam）
float3 ComputeGlow(VSOutput input, int kind, float time, float phase, float param)
{
	const float2 centered = input.uv * 2.0f - 1.0f;
	const float radius = length(centered);
	float intensity = 0.0f;
	// 光の色に足す白の明るさ（芯が白く熱く見える所だけ使う。最後に WhiteHot で色ごとの値に直す）
	float white = 0.0f;
	// 1 ピクセルが radius でいくつぶんか（ふちの線を、形の大きさに関係なく同じ太さで描くのに使う）
	const float radiusPerPixel = max(fwidth(radius), 0.00001f);
	// 板の大きさ（m）。ddx / ddy は、種類で枝分かれする前（全ピクセルが同じ道を通る所）で取る
	const float2 plateSize = PlateSizeMeters(input.uv, input.worldPosition.xz);
	const float plateRadius = 0.5f * min(plateSize.x, plateSize.y);
	// 敵の予告の「形の中」（1 = 中）。舞台の端の切り口の線を、明るさではなく形の判定で出すのに使う
	float zoneInside = 0.0f;

	if (kind == GLOW_SOFT)
	{
		// 真ん中が強く、ふちへ向かってなめらかに消える（板に内接する円のふち = radius 1 で、ちょうど 0。四隅も 0）。
		// 前は「(1 - 半径) の 2 乗」だけだった。明るい粒（光の色 × 数十）だと、半径の 8 割まで白く飽和して平らな板になり、
		// 数ピクセルの粒では四角に見えた。ぼんやりした裾（2 乗 × 0.3）と、真ん中に集まった芯（5 乗 × 2.2）に分けて、
		// 飽和する所を真ん中に寄せる（全体の光の量は前の約 9 割）
		const float falloff = saturate(1.0f - radius);
		const float falloff2 = falloff * falloff;
		intensity = falloff2 * 0.3f + falloff2 * falloff2 * falloff * 2.2f;
	}
	else if (kind == GLOW_FLAME)
	{
		// 下が太く上が細い形を、上へ流れるノイズで削って揺らめかせる
		const float height = 1.0f - input.uv.y;
		const float flowing = Fbm(float2(centered.x * 1.6f + phase, height * 2.2f - time * 2.4f + phase * 3.0f) + 64.0f, 1024.0f, 4);
		const float width = lerp(0.85f, 0.05f, pow(saturate(height), 0.75f));
		const float shape = saturate(1.0f - abs(centered.x + (flowing - 0.5f) * 0.7f * height) / width);
		intensity = shape * saturate(flowing * 1.9f - height * 0.95f) * smoothstep(0.0f, 0.12f, height) * 2.2f;
	}
	else if (kind == GLOW_AOE)
	{
		// 外側の輪（= 当たり判定のふち、半径 1）はいつも見せ、内側は時間とともに外へ向かって埋まっていく（埋まりきったら爆発）
		const float inside = step(radius, 1.0f);
		zoneInside = inside;
		// phase が 0.5 より大きいのは、雑魚の敵の予告（GameView::AddAoeWarnings が 1 を入れる）。ボス・控室の円は 0 のまま
		const float frontLineScale = (phase > 0.5f) ? ZONE_MINOR_FRONT_LINE_SCALE : 1.0f;
		// 雑魚の敵の円は、phase = 2 - 面の塗りの倍率（1 枚なら 1、n 枚と重なっていれば 2 - 1/n）。
		// 重なった所の塗りが、何枚重なっても 1 枚ぶんを超えないようにする（GameView::AddAoeWarnings）
		const float faceGain = (phase > 0.5f) ? saturate(2.0f - phase) : 1.0f;
		if (param > AOE_UNRAVEL_BASE - 0.5f)
		{
			// 持ち主が倒れて消された予告（9 回目。GameView.h の AOE_UNRAVEL_PARAM_BASE と同じ値）：面は塗らず、外枠だけを、
			// 切れ切れの弧にしながら回して細らせ、消す（ぱっと消えるより「ほどけた = もう安全」と読める）
			const float unravel = saturate(param - AOE_UNRAVEL_BASE);
			const float angle = SafeAtan2(centered.y, centered.x);
			const float dashCoord = frac(angle / (2.0f * PI) * AOE_UNRAVEL_DASHES + unravel * 0.35f);
			const float dutyLeft = 1.0f - unravel;
			const float dashWidth = max(fwidth(dashCoord), 0.0001f);
			const float dash = 1.0f - smoothstep(dutyLeft - dashWidth, dutyLeft + dashWidth, dashCoord);
			const float edgePixels = max((1.0f - radius) / radiusPerPixel, 0.0f);
			const float outline = 1.0f - smoothstep(2.0f, 3.5f, edgePixels);
			intensity = inside * outline * dash * 2.2f * (1.0f - unravel * unravel);
			white = 0.0f;
		}
		else
		{
			ZoneGlow(inside, (1.0f - radius) / radiusPerPixel, radius, param, param, time, input.worldPosition.xz, plateRadius, frontLineScale, faceGain, intensity, white);
		}
	}
	else if (kind == GLOW_WING)
	{
		// 根元（uv.x = 0）から広がる羽。葉脈のような筋が走り、ゆっくりきらめく
		const float span = input.uv.x;
		const float across = centered.y;
		const float outline = saturate(1.0f - abs(across) / (sin(span * PI) * 0.85f + 0.02f));
		const float veins = 0.55f + 0.45f * pow(abs(sin((across * 3.0f + span * 2.0f) * 4.0f)), 6.0f);
		const float shimmer = 0.75f + 0.25f * sin(time * 5.0f + span * 9.0f + phase);
		intensity = pow(outline, 0.7f) * veins * shimmer * smoothstep(0.0f, 0.08f, span);
	}
	else if (kind == GLOW_BEAM)
	{
		// 細い芯と、まわりのぼんやりした光。流れるノイズで脈打たせる
		const float core = pow(saturate(1.0f - abs(centered.y)), 6.0f);
		const float flow = 0.6f + 0.4f * Fbm(float2(input.uv.x * 14.0f - time * 3.0f + 512.0f, phase + 8.0f), 1024.0f, 3);
		intensity = core * flow;
	}
	else if (kind == GLOW_SHELL)
	{
		// 見る向きと面が浅い角度の所（輪郭）ほど強く光る
		const float3 viewDirection = normalize(g_cameraPos.xyz - input.worldPosition);
		const float facing = abs(dot(normalize(input.normal), viewDirection));
		intensity = pow(1.0f - facing, 2.0f);
	}
	else if (kind == GLOW_MARKER)
	{
		// 猫の足元の目印。輪と、弾が飛ぶ向きを指す三角（板の奥側 = uv.y が 0 の側に出る。向きは板を回して合わせる）
		const float ringRadius = 0.56f;
		const float ring = 1.0f - smoothstep(0.035f, 0.06f, abs(radius - ringRadius));
		const float inner = (1.0f - smoothstep(ringRadius - 0.10f, ringRadius, radius)) * 0.16f;

		// 三角：先（板のふち）に近いほど細くなる
		const float along = -centered.y;
		const float halfWidth = (1.0f - along) * 0.60f;
		const float arrow = smoothstep(0.66f, 0.70f, along) * (1.0f - smoothstep(halfWidth - 0.03f, halfWidth, abs(centered.x)));

		const float pulse = 0.88f + 0.12f * sin(time * 4.0f + phase);
		intensity = (ring * 1.3f + inner + arrow * 1.5f) * pulse;
	}
	else if (kind == GLOW_BLAST)
	{
		// 演出の「形の部品」。param は進み具合（0 = 出た瞬間、1 = 消える瞬間）。
		// phase に「部品の番号 × BLAST_STYLE_STRIDE + 模様のずらし」を入れて、1 つの種類の中で形を選ぶ（GameView の BlastStyle と番号を合わせること）
		const float style = floor(phase / BLAST_STYLE_STRIDE);
		const float seed = phase - style * BLAST_STYLE_STRIDE;
		if (style < 1.5f)
		{
			BlastRing(centered, radius, radiusPerPixel, param, seed, style > 0.5f, intensity, white);
		}
		else if (style < 2.5f)
		{
			BlastStain(centered, radius, param, seed, intensity);
		}
		else if (style < 3.5f)
		{
			BlastDust(centered, radius, param, seed, intensity);
		}
		else if (style < 4.5f)
		{
			BlastStreaks(centered, radius, radiusPerPixel, param, seed, intensity, white);
		}
		else if (style < 5.5f)
		{
			BlastTail(input.uv, param, intensity, white);
		}
		else if (style < 6.5f)
		{
			BlastSpawnMark(centered, radius, radiusPerPixel, param, intensity);
		}
		else if (style < 7.5f)
		{
			BlastHeart(centered, param, intensity);
		}
		else if (style < 8.5f)
		{
			BlastCharge(centered, radius, radiusPerPixel, param, time, intensity);
		}
		else if (style < 9.5f)
		{
			BlastCue(radius, radiusPerPixel, param, intensity);
		}
		else if (style < 10.5f)
		{
			BlastAim(input.uv, plateSize, param, time, intensity);
		}
		else if (style < 11.5f)
		{
			BlastBind(centered, radius, radiusPerPixel, param, time, intensity);
		}
		else if (style < 12.5f)
		{
			BlastTimingArc(centered, radius, radiusPerPixel, param, intensity);
		}
		else if (style < 13.5f)
		{
			BlastSlash(input.uv, param, intensity);
		}
		else
		{
			BlastDizzyStar(centered, param, seed, time, intensity, white);
		}
	}
	else if (kind == GLOW_BOLT)
	{
		// 雷。板は縦長で、uv.x が高さ（0 = 地面、1 = 空）。param は残りの強さ（1 = 落ちた瞬間、0 = 消える瞬間）。
		// 高さごとに横へずらした線を描くと、ぎざぎざの稲妻になる。ずらし方を一定時間ごとに変えて、ちらつかせる
		const float flicker = floor(time * 28.0f);
		const float wide = Fbm(float2(input.uv.x * 5.0f + phase * 17.0f, flicker * 0.61f + phase) + 200.0f, 1024.0f, 2) - 0.5f;
		const float fine = Fbm(float2(input.uv.x * 22.0f + phase * 9.0f, flicker * 0.37f) + 300.0f, 1024.0f, 2) - 0.5f;

		// 地面に近いほどずれを小さくして、狙った敵の真上に落ちるようにする
		const float offset = (wide * 1.3f + fine * 0.35f) * smoothstep(0.0f, 0.30f, input.uv.x);
		const float distanceToBolt = abs(centered.y - offset);

		// 太さのゆらぎ：高さごとに太さを変える（ちらつきに合わせて変わる）
		const float thickness = 0.10f * (0.55f + 0.9f * Fbm(float2(input.uv.x * 9.0f + phase * 5.0f, flicker * 0.23f) + 400.0f, 1024.0f, 2));
		const float core = pow(saturate(1.0f - distanceToBolt / thickness), 2.0f);
		const float halo = pow(saturate(1.0f - distanceToBolt / 0.55f), 3.0f) * 0.35f;

		// 枝分かれ：幹の途中から、斜め下（地面の向き）へ細い枝を 2 本出す。根元から先へ向かって細く弱くなる
		float branches = 0.0f;
		[unroll] for (int branchIndex = 0; branchIndex < 2; branchIndex++)
		{
			const float branchSeed = phase * 3.1f + branchIndex * 5.7f + flicker * 0.13f;
			const float branchTop = 0.50f + 0.30f * Hash21(float2(branchSeed, 1.0f));
			const float branchLength = 0.18f + 0.14f * Hash21(float2(branchSeed, 2.0f));
			const float side = (Hash21(float2(branchSeed, 3.0f)) < 0.5f) ? -1.0f : 1.0f;
			// 枝の根元（branchTop）からの、下向きの距離（0～1）
			const float along = saturate((branchTop - input.uv.x) / branchLength);
			const float onBranch = step(input.uv.x, branchTop) * step(branchTop - branchLength, input.uv.x);
			const float bend = Fbm(float2(input.uv.x * 18.0f + branchSeed, flicker * 0.5f) + 500.0f, 1024.0f, 2) - 0.5f;
			const float branchOffset = offset + side * (along * 0.9f + bend * 0.35f * along);
			const float branchWidth = 0.05f * (1.0f - along * 0.8f);
			const float branchCore = pow(saturate(1.0f - abs(centered.y - branchOffset) / branchWidth), 2.0f);
			branches += branchCore * onBranch * (1.0f - along) * 1.3f;
		}

		// 空の側の端は、すっと消す（板のふちで急に切れて見えないように）。
		// 柱を低くした（5.5 m）ので、上の 4 割をかけてゆっくり消し、空から落ちてきたように見せる（上で切れた棒に見えないように）
		const float topFade = 1.0f - smoothstep(0.60f, 1.0f, input.uv.x);
		intensity = (core * 2.2f + halo + branches) * param * topFade;
		// 幹の芯は白く熱くする
		white = (core * core * 1.2f + branches * 0.3f) * param * topFade;
	}
	else if (kind == GLOW_SECTOR)
	{
		// 扇形。板の奥側（uv.y が 0 の側）が扇の真ん中の向きで、phase が開きの半分の角度（ラジアン）。
		// 向きは板を回して合わせる。param（0～1）が進むほど、中心から外へ向かって埋まっていく
		const float angle = SafeAtan2(abs(centered.x), -centered.y);
		const float inside = step(radius, 1.0f) * step(angle, phase);

		// ふちは、外側の弧と、左右のまっすぐな辺。近いほうまでの距離を、ピクセル数に直す
		const float toArc = (1.0f - radius) / radiusPerPixel;
		const float toSide = (phase - angle) * radius / radiusPerPixel;
		const float edgePixels = (phase >= PI - 0.01f) ? toArc : min(toArc, toSide);
		zoneInside = inside;
		// 大きさは、扇と同じ面積の円の半径（開きの半分の角度 phase が π なら、板の円そのもの）
		const float sectorSize = plateRadius * sqrt(saturate(phase / PI));
		ZoneGlow(inside, edgePixels, radius, param, param, time, input.worldPosition.xz, sectorSize, 1.0f, 1.0f, intensity, white);

		// 外側の弧だけを二重線にする（まっすぐな辺と見分けがつき、扇の「丸い先」が読める。辺だけの外枠だと四角形に見えた）
		const float arcInner = 1.0f - smoothstep(1.0f, 2.5f, abs(max(toArc, 0.0f) - 7.0f));
		intensity += inside * arcInner * step(0.0f, param) * lerp(1.0f, 1.8f, saturate(param));
	}
	else if (kind == GLOW_DONUT)
	{
		// 輪。phase が内側の穴の半径（板の半分を 1 としたときの割合）。穴の中は安全。穴のふちから外へ向かって埋まる
		const float inside = step(phase, radius) * step(radius, 1.0f);
		const float edgePixels = min(radius - phase, 1.0f - radius) / radiusPerPixel;
		// 埋まる向きの座標を、穴のふち = 0、外のふち = 1 にそろえる
		const float fillCoord = saturate((radius - phase) / max(1.0f - phase, 0.001f));
		zoneInside = inside;
		// 大きさは、輪と同じ面積の円の半径
		const float donutSize = plateRadius * sqrt(saturate(1.0f - phase * phase));
		ZoneGlow(inside, edgePixels, fillCoord, param, param, time, input.worldPosition.xz, donutSize, 1.0f, 1.0f, intensity, white);
	}
	else if (kind == GLOW_RECT)
	{
		// 直線（長方形）。板そのものが形。板の手前側（uv.y が 1 の側）がボスの位置で、奥へ向かって埋まる
		const float2 toEdge = (0.5f - abs(input.uv - 0.5f)) / max(fwidth(input.uv), 0.00001f);
		zoneInside = 1.0f;
		// 大きさは、長方形と同じ面積の円の半径
		const float rectSize = sqrt(plateSize.x * plateSize.y / PI);
		ZoneGlow(1.0f, min(toEdge.x, toEdge.y), 1.0f - input.uv.y, param, param, time, input.worldPosition.xz, rectSize, 1.0f, 1.0f, intensity, white);
	}

	else if (kind == GLOW_STAR)
	{
		// 命中の瞬間の火花。十字に伸びる細い光と、真ん中の丸い光。param は残りの強さ（1 = 出た瞬間、0 = 消える瞬間）。
		// 「縦と横を、それぞれ 1 より小さい数で累乗して足したもの」が小さい所だけを光らせると、四方へとがった星形になる。
		// 累乗の数が小さいほど、とがった腕が細くなる（0.5 だと細すぎて見えず、0.72 だと太すぎて白い菱形になった）
		// 最後に 2.2 乗して、腕から離れた所を急に暗くする（1.2 乗のときは、腕の間まで白く埋まって、夜の舞台では白い四角に見えた）
		const float star = saturate(1.0f - (pow(abs(centered.x), 0.64f) + pow(abs(centered.y), 0.64f)));
		// 真ん中の丸い光は、0.9 だと倒した瞬間の大きな星（5.6 m）で白い円盤になり、猫や予告を隠した。とがった腕を主役にして、丸は弱くする
		const float core = saturate(1.0f - radius * 2.2f);
		intensity = (pow(star, 2.2f) * 3.0f + core * core * 0.5f) * param;
	}

	else if (kind == GLOW_CIRCLE)
	{
		// 床の魔法陣。p は、板の奥側（+Z）を上にした座標（-1～1）
		const float2 p = float2(centered.x, -centered.y);

		// 外側の二重の輪と、内側の輪
		float lines = 1.0f - smoothstep(0.006f, 0.012f, abs(radius - 0.93f));
		lines += 1.0f - smoothstep(0.003f, 0.007f, abs(radius - 0.86f));
		lines += 1.0f - smoothstep(0.004f, 0.009f, abs(radius - 0.50f));

		// 8方向へ伸びる、細いひし形の光。角度を「いちばん近い 8 方向からのずれ」に直すと、1つの式で 8 本描ける
		const float turn = SafeAtan2(p.y, p.x) / (2.0f * PI) * 8.0f;
		const float offAxis = abs(frac(turn + 0.5f) - 0.5f) / 8.0f * (2.0f * PI) * radius;
		const float along = saturate((radius - 0.52f) / 0.32f);
		const float spikeHalfWidth = 0.040f * (1.0f - along);
		const float spikes = step(0.52f, radius) * step(radius, 0.84f) * (1.0f - smoothstep(spikeHalfWidth * 0.6f, spikeHalfWidth, offAxis));

		// ひし形のあいだに、小さな点
		const float offHalf = abs(frac(turn) - 0.5f) / 8.0f * (2.0f * PI) * radius;
		const float dots = 1.0f - smoothstep(0.010f, 0.020f, length(float2(radius - 0.70f, offHalf)));

		// 真ん中の紋章：三日月（大きい円から、ずらした円をくり抜く）と、その中に座る猫
		const float moon = (1.0f - smoothstep(0.350f, 0.362f, length(p))) * smoothstep(0.300f, 0.312f, length(p - float2(0.120f, 0.060f)));
		const float2 catCenter = float2(0.100f, -0.040f);
		const float2 bodyOffset = (p - (catCenter + float2(0.0f, -0.070f))) / float2(0.085f, 0.105f);
		float cat = 1.0f - smoothstep(0.92f, 1.0f, length(bodyOffset));
		cat = max(cat, 1.0f - smoothstep(0.066f, 0.072f, length(p - (catCenter + float2(0.0f, 0.075f)))));
		// 耳：上へとがった三角を2つ
		const float earHeight = p.y - (catCenter.y + 0.105f);
		const float earDistance = min(abs(p.x - (catCenter.x - 0.040f)), abs(p.x - (catCenter.x + 0.040f)));
		cat = max(cat, step(0.0f, earHeight) * (1.0f - smoothstep(0.050f, 0.056f, earHeight + earDistance * 1.9f)));
		// しっぽ：体の横に、くるりと丸
		cat = max(cat, 1.0f - smoothstep(0.030f, 0.036f, abs(length(p - (catCenter + float2(0.085f, -0.120f))) - 0.045f) + 0.022f));

		const float pulse = 0.88f + 0.12f * sin(time * 1.6f);
		// param が 1 のとき（戦いの舞台）は、猫を描かずに三日月だけにする
		cat *= 1.0f - step(0.5f, param);
		// 三日月（と猫）は面なので、線より弱くする（0.75 だと、床でいちばん目立つ形になっていた）
		intensity = (saturate(lines) + spikes * 0.55f + dots * 0.9f + max(moon, cat) * 0.4f) * pulse;
	}
	else if (kind == GLOW_PAW)
	{
		// 肉球のあと。大きい丸（手のひら）1つと、小さい丸（指）4つ。板の奥側（+Z）が指先
		const float2 p = float2(centered.x, -centered.y);
		float paw = 1.0f - smoothstep(0.85f, 1.0f, length((p - float2(0.0f, -0.28f)) / float2(0.46f, 0.36f)));
		paw = max(paw, 1.0f - smoothstep(0.15f, 0.19f, length(float2(abs(p.x) - 0.44f, p.y - 0.12f))));
		paw = max(paw, 1.0f - smoothstep(0.15f, 0.19f, length(float2(abs(p.x) - 0.16f, p.y - 0.44f))));
		intensity = paw;
	}
	else if (kind == GLOW_PORTAL)
	{
		// ポータルの中のうず。板は縦に立てて使う（板の奥側 = 上）。q は m 単位で、アーチの開口部（幅 2.4・高さ 3.2）に合わせてある
		const float2 q = float2(centered.x * 1.2f, -centered.y * 1.6f);

		// アーチ形に切り抜く：下は四角、上は半円
		const float archTop = 0.4f;
		const float inside = (q.y > archTop) ? step(length(q - float2(0.0f, archTop)), 1.2f) : step(abs(q.x), 1.2f);

		// 中心のまわりを回りながら吸い込まれていく、うずの腕。角度に掛ける数を整数にすると、1周した所に継ぎ目が出ない
		const float2 fromCenter = q - float2(0.0f, 0.1f);
		const float distanceFromCenter = length(fromCenter) / 1.7f;
		const float angle = SafeAtan2(fromCenter.y, fromCenter.x);
		const float arms = 0.5f + 0.5f * sin(angle * 3.0f + distanceFromCenter * 11.0f - time * 2.2f);
		const float clouds = Fbm(fromCenter * 1.8f + float2(time * 0.15f, -time * 0.1f) + 50.0f, 1024.0f, 3);
		const float core = pow(saturate(1.0f - distanceFromCenter), 3.0f) * 1.8f;
		intensity = inside * ((0.25f + 0.75f * arms * arms) * (0.45f + 0.9f * clouds) * (1.0f - distanceFromCenter * 0.45f) + core) * (0.75f + 0.75f * param);
	}

	else if (kind == GLOW_WATERFALL)
	{
		// 滝。板は縦に立てて使う（uv.y が 0 = 落ち始める所、1 = 滝つぼ）。param は滝の高さ（m）。
		// 水のすじ：横には細かく、縦には長くのびた模様を、下へ流す。高さを掛けて、滝が長くても模様が間のびしないようにする
		const float down = input.uv.y * param;
		// 3 層の水のすじ：太くゆっくり（奥の水の厚み）・中くらい・細く速い（手前のしぶき）。層ごとに落ちる速さを変えると、奥行きが出る
		const float broad = Fbm(float2(input.uv.x * 6.0f + phase * 5.0f, down * 0.20f - time * 1.3f) + 30.0f, 1024.0f, 3);
		const float middle = Fbm(float2(input.uv.x * 15.0f + phase * 3.0f, down * 0.55f - time * 2.6f) + 80.0f, 1024.0f, 2);
		const float fine = Fbm(float2(input.uv.x * 38.0f + phase * 7.0f, down * 1.40f - time * 4.8f) + 130.0f, 1024.0f, 2);
		const float streaks = broad * broad * 0.9f + pow(middle, 3.0f) * 1.2f + pow(saturate(fine * 1.5f - 0.35f), 3.0f) * 1.4f;

		// 両わきは、すっと消す。滝つぼに近づくと、すじは水けむりにとけて消える
		const float sides = pow(saturate(1.0f - abs(centered.x)), 0.7f);
		const float fade = 1.0f - smoothstep(0.72f, 0.95f, input.uv.y);

		// 落ち口の泡：はじめの 1.5m ほどを、ちらちら動く白い泡にする
		const float foamNoise = Fbm(float2(input.uv.x * 20.0f + phase, down * 3.0f - time * 2.2f) + 170.0f, 1024.0f, 2);
		const float foam = (1.0f - smoothstep(0.0f, 1.5f, down)) * (0.5f + 1.0f * foamNoise);

		// 滝つぼの水けむり：下の 3 割に、横へ広がりながらゆっくり昇る、もやもやした光
		const float mistNoise = Fbm(float2(input.uv.x * 3.0f + time * 0.15f + phase, down * 0.35f + time * 0.6f) + 210.0f, 1024.0f, 3);
		const float mistZone = smoothstep(0.62f, 0.90f, input.uv.y) * (1.0f - smoothstep(0.93f, 1.0f, input.uv.y));
		const float mistSides = pow(saturate(1.0f - abs(centered.x)), 0.35f);
		const float mist = mistZone * mistSides * mistNoise * mistNoise * 1.3f;

		intensity = sides * ((0.18f + streaks) * fade + foam * 1.3f) + mist;
		white = sides * foam * 0.35f + mist * 0.25f;
	}
	else if (kind == GLOW_MOON)
	{
		// 空の月。くっきりした丸と、うっすらした模様、まわりのにじみ
		const float disc = 1.0f - smoothstep(0.44f, 0.47f, radius);
		const float patches = Fbm(centered * 2.4f + 7.0f, 1024.0f, 3);
		const float halo = pow(saturate(1.0f - radius), 3.0f) * 0.30f;
		intensity = disc * (0.70f + 0.45f * patches) + halo;
	}

	else if (kind == GLOW_VEIL)
	{
		// 門をふさぐ光の幕。板は縦に立てて使う（uv.y が 0 = 上、1 = 下）。
		// 下が濃く、上へ向かって薄れる。細いすじが、ゆっくり昇っていく。両わき（柱の所）は、すっと消す
		const float height = 1.0f - input.uv.y;
		const float streaks = Fbm(float2(input.uv.x * 9.0f + phase, height * 2.2f - time * 0.55f) + 20.0f, 1024.0f, 3);
		const float sides = smoothstep(0.0f, 0.10f, input.uv.x) * smoothstep(1.0f, 0.90f, input.uv.x);
		intensity = pow(saturate(1.0f - height), 1.5f) * (0.30f + 1.3f * streaks * streaks) * sides;
	}

	// 敵の予告（円・扇・輪・直線）は、舞台の円（手すりの内側）の中だけに描く。外枠・塗り・帯・にじみを全部まとめて切る。
	// 前は扇・輪・直線だけを切っていて、敵の小さい円（GLOW_AOE）は手すりの外まで出られた。床を暗くする処理（PSGlowShade）も、ここで 0 になった所は暗くしない
	if (kind == GLOW_AOE || (kind >= GLOW_SECTOR && kind <= GLOW_RECT))
	{
		const float fromCenter = length(input.worldPosition.xz);
		// 切り口は、ふちの手前 STAGE_CLIP_SOFT_M（m）で、なめらかに 0 まで落とす（ぎざぎざにしない）
		const float STAGE_CLIP_SOFT_M = 0.1f;
		const float onStage = 1.0f - smoothstep(ARENA_RADIUS - STAGE_CLIP_SOFT_M, ARENA_RADIUS, fromCenter);
		// 切り口に、円弧に沿った細い線を引く（「舞台の端までが範囲」と読める）。形の中で、攻撃の前（param が 0 以上）だけ。
		// 条件は形の判定（zoneInside）で付ける（前は「光が少しでもある所」で、面の塗りが薄い大きな予告では、縞のすき間で線が途切れるおそれがあった）
		const float metersPerPixel = max(fwidth(fromCenter), 0.00001f);
		const float cutPixels = abs(fromCenter - (ARENA_RADIUS - STAGE_CLIP_SOFT_M * 1.5f)) / metersPerPixel;
		const float cutLine = (1.0f - smoothstep(1.0f, 2.2f, cutPixels)) * zoneInside * step(0.0f, param);
		intensity = intensity * onStage + cutLine * 1.2f;
		white *= onStage;
	}
	return intensity + WhiteHot(white);
}
