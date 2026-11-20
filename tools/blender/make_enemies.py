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
    obj = build_object(name, shape.distance, (-1.15 * s, -2.25 * s, -0.10 * s), (1.15 * s, 1.60 * s, 2.45 * s),
                       MOUSE_BODY_VOXEL, MOUSE_BODY_TRIANGLES, smooth_iterations=2)
    rgb, fur = shape.colors(obj.data)
    mm.set_colors(obj.data, rgb)
    rgba = np.empty(len(obj.data.vertices) * 4, dtype=FLOAT)
    obj.data.color_attributes["Col"].data.foreach_get("color", rgba)
    rgba = rgba.reshape(-1, 4)
    rgba[:, 3] = np.clip(fur, 0.0, 1.0)
    obj.data.color_attributes["Col"].data.foreach_set("color", rgba.ravel())
    return obj


def mouse_face(name, shape):
    """ネズミの顔：丸い黒い目（白い光の点 2 つ）・ピンクの鼻・小さい前歯 2 本。体の表面に半分うめて置く。"""
    s = shape.style.scale
    body = shape.smooth_distance
    features = []
    for side in (1.0, -1.0):
        look = (side * MOUSE_EYE_LOOK[0], MOUSE_EYE_LOOK[1], MOUSE_EYE_LOOK[2])
        eye = face_feature(body, shape.head_center, look, np.asarray(MOUSE_EYE_RADII) * s, mp.COLOR_EYE_BLACK, depth=0.45)
        features.append(eye)
        # 大きい光の点（上・外より）と、小さい光の点（下・内より）。丸い目がうるんで見える
        features.append(shine_feature(eye, (side * 0.28, 0.40, 0.66), MOUSE_EYE_RADII[0] * s * 0.36))
        features.append(shine_feature(eye, (-side * 0.26, -0.42, 0.74), MOUSE_EYE_RADII[0] * s * 0.16))
    nose_frame = surface_frame(normalized(shape.nose_center - shape.snout[0]))
    features.append({"center": shape.nose_center, "frame": nose_frame, "radii": np.array((0.115, 0.09, 0.09), dtype=FLOAT) * s,
                     "color": mp.COLOR_NOSE, "cut": None, "iris": False})
    tooth_frame = surface_frame((0.0, 1.0, 0.0))
    for center in shape.tooth_centers:
        features.append({"center": center, "frame": tooth_frame, "radii": np.array((0.030, 0.060, 0.022), dtype=FLOAT) * s,
                         "color": mp.COLOR_TOOTH, "cut": None, "iris": False})
    return build_face(name, features)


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
BASIC_STYLE = mp.MouseStyle(fur=mp.display_color(0.55, 0.46, 0.40), back=mp.display_color(0.42, 0.34, 0.30),
                            belly=mp.display_color(0.70, 0.60, 0.52), scale=1.10, plump=1.15, ear_scale=1.0, stance="run")


def build_basic(seed):
    shape = mp.MouseShape(seed, BASIC_STYLE)
    parts = {"mouse_basic_body": mouse_body("mouse_basic_body", shape), "mouse_basic_face": mouse_face("mouse_basic_face", shape)}
    place_on_ground(parts, "mouse_basic_body")
    return parts


# ---------- tank：石のよろいを背負った、角のあるスライム ----------

# よろい：体の上に、上から見て六角形のふたのような甲羅をかぶせる（丸いかたまりに見せないため。ほかの3種類は丸い）。
# 甲羅は、体より大きなドームを六角柱で切った形。ふちは体の横へ張り出し、その下に赤いゼリーがのぞく。
# 角度は、体の中心から見て「真上 = 0 度、後ろ向きがプラス」。これより前は切り落として、顔を出す
TANK_SHELL_FRONT_DEG = -36.0
# 甲羅のふちの高さ。これより下は赤い体
TANK_SHELL_RIM_HEIGHT = 0.46
# 切る前のドーム（中心, 半径）。体（半径 1）より大きいので、六角形の角まで甲羅が届く
TANK_SHELL_DOME_CENTER = (0.0, -0.05, 0.36)
TANK_SHELL_DOME_RADII = (1.32, 1.32, 0.80)
# 上から見た六角形の、中心から辺までの距離（角までは 1.15 倍）。角は左右（x 方向）に向ける
TANK_HEX_INRADIUS = 1.02
# 帯1枚の幅（度）。各帯は前のふちが低く、後ろのふちが高い。後ろのふちが段になる。
# （21 度では帯が細かすぎて、上から見るとパンの焼き目のような格子に見えた）
TANK_BAND_DEG = 42.0
TANK_BAND_STEP = 0.12
# 帯を左右3列に割る溝の位置（中心からの横の距離）と幅
TANK_COLUMN_X = 0.42
TANK_GROOVE_HALF_WIDTH = 0.036
# 背中の水晶のトゲ（真上からの角度, 長さ）。背骨の線に沿って並べる
TANK_SPIKES = [(-14.0, 0.50), (22.0, 0.66), (58.0, 0.50)]
# 角の付け根・曲がり目・先と、それぞれの太さ（右の角。左は x の符号を逆にする）。
# 上から見て、甲羅の輪郭（角まで 1.17）の外へはっきり飛び出す長さにする
TANK_HORN_JOINTS = ((0.55, 0.32, 0.66), (1.05, 0.52, 0.86), (1.40, 0.92, 1.10))
TANK_HORN_RADII = (0.20, 0.13, 0.03)


def build_tank(seed):
    noise = Noise3D(seed)

    @ground
    def body(points):
        # 横に広くて低いかたまり
        d = sd_ellipsoid(points - vec(0.0, 0.0, 0.40), (1.0, 1.05, 0.62))
        d = smooth_union(d, sd_ellipsoid(points - vec(0.0, -0.10, 0.62), (0.74, 0.80, 0.46)), 0.25)
        return d + noise.fbm(points, 1.0, 2) * 0.035

    core = (0.0, -0.05, 0.42)
    core_array = np.asarray(core, dtype=FLOAT)

    def shell_pitch(points):
        """体の中心から見た、前後の角度（真上 0・後ろがプラス）と、中心からの距離。"""
        rel = points - core_array
        return np.degrees(np.arctan2(-rel[:, 1], rel[:, 2])), length(rel)

    def band_phase(pitch):
        """帯の中での位置（0 = 前のふち、1 = 後ろのふち）。"""
        return np.mod((pitch - TANK_SHELL_FRONT_DEG) / TANK_BAND_DEG, 1.0)

    def hexagon(points):
        """上から見た六角形までの距離（中はマイナス）。角は左右を向く。"""
        d = None
        for corner in range(6):
            angle = math.radians(30.0 + 60.0 * corner)
            side = points[:, 0] * math.cos(angle) + points[:, 1] * math.sin(angle) - TANK_HEX_INRADIUS
            d = side if d is None else np.maximum(d, side)
        return d

    def dome(points):
        return sd_ellipsoid(points - np.asarray(TANK_SHELL_DOME_CENTER, dtype=FLOAT), TANK_SHELL_DOME_RADII)

    # 怒った眉：目の上に、内側が下がった石の出っぱり
    brows = []
    for side in (1.0, -1.0):
        point = trace_surface(body, core, (side * 0.32, 1.0, 0.40))
        normal = surface_normal(body, point)
        brows.append((point + normal * 0.02, surface_frame(normal, -side * 22.0)))

    def horn_distance(points, side):
        joints = [np.array(joint) * np.array((side, 1.0, 1.0)) for joint in TANK_HORN_JOINTS]
        horn = sd_round_cone(points, joints[0], joints[1], TANK_HORN_RADII[0], TANK_HORN_RADII[1])
        return smooth_union(horn, sd_round_cone(points, joints[1], joints[2], TANK_HORN_RADII[1], TANK_HORN_RADII[2]), 0.05)

    def stone(points):
        # 甲羅：ドームから体をくり抜いた殻。帯ごとにドームを段々に高くして、後ろのふちに段を作る
        pitch, reach = shell_pitch(points)
        d = np.maximum(dome(points) - TANK_BAND_STEP * band_phase(pitch), -body(points) - 0.03)
        # 上から見て六角形に切り、ふちの高さより下と、顔の前を切り落とす
        d = np.maximum(d, hexagon(points))
        d = np.maximum(d, TANK_SHELL_RIM_HEIGHT - points[:, 2])
        d = np.maximum(d, np.radians(TANK_SHELL_FRONT_DEG - pitch) * reach)
        # 帯を左右3列の板に割る溝
        d = np.maximum(d, -(np.abs(np.abs(points[:, 0]) - TANK_COLUMN_X) - TANK_GROOVE_HALF_WIDTH))
        for center, frame in brows:
            d = smooth_union(d, sd_box(to_local(points, center, frame), (0.19, 0.055, 0.06), 0.03), 0.02)
        # 前へ張り出した2本の角
        for side_sign in (1.0, -1.0):
            d = smooth_union(d, horn_distance(points, side_sign), 0.04)
        return d + noise.fbm(points * 1.0 + 7.0, 6.0, 2) * 0.012

    stone_obj = build_object("enemy_tank_stone", stone, (-1.75, -1.45, 0.0), (1.75, 1.45, 1.75), PART_VOXEL, STONE_TRIANGLES,
                             smooth_iterations=0, sharp_angle_deg=40.0)
    mesh = stone_obj.data
    positions = get_positions(mesh)
    normals = get_vertex_normals(mesh)
    # 甲羅は赤茶。板の後ろのふち（段）と、甲羅のふちは明るくして、板の重なりと六角形の輪郭が読めるようにする
    pitch, _ = shell_pitch(positions)
    edge = np.maximum(smoothstep(0.62, 0.95, band_phase(pitch)),
                      1.0 - smoothstep(TANK_SHELL_RIM_HEIGHT + 0.02, TANK_SHELL_RIM_HEIGHT + 0.10, positions[:, 2]))
    shell_color = np.repeat(COLOR_ARMOR[None, :], len(positions), axis=0)
    shell_color = mix(shell_color, COLOR_ARMOR_EDGE, np.maximum(edge, smoothstep(0.55, 0.95, normals[:, 2]) * 0.15))
    shell_color *= (0.85 + noise.fbm(positions, 4.0, 2)[:, None] * 0.5)
    # 角は骨のような明るい色（先は暗く）
    horn_weight = np.zeros(len(positions), dtype=FLOAT)
    for side_sign in (1.0, -1.0):
        horn_weight = np.maximum(horn_weight, 1.0 - smoothstep(0.0, 0.05, horn_distance(positions, side_sign)))
    horn_color = mix(np.repeat(COLOR_HORN[None, :], len(positions), axis=0), COLOR_HORN_TIP, smoothstep(0.95, 1.12, positions[:, 2]))
    colors = shell_color * (1.0 - horn_weight[:, None]) + horn_color * horn_weight[:, None]
    set_colors(mesh, colors * occlusion_shade(stone, mesh)[:, None])

    # 背骨の線に沿って、甲羅から赤い水晶のトゲを生やす
    spikes = []
    for index, (pitch_deg, spike_length) in enumerate(TANK_SPIKES):
        direction = np.array((0.0, -math.sin(math.radians(pitch_deg)), math.cos(math.radians(pitch_deg))))
        point = trace_surface(dome, core, direction)
        normal = surface_normal(dome, point)
        base = point - normal * 0.04
        axis = normalized(normal + np.array((0.0, -0.25, 0.6)))
        spikes.append(crystal_geometry(base, axis, 0.13, spike_length * 0.55, spike_length * 0.45, 6, twist_deg=index * 17.0))
    crystal_obj = build_crystals("enemy_tank_crystal", spikes)

    features = eye_pair(body, core, 0.32, 0.20, (0.13, 0.13, 0.06), angry=True, shine=0.28)
    # 横長の口と、下の牙2本
    features.append(face_feature(body, core, (0.0, 1.0, -0.05), (0.21, 0.04, 0.04), COLOR_MOUTH))
    for side in (1.0, -1.0):
        features.append(face_feature(body, core, (side * 0.13, 1.0, -0.02), (0.035, 0.06, 0.035), COLOR_FANG, depth=0.2))

    parts = {"enemy_tank_body": jelly_body("enemy_tank_body", body), "enemy_tank_stone": stone_obj,
             "enemy_tank_crystal": crystal_obj, "enemy_tank_face": build_face("enemy_tank_face", features)}
    normalize_kind(parts, "enemy_tank_body", FOOTPRINT_HEIGHT)
    return parts


# ---------- ranged：頭の上に光る水晶を浮かべた、細長いスライム ----------

# 砲口の位置（体の正面から前へ長く出す）
RANGED_MUZZLE = (0.0, 1.62, 0.86)
# 足元の横幅の半分。当たり判定の円（半径 1）より少し細くして、前後に長い形を強める（ひれを入れると 1 に近くなる）
# （大きくすると頭上の水晶が HP のバー（地面から 半径×2+0.35）にかかる）
RANGED_HALF_WIDTH = 0.86


def build_ranged(seed):
    noise = Noise3D(seed)

    @ground
    def body(points):
        # 前後に長い、細長いしずく。前へ長い砲身（弾を撃つ口）が突き出て、後ろには2本のひれがたなびく。
        # 上から見ると「砲台」のように、狙っている向き（砲身の向き）が読める
        d = sd_ellipsoid(points - vec(0.0, -0.08, 0.42), (0.80, 1.15, 0.52))
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.0, 0.55), (0.0, -0.06, 1.40), 0.55, 0.20), 0.30)
        d = smooth_union(d, sd_sphere(points, (0.0, -0.12, 1.58), 0.09), 0.20)
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.40, 0.78), RANGED_MUZZLE, 0.25, 0.18), 0.16)
        # 砲口のふくらみと、その奥の穴
        d = smooth_union(d, sd_sphere(points, RANGED_MUZZLE, 0.23), 0.06)
        d = smooth_subtract(d, sd_sphere(points, np.array(RANGED_MUZZLE) + np.array((0.0, 0.12, 0.0)), 0.14), 0.04)
        for side in (1.0, -1.0):
            d = smooth_union(d, sd_round_cone(points, (side * 0.42, -0.72, 0.30), (side * 0.82, -1.28, 0.16), 0.17, 0.05), 0.14)
        return d + noise.fbm(points, 1.2, 2) * 0.03

    eye = face_feature(body, (0.0, 0.0, 1.18), (0.0, 1.0, 0.18), (0.21, 0.21, 0.09), COLOR_EYE_WHITE, depth=0.3, iris=True)
    features = [eye, shine_feature(eye, (0.32, 0.36, 0.72), 0.05), shine_feature(eye, (-0.22, -0.30, 0.80), 0.022)]
    # 筒の口の奥は暗い（頂点色を暗くした、うめた玉）
    features.append({"center": np.array(RANGED_MUZZLE, dtype=FLOAT) + np.array((0.0, 0.02, 0.0), dtype=FLOAT),
                     "frame": surface_frame((0.0, 1.0, 0.0)), "radii": np.array((0.12, 0.12, 0.06), dtype=FLOAT),
                     "color": COLOR_MOUTH, "cut": None, "iris": False})

    # 頭の先から少し離して浮かべる（すき間が見えると「浮いている」と分かる）
    crystal_center = np.array((0.0, -0.06, 2.04))
    crystal = crystal_geometry(crystal_center - np.array((0.0, 0.0, 0.10)), (0.0, 0.0, 1.0), 0.20, 0.16, 0.26, 6, bottom_tip=0.14)
    halo = torus_geometry(crystal_center, normalized((0.0, -0.25, 1.0)), 0.36, 0.038, 28, 6)
    shards = [crystal_geometry(crystal_center + np.array((0.36 * math.cos(a), 0.36 * math.sin(a), -0.02)), (0.0, 0.0, 1.0),
                               0.035, 0.03, 0.06, 4, bottom_tip=0.05) for a in (0.3, 2.4, 4.5)]

    parts = {"enemy_ranged_body": jelly_body("enemy_ranged_body", body),
             "enemy_ranged_face": build_face("enemy_ranged_face", features),
             "enemy_ranged_crystal": build_crystals("enemy_ranged_crystal", [crystal, halo] + shards)}
    # 横幅で合わせる（前後の長さで合わせると、砲身とひれのせいで体が小さくなりすぎる）
    normalize_kind(parts, "enemy_ranged_body", FOOTPRINT_HEIGHT, by_width=True, target=RANGED_HALF_WIDTH)
    return parts


# ---------- turret：石のつぼから生えた、動かないスライム ----------

# 台座：四角い石の祭壇（砲座）。上から見て四角く、「ここから動かない設置物」と読めるようにする（丸いつぼは鉢植えに見えた）。
# 下の段（中心の高さ, 半分の大きさ）と、45 度回した上の段、四すみの石柱（位置, 高さ）
TURRET_BASE_TIER = (0.15, (0.95, 0.95, 0.15))
TURRET_TOP_TIER = (0.40, (0.66, 0.66, 0.11))
TURRET_PILLAR_OFFSET = 0.76
TURRET_PILLAR_HEIGHT = 0.80
TURRET_PILLAR_HALF = 0.12
# 足元の横幅の半分（四角の辺まで）。角まではこの 1.4 倍になるので、当たり判定の円（1）より少し小さくする
TURRET_HALF_WIDTH = 0.90


def build_turret(seed):
    noise = Noise3D(seed)

    def pot(points):
        # 下の段：四角い板。すみだけ少し面取りする
        height, half = TURRET_BASE_TIER
        d = sd_box(points - vec(0.0, 0.0, height), half, 0.03)
        diamond = (np.abs(points[:, 0]) + np.abs(points[:, 1])) / math.sqrt(2.0) - half[0] * 1.30
        d = np.maximum(d, diamond)
        # 上の段：45 度回した四角（上から見ると、四角に菱形が重なった祭壇の形）
        height, half = TURRET_TOP_TIER
        turned = to_local(points, (0.0, 0.0, height), rotation(0.0, 0.0, 45.0))
        d = np.minimum(d, sd_box(turned, half, 0.03))
        # 四すみの石柱。先を四角錐にとがらせる
        for sx in (1.0, -1.0):
            for sy in (1.0, -1.0):
                local = points - vec(sx * TURRET_PILLAR_OFFSET, sy * TURRET_PILLAR_OFFSET, 0.0)
                pillar = sd_box(local - vec(0.0, 0.0, TURRET_PILLAR_HEIGHT * 0.5), (TURRET_PILLAR_HALF, TURRET_PILLAR_HALF, TURRET_PILLAR_HEIGHT * 0.5), 0.02)
                tip = (np.abs(local[:, 0]) + np.abs(local[:, 1])) * 0.9 + local[:, 2] - TURRET_PILLAR_HEIGHT - 0.04
                d = np.minimum(d, np.maximum(pillar, tip))
        return d + noise.fbm(points + 3.0, 5.0, 2) * 0.016

    def body(points):
        # 祭壇の上に座った、ゼリーのかたまり。上の段に広がる平たいすそでつながる（たれるゼリーは牙に見えたのでやめた）
        d = sd_ellipsoid(points - vec(0.0, 0.0, 1.00), (0.66, 0.66, 0.52))
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.0, 1.30), (0.0, -0.14, 1.66), 0.24, 0.06), 0.20)
        d = smooth_union(d, sd_ellipsoid(points - vec(0.0, 0.0, 0.54), (0.60, 0.60, 0.09)), 0.12)
        return d + noise.fbm(points, 1.2, 2) * 0.03

    pot_obj = build_object("enemy_turret_stone", pot, (-1.25, -1.25, -0.05), (1.25, 1.25, 1.0), PART_VOXEL, STONE_TRIANGLES,
                           smooth_iterations=0, sharp_angle_deg=40.0)
    mesh = pot_obj.data
    positions = get_positions(mesh)
    normals = get_vertex_normals(mesh)
    grime = noise.fbm(positions, 3.5, 3)
    # 冷たい灰色の石。上を向いた面は明るく（段の形が読める）、地面ぎわと汚れは暗く
    pot_color = mix(np.repeat(COLOR_ALTAR[None, :], len(positions), axis=0), COLOR_ALTAR_DARK,
                    smoothstep(0.0, 0.25, grime) + (1.0 - smoothstep(0.0, 0.12, positions[:, 2])) * 0.5)
    pot_color = mix(pot_color, COLOR_ALTAR_EDGE, smoothstep(0.6, 0.95, normals[:, 2]) * 0.6)
    set_colors(mesh, pot_color * occlusion_shade(pot, mesh)[:, None])

    center = (0.0, 0.0, 1.08)
    features = eye_pair(body, center, 0.34, 0.16, (0.11, 0.14, 0.06))
    # 口は、つぼのふちに隠れない高さに置く
    features.append(face_feature(body, center, (0.0, 1.0, -0.06), (0.07, 0.06, 0.04), COLOR_MOUTH))

    parts = {"enemy_turret_stone": pot_obj, "enemy_turret_body": jelly_body("enemy_turret_body", body),
             "enemy_turret_face": build_face("enemy_turret_face", features)}
    normalize_kind(parts, "enemy_turret_stone", 1.0, by_width=True, target=TURRET_HALF_WIDTH)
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
