# -*- coding: utf-8 -*-
"""敵 4 種類のモデルを作って、FBX（assets/models_src）に書き出す。

13 回目から、敵をスライムから「おおネズミ王の手下のネズミ」へ 1 種類ずつ作り替えている（計画は w13_plan.md）。
ネズミに共通の体（頭・耳・手足・しっぽ）は mouse_parts.py にある。今ネズミになっているのは basic（ちびネズミ）だけで、
tank・ranged・turret はまだ下のスライムのまま。

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/make_enemies.py
    blender -b -P tools/blender/make_enemies.py -- --only tank,ranged   … 一部の種類だけ作り直す
    blender -b -P tools/blender/make_enemies.py -- --preview             … 確認用の画像も出す（captures/enemies/）

形の作り方は make_models.py と同じ（距離の式 → surface nets → 頂点色 → export_fbx）。道具もそこから借りる。

4種類は、遊ぶときの見下ろしカメラで「影絵だけで」見分けられるように、形の目印を変えてある。
    basic   … ちびネズミ。四つんばいで走る、いちばん小さくて丸い子。耳がいちばん大きい。何も持たない
              （上から見て、丸い体 + 大きい耳 2 つ + しっぽ）
    tank    … 背中に石のよろいと赤い水晶のトゲ、前に2本の角。横に広くて低い。怒った目
    ranged  … 縦に細長く、前に弾を撃つ筒（口）が突き出ている。頭の上に光る水晶と輪が浮かぶ。大きな目1つ
    turret  … 石のつぼから生えて、ふちからゼリーがたれている（動かない敵）

1種類は、いくつかの部品（FBX → .gmdl）でできている。エンジンが材質を部品ごとに変えるため（ゼリー・顔・石・水晶）。
どの部品も同じ座標で作ってあるので、エンジンは同じ行列で重ねて置けばよい（ぷるぷる揺れても部品がずれない）。
    mouse_<種類>_body.fbx               ネズミの毛の体（頂点色に毛と肌の色。a は毛の量）
    mouse_<種類>_face.fbx               ネズミの目・鼻・前歯（頂点色に色）
    enemy_<種類>_body.fbx               ゼリーの体（まだスライムの種類）
    enemy_<種類>_face.fbx               目・口（頂点色に、黒目・白目・光の点の色が入っている）
    enemy_<種類>_stone.fbx              石の部品（よろい・角・つぼ）。頂点色に石の色
    enemy_<種類>_crystal.fbx            光る水晶。頂点色は明るさ（先ほど明るい）

大きさの決まり（エンジン側が、この前提で「当たり判定の半径 × 1.18」倍して置く）:
    足元（地面に近い所）の半径がちょうど 1、底が高さ 0、前が +Y（エンジンの +Z）。

座標は Blender のもの（X = 左右、Y = 前、Z = 上）で書く。エンジン（Y が上、+Z が前）への変換は、FBX の書き出し（export_fbx）とコンバーターがやる。
"""
import math
import os
import sys
import time

import bmesh
import bpy
import numpy as np

# make_models.py を道具として読み込む。読み込みの控え（__pycache__ フォルダ）は作らせない
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_models as mm
from make_models import (FLOAT, Noise3D, build_object, compute_occlusion, export_fbx, get_positions,
                         get_vertex_normals, length, normalized, numeric_gradient, rotation, sd_box, sd_ellipsoid,
                         sd_round_cone, sd_sphere, set_colors, set_positions, smooth_intersect,
                         smooth_subtract, smooth_union, smoothstep, to_local, vec)
import mouse_parts as mp

# ---------- 設定 ----------

# 乱数の種。ここを変えると、ゼリーのゆがみや石のでこぼこが変わる
ENEMY_SEED = 20261116

# 足元の半径を測る高さ（この高さより下の頂点で、いちばん外側を半径 1 に合わせる）
FOOTPRINT_HEIGHT = 0.35

# 格子の細かさ（m）。体は大きいので粗く、顔は小さいので細かく
BODY_VOXEL = 0.022
PART_VOXEL = 0.014
FACE_VOXEL = 0.010

# 三角形の目安（1種類の合計を 8000 以下にする）
BODY_TRIANGLES = 3200
FACE_TRIANGLES = 1100
STONE_TRIANGLES = 2400

# 陰（AO）を調べるときに、面からどれだけ離れた点を見るか
OCCLUSION_RADII = (0.05, 0.14, 0.30)
OCCLUSION_FLOOR = 0.55


def display_color(red, green, blue):
    """画面で見せたい色（sRGB）を、頂点色に入れる値（リニア）に直す。"""
    color = np.array([red, green, blue], dtype=np.float64)
    linear = np.where(color <= 0.04045, color / 12.92, ((color + 0.055) / 1.055) ** 2.4)
    return linear.astype(FLOAT)


COLOR_EYE_BLACK = display_color(0.03, 0.03, 0.04)
COLOR_EYE_WHITE = display_color(0.96, 0.96, 0.98)
COLOR_SHINE = display_color(1.0, 1.0, 1.0)
COLOR_MOUTH = display_color(0.16, 0.04, 0.06)
COLOR_FANG = display_color(0.95, 0.92, 0.84)
COLOR_IRIS = display_color(0.35, 0.75, 1.0)
# （(0.30, 0.16, 0.12) から始めたが、夜の舞台では黒い髪のようにつぶれたので、撮って明るさを決めた）
# （赤みの強い (0.64, 0.17, 0.13) にしていたが、5 回目の講評で「敵の体の赤が、攻撃の予告の赤とぶつかる」と指摘された。
#   赤は敵の攻撃だけの色なので、甲羅は焦げ茶の体に合う、なめし革のような茶色にし、赤は背中の水晶のトゲだけに残す）
COLOR_ARMOR = display_color(0.46, 0.28, 0.18)
COLOR_ARMOR_EDGE = display_color(0.80, 0.60, 0.42)
COLOR_HORN = display_color(0.86, 0.78, 0.62)
COLOR_HORN_TIP = display_color(0.40, 0.32, 0.28)
COLOR_ALTAR = display_color(0.62, 0.60, 0.66)
COLOR_ALTAR_DARK = display_color(0.38, 0.36, 0.42)
COLOR_ALTAR_EDGE = display_color(0.86, 0.84, 0.88)


# ---------- 小さな道具 ----------

def trace_surface(distance_function, origin, direction):
    """形の中の点 origin から direction へ進んで、表面に出た点を返す。"""
    origin = np.asarray(origin, dtype=FLOAT)
    direction = normalized(direction)
    reach = 0.05
    for _ in range(48):
        reach -= float(distance_function((origin + direction * reach)[None, :])[0]) * 0.8
    return (origin + direction * reach).astype(FLOAT)


def surface_normal(distance_function, point):
    return normalized(numeric_gradient(distance_function, np.asarray(point, dtype=FLOAT)[None, :])[0])


def surface_frame(normal, twist_deg=0.0):
    """面に沿った向きの組（列 = 横・上・外向き）。twist_deg だけ、外向きの軸のまわりに回す。"""
    normal = normalized(normal)
    across = np.cross((0.0, 0.0, 1.0), normal)
    if np.linalg.norm(across) < 1e-4:
        across = np.array([1.0, 0.0, 0.0])
    across = normalized(across)
    upward = np.cross(normal, across)
    twist = math.radians(twist_deg)
    across, upward = across * math.cos(twist) + upward * math.sin(twist), upward * math.cos(twist) - across * math.sin(twist)
    return np.stack([across, upward, normal], axis=1).astype(FLOAT)


def mix(rgb, color, weight):
    weight = np.clip(weight, 0.0, 1.0)[:, None]
    return rgb * (1.0 - weight) + np.asarray(color, dtype=FLOAT) * weight


def occlusion_shade(distance_function, mesh):
    occlusion = compute_occlusion(distance_function, get_positions(mesh), get_vertex_normals(mesh), OCCLUSION_RADII)
    return OCCLUSION_FLOOR + (1.0 - OCCLUSION_FLOOR) * occlusion


def ground(distance):
    """底を地面で平らにつぶす。ふちは丸く巻き込む。"""
    def function(points):
        return smooth_intersect(distance(points), -points[:, 2], 0.14)
    return function


def mesh_object(name, vertices, faces, flat=False):
    """頂点と面の並びから、閉じた形のオブジェクトを作る（面は外向きにそろえる）。"""
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([np.asarray(vertex, dtype=FLOAT).tolist() for vertex in vertices], [], faces)
    mesh.update()
    work = bmesh.new()
    work.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(work, faces=work.faces)
    work.to_mesh(mesh)
    work.free()
    mesh.update()
    if flat:
        mesh.shade_flat()
    else:
        mesh.shade_smooth()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


# ---------- ゼリーの体 ----------

def jelly_body(name, distance):
    """ゼリーの体。頂点色は、くぼみと地面ぎわを少し暗くするだけ（色は材質がつける）。"""
    obj = build_object(name, distance, (-1.4, -1.5, -0.15), (1.4, 1.95, 2.0), BODY_VOXEL, BODY_TRIANGLES,
                       smooth_iterations=3)
    mesh = obj.data
    positions = get_positions(mesh)
    shade = (0.74 + 0.26 * smoothstep(0.0, 0.32, positions[:, 2])) * occlusion_shade(distance, mesh)
    set_colors(mesh, np.repeat(shade[:, None], 3, axis=1))
    return obj


# ---------- 顔 ----------
# 顔の部品は、体の表面に半分うめた「つぶれた球」。体の中に入った側は体にかくれて見えない。

def face_feature(body, origin, direction, radii, color, depth=0.35, twist_deg=0.0, cut=None, iris=False):
    """origin から direction へ進んで体の表面に出た所に、部品を1つ置く。

    radii = (横, 縦, 厚み)。depth = 厚みの何割を体にうめるか。
    cut = (向き, 位置)。部品の座標で「向き・位置より外」をけずる（怒った目の、上の内側を斜めに切る）。
    iris = True なら、白目・青い虹彩・黒目の3色に塗り分ける（ranged の大きな1つ目）。
    """
    point = trace_surface(body, origin, direction)
    normal = surface_normal(body, point)
    frame = surface_frame(normal, twist_deg)
    center = point - normal * radii[2] * depth
    return {"center": center.astype(FLOAT), "frame": frame, "radii": np.asarray(radii, dtype=FLOAT),
            "color": np.asarray(color, dtype=FLOAT), "cut": cut, "iris": iris}


def shine_feature(eye, offset, radius):
    """目の上の、光の点（白い小さな球）。offset は目の座標で、目の大きさに対する割合。"""
    local = np.asarray(offset, dtype=FLOAT) * eye["radii"]
    center = eye["center"] + eye["frame"] @ local
    return {"center": center.astype(FLOAT), "frame": eye["frame"], "radii": np.full(3, radius, dtype=FLOAT),
            "color": COLOR_SHINE, "cut": None, "iris": False}


def feature_distance(points, feature):
    local = to_local(points, feature["center"], feature["frame"])
    distance = sd_ellipsoid(local, feature["radii"])
    if feature["cut"] is not None:
        direction, offset = feature["cut"]
        plane = local @ normalized(direction).astype(FLOAT) - offset * feature["radii"][1]
        distance = smooth_intersect(distance, plane, 0.008)
    return distance


def build_face(name, features):
    def distance(points):
        result = feature_distance(points, features[0])
        for feature in features[1:]:
            result = np.minimum(result, feature_distance(points, feature))
        return result

    centers = np.array([feature["center"] for feature in features])
    reach = max(float(feature["radii"].max()) for feature in features) + 0.05
    obj = build_object(name, distance, centers.min(axis=0) - reach, centers.max(axis=0) + reach, FACE_VOXEL, FACE_TRIANGLES,
                       smooth_iterations=1)
    mesh = obj.data
    positions = get_positions(mesh)

    # いちばん近い部品の色を塗る
    distances = np.stack([feature_distance(positions, feature) for feature in features], axis=1)
    owner = np.argmin(distances, axis=1)
    colors = np.array([feature["color"] for feature in features])[owner]

    # 虹彩のある目は、目の座標で中心からの距離を見て塗り分ける
    for index, feature in enumerate(features):
        if not feature["iris"]:
            continue
        mine = owner == index
        local = to_local(positions[mine], feature["center"], feature["frame"])
        radial = np.sqrt((local[:, 0] / feature["radii"][0]) ** 2 + (local[:, 1] / feature["radii"][1]) ** 2)
        tone = np.repeat(COLOR_EYE_WHITE[None, :], mine.sum(), axis=0)
        tone = mix(tone, COLOR_IRIS, 1.0 - smoothstep(0.66, 0.72, radial))
        tone = mix(tone, COLOR_EYE_BLACK, 1.0 - smoothstep(0.34, 0.40, radial))
        colors[mine] = tone
    set_colors(mesh, colors)
    return obj


def eye_pair(body, origin, spread, lift, radii, angry=False, shine=0.30):
    """左右対称の目2つと、その光の点。spread = 横へ向ける割合、lift = 上へ向ける割合。"""
    features = []
    for side in (1.0, -1.0):
        cut = ((side * 0.6, 1.0, 0.0), 0.30) if angry else None
        eye = face_feature(body, origin, (side * spread, 1.0, lift), radii, COLOR_EYE_BLACK, cut=cut)
        features.append(eye)
        features.append(shine_feature(eye, (side * 0.30, 0.38, 0.62), radii[0] * shine))
        features.append(shine_feature(eye, (-side * 0.25, -0.40, 0.70), radii[0] * shine * 0.45))
    return features


# ---------- 水晶（三角形を直接並べて作る。面が平らなほうが、きらっとして水晶らしい） ----------

def crystal_geometry(base, axis, radius, body_length, tip_length, sides, twist_deg=0.0, bottom_tip=0.0):
    """六角柱の先をとがらせた水晶1本の頂点と面。bottom_tip > 0 なら下もとがらせる（浮かぶ水晶）。"""
    axis = normalized(axis)
    across = normalized(np.cross(axis, (0.0, 0.0, 1.0)) if abs(axis[2]) < 0.95 else np.cross(axis, (1.0, 0.0, 0.0)))
    upward = np.cross(axis, across)
    base = np.asarray(base, dtype=FLOAT)
    ring_low = []
    ring_high = []
    for corner in range(sides):
        angle = 2.0 * math.pi * corner / sides + math.radians(twist_deg)
        offset = (across * math.cos(angle) + upward * math.sin(angle)) * radius
        ring_low.append(base + offset)
        ring_high.append(base + offset + axis * body_length)
    tip = base + axis * (body_length + tip_length)
    bottom = base - axis * bottom_tip
    vertices = ring_low + ring_high + [tip, bottom]
    # 明るさ：先ほど明るい
    shades = [0.55] * sides + [0.85] * sides + [1.0, 0.7 if bottom_tip > 0.0 else 0.4]
    faces = []
    tip_index = 2 * sides
    bottom_index = 2 * sides + 1
    for corner in range(sides):
        following = (corner + 1) % sides
        faces.append((corner, following, sides + following, sides + corner))
        faces.append((sides + corner, sides + following, tip_index))
        faces.append((following, corner, bottom_index))
    return vertices, faces, shades


def torus_geometry(center, normal, ring_radius, tube_radius, ring_count, tube_count):
    normal = normalized(normal)
    across = normalized(np.cross(normal, (0.0, 1.0, 0.0)))
    upward = np.cross(normal, across)
    vertices = []
    faces = []
    for ring in range(ring_count):
        angle = 2.0 * math.pi * ring / ring_count
        radial = across * math.cos(angle) + upward * math.sin(angle)
        for tube in range(tube_count):
            tube_angle = 2.0 * math.pi * tube / tube_count
            offset = radial * (ring_radius + tube_radius * math.cos(tube_angle)) + normal * tube_radius * math.sin(tube_angle)
            vertices.append(np.asarray(center, dtype=FLOAT) + offset)
    for ring in range(ring_count):
        next_ring = (ring + 1) % ring_count
        for tube in range(tube_count):
            next_tube = (tube + 1) % tube_count
            faces.append((ring * tube_count + tube, next_ring * tube_count + tube,
                          next_ring * tube_count + next_tube, ring * tube_count + next_tube))
    return vertices, faces, [0.9] * len(vertices)


def build_crystals(name, pieces):
    vertices = []
    faces = []
    shades = []
    for piece_vertices, piece_faces, piece_shades in pieces:
        offset = len(vertices)
        vertices.extend(piece_vertices)
        faces.extend([tuple(offset + index for index in face) for face in piece_faces])
        shades.extend(piece_shades)
    obj = mesh_object(name, vertices, faces, flat=True)
    set_colors(obj.data, np.repeat(np.array(shades, dtype=FLOAT)[:, None], 3, axis=1))
    return obj


# ---------- 大きさをそろえる ----------

def normalize_kind(parts, reference_name, footprint_height, by_width=False, target=1.0):
    """reference の足元の大きさを target・底を高さ 0 にする拡大を、全部の部品に同じだけかける（部品どうしがずれない）。

    by_width = False なら足元の半径、True なら足元の横幅の半分（左右 = x の広がり）を測る。
    前後に長い形（しずくの尾・砲身）や四角い台座は、半径で測ると尾や角で決まってしまい、体が小さくなりすぎるため。
    """
    reference = get_positions(parts[reference_name].data)
    bottom = reference[:, 2].min()
    low = reference[reference[:, 2] < bottom + footprint_height]
    size = np.abs(low[:, 0]).max() if by_width else np.sqrt(low[:, 0] ** 2 + low[:, 1] ** 2).max()
    scale = target / size
    for obj in parts.values():
        positions = get_positions(obj.data)
        positions[:, 2] -= bottom
        set_positions(obj.data, positions * scale)
    print(f"[enemies] {reference_name}: scale {scale:.3f}")


# ---------- ネズミに共通の作り（体と顔） ----------

# ネズミの体の格子の細かさ（m）と三角形の目安。しっぽ・耳が細いので、スライムの体（0.022・3200）より少し細かく・多く
MOUSE_BODY_VOXEL = 0.018
MOUSE_BODY_TRIANGLES = 4800
# 目の大きさ（横, 縦, 厚み。大きさ 1 のとき）と、頭の中心から見た目の向き（横へ, 前へ, 上へ）
MOUSE_EYE_RADII = (0.13, 0.155, 0.07)
MOUSE_EYE_LOOK = (0.46, 0.82, 0.24)


def mouse_body(name, shape):
    """ネズミの毛の体。頂点色に毛と肌の色、a に毛の量（エンジンの毛の描き方が使う）。足の裏を高さ 0 に合わせる。"""
    s = shape.style.scale
    offset = shape.style.offset
    obj = build_object(name, shape.distance, np.array((-1.15 * s, -2.25 * s, -0.10 * s)) + offset,
                       np.array((1.15 * s, 1.60 * s, 2.80 * s)) + offset, MOUSE_BODY_VOXEL, MOUSE_BODY_TRIANGLES, smooth_iterations=2)
    rgb, fur = shape.colors(obj.data)
    mm.set_colors(obj.data, rgb)
    rgba = np.empty(len(obj.data.vertices) * 4, dtype=FLOAT)
    obj.data.color_attributes["Col"].data.foreach_get("color", rgba)
    rgba = rgba.reshape(-1, 4)
    rgba[:, 3] = np.clip(fur, 0.0, 1.0)
    obj.data.color_attributes["Col"].data.foreach_set("color", rgba.ravel())
    return obj


def mouse_face(name, shape, angry=False):
    """ネズミの顔：丸い黒い目（白い光の点 2 つ）・ピンクの鼻・小さい前歯 2 本。体の表面に半分うめて置く。

    angry = True なら、目の上の内側を斜めに切り（怒り目）、前歯の代わりに「への字」の口にする（よろいネズミ。怒っているが、目は丸く大きいまま）。
    """
    s = shape.style.scale
    body = shape.smooth_distance
    features = []
    for side in (1.0, -1.0):
        look = (side * MOUSE_EYE_LOOK[0], MOUSE_EYE_LOOK[1], MOUSE_EYE_LOOK[2])
        cut = ((side * 0.6, 1.0, 0.0), 0.42) if angry else None
        eye = face_feature(body, shape.head_center, look, np.asarray(MOUSE_EYE_RADII) * s, mp.COLOR_EYE_BLACK, depth=0.45, cut=cut)
        features.append(eye)
        # 大きい光の点（上・外より）と、小さい光の点（下・内より）。丸い目がうるんで見える（怒り目は、切った所より下に置く）
        features.append(shine_feature(eye, (side * 0.28, 0.12 if angry else 0.40, 0.66), MOUSE_EYE_RADII[0] * s * 0.36))
        features.append(shine_feature(eye, (-side * 0.26, -0.42, 0.74), MOUSE_EYE_RADII[0] * s * 0.16))
    nose_frame = surface_frame(normalized(shape.nose_center - shape.snout[0]))
    features.append({"center": shape.nose_center, "frame": nose_frame, "radii": np.array((0.115, 0.09, 0.09), dtype=FLOAT) * s,
                     "color": mp.COLOR_NOSE, "cut": None, "iris": False})
    if angry:
        # への字の口：鼻の下に、真ん中が高い 2 本の短い線（左右で逆に傾ける）
        snout_start, snout_end, _, tip_radius = shape.snout
        for side in (1.0, -1.0):
            center = snout_end + vec(side * 0.055 * s, -0.02 * s, -tip_radius - 0.01 * s)
            features.append({"center": center.astype(FLOAT), "frame": surface_frame((0.0, 1.0, 0.0), side * 28.0),
                             "radii": np.array((0.065, 0.018, 0.03), dtype=FLOAT) * s,
                             "color": COLOR_MOUTH, "cut": None, "iris": False})
    else:
        tooth_frame = surface_frame((0.0, 1.0, 0.0))
        for center in shape.tooth_centers:
            features.append({"center": center, "frame": tooth_frame, "radii": np.array((0.030, 0.060, 0.022), dtype=FLOAT) * s,
                             "color": mp.COLOR_TOOTH, "cut": None, "iris": False})
    return build_face(name, features)


def prop_object(name, distance, bounds_min, bounds_max, color_function, triangles=None):
    """持ち物（かぶと・甲ら・帽子・杖・大砲・台）を作る。色は color_function(positions, normals) が返す N×3。陰も付ける。"""
    obj = build_object(name, distance, bounds_min, bounds_max, PART_VOXEL, triangles or STONE_TRIANGLES,
                       smooth_iterations=1, sharp_angle_deg=50.0)
    mesh = obj.data
    positions = get_positions(mesh)
    normals = get_vertex_normals(mesh)
    set_colors(mesh, color_function(positions, normals) * occlusion_shade(distance, mesh)[:, None])
    return obj


def iron_color(positions, normals, noise, base, edge):
    """鉄の色：上を向いた所ほど月明かりで明るい縁の色、細かいむら付き。"""
    color = mix(np.repeat(np.asarray(base)[None, :], len(positions), axis=0), edge, smoothstep(0.55, 0.95, normals[:, 2]) * 0.5)
    return color * (0.88 + noise.fbm(positions, 5.0, 2)[:, None] * 0.24)


def helmet_distance(points, shape, rim_rise=0.15, thickness=0.06, grow=0.07, back_shift=0.0):
    """頭にかぶせる、まるい鉄のかぶと（頭より少し大きい球の上のほうの殻）。

    ふちは、前は目の上（頭の中心 + rim_rise × 2）、後ろは頭の中心の高さで切る。目を隠さないため。
    back_shift > 0 なら、かぶと全体を後ろへずらす（浅く、後ろ頭にのせる形。たいほうネズミ）。
    """
    center = shape.head_center - vec(0.0, back_shift * shape.style.scale, 0.0)
    radius = shape.head_radius + grow * shape.style.scale
    shell = np.abs(length(points - center) - radius) - thickness * shape.style.scale * 0.5
    cut_height = center[2] + (rim_rise + rim_rise * np.clip((points[:, 1] - center[1]) / radius, -1.0, 1.0)) * shape.style.scale
    return np.maximum(shell, cut_height - points[:, 2])


def place_on_ground(parts, reference_name):
    """reference の底を高さ 0 にそろえる（大きさは、mouse_parts の座標が初めから「足元の半径 1」の単位なので変えない）。"""
    bottom = get_positions(parts[reference_name].data)[:, 2].min()
    for obj in parts.values():
        positions = get_positions(obj.data)
        positions[:, 2] -= bottom
        set_positions(obj.data, positions)


# ---------- basic：ちびネズミ ----------

# 体の色：明るめの灰茶（ミルクティーより暗い）。背中は一段暗く、おなか・口もとは明るい灰茶（白・クリームにはしない。白猫とまぎれる）
# （(0.62, 0.53, 0.46) では、毛の補助の光とふちの光で、遊ぶカメラではミルクティーより明るく見えたので、一段暗くした）
# 大きさ：大きさ 1・太り具合 1 では、遊ぶカメラでスライムより細く小さく見えたので、少し大きく・太らせた（耳の外側まで足元の半径の約 1.1）
# 13 回目の持ち主の注文「stage と色が似ていて見分けがつかないから色を変えて」：灰茶は舞台の石（青灰）と同じ仲間だったので、
# 暖かくて色味のはっきりした茶の仲間にし、明るさも床より明るく。ちびネズミは明るいキャラメル色（きつね色）
BASIC_STYLE = mp.MouseStyle(fur=mp.display_color(0.80, 0.55, 0.32), back=mp.display_color(0.66, 0.43, 0.24),
                            belly=mp.display_color(0.90, 0.70, 0.48), scale=1.10, plump=1.15, ear_scale=1.0, stance="run")


def build_basic(seed):
    shape = mp.MouseShape(seed, BASIC_STYLE)
    parts = {"mouse_basic_body": mouse_body("mouse_basic_body", shape), "mouse_basic_face": mouse_face("mouse_basic_face", shape)}
    place_on_ground(parts, "mouse_basic_body")
    return parts


# ---------- tank：よろいネズミ ----------

# ずんぐり大きく、横に広くて低い。こげ茶の毛。耳は小さめ（かぶとの横から出る）
# 毛は、赤みのある濃い栗色（灰茶のこげ茶は舞台に溶けた）
TANK_STYLE = mp.MouseStyle(fur=mp.display_color(0.52, 0.27, 0.14), back=mp.display_color(0.42, 0.21, 0.11),
                           belly=mp.display_color(0.66, 0.40, 0.24), scale=1.12, plump=1.55, ear_scale=0.80, stance="run")
# （大きさ 1・太り具合 1.40 では、当たり判定の半径が 1.5 倍なのに、ちびネズミと同じくらいに見えた）
# かぶと・甲らは「ネズミ軍の緑」の、塗った鉄（灰の鉄は舞台の石と同じ色の仲間で、見分けがつかなかった。緑は遊びの色のどれにも使っていない）。
# 上を向いた所は明るい緑、板の境の溝は濃い緑、殻とかぶとのふちは明るい骨色
COLOR_IRON = mp.display_color(0.14, 0.46, 0.22)
COLOR_IRON_EDGE = mp.display_color(0.30, 0.64, 0.36)
COLOR_IRON_DARK = mp.display_color(0.07, 0.25, 0.12)
COLOR_RIM_BONE = mp.display_color(0.88, 0.80, 0.64)
# かぶとの角（骨の色。先は少し濃い骨色）
COLOR_HORN = display_color(0.86, 0.78, 0.62)
COLOR_HORN_TIP = display_color(0.62, 0.48, 0.34)
# 背中の甲ら：胴とおしりをまとめて包む殻（胴の中心からのずれ, 胴の半径に足す大きさ）。胴の上半分・頭より後ろだけ残す
# （胴だけを包む大きさでは、太らせたおしりが甲らの上から毛のまま突き出た）
TANK_SHELL_SHIFT = (0.0, -0.20, 0.04)
TANK_SHELL_GROW = np.array((0.16, 0.28, 0.26))
TANK_SHELL_THICKNESS = 0.07
# 甲らの板の帯の幅（前後）と、帯の境の溝の深さ
TANK_PLATE_LENGTH = 0.34
TANK_PLATE_GROOVE = 0.018
# 背中のトゲ（胴の中心から見た前後の位置, 長さ）。背骨の線に沿って 3 本
# （長さ 0.44〜0.56・太さ 0.11 では、遊ぶカメラで予告の光が 1 本しか読めなかった）
TANK_SPIKES = [(0.15, 0.58), (-0.32, 0.72), (-0.78, 0.58)]
TANK_SPIKE_RADIUS = 0.14
# かぶとの角（頭の中心からの付け根, 先, 太さ 2 つ。右側。左は X の符号を逆にする）
TANK_HORN = ((0.26, 0.10, 0.52), (0.44, 0.30, 0.86), 0.10, 0.025)


def build_tank(seed):
    noise = Noise3D(seed)
    shape = mp.MouseShape(seed, TANK_STYLE)
    shell_center = shape.torso_center + vec(*TANK_SHELL_SHIFT)
    shell_radii = shape.torso_radii + TANK_SHELL_GROW

    def shell_outer(points):
        return sd_ellipsoid(points - shell_center, shell_radii)

    def horn_distance(points, side):
        start, end, radius_start, radius_end = TANK_HORN
        return sd_round_cone(points, shape.head_center + mp.mirrored(start, side), shape.head_center + mp.mirrored(end, side),
                             radius_start, radius_end)

    def armor(points):
        # 甲ら：殻を、胴の上半分・頭より後ろで切る。前後に板の帯を並べ、帯の境に溝を入れる
        shell = np.maximum(shell_outer(points), -(shell_outer(points) + TANK_SHELL_THICKNESS))
        shell = np.maximum(shell, shape.torso_center[2] - 0.02 - points[:, 2])
        shell = np.maximum(shell, points[:, 1] - (shape.head_center[1] - 0.30))
        band = np.abs(np.mod(points[:, 1] - shell_center[1], TANK_PLATE_LENGTH) - TANK_PLATE_LENGTH * 0.5)
        shell = shell + TANK_PLATE_GROOVE * smoothstep(TANK_PLATE_LENGTH * 0.42, TANK_PLATE_LENGTH * 0.5, band)
        # かぶとと角
        d = np.minimum(shell, helmet_distance(points, shape))
        for side in (1.0, -1.0):
            d = smooth_union(d, horn_distance(points, side), 0.04)
        return d + noise.fbm(points * 1.0 + 7.0, 6.0, 2) * 0.006

    def armor_colors(positions, normals):
        color = iron_color(positions, normals, noise, COLOR_IRON, COLOR_IRON_EDGE)
        # 甲らの帯の境（溝）と、殻のふちは暗く
        band = np.abs(np.mod(positions[:, 1] - shell_center[1], TANK_PLATE_LENGTH) - TANK_PLATE_LENGTH * 0.5)
        color = mix(color, COLOR_IRON_DARK, smoothstep(TANK_PLATE_LENGTH * 0.40, TANK_PLATE_LENGTH * 0.5, band) * 0.8)
        # 甲らの下のふちと、かぶとのふちは明るい骨色の帯（緑の形の輪郭が読める）
        shell_rim = smoothstep(0.07, 0.0, positions[:, 2] - shape.torso_center[2]) * smoothstep(0.03, 0.0, np.abs(shell_outer(positions)) - 0.05)
        helmet_rim = smoothstep(0.03, 0.0, helmet_distance(positions, shape)) * smoothstep(0.06, 0.0, positions[:, 2] - (shape.head_center[2] + 0.15 + 0.15 * np.clip(
            (positions[:, 1] - shape.head_center[1]) / (shape.head_radius + 0.07), -1.0, 1.0)))
        color = mix(color, COLOR_RIM_BONE, np.maximum(shell_rim, helmet_rim))
        horn = np.zeros(len(positions), dtype=FLOAT)
        for side in (1.0, -1.0):
            horn = np.maximum(horn, 1.0 - smoothstep(0.0, 0.03, horn_distance(positions, side)))
        tip = smoothstep(shape.head_center[2] + 0.70, shape.head_center[2] + 0.88, positions[:, 2])
        horn_color = COLOR_HORN[None, :] * (1.0 - tip[:, None]) + COLOR_HORN_TIP[None, :] * tip[:, None]
        return color * (1.0 - horn[:, None]) + horn_color * horn[:, None]

    armor_obj = prop_object("mouse_tank_armor", armor, (-1.45, -1.75, 0.2), (1.45, 1.4, 2.3), armor_colors)

    # 背中のトゲ：甲らの背骨の線から、少し後ろへ傾けて生やす（予告の間だけ光る）
    spikes = []
    for index, (along, spike_length) in enumerate(TANK_SPIKES):
        origin = shell_center + vec(0.0, along, 0.0)
        point = trace_surface(shell_outer, origin, (0.0, 0.0, 1.0))
        normal = surface_normal(shell_outer, point)
        axis = normalized(normal + np.array((0.0, -0.35, 0.4)))
        spikes.append(crystal_geometry(point - normal * 0.04, axis, TANK_SPIKE_RADIUS, spike_length * 0.5, spike_length * 0.5, 6,
                                       twist_deg=index * 17.0))

    parts = {"mouse_tank_body": mouse_body("mouse_tank_body", shape), "mouse_tank_face": mouse_face("mouse_tank_face", shape, angry=True),
             "mouse_tank_armor": armor_obj, "mouse_tank_spikes": build_crystals("mouse_tank_spikes", spikes)}
    place_on_ground(parts, "mouse_tank_body")
    return parts


# ---------- ranged：まほうつかいネズミ ----------

# 後ろ足で立つ細い体。中くらいの灰の毛（真っ黒・白っぽくはしない = 猫）。帽子とマントは苔色（紫・紺・水色にしない = 猫の色）
# （大きさ 0.85・暗めの灰 (0.47) では、遊ぶカメラで小さく、床に沈んだ。帽子の先が体力の棒に少しかかるのは構わない（棒は減った敵にしか出ない））
# （中くらいの灰 (0.60) も、舞台の石と同じ色の仲間で見分けがつかなかった → 明るい小麦色（ミルクティー）。白・クリームまでは明るくしない）
RANGED_STYLE = mp.MouseStyle(fur=mp.display_color(0.76, 0.62, 0.46), back=mp.display_color(0.63, 0.50, 0.36),
                             belly=mp.display_color(0.84, 0.72, 0.56), scale=1.0, plump=0.95, ear_scale=0.85, stance="stand")
# 下の帽子・杖の長さは、大きさ 0.85 のときに決めた。大きさを変えても形が同じになるよう、この倍率を掛ける
RANGED_SIZE = RANGED_STYLE.scale / 0.85
# 帽子とマントは、苔色よりはっきりした葉の緑（ネズミ軍の緑の仲間）。帽子の帯は明るい骨色、杖は明るい木の色
COLOR_MOSS = mp.display_color(0.16, 0.56, 0.20)
COLOR_MOSS_DARK = mp.display_color(0.09, 0.34, 0.12)
COLOR_HAT_BAND = mp.display_color(0.88, 0.80, 0.64)
COLOR_WOOD = mp.display_color(0.72, 0.52, 0.30)
# 帽子：つば（頭の中心からの高さ, 半径, 厚みの半分）と、とんがりの 2 本の棒（頭の中心から：付け根, 折れ目, 先と、太さ 3 つ）
# （つば 0.40・とんがり 0.30 では帽子が小さく、先の折れも読めなかった。先は HP のバーにかからない高さまで）
RANGED_BRIM = (0.34, 0.47, 0.035)
RANGED_HAT_JOINTS = ((0.0, -0.03, 0.34), (0.0, -0.06, 0.74), (0.0, -0.38, 0.86))
RANGED_HAT_RADII = (0.34, 0.13, 0.03)
# マント：胴より少し大きい殻の後ろ半分を、肩から背中の中ほどまで
RANGED_CAPE_GROW = 0.07
RANGED_CAPE_THICKNESS = 0.04
# 杖：右の手先を通って、前（+Y）・少し上へ突き出す（付け根, 先）。先に光る玉
# （先を顔の高さ (1.20) にしたら、前から見て玉が顔にかぶったので、横へ・低く）
RANGED_STAFF = ((0.24, 0.05, 0.58), (0.32, 1.02, 1.00))
RANGED_STAFF_RADIUS = 0.045
# （0.13 では、遊ぶカメラで構えの光が 2〜3 画素の点だった。0.18 でもまだ小さかったので、約 1.4 倍）
RANGED_ORB_RADIUS = 0.25


def build_ranged(seed):
    noise = Noise3D(seed)
    shape = mp.MouseShape(seed, RANGED_STYLE)
    head = shape.head_center
    cape_radii = shape.torso_radii + RANGED_CAPE_GROW
    k = RANGED_SIZE
    staff_start = vec(*RANGED_STAFF[0]) * k
    staff_end = vec(*RANGED_STAFF[1]) * k

    def hat(points):
        height, radius, half = (value * k for value in RANGED_BRIM)
        brim = sd_ellipsoid(points - (head + vec(0.0, -0.02 * k, height)), (radius, radius, half))
        joints = [head + vec(*joint) * k for joint in RANGED_HAT_JOINTS]
        cone = mm.sd_chain(points, joints, [radius_value * k for radius_value in RANGED_HAT_RADII], 0.05 * k)
        return smooth_union(brim, cone, 0.05)

    def cape(points):
        outer = sd_ellipsoid(points - shape.torso_center, cape_radii)
        d = np.maximum(outer, -(outer + RANGED_CAPE_THICKNESS))
        # 後ろ半分（少し横まで回り込む）・肩から下 0.55 まで。すそを波打たせる
        d = np.maximum(d, points[:, 1] - (shape.torso_center[1] - 0.05))
        hem = shape.torso_center[2] - 0.32 + 0.04 * np.sin(points[:, 0] * 18.0)
        d = np.maximum(d, hem - points[:, 2])
        return d

    def staff(points):
        return sd_round_cone(points, staff_start, staff_end, RANGED_STAFF_RADIUS * k, RANGED_STAFF_RADIUS * 0.8 * k)

    def robe(points):
        return np.minimum(hat(points), cape(points)) + noise.fbm(points + 4.0, 5.0, 2) * 0.004

    def robe_colors(positions, normals):
        color = np.repeat(COLOR_MOSS[None, :], len(positions), axis=0)
        # マントの内側（下を向いた面）は濃い緑、帽子のつばの上の帯は明るい骨色
        band = smoothstep(0.05, 0.0, np.abs(positions[:, 2] - (head[2] + (RANGED_BRIM[0] + 0.08) * k))) * smoothstep(0.02, 0.0, hat(positions))
        color = mix(color, COLOR_MOSS_DARK, smoothstep(-0.2, -0.7, normals[:, 2]))
        color = mix(color, COLOR_HAT_BAND, band)
        return color * (0.9 + noise.fbm(positions, 4.0, 2)[:, None] * 0.2)

    def staff_colors(positions, normals):
        # 明るい木の色。木目の細かい明暗だけ
        return np.repeat(COLOR_WOOD[None, :], len(positions), axis=0) * (0.9 + noise.fbm(positions * 3.0 + 2.0, 6.0, 2)[:, None] * 0.2)

    robe_obj = prop_object("mouse_ranged_robe", robe, np.array((-0.9, -1.0, 0.3)) * k, np.array((0.9, 1.3, 2.45)) * k, robe_colors)
    # 杖は、帽子・マントとは別の部品（動きの担当が、手で握っている所 RANGED_GRIP を中心に回して掲げるため。座標は体と同じ）
    staff_obj = prop_object("mouse_ranged_staff", staff, np.minimum(staff_start, staff_end) - 0.1, np.maximum(staff_start, staff_end) + 0.1,
                            staff_colors, triangles=600)
    # 手で握っている所（杖の線の上で、右の手先にいちばん近い点）。GameView.h の RANGED_STAFF_GRIP に写す（エンジンの座標は (x, z, y)）
    along = staff_end - staff_start
    grip_t = float(np.clip((shape.paw[0] - staff_start) @ along / (along @ along), 0.0, 1.0))
    print(f"[ranged] staff grip (blender) {np.round(staff_start + along * grip_t, 3)}")

    # 杖の先の玉（構えの間だけ光る）：上下にとがった、面の平らな水晶の玉
    orb_center = staff_end + normalized(staff_end - staff_start) * RANGED_ORB_RADIUS * 0.9
    orb = crystal_geometry(orb_center - np.array((0.0, 0.0, RANGED_ORB_RADIUS * 0.45)), (0.0, 0.0, 1.0), RANGED_ORB_RADIUS,
                           RANGED_ORB_RADIUS * 0.9, RANGED_ORB_RADIUS * 0.8, 6, bottom_tip=RANGED_ORB_RADIUS * 0.8)

    parts = {"mouse_ranged_body": mouse_body("mouse_ranged_body", shape), "mouse_ranged_face": mouse_face("mouse_ranged_face", shape),
             "mouse_ranged_robe": robe_obj, "mouse_ranged_staff": staff_obj, "mouse_ranged_orb": build_crystals("mouse_ranged_orb", [orb])}
    place_on_ground(parts, "mouse_ranged_body")
    return parts


# ---------- turret：ばくだんネズミ ----------

# 持ち主の注文（2026-11-20）：「固定砲台は爆弾を持って投げてくるような感じがいい」。大砲はやめた。
# 後ろ足で立ったネズミ（ちびネズミくらいの大きさ。顔がよく見える）が、頭の前上に丸い爆弾を両手で持ち上げている。
# 浅い緑のヘルメット（目にかからない。耳は横から出る）。足元に爆弾の入った木箱（動かない理由が見て分かる）。石の台は無し（石 = 舞台の色）。
# 毛は黄土色〜明るい茶（舞台の青灰の反対側の、暖かい色）
TURRET_STYLE = mp.MouseStyle(fur=mp.display_color(0.70, 0.48, 0.26), back=mp.display_color(0.57, 0.37, 0.19),
                             belly=mp.display_color(0.82, 0.62, 0.40), scale=1.0, plump=1.0, ear_scale=0.95, stance="lift",
                             offset=(-0.12, 0.0, 0.0))
# ネズミ軍の緑（ヘルメット）。ふちは明るい骨色
COLOR_ARMY_GREEN = mp.display_color(0.14, 0.46, 0.22)
COLOR_ARMY_GREEN_EDGE = mp.display_color(0.30, 0.64, 0.36)
COLOR_BONE = mp.display_color(0.88, 0.80, 0.64)
# 木箱（明るい木）と、板のすき間・ふちの濃い木
COLOR_CRATE = mp.display_color(0.78, 0.56, 0.32)
COLOR_CRATE_DARK = mp.display_color(0.50, 0.32, 0.17)
# 爆弾：黒に近いが、床に沈まないよう少しだけ明るい青みのない黒。上の口金は暗い鉄、導火線は麻の色。光の点（つや）は白
COLOR_BOMB = mp.display_color(0.12, 0.11, 0.12)
COLOR_BOMB_CAP = mp.display_color(0.36, 0.34, 0.33)
COLOR_FUSE = mp.display_color(0.80, 0.66, 0.42)
COLOR_BOMB_SHINE = mp.display_color(0.92, 0.92, 0.92)
# 手に持った爆弾（中心, 半径）。中心の高さ × 0.59 m（当たり判定の半径 0.50 × 1.18）が、GameView.h の TURRET_MUZZLE_HEIGHT（砲弾が出る高さ）
TURRET_BOMB_CENTER = (-0.12, 0.40, 2.56)
TURRET_BOMB_RADIUS = 0.40
# 木箱（中心, 半分の大きさ）と、中からのぞく爆弾 3 つ（中心, 半径）
TURRET_CRATE = ((0.60, -0.40, 0.22), (0.26, 0.24, 0.22))
TURRET_CRATE_BOMBS = (((0.52, -0.46, 0.46), 0.13), ((0.70, -0.34, 0.45), 0.12), ((0.62, -0.52, 0.43), 0.11))
TURRET_CRATE_WALL = 0.035


def bomb_shape(center, radius):
    """丸い爆弾（玉・上の口金・少し後ろへ曲がった導火線）の距離の式と、部品ごとの距離を返す関数。"""
    center = np.asarray(center, dtype=FLOAT)
    up = normalized((0.0, -0.25, 1.0))
    cap_center = center + up * radius * 0.92
    fuse_start = center + up * radius * 1.05
    fuse_mid = fuse_start + vec(0.0, -0.06, 0.12) * (radius / 0.40)
    fuse_end = fuse_mid + vec(0.0, -0.10, 0.06) * (radius / 0.40)

    def ball(points):
        return sd_sphere(points, center, radius)

    def cap(points):
        return sd_round_cone(points, cap_center - up * 0.03, cap_center + up * 0.07 * (radius / 0.40), radius * 0.30, radius * 0.28)

    def fuse(points):
        thick = 0.035 * (radius / 0.40)
        return smooth_union(sd_round_cone(points, fuse_start, fuse_mid, thick, thick), sd_round_cone(points, fuse_mid, fuse_end, thick, thick * 0.8), 0.02)

    def distance(points):
        return np.minimum(np.minimum(ball(points), cap(points)), fuse(points))

    return distance, ball, cap, fuse, fuse_end


def build_turret(seed):
    noise = Noise3D(seed)
    shape = mp.MouseShape(seed, TURRET_STYLE)

    # ---- 手に持った爆弾（別の部品。投げる瞬間に、ゲームの側が描くのをやめる） ----
    bomb_distance, ball, cap, fuse, fuse_end = bomb_shape(TURRET_BOMB_CENTER, TURRET_BOMB_RADIUS)

    def bomb_colors(positions, normals):
        parts = np.stack([ball(positions), cap(positions), fuse(positions)], axis=1)
        owner = np.argmin(parts, axis=1)
        color = np.repeat(COLOR_BOMB[None, :], len(positions), axis=0)
        # 玉の左上前に、つやの白い点（黒い玉が、夜の床の上でも「丸い爆弾」と読める）
        to_point = normalized((-0.45, 0.55, 0.70))
        rel = positions - np.asarray(TURRET_BOMB_CENTER, dtype=FLOAT)
        shine = smoothstep(0.90, 0.97, (rel @ to_point) / TURRET_BOMB_RADIUS)
        color = mix(color, COLOR_BOMB_SHINE, shine * (owner == 0))
        color[owner == 1] = COLOR_BOMB_CAP
        color[owner == 2] = COLOR_FUSE
        return color

    bomb_obj = prop_object("mouse_turret_bomb", bomb_distance, np.asarray(TURRET_BOMB_CENTER) - 0.6, np.asarray(TURRET_BOMB_CENTER) + 0.6,
                           bomb_colors, triangles=900)
    print(f"[turret] bomb center {TURRET_BOMB_CENTER}, fuse tip {np.round(fuse_end, 3)}")

    # ---- ヘルメット・木箱・箱の中の爆弾 ----
    crate_center, crate_half = TURRET_CRATE

    def helmet(points):
        return helmet_distance(points, shape, rim_rise=0.22, thickness=0.05, grow=0.05, back_shift=0.12)

    def crate(points):
        box = sd_box(points - vec(*crate_center), crate_half, 0.03)
        # 上を開けた箱：内側をくり抜く
        inner = sd_box(points - (vec(*crate_center) + vec(0.0, 0.0, TURRET_CRATE_WALL * 2.0)),
                       np.asarray(crate_half) - TURRET_CRATE_WALL, 0.02)
        return np.maximum(box, -inner)

    def crate_bombs(points):
        d = np.full(len(points), 10.0, dtype=FLOAT)
        for center, radius in TURRET_CRATE_BOMBS:
            d = np.minimum(d, sd_sphere(points, center, radius))
        return d

    def gear(points):
        d = np.minimum(np.minimum(helmet(points), crate(points)), crate_bombs(points))
        return d + noise.fbm(points + 3.0, 5.0, 2) * 0.005

    def gear_colors(positions, normals):
        parts = np.stack([helmet(positions), crate(positions), crate_bombs(positions)], axis=1)
        owner = np.argmin(parts, axis=1)
        green = mix(np.repeat(COLOR_ARMY_GREEN[None, :], len(positions), axis=0), COLOR_ARMY_GREEN_EDGE,
                    smoothstep(0.6, 0.95, normals[:, 2]) * 0.6)
        # ヘルメットのふちは明るい骨色の帯
        rim_height = shape.head_center[2] + 0.22 * 2.0 * 0.0
        rim = smoothstep(0.05, 0.0, helmet(positions)) * smoothstep(0.06, 0.0, np.abs(
            positions[:, 2] - (shape.head_center[2] + 0.22 + 0.22 * np.clip((positions[:, 1] - shape.head_center[1] + 0.12) / shape.head_radius, -1.0, 1.0)) - 0.02))
        green = mix(green, COLOR_BONE, rim)
        # 木箱：板の段（横の溝）と、ふちを濃く
        board = np.abs(np.mod(positions[:, 2] + 0.02, 0.15) - 0.075)
        wood = mix(np.repeat(COLOR_CRATE[None, :], len(positions), axis=0), COLOR_CRATE_DARK, smoothstep(0.055, 0.075, board) * 0.8)
        bomb = np.repeat(COLOR_BOMB[None, :], len(positions), axis=0)
        bomb = mix(bomb, COLOR_BOMB_SHINE, smoothstep(0.75, 0.95, normals[:, 2]) * 0.25)
        color = green.copy()
        color[owner == 1] = wood[owner == 1]
        color[owner == 2] = bomb[owner == 2]
        return color

    gear_obj = prop_object("mouse_turret_gear", gear, (-1.0, -1.0, -0.05), (1.0, 1.0, 2.6), gear_colors, triangles=3000)

    parts = {"mouse_turret_body": mouse_body("mouse_turret_body", shape), "mouse_turret_face": mouse_face("mouse_turret_face", shape),
             "mouse_turret_gear": gear_obj, "mouse_turret_bomb": bomb_obj}
    place_on_ground(parts, "mouse_turret_body")
    return parts


# ---------- ここから実行 ----------

# 種類の名前 → 作る関数。並び順が乱数の種の番号になるので、新しい種類は必ず最後に足すこと
KIND_BUILDERS = [
    ("basic", build_basic),
    ("tank", build_tank),
    ("ranged", build_ranged),
    ("turret", build_turret),
]


# 影絵の確認画像：1種類ぶんの幅（m）と、その画素数
SILHOUETTE_SPAN = 3.4
SILHOUETTE_PIXELS = 256


def silhouette_mask(objects):
    """真上から見た影絵（中 = True）。三角形を1つずつ、上から見た平面に塗りつぶす。前（+Y）が画像の上。"""
    mask = np.zeros((SILHOUETTE_PIXELS, SILHOUETTE_PIXELS), dtype=bool)
    scale = SILHOUETTE_PIXELS / SILHOUETTE_SPAN
    for obj in objects:
        mesh = obj.data
        mesh.calc_loop_triangles()
        positions = get_positions(mesh)[:, 0:2] * scale + SILHOUETTE_PIXELS / 2.0
        triangles = np.empty(len(mesh.loop_triangles) * 3, dtype=np.int32)
        mesh.loop_triangles.foreach_get("vertices", triangles)
        for a, b, c in positions[triangles.reshape(-1, 3)]:
            low = np.floor(np.minimum(np.minimum(a, b), c)).astype(int).clip(0, SILHOUETTE_PIXELS - 1)
            high = np.ceil(np.maximum(np.maximum(a, b), c)).astype(int).clip(0, SILHOUETTE_PIXELS - 1)
            xs, ys = np.meshgrid(np.arange(low[0], high[0] + 1) + 0.5, np.arange(low[1], high[1] + 1) + 0.5)
            # 3つの辺のどちら側にあるかで、三角形の中かどうかを決める（向きはどちらでもよい）
            d0 = (b[0] - a[0]) * (ys - a[1]) - (b[1] - a[1]) * (xs - a[0])
            d1 = (c[0] - b[0]) * (ys - b[1]) - (c[1] - b[1]) * (xs - b[0])
            d2 = (a[0] - c[0]) * (ys - c[1]) - (a[1] - c[1]) * (xs - c[0])
            inside = ((d0 >= 0) & (d1 >= 0) & (d2 >= 0)) | ((d0 <= 0) & (d1 <= 0) & (d2 <= 0))
            mask[low[1]:high[1] + 1, low[0]:high[0] + 1] |= inside
    return mask


def save_silhouettes(masks):
    """種類ごとの影絵を横に並べて、白地に黒で captures/enemies/silhouettes.png に書く。"""
    sheet = np.concatenate(masks, axis=1)
    rgba = np.ones((sheet.shape[0], sheet.shape[1], 4), dtype=FLOAT)
    rgba[sheet, 0:3] = 0.0
    image = bpy.data.images.new("silhouettes", sheet.shape[1], sheet.shape[0])
    image.pixels.foreach_set(rgba.ravel())
    image.filepath_raw = os.path.join(mm.PREVIEW_DIR, "silhouettes.png")
    image.file_format = "PNG"
    image.save()
    bpy.data.images.remove(image)


def main():
    only, preview = mm.parse_arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    camera = None
    if preview:
        # 確認用の画像（横・前・斜め上の3枚）は captures/enemies/ に出す
        mm.PREVIEW_DIR = os.path.join(mm.PROJECT_DIR, "captures", "enemies")
        os.makedirs(mm.PREVIEW_DIR, exist_ok=True)
        camera = mm.setup_preview_scene()
    masks = []
    for index, (kind, builder) in enumerate(KIND_BUILDERS):
        if only is not None and kind not in only:
            continue
        start = time.time()
        parts = builder([ENEMY_SEED, index])
        total = 0
        for name, obj in parts.items():
            obj.data.calc_loop_triangles()
            total += len(obj.data.loop_triangles)
            # ネズミの体だけ、頂点色の a（毛の量）を残す
            export_fbx(obj.data, mm.model_source_path(name), keep_alpha=name.startswith("mouse_"))
        print(f"[build] {kind}: {total} triangles in all, {time.time() - start:.1f} s")
        if preview:
            mm.render_preview(list(parts.values()), camera, "enemy_" + kind)
            masks.append(silhouette_mask(parts.values()))
    if preview and masks:
        save_silhouettes(masks)


if __name__ == "__main__":
    main()
