# -*- coding: utf-8 -*-
"""敵（ゼリー状の魔物の一族）4種類のモデルを作って、独自形式 .sfm に書き出す。

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/make_enemies.py
    blender -b -P tools/blender/make_enemies.py -- --only tank,ranged   … 一部の種類だけ作り直す
    blender -b -P tools/blender/make_enemies.py -- --preview             … 確認用の画像も出す（captures/enemies/）

形の作り方は make_models.py と同じ（距離の式 → surface nets → 頂点色 → export_sfm）。道具もそこから借りる。

4種類は、遊ぶときの見下ろしカメラで「影絵だけで」見分けられるように、形の目印を変えてある。
    basic   … ふつうのスライム。しずく形で、頭の先が後ろへ少し巻く。目2つ
    tank    … 背中に石のよろいと赤い水晶のトゲ、前に2本の角。横に広くて低い。怒った目
    ranged  … 縦に細長く、前に弾を撃つ筒（口）が突き出ている。頭の上に光る水晶と輪が浮かぶ。大きな目1つ
    turret  … 石のつぼから生えて、ふちからゼリーがたれている（動かない敵）

1種類は、いくつかの部品（.sfm）でできている。エンジンが材質を部品ごとに変えるため（ゼリー・顔・石・水晶）。
どの部品も同じ座標で作ってあるので、エンジンは同じ行列で重ねて置けばよい（ぷるぷる揺れても部品がずれない）。
    slime.sfm / enemy_<種類>_body.sfm   ゼリーの体（basic の体は、前からある slime.sfm の名前のまま）
    enemy_<種類>_face.sfm               目・口（頂点色に、黒目・白目・光の点の色が入っている）
    enemy_<種類>_stone.sfm              石の部品（よろい・角・つぼ）。頂点色に石の色
    enemy_<種類>_crystal.sfm            光る水晶。頂点色は明るさ（先ほど明るい）

大きさの決まり（エンジン側が、この前提で「当たり判定の半径 × 1.18」倍して置く）:
    足元（地面に近い所）の半径がちょうど 1、底が高さ 0、前が +Y（エンジンの +Z）。

座標は Blender のもの（X = 左右、Y = 前、Z = 上）で書く。エンジン（Y が上、+Z が前）への変換は export_sfm がやる。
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
from make_models import (FLOAT, Noise3D, build_object, compute_occlusion, export_sfm, get_positions,
                         get_vertex_normals, length, normalized, numeric_gradient, sd_box, sd_ellipsoid,
                         sd_revolve, sd_round_cone, sd_sphere, set_colors, set_positions, smooth_intersect,
                         smooth_subtract, smooth_union, smoothstep, to_local, vec)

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
COLOR_ARMOR = display_color(0.70, 0.30, 0.22)
COLOR_ARMOR_EDGE = display_color(1.00, 0.74, 0.52)
COLOR_HORN = display_color(0.86, 0.78, 0.62)
COLOR_HORN_TIP = display_color(0.40, 0.32, 0.28)
COLOR_POT = display_color(0.80, 0.68, 0.54)
COLOR_POT_DARK = display_color(0.50, 0.41, 0.34)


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
    obj = build_object(name, distance, (-1.35, -1.35, -0.15), (1.35, 1.45, 2.0), BODY_VOXEL, BODY_TRIANGLES,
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

def normalize_kind(parts, reference_name, footprint_height):
    """reference の足元の半径を 1・底を高さ 0 にする拡大を、全部の部品に同じだけかける（部品どうしがずれない）。"""
    reference = get_positions(parts[reference_name].data)
    bottom = reference[:, 2].min()
    low = reference[reference[:, 2] < bottom + footprint_height]
    scale = 1.0 / np.sqrt(low[:, 0] ** 2 + low[:, 1] ** 2).max()
    for obj in parts.values():
        positions = get_positions(obj.data)
        positions[:, 2] -= bottom
        set_positions(obj.data, positions * scale)
    print(f"[enemies] {reference_name}: scale {scale:.3f}")


# ---------- basic：ふつうのスライム ----------

def build_basic(seed):
    noise = Noise3D(seed)

    @ground
    def body(points):
        # どっしりした下の玉と、上の玉をなめらかにつなぎ、頭の先を後ろへ少し巻かせる
        d = sd_ellipsoid(points - vec(0.0, 0.0, 0.52), (1.0, 1.0, 0.74))
        d = smooth_union(d, sd_sphere(points, (0.0, -0.04, 0.80), 0.52), 0.30)
        d = smooth_union(d, sd_round_cone(points, (0.0, -0.04, 1.02), (0.0, -0.22, 1.42), 0.20, 0.06), 0.22)
        return d + noise.fbm(points, 1.1, 2) * 0.04

    center = (0.0, 0.0, 0.62)
    features = eye_pair(body, center, 0.36, 0.10, (0.13, 0.17, 0.07))
    # にっこりした小さい口
    features.append(face_feature(body, center, (0.0, 1.0, -0.26), (0.14, 0.065, 0.04), COLOR_MOUTH, cut=((0.0, 1.0, 0.0), 0.15)))

    parts = {"slime": jelly_body("slime", body), "enemy_basic_face": build_face("enemy_basic_face", features)}
    normalize_kind(parts, "slime", FOOTPRINT_HEIGHT)
    return parts


# ---------- tank：石のよろいを背負った、角のあるスライム ----------

# よろい：体の上半分を、前から後ろへ重なり合う甲羅の板（センザンコウやアルマジロのような帯）で覆う。
# 角度は、体の中心から見て「真上 = 0 度、後ろ向きがプラス」。この範囲を覆う
TANK_SHELL_FRONT_DEG = -36.0
TANK_SHELL_BACK_DEG = 96.0
# 横は、真上からこの角度まで覆う（それより下の横腹はゼリーが見える）
# （72 度まで覆うと、上から見て赤いゼリーがほとんど隠れ、赤い敵だと分からなくなった）
TANK_SHELL_SIDE_DEG = 62.0
# 帯1枚の幅（度）。各帯は前のふちが薄く、後ろのふちが厚い。後ろのふちが次の帯の上に段になってかぶさる
TANK_BAND_DEG = 21.0
TANK_SHELL_THIN = 0.05
TANK_SHELL_THICK = 0.15
# 帯を左右3列に割る溝の位置（中心からの横の距離）と幅
TANK_COLUMN_X = 0.36
TANK_GROOVE_HALF_WIDTH = 0.018
# 背中の水晶のトゲ（真上からの角度, 長さ）。背骨の線に沿って並べる
TANK_SPIKES = [(-12.0, 0.46), (16.0, 0.62), (44.0, 0.52), (72.0, 0.38)]
# 角の付け根・曲がり目・先と、それぞれの太さ（右の角。左は x の符号を逆にする）
TANK_HORN_JOINTS = ((0.42, 0.20, 0.86), (0.73, 0.46, 1.12), (0.73, 0.85, 1.43))
TANK_HORN_RADII = (0.18, 0.12, 0.026)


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

    def shell_angles(points):
        """体の中心から見た、前後の角度（真上 0・後ろがプラス）と、横への開き（度）。"""
        rel = points - core_array
        pitch = np.degrees(np.arctan2(-rel[:, 1], rel[:, 2]))
        side = np.degrees(np.arctan2(np.abs(rel[:, 0]), np.sqrt(rel[:, 1] ** 2 + rel[:, 2] ** 2)))
        return pitch, side, length(rel)

    def band_phase(pitch):
        """帯の中での位置（0 = 前のふち、1 = 後ろのふち）。"""
        return np.mod((pitch - TANK_SHELL_FRONT_DEG) / TANK_BAND_DEG, 1.0)

    def shell_thickness(pitch, side):
        # 横のふちに近づくほど段をなくして、一定の厚みのふち（甲羅の縁）にする。
        # 段のままだと、ふちがギザギザになって髪の毛の房のように見えた
        steps = smoothstep(TANK_SHELL_SIDE_DEG, TANK_SHELL_SIDE_DEG - 22.0, side)
        rim = (TANK_SHELL_THIN + TANK_SHELL_THICK) * 0.5
        stepped = TANK_SHELL_THIN + (TANK_SHELL_THICK - TANK_SHELL_THIN) * band_phase(pitch)
        return rim + (stepped - rim) * steps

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
        # 甲羅：体の表面から外へ、帯ごとに厚みの変わる層。後ろのふちが段になって、次の帯にかぶさる
        surface = body(points)
        pitch, side, reach = shell_angles(points)
        d = np.maximum(surface - shell_thickness(pitch, side), -surface - 0.03)
        # 覆う範囲の外を切る（角度の差を、だいたいの長さに直して使う）
        outside_deg = np.maximum(np.maximum(pitch - TANK_SHELL_BACK_DEG, TANK_SHELL_FRONT_DEG - pitch), side - TANK_SHELL_SIDE_DEG)
        d = np.maximum(d, np.radians(outside_deg) * reach)
        # 帯を左右3列の板に割る溝
        d = np.maximum(d, -(np.abs(np.abs(points[:, 0]) - TANK_COLUMN_X) - TANK_GROOVE_HALF_WIDTH))
        for center, frame in brows:
            d = smooth_union(d, sd_box(to_local(points, center, frame), (0.19, 0.055, 0.06), 0.03), 0.02)
        # 前へ張り出した2本の角
        for side_sign in (1.0, -1.0):
            d = smooth_union(d, horn_distance(points, side_sign), 0.04)
        return d + noise.fbm(points * 1.0 + 7.0, 6.0, 2) * 0.012

    stone_obj = build_object("enemy_tank_stone", stone, (-1.3, -1.35, 0.0), (1.3, 1.3, 1.75), PART_VOXEL, STONE_TRIANGLES,
                             smooth_iterations=0, sharp_angle_deg=40.0)
    mesh = stone_obj.data
    positions = get_positions(mesh)
    normals = get_vertex_normals(mesh)
    # 甲羅は暗い赤茶。板の後ろのふち（段）と、上を向いた面は明るくして、板の重なりが読めるようにする
    pitch, side, _ = shell_angles(positions)
    edge = np.maximum(smoothstep(0.62, 0.95, band_phase(pitch)) * smoothstep(TANK_SHELL_SIDE_DEG, TANK_SHELL_SIDE_DEG - 22.0, side),
                      smoothstep(TANK_SHELL_SIDE_DEG - 10.0, TANK_SHELL_SIDE_DEG, side))
    shell_color = np.repeat(COLOR_ARMOR[None, :], len(positions), axis=0)
    shell_color = mix(shell_color, COLOR_ARMOR_EDGE, np.maximum(edge, smoothstep(0.55, 0.95, normals[:, 2]) * 0.45))
    shell_color *= (0.85 + noise.fbm(positions, 4.0, 2)[:, None] * 0.5)
    # 角は骨のような明るい色（先は暗く）
    horn_weight = np.zeros(len(positions), dtype=FLOAT)
    for side_sign in (1.0, -1.0):
        horn_weight = np.maximum(horn_weight, 1.0 - smoothstep(0.0, 0.05, horn_distance(positions, side_sign)))
    horn_color = mix(np.repeat(COLOR_HORN[None, :], len(positions), axis=0), COLOR_HORN_TIP, smoothstep(1.25, 1.45, positions[:, 2]))
    colors = shell_color * (1.0 - horn_weight[:, None]) + horn_color * horn_weight[:, None]
    set_colors(mesh, colors * occlusion_shade(stone, mesh)[:, None])

    # 背骨の線に沿って、甲羅から赤い水晶のトゲを生やす
    spikes = []
    for index, (pitch_deg, spike_length) in enumerate(TANK_SPIKES):
        direction = np.array((0.0, -math.sin(math.radians(pitch_deg)), math.cos(math.radians(pitch_deg))))
        point = trace_surface(body, core, direction)
        normal = surface_normal(body, point)
        base = point + normal * (TANK_SHELL_THIN * 0.5)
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

RANGED_MUZZLE = (0.0, 1.06, 0.92)


def build_ranged(seed):
    noise = Noise3D(seed)

    @ground
    def body(points):
        # 細長いしずく。前に、弾を撃つ筒（口）が突き出ている
        d = sd_ellipsoid(points - vec(0.0, 0.0, 0.42), (1.0, 1.0, 0.52))
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.0, 0.55), (0.0, -0.06, 1.40), 0.60, 0.20), 0.30)
        d = smooth_union(d, sd_sphere(points, (0.0, -0.12, 1.58), 0.09), 0.20)
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.40, 0.78), RANGED_MUZZLE, 0.25, 0.19), 0.16)
        d = smooth_subtract(d, sd_sphere(points, np.array(RANGED_MUZZLE) + np.array((0.0, 0.10, 0.0)), 0.13), 0.04)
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
    normalize_kind(parts, "enemy_ranged_body", FOOTPRINT_HEIGHT)
    return parts


# ---------- turret：石のつぼから生えた、動かないスライム ----------

# つぼの断面（半径, 高さ）。下から、台座・胴のふくらみ・くびれ・口のふち
POT_PROFILE = [(0.0, 0.0), (0.80, 0.0), (0.86, 0.05), (0.80, 0.11), (0.95, 0.28), (1.0, 0.42), (0.95, 0.56),
               (0.76, 0.68), (0.74, 0.74), (0.90, 0.80), (0.92, 0.88), (0.84, 0.92), (0.66, 0.84), (0.0, 0.84)]
DRIP_ANGLES_DEG = (35.0, 150.0, 215.0, 320.0)


def torus_distance(points, height, ring_radius, tube_radius):
    radial = np.sqrt(points[:, 0] ** 2 + points[:, 1] ** 2) - ring_radius
    return np.sqrt(radial ** 2 + (points[:, 2] - height) ** 2) - tube_radius


def build_turret(seed):
    noise = Noise3D(seed)

    def pot(points):
        d = sd_revolve(points, POT_PROFILE)
        # 胴に彫った2本の帯
        d = smooth_subtract(d, torus_distance(points, 0.30, 0.97, 0.022), 0.01)
        d = smooth_subtract(d, torus_distance(points, 0.52, 0.98, 0.022), 0.01)
        return d + noise.fbm(points + 3.0, 5.0, 2) * 0.020

    def body(points):
        # つぼの口からあふれる、ゼリーのかたまり。ふちから外へたれる
        d = sd_ellipsoid(points - vec(0.0, 0.0, 1.00), (0.72, 0.72, 0.56))
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.0, 1.30), (0.0, -0.14, 1.66), 0.24, 0.06), 0.20)
        for angle_deg in DRIP_ANGLES_DEG:
            angle = math.radians(angle_deg)
            direction = np.array((math.sin(angle), math.cos(angle), 0.0))
            d = smooth_union(d, sd_round_cone(points, direction * 0.70 + vec(0, 0, 0.90), direction * 0.96 + vec(0, 0, 0.60), 0.13, 0.07), 0.10)
        d = smooth_union(d, sd_ellipsoid(points - vec(0.0, 0.0, 0.80), (0.70, 0.70, 0.12)), 0.08)
        return d + noise.fbm(points, 1.2, 2) * 0.03

    pot_obj = build_object("enemy_turret_stone", pot, (-1.1, -1.1, -0.05), (1.1, 1.1, 1.0), PART_VOXEL, STONE_TRIANGLES,
                           smooth_iterations=1, sharp_angle_deg=55.0)
    mesh = pot_obj.data
    positions = get_positions(mesh)
    grime = noise.fbm(positions, 3.5, 3)
    pot_color = mix(np.repeat(COLOR_POT[None, :], len(positions), axis=0), COLOR_POT_DARK, smoothstep(0.0, 0.25, grime) + (1.0 - smoothstep(0.0, 0.18, positions[:, 2])) * 0.5)
    set_colors(mesh, pot_color * occlusion_shade(pot, mesh)[:, None])

    center = (0.0, 0.0, 1.08)
    features = eye_pair(body, center, 0.34, 0.16, (0.11, 0.14, 0.06))
    # 口は、つぼのふちに隠れない高さに置く
    features.append(face_feature(body, center, (0.0, 1.0, -0.06), (0.07, 0.06, 0.04), COLOR_MOUTH))

    parts = {"enemy_turret_stone": pot_obj, "enemy_turret_body": jelly_body("enemy_turret_body", body),
             "enemy_turret_face": build_face("enemy_turret_face", features)}
    normalize_kind(parts, "enemy_turret_stone", 1.0)
    return parts


# ---------- ここから実行 ----------

# 種類の名前 → 作る関数。並び順が乱数の種の番号になるので、新しい種類は必ず最後に足すこと
KIND_BUILDERS = [
    ("basic", build_basic),
    ("tank", build_tank),
    ("ranged", build_ranged),
    ("turret", build_turret),
]


def main():
    only, preview = mm.parse_arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    camera = None
    if preview:
        # 確認用の画像（横・前・斜め上の3枚）は captures/enemies/ に出す
        mm.PREVIEW_DIR = os.path.join(mm.PROJECT_DIR, "captures", "enemies")
        os.makedirs(mm.PREVIEW_DIR, exist_ok=True)
        camera = mm.setup_preview_scene()
    for index, (kind, builder) in enumerate(KIND_BUILDERS):
        if only is not None and kind not in only:
            continue
        start = time.time()
        parts = builder([ENEMY_SEED, index])
        total = 0
        for name, obj in parts.items():
            obj.data.calc_loop_triangles()
            total += len(obj.data.loop_triangles)
            export_sfm(obj.data, os.path.join(mm.MODEL_DIR, name + ".sfm"))
        print(f"[build] {kind}: {total} triangles in all, {time.time() - start:.1f} s")
        if preview:
            mm.render_preview(list(parts.values()), camera, "enemy_" + kind)


if __name__ == "__main__":
    main()
