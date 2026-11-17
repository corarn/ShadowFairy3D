# -*- coding: utf-8 -*-
"""戦いの舞台「月の広場」のまわりに置くモデルを作って、FBX（assets/models_src）に書き出す。

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/make_stage.py
    blender -b -P tools/blender/make_stage.py -- --only stage_pine,stage_tower   … 一部だけ作り直す

舞台は、夜の崖の上の、円い石畳の広場。まわりは深い谷で、一段低い庭・滝の落ちる浮き島・松・崩れた塔・アーチの壁・
石の橋・石段が囲み、遠くに城が見える。
    stage_plaza         広場の下の崖（上から見ると、少しでこぼこした円。上の面は広場の床の高さ）
    stage_garden        広場の斜め外に張り出す、一段低い庭
    stage_island_a/b/c  まわりの浮き島（上に草が生えている。大・小・細長い）
    stage_pine          松
    stage_tower         崩れかけた石の塔（てっぺんに、のこぎり形の壁）
    stage_archway       アーチが3つ並んだ、崩れた石の壁
    stage_bridge        石の橋（長さ 8）
    stage_stairs        下りの石段（幅 3.2・長さ 4）
    stage_gatepost      門の柱。stage_gatepost_glow は、てっぺんの灯り
    stage_pedestal      水晶を浮かべる石の台
    stage_flowers       花の株。stage_flowers_glow は、ほんのり光る花びら
    stage_gazebo        丸い屋根のあずまや。stage_gazebo_glow は、中の灯り
    stage_castle        遠くの城（塔と、とがった屋根）。stage_castle_glow は、明かりのついた窓と月の紋章
    stage_moon          大きな三日月の石の像

どのモデルも「正面 = 前（Blender の +Y）」「原点 = 地面に置く面の中心」。色は頂点の色に入れる（エンジンの材質は白）。
道具は make_lobby.py の Parts（箱・回転体・管を1つのモデルにまとめる）を借りる。
座標は Blender のもの（X = 左右、Y = 前、Z = 上）。エンジン（Y が上、+Z が前）への変換は、FBX の書き出し（mm.export_fbx）とコンバーターがやる。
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
from make_lobby import GOLD, IRON, TAU, Parts, display_color, ring

# ---------- 色（画面で見せたい色） ----------
ROCK = (0.40, 0.40, 0.60)           # 崖の上のほうの岩
ROCK_DEEP = (0.14, 0.16, 0.32)      # 崖の下のほう（暗い谷に沈む）
GRASS = (0.17, 0.37, 0.33)          # 夜の草（青みがかった緑）
CLOVER = (0.23, 0.25, 0.46)         # 草の中の、青紫の花畑
MOSS = (0.24, 0.44, 0.36)
STONE = (0.48, 0.48, 0.66)          # 積んだ石
STONE_LIGHT = (0.52, 0.52, 0.68)
STONE_DARK = (0.33, 0.33, 0.50)
PINE = (0.10, 0.30, 0.29)
PINE_TIP = (0.20, 0.48, 0.42)
BARK = (0.20, 0.14, 0.15)
LEAF = (0.16, 0.36, 0.30)
CASTLE = (0.21, 0.21, 0.36)
CASTLE_ROOF = (0.15, 0.13, 0.30)
DOME = (0.25, 0.22, 0.47)           # あずまやの丸屋根
WINDOW = (1.00, 0.76, 0.36)
LAMP = (1.00, 0.74, 0.32)

# 花びらの色（むらさき・青・ピンク・うすむらさき）
FLOWER_COLORS = [(0.66, 0.40, 1.00), (0.46, 0.52, 1.00), (0.98, 0.60, 0.90), (0.80, 0.70, 1.00)]

# 乱数の種
STAGE_SEED = 20261116

# 花の場所を決める種（茎のモデルと、花びらのモデルで、同じ場所にするために共通にする）
FLOWER_SEED = 777


def shade(color, amount):
    """色を、明るさだけ amount 倍にする。"""
    return tuple(value * amount for value in color)


# ---------- 岩 ----------

# 岩を輪切りにしたときの、深さ（全体の深さに対する割合）と、太さの割合。
# ふちのすぐ下で張り出して「ひさし」になり、その下で急にえぐれる。途中に3つの「段」（ほぼ同じ深さで、太さだけ急に
# 細くなる輪の組）を入れて、地層の段々に見せる。下へ行くほど細くなって、最後はとがる。
# 単調な円すいに見えないよう、段の深さと出っぱりは、向きごとにずらす（add_rock の中）
ROCK_LEVELS = [(0.00, 1.00), (0.025, 1.06), (0.05, 1.04), (0.075, 0.93),
               (0.15, 0.91), (0.165, 0.83),
               (0.27, 0.80), (0.29, 0.71),
               (0.42, 0.66), (0.50, 0.60), (0.52, 0.50),
               (0.66, 0.42), (0.82, 0.29), (1.00, 0.06)]

# 段の深さを、向きごとに上下へずらす幅（全体の深さに対する割合）。段が水平な輪に見えないようにする
ROCK_LEDGE_TILT = 0.035

# 縦の割れ目：向き 何本ぶんに1本入れるか（輪の点の数で割る）と、割れ目の深さ（その向きの太さに対する割合）
ROCK_CRACK_SPACING = 7
ROCK_CRACK_DEPTH = 0.16

# 上の面を、ふちから真ん中へ何重かの輪に分ける（ふちからの割合）。細かく分けるほど、草の色むらが出せる
ROCK_TOP_RINGS = (0.86, 0.68, 0.46, 0.22)


def add_rock(p, half_x, half_y, depth, seed, center=(0.0, 0.0, 0.0), around=44, roundness=4.0, has_grass=True,
             wobble=0.0, top_bump=0.0):
    """上がほぼ平らな岩のかたまりを p に足す。上から見ると、角の丸い四角（half_x × half_y。roundness が 2 なら、だ円）。

    wobble は、上から見た輪かくのでこぼこ（0.05 なら ±5%）。top_bump は、上の面のゆるい盛り上がりの高さ（m）。
    側面は、でたらめに出っぱらせてから、面ごとに平らな陰影にする（割れた岩の、角ばった面に見える）。
    """
    noise = mm.Noise3D(seed)
    center = np.asarray(center, dtype=np.float64)

    # 上から見た輪かく（向きごとの半径）
    angles = TAU * np.arange(around) / around
    cos_a, sin_a = np.cos(angles), np.sin(angles)
    outline = (np.abs(cos_a / half_x) ** roundness + np.abs(sin_a / half_y) ** roundness) ** (-1.0 / roundness)
    if wobble > 0.0:
        around_points = np.stack([cos_a * 1.6, sin_a * 1.6, np.zeros(around)], axis=1) + 50.0
        outline = outline * (1.0 + wobble * 2.0 * noise.fbm(around_points, 1.0, 3))

    # 縦の割れ目：ROCK_CRACK_SPACING 本ごとに、間隔を少しでたらめにして、その向きの列をへこませる（となりの列も少し）。
    # いちばん上の輪（ふち）はへこませない
    rng = np.random.default_rng([int(seed[0]), int(seed[1]), 99])
    crack = np.zeros(around)
    index = int(rng.integers(0, ROCK_CRACK_SPACING))
    while index < around:
        crack[index] = max(crack[index], float(rng.uniform(0.6, 1.0)))
        crack[(index - 1) % around] = max(crack[(index - 1) % around], 0.3)
        crack[(index + 1) % around] = max(crack[(index + 1) % around], 0.3)
        index += int(rng.integers(ROCK_CRACK_SPACING - 2, ROCK_CRACK_SPACING + 3))

    # 段の深さのずれ（向きごと。なめらかに変わるよう、ノイズで決める）
    tilt_points = np.stack([cos_a * 2.3, sin_a * 2.3, np.full(around, 7.0)], axis=1)
    tilt = noise.fbm(tilt_points, 1.0, 2) * 2.0 * ROCK_LEDGE_TILT

    vertices = []
    for level, (depth_ratio, width_ratio) in enumerate(ROCK_LEVELS):
        for index in range(around):
            radius = outline[index] * width_ratio
            level_depth = depth_ratio
            if level >= 2:
                radius *= 1.0 - ROCK_CRACK_DEPTH * crack[index]
            if level >= 4:
                # ひさしより下の輪だけ。上の輪と順番が入れ替わらないよう、ひさしの輪はずらさない
                level_depth = min(depth_ratio + tilt[index], 1.0)
            vertices.append((cos_a[index] * radius, sin_a[index] * radius, -depth * level_depth))
    vertices = np.asarray(vertices, dtype=np.float64)

    # 出っぱり：いちばん上の輪は動かさない（広場や草の面のふちを、きれいな形に保つ）
    bump = noise.fbm((vertices + center) * 0.22 + 3.0, 1.0, 3)
    fine = noise.fbm((vertices + center) * 0.9 + 9.0, 1.0, 2)
    planar = np.hypot(vertices[:, 0], vertices[:, 1])
    outward = vertices[:, :2] / np.maximum(planar, 0.0001)[:, None]
    strength = np.clip(-vertices[:, 2] / (depth * 0.12), 0.0, 1.0) * min(half_x, half_y) * 0.55
    vertices[:, :2] += outward * ((bump * 1.6 + fine * 0.6) * strength)[:, None]

    # 上の面：ふちから真ん中へ、輪を重ねる。真ん中ほど、ゆるく盛り上げる（ふちの高さは 0 のまま）
    top = []
    for ratio in ROCK_TOP_RINGS:
        for index in range(around):
            radius = outline[index] * ratio
            top.append((cos_a[index] * radius, sin_a[index] * radius, 0.0))
    top.append((0.0, 0.0, 0.0))
    top = np.asarray(top, dtype=np.float64)
    if top_bump > 0.0:
        ratios = np.append(np.repeat(ROCK_TOP_RINGS, around), 0.0)
        top[:, 2] = top_bump * (1.0 - ratios ** 2) * (noise.fbm((top + center) * 0.3 + 17.0, 1.0, 2) + 0.5) * 1.4

    top_start = len(vertices)
    top_center = top_start + len(top) - 1
    bottom_center = top_center + 1
    vertices = np.vstack([vertices, top, [(0.0, 0.0, -depth)]])

    level_count = len(ROCK_LEVELS)
    faces = []
    rings = [list(range(around))] + [[top_start + number * around + index for index in range(around)]
                                     for number in range(len(ROCK_TOP_RINGS))]
    for index in range(around):
        following = (index + 1) % around
        for outer, inner in zip(rings, rings[1:]):
            faces.append((outer[index], outer[following], inner[following], inner[index]))
        faces.append((top_center, rings[-1][index], rings[-1][following]))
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
            # 上の面は草。明るさにむらを付けて、所どころを青紫の花畑にする。ふちのすぐ下は、こけ
            patch = noise.fbm(positions * 0.5 + 40.0, 1.0, 2)
            clover = np.clip((noise.fbm(positions * 0.23 + 90.0, 1.0, 2) - 0.02) / 0.14, 0.0, 1.0)[:, None] * 0.75
            grass = display_color(*GRASS)[None, :] * (1.0 - clover) + display_color(*CLOVER)[None, :] * clover
            grass = grass * (1.0 + 1.1 * patch)[:, None]
            moss = display_color(*MOSS)[None, :]
            is_top = (local[:, 2] > -0.02)[:, None]
            rim = np.clip(1.0 - depth_ratio / 0.06, 0.0, 1.0)[:, None] * 0.6
            rgb = np.where(is_top, grass, rgb * (1.0 - rim) + moss * rim)
        return rgb

    p.mesh(vertices + center, faces, colors)


def build_plaza(seed):
    """広場の下の崖。上から見ると、少しでこぼこした円（半径 13.3～14.5）。

    石畳（半径 12.2 の円）は、エンジンがこの上に敷く。見えるのは、石畳のまわりの草の輪と、崖。
    """
    p = Parts("stage_plaza")
    add_rock(p, 13.9, 13.9, 24.0, seed, center=(0.0, 0.0, -0.04), around=96, roundness=2.0, wobble=0.045)
    return p.finish()


def build_garden(seed):
    """広場の斜め外に張り出す、一段低い庭（左右 11.6・前後 9.2）。水晶の台・崩れた塔・松・花は、エンジンが上に置く。"""
    p = Parts("stage_garden")
    add_rock(p, 5.8, 4.6, 15.0, seed, around=44, roundness=2.5, wobble=0.07, top_bump=0.12)
    return p.finish()


def build_island_a(seed):
    p = Parts("stage_island_a")
    add_rock(p, 6.2, 5.0, 20.0, seed, around=40, roundness=2.6, wobble=0.07, top_bump=0.14)
    return p.finish()


def build_island_b(seed):
    p = Parts("stage_island_b")
    add_rock(p, 3.8, 3.2, 14.0, seed, around=32, roundness=2.3, wobble=0.08, top_bump=0.10)
    return p.finish()


def build_island_c(seed):
    p = Parts("stage_island_c")
    add_rock(p, 9.0, 4.2, 22.0, seed, around=48, roundness=3.0, wobble=0.06, top_bump=0.12)
    return p.finish()


# ---------- 松・花 ----------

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


def add_ragged_tier(p, center, radius, height, color, rng, points=9):
    """枝の段1つ。上から見ると、ぎざぎざの星形（枝先が出っぱる）で、枝先ほど垂れる。少しかたむける。"""
    angles = TAU * np.arange(points * 2) / (points * 2) + float(rng.uniform(0.0, TAU))
    vertices = [(0.0, 0.0, height)]
    for index, angle in enumerate(angles):
        # 枝先（偶数）と、枝の間（奇数）
        is_tip = index % 2 == 0
        reach = radius * (float(rng.uniform(0.85, 1.12)) if is_tip else 0.62)
        droop = -0.16 if is_tip else 0.10
        vertices.append((reach * math.cos(angle), reach * math.sin(angle), droop))
    vertices.append((0.0, 0.0, 0.05))
    count = len(angles)
    faces = []
    for index in range(count):
        following = index + 1 if index + 1 < count else 0
        faces.append((0, 1 + index, 1 + following))
        faces.append((count + 1, 1 + following, 1 + index))
    tilt = mm.rotation(float(rng.uniform(-6.0, 6.0)), float(rng.uniform(-6.0, 6.0)), 0.0)
    p.mesh(np.asarray(vertices) @ tilt.T + np.asarray(center), faces, color)


def build_pine_tall(seed):
    """形の違う松：細くて背の高い、枝先のぎざぎざした松（高さ 約 6.6）。幹が少し曲がっている。"""
    p = Parts("stage_pine_tall")
    rng = np.random.default_rng([seed[0], seed[1], 5])
    p.rod((0, 0, 0), (0.10, 0.05, 1.4), 0.15, BARK, 8, 0.11)
    p.rod((0.10, 0.05, 1.4), (0.02, -0.04, 5.6), 0.11, BARK, 6, 0.04)
    tier_count = 7
    for index in range(tier_count):
        blend = index / (tier_count - 1)
        base = 1.15 + index * 0.72
        radius = 1.35 * (1.0 - blend * 0.78)
        color = tuple((a * (1.0 - blend) + b * blend) * float(rng.uniform(0.9, 1.1)) for a, b in zip(PINE, PINE_TIP))
        add_ragged_tier(p, (0.06 * math.sin(index), 0.04 * math.cos(index), base), radius, 1.05, color, rng)
    p.lathe((0.02, -0.04, base + 0.6), [(0, 0), (0.22, 0), (0, 0.9)], PINE_TIP, 6)
    return p.finish()


# ---------- 遺跡・がれき・水晶 ----------

IVY = (0.13, 0.33, 0.22)
IVY_LIGHT = (0.22, 0.46, 0.28)


def add_ivy(p, start, end, rng, sway=0.12, leaf_count=7):
    """ツタ1本：start から end へ、ゆれながら伸びる細い管と、ところどころの葉のかたまり。"""
    start, end = np.asarray(start, dtype=np.float64), np.asarray(end, dtype=np.float64)
    steps = 6
    points = []
    for index in range(steps + 1):
        t = index / steps
        wobble = np.array((math.sin(t * 7.0 + float(rng.uniform(0, 3))), math.cos(t * 5.0), 0.0)) * sway * math.sin(t * math.pi)
        points.append(start * (1.0 - t) + end * t + wobble)
    p.path(points, 0.035, IVY, 5)
    for _ in range(leaf_count):
        t = float(rng.uniform(0.05, 1.0))
        center = start * (1.0 - t) + end * t + np.array((float(rng.uniform(-0.1, 0.1)), float(rng.uniform(-0.1, 0.1)), 0.0))
        size = float(rng.uniform(0.10, 0.20))
        p.ball(center, (size, size, size * 0.7), shade(IVY_LIGHT, float(rng.uniform(0.8, 1.15))), 6, 3)


def add_column(p, base, height, radius, rng, broken=True):
    """みぞの付いた石の柱（太鼓形の石を積む）。broken なら、てっぺんを斜めに欠けさせる。"""
    x, y, z = base
    p.box((x, y, z + 0.12), (radius * 2.6, radius * 2.6, 0.24), STONE_DARK)
    p.lathe((x, y, z + 0.24), [(0, 0), (radius * 1.15, 0), (radius * 1.15, 0.10), (radius, 0.18), (0, 0.18)], STONE_LIGHT, 12)
    drum = 0.55
    level = z + 0.42
    while level + drum <= z + height:
        # 太鼓形の石の側面に、12本の縦みぞ（星形の断面）
        profile_color = shade(STONE, float(rng.uniform(0.9, 1.04)))
        p.lathe((x, y, level), [(0, 0), (radius, 0), (radius, drum - 0.02), (0, drum - 0.02)], profile_color, 12,
                rotation=mm.rotation(0, 0, float(rng.uniform(0, 30))))
        level += drum
    if broken:
        # 欠けたてっぺん：斜めに切れた、低い石
        cut = [(x + radius * math.cos(a), y + radius * math.sin(a), level + 0.05 + 0.32 * (1.0 + math.cos(a - 0.8)) / 2.0)
               for a in np.linspace(0, TAU, 9)[:-1]]
        bottom = [(cx, cy, level) for cx, cy, _ in cut]
        faces = [tuple(range(8))[::-1], tuple(range(8, 16))]
        faces += [(i, (i + 1) % 8, 8 + (i + 1) % 8, 8 + i) for i in range(8)]
        p.mesh(bottom + cut, faces, shade(STONE, 0.97))
    else:
        p.box((x, y, level + 0.09), (radius * 2.5, radius * 2.5, 0.18), STONE_LIGHT)
    return level


def add_rubble(p, center, spread, count, rng, max_size=0.45):
    """がれき：大きさと向きのばらばらな石を、地面に散らす。"""
    cx, cy, cz = center
    for _ in range(count):
        size = np.array((float(rng.uniform(0.18, max_size)), float(rng.uniform(0.15, max_size)), float(rng.uniform(0.10, max_size * 0.7))))
        position = (cx + float(rng.uniform(-spread, spread)), cy + float(rng.uniform(-spread, spread)), cz + size[2] * 0.35)
        turn = mm.rotation(float(rng.uniform(-14, 14)), float(rng.uniform(-14, 14)), float(rng.uniform(0, 90)))
        p.box(position, size, shade(STONE, float(rng.uniform(0.75, 1.0))), turn)


def build_ruin(seed):
    """崩れた柱の遺跡（4m × 3m・いちばん高い所 約 2.7）。折れた柱2本・倒れた柱・がれき・ツタ。
    広場のふちの近くにも置けるよう、背は低めにしてある。"""
    p = Parts("stage_ruin")
    rng = np.random.default_rng([seed[0], seed[1], 7])
    # 欠けた石の床
    for index in range(6):
        p.box((-1.3 + (index % 3) * 1.1 + float(rng.uniform(-0.05, 0.05)), -0.5 + (index // 3) * 1.1, 0.06),
              (1.04, 1.04, 0.12), shade(STONE_DARK, float(rng.uniform(0.9, 1.1))), mm.rotation(0, 0, float(rng.uniform(-4, 4))))
    tall = add_column(p, (-1.2, 0.0, 0.0), 2.5, 0.30, rng)
    add_column(p, (1.0, 0.1, 0.0), 1.3, 0.30, rng)
    # 倒れた柱：太鼓形の石が、横向きに転がっている
    for index in range(3):
        start = np.array((0.0 + index * 0.62, 1.35, 0.30))
        p.rod(start, start + np.array((0.58, 0.08 * index, 0.0)), 0.29, shade(STONE, 0.9 + 0.05 * index), 12)
    add_rubble(p, (0.2, -0.4, 0.0), 1.6, 9, rng)
    # ツタ：高い柱に巻きつき、垂れ下がる
    for index in range(3):
        angle = index * 2.1
        top = (-1.2 + 0.34 * math.cos(angle), 0.34 * math.sin(angle), tall - 0.2 * index)
        add_ivy(p, top, (-1.2 + 0.36 * math.cos(angle + 1.4), 0.36 * math.sin(angle + 1.4), 0.15), rng, 0.08, 6)
    add_ivy(p, (1.0 + 0.32, 0.1, 1.2), (1.0 + 0.40, 0.3, 0.1), rng, 0.06, 4)
    return p.finish()


def build_rubble(seed):
    """がれきの山（直径 約 2・高さ 0.6 まで）。広場のふちのすぐ外にも置ける低さ。"""
    p = Parts("stage_rubble")
    rng = np.random.default_rng([seed[0], seed[1], 11])
    add_rubble(p, (0.0, 0.0, 0.0), 0.8, 12, rng, 0.42)
    # 半分うまった、四角く切った大きな石
    p.box((0.2, -0.1, 0.18), (0.9, 0.55, 0.42), STONE_LIGHT, mm.rotation(0, 8, 25))
    return p.finish()


# 大きな水晶の群れ：(左右, 前後, 太さ, 高さ, かたむき X, かたむき Y)
CRYSTAL_CLUSTER = [(0.0, 0.0, 0.42, 3.4, 0.0, 0.0), (0.55, 0.25, 0.30, 2.3, 0.35, 0.12), (-0.50, 0.30, 0.28, 2.0, -0.30, 0.15),
                   (0.20, -0.55, 0.26, 1.7, 0.10, -0.35), (-0.30, -0.45, 0.20, 1.2, -0.25, -0.28), (0.80, -0.30, 0.18, 0.9, 0.40, -0.20),
                   (-0.85, -0.05, 0.17, 0.85, -0.45, 0.0), (0.35, 0.75, 0.16, 0.8, 0.15, 0.40)]
CRYSTAL_PALETTE = [(0.77, 0.57, 1.00), (0.62, 0.65, 1.00), (0.86, 0.72, 1.00), (0.65, 0.46, 0.94), (0.73, 0.79, 1.00), (0.84, 0.62, 1.00)]


def build_crystal_big(seed):
    """大きな水晶の群れ（高さ 約 3.4）。六角柱の先をとがらせ、外へかたむけて束ねる。根元は岩。
    エンジンは控室の水晶と同じ材質（自分で光る）で描く。"""
    p = Parts("stage_crystal_big")
    for x, y, r, h, tx, ty in CRYSTAL_CLUSTER:
        vertices = [(x + r * math.cos(a), y + r * math.sin(a), -0.1) for a in np.linspace(0, TAU, 7)[:-1]]
        vertices += [(x + tx * h * 0.72 + r * math.cos(a), y + ty * h * 0.72 + r * math.sin(a), h * 0.72) for a in np.linspace(0, TAU, 7)[:-1]]
        vertices += [(x + tx * h, y + ty * h, h)]
        # 面ごとに頂点を分けて、カット面ごとに色を変える（宝石の面に見せる）
        for j in range(6):
            k = (j + 1) % 6
            p.mesh([vertices[i] for i in (j, k, k + 6, j + 6)], [(0, 1, 2, 3)], CRYSTAL_PALETTE[j])
            p.mesh([vertices[i] for i in (j + 6, k + 6, 12)], [(0, 1, 2)], CRYSTAL_PALETTE[(j + 2) % 6])
    return p.finish()


def build_crystal_base(seed):
    """大きな水晶の群れの根元の岩（stage_crystal_big と同じ原点）。水晶とは材質が違うので、別のモデルにする。"""
    p = Parts("stage_crystal_base")
    add_rock(p, 1.25, 1.05, 0.7, seed, center=(0.0, 0.0, 0.18), around=16, roundness=2.2, has_grass=False)
    rng = np.random.default_rng([seed[0], seed[1], 13])
    add_rubble(p, (0.0, 0.0, 0.0), 1.4, 6, rng, 0.35)
    return p.finish()


def flower_spots():
    """花1輪ずつの場所（左右, 前後, 高さ, 花の半径, 色の番号）。茎と花びらの両方のモデルで使う。"""
    rng = np.random.default_rng([STAGE_SEED, FLOWER_SEED])
    spots = []
    for index in range(16):
        angle = float(rng.uniform(0.0, TAU))
        distance = 0.85 * math.sqrt(float(rng.uniform(0.02, 1.0)))
        spots.append((distance * math.cos(angle), distance * math.sin(angle), float(rng.uniform(0.18, 0.48)),
                      float(rng.uniform(0.075, 0.115)), index % len(FLOWER_COLORS)))
    return spots


def build_flowers(seed):
    """花の株（直径 約 1.9）の、葉と茎。花びらは stage_flowers_glow。"""
    p = Parts("stage_flowers")
    rng = np.random.default_rng([STAGE_SEED, FLOWER_SEED, 1])
    for index in range(6):
        # 平たい葉のかたまりを、真ん中と、そのまわりに
        angle = TAU * index / 5.0
        distance = 0.0 if index == 5 else 0.52
        p.ball((distance * math.cos(angle), distance * math.sin(angle), 0.09), (0.44, 0.44, 0.15),
               shade(LEAF, float(rng.uniform(0.8, 1.15))), 8, 4)
    for x, y, height, _, _ in flower_spots():
        p.rod((x, y, 0.05), (x, y, height), 0.014, shade(LEAF, 0.8), 4)
    return p.finish()


def build_flowers_glow(seed):
    """花の株の、花びら（エンジンが、ほんのり光らせる）。stage_flowers と同じ原点。"""
    p = Parts("stage_flowers_glow")
    for x, y, height, radius, color in flower_spots():
        p.ball((x, y, height), (radius, radius, radius * 0.7), FLOWER_COLORS[color], 6, 4)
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
    # ツタ（2つの面に垂れ下がる）と、根元に崩れ落ちた石
    rng = np.random.default_rng([seed[0], seed[1], 17])
    for index in range(2):
        turn = mm.rotation(0, 0, index * 90 + 45)
        top = np.array((0.30, 0.70, 3.0)) @ turn.T
        add_ivy(p, top, np.array((0.45, 0.72, 0.6)) @ turn.T, rng, 0.10, 6)
    add_rubble(p, (0.9, -0.9, 0.0), 0.5, 5, rng, 0.35)
    return p.finish()


def build_archway(seed):
    """アーチが3つ並んだ、崩れた石の壁（幅 約 9.3・高さ 約 6）。"""
    p = Parts("stage_archway")
    rng = np.random.default_rng([seed[0], seed[1], 3])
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
    # ツタ：壁の上から、柱とアーチの表と裏に垂れ下がる。根元に、崩れ落ちた石
    for x in pier_x:
        for side in (-1, 1):
            hang = float(rng.uniform(2.0, 4.6))
            add_ivy(p, (x + float(rng.uniform(-0.3, 0.3)), side * 0.44, 5.1), (x + float(rng.uniform(-0.4, 0.4)), side * 0.50, 5.1 - hang), rng, 0.10, 6)
    for left, right in zip(pier_x[:-1], pier_x[1:]):
        middle = (left + right) / 2.0
        add_ivy(p, (middle, -0.42, 4.9), (middle + 0.2, -0.46, 3.6), rng, 0.08, 4)
    add_rubble(p, (-4.6, 0.6, 0.0), 0.7, 5, rng)
    add_rubble(p, (2.8, -0.7, 0.0), 0.6, 4, rng)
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


# 石段：段の数・1段の奥行き・1段の高さ・幅
STAIR_STEP_COUNT = 8
STAIR_STEP_DEPTH = 0.5
STAIR_STEP_DROP = 0.2
STAIR_WIDTH = 3.2


def build_stairs(seed):
    """下りの石段（幅 3.2・長さ 4・下りる高さ 1.6）。原点が上の端の真ん中で、前（+Y）へ下りていく。"""
    p = Parts("stage_stairs")
    # 上の踊り場。広場の床と重なってちらつかないよう、ほんの少し低くする
    p.box((0, -0.4, -0.13), (STAIR_WIDTH + 0.6, 0.8, 0.20), STONE_LIGHT)
    side_x = STAIR_WIDTH / 2.0 + 0.15
    for index in range(STAIR_STEP_COUNT):
        top = -STAIR_STEP_DROP * (index + 1)
        y = STAIR_STEP_DEPTH * (index + 0.5)
        p.box((0, y, top - 0.6), (STAIR_WIDTH, STAIR_STEP_DEPTH, 1.2), shade(STONE, 0.92 + 0.08 * (index % 2)))
        # 両わきの低い壁（段といっしょに下がっていく）
        for side in (-1, 1):
            p.box((side * side_x, y, top - 0.3), (0.30, STAIR_STEP_DEPTH, 1.8), shade(STONE_DARK, 0.95 + 0.07 * (index % 2)))
    length = STAIR_STEP_DEPTH * STAIR_STEP_COUNT
    bottom = -STAIR_STEP_DROP * STAIR_STEP_COUNT
    for side in (-1, 1):
        # 下の端の柱と、段を下から支える柱
        p.box((side * side_x, length + 0.2, bottom + 0.45), (0.46, 0.46, 1.5), STONE)
        p.lathe((side * side_x, length + 0.2, bottom + 1.2), [(0, 0), (0.30, 0), (0, 0.36)], STONE_DARK, 4, rotation=mm.rotation(0, 0, 45))
        p.box((side * 1.0, length - 0.7, bottom - 4.0), (0.7, 0.9, 7.0), shade(STONE_DARK, 0.85))
    return p.finish()


def build_gatepost(seed):
    """門の柱（0.62m 角・高さ 約 2.2）。てっぺんに、小さな灯りの箱と、とがった屋根。灯りは stage_gatepost_glow。"""
    p = Parts("stage_gatepost")
    p.box((0, 0, 0.11), (0.80, 0.80, 0.22), STONE_DARK)
    for index in range(3):
        p.box((0, 0, 0.42 + index * 0.40), (0.62 - 0.01 * index, 0.62 - 0.01 * index, 0.39), shade(STONE, 0.93 + 0.07 * (index % 2)))
    p.box((0, 0, 1.47), (0.76, 0.76, 0.10), STONE_LIGHT)
    for x in (-0.17, 0.17):
        for y in (-0.17, 0.17):
            p.box((x, y, 1.69), (0.07, 0.07, 0.34), IRON)
    p.lathe((0, 0, 1.86), [(0, 0), (0.34, 0), (0.10, 0.22), (0, 0.40)], STONE_DARK, 4, rotation=mm.rotation(0, 0, 45))
    return p.finish()


def build_gatepost_glow(seed):
    """門の柱のてっぺんの灯り。stage_gatepost と同じ原点。"""
    p = Parts("stage_gatepost_glow")
    p.box((0, 0, 1.69), (0.26, 0.26, 0.30), LAMP)
    return p.finish()


def build_pedestal(seed):
    """水晶を浮かべる石の台（高さ 1.1）。上に金の輪。水晶そのものは、エンジンが上に浮かべる。"""
    p = Parts("stage_pedestal")
    p.lathe((0, 0, 0), [(0, 0), (1.15, 0), (1.15, 0.18), (0.92, 0.18), (0.92, 0.36), (0.60, 0.44), (0.52, 0.88),
                        (0.70, 0.96), (0.70, 1.10), (0, 1.10)], STONE, 10)
    ring(p, (0, 0, 1.11), 0.56, 0.035, GOLD, n=24)
    return p.finish()


def build_gazebo(seed):
    """丸い屋根のあずまや（直径 約 5.8・高さ 約 6.1）。6本の柱。真ん中の台に、灯り（stage_gazebo_glow）を置く。"""
    p = Parts("stage_gazebo")
    p.lathe((0, 0, 0), [(0, 0), (2.9, 0), (2.9, 0.18), (2.6, 0.18), (2.6, 0.38), (0, 0.38)], STONE, 12)
    for index in range(6):
        angle = TAU * (index + 0.5) / 6.0
        x, y = 2.15 * math.cos(angle), 2.15 * math.sin(angle)
        turn = mm.rotation(0, 0, math.degrees(angle))
        p.box((x, y, 0.50), (0.46, 0.46, 0.24), STONE_DARK, turn)
        p.rod((x, y, 0.62), (x, y, 3.25), 0.17, STONE_LIGHT, 10, 0.14)
        p.box((x, y, 3.33), (0.44, 0.44, 0.16), STONE_DARK, turn)
    # 柱の上の輪
    p.lathe((0, 0, 0), [(1.85, 3.41), (2.55, 3.41), (2.55, 3.75), (1.85, 3.75), (1.85, 3.41)], STONE, 24)
    # 丸屋根（下から見上げても中が抜けて見えないよう、天井を付ける）と、てっぺんの飾り
    dome = [(0, 3.74), (2.62, 3.74), (2.62, 3.80)]
    dome += [(2.5 * math.cos(t), 3.80 + 1.55 * math.sin(t)) for t in np.linspace(0.15, math.pi / 2.0, 7)[:-1]]
    dome += [(0, 5.35)]
    p.lathe((0, 0, 0), dome, DOME, 24)
    p.lathe((0, 0, 5.33), [(0, 0), (0.14, 0), (0.05, 0.30), (0.10, 0.42), (0, 0.78)], GOLD, 8)
    # 真ん中の、灯りを置く台
    p.lathe((0, 0, 0.38), [(0, 0), (0.42, 0), (0.30, 0.12), (0.22, 0.70), (0.34, 0.80), (0, 0.80)], STONE_DARK, 10)
    return p.finish()


def build_gazebo_glow(seed):
    """あずまやの中の灯り（光る玉）。stage_gazebo と同じ原点。"""
    p = Parts("stage_gazebo_glow")
    p.ball((0, 0, 1.50), 0.30, LAMP, 12, 6)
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


# 作るものの一覧（名前, 作る関数）。岩は、この並び順の番号を乱数の種に使うので、途中に足すと岩の形が変わる（足すときは後ろへ）
STAGE_BUILDERS = [
    ("stage_plaza", build_plaza),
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
    ("stage_garden", build_garden),
    ("stage_stairs", build_stairs),
    ("stage_gatepost", build_gatepost),
    ("stage_gatepost_glow", build_gatepost_glow),
    ("stage_pedestal", build_pedestal),
    ("stage_flowers", build_flowers),
    ("stage_flowers_glow", build_flowers_glow),
    ("stage_gazebo", build_gazebo),
    ("stage_gazebo_glow", build_gazebo_glow),
    ("stage_pine_tall", build_pine_tall),
    ("stage_ruin", build_ruin),
    ("stage_rubble", build_rubble),
    ("stage_crystal_big", build_crystal_big),
    ("stage_crystal_base", build_crystal_base),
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
        mm.export_fbx(obj.data, os.path.join(mm.MODEL_SOURCE_DIR, name + ".fbx"))
        low = mm.get_positions(obj.data).min(axis=0)
        high = mm.get_positions(obj.data).max(axis=0)
        # 大きさは、エンジンの座標（x, 高さ, 前後）の順で出す
        print(f"[build] {name}: {len(obj.data.loop_triangles)} triangles in {time.time() - start:.1f} s  "
              f"min ({low[0]:+.2f}, {low[2]:+.2f}, {low[1]:+.2f})  max ({high[0]:+.2f}, {high[2]:+.2f}, {high[1]:+.2f})")


if __name__ == "__main__":
    main()
