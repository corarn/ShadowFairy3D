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
// ふちの線（= 当たり判定のふち）は、いつも細くくっきり描く。形の大きさは変えない
void ZoneGlow(float inside, float edgePixels, float fillCoord, float fillFront, float progress, float time, out float intensity, out float white)
{
	const float urgency = saturate(progress);

	// 脈打ち：攻撃が近づくほど、速く・深くする（6 回/秒 → 24 回/秒、ゆれ幅 10% → 40%）
	const float pulseSpeed = lerp(6.0f, 24.0f, urgency * urgency);
	const float pulseDepth = lerp(0.10f, 0.40f, urgency);
	const float pulse = 1.0f - pulseDepth * (0.5f + 0.5f * sin(time * pulseSpeed));

	// ふちの細い線と、その内側にだけ寄りそう、やわらかい光（ふちから離れるほど弱く）
	const float outline = 1.0f - smoothstep(1.2f, 2.8f, edgePixels);
	const float edgeHalo = exp(-edgePixels * 0.08f) * 0.18f;

	// 1 ピクセルが fillCoord でいくつぶんか。線や目盛りを、形の大きさに関係なく同じ太さで描くのに使う
	const float pixelsPerUnit = 1.0f / max(fwidth(fillCoord), 0.00001f);

	// 埋まった所：先頭へ向かって流れる帯（矢羽のような縞）。「埋まっていく向き」が止まった絵でも分かる
	const float filled = step(fillCoord, fillFront);
	// 縞は 5 本（10 本だと、細い輪が何重にも並んで、中にいるボスや猫の上でうるさかった）。
	// 面の明るさは控えめにする（0.26 + 0.24 → 0.15 + 0.11）。強いと、範囲の中の物が全部同じ色に染まって、形が溶ける
	const float band = frac(fillCoord * 5.0f - time * 0.8f);
	const float stripe = smoothstep(0.0f, 0.12f, band) * (1.0f - smoothstep(0.30f, 0.45f, band));
	const float fillBody = filled * (0.07f + 0.07f * stripe);

	// 埋まっている先頭の線（いちばん明るく、白く光らせる）
	const float frontPixels = abs(fillCoord - fillFront) * pixelsPerUnit;
	const float frontLine = (1.0f - smoothstep(1.0f, 3.0f, frontPixels)) * step(0.001f, fillFront) * step(fillCoord, 0.999f);

	// まだ埋まっていない所：10 等分の目盛り（あとどれだけで埋まるかの物差し）
	const float tickBand = frac(fillCoord * 10.0f);
	const float tickPixels = min(tickBand, 1.0f - tickBand) * 0.1f * pixelsPerUnit;
	// （0.16 だと、細い同心円が 10 本並んで、床の紋章やリングの線とまざり、危ない範囲が「面」に見えなかった。うっすら残すだけにする）
	const float ticks = (1.0f - smoothstep(0.5f, 1.5f, tickPixels)) * (1.0f - filled) * 0.05f;

	// まだ埋まっていない所にも、うすい面を敷く（0.08 → 0.14）。範囲ぜんたいが、ひとかたまりの「危ない面」に見えるように
	intensity = inside * ((outline * 2.2f + edgeHalo + fillBody + ticks + 0.03f) * pulse + frontLine * 1.6f);
	white = inside * (outline * 0.35f * pulse + frontLine * 0.55f);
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

	if (kind == GLOW_SOFT)
	{
		// 真ん中が強く、ふちへ向かってなめらかに消える
		const float falloff = saturate(1.0f - radius);
		intensity = falloff * falloff;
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
		ZoneGlow(inside, (1.0f - radius) / radiusPerPixel, radius, param, param, time, intensity, white);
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
		// 地面の爆発。param は進み具合（0 = 爆発した瞬間、1 = 消える瞬間）。
		// 最初に範囲全体が強く光り、そこから衝撃の輪が外へ広がりながら消えていく
		const float inside = 1.0f - smoothstep(0.94f, 1.0f, radius);
		const float fade = 1.0f - param;

		// 中心からの向き。角度の数字をそのまま使うと 1 周した所に継ぎ目が出るので、向きそのものを模様の座標にする
		const float2 direction = centered / max(radius, 0.001f);

		// 放射状のすじ：細かい模様を強く絞って、細い光の線だけを残す。外へ向かって伸びながら消える
		const float rayNoise = Fbm(direction * 5.0f + 40.0f + phase, 1024.0f, 3);
		const float rays = pow(saturate(rayNoise * 1.8f - 0.45f), 3.0f);
		const float rayReach = lerp(0.35f, 1.0f, sqrt(saturate(param * 1.6f)));
		const float rayLight = rays * (1.0f - smoothstep(rayReach - 0.25f, rayReach, radius)) * fade * fade * 1.4f;

		// 範囲全体の光（最初の一瞬だけ強い）。0.8 だと面が白く塗られて、猫や予告を隠していたので 0.3 にした。
		// 派手さは、外へ広がる輪・光のすじ・火の粉で出す
		// 面の光は、最初の一瞬（寿命の 1 割ほど）だけにする。fade の 3 乗だと、輪が広がりきるまで面が残って、
		// 何体かの演出が重なったときに、画面の真ん中が光の水たまりになる。12 乗なら、パッと光ってすぐ消える
		const float flash = pow(saturate(fade), 12.0f) * (0.40f + 0.25f * rayNoise) * 0.6f;

		// 外へ広がる衝撃の輪を 3 重にする。1 本めがいちばん速く細く明るく、後の輪は遅れて、太く弱く追いかける
		float waves = 0.0f;
		float leadingWave = 0.0f;
		[unroll] for (int ringIndex = 0; ringIndex < 3; ringIndex++)
		{
			const float ringProgress = saturate(param * 1.3f - ringIndex * 0.15f);
			const float front = lerp(0.08f, 0.96f, sqrt(ringProgress));
			const float width = 0.045f + 0.035f * ringIndex;
			const float distanceToFront = (radius - front) / width;
			const float ringWeight = (ringIndex == 0) ? 2.0f : ((ringIndex == 1) ? 1.0f : 0.6f);
			const float wave = exp(-distanceToFront * distanceToFront) * (1.0f - ringProgress) * step(0.001f, ringProgress) * ringWeight;
			waves += wave;
			leadingWave = (ringIndex == 0) ? wave : leadingWave;
		}
		// 先頭の輪は、ちぎれたように明るさをむらにする
		const float tear = 0.45f + 0.9f * Fbm(direction * 4.0f + float2(param * 3.0f, phase) + 90.0f, 1024.0f, 2);
		waves += leadingWave * (tear - 1.0f);

		// ちぎれる火の粉：先頭の輪のすぐ後ろに、小さな点を散らす。点の位置は格子ごとの乱数で決め、外へ流す
		const float2 emberCoord = float2(direction.x * 9.0f + direction.y * 3.0f + phase * 5.0f, radius * 14.0f - param * 9.0f);
		const float2 emberCell = floor(emberCoord);
		const float2 emberLocal = frac(emberCoord) - 0.5f;
		const float2 emberOffset = (Hash22(emberCell) - 0.5f) * 0.6f;
		const float emberDot = 1.0f - smoothstep(0.05f, 0.14f, length(emberLocal - emberOffset));
		const float emberAlive = step(0.55f, Hash21(emberCell + 17.0f));
		const float frontNow = lerp(0.08f, 0.96f, sqrt(saturate(param * 1.3f)));
		const float emberBand = smoothstep(frontNow - 0.35f, frontNow - 0.05f, radius) * (1.0f - smoothstep(frontNow, frontNow + 0.04f, radius));
		const float embers = emberDot * emberAlive * emberBand * fade * 2.4f;

		intensity = (flash + rayLight + waves + embers) * inside;
		// 爆発した直後の真ん中と、先頭の輪の芯は白く熱くする
		const float hotCore = pow(saturate(1.0f - radius * 1.6f), 2.0f) * pow(fade, 4.0f) * 1.6f;
		white = (hotCore + leadingWave * 0.35f + embers * 0.4f) * inside;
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

		// 空の側の端は、すっと消す（板のふちで急に切れて見えないように）
		const float topFade = 1.0f - smoothstep(0.85f, 1.0f, input.uv.x);
		intensity = (core * 2.2f + halo + branches) * param * topFade;
		// 幹の芯は白く熱くする
		white = (core * core * 1.2f + branches * 0.3f) * param * topFade;
	}
	else if (kind == GLOW_SECTOR)
	{
		// 扇形。板の奥側（uv.y が 0 の側）が扇の真ん中の向きで、phase が開きの半分の角度（ラジアン）。
		// 向きは板を回して合わせる。param（0～1）が進むほど、中心から外へ向かって埋まっていく
		const float angle = atan2(abs(centered.x), -centered.y);
		const float inside = step(radius, 1.0f) * step(angle, phase);

		// ふちは、外側の弧と、左右のまっすぐな辺。近いほうまでの距離を、ピクセル数に直す
		const float toArc = (1.0f - radius) / radiusPerPixel;
		const float toSide = (phase - angle) * radius / radiusPerPixel;
		const float edgePixels = (phase >= PI - 0.01f) ? toArc : min(toArc, toSide);
		ZoneGlow(inside, edgePixels, radius, param, param, time, intensity, white);
	}
	else if (kind == GLOW_DONUT)
	{
		// 輪。phase が内側の穴の半径（板の半分を 1 としたときの割合）。穴の中は安全。穴のふちから外へ向かって埋まる
		const float inside = step(phase, radius) * step(radius, 1.0f);
		const float edgePixels = min(radius - phase, 1.0f - radius) / radiusPerPixel;
		// 埋まる向きの座標を、穴のふち = 0、外のふち = 1 にそろえる
		const float fillCoord = saturate((radius - phase) / max(1.0f - phase, 0.001f));
		ZoneGlow(inside, edgePixels, fillCoord, param, param, time, intensity, white);
	}
	else if (kind == GLOW_RECT)
	{
		// 直線（長方形）。板そのものが形。板の手前側（uv.y が 1 の側）がボスの位置で、奥へ向かって埋まる
		const float2 toEdge = (0.5f - abs(input.uv - 0.5f)) / max(fwidth(input.uv), 0.00001f);
		ZoneGlow(1.0f, min(toEdge.x, toEdge.y), 1.0f - input.uv.y, param, param, time, intensity, white);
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
		const float turn = atan2(p.y, p.x) / (2.0f * PI) * 8.0f;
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
		const float angle = atan2(fromCenter.y, fromCenter.x);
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

	// 舞台より大きい予告は、手すりの外を描かない
	if (kind >= GLOW_SECTOR && kind <= GLOW_RECT)
	{
		const float onStage = step(length(input.worldPosition.xz), ARENA_RADIUS);
		intensity *= onStage;
		white *= onStage;
	}
	return intensity + WhiteHot(white);
}
