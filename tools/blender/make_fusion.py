# -*- coding: utf-8 -*-
"""合体した猫（2体の妖精猫が1つになった姿）と、ドロップアイテム「合体のかけら」を作って、独自形式 .sfm に書き出す。

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/make_fusion.py
    blender -b -P tools/blender/make_fusion.py -- --only fusion_body,shard   … 一部だけ作り直す

合体した猫は、ふだんの猫（make_models.py の CatShape）を土台にして、次の所を変えてある。
    ・尻尾が2本（左右に開く）
    ・厚い胸と、首のまわりに広がる二重のたてがみ、少し大きな耳
    ・額の冠に、上へ伸びる3本の金の飾りと宝石
    ・色を頂点の色に入れてある：体の左半分（X がマイナス）が黒猫、右半分（X がプラス）が白猫。
      境目はまっすぐではなく、ゆらぐ線。目・宝石・胸の飾りは、左が紫、右が水色
原点と座標の決まりは、ふだんの猫と同じ（エンジンは、ふだんの猫と同じ行列の組み立て方で置ける）。
羽は作らない。エンジンが、ふだんの猫の羽を大きさを変えて4枚付ける。

座標は Blender のもの（X = 左右、Y = 前、Z = 上）で書く。エンジン（Y が上、+Z が前）への変換は export_sfm がやる。
"""
import math
import os
import sys
import time
from functools import lru_cache

import bpy
import numpy as np

# make_models.py を道具として読み込む。読み込みの控え（__pycache__ フォルダ）は作らせない
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_models as mm
from make_models import (FLOAT, build_object, compute_occlusion, export_sfm, frame_coordinates, get_positions,
                         get_vertex_normals, leaf_shade, normalized, sd_bar, sd_chain, sd_rhombus, set_colors,
                         smooth_union, smoothstep, vec)

# ---------- 設定 ----------

# 乱数の種。ここを変えると、毛のかたまりの並び方が変わる
FUSION_SEED = 20261115

# 色（頂点の色に入れる値。エンジンは光の計算をこの値のまま使うので、暗い色はかなり小さい数になる）
COLOR_BLACK_FUR = (0.050, 0.040, 0.075)     # 黒猫の側。真っ黒ではなく、紫がかった濃い灰色
COLOR_WHITE_FUR = (0.800, 0.760, 0.700)     # 白猫の側。クリームがかった白
COLOR_PURPLE = (0.38, 0.11, 0.84)           # 黒猫の色（目・宝石・胸の飾りの左側）
COLOR_BLUE = (0.09, 0.46, 0.80)             # 白猫の色（目・宝石・胸の飾りの右側）
COLOR_CENTER_GEM = (1.00, 0.85, 0.45)       # 真ん中の宝石（額と、のど元）。白っぽい金色

# 顔の中心の位置（前後と高さ。Blender の座標）。色の境目を、ここで体の真ん中に通す
FACE_Y = 0.44
FACE_Z = 0.14


def mix(rgb, color, weight):
    """rgb（N×3）を、weight（N 個。0～1）の割合で color に近づける。"""
    return rgb + (np.asarray(color, dtype=FLOAT) - rgb) * weight[:, None]


def side_weight(positions, noise, softness):
    """体の右側（白猫の側）なら 1、左側（黒猫の側）なら 0。境目は、背骨に沿ってゆらぐ線にする。

    まっすぐ半分に割ると「2色に塗っただけ」に見える。境目を波打たせて、2体が溶け合ったように見せる。
    """
    # 波の位置は、顔のあたり（前後の位置が FACE_Y の所）でちょうど 0 になるように合わせてある。
    # 顔は真ん中で半分ずつに分かれ、背中から尻尾へ向かうにつれて左右にゆらぐ
    rear = smoothstep(FACE_Y - 0.16, FACE_Y - 0.34, positions[:, 1])
    wave = (0.030 + 0.052 * rear) * np.sin((positions[:, 1] - FACE_Y) * 16.0)
    wave += (0.012 + 0.010 * rear) * np.sin((positions[:, 2] - FACE_Z) * 22.0)
    ragged = (noise.fbm(positions + 11.0, 9.0, 2) - 0.5) * 0.035
    return smoothstep(-softness, softness, positions[:, 0] - wave - ragged)


class FusionShape(mm.CatShape):
    """合体した猫の形。顔の位置を保ちながら、胸・耳・尻尾・たてがみ・冠を大きくする。"""

    # 2本の尻尾を、先へ行くほど左右へ開く幅（片側ぶん）
    TAIL_SPLAY = 0.240
    TAIL_THICKNESS = 1.18
    EAR_SCALE = 1.13

    # 冠を、ふだんの猫の何倍の大きさにするか
    CROWN_SCALE = 1.4

    def __init__(self, seed):
        super().__init__(seed)
        rng = np.random.default_rng([FUSION_SEED, 7])

        # 親の尻尾の毛を取り除き、太く開いた2本の芯と、それに沿う毛束で置き換える
        tail_puff_count = (len(self.tail_joints) - 1) * self.TAIL_PUFFS_PER_RING + 1
        self.body_puffs = self.body_puffs[:-tail_puff_count]
        # 根元から二股に開き、最後は外へ巻く。高さは元の範囲に収め、横から見ても先の向きが分かるようにする
        right_joints = mm.spline_points([
            (0.018, -0.225, 0.030), (0.110, -0.365, 0.065), (0.185, -0.505, 0.155),
            (self.TAIL_SPLAY, -0.585, 0.280), (0.275, -0.615, 0.390), (0.335, -0.585, 0.420)], 16)
        left_joints = right_joints * vec(-1.0, 1.0, 1.0)
        self.tails = [right_joints, left_joints]
        along = np.linspace(0.0, 1.0, len(right_joints))
        self.tail_radii = self.TAIL_THICKNESS * (0.050 + 0.046 * np.sin(along ** 0.75 * math.pi) ** 0.8 + 0.004 * along)
        for joints in self.tails:
            for index in range(1, len(joints)):
                tangent = normalized(joints[min(index + 1, len(joints) - 1)] - joints[index - 1])
                across = normalized(np.cross(tangent, (1.0, 0.0, 0.0)))
                other = np.cross(tangent, across)
                radius = float(self.tail_radii[index])
                for step in range(self.TAIL_PUFFS_PER_RING):
                    angle = 2.0 * math.pi * (step + 0.5 * (index % 2)) / self.TAIL_PUFFS_PER_RING
                    radial = across * math.cos(angle) + other * math.sin(angle)
                    start = joints[index] + radial * radius * 0.78
                    self.body_puffs.append(self._make_puff(start, radial * 0.35 + tangent, radius * 0.58,
                                                           radius * 0.52, radius * 0.32))
            self.body_puffs.append(self._make_puff(joints[-1], tangent, 0.058, radius * 0.85, 0.020))

        # たてがみ。大きな房を二重に重ね、先を細くして輪郭にふさふさの切れ込みを残す
        # うなじは前寄りに置き、後ろの列は上を空ける。羽の付け根の上に毛をかぶせない
        backward = vec(0.0, -1.0, 0.0)
        for ring_y, puff_length, angles in (
                (0.180, 0.105, range(-35, 216, 25)),
                (0.125, 0.115, (-40, -15, 10, 35, 145, 170, 195, 220))):
            for angle_deg in angles:
                angle = math.radians(angle_deg + rng.uniform(-3.0, 3.0))
                radial = vec(math.cos(angle), 0.0, math.sin(angle))
                origin = vec(0.0, ring_y, 0.025)
                radius = rng.uniform(0.062, 0.076)
                start = origin + radial * (self._trace_surface(origin, radial) - radius * 0.40)
                self.body_puffs.append(self._make_puff(start, radial * 0.90 + backward * 0.32,
                                                       puff_length, radius, radius * 0.32))

        # 親の準備時点では、まだ合体用の毛がない。飾りの根元を完成後の体表でもう一度合わせる
        self._make_ornaments()

    def core_distance(self, points):
        """胸を横に厚く、前へ張らせる。背中の羽の根元と顔の位置は動かさない。"""
        chest = mm.sd_ellipsoid(points - vec(0.0, 0.145, -0.025), (0.147, 0.123, 0.132))
        return smooth_union(super().core_distance(points), chest, 0.035)

    def _make_ornaments(self):
        # 親の初期化中はまだ毛がそろっていない。完成後に一度だけ体表へ合わせる
        if hasattr(self, "tails"):
            super()._make_ornaments()
            # 胸が厚くなったぶん、下向きの葉を短くする。足先まで長い裾で覆わないようにする
            for index, leaf in enumerate(self.ruff_leaves):
                scale = 0.95 - 0.30 * max(0.0, -float(leaf["u"][2]))
                self.ruff_leaves[index] = mm.make_leaf(leaf["root"], leaf["u"], leaf["w"],
                    leaf["length"] * scale, leaf["width"] * 0.90, leaf["half_thickness"], leaf["curl"], leaf["vein_count"])

    def _trace_surface(self, origin, direction):
        """毛の根元を探す。格子より十分細かく収束したら、同じ場所での計算を打ち切る。"""
        origin = np.asarray(origin, dtype=FLOAT)
        reach = 0.02
        for _ in range(40):
            distance = float(self.core_distance((origin + direction * reach)[None, :])[0])
            reach -= distance
            if abs(distance) < 0.00001:
                break
        return reach

    def collar_point(self, angle_deg):
        """完成後の毛に首飾りを沿わせる。位置が収束したら次の飾りへ進む。"""
        angle = math.radians(angle_deg)
        radial = vec(math.cos(angle), 0.0, 0.0) + self.collar_up * math.sin(angle)
        center = vec(*self.COLLAR_CENTER)
        reach = 0.02
        for _ in range(40):
            distance = float(self.body_distance((center + radial * reach)[None, :])[0])
            reach -= distance
            if abs(distance) < 0.00001:
                break
        return center + radial * reach, radial

    def ear_coordinates(self, head_points, ear):
        """耳だけを付け根中心に拡大する。肌も同じ座標を通るので、内側の色がずれない。"""
        local = ear["base"] + (head_points - ear["base"]) / self.EAR_SCALE
        return tuple(value * self.EAR_SCALE for value in super().ear_coordinates(local, ear))

    def tail_distance(self, points):
        # 親クラスの準備の途中（まだ2本の尻尾を作る前）に呼ばれたときは、ふだんの猫の尻尾のまま返す
        if not hasattr(self, "tails"):
            return super().tail_distance(points)
        right = sd_chain(points, self.tails[0], self.tail_radii, 0.02)
        left = sd_chain(points, self.tails[1], self.tail_radii, 0.02)
        return smooth_union(right, left, 0.02)

    def crown_shapes(self, points):
        """冠の形。ふだんの猫と同じ形を、CROWN_SCALE 倍に大きくする（座標を縮めてから同じ式に入れ、出てきた距離を元の倍率に戻す）。"""
        a, b, c = frame_coordinates(points, self.crown_frame)
        a = a / self.CROWN_SCALE
        b = b / self.CROWN_SCALE
        frame = np.maximum(sd_rhombus(a, b, 0.044, 0.062), -sd_rhombus(a, b, 0.028, 0.042))
        arms = np.minimum(sd_bar(np.abs(a), b, (0.034, -0.004), (0.104, 0.026), 0.0085, 0.0045),
                          sd_rhombus(np.abs(a) - 0.110, b - 0.030, 0.012, 0.017))
        gem = sd_rhombus(a, b, 0.029, 0.043)
        return np.minimum(frame, arms) * self.CROWN_SCALE, gem * self.CROWN_SCALE, a, b, c

    def royal_crown_fields(self, points):
        """額の枠から立ち上がる3本の飾り。体表に貼らず、厚みのある金の板として作る。"""
        a, b, c = frame_coordinates(points, self.crown_frame)
        middle = mm.sd_polygon(np.stack([a, b], axis=1),
                               [(-0.025, 0.040), (0.025, 0.040), (0.024, 0.105), (0.0, 0.177), (-0.024, 0.105)])
        side = mm.sd_polygon(np.stack([np.abs(a), b], axis=1),
                             [(0.056, 0.012), (0.080, 0.016), (0.119, 0.080), (0.113, 0.142), (0.084, 0.090)])
        # 根元は額の枠に埋め、上へ行くほど前へ起こす。大きなたてがみや耳の陰に飾りが沈まないようにする
        depth = c - (-0.006 + np.maximum(b - 0.040, 0.0) * 0.90)
        gold = np.maximum(np.minimum(middle, side), np.abs(depth) - 0.009)
        gem = np.minimum(sd_rhombus(a, b - 0.105, 0.012, 0.030),
                         sd_rhombus(np.abs(a) - 0.100, b - 0.087, 0.010, 0.023))
        # 宝石の中央を高くし、金の板に少し埋めて浮かないようにする
        height = 0.012 + 0.008 * np.clip(-gem / 0.010, 0.0, 1.0)
        stone = np.maximum(gem, np.maximum(depth - height, 0.006 - depth))
        return gold, stone

    def gold_distance(self, points):
        return np.minimum(super().gold_distance(points), self.royal_crown_fields(points)[0])

    def collar_band(self, points):
        # 広がった胸と毛束の表面まで帯を届かせる。細い首用の範囲で輪が途中で切れないようにする
        offset = points - vec(*self.COLLAR_CENTER)
        return np.maximum(np.abs(offset @ self.collar_axis) - self.COLLAR_HALF_WIDTH, mm.length(offset) - 0.30)

    def gems_distance(self, points):
        return np.minimum(super().gems_distance(points), self.royal_crown_fields(points)[1])

    # ----- 色 -----

    def colors(self, positions, normals):
        """体の頂点色。左半分が黒猫、右半分が白猫。くぼみは少し暗くする。"""
        occlusion = compute_occlusion(self.body_distance, positions, normals, (0.012, 0.03, 0.06))
        shade = 0.74 + 0.26 * occlusion
        rgb = np.tile(np.asarray(COLOR_BLACK_FUR, dtype=FLOAT), (len(positions), 1))
        weight = side_weight(positions, self.noise, 0.010)
        # 尻尾は遠目にも左右を区別できる単色を保つ。相手の色を入れる場所は前足の先に絞る
        tail = smoothstep(-0.25, -0.38, positions[:, 1])
        side = (positions[:, 0] > 0.0).astype(FLOAT)
        weight = weight * (1.0 - tail) + side * tail
        # 前足の先に小さな差し色。肉球は別の部品のまま残す
        toes = smoothstep(-0.172, -0.205, positions[:, 2]) * smoothstep(0.07, 0.12, positions[:, 1])
        weight = weight * (1.0 - toes) + (1.0 - side) * toes
        rgb = mix(rgb, COLOR_WHITE_FUR, weight)
        return rgb * shade[:, None]

    def eye_colors(self, positions):
        """目の頂点色。左目は紫、右目は水色。白い照り返しは白のまま残す。"""
        shade = super().eye_colors(positions)[:, 0]
        rgb = np.tile(np.asarray(COLOR_PURPLE, dtype=FLOAT), (len(positions), 1))
        rgb = mix(rgb, COLOR_BLUE, (positions[:, 0] > 0.0).astype(FLOAT))
        rgb = rgb * shade[:, None]
        return mix(rgb, (1.0, 1.0, 1.0), smoothstep(0.80, 0.96, shade))

    def gem_colors(self, positions):
        """宝石の頂点色。左は紫、右は水色、真ん中（額と、のど元）は白っぽい金色。"""
        rgb = np.tile(np.asarray(COLOR_PURPLE, dtype=FLOAT), (len(positions), 1))
        rgb = mix(rgb, COLOR_BLUE, (positions[:, 0] > 0.0).astype(FLOAT))
        return mix(rgb, COLOR_CENTER_GEM, smoothstep(0.040, 0.026, np.abs(positions[:, 0])))

    def ruff_colors(self, positions):
        """胸の飾りの頂点色。左は紫、右は水色。葉1枚ごとの明暗は、ふだんの猫と同じ付け方。"""
        shade = leaf_shade(positions, self.ruff_leaves, self.ruff_shades)
        rgb = np.tile(np.asarray(COLOR_PURPLE, dtype=FLOAT), (len(positions), 1))
        rgb = mix(rgb, COLOR_BLUE, smoothstep(-0.015, 0.015, positions[:, 0]))
        return rgb * shade[:, None]


# ---------- 部品ごとの組み立て ----------
# 格子の細かさと三角形の数は元の予算を保つ。横へ開く尻尾と、広がる首飾りが切れない範囲で作る

@lru_cache(maxsize=1)
def fusion_shape(seed):
    """完成した体と飾りの位置を全部品で共有し、重い毛束の計算を一度にまとめる。"""
    return FusionShape(seed)


def build_fusion_body(seed):
    cat = fusion_shape(tuple(seed))
    obj = build_object("fusion_body", cat.distance, (-0.46, -0.84, -0.31), (0.46, 0.54, 0.62), 0.0035, 27000, smooth_iterations=1)
    mesh = obj.data
    set_colors(mesh, cat.colors(get_positions(mesh), get_vertex_normals(mesh)))
    return obj


def build_fusion_eyes(seed):
    cat = fusion_shape(tuple(seed))
    obj = build_object("fusion_eyes", cat.eyes_distance, (-0.16, 0.35, 0.06), (0.16, 0.52, 0.25), 0.0022, 12000, smooth_iterations=2)
    frames = cat.eye_frames()
    forward_plus = cat.head_direction(frames[0]["forward"])
    forward_minus = cat.head_direction(frames[1]["forward"])
    mm.delete_back_faces(obj.data, lambda centers: np.where(centers[:, 0:1] >= 0.0, forward_plus, forward_minus))
    set_colors(obj.data, cat.eye_colors(get_positions(obj.data)))
    return obj


def build_fusion_skin(seed):
    cat = fusion_shape(tuple(seed))
    obj = build_object("fusion_skin", cat.skin_distance, (-0.28, -0.20, -0.27), (0.28, 0.52, 0.48), 0.0018, 3200)
    set_colors(obj.data, cat.skin_colors(get_positions(obj.data)))
    return obj


def build_fusion_gold(seed):
    cat = fusion_shape(tuple(seed))
    obj = build_object("fusion_gold", cat.gold_distance, (-0.32, -0.04, -0.24), (0.32, 0.56, 0.52), 0.0020, 6000, sharp_angle_deg=40.0)
    mesh = obj.data
    occlusion = compute_occlusion(cat.gold_distance, get_positions(mesh), get_vertex_normals(mesh), (0.004, 0.010))
    set_colors(mesh, np.repeat((0.70 + 0.30 * occlusion)[:, None], 3, axis=1))
    return obj


def build_fusion_gems(seed):
    cat = fusion_shape(tuple(seed))
    obj = build_object("fusion_gems", cat.gems_distance, (-0.32, -0.04, -0.24), (0.32, 0.56, 0.52), 0.0016, 2400, sharp_angle_deg=25.0)
    set_colors(obj.data, cat.gem_colors(get_positions(obj.data)))
    return obj


def build_fusion_ruff(seed):
    cat = fusion_shape(tuple(seed))
    obj = build_object("fusion_ruff", cat.ruff_distance, (-0.38, -0.20, -0.38), (0.38, 0.36, 0.36), 0.0024, 5000, sharp_angle_deg=50.0)
    set_colors(obj.data, cat.ruff_colors(get_positions(obj.data)))
    root = cat.wing_root(1.0)
    print(f"[fusion] wing root (engine x,y,z) = (+-{root[0]:.3f}, {root[2]:+.3f}, {root[1]:+.3f})")
    return obj


# ---------- 合体のかけら ----------

# 結晶の大きさ（m）。上下にとがった、6角の結晶。上の輪と下の輪を 30 度ずらして、カットした面が互い違いになるようにする
SHARD_TOP = 0.30
SHARD_BOTTOM = -0.30
SHARD_UPPER_RING = (0.17, 0.07)     # 半径, 高さ
SHARD_LOWER_RING = (0.12, -0.10)
SHARD_SIDE_COUNT = 6


def build_shard(seed):
    """面がはっきり見える結晶。面ごとに頂点を分けてあるので、面の向きがそのまま法線になる（角の立った形になる）。"""
    top = vec(0.0, 0.0, SHARD_TOP)
    bottom = vec(0.0, 0.0, SHARD_BOTTOM)
    upper = []
    lower = []
    for index in range(SHARD_SIDE_COUNT):
        angle = 2.0 * math.pi * index / SHARD_SIDE_COUNT
        half_step = math.pi / SHARD_SIDE_COUNT
        upper.append(vec(math.cos(angle) * SHARD_UPPER_RING[0], math.sin(angle) * SHARD_UPPER_RING[0], SHARD_UPPER_RING[1]))
        lower.append(vec(math.cos(angle + half_step) * SHARD_LOWER_RING[0], math.sin(angle + half_step) * SHARD_LOWER_RING[0], SHARD_LOWER_RING[1]))

    triangles = []
    for index in range(SHARD_SIDE_COUNT):
        following = (index + 1) % SHARD_SIDE_COUNT
        triangles.append((top, upper[index], upper[following]))
        triangles.append((upper[index], lower[index], upper[following]))
        triangles.append((upper[following], lower[index], lower[following]))
        triangles.append((bottom, lower[following], lower[index]))

    vertices = []
    faces = []
    shades = []
    for number, triangle in enumerate(triangles):
        a, b, c = triangle
        # 面が外を向くように、頂点の順番をそろえる（面の向きと、中心から面への向きが逆なら、順番を入れ替える）
        if np.dot(np.cross(b - a, c - a), (a + b + c) / 3.0) < 0.0:
            b, c = c, b
        faces.append((len(vertices), len(vertices) + 1, len(vertices) + 2))
        vertices.extend([a.tolist(), b.tolist(), c.tolist()])
        # 面ごとに明るさを少し変えて、カットがはっきり見えるようにする
        shades.extend([0.72 + 0.28 * ((number * 5) % 7) / 6.0] * 3)

    mesh = bpy.data.meshes.new("shard")
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new("shard", mesh)
    bpy.context.scene.collection.objects.link(obj)
    set_colors(mesh, np.repeat(np.asarray(shades, dtype=FLOAT)[:, None], 3, axis=1))
    return obj


# 作るものの一覧（名前, 作る関数）。猫の部品は全部、同じ種から同じ形を作る（部品どうしがずれないように）
FUSION_BUILDERS = [
    ("shard", build_shard),
    ("fusion_body", build_fusion_body),
    ("fusion_eyes", build_fusion_eyes),
    ("fusion_skin", build_fusion_skin),
    ("fusion_gold", build_fusion_gold),
    ("fusion_gems", build_fusion_gems),
    ("fusion_ruff", build_fusion_ruff),
]


def main():
    only, _ = mm.parse_arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)

    for name, builder in FUSION_BUILDERS:
        if only is not None and name not in only:
            continue
        start = time.time()
        print(f"[build] {name} start", flush=True)
        obj = builder([FUSION_SEED, 0])
        export_sfm(obj.data, os.path.join(mm.MODEL_DIR, name + ".sfm"))
        low = get_positions(obj.data).min(axis=0)
        high = get_positions(obj.data).max(axis=0)
        # 大きさは、エンジンの座標（x, 高さ, 前後）の順で出す
        print(f"[build] {name} done in {time.time() - start:.1f} s  "
              f"min ({low[0]:+.3f}, {low[2]:+.3f}, {low[1]:+.3f})  max ({high[0]:+.3f}, {high[2]:+.3f}, {high[1]:+.3f})")


if __name__ == "__main__":
    main()
