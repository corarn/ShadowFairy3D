# -*- coding: utf-8 -*-
"""戦いの舞台「月の広場」のまわりに置くモデルを作って、独自形式 .sfm に書き出す。

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/make_stage.py
    blender -b -P tools/blender/make_stage.py -- --only stage_pine,stage_tower   … 一部だけ作り直す

舞台は、夜の崖の上の石畳の広場。まわりは深い谷で、滝の落ちる浮き島・松・崩れた塔・アーチの壁・石の橋が囲み、遠くに城が見える。
    stage_plaza_cliff   広場の下の崖（上から見ると角の丸い四角。上の面は広場の床の高さ）
    stage_island_a/b/c  まわりの浮き島（上が平らで草が生えている。大・小・細長い）
    stage_pine          松
    stage_tower         崩れかけた石の塔（てっぺんに、のこぎり形の壁）
    stage_archway       アーチが3つ並んだ、崩れた石の壁
    stage_bridge        石の橋（長さ 8）
    stage_castle        遠くの城（塔と、とがった屋根）。stage_castle_glow は、明かりのついた窓と月の紋章
    stage_moon          大きな三日月の石の像

どのモデルも「正面 = 前（Blender の +Y）」「原点 = 地面に置く面の中心」。色は頂点の色に入れる（エンジンの材質は白）。
道具は make_lobby.py の Parts（箱・回転体・管を1つのモデルにまとめる）を借りる。
座標は Blender のもの（X = 左右、Y = 前、Z = 上）。エンジン（Y が上、+Z が前）への変換は export_sfm がやる。
"""
import math
import os
import sys
import time

import numpy as np

# make_models.py・make_lobby.py を道具として読み込む。読み込みの控え（__pycache__ フォルダ）は作らせない
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_models as mm
from make_lobby import TAU, Parts, display_color

# ---------- 色（画面で見せたい色） ----------
ROCK = (0.44, 0.42, 0.62)           # 崖の上のほうの岩
ROCK_DEEP = (0.15, 0.15, 0.30)      # 崖の下のほう（暗い谷に沈む）
GRASS = (0.22, 0.46, 0.40)          # 夜の草（青みがかった緑）
MOSS = (0.28, 0.50, 0.40)
STONE = (0.48, 0.48, 0.66)          # 積んだ石
STONE_LIGHT = (0.52, 0.52, 0.68)
STONE_DARK = (0.33, 0.33, 0.50)
PINE = (0.10, 0.30, 0.29)
PINE_TIP = (0.20, 0.48, 0.42)
BARK = (0.20, 0.14, 0.15)
CASTLE = (0.21, 0.21, 0.36)
CASTLE_ROOF = (0.15, 0.13, 0.30)
WINDOW = (1.00, 0.76, 0.36)

# 乱数の種
STAGE_SEED = 20261116


def shade(color, amount):
    """色を、明るさだけ amount 倍にする。"""
    return tuple(value * amount for value in color)


# ---------- 岩 ----------

# 岩を輪切りにしたときの、深さ（全体の深さに対する割合）と、太さの割合。
# ふちのすぐ下で少し張り出し、下へ行くほど細くなって、最後はとがる
ROCK_LEVELS = [(0.00, 1.00), (0.03, 1.03), (0.09, 0.98), (0.18, 0.92), (0.30, 0.83),
               (0.45, 0.70), (0.62, 0.53), (0.80, 0.33), (1.00, 0.06)]


def add_rock(p, half_x, half_y, depth, seed, center=(0.0, 0.0, 0.0), around=44, roundness=4.0, has_grass=True):
    """上が平らな岩のかたまりを p に足す。上から見ると、角の丸い四角（half_x × half_y）。

    側面は、でたらめに出っぱらせてから、面ごとに平らな陰影にする（割れた岩の、角ばった面に見える）。
    """
    noise = mm.Noise3D(seed)
    center = np.asarray(center, dtype=np.float64)
    vertices = []
    for depth_ratio, width_ratio in ROCK_LEVELS:
        for index in range(around):
            angle = TAU * index / around
            c, s = math.cos(angle), math.sin(angle)
            # 角の丸い四角の、この向きでの半径（丸さの数が大きいほど四角に近い）
            radius = (abs(c / half_x) ** roundness + abs(s / half_y) ** roundness) ** (-1.0 / roundness)
            vertices.append((c * radius * width_ratio, s * radius * width_ratio, -depth * depth_ratio))
    vertices = np.asarray(vertices, dtype=np.float64)

    # 出っぱり：いちばん上の輪は動かさない（広場や草の面のふちを、きれいな形に保つ）
    bump = noise.fbm((vertices + center) * 0.22 + 3.0, 1.0, 3)
    fine = noise.fbm((vertices + center) * 0.9 + 9.0, 1.0, 2)
    planar = np.hypot(vertices[:, 0], vertices[:, 1])
    outward = vertices[:, :2] / np.maximum(planar, 0.0001)[:, None]
    strength = np.clip(-vertices[:, 2] / (depth * 0.12), 0.0, 1.0) * min(half_x, half_y) * 0.55
    vertices[:, :2] += outward * ((bump * 1.6 + fine * 0.6) * strength)[:, None]

    top_center = len(vertices)
    bottom_center = top_center + 1
    vertices = np.vstack([vertices, [(0.0, 0.0, 0.0), (0.0, 0.0, -depth)]])
    level_count = len(ROCK_LEVELS)
    faces = []
    for index in range(around):
        following = (index + 1) % around
        faces.append((top_center, index, following))
        for level in range(level_count - 1):
            a = level * around
            b = (level + 1) * around
            faces.append((a + index, b + index, b + following, a + following))
        last = (level_count - 1) * around
        faces.append((bottom_center, last + following, last + index))

    def colors(positions):
        local = positions - center
        depth_ratio = np.clip(-local[:, 2] / depth, 0.0, 1.0)
        rgb = display_color(*ROCK)[None, :] * (1.0 - depth_ratio[:, None]) + display_color(*ROCK_DEEP)[None, :] * depth_ratio[:, None]
        rgb = rgb * (1.0 + 0.5 * noise.fbm(positions * 0.6 + 21.0, 1.0, 2))[:, None]
        if has_grass:
            # 上の面は草。ふちのすぐ下は、こけ
            patch = noise.fbm(positions * 0.5 + 40.0, 1.0, 2)
            grass = display_color(*GRASS)[None, :] * (1.0 + 0.7 * patch)[:, None]
            moss = display_color(*MOSS)[None, :]
            is_top = (local[:, 2] > -0.02)[:, None]
            rim = np.clip(1.0 - depth_ratio / 0.06, 0.0, 1.0)[:, None] * 0.6
            rgb = np.where(is_top, grass, rgb * (1.0 - rim) + moss * rim)
        return rgb

    p.mesh(vertices + center, faces, colors)


def build_plaza_cliff(seed):
    """広場の下の崖。広場の床（幅 28.4・奥行き 17.4）より、ひとまわり大きい。"""
    p = Parts("stage_plaza_cliff")
    add_rock(p, 16.0, 10.6, 26.0, seed, center=(0.0, 0.0, -0.04), around=72, roundness=5.0)
    return p.finish()


def build_island_a(seed):
    p = Parts("stage_island_a")
    add_rock(p, 6.2, 5.0, 20.0, seed, around=40, roundness=2.6)
    return p.finish()


def build_island_b(seed):
    p = Parts("stage_island_b")
    add_rock(p, 3.8, 3.2, 14.0, seed, around=32, roundness=2.3)
    return p.finish()


def build_island_c(seed):
    p = Parts("stage_island_c")
    add_rock(p, 9.0, 4.2, 22.0, seed, around=48, roundness=3.0)
    return p.finish()


# ---------- 松 ----------

def build_pine(seed):
    """松。幹の上に、下が広い円すいを4段重ねる。高さ 約 5.4。"""
    p = Parts("stage_pine")
    p.rod((0, 0, 0), (0, 0, 1.7), 0.17, BARK, 8, 0.10)
    tiers = [(0.95, 1.55, 2.1), (2.05, 1.25, 1.8), (3.05, 0.95, 1.6), (3.95, 0.62, 1.45)]
    for index, (base, radius, height) in enumerate(tiers):
        blend = index / (len(tiers) - 1)
        color = tuple(a * (1.0 - blend) + b * blend for a, b in zip(PINE, PINE_TIP))
        # すそを少し下げて、枝が垂れている感じにする
        p.lathe((0, 0, base), [(0, 0.12), (radius * 0.55, 0.05), (radius, -0.10), (radius * 0.50, height * 0.42), (0, height)], color, 9)
    return p.finish()


# ---------- 石の建物 ----------

def add_arc_blocks(p, center_x, center_z, inner, outer, half_thickness, start_deg, end_deg, count, color):
    """アーチを、くさび形の石を並べて作る（X-Z の面に立つ輪の一部。厚みは Y 方向）。"""
    for index in range(count):
        a = math.radians(start_deg + (end_deg - start_deg) * index / count) + 0.004
        b = math.radians(start_deg + (end_deg - start_deg) * (index + 1) / count) - 0.004
        vertices = [(center_x + radius * math.cos(angle), y, center_z + radius * math.sin(angle))
                    for y in (-half_thickness, half_thickness) for radius, angle in ((inner, a), (inner, b), (outer, b), (outer, a))]
        p.mesh(vertices, [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)],
               shade(color, 0.94 + 0.12 * (index % 3) / 2.0))


def build_tower(seed):
    """崩れかけた石の塔（1.3m 角・高さ 約 3.6）。てっぺんに、のこぎり形の壁。"""
    p = Parts("stage_tower")
    p.box((0, 0, 0.16), (1.6, 1.6, 0.32), STONE_DARK)
    for index in range(5):
        p.box((0, 0, 0.58 + index * 0.50), (1.26 - 0.01 * index, 1.26 - 0.01 * index, 0.49), shade(STONE, 0.93 + 0.07 * (index % 2)))
    p.box((0, 0, 2.93), (1.56, 1.56, 0.20), STONE_LIGHT)
    # のこぎり形の壁。1つだけ欠けさせて、崩れた感じにする
    for x, y, height in ((-0.56, -0.56, 0.50), (0.56, -0.56, 0.50), (-0.56, 0.56, 0.50), (0.56, 0.56, 0.22),
                         (0.0, -0.58, 0.30), (0.0, 0.58, 0.30), (-0.58, 0.0, 0.30), (0.58, 0.0, 0.30)):
        p.box((x, y, 3.03 + height / 2.0), (0.40, 0.40, height), STONE)
    # 細い窓（暗いくぼみ）を、4つの面に
    for index in range(4):
        turn = mm.rotation(0, 0, index * 90)
        p.box(np.array((0, 0.635, 1.75)) @ turn.T, (0.20, 0.03, 0.80), shade(STONE_DARK, 0.45), turn)
    return p.finish()


def build_archway(seed):
    """アーチが3つ並んだ、崩れた石の壁（幅 約 9.3・高さ 約 6）。"""
    p = Parts("stage_archway")
    rng = np.random.default_rng([seed, 3])
    pier_x = (-4.2, -1.4, 1.4, 4.2)
    for x in pier_x:
        p.box((x, 0, 0.15), (1.20, 1.10, 0.30), STONE_DARK)
        for index in range(6):
            p.box((x, 0, 0.56 + index * 0.52), (0.92, 0.82, 0.51), shade(STONE, 0.92 + 0.08 * (index % 2)))
        p.box((x, 0, 3.42), (1.04, 0.92, 0.16), STONE_LIGHT)
    # 柱と柱のあいだのアーチ（内側の半径 0.94）と、その上の壁
    for left, right in zip(pier_x[:-1], pier_x[1:]):
        add_arc_blocks(p, (left + right) / 2.0, 3.50, 0.94, 1.40, 0.38, 0.0, 180.0, 11, STONE)
    for x in pier_x:
        p.box((x, 0, 4.20), (0.92, 0.78, 1.40), shade(STONE, 0.96))
    p.box((0, 0, 5.02), (9.32, 0.80, 0.24), STONE_LIGHT)
    # てっぺんは、高さのそろわない石を並べて、崩れた壁にする
    x = -4.6
    while x < 4.5:
        width = float(rng.uniform(0.5, 0.9))
        height = float(rng.uniform(0.15, 1.0)) * (0.4 + 0.6 * abs(math.sin(x * 0.9)))
        p.box((x + width / 2.0, 0, 5.14 + height / 2.0), (width - 0.03, 0.74, height), shade(STONE, float(rng.uniform(0.88, 1.04))))
        x += width
    # 両端の柱の上に、とがった飾り
    for x in (pier_x[0], pier_x[-1]):
        p.lathe((x, 0, 5.14), [(0, 0), (0.42, 0), (0.30, 0.9), (0, 2.0)], STONE_DARK, 4, rotation=mm.rotation(0, 0, 45))
    return p.finish()


def build_bridge(seed):
    """石の橋（長さ 8・幅 2.4）。左右（X 方向）に長い。歩く面の高さが 0。下は浅いアーチ。"""
    p = Parts("stage_bridge")
    p.box((0, 0, -0.18), (8.0, 2.4, 0.36), STONE)
    for index in range(8):
        # 歩く面の敷石（1枚ごとに、少し色を変える）
        p.box((-3.5 + index * 1.0, 0, 0.012), (0.96, 2.0, 0.024), shade(STONE_LIGHT, 0.90 + 0.10 * (index % 2)))
    # 下のアーチ：弦の長さ 8 の、浅い円弧
    radius = 4.0 / math.sin(math.radians(58.0))
    add_arc_blocks(p, 0.0, -0.36 - radius, radius - 0.62, radius, 1.20, 32.0, 148.0, 13, STONE_DARK)
    for side in (-1, 1):
        p.box((side * 3.72, 0, -3.4), (0.90, 2.4, 6.2), shade(STONE_DARK, 0.9))
        # 手すりの壁と、両端の柱
        p.box((0, side * 1.08, 0.27), (8.0, 0.24, 0.54), STONE_LIGHT)
        for x in (-3.8, 3.8):
            p.box((x, side * 1.08, 0.50), (0.42, 0.42, 1.0), STONE)
            p.lathe((x, side * 1.08, 1.0), [(0, 0), (0.26, 0), (0, 0.34)], STONE_DARK, 4, rotation=mm.rotation(0, 0, 45))
    return p.finish()


# ---------- 遠くの城 ----------

# 城の塔（左右, 前後, 半径, 高さ, 屋根の高さ）
CASTLE_TOWERS = [(-17.0, 0.0, 2.3, 16.0, 8.0), (-9.5, 2.0, 1.9, 23.0, 10.0), (0.0, 3.0, 2.8, 27.0, 14.0),
                 (9.5, 1.0, 2.1, 24.0, 11.0), (17.0, -1.0, 2.5, 15.0, 7.5), (-23.0, 1.0, 1.6, 10.0, 5.0),
                 (23.5, 0.5, 1.7, 11.0, 5.5), (-4.5, -2.0, 1.5, 18.0, 7.0), (5.0, -2.5, 1.4, 16.0, 6.5)]
CASTLE_KEEP = (12.0, 8.0, 14.0)     # 真ん中の建物（幅, 奥行き, 高さ）


def castle_window_spots():
    """明かりのついた窓の場所（中心, 壁の向きの角度）。塔は、正面と、その少し左右に、高さを変えて付ける。"""
    spots = []
    for x, y, radius, height, _ in CASTLE_TOWERS:
        for index, level in enumerate(np.arange(4.0, height - 1.0, 4.2)):
            angle = (-28.0, 0.0, 26.0)[index % 3]
            direction = np.array((math.sin(math.radians(angle)), math.cos(math.radians(angle)), 0.0))
            spots.append((np.array((x, y, level)) + direction * (radius + 0.02), angle))
    width, depth, height = CASTLE_KEEP
    for row in range(3):
        for column in range(5):
            spots.append((np.array((-4.0 + column * 2.0, depth / 2.0 + 0.02, 3.0 + row * 3.4)), 0.0))
    return spots


def build_castle(seed):
    """遠くの城。塔と、とがった屋根の集まり。下は岩山。遠くに置くので、形は大づかみ。"""
    p = Parts("stage_castle")
    add_rock(p, 30.0, 11.0, 40.0, seed, center=(0.0, 0.0, 0.0), around=48, roundness=3.0, has_grass=False)
    width, depth, height = CASTLE_KEEP
    p.box((0, 0, height / 2.0), (width, depth, height), CASTLE)
    p.lathe((0, 0, height), [(0, 0), (width * 0.62, 0), (0, 7.0)], CASTLE_ROOF, 4, scale=(1.0, depth / width, 1.0), rotation=mm.rotation(0, 0, 45))
    # 塔どうしをつなぐ壁
    p.box((0, 0.5, 3.5), (48.0, 2.4, 7.0), shade(CASTLE, 0.9))
    for x in np.arange(-23.0, 23.5, 2.0):
        p.box((x, 0.5, 7.4), (1.0, 2.4, 0.8), shade(CASTLE, 0.9))
    for x, y, radius, tower_height, roof_height in CASTLE_TOWERS:
        p.lathe((x, y, 0), [(0, 0), (radius, 0), (radius, tower_height), (radius * 1.18, tower_height + 0.3),
                            (radius * 1.18, tower_height + 1.0), (0, tower_height + 1.0)], CASTLE, 10)
        p.lathe((x, y, tower_height + 1.0), [(0, 0), (radius * 1.30, 0), (radius * 0.55, roof_height * 0.45), (0, roof_height)], CASTLE_ROOF, 10)
    return p.finish()


def add_crescent(p, outer_radius, inner_radius, inner_offset, thickness, turn_deg, center, color):
    """三日月の板を p に足す（X-Z の面に立つ。厚みは Y 方向）。大きい円から、ずらした小さい円をくり抜いた形。"""
    # 2つの円が交わる点（三日月の先）の角度を、外の円・内の円のそれぞれについて求める
    cross_x = (inner_offset ** 2 + outer_radius ** 2 - inner_radius ** 2) / (2.0 * inner_offset)
    cross_y = math.sqrt(max(outer_radius ** 2 - cross_x ** 2, 0.0))
    outer_start = math.atan2(cross_y, cross_x) + 0.02
    inner_start = math.atan2(cross_y, cross_x - inner_offset) + 0.07
    steps = 30
    turn = math.radians(turn_deg)

    def place(u, v, y):
        # 三日月の向きを回してから、立てて置く
        return (center[0] + u * math.cos(turn) - v * math.sin(turn), center[1] + y, center[2] + u * math.sin(turn) + v * math.cos(turn))

    vertices = []
    for y in (thickness / 2.0, -thickness / 2.0):
        for index in range(steps + 1):
            outer = outer_start + (TAU - 2.0 * outer_start) * index / steps
            inner = inner_start + (TAU - 2.0 * inner_start) * index / steps
            vertices.append(place(outer_radius * math.cos(outer), outer_radius * math.sin(outer), y))
            vertices.append(place(inner_offset + inner_radius * math.cos(inner), inner_radius * math.sin(inner), y))
    back = (steps + 1) * 2
    faces = []
    for index in range(steps):
        a = index * 2
        faces.append((a, a + 2, a + 3, a + 1))                                      # 表
        faces.append((back + a, back + a + 1, back + a + 3, back + a + 2))          # 裏
        faces.append((a, back + a, back + a + 2, a + 2))                            # 外側のふち
        faces.append((a + 1, a + 3, back + a + 3, back + a + 1))                    # 内側のふち
    # 両方の先をふさぐ
    last = steps * 2
    faces.append((0, 1, back + 1, back))
    faces.append((last, back + last, back + last + 1, last + 1))
    p.mesh(vertices, faces, color)


def build_castle_glow(seed):
    """城の、明かりのついた窓と、真ん中の建物に掲げた月の紋章。城と同じ原点。"""
    p = Parts("stage_castle_glow")
    for center, angle in castle_window_spots():
        p.box(center, (0.55, 0.10, 1.25), WINDOW, mm.rotation(0, 0, -angle))
    width, depth, height = CASTLE_KEEP
    add_crescent(p, 2.3, 2.0, 0.75, 0.12, 205.0, (0.0, depth / 2.0 + 0.08, height + 2.6), (1.0, 0.92, 0.62))
    return p.finish()


def build_moon(seed):
    """大きな三日月の石の像（高さ 約 4.6）。岩の台に立っている。三日月のくぼみに、エンジンが水晶を置く。"""
    p = Parts("stage_moon")
    add_rock(p, 1.9, 1.4, 1.6, seed, center=(0.0, 0.0, 0.55), around=20, roundness=2.4, has_grass=False)
    add_crescent(p, 2.05, 1.72, 0.62, 0.55, 118.0, (0.0, 0.0, 2.55), STONE_LIGHT)
    # 表と裏に、少し出っぱった縁取りを重ねて、彫った石の感じにする
    add_crescent(p, 1.93, 1.80, 0.60, 0.63, 118.0, (0.0, 0.0, 2.55), STONE)
    return p.finish()


# 作るものの一覧（名前, 作る関数）
STAGE_BUILDERS = [
    ("stage_plaza_cliff", build_plaza_cliff),
    ("stage_island_a", build_island_a),
    ("stage_island_b", build_island_b),
    ("stage_island_c", build_island_c),
    ("stage_pine", build_pine),
    ("stage_tower", build_tower),
    ("stage_archway", build_archway),
    ("stage_bridge", build_bridge),
    ("stage_castle", build_castle),
    ("stage_castle_glow", build_castle_glow),
    ("stage_moon", build_moon),
]


def main():
    import bpy
    only, _ = mm.parse_arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for index, (name, builder) in enumerate(STAGE_BUILDERS):
        if only is not None and name not in only:
            continue
        start = time.time()
        obj = builder([STAGE_SEED, index])
        obj.data.calc_loop_triangles()
        mm.export_sfm(obj.data, os.path.join(mm.MODEL_DIR, name + ".sfm"))
        low = mm.get_positions(obj.data).min(axis=0)
        high = mm.get_positions(obj.data).max(axis=0)
        # 大きさは、エンジンの座標（x, 高さ, 前後）の順で出す
        print(f"[build] {name}: {len(obj.data.loop_triangles)} triangles in {time.time() - start:.1f} s  "
              f"min ({low[0]:+.2f}, {low[2]:+.2f}, {low[1]:+.2f})  max ({high[0]:+.2f}, {high[2]:+.2f}, {high[1]:+.2f})")


if __name__ == "__main__":
    main()
