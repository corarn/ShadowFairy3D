# -*- coding: utf-8 -*-
"""敵のネズミ（ボス「おおネズミ王」の手下）に共通の体の形と色。make_enemies.py から使う。

ネズミの体（毛の体・頭・耳・手足・しっぽ）を、距離の式で作るための「形の設計図」を 1 つのクラスにまとめてある。
大きさ・太り具合・耳の大きさ・立ち方（四つんばいで走る / 後ろ足で立つ）を引数で変えて、4 種類のネズミに使い回す。

座標は Blender のもの（X = 左右、Y = 前、Z = 上）。でき上がりの単位は「足元の半径 1」のまま書いてある
（エンジンが「当たり判定の半径 × 1.18」倍して置く。スライムと同じ決まり）。だから、作った後に大きさを合わせ直さない。

色の考え方（w13_plan.md）：
    体は、ボスと同じ系統の灰茶（中くらいの明るさ。床は冷たい青灰なので、暖かい色味で浮く）。
    耳の内側・しっぽ・手足の先はボスと同じピンク。白・クリーム・真っ黒・赤・橙・紫・水色・金は体に使わない。
    頂点の色の a は「毛の量」（1 = 毛、0 = 肌）。エンジンの毛の描き方（Mesh.hlsl の ShadeBossFur）が、a が 1 の所にだけ毛すじを付ける。
"""
import numpy as np

from make_models import (FLOAT, Noise3D, compute_occlusion, get_positions, get_vertex_normals, length, normalized,
                         sd_ellipsoid, sd_round_cone, sd_sphere, smooth_subtract, smooth_union, smoothstep, vec)


def display_color(red, green, blue):
    """画面で見せたい色（sRGB）を、頂点色に入れる値（リニア）に直す。"""
    color = np.array([red, green, blue], dtype=np.float64)
    linear = np.where(color <= 0.04045, color / 12.92, ((color + 0.055) / 1.055) ** 2.4)
    return linear.astype(FLOAT)


# ピンクの肌は、ボス（make_rat.py の COLOR_SKIN_PINK・COLOR_SKIN_DEEP・COLOR_NOSE）と同じ色にして、同じ一族に見せる
COLOR_SKIN_PINK = display_color(0.95, 0.64, 0.66)
COLOR_SKIN_DEEP = display_color(0.80, 0.44, 0.50)
COLOR_NOSE = display_color(0.97, 0.55, 0.60)
# しっぽは、手足の先より少しくすんだピンク（ボスのしっぽと同じ見え方）
COLOR_TAIL = display_color(0.82, 0.56, 0.58)
COLOR_TOOTH = display_color(0.97, 0.94, 0.82)
COLOR_EYE_BLACK = display_color(0.04, 0.03, 0.04)
COLOR_SHINE = display_color(1.0, 1.0, 1.0)

# 陰（AO）を調べる距離と、いちばん暗い所の明るさ
OCCLUSION_RADII = (0.05, 0.14, 0.30)
OCCLUSION_FLOOR = 0.55

# 毛のでこぼこ（形の上の小さなうねり）の深さと細かさ。毛すじはシェーダーが付けるので、ここでは浅く
FUR_BUMP_DEPTH = 0.014
FUR_BUMP_FREQUENCY = 2.6

# 頭を体より明るくする割合（0 = 体と同じ、1 = おなかの色）
HEAD_LIGHTEN = 0.35


class MouseStyle:
    """1 種類のネズミの、形と色の引数。

    scale       … 全体の大きさ（1 = ちびネズミの大きさ）
    plump       … 太り具合（体・おしりの横幅に掛ける）
    ear_scale   … 耳の大きさ（ちびネズミがいちばん大きい）
    stance      … "run"（四つんばいで走る）か "stand"（後ろ足で立つ）
    fur / back / belly … 体の色・背中の色（暗め）・おなかと口もとの色（明るめ。白・クリームにはしない）
    """

    def __init__(self, fur, back, belly, scale=1.0, plump=1.0, ear_scale=1.0, stance="run", offset=(0.0, 0.0, 0.0)):
        self.fur = np.asarray(fur, dtype=FLOAT)
        self.back = np.asarray(back, dtype=FLOAT)
        self.belly = np.asarray(belly, dtype=FLOAT)
        self.scale = scale
        self.plump = plump
        self.ear_scale = ear_scale
        self.stance = stance
        # 体全体をずらす量（たいほうネズミのように、大砲の横に置くとき。左右の反転は、ずらした後のネズミの中心で行う）
        self.offset = np.asarray(offset, dtype=FLOAT)


# 立ち方ごとの、体の部品の置き場所（大きさ 1・太り具合 1 のとき）。
# torso / rump = 胴とおしり（中心, 半径）、head = 頭（中心, 半径）、snout = 鼻づら（付け根, 先, 太さ 2 つ）、
# ear = 右の耳の中心と、耳の穴が向く向き、arm / leg = 前足・後ろ足（付け根, 先, 太さ 2 つ）、paw / foot = 手先・足先（中心, 半径 3 つ）、
# haunch = 後ろ足のもも（中心, 半径）、tail = しっぽの関節と太さ。右側（X がプラス）だけ書き、左は X の符号を逆にする
STANCES = {
    # 四つんばいで走る姿。頭を前に出し、前足は前へ伸ばし、後ろ足はおしりの下で地面をける
    # （胴を 0.60 の高さに置いたら、ゲームの中で前足が竹馬のように長く見えたので、胴と頭を下げて、手足を太く短くした）
    "run": {
        "torso": ((0.0, -0.22, 0.53), (0.60, 0.78, 0.50)),
        "rump": ((0.0, -0.55, 0.52), 0.50),
        "head": ((0.0, 0.50, 0.92), 0.60),
        "snout": ((0.0, 0.84, 0.82), (0.0, 1.20, 0.72), 0.33, 0.13),
        "cheek": ((0.30, 0.78, 0.70), 0.25),
        "ear": ((0.54, 0.26, 1.46), (0.30, 0.92, 0.20)),
        "ear_radius": 0.42,
        "arm": ((0.28, 0.42, 0.40), (0.30, 0.66, 0.10), 0.16, 0.12),
        "paw": ((0.30, 0.71, 0.07), (0.12, 0.15, 0.07)),
        "haunch": ((0.38, -0.58, 0.38), 0.31),
        "leg": ((0.40, -0.58, 0.28), (0.40, -0.52, 0.08), 0.15, 0.11),
        "foot": ((0.40, -0.44, 0.06), (0.13, 0.22, 0.06)),
        # （しっぽの付け根を、おしりの表面のすぐ内側 (-1.00) にしたら、付け根に平たい出っぱりが出たので、おしりの中から生やす）
        "tail": [((0.0, -0.78, 0.44), 0.075), ((0.0, -1.40, 0.26), 0.065), ((0.10, -1.74, 0.28), 0.055),
                 ((0.28, -1.98, 0.48), 0.045), ((0.36, -2.05, 0.74), 0.035)],
    },
    # 後ろ足で立つ姿（まほうつかい用。ステップ 3 で形を見て直す）
    "stand": {
        "torso": ((0.0, -0.05, 0.80), (0.48, 0.45, 0.66)),
        "rump": ((0.0, -0.08, 0.55), 0.48),
        "head": ((0.0, 0.16, 1.62), 0.54),
        "snout": ((0.0, 0.48, 1.55), (0.0, 0.80, 1.47), 0.30, 0.12),
        "cheek": ((0.27, 0.43, 1.42), 0.23),
        "ear": ((0.50, -0.02, 2.12), (0.30, 0.92, 0.20)),
        "ear_radius": 0.38,
        "arm": ((0.38, 0.14, 1.06), (0.32, 0.46, 0.96), 0.11, 0.09),
        "paw": ((0.30, 0.52, 0.96), (0.09, 0.11, 0.08)),
        "haunch": ((0.32, -0.05, 0.36), 0.28),
        "leg": ((0.32, 0.00, 0.24), (0.31, 0.08, 0.08), 0.13, 0.10),
        "foot": ((0.31, 0.18, 0.06), (0.12, 0.22, 0.06)),
        "tail": [((0.0, -0.45, 0.36), 0.075), ((0.0, -0.85, 0.16), 0.065), ((0.10, -1.20, 0.13), 0.055),
                 ((0.25, -1.45, 0.30), 0.045), ((0.30, -1.50, 0.52), 0.035)],
    },
}
# 後ろ足で立ち、両手で頭の前上に爆弾を持ち上げる姿（ばくだんネズミ用）。立つ姿と同じ体で、腕だけ変える。
# 腕は、肩 → ひじ（耳より下で外へ張る）→ 手首の 2 本。頭と耳に腕がめり込まないよう、ひじを外へ出す
STANCES["lift"] = dict(STANCES["stand"])
STANCES["lift"].update({
    "arm": ((0.40, 0.12, 1.12), (0.66, 0.24, 1.70), 0.11, 0.10),
    "forearm": ((0.66, 0.24, 1.70), (0.44, 0.40, 2.42), 0.10, 0.09),
    "paw": ((0.40, 0.42, 2.50), (0.09, 0.10, 0.11)),
})


def mirrored(point, side):
    return vec(side * point[0], point[1], point[2])


class MouseShape:
    """ネズミ 1 匹の体（毛の体・頭・耳・手足・しっぽ）の距離の式と、頂点の色。

    目・鼻・前歯は別の部品（顔）にするので、ここでは場所だけ教える（eye_origin・nose_center・tooth_centers）。
    """

    def __init__(self, seed, style):
        self.style = style
        self.noise = Noise3D(seed)
        stance = STANCES[style.stance]
        s = style.scale
        p = style.plump

        def point(xyz, widen=1.0):
            return vec(xyz[0] * s * widen, xyz[1] * s, xyz[2] * s) + style.offset

        center, radii = stance["torso"]
        self.torso_center = point(center)
        self.torso_radii = np.asarray((radii[0] * s * p, radii[1] * s, radii[2] * s), dtype=FLOAT)
        center, radius = stance["rump"]
        self.rump_center = point(center)
        self.rump_radius = radius * s * p
        center, radius = stance["head"]
        self.head_center = point(center)
        self.head_radius = radius * s
        start, end, radius_start, radius_end = stance["snout"]
        self.snout = (point(start), point(end), radius_start * s, radius_end * s)
        center, radius = stance["cheek"]
        self.cheek = (point(center), radius * s)
        center, facing = stance["ear"]
        self.ear_center = point(center)
        self.ear_facing = np.asarray(facing, dtype=FLOAT)
        self.ear_radius = stance["ear_radius"] * s * style.ear_scale
        self.ear_half_thickness = 0.06 * s
        start, end, radius_start, radius_end = stance["arm"]
        self.arm = (point(start, p), point(end, p), radius_start * s, radius_end * s)
        # 前腕（ひじから先）。腕を曲げる姿だけにある
        self.forearm = None
        if "forearm" in stance:
            start, end, radius_start, radius_end = stance["forearm"]
            self.forearm = (point(start, p), point(end, p), radius_start * s, radius_end * s)
        center, radii = stance["paw"]
        self.paw = (point(center, p), np.asarray(radii, dtype=FLOAT) * s)
        center, radius = stance["haunch"]
        self.haunch = (point(center, p), radius * s * p)
        start, end, radius_start, radius_end = stance["leg"]
        self.leg = (point(start, p), point(end, p), radius_start * s, radius_end * s)
        center, radii = stance["foot"]
        self.foot = (point(center, p), np.asarray(radii, dtype=FLOAT) * s)
        self.tail = [(point(joint), radius * s) for joint, radius in stance["tail"]]

        # 顔の部品の置き場所
        snout_start, snout_end, _, snout_tip_radius = self.snout
        self.nose_center = snout_end + normalized(snout_end - snout_start) * snout_tip_radius * 0.55
        self.nose_radius = 0.105 * s
        self.tooth_centers = [snout_end + vec(side * 0.034 * s, -0.03 * s, -snout_tip_radius - 0.035 * s) for side in (1.0, -1.0)]

    # ---------- 部品ごとの距離 ----------

    def mirror(self, point, side):
        """右側（ネズミの中心から X がプラス）の点を、side が -1 なら左側へ映す。ネズミの中心（offset の X）を軸にする。"""
        center_x = self.style.offset[0]
        return vec(center_x + side * (point[0] - center_x), point[1], point[2])

    def ear_fields(self, points, side):
        """耳の距離。disc = 丸い円盤、dish = 皿のくぼみを作る球、radial = 耳の中心からの横の距離、depth = 穴の向きへの距離。
        （ボスの耳 make_rat.py の RatHeadShape.ear_fields と同じ作り）"""
        facing = normalized((side * self.ear_facing[0], self.ear_facing[1], self.ear_facing[2]))
        offset = points - self.mirror(self.ear_center, side)
        depth = offset @ facing
        radial = np.sqrt(np.maximum(np.einsum("ij,ij->i", offset, offset) - depth * depth, 0.0))
        corner = 0.05 * self.style.scale
        q_radial = radial - (self.ear_radius - corner)
        q_depth = np.abs(depth) - (self.ear_half_thickness - corner)
        disc = (np.sqrt(np.maximum(q_radial, 0.0) ** 2 + np.maximum(q_depth, 0.0) ** 2)
                + np.minimum(np.maximum(q_radial, q_depth), 0.0) - corner)
        # 皿のくぼみ：耳の前に大きな球を置いて、円盤の前の面を浅くけずる
        dish_radius = self.ear_radius * 2.4
        dish = length(offset - facing * (dish_radius + self.ear_half_thickness * 0.2)) - dish_radius
        return disc, dish, radial, depth

    def ears_distance(self, points):
        d = np.full(len(points), 10.0, dtype=FLOAT)
        for side in (1.0, -1.0):
            disc, dish, _, _ = self.ear_fields(points, side)
            d = np.minimum(d, smooth_subtract(disc, dish, 0.02 * self.style.scale))
        return d

    def tail_distance(self, points):
        d = None
        for (start, radius_start), (end, radius_end) in zip(self.tail[:-1], self.tail[1:]):
            segment = sd_round_cone(points, start, end, radius_start, radius_end)
            d = segment if d is None else smooth_union(d, segment, 0.03 * self.style.scale)
        return d

    def paws_distance(self, points):
        """手先・足先（ピンクの肌）。"""
        d = np.full(len(points), 10.0, dtype=FLOAT)
        for side in (1.0, -1.0):
            for center, radii in (self.paw, self.foot):
                d = np.minimum(d, sd_ellipsoid(points - self.mirror(center, side), radii))
        return d

    def limbs_distance(self, points):
        """前足・後ろ足（毛のある所）と、もも。"""
        d = np.full(len(points), 10.0, dtype=FLOAT)
        for side in (1.0, -1.0):
            start, end, radius_start, radius_end = self.arm
            d = np.minimum(d, sd_round_cone(points, self.mirror(start, side), self.mirror(end, side), radius_start, radius_end))
            if self.forearm is not None:
                start, end, radius_start, radius_end = self.forearm
                d = smooth_union(d, sd_round_cone(points, self.mirror(start, side), self.mirror(end, side), radius_start, radius_end),
                                 0.04 * self.style.scale)
            start, end, radius_start, radius_end = self.leg
            d = np.minimum(d, sd_round_cone(points, self.mirror(start, side), self.mirror(end, side), radius_start, radius_end))
            center, radius = self.haunch
            d = smooth_union(d, sd_sphere(points, self.mirror(center, side), radius), 0.06 * self.style.scale)
        return d

    def smooth_distance(self, points):
        """毛のうねりを入れる前の、なめらかな体。"""
        s = self.style.scale
        d = sd_ellipsoid(points - self.torso_center, self.torso_radii)
        d = smooth_union(d, sd_sphere(points, self.rump_center, self.rump_radius), 0.25 * s)
        d = smooth_union(d, sd_sphere(points, self.head_center, self.head_radius), 0.20 * s)
        snout_start, snout_end, radius_start, radius_end = self.snout
        d = smooth_union(d, sd_round_cone(points, snout_start, snout_end, radius_start, radius_end), 0.14 * s)
        cheek_center, cheek_radius = self.cheek
        for side in (1.0, -1.0):
            d = smooth_union(d, sd_sphere(points, self.mirror(cheek_center, side), cheek_radius), 0.12 * s)
        d = smooth_union(d, self.limbs_distance(points), 0.10 * s)
        d = smooth_union(d, self.paws_distance(points), 0.05 * s)
        d = smooth_union(d, self.tail_distance(points), 0.06 * s)
        d = smooth_union(d, self.ears_distance(points), 0.06 * s)
        # 足の裏を地面で平らにする
        return np.maximum(d, -points[:, 2])

    def bare_amount(self, points):
        """肌の量（1 = 毛のない肌。耳・手足の先・しっぽ）。"""
        s = self.style.scale
        bare = smoothstep(0.03 * s, 0.0, self.paws_distance(points) + 0.01 * s)
        bare = np.maximum(bare, smoothstep(0.03 * s, 0.0, self.tail_distance(points)))
        bare = np.maximum(bare, smoothstep(0.03 * s, 0.0, self.ears_distance(points)) * 0.8)
        return bare

    def distance(self, points):
        bump = FUR_BUMP_DEPTH * self.style.scale * (1.0 - self.bare_amount(points))
        return self.smooth_distance(points) - bump * self.noise.fbm(points, FUR_BUMP_FREQUENCY, 2)

    # ---------- 色 ----------

    def colors(self, mesh):
        """頂点の色（N×3）と毛の量（N 個）を返す。"""
        style = self.style
        s = style.scale
        positions = get_positions(mesh)
        normals = get_vertex_normals(mesh)
        patch = self.noise.fbm(positions + 7.0, 2.2, 3)

        rgb = np.tile(style.fur, (len(positions), 1))
        # 背中（上・後ろを向いた面）は一段暗く、おなか・あごの下・口もとは明るく（3 段に見せる。ボスと同じ考え方）
        back = smoothstep(0.30, 0.90, normals[:, 2] * 0.8 - normals[:, 1] * 0.35 + (patch - 0.5) * 0.25)
        back *= smoothstep(0.05 * s, -0.25 * s, positions[:, 1] - self.head_center[1])
        rgb = rgb * (1.0 - back[:, None] * 0.75) + style.back * (back[:, None] * 0.75)
        belly = smoothstep(-0.15, -0.65, normals[:, 2] + (patch - 0.5) * 0.2)
        snout_start, snout_end, _, _ = self.snout
        muzzle = smoothstep(0.34 * s, 0.10 * s, length(positions - (snout_start * 0.4 + snout_end * 0.6)))
        cheek_center, cheek_radius = self.cheek
        for side in (1.0, -1.0):
            muzzle = np.maximum(muzzle, smoothstep(cheek_radius * 1.15, cheek_radius * 0.5,
                                                   length(positions - self.mirror(cheek_center, side))) * 0.8)
        # 頭は、ボスと同じように体より少しだけ明るく（おなかの色へ HEAD_LIGHTEN の割合だけ寄せる。やりすぎると白っぽくなる）
        head = smoothstep(self.head_radius * 1.05, self.head_radius * 0.55, length(positions - self.head_center)) * HEAD_LIGHTEN
        light = np.maximum(np.maximum(belly, muzzle), head)
        rgb = rgb * (1.0 - light[:, None]) + style.belly * light[:, None]
        rgb = rgb * (1.0 + 0.06 * self.noise.fbm(positions + 3.0, 4.2, 2))[:, None]

        # 耳の内側はピンク（奥ほど濃い）。外側とふちは毛の色のまま
        for side in (1.0, -1.0):
            disc, dish, radial, depth = self.ear_fields(positions, side)
            inner = (smoothstep(0.03 * s, 0.0, dish) * smoothstep(self.ear_radius * 0.92, self.ear_radius * 0.80, radial)
                     * smoothstep(-0.01 * s, 0.02 * s, depth) * smoothstep(0.05 * s, 0.02 * s, disc))
            pink = (np.tile(COLOR_SKIN_PINK, (len(positions), 1)) * (1.0 - smoothstep(self.ear_radius * 0.75, 0.0, radial)[:, None])
                    + COLOR_SKIN_DEEP * smoothstep(self.ear_radius * 0.75, 0.0, radial)[:, None])
            rgb = rgb * (1.0 - inner[:, None]) + pink * inner[:, None]
        # 手足の先・しっぽはピンク
        paws = smoothstep(0.03 * s, 0.0, self.paws_distance(positions) + 0.01 * s)
        rgb = rgb * (1.0 - paws[:, None]) + COLOR_SKIN_PINK * paws[:, None]
        tail = smoothstep(0.03 * s, 0.0, self.tail_distance(positions))
        rgb = rgb * (1.0 - tail[:, None]) + COLOR_TAIL * tail[:, None]

        occlusion = compute_occlusion(self.smooth_distance, positions, normals, tuple(r * s for r in OCCLUSION_RADII))
        shade = OCCLUSION_FLOOR + (1.0 - OCCLUSION_FLOOR) * occlusion
        return rgb * shade[:, None], 1.0 - self.bare_amount(positions)
