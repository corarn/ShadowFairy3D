# -*- coding: utf-8 -*-
"""ShadowFairy3D で使う3Dモデルを全部作って、FBX（assets/models_src）に書き出す。

FBX をゲームで読める形（assets/models の .gmdl）にするのは、tools/convert_models.ps1（中で tools/modelconverter）。

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/make_models.py
    blender -b -P tools/blender/make_models.py -- --only pillar,wall_cap     … 一部だけ作り直す
    blender -b -P tools/blender/make_models.py -- --only cat                 … 猫の部品（cat_ で始まるもの）を全部作り直す
    blender -b -P tools/blender/make_models.py -- --preview                  … 確認用の画像も出す（captures/models/）

形の作り方:
    1. 形を「距離の式」で書く。空間のどの点についても「表面までの距離（中はマイナス）」を返す関数を作る。
       球・箱・円すいなどの式を、なめらかにつなぐ（smooth_union）と、継ぎ目のない一体の形になる。
    2. 空間を細かい格子に区切って距離を調べ、プラスとマイナスの境目に面を張る（surface_nets）。
    3. Blender の機能で三角形を減らし（Decimate）、法線を計算する。
    4. FBX に書く（export_fbx）。エンジン用の座標（左手系・Y が上）には、FBX の書き出しとコンバーターで直す。
       export_sfm（前の形式 .sfm に書く）は、控室のスクリプト（make_lobby.py）が使うので残してある。

乱数の種は固定してあるので、何度実行しても同じファイルができる。
"""
import math
import os
import struct
import sys
import time

import bmesh
import bpy
import numpy as np
from mathutils import Euler, Vector

# ---------- 設定 ----------

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_DIR = os.path.normpath(os.path.join(SCRIPT_DIR, "..", ".."))
MODEL_DIR = os.path.join(PROJECT_DIR, "assets", "models")
# 元データ（FBX）の置き場所。tools/convert_models.ps1 が、ここの FBX を assets/models の .gmdl にする
MODEL_SOURCE_DIR = os.path.join(PROJECT_DIR, "assets", "models_src")
PREVIEW_DIR = os.path.join(PROJECT_DIR, "captures", "models")

# モデルの名前 → 置き場所のフォルダ（assets/models_src と assets/models を、同じ形のフォルダに分けてある）。
# 上から順に見て、名前の先頭が合った最初の行を使う。新しいモデルを足したら、ここにも足す（合う行が無いと、エラーで止まる）。
# ゲームの側（src/scene/*.cpp の ModelLoader::Load）にも、同じフォルダの名前を書いてある。変えるときは両方を合わせる。
# 控室（lobby_*.sfm）は、作り直しが済むまで分けない（make_lobby.py が MODEL_DIR の直下に書く）。
MODEL_FOLDERS = (
    ("cat_", "cat"),                            # 猫（プレイヤーの 2 体）
    ("fusion_", "fused_cat"),                   # 合体した猫
    ("slime", "enemy/slime"),                   # スライム（Basic）。体だけ、前からの名前 slime のまま
    ("enemy_basic_", "enemy/slime"),
    ("enemy_tank_", "enemy/tank"),              # よろいの敵
    ("enemy_ranged_", "enemy/ranged"),          # 弾を撃つ敵
    ("enemy_turret_", "enemy/turret"),          # 固定砲台
    ("rat_", "boss"),                           # ボス「おおネズミ王」
    ("cheese", "boss"),                         # ボスが投げるチーズ
    ("shard", "item"),                          # 合体のかけら
    ("stage_plaza", "stage/ground"),            # 舞台の地面（崖・庭・浮き島・橋・石段）
    ("stage_garden", "stage/ground"),
    ("stage_island_", "stage/ground"),
    ("stage_bridge", "stage/ground"),
    ("stage_stairs", "stage/ground"),
    ("stage_pine", "stage/plant"),              # 舞台の草木（松・花）
    ("stage_flowers", "stage/plant"),
    ("stage_crystal_", "stage/crystal"),        # 舞台の大きな水晶と台
    ("stage_pedestal", "stage/crystal"),
    ("stage_", "stage/building"),               # 舞台の建物・石の物（上のどれでもない stage_ は、ここ）
    ("pillar", "test"),                         # 今のゲームでは使っていない、前の確認用の画面の物
    ("brazier", "test"),
    ("rubble_", "test"),
    ("broken_column", "test"),
    ("wall_cap", "test"),
)


def model_folder(name):
    """モデルの名前から、置き場所のフォルダ（例: "enemy/tank"）を返す。"""
    for prefix, folder in MODEL_FOLDERS:
        if name.startswith(prefix):
            return folder
    raise RuntimeError(f"{name}: no folder in MODEL_FOLDERS (add a row for the new model)")


def model_source_path(name):
    """モデルの名前から、FBX を書く場所（assets/models_src/<フォルダ>/<名前>.fbx）を返す。"""
    return os.path.join(MODEL_SOURCE_DIR, *model_folder(name).split("/"), name + ".fbx")

# 乱数の種。ここを変えると、欠け方や石の形が変わる
RANDOM_SEED = 20261113

# 1モデルあたりの三角形の上限（エンジン側の決まり）
MAX_TRIANGLE_COUNT = 30000

# .sfm の先頭に書く目印。ModelLoader.cpp の MAGIC と同じにすること
SFM_MAGIC = b"SFM1"

# 格子を一度に調べる点の数（メモリを使いすぎないように小分けにする）
CHUNK_POINT_COUNT = 400000

# まず粗い格子で「表面の近くかどうか」を調べる。その粗さ（細かい格子の何個ぶんか）
COARSE_FACTOR = 4

FLOAT = np.float32


# ---------- ノイズ（でたらめだが、なめらかに変わる値） ----------

class Noise3D:
    """場所を入れると -0.5～0.5 の値が返る。近い場所は近い値になるので、自然なでこぼこを作れる。"""

    LATTICE_SIZE = 64

    def __init__(self, seed):
        rng = np.random.default_rng(seed)
        size = self.LATTICE_SIZE
        self.lattice = rng.random((size, size, size)).astype(FLOAT)
        self.offsets = (rng.random((8, 3)) * 37.0).astype(FLOAT)

    def value(self, points):
        """格子点に置いた乱数を、なめらかに補間して返す（0～1）。"""
        size = self.LATTICE_SIZE
        base = np.floor(points)
        t = (points - base).astype(FLOAT)
        t = t * t * (3.0 - 2.0 * t)
        index0 = base.astype(np.int64) % size
        index1 = (index0 + 1) % size
        x0, y0, z0 = index0[:, 0], index0[:, 1], index0[:, 2]
        x1, y1, z1 = index1[:, 0], index1[:, 1], index1[:, 2]
        tx, ty, tz = t[:, 0], t[:, 1], t[:, 2]
        lattice = self.lattice
        c00 = lattice[x0, y0, z0] * (1.0 - tx) + lattice[x1, y0, z0] * tx
        c10 = lattice[x0, y1, z0] * (1.0 - tx) + lattice[x1, y1, z0] * tx
        c01 = lattice[x0, y0, z1] * (1.0 - tx) + lattice[x1, y0, z1] * tx
        c11 = lattice[x0, y1, z1] * (1.0 - tx) + lattice[x1, y1, z1] * tx
        return (c00 * (1.0 - ty) + c10 * ty) * (1.0 - tz) + (c01 * (1.0 - ty) + c11 * ty) * tz

    def fbm(self, points, frequency, octaves=4):
        """細かさの違うノイズを重ねる。frequency は 1m あたりの繰り返しの回数。"""
        total = np.zeros(len(points), dtype=FLOAT)
        amplitude = 0.5
        amplitude_sum = 0.0
        for octave in range(octaves):
            total += amplitude * self.value(points * frequency + self.offsets[octave])
            amplitude_sum += amplitude
            amplitude *= 0.5
            frequency *= 2.03
        return total / amplitude_sum - 0.5


# ---------- 距離の式の部品 ----------
# どの関数も points（N×3 の配列）を受け取り、N 個の距離を返す。中はマイナス、外はプラス。

def vec(x, y, z):
    return np.array([x, y, z], dtype=FLOAT)


def length(vectors):
    return np.sqrt(np.einsum("ij,ij->i", vectors, vectors))


def normalized(vector):
    vector = np.asarray(vector, dtype=FLOAT)
    return vector / np.linalg.norm(vector)


def rotation(x_deg, y_deg, z_deg):
    """回転行列。列が「回した後の軸」になる。"""
    matrix = Euler((math.radians(x_deg), math.radians(y_deg), math.radians(z_deg)), "XYZ").to_matrix()
    return np.array(matrix, dtype=FLOAT)


def to_local(points, center, rotation_matrix=None):
    """点を、部品の中心と向きを基準にした座標へ直す。"""
    local = points - np.asarray(center, dtype=FLOAT)
    if rotation_matrix is not None:
        local = local @ rotation_matrix
    return local


def smooth_union(a, b, blend):
    """2つの形をなめらかにつなぐ。blend はつなぎ目の丸みの大きさ（m）。"""
    h = np.clip(0.5 + 0.5 * (b - a) / blend, 0.0, 1.0)
    return b + (a - b) * h - blend * h * (1.0 - h)


def smooth_intersect(a, b, blend):
    """2つの形の重なった所だけを残す。角は blend の大きさで丸くなる。"""
    return -smooth_union(-a, -b, blend)


def smooth_subtract(a, b, blend):
    """a から b の形をけずり取る。"""
    return smooth_intersect(a, -b, blend)


def smoothstep(edge0, edge1, x):
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def sd_sphere(points, center, radius):
    return length(points - np.asarray(center, dtype=FLOAT)) - radius


def sd_ellipsoid(local, radii):
    """つぶれた球。local は to_local で直した座標。"""
    radii = np.asarray(radii, dtype=FLOAT)
    k0 = length(local / radii)
    k1 = length(local / (radii * radii))
    return k0 * (k0 - 1.0) / np.maximum(k1, 1e-6)


def sd_box(local, half_size, corner_radius=0.0):
    """角を丸めた箱。half_size は中心から面までの距離。"""
    q = np.abs(local) - (np.asarray(half_size, dtype=FLOAT) - corner_radius)
    outside = length(np.maximum(q, 0.0))
    inside = np.minimum(np.max(q, axis=1), 0.0)
    return outside + inside - corner_radius


def sd_cylinder(local, radius, half_height, corner_radius=0.0):
    """ローカルの Z 軸に沿って立つ円柱。"""
    radial = np.sqrt(local[:, 0] ** 2 + local[:, 1] ** 2) - (radius - corner_radius)
    axial = np.abs(local[:, 2]) - (half_height - corner_radius)
    outside = np.sqrt(np.maximum(radial, 0.0) ** 2 + np.maximum(axial, 0.0) ** 2)
    inside = np.minimum(np.maximum(radial, axial), 0.0)
    return outside + inside - corner_radius


def sd_round_cone(points, start, end, radius_start, radius_end):
    """両端の太さが違う、先の丸い棒（足・しっぽ・首に使う）。"""
    start = np.asarray(start, dtype=FLOAT)
    end = np.asarray(end, dtype=FLOAT)
    axis = end - start
    axis_length2 = float(axis @ axis)
    radius_diff = radius_start - radius_end
    a2 = axis_length2 - radius_diff * radius_diff
    inverse_length2 = 1.0 / axis_length2

    offset = points - start
    y = offset @ axis
    z = y - axis_length2
    side = offset * axis_length2 - np.outer(y, axis)
    x2 = np.einsum("ij,ij->i", side, side)
    y2 = y * y * axis_length2
    z2 = z * z * axis_length2
    k = math.copysign(1.0, radius_diff) * radius_diff * radius_diff * x2

    near_end = np.sqrt(x2 + z2) * inverse_length2 - radius_end
    near_start = np.sqrt(x2 + y2) * inverse_length2 - radius_start
    middle = (np.sqrt(x2 * a2 * inverse_length2) + y * radius_diff) * inverse_length2 - radius_start
    return np.where(np.sign(z) * a2 * z2 > k, near_end, np.where(np.sign(y) * a2 * y2 < k, near_start, middle))


def sd_chain(points, joints, radii, blend):
    """関節の位置を順につないだ、ひと続きの棒。"""
    distance = None
    for i in range(len(joints) - 1):
        segment = sd_round_cone(points, joints[i], joints[i + 1], radii[i], radii[i + 1])
        distance = segment if distance is None else smooth_union(distance, segment, blend)
    return distance


def sd_polygon(points2d, corners):
    """平面の多角形までの距離。corners は角の座標（M×2）。"""
    corners = np.asarray(corners, dtype=FLOAT)
    px = points2d[:, 0]
    py = points2d[:, 1]
    distance2 = np.full(len(points2d), np.inf, dtype=FLOAT)
    sign = np.ones(len(points2d), dtype=FLOAT)
    count = len(corners)
    for i in range(count):
        j = (i - 1) % count
        ex = corners[j, 0] - corners[i, 0]
        ey = corners[j, 1] - corners[i, 1]
        wx = px - corners[i, 0]
        wy = py - corners[i, 1]
        t = np.clip((wx * ex + wy * ey) / (ex * ex + ey * ey), 0.0, 1.0)
        bx = wx - ex * t
        by = wy - ey * t
        distance2 = np.minimum(distance2, bx * bx + by * by)
        # 点から横へ線を引いて、辺を何回またぐかで中か外かを決める
        c0 = py >= corners[i, 1]
        c1 = py < corners[j, 1]
        c2 = ex * wy > ey * wx
        crossing = (c0 & c1 & c2) | (~c0 & ~c1 & ~c2)
        sign = np.where(crossing, -sign, sign)
    return sign * np.sqrt(distance2)


def sd_revolve(local, profile):
    """断面（半径, 高さ）の多角形を、Z 軸のまわりに1周させた形（つぼ・柱頭など）。"""
    radius = np.sqrt(local[:, 0] ** 2 + local[:, 1] ** 2)
    return sd_polygon(np.stack([radius, local[:, 2]], axis=1), profile)


def spline_points(control_points, segment_count):
    """制御点をなめらかに通る曲線（Catmull-Rom）の上の点を返す。"""
    control = np.asarray(control_points, dtype=FLOAT)
    padded = np.vstack([control[0] * 2 - control[1], control, control[-1] * 2 - control[-2]])
    result = []
    span_count = len(control) - 1
    for step in range(segment_count + 1):
        u = step / segment_count * span_count
        span = min(int(u), span_count - 1)
        t = u - span
        p0, p1, p2, p3 = padded[span], padded[span + 1], padded[span + 2], padded[span + 3]
        point = 0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t
                       + (-p0 + 3 * p1 - 3 * p2 + p3) * t * t * t)
        result.append(point.astype(FLOAT))
    return result


def edge_chip(edge_point, outward, reach, depth):
    """石の角の欠けを1つ決める。

    edge_point = 欠けさせたい角の位置、outward = 角から石の外へ向かう向き、
    depth = 角からどれだけ深く欠けるか、reach = 欠けが広がる範囲の半径。
    """
    return {"point": np.asarray(edge_point, dtype=FLOAT), "normal": normalized(outward), "depth": depth, "reach": reach}


def chip_distance(points, chip, rough_noise):
    """欠けの形（これを本体からけずり取る）。

    石の欠けは、角を斜めの平面でそぎ落とした形になる（球でくり抜くと、弾の跡のような丸い穴に見えてしまう）。
    面はノイズ（rough_noise。chip_noise で作る）でゆがめて、割れた感じにする。
    """
    offset = points - chip["point"]
    distance = length(offset)
    # 欠けの中心でいちばん深く、reach だけ離れると深さ 0 になる（まっすぐな辺でも、欠けが途中で自然に消える）
    depth = chip["depth"] * (1.0 - (distance / chip["reach"]) ** 2)
    plane = -(offset @ chip["normal"] + depth) + rough_noise * chip["depth"] * 1.6
    return np.maximum(plane, distance - chip["reach"] * 1.3)


def chip_noise(points, noise):
    """欠けの面をゆがめるノイズ。全部の欠けで同じものを使い回す（欠けごとに計算すると遅い）。"""
    return noise.fbm(points, 7.0, 3)


def apply_chips(distance, points, chips, rough_noise, blend=0.006):
    """石1つぶんの距離から、その石の欠けをまとめてけずり取る。"""
    for chip in chips:
        distance = smooth_subtract(distance, chip_distance(points, chip, rough_noise), blend)
    return distance


def weathering(points, noise, strength=1.0):
    """風化。表面をゆるやかにゆがませる（プラスは「けずれる」方向）。

    細かいざらつきや小さな穴は形には入れない。エンジン側の石の模様が受け持つので、
    ここで入れると三角形を減らしたときに面がでこぼこに割れて見えるだけになる。
    """
    large = noise.fbm(points, 2.3, 3) * 0.020
    medium = noise.fbm(points + 5.0, 6.5, 2) * 0.006
    return (large + medium) * strength


# ---------- 距離の式 → 三角形 ----------

def evaluate_in_chunks(distance_function, points):
    result = np.empty(len(points), dtype=FLOAT)
    for start in range(0, len(points), CHUNK_POINT_COUNT):
        end = start + CHUNK_POINT_COUNT
        result[start:end] = distance_function(points[start:end])
    return result


def sample_distance_grid(distance_function, bounds_min, bounds_max, voxel):
    """箱の中を voxel 間隔の格子に区切り、全部の格子点の距離を調べる。

    全部の点をまじめに計算すると遅いので、まず粗い格子で調べ、
    表面に近い所だけを細かく計算する（遠い所は符号さえ合っていればよい）。
    """
    bounds_min = np.asarray(bounds_min, dtype=FLOAT)
    counts = np.ceil((np.asarray(bounds_max, dtype=FLOAT) - bounds_min) / voxel).astype(int) + 1
    coarse_counts = (counts - 1 + COARSE_FACTOR - 1) // COARSE_FACTOR + 1
    coarse_step = voxel * COARSE_FACTOR

    axes = [bounds_min[d] + np.arange(coarse_counts[d], dtype=FLOAT) * coarse_step for d in range(3)]
    grid = np.stack(np.meshgrid(*axes, indexing="ij"), axis=-1).reshape(-1, 3)
    coarse = evaluate_in_chunks(distance_function, grid).reshape(coarse_counts)

    # 細かい格子点それぞれに、いちばん近い粗い格子点の値を仮に入れる
    nearest = [np.minimum(np.rint(np.arange(counts[d]) / COARSE_FACTOR).astype(int), coarse_counts[d] - 1) for d in range(3)]
    values = coarse[np.ix_(*nearest)].copy()

    # 粗い格子点が表面に近い所だけ、本当の値に入れ直す
    near_band = coarse_step * 1.7
    mask = np.abs(values) < near_band
    index = np.argwhere(mask)
    points = bounds_min + index.astype(FLOAT) * voxel
    values[mask] = evaluate_in_chunks(distance_function, points)
    return values, bounds_min


def surface_nets(values, origin, voxel):
    """格子の距離から面を張る（Surface Nets という方法）。

    格子の辺の両端で符号が変わっていたら、そこを表面が横切っている。
    ・表面が通るマスに頂点を1つ置く（位置は、横切った点の平均）
    ・符号が変わる辺ごとに、その辺を囲む4マスの頂点を四角形でつなぐ
    """
    cell_shape = tuple(n - 1 for n in values.shape)
    crossing_points = []
    quad_cells = []
    for axis in range(3):
        axis1 = (axis + 1) % 3
        axis2 = (axis + 2) % 3
        low = [slice(1, -1)] * 3
        high = [slice(1, -1)] * 3
        low[axis] = slice(0, -1)
        high[axis] = slice(1, None)
        value0 = values[tuple(low)]
        value1 = values[tuple(high)]
        crossing = (value0 < 0.0) != (value1 < 0.0)
        index = np.argwhere(crossing)
        index[:, axis1] += 1
        index[:, axis2] += 1
        f0 = value0[crossing]
        f1 = value1[crossing]

        position = index.astype(FLOAT)
        position[:, axis] += f0 / (f0 - f1)

        # 辺を囲む4マス。辺の向き（axis）のまわりを反時計回りに並べると、面が axis のプラス側を向く
        cells = []
        for offset1, offset2 in ((-1, -1), (0, -1), (0, 0), (-1, 0)):
            cell = index.copy()
            cell[:, axis1] += offset1
            cell[:, axis2] += offset2
            cells.append(np.ravel_multi_index((cell[:, 0], cell[:, 1], cell[:, 2]), cell_shape))
        cells = np.stack(cells, axis=1)

        # 中から外へ向かう向きが axis のマイナス側なら、並びを逆にして面を裏返す
        flip = f0 >= 0.0
        cells[flip] = cells[flip][:, ::-1]
        crossing_points.append(position)
        quad_cells.append(cells)

    position = np.concatenate(crossing_points)
    cells = np.concatenate(quad_cells)
    unique_cells, inverse = np.unique(cells.ravel(), return_inverse=True)
    quads = inverse.reshape(-1, 4)
    counts = np.bincount(inverse, minlength=len(unique_cells)).astype(FLOAT)
    repeated = np.repeat(position, 4, axis=0)
    vertices = np.empty((len(unique_cells), 3), dtype=FLOAT)
    for d in range(3):
        vertices[:, d] = np.bincount(inverse, weights=repeated[:, d], minlength=len(unique_cells)) / counts
    return origin + vertices * voxel, quads


def build_object(name, distance_function, bounds_min, bounds_max, voxel, target_triangles,
                 smooth_iterations=0, sharp_angle_deg=None):
    """距離の式から Blender のオブジェクトを作る。三角形は target_triangles くらいまで減らす。"""
    values, origin = sample_distance_grid(distance_function, bounds_min, bounds_max, voxel)
    vertices, quads = surface_nets(values, origin, voxel)

    raw_mesh = bpy.data.meshes.new(name + "_raw")
    raw_mesh.from_pydata(vertices.tolist(), [], quads.tolist())
    raw_mesh.update()
    obj = bpy.data.objects.new(name, raw_mesh)
    bpy.context.scene.collection.objects.link(obj)

    if smooth_iterations > 0:
        # 格子の段々がうっすら残るのを、ならして消す
        smooth = obj.modifiers.new("smooth", "SMOOTH")
        smooth.factor = 0.5
        smooth.iterations = smooth_iterations
    raw_triangle_count = len(quads) * 2
    if raw_triangle_count > target_triangles:
        # 平らな所の三角形をまとめて、形に効く所だけ細かく残す
        decimate = obj.modifiers.new("decimate", "DECIMATE")
        decimate.decimate_type = "COLLAPSE"
        decimate.ratio = target_triangles / raw_triangle_count
    obj.modifiers.new("triangulate", "TRIANGULATE")

    depsgraph = bpy.context.evaluated_depsgraph_get()
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(depsgraph))
    mesh.name = name
    obj.modifiers.clear()
    obj.data = mesh
    bpy.data.meshes.remove(raw_mesh)

    # なめらかな法線にする。石は、角度の急な辺だけ面を分けてエッジを立てる
    mesh.shade_smooth()
    if sharp_angle_deg is not None:
        mesh.set_sharp_from_angle(angle=math.radians(sharp_angle_deg))
    return obj


def get_positions(mesh):
    positions = np.empty(len(mesh.vertices) * 3, dtype=FLOAT)
    mesh.vertices.foreach_get("co", positions)
    return positions.reshape(-1, 3)


def set_positions(mesh, positions):
    mesh.vertices.foreach_set("co", positions.astype(FLOAT).ravel())
    mesh.update()


def get_vertex_normals(mesh):
    normals = np.empty(len(mesh.vertices) * 3, dtype=FLOAT)
    mesh.vertex_normals.foreach_get("vector", normals)
    return normals.reshape(-1, 3)


def set_colors(mesh, rgb):
    """頂点色を付ける。rgb は N×3（0～1）。a はいつも 1。"""
    attribute = mesh.color_attributes.get("Col")
    if attribute is None:
        attribute = mesh.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
    rgba = np.ones((len(mesh.vertices), 4), dtype=FLOAT)
    rgba[:, :3] = np.clip(rgb, 0.0, 1.0)
    attribute.data.foreach_set("color", rgba.ravel())


def compute_occlusion(distance_function, positions, normals, radii):
    """くぼみの暗さ（0 = 奥まっている、1 = 開けている）。

    面から外へ少し離れた点の「表面までの距離」を調べる。
    開けた所なら離れたぶんだけ距離があるが、くぼみの中では近くに別の面があるので距離が短い。
    """
    total = np.zeros(len(positions), dtype=FLOAT)
    for radius in radii:
        total += np.clip(distance_function(positions + normals * radius) / radius, 0.0, 1.0)
    return total / len(radii)


def center_on_ground(mesh):
    """原点を「接地面の中心」に合わせる（左右・前後は真ん中、いちばん下が高さ 0）。"""
    positions = get_positions(mesh)
    low = positions.min(axis=0)
    high = positions.max(axis=0)
    positions[:, 0] -= (low[0] + high[0]) / 2.0
    positions[:, 1] -= (low[1] + high[1]) / 2.0
    positions[:, 2] -= low[2]
    set_positions(mesh, positions)


# ---------- 書き出し ----------

def export_sfm(mesh, path):
    """Blender のメッシュを .sfm に書き出す。

    ファイルの中身（リトルエンディアン）:
        4バイト "SFM1" / uint32 頂点数 / uint32 インデックス数
        頂点 = 位置 float×3、法線 float×3、UV float×2、色 float×4（48バイト）
        インデックス = uint32（三角形リスト）
    """
    mesh.calc_loop_triangles()
    triangle_count = len(mesh.loop_triangles)
    triangle_loops = np.empty(triangle_count * 3, dtype=np.int32)
    mesh.loop_triangles.foreach_get("loops", triangle_loops)
    loop_vertices = np.empty(len(mesh.loops), dtype=np.int32)
    mesh.loops.foreach_get("vertex_index", loop_vertices)
    corner_normals = np.empty(len(mesh.loops) * 3, dtype=FLOAT)
    mesh.corner_normals.foreach_get("vector", corner_normals)
    corner_normals = corner_normals.reshape(-1, 3)
    positions = get_positions(mesh)

    colors = np.ones((len(mesh.vertices), 4), dtype=FLOAT)
    attribute = mesh.color_attributes.get("Col")
    if attribute is not None:
        flat = np.empty(len(mesh.vertices) * 4, dtype=FLOAT)
        attribute.data.foreach_get("color", flat)
        colors = flat.reshape(-1, 4)

    # 三角形の頂点の順番を逆にする。
    # 下の座標変換（Y と Z の入れ替え）は鏡に映すのと同じで、面の裏表がひっくり返るため
    triangle_loops = triangle_loops.reshape(-1, 3)[:, ::-1].ravel()
    vertex_of_corner = loop_vertices[triangle_loops]

    # Blender（右手系・Z が上・前が +Y）→ エンジン（左手系・Y が上・前が +Z）: (x, y, z) = (x, z, y)
    corner_position = positions[vertex_of_corner][:, [0, 2, 1]]
    corner_normal = corner_normals[triangle_loops][:, [0, 2, 1]]
    corner_color = colors[vertex_of_corner]
    corner_color[:, 3] = 1.0

    # UV は、面がいちばん向いている軸の方向から貼ったときの座標（m 単位）。
    # 今の材質は UV を使わないが、0 のままだと後で使うときに困るので入れておく
    dominant = np.argmax(np.abs(corner_normal), axis=1)
    u_axis = np.array([2, 0, 0])[dominant]
    v_axis = np.array([1, 2, 1])[dominant]
    rows = np.arange(len(corner_position))
    corner_uv = np.stack([corner_position[rows, u_axis], corner_position[rows, v_axis]], axis=1)

    corners = np.hstack([corner_position, corner_normal, corner_uv, corner_color]).astype(FLOAT)

    # 同じ内容の頂点を1つにまとめる。使われる順に並べると GPU が読みやすい
    _, first_index, inverse = np.unique(np.round(corners, 5), axis=0, return_index=True, return_inverse=True)
    inverse = inverse.ravel()
    order = np.argsort(first_index)
    rank = np.empty(len(order), dtype=np.uint32)
    rank[order] = np.arange(len(order), dtype=np.uint32)
    vertices = corners[first_index[order]]
    indices = rank[inverse].astype(np.uint32)

    # 確認: エンジンでは「時計回りが表」。左手系では (b-a)×(c-a) が外を向いていれば時計回り
    a = vertices[indices[0::3], 0:3]
    b = vertices[indices[1::3], 0:3]
    c = vertices[indices[2::3], 0:3]
    face_normal = np.cross(b - a, c - a)
    average_normal = vertices[indices[0::3], 3:6] + vertices[indices[1::3], 3:6] + vertices[indices[2::3], 3:6]
    front_ratio = float(np.mean(np.einsum("ij,ij->i", face_normal, average_normal) > 0.0))
    # 薄い形のふちでは法線の平均があてにならないので、少しの食い違いは許す（裏返っていれば 0 に近くなる）
    if front_ratio < 0.95:
        raise RuntimeError(f"{os.path.basename(path)}: winding check failed ({front_ratio:.3f})")
    if triangle_count > MAX_TRIANGLE_COUNT:
        raise RuntimeError(f"{os.path.basename(path)}: too many triangles ({triangle_count})")

    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as file:
        file.write(SFM_MAGIC)
        file.write(struct.pack("<II", len(vertices), len(indices)))
        file.write(vertices.astype("<f4").tobytes())
        file.write(indices.astype("<u4").tobytes())

    low = vertices[:, 0:3].min(axis=0)
    high = vertices[:, 0:3].max(axis=0)
    print(f"[export] {os.path.basename(path):20s} triangles {triangle_count:6d}  vertices {len(vertices):6d}  "
          f"min ({low[0]:+.3f}, {low[1]:+.3f}, {low[2]:+.3f})  max ({high[0]:+.3f}, {high[1]:+.3f}, {high[2]:+.3f})")


def planar_uvs(engine_positions, engine_normals):
    """面がいちばん向いている軸の方向から貼ったときの UV（m 単位）。export_sfm と同じ式。

    座標はエンジンのもの（Y が上）で計算する。今の材質は UV を使わないが、0 のままだと後で使うときに困るので入れておく。
    """
    dominant = np.argmax(np.abs(engine_normals), axis=1)
    u_axis = np.array([2, 0, 0])[dominant]
    v_axis = np.array([1, 2, 1])[dominant]
    rows = np.arange(len(engine_positions))
    return np.stack([engine_positions[rows, u_axis], engine_positions[rows, v_axis]], axis=1).astype(FLOAT)


def write_fbx(name, positions, triangles, corner_normals, corner_colors, corner_uvs, path):
    """三角形だけのメッシュを作って、FBX に書き出す（Blender の座標で渡す）。

    positions       頂点の位置 N×3（Blender の座標: X = 左右、Y = 前、Z = 上、m）
    triangles       三角形 T×3（頂点の番号。Blender の向き = 反時計回りが表）
    corner_normals  角ごとの法線 (T×3)×3（三角形の順・角の順）
    corner_colors   角ごとの色 (T×3)×4（線形の値。a は部位のマスク）
    corner_uvs      角ごとの UV (T×3)×2

    書き出しの決まり（tools/modelconverter と組で、ゲームの座標になる）:
      - 軸は「Y が上・-Z が前」に直し、形に焼き込む（bake_space_transform）。FBX の中は (x, z, -y)。
        Maya でそのまま開いても、上が上になる。コンバーターの assimp が Z を反転して、ゲームの (x, z, y) にする
      - 色は "Col" という名前の、角ごとの浮動小数の色。sRGB に変換しない（colors_type='LINEAR'）
      - 法線は、渡した角ごとの法線をそのまま書く（mesh_smooth_type='OFF'）
      - 三角形にしてから書くので、読む側で四角形の分け方が変わって形が変わることがない
    """
    triangles = np.asarray(triangles, dtype=np.int32).reshape(-1, 3)
    corner_count = len(triangles) * 3
    mesh = bpy.data.meshes.new(name)
    mesh.vertices.add(len(positions))
    mesh.vertices.foreach_set("co", np.asarray(positions, dtype=FLOAT).ravel())
    mesh.loops.add(corner_count)
    mesh.loops.foreach_set("vertex_index", triangles.ravel())
    mesh.polygons.add(len(triangles))
    mesh.polygons.foreach_set("loop_start", np.arange(0, corner_count, 3, dtype=np.int32))
    mesh.polygons.foreach_set("loop_total", np.full(len(triangles), 3, dtype=np.int32))
    mesh.update(calc_edges=True)
    # validate() は使わない（面積 0 の三角形などを消して、三角形の数が変わってしまうため）。代わりに数だけ確かめる
    if len(mesh.polygons) != len(triangles) or len(mesh.loops) != corner_count:
        raise RuntimeError(f"{name}: mesh lost faces ({len(mesh.polygons)} of {len(triangles)})")

    color = mesh.color_attributes.new("Col", "FLOAT_COLOR", "CORNER")
    color.data.foreach_set("color", np.asarray(corner_colors, dtype=FLOAT).ravel())
    uv_layer = mesh.uv_layers.new(name="UVMap")
    uv_layer.data.foreach_set("uv", np.asarray(corner_uvs, dtype=FLOAT).ravel())
    # 角ごとの法線は、浮動小数の属性 "custom_normal" にそのまま入れる（Blender の「自由な法線」）。
    # normals_split_custom_set は法線を 16 ビットに縮めて持つので、最大 1e-4 ほどずれる。こちらは 1 ビットも変わらない
    normal_attribute = mesh.attributes.new("custom_normal", "FLOAT_VECTOR", "CORNER")
    normal_attribute.data.foreach_set("vector", np.asarray(corner_normals, dtype=FLOAT).ravel())
    mesh.update()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    for other in bpy.context.scene.objects:
        other.select_set(other == obj)
    bpy.context.view_layer.objects.active = obj

    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.export_scene.fbx(
        filepath=path, use_selection=True, object_types={"MESH"},
        axis_forward="-Z", axis_up="Y", bake_space_transform=True,
        apply_unit_scale=True, apply_scale_options="FBX_SCALE_UNITS", global_scale=1.0,
        mesh_smooth_type="OFF", use_mesh_modifiers=False, use_triangles=False, use_tspace=False,
        colors_type="LINEAR", prioritize_active_color=True,
        add_leaf_bones=False, bake_anim=False, use_custom_props=False, path_mode="AUTO", embed_textures=False)

    bpy.data.objects.remove(obj)
    bpy.data.meshes.remove(mesh)
    print(f"[export] {os.path.basename(path):24s} triangles {len(triangles):6d}  vertices {len(positions):6d}")


def export_fbx(mesh, path, keep_alpha=False):
    """Blender のメッシュを、FBX（assets/models_src/<フォルダ>/<名前>.fbx。場所は model_source_path で決める）に書き出す。

    export_sfm と同じ三角形の分け方・同じ法線・同じ色・同じ UV で書くので、コンバーターで .gmdl にすると .sfm と同じ形になる。
    keep_alpha=False のときは、色の a をいつも 1 にする（export_sfm と同じ）。ネズミの部品だけ、a に毛の量を入れて True で呼ぶ。
    """
    mesh.calc_loop_triangles()
    triangle_count = len(mesh.loop_triangles)
    if triangle_count > MAX_TRIANGLE_COUNT:
        raise RuntimeError(f"{os.path.basename(path)}: too many triangles ({triangle_count})")
    triangle_loops = np.empty(triangle_count * 3, dtype=np.int32)
    mesh.loop_triangles.foreach_get("loops", triangle_loops)
    loop_vertices = np.empty(len(mesh.loops), dtype=np.int32)
    mesh.loops.foreach_get("vertex_index", loop_vertices)
    corner_normals = np.empty(len(mesh.loops) * 3, dtype=FLOAT)
    mesh.corner_normals.foreach_get("vector", corner_normals)
    corner_normals = corner_normals.reshape(-1, 3)
    positions = get_positions(mesh)

    colors = np.ones((len(mesh.vertices), 4), dtype=FLOAT)
    attribute = mesh.color_attributes.get("Col")
    if attribute is not None:
        flat = np.empty(len(mesh.vertices) * 4, dtype=FLOAT)
        attribute.data.foreach_get("color", flat)
        colors = flat.reshape(-1, 4)

    vertex_of_corner = loop_vertices[triangle_loops]
    corner_normal = corner_normals[triangle_loops]
    corner_color = colors[vertex_of_corner].copy()
    if not keep_alpha:
        corner_color[:, 3] = 1.0
    # UV はエンジンの座標（Y と Z を入れ替えたもの）で計算する
    corner_uv = planar_uvs(positions[vertex_of_corner][:, [0, 2, 1]], corner_normal[:, [0, 2, 1]])

    name = os.path.splitext(os.path.basename(path))[0]
    write_fbx(name, positions, vertex_of_corner.reshape(-1, 3), corner_normal, corner_color, corner_uv, path)


# ---------- 表面に沿わせる部品のための道具（目・飾りに使う） ----------

def numeric_gradient(distance_function, points, step=0.002):
    """距離がいちばん増える向き（＝表面の外向きの向き）を、少しずらした点の差から求める。"""
    gradient = np.empty_like(points)
    for axis in range(3):
        offset = np.zeros(3, dtype=FLOAT)
        offset[axis] = step
        gradient[:, axis] = distance_function(points + offset) - distance_function(points - offset)
    return gradient / np.maximum(length(gradient), 1e-9)[:, None]


def surface_frame(distance_function, point, up_hint):
    """point の近くの表面に「飾りを貼るための座標」を作る。

    center = 表面の上の点、normal = 外向き、up = 表面に沿った「上」（up_hint に近い向き）、across = 横。
    """
    position = np.asarray(point, dtype=FLOAT)[None, :].copy()
    for _ in range(8):
        # 表面までの距離のぶんだけ、外向きの逆へ動かす。くり返すと表面に乗る
        position = position - numeric_gradient(distance_function, position) * distance_function(position)[:, None]
    normal = numeric_gradient(distance_function, position)[0]
    up = np.asarray(up_hint, dtype=FLOAT)
    up = normalized(up - (up @ normal) * normal)
    return {"center": position[0], "across": np.cross(up, normal), "up": up, "normal": normal}


def frame_coordinates(points, frame):
    offset = points - frame["center"]
    return offset @ frame["across"], offset @ frame["up"], offset @ frame["normal"]


def surface_plate(surface_distance, shape, depth_normal, low, high, blend=0.003):
    """表面に沿った板。平面で見た形が shape、表面からの高さが low～high。

    高さを「表面までの距離」で決めるので、丸い頭や首にもぴったり沿う。
    depth_normal（貼る場所から外向きに測った距離）で、体の反対側まで突き抜けないようにする。
    """
    middle = (low + high) / 2.0
    plate = smooth_intersect(shape, np.abs(surface_distance - middle) - (high - low) / 2.0, blend)
    return np.maximum(plate, np.abs(depth_normal) - 0.07)


def sd_rhombus(a, b, half_width, half_height):
    """ひし形（平面）。"""
    return (np.abs(a) / half_width + np.abs(b) / half_height - 1.0) * (half_width * half_height / math.hypot(half_width, half_height))


def sd_bar(a, b, start, end, radius_start, radius_end):
    """太さが変わる棒（平面）。"""
    ax, ay = a - start[0], b - start[1]
    bx, by = end[0] - start[0], end[1] - start[1]
    t = np.clip((ax * bx + ay * by) / (bx * bx + by * by), 0.0, 1.0)
    return np.sqrt((ax - bx * t) ** 2 + (ay - by * t) ** 2) - (radius_start + (radius_end - radius_start) * t)


# ---------- 葉の形（羽と、胸の飾りに使う） ----------

def make_leaf(root, direction, flat_normal, length, width, half_thickness, curl=0.0, vein_count=0):
    """葉を1枚決める。root = 付け根、direction = 先へ向かう向き、flat_normal = 葉の表が向く向き。

    half_thickness は厚みの半分。格子の間隔より薄いと面が張れずに穴があくので、間隔の 1.3 倍以上にすること。
    curl は先の反り（長さに対する割合。プラスで表の側へ反る）。
    """
    u = normalized(direction)
    w = np.asarray(flat_normal, dtype=FLOAT)
    w = normalized(w - (w @ u) * u)
    v = np.cross(w, u)
    # 輪郭。付け根は丸く、いちばん広い所は付け根寄り、先はとがる
    t = np.linspace(0.0, 1.0, 17)
    half_width = width / 2.0 * np.sin(np.pi * t ** 0.7)
    upper = [(length * t[i], half_width[i]) for i in range(len(t))]
    lower = [(length * t[i], -half_width[i]) for i in range(len(t) - 2, 0, -1)]
    return {"root": np.asarray(root, dtype=FLOAT), "u": u, "v": v, "w": w, "length": length, "width": width,
            "half_thickness": half_thickness, "curl": curl, "vein_count": vein_count, "outline": np.array(upper + lower, dtype=FLOAT),
            "reach": length * 1.15 + 0.03}


def leaf_fields(points, leaf):
    """葉を基準にした座標（a = 付け根から先へ、b = 横、c = 表の向き）と、輪郭までの距離（中がマイナス）。"""
    offset = points - leaf["root"]
    a = offset @ leaf["u"]
    b = offset @ leaf["v"]
    c = offset @ leaf["w"] - leaf["curl"] * (a / leaf["length"]) ** 2 * leaf["length"]
    edge = sd_polygon(np.stack([a, b], axis=1), leaf["outline"])
    return a, b, c, edge


def leaf_veins(a, b, leaf):
    """葉脈の強さ（0～1）。rib = 真ん中の太い筋、side = そこから斜めに出る細い筋。"""
    rib_width = leaf["width"] * 0.05
    rib = np.exp(-(b / rib_width) ** 2)
    if leaf["vein_count"] == 0:
        return rib, np.zeros_like(rib)
    spacing = leaf["length"] / leaf["vein_count"]
    along = (a - np.abs(b) * 1.3) / spacing
    side = np.exp(-(((along % 1.0) - 0.5) * spacing / (rib_width * 0.8)) ** 2)
    return rib, side


def leaf_distance(points, leaf):
    a, b, c, edge = leaf_fields(points, leaf)
    # ふちは薄く、真ん中は少し厚い。葉脈は盛り上げる（色だけだと、三角形を減らしたときに消えてしまう）
    inside = np.clip(-edge / (leaf["width"] * 0.25), 0.0, 1.0)
    rib, side = leaf_veins(a, b, leaf)
    half_thickness = leaf["half_thickness"] * (1.0 + 0.45 * inside + (0.9 * rib + 0.5 * side) * inside)
    return smooth_intersect(edge, np.abs(c) - half_thickness, 0.002)


def leaf_trim_distance(points, leaf, radius, start):
    """葉のふちに沿った細い管（金の縁取り）。start より付け根側には付けない。"""
    a, _, c, edge = leaf_fields(points, leaf)
    tube = np.sqrt(edge * edge + c * c) - radius
    return smooth_intersect(tube, start - a, 0.004)


def leaves_union(points, leaves, single_distance):
    """何枚もの葉をまとめた形。葉から遠い点は計算を省く。"""
    distance = np.full(len(points), 1.0, dtype=FLOAT)
    for leaf in leaves:
        middle = leaf["root"] + leaf["u"] * leaf["length"] * 0.5
        near = np.nonzero(length(points - middle) < leaf["reach"] * 0.62)[0]
        if len(near) > 0:
            distance[near] = np.minimum(distance[near], single_distance(points[near], leaf))
    return distance


def leaf_shade(points, leaves, base_shades=None):
    """葉の頂点色（明暗だけ）。付け根は暗く、葉脈は少し暗い。色そのものはエンジンの材質で決める。"""
    shade = np.ones(len(points), dtype=FLOAT)
    best = np.full(len(points), np.inf, dtype=FLOAT)
    for index, leaf in enumerate(leaves):
        a, b, c, edge = leaf_fields(points, leaf)
        # 頂点がどの葉のものかは、いちばん近い葉で決める
        score = np.maximum(edge, np.abs(c) - leaf["half_thickness"] * 2.5)
        rib, side = leaf_veins(a, b, leaf)
        # 付け根から先へ向かって、だんだん明るくする
        value = (0.38 + 0.62 * smoothstep(0.0, 1.0, a / leaf["length"]) ** 0.8) * (1.0 - 0.45 * rib) * (1.0 - 0.25 * side)
        if base_shades is not None:
            value = value * base_shades[index]
        closer = score < best
        shade = np.where(closer, value, shade)
        best = np.where(closer, score, best)
    return shade


# ---------- 猫 ----------

class CatShape:
    """妖精猫の形。体・目・肌・飾りはどれも同じ形を元にするので、クラスにまとめてある。

    お手本は、頭が大きくてふわふわの子猫（大きな丸い目、額に冠、首に首飾りと葉の飾り）。
    座標は Blender のもの（X = 左右、Y = 前、Z = 上）。単位は m。鼻先からおしりまでが約 0.76。
    """

    # 頭の中心と、上を向かせる角度。顔の部品は「頭を基準にした座標」で書く
    HEAD_CENTER = (0.0, 0.292, 0.112)
    HEAD_PITCH_DEG = 12.0

    # 頭の大きさの倍率。顔の部品の数字はそのままで、頭全体を大きくできる（お手本のような、頭の大きい体つきにする）
    HEAD_SCALE = 1.55

    # 目の中心（頭を基準にした座標。X がプラス側の目のもので、反対側の目は X の符号を逆にする）と半径
    EYE_CENTER = (0.047, 0.099, 0.002)
    EYE_RADIUS = 0.033

    # 鼻（頭を基準にした座標）
    NOSE_CENTER = (0.0, 0.114, -0.033)
    NOSE_RADII = (0.010, 0.006, 0.007)

    # 耳の厚みの半分（頭を基準にした長さ）。厚めにしておくと、遠くから小さく映っても耳が消えない
    EAR_HALF_THICKNESS = 0.011

    # ひげ1本を何個の節に分けるか（多いほど、しなりがなめらか）
    WHISKER_SEGMENT_COUNT = 8

    # 表面のゆるいでこぼこの深さ
    FUR_DEPTH = 0.006

    # 毛のかたまり（もこもこ）どうしを、なめらかにつなぐ丸みの大きさ
    PUFF_BLEND = 0.050

    # 足先のすじの太さ（半径）。浅く見せるため、足先の表面に少しかかるだけの細さにする
    PAW_GROOVE_RADIUS = 0.0040

    # しっぽの芯のまわりに、1周で何個のかたまりを並べるか
    TAIL_PUFFS_PER_RING = 6

    # 房の付け根の暗さ（先は 1.0）と、房の色分けを付ける、房の表面からの距離の上限
    TUFT_ROOT_SHADE = 0.88
    TUFT_SHADE_REACH = 0.010

    # 冠を付ける額の位置（頭を基準にした座標）
    CROWN_CENTER = (0.0, 0.078, 0.070)

    # 首飾りの輪。首を斜めに一周する平面で、CENTER を通り AXIS に垂直
    COLLAR_CENTER = (0.0, 0.140, 0.036)
    COLLAR_AXIS = (0.0, 0.887, 0.461)
    COLLAR_HALF_WIDTH = 0.011
    # 首飾りが届く、輪の中心からの距離の上限（首から離れた所には付けない）
    COLLAR_REACH = 0.21
    # 首飾りの両脇を、肩の上へ後ろ下がりに垂らす量（m）。平らな輪だと、真横から見て「背中から胸へ斜めに通る棒」に見えた。
    # 両脇だけを後ろへずらすと、横から見て、肩に掛かってのど元へ下りる弧になる
    COLLAR_DRAPE = 0.034
    # うなじ側で、首飾りを毛の中へ沈める深さ（m）。背中の上に金の線が出ると、横・後ろから棒の端に見えた
    COLLAR_SINK = 0.018
    # 沈め始める所と、沈め切る所（輪の上での「上向きの割合」。1 がうなじの真上、0 が真横）
    COLLAR_SINK_START = 0.50
    COLLAR_SINK_END = 0.88

    # しっぽの房どうしをつなぐ丸み。体の房（PUFF_BLEND）より小さくして、房の先の切れ込みを輪郭に残す
    # （体と同じ丸みだと房が溶けて、しっぽが太いソーセージに見えた）
    TAIL_PUFF_BLEND = 0.030
    # しっぽの芯の太さ（tail_radii に掛ける倍率）
    TAIL_CORE_SCALE = 0.88
    # しっぽの房の付け根の暗さ。体（TUFT_ROOT_SHADE）より少し暗くして、房が重なっている向きを読ませる
    TAIL_TUFT_ROOT_SHADE = 0.78

    def __init__(self, seed):
        self.noise = Noise3D(seed)
        rng = np.random.default_rng(seed)
        self.head_rotation = rotation(self.HEAD_PITCH_DEG, 0.0, 0.0)

        # しっぽは大きなふさふさ。付け根は細く、先へ向かってふくらみ（いちばん太いのは 6 割の所）、先は丸く閉じる。
        # 後ろへ伸びてから上がり、先だけ少し後ろへ反らせる、ゆるい S 字。少し横へ流して、左右対称にしない。
        # 斜め上から小さく映るゲーム画面では、このしっぽが「猫だ」と分かるいちばんの手がかりになる
        self.tail_joints = spline_points([
            (0.000, -0.215, 0.020), (0.010, -0.330, 0.035), (0.030, -0.445, 0.100),
            (0.048, -0.505, 0.215), (0.050, -0.515, 0.335), (0.036, -0.575, 0.440)], 16)
        along = np.linspace(0.0, 1.0, len(self.tail_joints))
        self.tail_radii = 0.028 + 0.046 * np.sin(np.clip(along, 0.0, 1.0) ** 1.35 * math.pi) ** 0.9 + 0.012 * along

        # 足は短め。関節を上から順に（付け根 → ひじ/ひざ → 手首/かかと → 指の付け根）。左右で少し変えてある。
        # 宙に浮いている猫なので、前足は胸の下へ少し前に垂らし、後ろ足は後ろへ流す。
        # 前足と後ろ足のあいだに腹が見えるすき間を空けると、横・後ろから「4本の足」と読める（前は、ひざとひじがくっついて1つの塊に見えた）
        self.legs = []
        for side, front_shift, hind_shift in ((1.0, 0.012, -0.008), (-1.0, -0.006, 0.010)):
            # 前足は、横から「足」と分かるように少し長く・太くする（子猫の短い足のまま）
            front = [vec(side * 0.064, 0.105, -0.045), vec(side * 0.070, 0.120 + front_shift * 0.3, -0.125),
                     vec(side * 0.068, 0.150 + front_shift, -0.172), vec(side * 0.068, 0.166 + front_shift, -0.208)]
            hind = [vec(side * 0.074, -0.150, -0.045), vec(side * 0.086, -0.118 + hind_shift * 0.5, -0.122),
                    vec(side * 0.082, -0.190 + hind_shift, -0.158), vec(side * 0.082, -0.205 + hind_shift, -0.196)]
            self.legs.append({"joints": front, "radii": [0.064, 0.048, 0.041, 0.037], "paw": front[3] + vec(0.0, 0.008, -0.010),
                              "paw_radii": (0.040, 0.046, 0.032), "paw_rotation": rotation(-60.0, 0.0, 0.0)})
            self.legs.append({"joints": hind, "radii": [0.088, 0.052, 0.036, 0.033], "paw": hind[3] + vec(0.0, 0.010, -0.010),
                              "paw_radii": (0.040, 0.048, 0.032), "paw_rotation": rotation(-50.0, 0.0, 0.0)})

        # 耳。base = 付け根、up = 耳の先へ向かう向き、facing = 耳の穴が向く向き（どれも頭を基準にした座標）
        self.ears = []
        for side, lean in ((1.0, 0.40), (-1.0, 0.36)):
            up = normalized((side * lean, -0.06, 0.94))
            facing = np.array([side * 0.45, 0.89, 0.0], dtype=FLOAT)
            facing = normalized(facing - (facing @ up) * up)
            self.ears.append({"base": vec(side * 0.074, -0.014, 0.070), "up": up, "facing": facing, "across": np.cross(up, facing)})

        # 頭の毛のかたまり（頭を基準にした座標。付け根, 先, 付け根の太さ, 先の太さ）。
        # お手本の輪郭は「もこもこ」で、とがった所がない。だから、先の丸い短いかたまりを重ねて作る。
        # ほおだけは、外へ・少し後ろへ流れる房にする（短く・太く・先は丸い）
        self.head_puffs = []
        for side in (1.0, -1.0):
            for start, end, radius_start, radius_end in (
                    ((0.092, 0.018, 0.004), (0.128, -0.002, 0.012), 0.035, 0.019),
                    ((0.096, 0.018, -0.024), (0.140, -0.002, -0.032), 0.037, 0.018),
                    ((0.086, 0.022, -0.050), (0.122, 0.004, -0.072), 0.035, 0.018)):
                self.head_puffs.append((vec(side * start[0], start[1], start[2]), vec(side * end[0], end[1], end[2]), radius_start, radius_end))
        # 頭の後ろ半分は、丸いかたまりを放射状に並べる（輪郭が雲のようにでこぼこする）。首飾りに当たる下側は空ける
        for ring_y, angles in ((-0.035, (-30.0, 0.0, 30.0, 90.0, 150.0, 180.0, 210.0)), (-0.072, (20.0, 55.0, 90.0, 125.0, 160.0))):
            for angle_deg in angles:
                angle = math.radians(angle_deg + rng.uniform(-6.0, 6.0))
                radial = vec(math.cos(angle), 0.0, math.sin(angle))
                rim = math.sqrt(max(1.0 - (ring_y / 0.112) ** 2, 0.0))
                start = vec(0.0, ring_y, 0.0) + radial * vec(0.118, 0.0, 0.108) * rim * 0.80
                radius = rng.uniform(0.032, 0.040)
                self.head_puffs.append((start, start + normalized(radial * 0.60 + vec(0.0, -0.80, 0.0)) * 0.012, radius, radius * 0.85))
        # 耳の付け根の外側と後ろにも、毛のふくらみを付ける（耳が頭から生えている感じになり、遠目にも耳の塊が大きく見える）
        for ear in self.ears:
            for across_shift, back_shift, up_shift, radius in ((0.042, 0.014, 0.004, 0.028), (-0.042, 0.014, 0.004, 0.025), (0.0, 0.022, 0.014, 0.030)):
                start = ear["base"] + ear["across"] * across_shift - ear["facing"] * back_shift + ear["up"] * up_shift
                self.head_puffs.append((start, start + ear["up"] * 0.012, radius, radius * 0.8))

        self.collar_axis = normalized(self.COLLAR_AXIS)
        self.collar_up = normalized(np.cross((1.0, 0.0, 0.0), self.collar_axis))
        self.body_puffs = []
        self._make_body_puffs(rng)
        self._make_ornaments()

    def _trace_surface(self, origin, direction):
        """体の中の点 origin から direction へ進んで、表面に出るまでの距離を返す（毛のかたまりを付ける前の体で測る）。"""
        reach = 0.02
        for _ in range(40):
            reach -= float(self.core_distance((np.asarray(origin, dtype=FLOAT) + direction * reach)[None, :])[0])
        return reach

    def _make_body_puffs(self, rng):
        """胴・胸・足・しっぽの毛のかたまりを決める。

        どれも「先の丸い、短くて太いかたまり」。表面に半分うずめて並べ、なめらかにつなぐと、
        雲のようなもこもこした輪郭になる。少しだけ後ろ（しっぽは先）へ流して、毛の向きを感じさせる。
        """
        backward = vec(0.0, -1.0, 0.0)
        # 胴は、前から後ろへ輪切りにした位置ごとに、ぐるりと並べる。となりの輪とは位置を半分ずらす（瓦のように重なる）。
        # 1つ1つを「後ろへ流れる、先の細い房」にして、前の輪の房の先が後ろの輪の房の付け根にかぶさるようにする。
        # 丸い玉を並べると粘土をくっつけたように見えるので、房は細長く・浅くうずめ、大きさのばらつきも小さくする
        for ring, ring_y in enumerate((0.040, -0.008, -0.056, -0.104, -0.152, -0.200, -0.240)):
            count = 9
            # 胸に近い輪ほど房を小さく、おしりに近い輪ほど大きくする（毛の量は、胸・おしり・しっぽが多い）
            size = 0.86 + 0.20 * ring / 6.0
            for index in range(count):
                angle = 2.0 * math.pi * (index + 0.5 * (ring % 2)) / count + rng.uniform(-0.10, 0.10)
                radial = vec(math.cos(angle), 0.0, math.sin(angle))
                origin = vec(0.0, ring_y + rng.uniform(-0.006, 0.006), 0.0)
                radius = rng.uniform(0.036, 0.042) * size
                puff_length = rng.uniform(0.050, 0.060) * size
                # 背中のてっぺんの、羽の付け根のまわりは空ける（房が台座を埋めないように）
                if 1 <= ring <= 2 and radial[2] > 0.80:
                    continue
                # おなか側は房を付けない（胸 → おなか → 後ろ足が、なめらかな1本の線で読めるように）
                if radial[2] < -0.55:
                    continue
                # 房は深くうずめて、出っぱりを低くする（房と房のあいだの谷が深いと、上から見て穴のように暗く見えた）
                start = origin + radial * (self._trace_surface(origin, radial) - radius * 0.80)
                self.body_puffs.append(self._make_puff(start, radial * 0.22 + backward * 0.97, puff_length, radius, radius * 0.55))

        # 胸の前。葉の飾りの下から、ふわっとした毛がのぞく
        chest = vec(0.0, 0.110, -0.010)
        for direction in ((0.0, 0.55, -0.83), (0.50, 0.50, -0.70), (-0.50, 0.50, -0.70), (0.78, 0.30, -0.35), (-0.78, 0.30, -0.35)):
            radial = normalized(direction)
            start = chest + radial * (self._trace_surface(chest, radial) - 0.020)
            self.body_puffs.append(self._make_puff(start, radial * 0.30 + vec(0.0, -0.50, -0.80), 0.030, 0.046, 0.034))

        # おしりの後ろの「ズボン」の毛。ももの後ろから下・後ろへ流れる房を、左右に2つずつ。
        # 後ろから見て、左右の丸いももが豆の形に並ぶのを、下へ流れる毛のかたまりに変える
        for side in (1.0, -1.0):
            for origin, direction, radius, puff_length in (
                    ((side * 0.060, -0.160, -0.010), (side * 0.40, -0.80, -0.45), 0.044, 0.060),
                    ((side * 0.075, -0.150, -0.060), (side * 0.45, -0.55, -0.70), 0.040, 0.055)):
                origin = vec(*origin)
                radial = normalized(direction)
                start = origin + radial * (self._trace_surface(origin, radial) - radius * 0.85)
                self.body_puffs.append(self._make_puff(start, radial * 0.45 + vec(0.0, -0.35, -0.82), puff_length, radius, radius * 0.40))

        # しっぽの房は最後に足す（合体した猫は、この房だけを取り除いて自分のしっぽに置き換える）
        tail_puffs = self.make_tail_puffs(self.tail_joints, self.tail_radii, rng)
        self.tail_puff_count = len(tail_puffs)
        self.body_puffs.extend(tail_puffs)

    def make_tail_puffs(self, joints, radii, rng):
        """しっぽの毛の房。芯のまわりに、先へ流れる房を、1つおきの節ごとに輪にして並べる（となりの輪とは半分ずらして、瓦のように重ねる）。"""
        puffs = []
        joint_count = len(joints)
        # 最後の節には房を付けない（先の丸い房の先より外へ房が出て、しっぽの先が平らに切れたように見えた）
        for index in range(1, joint_count - 2, 2):
            tangent = normalized(joints[min(index + 1, joint_count - 1)] - joints[index - 1])
            side = normalized(np.cross(tangent, (1.0, 0.0, 0.0)))
            other = np.cross(tangent, side)
            radius = float(radii[index])
            for step in range(self.TAIL_PUFFS_PER_RING):
                angle = 2.0 * math.pi * (step + 0.5 * ((index // 2) % 2)) / self.TAIL_PUFFS_PER_RING + rng.uniform(-0.12, 0.12)
                radial = side * math.cos(angle) + other * math.sin(angle)
                # 房は付け根が太く、先へ向かって細くなる「毛の束」。少し外へ開いて先へ流し、先が次の輪の房の上にかぶさる。
                # 房の先を外へ出して、つなぐ丸みを小さくすると、輪郭に房ごとの山と切れ込みが残る
                puff_radius = radius * rng.uniform(0.54, 0.60)
                start = joints[index] + radial * radius * 0.55
                tuft = self._make_puff(start, radial * 0.28 + tangent * 0.96, radius * 1.05, puff_radius, puff_radius * 0.55, self.TAIL_PUFF_BLEND)
                tuft["root_shade"] = self.TAIL_TUFT_ROOT_SHADE
                puffs.append(tuft)
        # しっぽの先は、ふわっと丸い房。先だけ少しすぼめて、毛の流れの終わりを見せる
        tip_direction = normalized(joints[-1] - joints[-3])
        tip_radius = float(radii[-1])
        tip = self._make_puff(joints[-3], tip_direction, 0.080, tip_radius * 1.08, 0.034, self.TAIL_PUFF_BLEND)
        tip["root_shade"] = self.TAIL_TUFT_ROOT_SHADE
        puffs.append(tip)
        return puffs

    @staticmethod
    def _make_puff(start, direction, puff_length, radius_start, radius_end, blend=None):
        start = np.asarray(start, dtype=FLOAT)
        end = start + normalized(direction) * puff_length
        return {"start": start, "end": end, "radius_start": radius_start, "radius_end": radius_end,
                "middle": (start + end) / 2.0, "reach": puff_length / 2.0 + radius_start + 0.035,
                "blend": CatShape.PUFF_BLEND if blend is None else blend}

    # ----- 座標の変換 -----

    def head_local(self, points):
        return to_local(points, self.HEAD_CENTER, self.head_rotation) / self.HEAD_SCALE

    def head_to_world(self, local_point):
        scaled = np.asarray(local_point, dtype=FLOAT) * self.HEAD_SCALE
        return scaled @ self.head_rotation.T + np.asarray(self.HEAD_CENTER, dtype=FLOAT)

    def head_direction(self, local_direction):
        return np.asarray(local_direction, dtype=FLOAT) @ self.head_rotation.T

    # ----- 体 -----

    def ear_coordinates(self, head_points, ear):
        """耳を基準にした座標と、耳の輪郭（outline）・曲がった板（shell。穴の側がマイナス）の距離を返す。"""
        q = head_points - ear["base"]
        a = q @ ear["across"]
        b = q @ ear["up"]
        c = q @ ear["facing"]
        # 輪郭は、角を丸めた三角形
        outline = sd_polygon(np.stack([a, b], axis=1), [(-0.060, -0.024), (0.060, -0.024), (0.0, 0.120)]) - 0.012
        # 耳はスプーンのように、穴の側へ少し丸まっている。大きな球の殻の一部として作る
        shell = np.sqrt(a * a + ((b - 0.030) * 0.5) ** 2 + (c - 0.070) ** 2) - 0.075
        # 球の殻は反対側にもあるので、耳の近くだけを残す
        shell = np.where(np.abs(c) < 0.035, shell, 1.0)
        return outline, shell, b

    def head_distance(self, points):
        h = self.head_local(points)
        d = sd_ellipsoid(h, (0.118, 0.112, 0.108))
        for side in (1.0, -1.0):
            # ほお。顔の下半分を横に広くすると、子猫っぽい丸い顔になる
            d = smooth_union(d, sd_ellipsoid(h - vec(side * 0.068, 0.028, -0.030), (0.054, 0.054, 0.046)), 0.035)
        # 鼻すじ・口もと（マズル）・ひげの付け根のふくらみ・あご。お手本は口もとがとても小さい
        d = smooth_union(d, sd_round_cone(h, (0.0, 0.082, 0.000), (0.0, 0.104, -0.028), 0.026, 0.012), 0.022)
        d = smooth_union(d, sd_ellipsoid(h - vec(0.0, 0.087, -0.042), (0.032, 0.024, 0.022)), 0.018)
        for side in (1.0, -1.0):
            d = smooth_union(d, sd_sphere(h, (side * 0.015, 0.099, -0.045), 0.017), 0.010)
        d = smooth_union(d, sd_sphere(h, (0.0, 0.088, -0.059), 0.013), 0.012)
        d = smooth_union(d, sd_ellipsoid(h - vec(*self.NOSE_CENTER), self.NOSE_RADII), 0.005)
        for side in (1.0, -1.0):
            # 目のくぼみ
            d = smooth_subtract(d, sd_sphere(h, (side * self.EYE_CENTER[0], 0.131, self.EYE_CENTER[2]), 0.039), 0.020)
        for start, end, radius_start, radius_end in self.head_puffs:
            d = smooth_union(d, sd_round_cone(h, start, end, radius_start, radius_end), 0.020)
        for ear in self.ears:
            outline, shell, _ = self.ear_coordinates(h, ear)
            d = smooth_union(d, smooth_intersect(outline, np.abs(shell) - self.EAR_HALF_THICKNESS, 0.004), 0.018)
        # 頭を基準にした座標は HEAD_SCALE で縮めてあるので、距離も同じ倍率で戻す
        return d * self.HEAD_SCALE

    def tail_distance(self, points):
        # 芯は房より細くする（しっぽの太さは房で出す。芯が太いと房が埋もれて、つるんとした棒になる）
        return sd_chain(points, self.tail_joints, self.tail_radii * self.TAIL_CORE_SCALE, 0.02)

    def core_distance(self, points):
        """毛の房を付ける前の体（胴・首・足・しっぽ・頭）。"""
        # 胴は、胸・腹・腰の3つの球をつないだ形。猫の胴は横幅より高さがあるので、横を少し縮める
        narrow = points * vec(1.0 / 0.92, 1.0, 1.0)
        d = sd_chain(narrow, [(0.0, 0.060, 0.000), (0.0, -0.050, 0.008), (0.0, -0.150, -0.004)], [0.135, 0.130, 0.125], 0.05) * 0.92
        d = smooth_union(d, sd_sphere(points, (0.0, 0.130, -0.030), 0.100), 0.05)
        for side in (1.0, -1.0):
            # 肩と、ももの付け根のふくらみ
            d = smooth_union(d, sd_sphere(points, (side * 0.060, 0.090, 0.020), 0.080), 0.05)
            d = smooth_union(d, sd_sphere(points, (side * 0.075, -0.150, -0.020), 0.100), 0.05)
        # 首
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.100, 0.040), (0.0, 0.240, 0.090), 0.105, 0.100), 0.04)
        # のどの毛。あごと胸のあいだの深いすき間を埋める（白い猫だと、ここが黒い溝に見えてしまう）
        d = smooth_union(d, sd_sphere(points, (0.0, 0.225, 0.000), 0.098), 0.05)
        # おなか。胸の下からももの付け根まで、ゆるく下へふくらむ1本の線にする（横から見た胴の下の線をなめらかにつなぐ）
        d = smooth_union(d, sd_round_cone(points * vec(1.0 / 0.85, 1.0, 1.0), (0.0, 0.110, -0.055), (0.0, -0.150, -0.050), 0.090, 0.098) * 0.85, 0.06)
        # おしり。左右のももの間のくぼみを埋めて、後ろから見て1つの丸いおしりにする（くぼみがあると豆の形に見えた）
        d = smooth_union(d, sd_ellipsoid(points - vec(0.0, -0.180, -0.040), (0.100, 0.080, 0.085)), 0.05)

        for leg in self.legs:
            limb = sd_chain(points, leg["joints"], leg["radii"], 0.022)
            paw_local = to_local(points, leg["paw"], leg["paw_rotation"])
            limb = smooth_union(limb, sd_ellipsoid(paw_local, leg["paw_radii"]), 0.016)
            # 足先は丸いミトン形にして、先に浅いすじを2本だけ入れる（指の玉を4つ並べると、遠目に穴だらけのでこぼこに見えた）
            for groove_x in (-0.0095, 0.0095):
                groove = sd_round_cone(paw_local, (groove_x, leg["paw_radii"][1] * 0.45, 0.004), (groove_x, leg["paw_radii"][1] * 1.10, -0.002),
                                       self.PAW_GROOVE_RADIUS, self.PAW_GROOVE_RADIUS)
                limb = smooth_subtract(limb, groove, 0.004)
            # つなぎ目の丸みを小さめにして、足が胴から「生えている」ことを読ませる
            d = smooth_union(d, limb, 0.024)

        d = smooth_union(d, self.tail_distance(points), 0.035)
        return smooth_union(d, self.head_distance(points), 0.050)

    def body_distance(self, points):
        """毛のかたまりまで付けた体（表面の細かいでこぼこを入れる前の、なめらかな形）。"""
        d = self.core_distance(points)
        for puff in self.body_puffs:
            # かたまりから遠い点は計算を省く
            near = np.nonzero(length(points - puff["middle"]) < puff["reach"])[0]
            if len(near) > 0:
                lump = sd_round_cone(points[near], puff["start"], puff["end"], puff["radius_start"], puff["radius_end"])
                d[near] = smooth_union(d[near], lump, puff["blend"])
        return d

    def fur_strength(self, points):
        """表面のでこぼこの深さ（m）。顔の正面は浅く、目・冠・耳・足先・首飾りの下は平らにする（部品が毛に埋もれないように）。"""
        h = self.head_local(points)
        short = 0.85 * smoothstep(0.020, 0.075, h[:, 1]) * smoothstep(0.125, 0.085, np.abs(h[:, 0]))
        a, b, c = self.eye_coordinates(points)
        short = np.maximum(short, smoothstep(1.6, 1.2, np.sqrt(a * a + b * b) / self.EYE_RADIUS) * smoothstep(-0.05, -0.02, c))
        short = np.maximum(short, smoothstep(0.18, 0.13, length(points - self.head_to_world(self.CROWN_CENTER))))
        for ear in self.ears:
            outline, _, b = self.ear_coordinates(h, ear)
            short = np.maximum(short, smoothstep(0.012, 0.0, outline) * smoothstep(-0.010, 0.010, b))
        for leg in self.legs:
            paw_local = to_local(points, leg["paw"], leg["paw_rotation"])
            short = np.maximum(short, smoothstep(0.030, 0.008, sd_ellipsoid(paw_local, leg["paw_radii"])))
        along, _, offset = self.collar_fields(points)
        short = np.maximum(short, smoothstep(0.035, 0.015, np.abs(along)) * smoothstep(0.24, 0.20, length(offset)))
        return self.FUR_DEPTH * (1.0 - short)

    def distance(self, points):
        """体の最終的な形。なめらかな体に、毛のかたまりを表すゆるいでこぼこを足す（計算どおりのつるんとした形にしないため）。"""
        clumps = self.noise.fbm(points, 13.0, 2)
        fine = self.noise.fbm(points + 3.0, 60.0, 2) * 0.0015
        return self.body_distance(points) - self.fur_strength(points) * clumps + fine

    def colors(self, positions, normals):
        """体の頂点色。毛の色はエンジンの材質で決めるので、白を基本に、くぼみだけ少し暗くする。"""
        return np.repeat(self.fur_shade(positions, normals)[:, None], 3, axis=1)

    def fur_shade(self, positions, normals):
        """毛の明るさ（くぼみの暗さ × 房の付け根の暗さ）。合体した猫も、同じ明るさの付け方を使う。"""
        occlusion = compute_occlusion(self.body_distance, positions, normals, (0.012, 0.03, 0.06))
        # くぼみの暗さは控えめにする（強いと、白い猫で房のあいだが黒いしみに見える）
        shade = 0.80 + 0.20 * occlusion
        # 房ごとに、付け根を少し暗く・先を明るくする（重なった房の1枚1枚が、毛の流れの向きに読める）
        tuft = np.ones(len(positions), dtype=FLOAT)
        best = np.full(len(positions), self.TUFT_SHADE_REACH, dtype=FLOAT)
        for puff in self.body_puffs:
            near = np.nonzero(length(positions - puff["middle"]) < puff["reach"])[0]
            if len(near) == 0:
                continue
            lump = sd_round_cone(positions[near], puff["start"], puff["end"], puff["radius_start"], puff["radius_end"])
            axis = puff["end"] - puff["start"]
            along = np.clip(((positions[near] - puff["start"]) @ axis) / float(axis @ axis), 0.0, 1.0)
            closer = lump < best[near]
            root_shade = puff.get("root_shade", self.TUFT_ROOT_SHADE)
            tuft[near[closer]] = root_shade + (1.0 - root_shade) * along[closer]
            best[near[closer]] = lump[closer]
        return shade * tuft

    # ----- 目 -----

    def eye_frames(self):
        """目ごとの基準の向き（中心・横・縦・正面）。頭を基準にした座標で返す。"""
        frames = []
        for side in (1.0, -1.0):
            forward = normalized((side * 0.32, 0.94, 0.04))
            across = normalized(np.cross((0.0, 0.0, 1.0), forward))
            frames.append({"center": vec(side * self.EYE_CENTER[0], self.EYE_CENTER[1], self.EYE_CENTER[2]),
                           "across": across, "upward": np.cross(forward, across), "forward": forward})
        return frames

    def eye_coordinates(self, points):
        """点ごとに、近いほうの目を基準にした座標（横・縦・正面。単位は頭を基準にした長さ）を返す。"""
        h = self.head_local(points)
        frames = self.eye_frames()
        is_plus_side = h[:, 0] >= 0.0
        result = []
        for key in ("across", "upward", "forward"):
            plus = (h - frames[0]["center"]) @ frames[0][key]
            minus = (h - frames[1]["center"]) @ frames[1][key]
            result.append(np.where(is_plus_side, plus, minus))
        return result

    def eyes_distance(self, points):
        """目。顔の表面に沿った薄い板を、丸く切り抜いたもの。真ん中ほど前に出して、ゆるいドーム形にする。"""
        surface = self.distance(points)
        a, b, c = self.eye_coordinates(points)
        circle = (np.sqrt(a * a + (b * 0.94) ** 2) - self.EYE_RADIUS) * self.HEAD_SCALE
        bulge = 0.0015 + 0.0080 * np.clip(-circle / (self.EYE_RADIUS * self.HEAD_SCALE), 0.0, 1.0) ** 0.6
        eye = smooth_intersect(surface - bulge, circle, 0.003)
        # 顔の中へ深くもぐる部分と、頭の後ろ側は要らないので切り落とす
        eye = np.maximum(eye, -(surface + 0.006))
        return np.maximum(eye, -(c * self.HEAD_SCALE + 0.040))

    def eye_colors(self, positions):
        """目の頂点色（明暗だけ。色はエンジンの材質の発光色で決まる）。

        ふち = 暗い輪、虹彩 = 上が暗く下が明るいグラデーション、ひとみ = 黒、照り返し = 白。
        """
        a, b, _ = self.eye_coordinates(positions)
        a = a / self.EYE_RADIUS
        b = b / self.EYE_RADIUS
        radius = np.sqrt(a * a + b * b)
        shade = 0.30 + 0.50 * smoothstep(0.55, -0.75, b) + 0.12 * smoothstep(0.75, 0.25, radius)
        shade = shade * (1.0 - 0.80 * smoothstep(0.80, 0.94, radius))
        pupil = smoothstep(1.06, 0.94, np.sqrt((a / 0.43) ** 2 + ((b - 0.04) / 0.54) ** 2))
        shade = shade * (1.0 - pupil)
        # 照り返しは両目とも同じ側（上の、X がマイナス側）に入れる。小さいのを反対の下にもう1つ
        big = smoothstep(1.10, 0.85, np.sqrt((a + 0.34) ** 2 + (b - 0.40) ** 2) / 0.24)
        small = smoothstep(1.15, 0.80, np.sqrt((a - 0.36) ** 2 + (b + 0.42) ** 2) / 0.11)
        shade = np.maximum(shade, np.maximum(big, small))
        return np.repeat(shade[:, None], 3, axis=1)

    # ----- 肌（耳の内側・鼻・肉球） -----

    def skin_regions(self, points):
        """肌が見える場所を、場所ごとの距離（中がマイナス）で返す。"""
        h = self.head_local(points)
        ear = np.full(len(points), 1.0, dtype=FLOAT)
        for side_ear in self.ears:
            outline, shell, b = self.ear_coordinates(h, side_ear)
            # 耳の輪郭より少し内側で、穴の側の面だけ。付け根の毛に隠れる所は除く
            region = np.maximum(np.maximum(outline + 0.010, shell + 0.001), 0.004 - b)
            ear = np.minimum(ear, region * self.HEAD_SCALE)
        nose = (sd_ellipsoid(h - vec(*self.NOSE_CENTER), self.NOSE_RADII) - 0.0015) * self.HEAD_SCALE
        # 口の線。鼻の下からまっすぐ下りて、左右へ「ω」の形に小さく分かれる（顔を正面から見た平面で描き、顔の前側だけに付ける）
        mouth = np.minimum(sd_bar(h[:, 0], h[:, 2], (0.0, -0.039), (0.0, -0.050), 0.0020, 0.0020),
                           np.minimum(sd_bar(np.abs(h[:, 0]), h[:, 2], (0.0, -0.050), (0.007, -0.0545), 0.0020, 0.0018),
                                      sd_bar(np.abs(h[:, 0]), h[:, 2], (0.007, -0.0545), (0.014, -0.0500), 0.0018, 0.0012)))
        nose = np.minimum(nose, np.maximum(mouth, 0.070 - h[:, 1]) * self.HEAD_SCALE)
        pads = np.full(len(points), 1.0, dtype=FLOAT)
        for leg in self.legs:
            paw_local = to_local(points, leg["paw"], leg["paw_rotation"])
            radii = leg["paw_radii"]
            # 足の裏の、大きい肉球1つと指の肉球4つ
            pad = sd_ellipsoid(paw_local - vec(0.0, -0.006, -radii[2]), (0.020, 0.017, 0.016))
            for toe in range(4):
                toe_x = (toe - 1.5) * 0.018
                toe_y = radii[1] * 0.62 - abs(toe - 1.5) * 0.006
                pad = np.minimum(pad, sd_sphere(paw_local, (toe_x, toe_y, -radii[2] * 0.72), 0.0095))
            pads = np.minimum(pads, pad)
        return ear, nose, pads

    def skin_distance(self, points):
        """肌。体の表面に沿った薄い膜を、肌の見える場所だけ切り抜いたもの。"""
        surface = self.distance(points)
        ear, nose, pads = self.skin_regions(points)
        region = np.minimum(np.minimum(ear, nose), pads)
        return smooth_intersect(np.abs(surface - 0.0005) - 0.0030, region, 0.002)

    def skin_colors(self, positions):
        """肌の頂点色。こちらは色を固定するので、ピンクをそのまま入れる。"""
        ear, nose, pads = self.skin_regions(positions)
        rgb = np.tile(vec(0.95, 0.42, 0.52), (len(positions), 1))
        # 耳は奥（真ん中）ほど濃い
        depth = smoothstep(0.0, -0.030, ear)[:, None]
        rgb = rgb * (1.0 - depth) + vec(0.78, 0.22, 0.38) * depth
        is_nose = (nose < ear) & (nose < pads)
        rgb[is_nose] = vec(0.45, 0.20, 0.24)
        is_pad = (pads < ear) & (pads < nose)
        rgb[is_pad] = vec(0.90, 0.48, 0.55)
        return rgb

    # ----- 冠・首飾り・胸の葉の飾り -----

    def collar_shift(self, cos_angle):
        """首飾りの輪を、両脇ほど後ろ下がりにずらす量（輪の軸の向きに、マイナスが後ろ下）。cos_angle は真横で ±1、上下で 0。"""
        return -self.COLLAR_DRAPE * cos_angle * cos_angle

    def collar_fields(self, points):
        """点ごとに、首飾りの輪（垂らした形）からの、軸の向きの距離と、うなじ側で毛へ沈める深さを返す。"""
        offset = points - vec(*self.COLLAR_CENTER)
        across = offset[:, 0]
        upward = offset @ self.collar_up
        radius = np.sqrt(across * across + upward * upward) + 1e-6
        cos_angle = across / radius
        along = offset @ self.collar_axis - self.collar_shift(cos_angle)
        # うなじ（上）に近いほど深く沈める。のど元・両脇はそのまま見せる
        sink = self.COLLAR_SINK * smoothstep(self.COLLAR_SINK_START, self.COLLAR_SINK_END, upward / radius)
        return along, sink, offset

    def collar_point(self, angle_deg):
        """首飾りの輪の上の、表面の点。角度は真横（X のプラス側）が 0、上が 90、のど元が -90。"""
        angle = math.radians(angle_deg)
        radial = vec(math.cos(angle), 0.0, 0.0) + self.collar_up * math.sin(angle)
        center = vec(*self.COLLAR_CENTER) + self.collar_axis * self.collar_shift(math.cos(angle))
        reach = 0.02
        for _ in range(40):
            # 中心（体の中）から外へ、表面までの距離ずつ進む
            reach -= float(self.body_distance((center + radial * reach)[None, :])[0])
        return center + radial * reach, radial

    def _make_ornaments(self):
        """飾りを貼る場所（表面に沿った座標）と、胸の葉の飾りを決める。"""
        crown_up = self.head_direction((0.0, -0.72, 0.70))
        self.crown_frame = surface_frame(self.body_distance, self.head_to_world(self.CROWN_CENTER), crown_up)

        # 首飾りの宝石。のど元に大きいのを1つ、その左右と、首の横に小さいのを付ける（角度, 大きさの倍率）。
        # うなじは首飾りを毛に沈めるので、宝石を付けない
        self.collar_frames = []
        for angle_deg, scale in ((-90.0, 1.0), (-52.0, 0.45), (-128.0, 0.45), (15.0, 0.38), (165.0, 0.38)):
            point, _ = self.collar_point(angle_deg)
            frame = surface_frame(self.body_distance, point, -self.collar_axis)
            frame["scale"] = scale
            # 宝石を輪の前後へずらす量。今はどれも輪の真上に置く
            frame["shift"] = 0.0
            self.collar_frames.append(frame)

        # 胸の葉の飾り。首飾りの前半分（のど元を中心に左右 ±80 度）から、胸を包む「よだれかけ」の形に広がる。
        # のど元がいちばん大きく、外側ほど小さく短い。左右は同じ角度・同じ大きさにそろえる。
        # 前は首のまわり一周（うなじまで）に付けていたので、横から見ると、体の横に三角の破片が一列に並んで見えた
        self.ruff_leaves = []
        self.ruff_shades = []
        offsets = [0.0, 27.0, -27.0, 54.0, -54.0, 80.0, -80.0]
        for index, offset in enumerate(offsets):
            point, radial = self.collar_point(-90.0 + offset)
            ratio = abs(offset) / 80.0
            leaf_length = 0.210 - 0.080 * ratio ** 1.2
            # 外側の葉ほど外へ開く（扇のように広がって、首飾りの輪から花びらが出ている形にする）
            flare = math.radians(30.0 + 16.0 * ratio)
            direction = -self.collar_axis * math.cos(flare) + radial * math.sin(flare)
            # のど元の葉は、大きい宝石に重ならないよう、付け根を宝石の下の端まで下げる
            root = point - self.collar_axis * (0.016 + 0.044 * math.exp(-(offset / 40.0) ** 2)) - radial * 0.004
            self.ruff_leaves.append(make_leaf(root, direction, radial, leaf_length, leaf_length * 0.50 + 0.022, 0.0034, curl=0.12))
            # となりの葉と明るさを変えて、1枚ずつ見分けられるようにする（左右は同じ明るさ）
            self.ruff_shades.append(1.0 if ((index + 1) // 2) % 2 == 0 else 0.74)

    def crown_shapes(self, points):
        """冠を、額に貼る座標で見た形。金の枠・宝石の順に返す（平面の形）と、額からの奥行き。"""
        a, b, c = frame_coordinates(points, self.crown_frame)
        outline, gem = self.crown_outline(a, b)
        return outline, gem, a, b, c

    @staticmethod
    def crown_outline(a, b):
        """冠の平面の形（額に貼る座標 a = 横, b = 上）。金の枠と宝石の距離を返す。合体した猫は、座標を縮めて同じ式を使う。"""
        # 真ん中の大きなひし形の枠と、左右へ流れる腕・その先の小さなひし形。
        # 腕の先は、耳の付け根の手前（内側）で止める（前は耳の付け根まで届いて、正面から見て耳が冠にめり込んで見えた）
        frame = np.maximum(sd_rhombus(a, b, 0.044, 0.062), -sd_rhombus(a, b, 0.028, 0.042))
        arms = np.minimum(sd_bar(np.abs(a), b, (0.034, -0.004), (0.074, 0.010), 0.0085, 0.0050),
                          sd_rhombus(np.abs(a) - 0.080, b - 0.012, 0.011, 0.016))
        gem = sd_rhombus(a, b, 0.029, 0.043)
        return np.minimum(frame, arms), gem

    def collar_shapes(self, points, frame):
        a, b, c = frame_coordinates(points, frame)
        b = b + frame["shift"]
        scale = frame["scale"]
        outline = np.maximum(sd_rhombus(a, b, 0.040 * scale, 0.054 * scale), -sd_rhombus(a, b, 0.026 * scale, 0.037 * scale))
        gem = sd_rhombus(a, b, 0.027 * scale, 0.038 * scale)
        return outline, gem, a, b, c

    def collar_band(self, points):
        """首を一周する帯（輪からの距離）と、うなじ側で沈める深さ。首から離れた所には付けない。"""
        along, sink, offset = self.collar_fields(points)
        return np.maximum(np.abs(along) - self.COLLAR_HALF_WIDTH, length(offset) - self.COLLAR_REACH), sink

    def gold_distance(self, points):
        """金の部分（冠の枠、首飾りの帯と宝石の枠）。表面に沿った厚さ 1cm ちょっとの板。"""
        surface = self.distance(points)
        shape, _, _, _, depth = self.crown_shapes(points)
        d = surface_plate(surface, shape, depth, -0.004, 0.011)
        band, sink = self.collar_band(points)
        d = np.minimum(d, smooth_intersect(band, np.abs(surface - 0.003 + sink) - 0.007, 0.004))
        for frame in self.collar_frames:
            outline, _, _, _, depth = self.collar_shapes(points, frame)
            d = np.minimum(d, surface_plate(surface, outline, depth, -0.004, 0.013))
        return d

    def gems_distance(self, points):
        """宝石。ひし形の、真ん中が高いピラミッド形（面がはっきりして、光を受けたときにきらっと見える）。"""
        surface = self.distance(points)
        _, gem, a, b, depth = self.crown_shapes(points)
        height = 0.006 + 0.022 * np.clip(1.0 - (np.abs(a) / 0.029 + np.abs(b) / 0.043), 0.0, 1.0)
        d = np.maximum(np.maximum(gem, surface - height), np.maximum(-(surface + 0.004), np.abs(depth) - 0.07))
        for frame in self.collar_frames:
            _, gem, a, b, depth = self.collar_shapes(points, frame)
            scale = frame["scale"]
            height = 0.007 + 0.026 * scale * np.clip(1.0 - (np.abs(a) / (0.027 * scale) + np.abs(b) / (0.038 * scale)), 0.0, 1.0)
            stone = np.maximum(np.maximum(gem, surface - height), np.maximum(-(surface + 0.004), np.abs(depth) - 0.07))
            d = np.minimum(d, stone)
        return d

    def ruff_distance(self, points):
        return leaves_union(points, self.ruff_leaves, leaf_distance)

    def wing_root(self, side):
        """羽の付け根にちょうどよい、背中の上の点（肩の少し後ろ、背骨の少し横）。"""
        frame = surface_frame(self.core_distance, (side * 0.045, 0.030, 0.150), (0.0, 1.0, 0.0))
        return frame["center"]

    def whisker_paths(self):
        """ひげ1本ごとの通り道（点の並び）。口もとから外へ伸び、先へ行くほど少し後ろ・下へしなる。"""
        paths = []
        for side in (1.0, -1.0):
            # （上下の向き, 長さ）。3本を扇のように開く。長さは頭を基準にした長さ
            for rise, whisker_length in ((0.20, 0.105), (0.02, 0.118), (-0.18, 0.098)):
                start = vec(side * 0.027, 0.100, -0.044)
                direction = normalized((side * 0.96, -0.10, rise))
                points = []
                for step in range(self.WHISKER_SEGMENT_COUNT + 1):
                    t = step / self.WHISKER_SEGMENT_COUNT
                    sag = vec(0.0, -0.10, -0.12) * whisker_length * t * t
                    points.append(self.head_to_world(start + direction * whisker_length * t + sag))
                paths.append(np.array(points, dtype=FLOAT))
        return paths


def build_tubes(name, paths, radius_start, radius_end, side_count=5):
    """細い管を、頂点を直接並べて作る（ひげ用）。格子で面を張る方法では、こんなに細い形は作れない。

    paths は、管1本ごとの通り道（点の並び）。太さは付け根 radius_start から先 radius_end へ細くなり、先は1点に閉じる。
    """
    vertices = []
    faces = []
    for path in paths:
        base = len(vertices)
        point_count = len(path)
        for index in range(point_count):
            tangent = normalized(path[min(index + 1, point_count - 1)] - path[max(index - 1, 0)])
            # 管の断面を作るための、管に垂直な2つの向き
            side_a = normalized(np.cross(tangent, (0.0, 0.0, 1.0)))
            side_b = np.cross(tangent, side_a)
            radius = radius_start + (radius_end - radius_start) * index / (point_count - 1)
            for corner in range(side_count):
                angle = 2.0 * math.pi * corner / side_count
                vertices.append(path[index] + (side_a * math.cos(angle) + side_b * math.sin(angle)) * radius)
        tip = len(vertices)
        vertices.append(path[-1] + normalized(path[-1] - path[-2]) * radius_end * 2.0)
        for index in range(point_count - 1):
            for corner in range(side_count):
                following = (corner + 1) % side_count
                ring = base + index * side_count
                faces.append((ring + corner, ring + following, ring + side_count + following, ring + side_count + corner))
        last_ring = base + (point_count - 1) * side_count
        for corner in range(side_count):
            faces.append((last_ring + corner, last_ring + (corner + 1) % side_count, tip))

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([vertex.tolist() for vertex in vertices], [], faces)
    mesh.update()
    mesh.shade_smooth()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def build_cat_body(seed):
    cat = CatShape(seed)
    obj = build_object("cat_body", cat.distance, (-0.28, -0.82, -0.29), (0.28, 0.54, 0.60), 0.0035, 27000, smooth_iterations=1)
    mesh = obj.data
    set_colors(mesh, cat.colors(get_positions(mesh), get_vertex_normals(mesh)))
    return obj


def delete_back_faces(mesh, forward_of_points):
    """forward_of_points（面の中心を渡すと「正面の向き」を返す関数）に背を向けている面を消す。

    顔に貼り付いている部品の裏側は、どこからも見えない。消せば三角形が半分になる。
    """
    work = bmesh.new()
    work.from_mesh(mesh)
    work.faces.ensure_lookup_table()
    centers = np.array([face.calc_center_median() for face in work.faces], dtype=FLOAT)
    normals = np.array([face.normal for face in work.faces], dtype=FLOAT)
    facing = np.einsum("ij,ij->i", normals, forward_of_points(centers))
    bmesh.ops.delete(work, geom=[work.faces[i] for i in np.nonzero(facing < 0.0)[0]], context="FACES")
    work.to_mesh(mesh)
    work.free()
    mesh.update()


def build_cat_eyes(seed):
    cat = CatShape(seed)
    # 目は頂点色でひとみを塗り分けるので、三角形を減らしすぎない（粗いと、ひとみのふちがギザギザになる）
    obj = build_object("cat_eyes", cat.eyes_distance, (-0.16, 0.35, 0.06), (0.16, 0.52, 0.25), 0.0022, 12000, smooth_iterations=2)
    frames = cat.eye_frames()
    forward_plus = cat.head_direction(frames[0]["forward"])
    forward_minus = cat.head_direction(frames[1]["forward"])
    delete_back_faces(obj.data, lambda centers: np.where(centers[:, 0:1] >= 0.0, forward_plus, forward_minus))
    set_colors(obj.data, cat.eye_colors(get_positions(obj.data)))
    for frame in cat.eye_frames():
        center = cat.head_to_world(frame["center"])
        forward = cat.head_direction(frame["forward"])
        print(f"[cat] eye center (engine x,y,z) = ({center[0]:+.3f}, {center[2]:+.3f}, {center[1]:+.3f})  "
              f"facing = ({forward[0]:+.2f}, {forward[2]:+.2f}, {forward[1]:+.2f})")
    return obj


def build_cat_skin(seed):
    cat = CatShape(seed)
    obj = build_object("cat_skin", cat.skin_distance, (-0.28, -0.20, -0.27), (0.28, 0.52, 0.48), 0.0018, 3200)
    set_colors(obj.data, cat.skin_colors(get_positions(obj.data)))
    return obj


WHISKER_RADIUS_START = 0.0030
WHISKER_RADIUS_END = 0.0010


def build_cat_whiskers(seed):
    cat = CatShape(seed)
    return build_tubes("cat_whiskers", cat.whisker_paths(), WHISKER_RADIUS_START, WHISKER_RADIUS_END)


def build_cat_gold(seed):
    cat = CatShape(seed)
    obj = build_object("cat_gold", cat.gold_distance, (-0.24, 0.00, -0.17), (0.24, 0.50, 0.38), 0.0020, 5500, sharp_angle_deg=40.0)
    mesh = obj.data
    occlusion = compute_occlusion(cat.gold_distance, get_positions(mesh), get_vertex_normals(mesh), (0.004, 0.010))
    set_colors(mesh, np.repeat((0.70 + 0.30 * occlusion)[:, None], 3, axis=1))
    return obj


def build_cat_gems(seed):
    cat = CatShape(seed)
    return build_object("cat_gems", cat.gems_distance, (-0.24, 0.00, -0.17), (0.24, 0.50, 0.38), 0.0016, 2000, sharp_angle_deg=25.0)


def build_cat_ruff(seed):
    cat = CatShape(seed)
    obj = build_object("cat_ruff", cat.ruff_distance, (-0.30, -0.16, -0.27), (0.30, 0.32, 0.28), 0.0024, 5000, sharp_angle_deg=50.0)
    shade = leaf_shade(get_positions(obj.data), cat.ruff_leaves, cat.ruff_shades)
    set_colors(obj.data, np.repeat(shade[:, None], 3, axis=1))
    print(f"[cat] wing root (engine x,y,z) = (+-{ENGINE_WING_ROOT[0]:.3f}, {ENGINE_WING_ROOT[1]:+.3f}, {ENGINE_WING_ROOT[2]:+.3f})")
    return obj


# ---------- 猫の羽 ----------
# 羽はエンジンが羽ばたかせるので、体とは別の座標で作る。
# 原点 = 羽の付け根。右の羽は +X へ伸び、葉は水平な面（X と「前」の面）に扇のように広がる。
# エンジンは前後の軸（エンジンの Z、ここでは Y）のまわりに回して、羽の先を上下させる。

WING_VOXEL = 0.0021
WING_TRIM_RADIUS = 0.0052

# 羽の付け根の金の台座（羽の座標。原点 = 付け根）。葉が体から生えているのではなく、台座に留めてあるように見せる
WING_MOUNT_RADII = (0.022, 0.034, 0.011)
WING_MOUNT_GEM_RADIUS = 0.011

# ゲーム（GameView.cpp / ModelTestScene.h）の羽の置き方。羽のすき間の計算を、ゲームと同じ変換でするために使う。
# エンジンの座標（X = 左右, Y = 上, Z = 前）で書く。ゲーム側の数字を変えたら、ここも同じに変えること
ENGINE_WING_ROOT = (0.050, 0.165, -0.030)

# 葉を1枚ごとに下へずらす高さ（m）
WING_LEAF_STEP = 0.0045
ENGINE_WING_REST_ANGLE = 0.42
ENGINE_WING_FLAP_ANGLE = 0.30

# すき間を調べるとき、付け根からこの距離までは除く（付け根は背中の毛に、わざと少しうずめてある）
WING_CLEARANCE_ROOT_RADIUS = 0.075
# 羽ばたきの角度を何段階に分けて調べるか
WING_CLEARANCE_STEPS = 9


# 蝶の羽の 1 枚（前ばね・後ろばね）の形。前から順に
# （扇の角度[度], 長さ, 前側の幅の半分, 後ろ側の幅の半分, 前側がいちばん広い所, 後ろ側がいちばん広い所, 付け根の前後の位置, 先を持ち上げる角度[度], 反り）。
# 角度は真横が 0、前がプラス。いちばん広い所は、付け根から先までを 0～1 で表した場所。
# 11 回目：持ち主の「羽をもっと🦋みたいな形にして大きく見せて」で、葉 4 枚の羽（いちばん長い葉 0.49 m）を、
# 蝶の 2 枚の羽（前ばね 長さ 0.62 m・幅 0.38 m、後ろばね 長さ 0.36 m・幅 0.31 m。見える広さで約 1.5 倍）に作り直した。
# 前ばねは、先の外側の角（翅頂）が前寄りに張り出し、後ろ側が大きくふくらむ。後ろばねは丸く、後ろへ垂れる。
# 前ばねは真横より前へ開きすぎない（前へ開くと、羽ばたいて上がったときに耳・頭に刺さる）。
# 後ろばねは先を持ち上げ、長さを 0.36 m に抑える（寝かせる・長くすると、羽を下げたときに背中の毛と、
# 同じ羽を使う合体した猫のしっぽに刺さる。羽のすき間の検査で確かめた）。
WING_LOBES = (
    (18.0, 0.620, 0.140, 0.240, 0.82, 0.55, 0.012, 14.0, 0.06),
    (-40.0, 0.360, 0.170, 0.140, 0.50, 0.50, -0.006, 32.0, 0.05),
)
# 羽の輪郭を何点の折れ線で作るか（片側）。多いほど、ふちの丸みがなめらか
WING_OUTLINE_POINTS = 41
# 輪郭のふくらみ（半分の幅 = 幅 × sin(π t^q)^この値）。0.5 だと細長い楕円（トンボの羽）に見えたので、小さくして、外のふちが広い蝶の羽にする
WING_OUTLINE_FULLNESS = 0.38
# 付け根から、羽の長さのこの割合までを細くしぼる
WING_ROOT_TAPER = 0.35
# 羽脈（すじ）。付け根から放射状に出る線の向き（羽の中心線からの角度[ラジアン]。プラスが前側）と、線の太さ（m）
WING_VEIN_ANGLES = ((-0.40, -0.24, -0.10, 0.04, 0.16), (-0.32, -0.12, 0.08, 0.28))
WING_VEIN_WIDTH = 0.0070
# 丸い模様（金の縁取りと同じ材質の、目玉の模様）。羽ごとに（長さに対する場所, 前後の場所[m。プラスが前], 輪の半径, 輪の太さ, 真ん中の点の半径）
WING_SPOTS = ((0.68, -0.060, 0.055, 0.0065, 0.017), (0.60, 0.005, 0.040, 0.0060, 0.0))
# 模様と縁取りの、羽の面から出る高さ（厚みの半分）
WING_SPOT_HALF_HEIGHT = 0.0058
# ふちの内側を暗くする帯の幅（m）。縁取りの金の内側に「濃い色のふち」が見えるようにする
WING_EDGE_BAND = 0.030


def lobe_outline(length, front_width, back_width, front_peak, back_peak, side):
    """蝶の羽 1 枚の輪郭（羽の座標 a = 付け根から先へ, b = 横）。付け根は細く、先は丸く閉じる。

    半分の幅 = 幅 × sin(π t^q)^WING_OUTLINE_FULLNESS。1 より小さい累乗で、先と付け根が丸くなる（とがらない）。q で、いちばん広い所の場所を決める。
    b のプラスは、右の羽では前、左の羽では後ろ（羽の座標の向きが左右で鏡になるため）なので、side で入れ替える。
    """
    plus_width, minus_width = (front_width, back_width) if side > 0 else (back_width, front_width)
    plus_peak, minus_peak = (front_peak, back_peak) if side > 0 else (back_peak, front_peak)
    t = np.linspace(0.0, 1.0, WING_OUTLINE_POINTS)

    def half_width(width, peak):
        q = math.log(0.5) / math.log(peak)
        # 付け根の近くだけは細くしぼる（ふくらませたままだと、付け根のまわりが背中の毛に刺さる）
        root_taper = np.sqrt(smoothstep(0.0, WING_ROOT_TAPER, t))
        return width * np.sin(np.pi * t ** q) ** WING_OUTLINE_FULLNESS * root_taper

    plus = half_width(plus_width, plus_peak)
    minus = half_width(minus_width, minus_peak)
    upper = [(length * t[i], plus[i]) for i in range(len(t))]
    lower = [(length * t[i], -minus[i]) for i in range(len(t) - 2, 0, -1)]
    return np.array(upper + lower, dtype=FLOAT)


def make_wing_leaves(side):
    """片側の蝶の羽（前ばね・後ろばねの 2 枚）。side = 1 が右（+X）、-1 が左。左は右を鏡に映した形。

    1 枚ずつの形は make_leaf と同じ入れ物（付け根・向き・輪郭）に入れるので、leaf_fields・leaf_trim_distance がそのまま使える。
    """
    leaves = []
    for index, (angle_deg, lobe_length, front_width, back_width, front_peak, back_peak, root_y, lift_deg, curl) in enumerate(WING_LOBES):
        angle = math.radians(angle_deg)
        lift = math.radians(lift_deg)
        direction = vec(side * math.cos(angle) * math.cos(lift), math.sin(angle) * math.cos(lift), math.sin(lift))
        # 後ろばねは前ばねの少し下に重ねる（同じ高さだと、重なった所がちらつく）。羽の面は、前のふちが少し上がるように傾ける
        root = vec(side * 0.004, root_y, -WING_LEAF_STEP * index)
        flat_normal = vec(0.0, -0.16, 1.0)
        width = 2.0 * max(front_width, back_width)
        leaf = make_leaf(root, direction, flat_normal, lobe_length, width, WING_VOXEL * 1.35, curl=curl)
        leaf["outline"] = lobe_outline(lobe_length, front_width, back_width, front_peak, back_peak, side)
        leaf["reach"] = max(lobe_length * 1.15, width * 1.3) + 0.03
        leaf["side"] = side
        leaf["vein_angles"] = WING_VEIN_ANGLES[index]
        leaf["spot"] = WING_SPOTS[index]
        leaves.append(leaf)
    return leaves


def lobe_veins(a, b, leaf):
    """蝶の羽脈の強さ（0～1）。付け根から放射状に出る細い線。付け根のすぐ近くは、線が重なって太るので消す。"""
    forward_b = b * leaf["side"]
    vein = np.zeros_like(a)
    for vein_angle in leaf["vein_angles"]:
        along = a * math.cos(vein_angle) + forward_b * math.sin(vein_angle)
        across = -a * math.sin(vein_angle) + forward_b * math.cos(vein_angle)
        vein = np.maximum(vein, np.exp(-(across / WING_VEIN_WIDTH) ** 2) * (along > 0.0))
    return vein * smoothstep(0.04, 0.12, a)


def lobe_spot_fields(a, b, leaf):
    """丸い模様の中心からの距離と、模様の大きさ。"""
    spot_along, spot_forward, ring_radius, ring_width, dot_radius = leaf["spot"]
    radial = np.sqrt((a - spot_along * leaf["length"]) ** 2 + (b * leaf["side"] - spot_forward) ** 2)
    return radial, ring_radius, ring_width, dot_radius


def wing_lobe_distance(points, leaf):
    """蝶の羽 1 枚の形。ふちは薄く、真ん中は少し厚い。羽脈は盛り上げる（色だけだと、三角形を減らしたときに消えてしまう）。"""
    a, b, c, edge = leaf_fields(points, leaf)
    inside = np.clip(-edge / 0.05, 0.0, 1.0)
    vein = lobe_veins(a, b, leaf)
    half_thickness = leaf["half_thickness"] * (1.0 + 0.45 * inside + 0.8 * vein * inside)
    return smooth_intersect(edge, np.abs(c) - half_thickness, 0.002)


def wing_spot_distance(points, leaf):
    """丸い模様（輪と、真ん中の点）。羽の面の両側に少し盛り上げて、上からも下からも見えるようにする。"""
    a, b, c, edge = leaf_fields(points, leaf)
    radial, ring_radius, ring_width, dot_radius = lobe_spot_fields(a, b, leaf)
    flat = np.abs(radial - ring_radius) - ring_width
    if dot_radius > 0.0:
        flat = np.minimum(flat, radial - dot_radius)
    return smooth_intersect(np.maximum(flat, edge + 0.01), np.abs(c) - WING_SPOT_HALF_HEIGHT, 0.002)


def wing_lobe_shade(points, leaves):
    """羽の頂点色（明暗だけ）。付け根は暗く、ふちの内側の帯と、羽脈と、模様のまわりは少し暗い。色そのものはエンジンの材質で決める。"""
    shade = np.ones(len(points), dtype=FLOAT)
    best = np.full(len(points), np.inf, dtype=FLOAT)
    for leaf in leaves:
        a, b, c, edge = leaf_fields(points, leaf)
        # 頂点がどの羽のものかは、いちばん近い羽で決める
        score = np.maximum(edge, np.abs(c) - leaf["half_thickness"] * 2.5)
        vein = lobe_veins(a, b, leaf)
        radial, ring_radius, _, _ = lobe_spot_fields(a, b, leaf)
        # 付け根から先へ向かって、だんだん明るくする
        value = 0.38 + 0.62 * smoothstep(0.0, 1.0, a / leaf["length"]) ** 0.8
        # ふちの内側の帯（縁取りの金のすぐ内側を、濃い色にする）
        value = value * (1.0 - 0.40 * (1.0 - smoothstep(0.0, WING_EDGE_BAND, -edge)))
        value = value * (1.0 - 0.40 * vein)
        # 模様の輪の内側を少し暗くして、目玉の模様に見せる
        value = value * (1.0 - 0.30 * (1.0 - smoothstep(ring_radius * 0.55, ring_radius, radial)))
        closer = score < best
        shade = np.where(closer, value, shade)
        best = np.where(closer, score, best)
    return shade


def wing_mount_distance(points):
    """羽の付け根の金の台座。平たい楕円の板に、小さな丸い玉を1つ載せる。"""
    plate = sd_ellipsoid(points - vec(0.0, 0.0, 0.004), WING_MOUNT_RADII)
    return smooth_union(plate, sd_sphere(points, (0.0, 0.0, 0.013), WING_MOUNT_GEM_RADIUS), 0.006)


def wing_sample_points(side):
    """羽の葉の面の上の点（羽の座標）。すき間の計算に使う。"""
    samples = []
    for leaf in make_wing_leaves(side):
        a, b = np.meshgrid(np.linspace(0.0, leaf["length"], 72), np.linspace(-leaf["width"] / 2.0, leaf["width"] / 2.0, 37))
        a = a.ravel().astype(FLOAT)
        b = b.ravel().astype(FLOAT)
        inside = sd_polygon(np.stack([a, b], axis=1), leaf["outline"]) <= 0.0
        a = a[inside]
        b = b[inside]
        # 葉の反り（leaf_fields の c が 0 になる所 = 葉の面のまん中）
        c = leaf["curl"] * (a / leaf["length"]) ** 2 * leaf["length"]
        samples.append(leaf["root"] + np.outer(a, leaf["u"]) + np.outer(b, leaf["v"]) + np.outer(c, leaf["w"]))
    return np.vstack(samples).astype(FLOAT)


def wing_to_body(points, side, angle, root=None, scale=1.0, sweep=0.0):
    """羽の座標の点を、体の座標へ運ぶ。GameView::AddPlayer の
    XMMatrixRotationZ(sign * angle) * XMMatrixTranslation(sign * WING_ROOT.x, WING_ROOT.y, WING_ROOT.z) と同じ計算。
    root・scale・sweep を渡すと、合体した猫の羽（AddFusedPlayer の
    XMMatrixScaling(scale) * XMMatrixRotationZ(sign * angle) * XMMatrixRotationY(sign * sweep) * XMMatrixTranslation(...)）と同じ計算になる。

    エンジンの (x, y, z) は Blender の (x, z, y)。エンジンの Z 軸まわりの回転は、Blender では Y 軸まわりで、X を Z（上）へ倒す向き。
    DirectXMath は「横ベクトル × 行列」なので、x' = x cos a - y sin a、y' = x sin a + y cos a（エンジンの x, y）。
    Y 軸まわりは x' = x cos s + z sin s、z' = -x sin s + z cos s（エンジンの x, z）。右の羽（+x）に s > 0 を掛けると、羽の先が後ろ（-z）へ流れる。
    """
    root = ENGINE_WING_ROOT if root is None else root
    a = side * angle
    s = side * sweep
    x = points[:, 0] * scale
    z = points[:, 2] * scale
    forward = points[:, 1] * scale
    flapped_x = x * math.cos(a) - z * math.sin(a)
    moved = np.empty_like(points)
    moved[:, 0] = flapped_x * math.cos(s) + forward * math.sin(s) + side * root[0]
    moved[:, 1] = -flapped_x * math.sin(s) + forward * math.cos(s) + root[2]
    moved[:, 2] = x * math.sin(a) + z * math.cos(a) + root[1]
    return moved


def body_to_wing(points, side, angle, root, scale=1.0, sweep=0.0):
    """wing_to_body の逆（体の座標の点を、羽の座標へ戻す）。羽どうしの距離を調べるのに使う。"""
    a = side * angle
    s = side * sweep
    x = points[:, 0] - side * root[0]
    forward = points[:, 1] - root[2]
    z = points[:, 2] - root[1]
    flapped_x = x * math.cos(s) - forward * math.sin(s)
    unswept_forward = x * math.sin(s) + forward * math.cos(s)
    local = np.empty_like(points)
    local[:, 0] = (flapped_x * math.cos(a) + z * math.sin(a)) / scale
    local[:, 1] = unswept_forward / scale
    local[:, 2] = (-flapped_x * math.sin(a) + z * math.cos(a)) / scale
    return local


def report_wing_clearance(cat, wings=None, label="wing clearance"):
    """羽ばたきの全部の角度で、羽の葉と、体（頭・耳・冠・首飾り・胸の葉・しっぽ・足）とのいちばん近い距離を出す。

    wings は（付け根（エンジンの座標）, 大きさの倍率, 基本の角度[, 後ろへ流す角度[, 羽ばたきのずれ]]）の並び。省くと、ふだんの猫の羽 1 組。
    距離は「葉の面のまん中」から「相手の表面」まで。葉の厚み（半分で約 0.005 m）と金のふち（0.005 m）より大きければ刺さっていない。
    """
    if wings is None:
        wings = ((ENGINE_WING_ROOT, 1.0, ENGINE_WING_REST_ANGLE),)
    parts = (("body", cat.distance), ("ruff", cat.ruff_distance), ("gold", cat.gold_distance))
    worst = (np.inf, 0.0, "", 0.0, None)
    for wing_index, wing in enumerate(wings):
        root, scale, rest_angle = wing[:3]
        sweep = wing[3] if len(wing) > 3 else 0.0
        for side in (1.0, -1.0):
            local = wing_sample_points(side)
            # 除く範囲は羽のモデルの座標で測る（羽を大きくして付けるときは、除く範囲も同じ倍率で大きくなる）
            far = length(local) > WING_CLEARANCE_ROOT_RADIUS
            local = local[far]
            for step in range(WING_CLEARANCE_STEPS):
                angle = rest_angle + ENGINE_WING_FLAP_ANGLE * (2.0 * step / (WING_CLEARANCE_STEPS - 1) - 1.0)
                moved = wing_to_body(local, side, angle, root, scale, sweep)
                for part_name, part_distance in parts:
                    distance = evaluate_in_chunks(part_distance, moved)
                    nearest = int(np.argmin(distance))
                    print(f"[{label}] wing {wing_index} side {side:+.0f} angle {angle:.3f} rad  {part_name:5s} min {float(distance[nearest]):+.4f} m "
                          f"at body ({moved[nearest, 0]:+.3f}, {moved[nearest, 1]:+.3f}, {moved[nearest, 2]:+.3f})")
                    if distance[nearest] < worst[0]:
                        worst = (float(distance[nearest]), angle, f"wing {wing_index} {part_name}", side, moved[nearest])
    print(f"[{label}] min distance = {worst[0]:+.4f} m at angle {worst[1]:.3f} rad (side {worst[3]:+.0f}, {worst[2]}, "
          f"body x,y,z = {worst[4][0]:+.3f}, {worst[4][1]:+.3f}, {worst[4][2]:+.3f}; root {WING_CLEARANCE_ROOT_RADIUS} m x scale excluded)")
    return worst[0]


# 羽どうしのすき間を調べるとき、羽ばたき 1 回を何段階に分けるか
WING_PAIR_TIME_STEPS = 32


def report_wing_pair_clearance(wings, label="wing pair clearance"):
    """同じ側の羽どうし（合体した猫の上の組と下の組）が、羽ばたきの 1 回の間ずっと重ならないかを数字で出す。

    wings は report_wing_clearance と同じ並び（5 つ目の値 = 羽ばたきのずれ）。ゲームと同じく、角度 = 基本の角度 + sin(時刻 + ずれ) × 振れ幅。
    距離は、片方の羽の葉の面の点から、もう片方の羽の葉の表面まで（葉の厚みを引いた後の距離）。
    """
    worst = (np.inf, 0.0, 0.0)
    for side in (1.0, -1.0):
        leaves_by_wing = [make_wing_leaves(side) for _ in wings]
        local = wing_sample_points(side)
        for step in range(WING_PAIR_TIME_STEPS):
            phase_time = 2.0 * math.pi * step / WING_PAIR_TIME_STEPS
            angles = [wing[2] + ENGINE_WING_FLAP_ANGLE * math.sin(phase_time + (wing[4] if len(wing) > 4 else 0.0)) for wing in wings]
            for i, wing_i in enumerate(wings):
                moved = wing_to_body(local, side, angles[i], wing_i[0], wing_i[1], wing_i[3] if len(wing_i) > 3 else 0.0)
                for j, wing_j in enumerate(wings):
                    if j == i:
                        continue
                    other = body_to_wing(moved, side, angles[j], wing_j[0], wing_j[1], wing_j[3] if len(wing_j) > 3 else 0.0)
                    distance = leaves_union(other, leaves_by_wing[j], wing_lobe_distance) * wing_j[1]
                    nearest = float(distance.min())
                    if nearest < worst[0]:
                        worst = (nearest, phase_time, side)
    print(f"[{label}] min distance = {worst[0]:+.4f} m (side {worst[2]:+.0f}, flap phase {worst[1]:.2f} rad, {WING_PAIR_TIME_STEPS} steps)")
    return worst[0]


def wing_bounds(side, padding):
    """羽の形がすっぽり入る箱（羽の座標）。羽の面の点の範囲に、付け根の台座と余白を足す。"""
    points = wing_sample_points(side)
    low = np.minimum(points.min(axis=0), -0.04) - padding
    high = np.maximum(points.max(axis=0), 0.04) + padding
    return tuple(low.tolist()), tuple(high.tolist())


def build_wing(name, side, target_triangles):
    leaves = make_wing_leaves(side)

    def distance(points):
        return leaves_union(points, leaves, wing_lobe_distance)

    low, high = wing_bounds(side, 0.03)
    obj = build_object(name, distance, low, high, WING_VOXEL, target_triangles, sharp_angle_deg=60.0)
    shade = wing_lobe_shade(get_positions(obj.data), leaves)
    set_colors(obj.data, np.repeat(shade[:, None], 3, axis=1))
    return obj


def build_wing_trim(name, side, target_triangles):
    leaves = make_wing_leaves(side)

    def distance(points):
        # 付け根の近くは体の毛にもぐるので、縁取りは少し先から始める。付け根には金の台座を置く。丸い模様も同じ金で付ける
        trim = leaves_union(points, leaves, lambda near, leaf: np.minimum(
            leaf_trim_distance(near, leaf, WING_TRIM_RADIUS, 0.045), wing_spot_distance(near, leaf)))
        return np.minimum(trim, wing_mount_distance(points))

    low, high = wing_bounds(side, 0.04)
    return build_object(name, distance, low, high, WING_VOXEL, target_triangles)


def build_cat_wing(seed):
    # 羽が耳・頭・体に刺さっていないかを、ゲームと同じ羽ばたきの角度で数字で確かめる（ログに出す）
    report_wing_clearance(CatShape(seed))
    return build_wing("cat_wing", 1.0, 9000)


def build_cat_wing_trim(seed):
    return build_wing_trim("cat_wing_trim", 1.0, 4800)


def build_cat_wing_left(seed):
    # 右の羽を X の反転で左に使うと面の裏表がひっくり返って光の当たり方がおかしくなるので、左は左で作っておく
    return build_wing("cat_wing_left", -1.0, 9000)


def build_cat_wing_trim_left(seed):
    return build_wing_trim("cat_wing_trim_left", -1.0, 4800)


# ---------- スライム ----------

# スライム（slime）と、ほかの敵の部品（enemy_*）は make_enemies.py で作る。
# 下の MODEL_BUILDERS には、乱数の種の番号をずらさないために名前だけ残してある（作る関数は None）


# ---------- 石の柱 ----------

PILLAR_HEIGHT = 2.6


def stone_colors(distance_function, mesh, noise, ground_contact=True):
    """石の頂点色。くぼみと地面ぎわを暗くし、場所ごとに明るさを少し変える。"""
    positions = get_positions(mesh)
    normals = get_vertex_normals(mesh)

    def with_ground(points):
        # 地面も「近くにある面」として数えると、地面ぎわが自然に暗くなる
        d = distance_function(points)
        return np.minimum(d, points[:, 2] + 0.02) if ground_contact else d

    occlusion = compute_occlusion(with_ground, positions, normals, (0.02, 0.05, 0.11))
    tone = 0.93 + noise.fbm(positions, 1.7, 3) * 0.20
    shade = np.clip((0.45 + 0.55 * occlusion) * tone, 0.0, 1.0)
    # 石の色味も、ごくわずかに変える（黄色っぽい所・灰色っぽい所）
    warm = noise.fbm(positions + 20.0, 0.9, 2)
    rgb = np.stack([shade * (1.0 + warm * 0.06), shade, shade * (1.0 - warm * 0.10)], axis=1)
    set_colors(mesh, rgb)


def build_pillar(seed):
    rng = np.random.default_rng(seed)
    noise = Noise3D(seed)

    # 胴は円筒の石（ドラム）を5つ積む。1つずつ、太さ・ずれ・傾きを少し変える
    drum_heights = [0.40, 0.36, 0.39, 0.35, 0.38]
    shaft_bottom = 0.32
    drums = []
    z = shaft_bottom
    for i, height in enumerate(drum_heights):
        taper = i / (len(drum_heights) - 1)
        drums.append({
            "center": vec(rng.uniform(-0.012, 0.012), rng.uniform(-0.012, 0.012), z + height / 2.0),
            "radius": 0.405 - 0.045 * taper + rng.uniform(-0.006, 0.006),
            "half_height": height / 2.0 + 0.004,
            "rotation": rotation(rng.uniform(-0.6, 0.6), rng.uniform(-0.6, 0.6), 0.0),
        })
        z += height
    shaft_top = z

    # 欠け。石ごとに「その石の角」を欠けさせる（となりの石は欠けないので、積んだ石らしく見える）。
    # ドラムは、上下のふちを斜め 45 度くらいにそぎ落とす
    for drum in drums:
        drum["chips"] = []
        for _ in range(rng.integers(2, 5)):
            angle = rng.uniform(0.0, 2.0 * math.pi)
            direction = vec(math.cos(angle), math.sin(angle), 0.0)
            vertical = rng.choice([-1.0, 1.0])
            edge = drum["center"] + direction * drum["radius"] + vec(0.0, 0.0, drum["half_height"] * vertical)
            drum["chips"].append(edge_chip(edge, direction + vec(0.0, 0.0, vertical * rng.uniform(0.7, 1.4)),
                                           rng.uniform(0.10, 0.26), rng.uniform(0.012, 0.060)))
    # 台座と柱頭の板は、角や辺のいくつかを欠けさせる（角の位置、外へ向かう向き、広がり、深さ）
    plinth_chips = [edge_chip(corner, outward, reach, depth) for corner, outward, reach, depth in (
        ((0.495, -0.495, 0.20), (1, -1, 1), 0.22, 0.070), ((-0.495, 0.495, 0.20), (-1, 1, 1), 0.13, 0.035),
        ((-0.20, 0.495, 0.20), (0, 1, 1), 0.20, 0.020), ((0.495, 0.10, 0.20), (1, 0, 1), 0.16, 0.016))]
    abacus_chips = [edge_chip(corner, outward, reach, depth) for corner, outward, reach, depth in (
        ((-0.50, -0.50, 2.41), (-1, -1, -1), 0.24, 0.075), ((0.50, 0.15, 2.60), (1, 0, 1), 0.17, 0.020),
        ((0.10, -0.50, 2.41), (0, -1, -1), 0.15, 0.018), ((0.50, 0.50, 2.60), (1, 1, 1), 0.16, 0.050),
        ((-0.50, 0.20, 2.60), (-1, 0, 1), 0.22, 0.016))]

    plinth_rotation = rotation(0.0, 0.0, 1.2)
    abacus_rotation = rotation(0.0, 0.0, -0.8)
    # 台座の上の丸い飾り（トルス）と、柱頭の広がる部分（エキヌス）の断面
    torus_profile = [(0.0, 0.18), (0.43, 0.18), (0.462, 0.215), (0.466, 0.255), (0.445, 0.300), (0.405, 0.325), (0.0, 0.325)]
    echinus_profile = [(0.0, shaft_top - 0.03), (0.362, shaft_top - 0.03), (0.385, shaft_top + 0.03), (0.430, shaft_top + 0.10),
                       (0.478, shaft_top + 0.165), (0.492, shaft_top + 0.215), (0.0, shaft_top + 0.215)]

    def distance(points):
        rough = chip_noise(points, noise)
        # 四角い台座（プリンス）
        plinth = sd_box(to_local(points, (0.004, -0.003, 0.10), plinth_rotation), (0.495, 0.495, 0.10), 0.016)
        d = apply_chips(plinth, points, plinth_chips, rough)
        d = smooth_union(d, sd_revolve(points, torus_profile) - 0.012, 0.012)
        for drum in drums:
            local = to_local(points, drum["center"], drum["rotation"])
            # つなぎ目は「すき間」ではなく、丸めた角どうしが作る溝として表す（細いすき間は格子でつぶれるため）
            stone = sd_cylinder(local, drum["radius"], drum["half_height"], 0.016)
            d = np.minimum(d, apply_chips(stone, points, drum["chips"], rough))
        # 柱頭。広がる部分（エキヌス）の上に、四角い板（アバクス）
        d = smooth_union(d, sd_revolve(points, echinus_profile) - 0.010, 0.010)
        abacus = sd_box(to_local(points, (-0.003, 0.004, PILLAR_HEIGHT - 0.095), abacus_rotation), (0.50, 0.50, 0.095), 0.014)
        d = np.minimum(d, apply_chips(abacus, points, abacus_chips, rough))

        d = d + weathering(points, noise)
        # 上と下は、ぴったり平らに切る（下は地面、上はかがり火の器を載せる面）
        return np.maximum(np.maximum(d, -points[:, 2]), points[:, 2] - PILLAR_HEIGHT)

    obj = build_object("pillar", distance, (-0.56, -0.56, -0.05), (0.56, 0.56, 2.66), 0.009, 16000, sharp_angle_deg=42.0)
    stone_colors(distance, obj.data, noise)
    return obj


# ---------- かがり火の器と炭 ----------

BRAZIER_RIM_RADIUS = 0.478
BRAZIER_RIM_HEIGHT = 0.425

# 器の内側の面（半径, 高さ）。炭を器の中に収めるのにも使う
BRAZIER_INNER_CURVE = [(0.462, 0.430), (0.448, 0.372), (0.402, 0.300), (0.335, 0.238), (0.245, 0.192), (0.120, 0.170), (0.0, 0.166)]


def build_brazier(seed):
    noise = Noise3D(seed)
    outer_curve = [(0.0, 0.118), (0.150, 0.122), (0.268, 0.152), (0.362, 0.210), (0.430, 0.288), (0.474, 0.368), (0.490, 0.430)]
    bowl_profile = outer_curve + BRAZIER_INNER_CURVE
    foot_profile = [(0.0, 0.0), (0.205, 0.0), (0.215, 0.018), (0.200, 0.040), (0.150, 0.062), (0.118, 0.100), (0.125, 0.140), (0.0, 0.140)]
    strap_count = 4

    def distance(points):
        # たたいて作った鉄の器なので、真円からわずかにゆがませる（ふちが波打つ・少し楕円）
        angle = np.arctan2(points[:, 1], points[:, 0])
        radius = np.sqrt(points[:, 0] ** 2 + points[:, 1] ** 2)
        warped = points.copy()
        warped[:, 2] -= 0.007 * np.sin(angle * 2.0 + 0.8) * (radius / BRAZIER_RIM_RADIUS) ** 2
        warped[:, 0] *= 1.012

        d = sd_revolve(warped, bowl_profile) - 0.004
        # 厚みのある縁（丸い輪）
        rim_radial = np.sqrt(warped[:, 0] ** 2 + warped[:, 1] ** 2) - BRAZIER_RIM_RADIUS
        rim = np.sqrt(rim_radial ** 2 + (warped[:, 2] - BRAZIER_RIM_HEIGHT) ** 2) - 0.030
        d = smooth_union(d, rim, 0.012)
        d = smooth_union(d, sd_revolve(warped, foot_profile) - 0.006, 0.020)
        # 胴を一周する帯
        band_radial = np.sqrt(warped[:, 0] ** 2 + warped[:, 1] ** 2) - 0.445
        band = np.sqrt((band_radial * 1.0) ** 2 + ((warped[:, 2] - 0.315) * 0.55) ** 2) - 0.016
        d = smooth_union(d, band, 0.008)

        # 外側の縦の当て金と、びょう
        for i in range(strap_count):
            strap_angle = 2.0 * math.pi * i / strap_count + 0.4
            direction = vec(math.cos(strap_angle), math.sin(strap_angle), 0.0)
            tangent = vec(-direction[1], direction[0], 0.0)
            joints = [direction * r + vec(0.0, 0.0, z) for r, z in ((0.155, 0.112), (0.275, 0.146), (0.372, 0.205), (0.442, 0.284), (0.486, 0.365))]
            # 当て金は平たい帯。横方向に引きのばした座標で棒を作ると、平たくなる
            flat = warped + np.outer(warped @ tangent, tangent) * (1.0 / 2.6 - 1.0)
            strap = sd_chain(flat, joints, [0.014] * len(joints), 0.01)
            d = smooth_union(d, strap, 0.006)
            for r, z in ((0.330, 0.168), (0.474, 0.330)):
                d = smooth_union(d, sd_sphere(warped, direction * (r + 0.008) + vec(0.0, 0.0, z), 0.016), 0.004)

        # たたいた跡の浅いへこみ
        return d + noise.fbm(points, 15.0, 2) * 0.004 + noise.fbm(points + 7.0, 4.0, 2) * 0.006

    obj = build_object("brazier", distance, (-0.56, -0.56, -0.03), (0.56, 0.56, 0.50), 0.0045, 14000, smooth_iterations=1, sharp_angle_deg=55.0)
    mesh = obj.data
    positions = get_positions(mesh)
    normals = get_vertex_normals(mesh)
    positions[:, 2] -= positions[:, 2].min()
    set_positions(mesh, positions)

    # 器の内側は、すすで黒い。外側は、くぼみだけ少し暗くする
    occlusion = compute_occlusion(distance, positions, normals, (0.012, 0.03, 0.06))
    radius = np.sqrt(positions[:, 0] ** 2 + positions[:, 1] ** 2)
    inside = smoothstep(0.0, 0.03, BRAZIER_RIM_RADIUS - 0.012 - radius) * smoothstep(0.15, 0.19, positions[:, 2]) * smoothstep(-0.2, 0.3, normals[:, 2])
    shade = (0.50 + 0.50 * occlusion) * (1.0 - 0.55 * inside) * (0.92 + noise.fbm(positions, 6.0, 3) * 0.3)
    set_colors(mesh, np.repeat(shade[:, None], 3, axis=1))
    return obj


def build_brazier_coals(seed):
    rng = np.random.default_rng(seed)
    noise = Noise3D(seed)

    # 炭のかたまりを、真ん中が少し高い山になるように積む
    lumps = []
    for _ in range(80):
        radius = 0.38 * math.sqrt(rng.uniform(0.0, 1.0))
        angle = rng.uniform(0.0, 2.0 * math.pi)
        height = 0.300 + 0.050 * (1.0 - (radius / 0.38) ** 2) + rng.uniform(-0.012, 0.016)
        center = vec(math.cos(angle) * radius, math.sin(angle) * radius, height)
        half_size = vec(rng.uniform(0.030, 0.070), rng.uniform(0.024, 0.045), rng.uniform(0.022, 0.040))
        lump = make_rock(rng, center, half_size, 2, (rng.uniform(-40, 40), rng.uniform(-40, 40), rng.uniform(0, 180)))
        # かたまりの影響が届く範囲。これより遠い点は計算を省く
        lump["reach"] = float(np.linalg.norm(half_size)) + 0.05
        lumps.append(lump)
    cavity_profile = BRAZIER_INNER_CURVE[::-1] + [(0.462, 0.70), (0.0, 0.70)]

    def distance(points):
        # かたまりのすき間から器の底が見えないように、下に平たい山を敷く
        d = sd_ellipsoid(points - vec(0.0, 0.0, 0.262), (0.44, 0.44, 0.070))
        for lump in lumps:
            near = np.nonzero(length(points - lump["center"]) < lump["reach"])[0]
            if len(near) > 0:
                d[near] = np.minimum(d[near], rock_distance(points[near], lump, noise))
        d = d + noise.fbm(points, 18.0, 2) * 0.006
        # 器の内側の形で切って、器からはみ出さないようにする（すき間が出ないよう、5mm だけ器にめり込ませる）
        d = smooth_intersect(d, sd_revolve(points, cavity_profile) - 0.005, 0.004)
        # 見えない下側は切り落とす
        return np.maximum(d, 0.240 - points[:, 2])

    obj = build_object("brazier_coals", distance, (-0.50, -0.50, 0.20), (0.50, 0.50, 0.46), 0.005, 6000, sharp_angle_deg=62.0)
    mesh = obj.data
    positions = get_positions(mesh)
    occlusion = compute_occlusion(distance, positions, get_vertex_normals(mesh), (0.01, 0.025))
    shade = 0.35 + 0.65 * occlusion
    set_colors(mesh, np.repeat(shade[:, None], 3, axis=1))
    return obj


# ---------- 瓦礫 ----------

def make_rock(rng, center, half_size, cut_count, yaw_pitch_roll=None):
    """割れた石1つぶんの設定を作る。もとは角を落とした切り石で、それを何枚かの割れ面で切る。"""
    half_size = np.asarray(half_size, dtype=FLOAT)
    if yaw_pitch_roll is None:
        yaw_pitch_roll = (rng.uniform(-25, 25), rng.uniform(-25, 25), rng.uniform(0, 360))
    cuts = []
    for _ in range(cut_count):
        normal = normalized(rng.normal(size=3))
        # 割れ面は、石の中心から「大きさの 3～7 割」離れた所を通す（深く切りすぎると石がなくなる）
        cuts.append((normal, float(np.abs(normal) @ half_size) * rng.uniform(0.30, 0.70)))
    return {"center": np.asarray(center, dtype=FLOAT), "half_size": half_size, "rotation": rotation(*yaw_pitch_roll), "cuts": cuts,
            "offset": rng.uniform(0.0, 50.0)}


# 石のでこぼこの細かさは「幅 60cm くらいの石」に合わせてある。小さい石は、この大きさとの比で細かくする
ROCK_REFERENCE_SIZE = 0.6


def rock_distance(points, rock, noise):
    # 石の大きさに合わせて座標を拡大してから計算する（小さい石にも、大きさに見合ったでこぼこが付く）
    scale = float(rock["half_size"].max()) * 2.0 / ROCK_REFERENCE_SIZE
    local = to_local(points, rock["center"], rock["rotation"]) / scale
    seed_shift = rock["offset"]
    # 切り石として整えられていた面。角は面取りされている
    d = sd_box(local, rock["half_size"] / scale, 0.020)
    d = d + noise.fbm(local + seed_shift, 3.0, 3) * 0.022
    for normal, offset in rock["cuts"]:
        # 割れた面は、ざらざらで少しうねっている
        rough = noise.fbm(local + seed_shift, 4.5, 3) * 0.08 + noise.fbm(local + seed_shift + 9.0, 13.0, 2) * 0.020
        d = smooth_intersect(d, local @ normal - offset / scale + rough, 0.008)
    return d * scale


def build_rubble(name, seed, rocks_spec, bounds_min, bounds_max, voxel, target_triangles):
    rng = np.random.default_rng(seed)
    noise = Noise3D(seed)
    rocks = [make_rock(rng, *spec) for spec in rocks_spec]

    def distance(points):
        d = None
        for rock in rocks:
            rock_d = rock_distance(points, rock, noise)
            d = rock_d if d is None else np.minimum(d, rock_d)
        d = d + weathering(points, noise, 0.5)
        # 地面より下は切り落とす（少し埋まっているように見える）
        return np.maximum(d, -points[:, 2])

    obj = build_object(name, distance, bounds_min, bounds_max, voxel, target_triangles, sharp_angle_deg=38.0)
    stone_colors(distance, obj.data, noise)
    center_on_ground(obj.data)
    return obj


def build_rubble_a(seed):
    # 大：壁から落ちた大きな切り石が斜めに倒れ、小さいかけらが寄りかかっている
    rocks = [((0.00, 0.00, 0.17), (0.40, 0.25, 0.20), 3, (9.0, -14.0, 18.0)),
             ((0.36, -0.26, 0.09), (0.17, 0.13, 0.11), 3, (20.0, 12.0, 70.0)),
             ((-0.33, 0.27, 0.06), (0.11, 0.09, 0.08), 2, (-15.0, 25.0, 130.0))]
    return build_rubble("rubble_a", seed, rocks, (-0.62, -0.55, -0.04), (0.66, 0.52, 0.50), 0.006, 5000)


def build_rubble_b(seed):
    # 中：3つの石が積み重なった小山
    rocks = [((-0.10, 0.02, 0.12), (0.22, 0.17, 0.14), 3, (-8.0, 10.0, 40.0)),
             ((0.19, -0.06, 0.09), (0.16, 0.13, 0.10), 3, (16.0, -8.0, 100.0)),
             ((0.03, 0.05, 0.27), (0.13, 0.11, 0.08), 2, (24.0, 14.0, 10.0))]
    return build_rubble("rubble_b", seed, rocks, (-0.46, -0.36, -0.04), (0.48, 0.36, 0.44), 0.005, 4000)


def build_rubble_c(seed):
    # 小：角ばったかけら1つと、小石2つ
    rocks = [((0.00, 0.00, 0.07), (0.13, 0.10, 0.09), 3, (12.0, -18.0, 30.0)),
             ((0.15, 0.09, 0.03), (0.05, 0.04, 0.035), 2, (30.0, 10.0, 80.0)),
             ((-0.14, -0.08, 0.025), (0.04, 0.035, 0.03), 2, (-20.0, 15.0, 150.0))]
    return build_rubble("rubble_c", seed, rocks, (-0.24, -0.20, -0.03), (0.26, 0.20, 0.22), 0.0035, 2000)


# ---------- 倒れて割れた柱 ----------

def build_broken_column(seed):
    noise = Noise3D(seed)
    drum_radius = 0.37

    # ドラム1：ほぼ形が残っていて、片方の端が斜めに割れている。横倒し（円柱の軸を X 方向へ寝かせる）
    rotation1 = rotation(0.0, 0.0, 7.0) @ rotation(0.0, 90.0, 0.0)
    center1 = vec(-0.30, 0.02, drum_radius - 0.025)
    # ドラム2：縦に大きく割れた半分。少し離れて、向きがずれて転がっている
    rotation2 = rotation(0.0, 0.0, -13.0) @ rotation(0.0, 96.0, 0.0)
    center2 = vec(0.37, -0.05, drum_radius - 0.06)
    # 端の角の欠け（角の位置、外へ向かう向き、広がり、深さ）
    chips = [edge_chip((-0.61, -0.10, 0.70), (-1.0, -0.3, 1.0), 0.22, 0.050), edge_chip((-0.02, 0.28, 0.58), (0.4, 0.7, 0.8), 0.16, 0.030),
             edge_chip((-0.60, 0.33, 0.18), (-1.0, 0.8, -0.3), 0.16, 0.035), edge_chip((0.58, 0.26, 0.24), (1.0, 0.8, 0.0), 0.14, 0.030)]

    def distance(points):
        local1 = to_local(points, center1, rotation1)
        d1 = sd_cylinder(local1, drum_radius, 0.31, 0.018)
        break1 = points @ normalized((0.93, 0.20, -0.30)) - (-0.04) + noise.fbm(points, 4.0, 3) * 0.09 + noise.fbm(points + 4.0, 17.0, 2) * 0.016
        d1 = smooth_intersect(d1, break1, 0.010)

        local2 = to_local(points, center2, rotation2)
        d2 = sd_cylinder(local2, drum_radius * 0.985, 0.24, 0.018)
        break2 = (points - center2) @ normalized((0.45, 0.35, 0.82)) - 0.20 + noise.fbm(points + 13.0, 3.6, 3) * 0.10 + noise.fbm(points + 2.0, 16.0, 2) * 0.016
        d2 = smooth_intersect(d2, break2, 0.010)
        break3 = -(points - center2) @ normalized((0.95, -0.25, 0.15)) - 0.21 + noise.fbm(points + 23.0, 5.0, 3) * 0.05
        d2 = smooth_intersect(d2, break3, 0.010)

        d = np.minimum(d1, d2) + weathering(points, noise)
        d = apply_chips(d, points, chips, chip_noise(points, noise))
        return np.maximum(d, -points[:, 2])

    obj = build_object("broken_column", distance, (-0.72, -0.50, -0.04), (0.72, 0.50, 0.80), 0.0075, 8000, sharp_angle_deg=42.0)
    stone_colors(distance, obj.data, noise)
    center_on_ground(obj.data)
    return obj


# ---------- 壁の笠石 ----------

WALL_CAP_SIZE = (1.0, 0.84, 0.14)


def build_wall_cap(seed):
    noise = Noise3D(seed)
    # 並べたときに石と石の境目が見えるよう、幅は 1.0 よりわずかに短くする
    half = vec(WALL_CAP_SIZE[0] / 2.0 - 0.004, WALL_CAP_SIZE[1] / 2.0, WALL_CAP_SIZE[2] / 2.0)
    chamfer_long = 0.040
    chamfer_short = 0.014
    # 角の欠け（角の位置、外へ向かう向き、広がり、深さ）
    chips = [edge_chip((0.31, -0.40, 0.12), (0.0, -1.0, 1.0), 0.10, 0.016), edge_chip((-0.49, 0.40, 0.12), (-1.0, 1.0, 1.0), 0.09, 0.030),
             edge_chip((-0.16, 0.40, 0.12), (0.0, 1.0, 1.0), 0.07, 0.010), edge_chip((0.49, -0.10, 0.13), (1.0, 0.0, 1.0), 0.06, 0.012),
             edge_chip((-0.36, -0.42, 0.02), (0.0, -1.0, -0.6), 0.08, 0.014)]

    def distance(points):
        local = points - vec(0.0, 0.0, half[2])
        d = sd_box(local, half, 0.008)
        # 上の角を斜めに落とす（面取り）。長い辺は大きく、石どうしが接する短い辺は小さく
        inverse_sqrt2 = 1.0 / math.sqrt(2.0)
        chamfer_y = (np.abs(local[:, 1]) + local[:, 2] - (half[1] + half[2] - chamfer_long)) * inverse_sqrt2
        chamfer_x = (np.abs(local[:, 0]) + local[:, 2] - (half[0] + half[2] - chamfer_short)) * inverse_sqrt2
        d = smooth_intersect(d, chamfer_y, 0.006)
        d = smooth_intersect(d, chamfer_x, 0.006)
        # 上面は、雨で真ん中がわずかにすり減っている
        d = d + weathering(points, noise, 0.55)
        d = apply_chips(d, points, chips, chip_noise(points, noise), 0.005)
        return np.maximum(d, -points[:, 2])

    obj = build_object("wall_cap", distance, (-0.53, -0.45, -0.03), (0.53, 0.45, 0.18), 0.0045, 2000, sharp_angle_deg=35.0)
    stone_colors(distance, obj.data, noise, ground_contact=False)
    return obj


# ---------- 確認用の画像 ----------

PREVIEW_VIEW_SIZE = 560
PREVIEW_VIEWS = [("side", (1.0, 0.0, 0.08)), ("front", (0.0, 1.0, 0.08)), ("top", (0.62, 0.62, 0.48))]


def setup_preview_scene():
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.render.resolution_x = PREVIEW_VIEW_SIZE
    scene.render.resolution_y = PREVIEW_VIEW_SIZE
    scene.render.image_settings.file_format = "PNG"
    scene.view_settings.view_transform = "Standard"
    shading = scene.display.shading
    shading.light = "STUDIO"
    shading.color_type = "VERTEX"
    shading.show_cavity = True
    shading.cavity_type = "BOTH"
    shading.show_shadows = True
    shading.shadow_intensity = 0.35
    scene.display.render_aa = "8"
    world = bpy.data.worlds.new("preview_world")
    world.color = (0.16, 0.17, 0.20)
    scene.world = world
    camera_data = bpy.data.cameras.new("preview_camera")
    camera_data.type = "ORTHO"
    camera_data.clip_end = 100.0
    camera = bpy.data.objects.new("preview_camera", camera_data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    return camera




def get_world_positions(obj):
    """オブジェクトの置き場所・回転を反映した頂点の位置。"""
    matrix = np.array(obj.matrix_world, dtype=FLOAT)
    return get_positions(obj.data) @ matrix[:3, :3].T + matrix[:3, 3]


def render_preview(objects, camera, file_name, front_limit=None):
    """モデルを横・前・斜め上から描いて、3枚を横に並べた1枚の png にする。

    front_limit を渡すと、それより前（Y が大きい側）だけが収まるように寄って写す（顔の確認用）。
    """
    scene = bpy.context.scene
    for other in scene.objects:
        if other.type == "MESH":
            other.hide_render = other not in objects
    bpy.context.view_layer.update()
    positions = np.vstack([get_world_positions(o) for o in objects])
    if front_limit is not None:
        positions = positions[positions[:, 1] > front_limit]
    low = positions.min(axis=0)
    high = positions.max(axis=0)
    center = Vector(((low + high) / 2.0).tolist())

    images = []
    for view_name, direction in PREVIEW_VIEWS:
        offset = Vector(direction).normalized()
        camera.location = center + offset * 20.0
        orientation = (-offset).to_track_quat("-Z", "Y")
        camera.rotation_euler = orientation.to_euler()
        # カメラから見た横と縦の広がりを測って、ちょうど収まる大きさで写す
        right = np.array(orientation @ Vector((1.0, 0.0, 0.0)), dtype=FLOAT)
        upward = np.array(orientation @ Vector((0.0, 1.0, 0.0)), dtype=FLOAT)
        relative = positions - np.array(center, dtype=FLOAT)
        camera.data.ortho_scale = float(max(np.ptp(relative @ right), np.ptp(relative @ upward))) * 1.08
        path = os.path.join(PREVIEW_DIR, f"_{file_name}_{view_name}.png")
        scene.render.filepath = path
        bpy.ops.render.render(write_still=True)
        image = bpy.data.images.load(path)
        pixels = np.empty(image.size[0] * image.size[1] * 4, dtype=FLOAT)
        image.pixels.foreach_get(pixels)
        images.append(pixels.reshape(image.size[1], image.size[0], 4))
        bpy.data.images.remove(image)
        os.remove(path)

    sheet = np.concatenate(images, axis=1)
    result = bpy.data.images.new("preview_sheet", sheet.shape[1], sheet.shape[0])
    result.pixels.foreach_set(sheet.ravel())
    result.filepath_raw = os.path.join(PREVIEW_DIR, f"{file_name}.png")
    result.file_format = "PNG"
    result.save()
    bpy.data.images.remove(result)


# 確認用の画像で、部品に付ける色（1P の配色）。書き出すファイルには影響しない
PREVIEW_TINTS = {
    "cat_body": (0.15, 0.14, 0.18), "cat_eyes": (0.62, 0.28, 1.00), "cat_gold": (1.00, 0.72, 0.25), "cat_gems": (0.60, 0.22, 1.00),
    "cat_ruff": (0.62, 0.28, 1.00), "cat_wing": (0.66, 0.32, 1.00), "cat_wing_left": (0.66, 0.32, 1.00),
    "cat_wing_trim": (1.00, 0.72, 0.25), "cat_wing_trim_left": (1.00, 0.72, 0.25),
}


def render_cat_preview(built, camera):
    """猫の部品を全部組み合わせて、1P の色を付けた姿を描く（お手本と見比べる用）。"""
    cat_names = [name for name in built if name.startswith("cat_")]
    for name in cat_names:
        mesh = built[name].data
        tint = PREVIEW_TINTS.get(name)
        if tint is not None:
            attribute = mesh.color_attributes.get("Col")
            colors = np.ones(len(mesh.vertices) * 4, dtype=FLOAT)
            if attribute is not None:
                attribute.data.foreach_get("color", colors)
            set_colors(mesh, colors.reshape(-1, 4)[:, :3] * vec(*tint))

    # 羽は付け根が原点なので、ゲームと同じ付け根・基本の角度で置く
    for name in cat_names:
        if "wing" in name:
            side = -1.0 if name.endswith("_left") else 1.0
            built[name].location = Vector((side * ENGINE_WING_ROOT[0], ENGINE_WING_ROOT[2], ENGINE_WING_ROOT[1]))
            built[name].rotation_euler = (0.0, -side * ENGINE_WING_REST_ANGLE, 0.0)

    objects = [built[name] for name in cat_names]
    render_preview(objects, camera, "cat_full")
    render_preview(objects, camera, "cat_face", front_limit=0.13)


# ---------- ここから実行 ----------

# 名前 → 作る関数。並び順がそのまま乱数の種の番号になるので、新しいモデルは必ず最後に足すこと
# （途中に足すと、後ろのモデルの欠け方や石の形が変わってしまう）
MODEL_BUILDERS = [
    ("cat_body", build_cat_body),
    ("cat_eyes", build_cat_eyes),
    ("slime", None),  # make_enemies.py に移した
    ("pillar", build_pillar),
    ("brazier", build_brazier),
    ("brazier_coals", build_brazier_coals),
    ("rubble_a", build_rubble_a),
    ("rubble_b", build_rubble_b),
    ("rubble_c", build_rubble_c),
    ("broken_column", build_broken_column),
    ("wall_cap", build_wall_cap),
    ("cat_skin", build_cat_skin),
    ("cat_gold", build_cat_gold),
    ("cat_gems", build_cat_gems),
    ("cat_ruff", build_cat_ruff),
    ("cat_wing", build_cat_wing),
    ("cat_wing_trim", build_cat_wing_trim),
    ("cat_wing_left", build_cat_wing_left),
    ("cat_wing_trim_left", build_cat_wing_trim_left),
    ("cat_whiskers", build_cat_whiskers),
]

# 猫の部品はどれも同じ体の形から作るので、体と同じ種を使う
SHARED_SEED_NAME = "cat_body"
SHARED_SEED_PREFIX = "cat_"


def parse_arguments():
    """「--」より後ろの引数を読む。"""
    arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    only = None
    preview = False
    for i, argument in enumerate(arguments):
        if argument == "--only" and i + 1 < len(arguments):
            only = arguments[i + 1].split(",")
        if argument == "--preview":
            preview = True
    return only, preview


def main():
    only, preview = parse_arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    camera = None
    if preview:
        os.makedirs(PREVIEW_DIR, exist_ok=True)
        camera = setup_preview_scene()

    names = [name for name, _ in MODEL_BUILDERS]
    built = {}
    for name, builder in MODEL_BUILDERS:
        # --only cat と書くと、猫の部品を全部作り直す
        if only is not None and name not in only and not ("cat" in only and name.startswith(SHARED_SEED_PREFIX)):
            continue
        # 別のスクリプトに移したモデル（スライム）は、ここでは作らない
        if builder is None:
            continue
        start = time.time()
        seed_name = SHARED_SEED_NAME if name.startswith(SHARED_SEED_PREFIX) else name
        obj = builder([RANDOM_SEED, names.index(seed_name)])
        built[name] = obj
        export_fbx(obj.data, model_source_path(name))
        print(f"[build] {name} done in {time.time() - start:.1f} s")
        if preview:
            render_preview([obj], camera, name)

    if preview and "cat_body" in built:
        render_cat_preview(built, camera)


# ほかのスクリプト（make_rat.py）から道具として読み込まれたときは、何も作らない
if __name__ == "__main__":
    main()
