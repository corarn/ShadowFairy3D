# -*- coding: utf-8 -*-
"""ShadowFairy3D で使う3Dモデルを全部作って、独自形式 .sfm に書き出す。

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/make_models.py
    blender -b -P tools/blender/make_models.py -- --only cat_body,cat_eyes   … 一部だけ作り直す
    blender -b -P tools/blender/make_models.py -- --preview                  … 確認用の画像も出す（captures/models/）

形の作り方:
    1. 形を「距離の式」で書く。空間のどの点についても「表面までの距離（中はマイナス）」を返す関数を作る。
       球・箱・円すいなどの式を、なめらかにつなぐ（smooth_union）と、継ぎ目のない一体の形になる。
    2. 空間を細かい格子に区切って距離を調べ、プラスとマイナスの境目に面を張る（surface_nets）。
    3. Blender の機能で三角形を減らし（Decimate）、法線を計算する。
    4. 座標をエンジン用（左手系・Y が上）に直して .sfm に書く（export_sfm）。

乱数の種は固定してあるので、何度実行しても同じファイルができる。
"""
import math
import os
import struct
import sys
import time

import bpy
import numpy as np
from mathutils import Euler, Vector

# ---------- 設定 ----------

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_DIR = os.path.normpath(os.path.join(SCRIPT_DIR, "..", ".."))
MODEL_DIR = os.path.join(PROJECT_DIR, "assets", "models")
PREVIEW_DIR = os.path.join(PROJECT_DIR, "captures", "models")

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


# ---------- 猫 ----------

class CatShape:
    """妖精猫の形。体と目で同じ形を使うので、クラスにまとめてある。

    座標は Blender のもの（X = 左右、Y = 前、Z = 上）。単位は m。鼻先からおしりまでが約 0.8。
    """

    # 頭の中心と、上を向かせる角度。顔の部品は「頭を基準にした座標」で書く
    HEAD_CENTER = (0.0, 0.320, 0.135)
    HEAD_PITCH_DEG = 10.0

    # 頭の大きさの倍率。顔の部品の数字はそのままで、頭全体を大きくできる（子猫らしい、頭の大きい体つきにする）
    HEAD_SCALE = 1.2

    # 目の中心（頭を基準にした座標。X がプラス側の目のもので、反対側の目は X の符号を逆にする）と大きさ
    EYE_CENTER = (0.048, 0.098, 0.010)
    EYE_HALF_WIDTH = 0.030
    EYE_HALF_HEIGHT = 0.023
    EYE_TILT_DEG = 14.0

    # 鼻（頭を基準にした座標）。形と、ピンクに塗る範囲の両方で使う
    NOSE_CENTER = (0.0, 0.124, -0.023)
    NOSE_RADII = (0.014, 0.009, 0.010)

    def __init__(self, noise):
        self.noise = noise
        self.head_rotation = rotation(self.HEAD_PITCH_DEG, 0.0, 0.0)

        # しっぽは、後ろへ伸びてからゆるく上がる。少し横へ流して、左右対称にしない
        self.tail_joints = spline_points([
            (0.000, -0.260, 0.040), (0.004, -0.370, 0.035), (0.014, -0.470, 0.065),
            (0.030, -0.558, 0.125), (0.038, -0.618, 0.205), (0.030, -0.652, 0.290)], 14)
        # しっぽは、付け根より真ん中が少し太い（毛がふさふさしている）
        along = np.linspace(0.0, 1.0, len(self.tail_joints))
        self.tail_radii = 0.034 + 0.010 * np.sin(along * math.pi) ** 0.8 - 0.008 * along

        # 足。関節を上から順に（付け根 → ひじ/ひざ → 手首/かかと → 指の付け根）。左右で少し変えてある
        self.legs = []
        for side, front_shift, hind_shift in ((1.0, 0.018, -0.010), (-1.0, -0.006, 0.012)):
            # 前足は、ひじを後ろへ引いて手首を曲げ、手先をだらんと下げる（抱き上げられた猫の手の形）
            front = [vec(side * 0.066, 0.150, -0.040), vec(side * 0.078, 0.092 + front_shift * 0.3, -0.118),
                     vec(side * 0.074, 0.186 + front_shift, -0.140), vec(side * 0.074, 0.204 + front_shift, -0.186)]
            # 後ろ足は、ひざを前・かかとを後ろに折りたたむ
            hind = [vec(side * 0.075, -0.170, -0.040), vec(side * 0.092, -0.070 + hind_shift * 0.5, -0.125),
                    vec(side * 0.088, -0.170 + hind_shift, -0.165), vec(side * 0.088, -0.110 + hind_shift, -0.212)]
            self.legs.append({"joints": front, "radii": [0.064, 0.045, 0.032, 0.030], "paw": front[3] + vec(0.0, 0.006, -0.012),
                              "paw_radii": (0.038, 0.046, 0.032), "paw_pitch": -60.0})
            self.legs.append({"joints": hind, "radii": [0.092, 0.056, 0.033, 0.030], "paw": hind[3] + vec(0.0, 0.016, -0.006),
                              "paw_radii": (0.037, 0.048, 0.030), "paw_pitch": -25.0})

        # 耳。base = 付け根、up = 耳の先へ向かう向き、facing = 耳の穴が向く向き（どれも頭を基準にした座標）
        self.ears = []
        for side, lean in ((1.0, 0.34), (-1.0, 0.30)):
            up = normalized((side * lean, -0.06, 0.94))
            facing = np.array([side * 0.55, 0.83, 0.0], dtype=FLOAT)
            facing = normalized(facing - (facing @ up) * up)
            across = np.cross(up, facing)
            self.ears.append({"base": vec(side * 0.070, -0.012, 0.066), "up": up, "facing": facing, "across": across})

    def head_local(self, points):
        return to_local(points, self.HEAD_CENTER, self.head_rotation) / self.HEAD_SCALE

    def head_to_world(self, local_point):
        scaled = np.asarray(local_point, dtype=FLOAT) * self.HEAD_SCALE
        return scaled @ self.head_rotation.T + np.asarray(self.HEAD_CENTER, dtype=FLOAT)

    def ear_coordinates(self, head_points, ear):
        """耳を基準にした座標（横・付け根から先へ・穴の向き）と、耳の輪郭・曲がった板の距離を返す。"""
        q = head_points - ear["base"]
        a = q @ ear["across"]
        b = q @ ear["up"]
        c = q @ ear["facing"]
        # 輪郭は、角を丸めた三角形
        outline = sd_polygon(np.stack([a, b], axis=1), [(-0.046, -0.022), (0.046, -0.022), (0.0, 0.086)]) - 0.012
        # 耳はスプーンのように、穴の側へ少し丸まっている。大きな球の殻の一部として作る
        shell_radius = 0.075
        shell = np.sqrt(a * a + ((b - 0.030) * 0.5) ** 2 + (c - 0.070) ** 2) - shell_radius
        # 球の殻は反対側にもあるので、耳の近くだけを残す
        shell = np.where(np.abs(c) < 0.035, shell, 1.0)
        return outline, shell

    def head_distance(self, points):
        h = self.head_local(points)
        d = sd_ellipsoid(h, (0.118, 0.108, 0.098))
        for side in (1.0, -1.0):
            # ほお。顔の下半分を横に広くすると、子猫っぽい丸い顔になる
            d = smooth_union(d, sd_ellipsoid(h - vec(side * 0.066, 0.030, -0.028), (0.052, 0.054, 0.046)), 0.035)
        # 鼻すじ・口もと（マズル）・ひげの付け根のふくらみ・あご
        d = smooth_union(d, sd_round_cone(h, (0.0, 0.080, 0.012), (0.0, 0.113, -0.019), 0.034, 0.017), 0.025)
        d = smooth_union(d, sd_ellipsoid(h - vec(0.0, 0.086, -0.036), (0.044, 0.035, 0.031)), 0.022)
        for side in (1.0, -1.0):
            d = smooth_union(d, sd_sphere(h, (side * 0.021, 0.102, -0.040), 0.024), 0.012)
        d = smooth_union(d, sd_sphere(h, (0.0, 0.084, -0.057), 0.018), 0.014)
        d = smooth_union(d, sd_ellipsoid(h - vec(*self.NOSE_CENTER), self.NOSE_RADII), 0.006)
        for side in (1.0, -1.0):
            # 目のくぼみ
            d = smooth_subtract(d, sd_sphere(h, (side * self.EYE_CENTER[0], 0.122, self.EYE_CENTER[2]), 0.030), 0.020)
        for ear in self.ears:
            outline, shell = self.ear_coordinates(h, ear)
            ear_distance = smooth_intersect(outline, np.abs(shell) - 0.0075, 0.004)
            d = smooth_union(d, ear_distance, 0.018)
        # 頭を基準にした座標は HEAD_SCALE で縮めてあるので、距離も同じ倍率で戻す
        return d * self.HEAD_SCALE

    def body_distance(self, points):
        """毛並みのでこぼこを入れる前の、なめらかな体。"""
        # 胴は、胸・腹・腰の3つの球をつないだ形。猫の胴は横幅より高さがあるので、横を少し縮める
        narrow = points * vec(1.0 / 0.90, 1.0, 1.0)
        d = sd_chain(narrow, [(0.0, 0.120, 0.000), (0.0, -0.030, 0.012), (0.0, -0.170, -0.005)], [0.142, 0.135, 0.130], 0.05) * 0.90
        d = smooth_union(d, sd_sphere(points, (0.0, 0.190, -0.030), 0.098), 0.05)
        for side in (1.0, -1.0):
            # 肩と、ももの付け根のふくらみ
            d = smooth_union(d, sd_sphere(points, (side * 0.062, 0.150, 0.020), 0.082), 0.05)
            d = smooth_union(d, sd_sphere(points, (side * 0.078, -0.170, -0.020), 0.105), 0.05)
        # 首
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.170, 0.045), (0.0, 0.300, 0.105), 0.108, 0.094), 0.04)

        for leg in self.legs:
            limb = sd_chain(points, leg["joints"], leg["radii"], 0.022)
            paw_local = to_local(points, leg["paw"], rotation(leg["paw_pitch"], 0.0, 0.0))
            limb = smooth_union(limb, sd_ellipsoid(paw_local, leg["paw_radii"]), 0.016)
            # 指のふくらみ（4本）
            for toe in range(4):
                toe_x = (toe - 1.5) * 0.0165
                toe_y = leg["paw_radii"][1] * 0.72 - abs(toe - 1.5) * 0.006
                limb = smooth_union(limb, sd_sphere(paw_local, (toe_x, toe_y, -0.004), 0.0125), 0.006)
            d = smooth_union(d, limb, 0.032)

        d = smooth_union(d, sd_chain(points, self.tail_joints, self.tail_radii, 0.02), 0.035)
        return smooth_union(d, self.head_distance(points), 0.055)

    def distance(self, points):
        # 毛のかたまりを表す、ごく浅いでこぼこ（深さ数 mm）。計算どおりのつるんとした形にしないため
        clumps = self.noise.fbm(points, 9.0, 3) * 0.004 + self.noise.fbm(points + 3.0, 34.0, 2) * 0.002
        return self.body_distance(points) + clumps

    def eye_frames(self):
        """目ごとの基準の向き（中心・横・縦・正面）。頭を基準にした座標で返す。"""
        frames = []
        for side in (1.0, -1.0):
            forward = normalized((side * 0.30, 0.95, 0.06))
            across = normalized(np.cross((0.0, 0.0, 1.0), forward))
            upward = np.cross(forward, across)
            # 目じり（外側）を少し上げる
            tilt = math.radians(self.EYE_TILT_DEG) * side
            tilted_across = across * math.cos(tilt) - upward * math.sin(tilt)
            tilted_upward = across * math.sin(tilt) + upward * math.cos(tilt)
            center = vec(side * self.EYE_CENTER[0], self.EYE_CENTER[1], self.EYE_CENTER[2])
            frames.append({"center": center, "across": tilted_across.astype(FLOAT), "upward": tilted_upward.astype(FLOAT),
                           "forward": forward})
        return frames

    def eyes_distance(self, points):
        """目。顔の表面に沿った薄い板を、アーモンド形に切り抜いたもの。"""
        surface = self.body_distance(points)
        h = self.head_local(points)
        # アーモンド形 = 上下にずらした2つの円の重なり
        radius = (self.EYE_HALF_WIDTH ** 2 + self.EYE_HALF_HEIGHT ** 2) / (2.0 * self.EYE_HALF_HEIGHT)
        shift = radius - self.EYE_HALF_HEIGHT
        result = None
        for frame in self.eye_frames():
            q = h - frame["center"]
            a = q @ frame["across"]
            b = q @ frame["upward"]
            c = q @ frame["forward"] * self.HEAD_SCALE
            almond = (np.maximum(np.sqrt(a * a + (b - shift) ** 2), np.sqrt(a * a + (b + shift) ** 2)) - radius) * self.HEAD_SCALE
            # 真ん中ほど前に出して、ゆるいドーム形にする
            bulge = 0.0015 + 0.0050 * np.clip(-almond / self.EYE_HALF_HEIGHT, 0.0, 1.0)
            eye = smooth_intersect(surface - bulge, almond, 0.0025)
            # 顔の中へ深くもぐる部分と、頭の後ろ側は要らないので切り落とす
            eye = np.maximum(eye, -(surface + 0.006))
            eye = np.maximum(eye, -(c + 0.030))
            result = eye if result is None else np.minimum(result, eye)
        return result

    def colors(self, positions, normals):
        """頂点色。基本は白で、耳の内側・鼻・肉球をピンクにし、くぼみを少し暗くする。"""
        pink = vec(1.0, 0.62, 0.60)
        rgb = np.ones((len(positions), 3), dtype=FLOAT)
        h = self.head_local(positions)

        for ear in self.ears:
            outline, shell = self.ear_coordinates(h, ear)
            b = (h - ear["base"]) @ ear["up"]
            inner = smoothstep(-0.004, -0.012, outline) * smoothstep(0.001, -0.003, shell) * smoothstep(0.0, 0.02, b)
            rgb = rgb * (1.0 - inner[:, None]) + pink * 0.92 * inner[:, None]

        nose = smoothstep(0.005, 0.001, sd_ellipsoid(h - vec(*self.NOSE_CENTER), self.NOSE_RADII))
        rgb = rgb * (1.0 - nose[:, None]) + pink * 0.80 * nose[:, None]

        for leg in self.legs:
            paw_local = to_local(positions, leg["paw"], rotation(leg["paw_pitch"], 0.0, 0.0))
            paw_normal = normals @ rotation(leg["paw_pitch"], 0.0, 0.0)
            near = smoothstep(0.012, 0.004, sd_ellipsoid(paw_local, leg["paw_radii"]))
            pad = near * smoothstep(-0.55, -0.80, paw_normal[:, 2])
            rgb = rgb * (1.0 - pad[:, None]) + pink * 0.85 * pad[:, None]

        occlusion = compute_occlusion(self.body_distance, positions, normals, (0.012, 0.03, 0.06))
        return rgb * (0.58 + 0.42 * occlusion)[:, None]


def build_cat_body(seed):
    cat = CatShape(Noise3D(seed))
    obj = build_object("cat_body", cat.distance, (-0.21, -0.73, -0.30), (0.21, 0.52, 0.39), 0.0035, 27000, smooth_iterations=2)
    mesh = obj.data
    set_colors(mesh, cat.colors(get_positions(mesh), get_vertex_normals(mesh)))
    return obj


def build_cat_eyes(seed):
    cat = CatShape(Noise3D(seed))
    obj = build_object("cat_eyes", cat.eyes_distance, (-0.13, 0.36, 0.08), (0.13, 0.50, 0.24), 0.0012, 1600, smooth_iterations=2)
    for frame in cat.eye_frames():
        center = cat.head_to_world(frame["center"])
        forward = frame["forward"] @ cat.head_rotation.T
        print(f"[cat] eye center (engine x,y,z) = ({center[0]:+.3f}, {center[2]:+.3f}, {center[1]:+.3f})  "
              f"facing = ({forward[0]:+.2f}, {forward[2]:+.2f}, {forward[1]:+.2f})")
    return obj


# ---------- スライム ----------

SLIME_RADIUS = 1.0
SLIME_HEIGHT = 1.3


def build_slime(seed):
    noise = Noise3D(seed)

    def distance(points):
        # どっしりした下の玉と、小さい上の玉をなめらかにつないで、しずくに寄せた形にする
        d = sd_ellipsoid(points - vec(0.0, 0.0, 0.52), (1.0, 1.0, 0.74))
        d = smooth_union(d, sd_sphere(points, (0.04, -0.02, 0.78), 0.52), 0.30)
        d = smooth_union(d, sd_sphere(points, (0.04, -0.02, 1.27), 0.10), 0.26)
        d += noise.fbm(points, 1.1, 2) * 0.04
        # 底は地面で平らにつぶれる。ふちは丸く巻き込む
        return smooth_intersect(d, -points[:, 2], 0.16)

    obj = build_object("slime", distance, (-1.25, -1.25, -0.15), (1.25, 1.25, 1.5), 0.022, 7000, smooth_iterations=3)
    mesh = obj.data
    positions = get_positions(mesh)

    # 「半径 1・高さ 1.3・底が高さ 0」ぴったりに合わせる（エンジン側が、この大きさを前提に拡大して使う）
    positions[:, 2] -= positions[:, 2].min()
    positions[:, 2] *= SLIME_HEIGHT / positions[:, 2].max()
    positions[:, 0:2] *= SLIME_RADIUS / np.sqrt(positions[:, 0] ** 2 + positions[:, 1] ** 2).max()
    set_positions(mesh, positions)

    # 地面に近い所を少し暗くして、接地している感じを出す
    shade = 0.72 + 0.28 * smoothstep(0.0, 0.35, positions[:, 2])
    set_colors(mesh, np.repeat(shade[:, None], 3, axis=1))
    return obj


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

    obj = build_object("pillar", distance, (-0.56, -0.56, -0.05), (0.56, 0.56, 2.66), 0.009, 28000, sharp_angle_deg=42.0)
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

    obj = build_object("brazier", distance, (-0.56, -0.56, -0.03), (0.56, 0.56, 0.50), 0.0045, 24000, smooth_iterations=1, sharp_angle_deg=55.0)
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

    obj = build_object("brazier_coals", distance, (-0.50, -0.50, 0.20), (0.50, 0.50, 0.46), 0.005, 10000, sharp_angle_deg=62.0)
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
    return build_rubble("rubble_a", seed, rocks, (-0.62, -0.55, -0.04), (0.66, 0.52, 0.50), 0.006, 9000)


def build_rubble_b(seed):
    # 中：3つの石が積み重なった小山
    rocks = [((-0.10, 0.02, 0.12), (0.22, 0.17, 0.14), 3, (-8.0, 10.0, 40.0)),
             ((0.19, -0.06, 0.09), (0.16, 0.13, 0.10), 3, (16.0, -8.0, 100.0)),
             ((0.03, 0.05, 0.27), (0.13, 0.11, 0.08), 2, (24.0, 14.0, 10.0))]
    return build_rubble("rubble_b", seed, rocks, (-0.46, -0.36, -0.04), (0.48, 0.36, 0.44), 0.005, 7000)


def build_rubble_c(seed):
    # 小：角ばったかけら1つと、小石2つ
    rocks = [((0.00, 0.00, 0.07), (0.13, 0.10, 0.09), 3, (12.0, -18.0, 30.0)),
             ((0.15, 0.09, 0.03), (0.05, 0.04, 0.035), 2, (30.0, 10.0, 80.0)),
             ((-0.14, -0.08, 0.025), (0.04, 0.035, 0.03), 2, (-20.0, 15.0, 150.0))]
    return build_rubble("rubble_c", seed, rocks, (-0.24, -0.20, -0.03), (0.26, 0.20, 0.22), 0.0035, 3500)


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

    obj = build_object("broken_column", distance, (-0.72, -0.50, -0.04), (0.72, 0.50, 0.80), 0.0075, 14000, sharp_angle_deg=42.0)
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

    obj = build_object("wall_cap", distance, (-0.53, -0.45, -0.03), (0.53, 0.45, 0.18), 0.0045, 3600, sharp_angle_deg=35.0)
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


def render_preview(obj, camera, extra_objects=(), file_name=None, front_limit=None):
    """モデルを横・前・斜め上から描いて、3枚を横に並べた1枚の png にする。

    front_limit を渡すと、それより前（Y が大きい側）だけが収まるように寄って写す（顔の確認用）。
    """
    scene = bpy.context.scene
    shown = [obj] + list(extra_objects)
    for other in scene.objects:
        if other.type == "MESH":
            other.hide_render = other not in shown
    positions = np.vstack([get_positions(o.data) for o in shown])
    if front_limit is not None:
        positions = positions[positions[:, 1] > front_limit]
    file_name = file_name or obj.name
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


# ---------- ここから実行 ----------

# 名前 → 作る関数。並び順がそのまま乱数の種の番号になるので、途中に足すと後ろのモデルの形が変わる
MODEL_BUILDERS = [
    ("cat_body", build_cat_body),
    ("cat_eyes", build_cat_eyes),
    ("slime", build_slime),
    ("pillar", build_pillar),
    ("brazier", build_brazier),
    ("brazier_coals", build_brazier_coals),
    ("rubble_a", build_rubble_a),
    ("rubble_b", build_rubble_b),
    ("rubble_c", build_rubble_c),
    ("broken_column", build_broken_column),
    ("wall_cap", build_wall_cap),
]

# 猫の体と目は同じ形から作るので、同じ種を使う
SHARED_SEED_NAMES = {"cat_eyes": "cat_body"}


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
        if only is not None and name not in only:
            continue
        start = time.time()
        seed_name = SHARED_SEED_NAMES.get(name, name)
        obj = builder([RANDOM_SEED, names.index(seed_name)])
        built[name] = obj
        export_sfm(obj.data, os.path.join(MODEL_DIR, name + ".sfm"))
        print(f"[build] {name} done in {time.time() - start:.1f} s")
        if preview:
            render_preview(obj, camera)

    if preview and "cat_body" in built and "cat_eyes" in built:
        # 目を顔に付けた状態も見る（目だけ暗い色にして、位置と形が分かるようにする）
        eyes = built["cat_eyes"]
        set_colors(eyes.data, np.tile(vec(0.05, 0.25, 0.10), (len(eyes.data.vertices), 1)))
        render_preview(eyes, camera, extra_objects=[built["cat_body"]], file_name="cat_with_eyes")
        render_preview(eyes, camera, extra_objects=[built["cat_body"]], file_name="cat_face", front_limit=0.17)


main()
