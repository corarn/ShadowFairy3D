# -*- coding: utf-8 -*-
"""ボス「おおネズミ」の部品モデルと、チーズのモデルを作って、FBX（assets/models_src）に書き出す。

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/make_rat.py
    blender -b -P tools/blender/make_rat.py -- --only rat_head,rat_eyes   … 一部だけ作り直す
    blender -b -P tools/blender/make_rat.py -- --preview                  … 確認用の画像も出す（captures/rat/）

形の作り方は make_models.py と同じ（距離の式 → surface nets → 頂点色 → export_fbx）。道具もそこから借りる。

ネズミは、エンジンが部品を別々の行列で動かす（腕を振り上げる・頭を引く・尻尾を巻く）。
だから部品ごとに別のファイルにして、どの部品も「原点 = 関節（回転の中心）」で作ってある。
    rat_body          原点 = 体の真下の地面の中心（足の裏が高さ 0）
    rat_head          原点 = 首の関節。rat_eyes・rat_crown も同じ座標なので、頭と同じ行列で重ねて置けばよい
    rat_arm_right     原点 = 肩の関節。真下へまっすぐ下ろした形（rat_arm_left は左右を逆にした形）
    rat_tail_segment  原点 = 節の付け根。前（エンジンの +Z）へ長さ 1.0。10 個ほどつないで使う
    cheese            原点 = 底面の中心

関節には、動く側に「玉」、体の側にそれより少し大きい「受け」を作ってある。
玉は受けの中で回るだけなので、部品をどの向きへ回しても隙間が見えない。

座標は Blender のもの（X = 左右、Y = 前、Z = 上）で書く。エンジン（Y が上、+Z が前）への変換は、FBX の書き出し（mm.export_fbx）とコンバーターがやる。
"""
import math
import os
import sys
import time

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

# make_models.py を道具として読み込む。読み込みの控え（__pycache__ フォルダ）は作らせない
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_models as mm
from make_models import (FLOAT, Noise3D, build_object, build_tubes, center_on_ground, compute_occlusion,
                         get_positions, get_vertex_normals, length, normalized, rotation, sd_box, sd_ellipsoid,
                         sd_polygon, sd_round_cone, sd_sphere, set_colors, set_positions, smooth_intersect,
                         smooth_subtract, smooth_union, smoothstep, vec)

# ---------- 設定 ----------

PREVIEW_DIR = os.path.join(mm.PROJECT_DIR, "captures", "rat")

# 乱数の種。ここを変えると、毛のでこぼこの出方が変わる
RAT_SEED = 20261114


def engine_point(x, y, z):
    """エンジンの座標（Y が上、Z が前）で書いた点を、Blender の座標（Z が上、Y が前）に直す。"""
    return vec(x, z, y)


# 関節の位置（体の座標）。エンジン側はこの数字で部品を置くので、変えるときはエンジン側も直すこと
NECK_JOINT = engine_point(0.0, 2.35, 0.75)
# 肩は外へ張り出す（上から見て、腕が体に隠れないように）。BossView.h の SHOULDER_X と同じ値にすること
SHOULDER_JOINT_RIGHT = engine_point(1.20, 2.05, 0.55)
TAIL_JOINT = engine_point(0.0, 0.55, -1.25)

# 関節の「玉」（動く側）と「受け」（体の側）の半径。受けのほうを大きくしておくと、回しても隙間が出ない
NECK_BALL_RADIUS = 0.50
NECK_SOCKET_RADIUS = 0.60
SHOULDER_BALL_RADIUS = 0.38
SHOULDER_SOCKET_RADIUS = 0.55
# 肩の受けを胴体につなぐ丸み。大きくして、受けの玉が胸の横に貼り付いた「こぶ」ではなく、なで肩のふくらみに見えるようにする
SHOULDER_SOCKET_BLEND = 0.32
# 腕の付け根の毛のふくらみ（腕の座標。肩の関節 → 腕の下への長さ、関節での太さ、下の端の太さ）。
# 関節の所は受けより少しだけ細い半球なので、腕をどの向きへ回しても受けの中に収まる。下へ太く続くので、
# 腕を外へ大きく開いても、受けから出てくる所の腕は受けに近い太さになり、細い腕と玉の境目（肩の断面）が見えない
SHOULDER_MUFF_LENGTH = 0.62
SHOULDER_MUFF_RADII = (0.49, 0.31)
# 尻尾の付け根は、ピンクの「受け」の玉をやめて、おしりの毛のふくらみ（毛の袖）にする。
# 袖は体の中から関節の少し後ろまでの、先の丸い棒（体の奥の端・後ろの端の中心のずれ、太さ）。
# 袖の後ろの端は尻尾の付け根（半径 約 0.23）より少し太いので、尻尾は毛の中から出て、境目は毛のふちに隠れる
# （前は半径 0.36 のピンクの玉で、後ろから見ると、おしりにピンクの丸い出っぱりが付いて見えた）
TAIL_SLEEVE_INNER = (0.0, 0.40, 0.14)
TAIL_SLEEVE_OUTER = (0.0, -0.06, -0.03)
TAIL_SLEEVE_RADII = (0.36, 0.29)
# 袖の口のふちから、尻尾の上へかぶさる短い毛の房（数・付け根の、袖の軸からの距離・先の距離・長さ・付け根と先の太さ）。
# 毛のふちが尻尾の表面に少しかぶさるので、筒を差し込んだような、くっきりした境目の線が見えなくなる
TAIL_FRINGE_COUNT = 9
TAIL_FRINGE_ROOT_RADIUS = 0.25
TAIL_FRINGE_TIP_RADIUS = 0.21
TAIL_FRINGE_LENGTH = 0.24
TAIL_FRINGE_THICKNESS = (0.085, 0.035)

# 尻尾の1節の大きさ（エンジン側が、この数字を前提に節を縮めながらつなぐ）
TAIL_SEGMENT_LENGTH = 1.0
TAIL_RADIUS_ROOT = 0.50
# 先の半径 ÷ 付け根の半径 = 0.8。BossView.h の TAIL_TAPER_RATIO と同じにして、節のつなぎ目を段にしない
TAIL_RADIUS_TIP = 0.40

def display_color(red, green, blue):
    """画面で見せたい色（sRGB）を、頂点色に入れる値に直す。

    エンジンは頂点色を「光の計算に使う値（リニア）」として扱い、画面に出すときに明るく直す。
    だから、見せたい色をそのまま入れると、白っぽく色あせて見えてしまう。
    """
    color = np.array([red, green, blue], dtype=np.float64)
    linear = np.where(color <= 0.04045, color / 12.92, ((color + 0.055) / 1.055) ** 2.4)
    return linear.astype(FLOAT)


# 色（display_color の中の数字が、画面で見える色。エンジン側の材質の色は白）
# 夜の舞台でも「体は中間・腹は明るめ・背中は暗め」の3段に見えるよう、毛は明るめの灰茶にしてある
COLOR_FUR = display_color(0.70, 0.60, 0.52)
COLOR_FUR_DARK = display_color(0.42, 0.34, 0.31)
# 頭の毛（体より一段明るい）
COLOR_FUR_HEAD = display_color(0.90, 0.81, 0.72)
COLOR_FUR_CREAM = display_color(0.96, 0.90, 0.76)
# 古傷（毛の抜けた、白っぽいすじ）
COLOR_SCAR = display_color(0.86, 0.66, 0.62)
COLOR_SKIN_PINK = display_color(0.95, 0.64, 0.66)
COLOR_SKIN_DEEP = display_color(0.80, 0.44, 0.50)
COLOR_NOSE = display_color(0.97, 0.55, 0.60)
# 前歯は、ネズミらしく少し黄ばませる（先は象牙色、根もとほど黄色）。
# 濃い黄色にすると、金の冠・首飾りと同じ色に見えて「金の板」になったので、先は白に近づけてある
COLOR_TOOTH = display_color(0.97, 0.94, 0.82)
COLOR_TOOTH_ROOT = display_color(0.90, 0.76, 0.46)
# つめは角（つの）のような、先が白っぽい灰茶
COLOR_CLAW = display_color(0.30, 0.25, 0.22)
COLOR_CLAW_TIP = display_color(0.90, 0.85, 0.74)
COLOR_SOCKET = display_color(0.12, 0.08, 0.08)
COLOR_WHISKER = display_color(0.95, 0.92, 0.85)
COLOR_CHEESE = display_color(0.99, 0.82, 0.25)
COLOR_CHEESE_HOLE = display_color(0.88, 0.58, 0.12)
COLOR_CHEESE_RIND = display_color(0.96, 0.70, 0.18)

# 陰（AO）を調べるときに、面からどれだけ離れた点を見るか。猫（全長 0.76m）のときの数字を、体の大きさに合わせて大きくした
OCCLUSION_RADII = (0.05, 0.13, 0.28)

# 陰のいちばん暗い所の明るさ（1 で陰なし）
OCCLUSION_FLOOR = 0.48


# ---------- 小さな道具 ----------

def mix(rgb, color, weight):
    """rgb（N×3）を、weight（N 個、0～1）のぶんだけ color に近づける。"""
    weight = np.clip(weight, 0.0, 1.0)[:, None]
    return rgb * (1.0 - weight) + np.asarray(color, dtype=FLOAT) * weight


def trace_surface(distance_function, origin, direction):
    """形の中の点 origin から direction へ進んで、表面に出るまでの距離を返す。"""
    origin = np.asarray(origin, dtype=FLOAT)
    reach = 0.05
    for _ in range(40):
        reach -= float(distance_function((origin + direction * reach)[None, :])[0])
    return reach


# 跳ねる房の、先の部分の長さ（房全体の長さに対する割合）と、跳ね上げる強さ
TUFT_FLICK_RATIO = 0.40
TUFT_FLICK_LIFT = 0.55


def tufts_union(distance, points, tufts, blend):
    """毛の房（付け根, 先, 付け根の太さ, 先の太さ）をまとめて、なめらかにつなぐ。

    房は、付け根から途中までまっすぐ伸び、そこから先だけを外・上へ跳ね上げた「やわらかい三角」にする
    （まっすぐ下へ垂らすと、溶けたパテの滴のように見えた）。
    """
    for start, end, radius_start, radius_end in tufts:
        start = np.asarray(start, dtype=FLOAT)
        end = np.asarray(end, dtype=FLOAT)
        reach = float(np.linalg.norm(end - start))
        direction = (end - start) / max(reach, 1e-6)
        bend = start + direction * reach * (1.0 - TUFT_FLICK_RATIO)
        tip = bend + normalized(direction + vec(0.0, 0.0, TUFT_FLICK_LIFT)) * reach * TUFT_FLICK_RATIO
        radius_bend = radius_start + (radius_end - radius_start) * 0.55
        distance = smooth_union(distance, sd_round_cone(points, start, bend, radius_start, radius_bend), blend)
        distance = smooth_union(distance, sd_round_cone(points, bend, tip, radius_bend, radius_end), blend * 0.6)
    return distance


def occlusion_shade(distance_function, mesh):
    """陰の明るさ（OCCLUSION_FLOOR～1）を、頂点ごとに返す。"""
    occlusion = compute_occlusion(distance_function, get_positions(mesh), get_vertex_normals(mesh), OCCLUSION_RADII)
    return OCCLUSION_FLOOR + (1.0 - OCCLUSION_FLOOR) * occlusion


def mesh_object(name, vertices, faces, recalc_normals=False):
    """頂点と面の並びから、Blender のオブジェクトを作る。recalc_normals = 閉じた形のとき、面を外向きにそろえる。"""
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([np.asarray(vertex, dtype=FLOAT).tolist() for vertex in vertices], [], faces)
    mesh.update()
    if recalc_normals:
        work = bmesh.new()
        work.from_mesh(mesh)
        bmesh.ops.recalc_face_normals(work, faces=work.faces)
        work.to_mesh(mesh)
        work.free()
        mesh.update()
    mesh.shade_smooth()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def get_colors(mesh):
    """頂点色（N×4）。a は「毛の量」（1 = 毛、0 = 肌・歯・つめ）。"""
    flat = np.empty(len(mesh.vertices) * 4, dtype=FLOAT)
    mesh.color_attributes["Col"].data.foreach_get("color", flat)
    return flat.reshape(-1, 4)


def set_fur_colors(mesh, rgb, fur):
    """頂点色を付ける。rgb は N×3、fur は「毛の量」（N 個、0～1）で、a に入れる。

    エンジンのボスの毛（Mesh.hlsl の ShadeBossFur）は、a が 1 の所にだけ毛すじと房の凹凸を付ける。
    """
    set_colors(mesh, rgb)
    rgba = get_colors(mesh)
    rgba[:, 3] = np.clip(np.broadcast_to(np.asarray(fur, dtype=FLOAT), (len(rgba),)), 0.0, 1.0)
    mesh.color_attributes["Col"].data.foreach_set("color", rgba.ravel())


def join_objects(name, objects):
    """いくつかのオブジェクトを、頂点色を保ったまま1つにまとめる（元のオブジェクトは消す）。"""
    vertices = []
    colors = []
    faces = []
    offset = 0
    for obj in objects:
        mesh = obj.data
        vertices.append(get_positions(mesh))
        colors.append(get_colors(mesh))
        for polygon in mesh.polygons:
            faces.append([offset + index for index in polygon.vertices])
        offset += len(mesh.vertices)
    for obj in objects:
        mesh = obj.data
        bpy.data.objects.remove(obj)
        bpy.data.meshes.remove(mesh)
    joined = mesh_object(name, np.vstack(vertices), faces)
    colors = np.vstack(colors)
    set_fur_colors(joined.data, colors[:, :3], colors[:, 3])
    return joined


# ---------- 胴体 ----------

class RatBodyShape:
    """胴体（丸いおなか・丸めた背中・腰）と、後ろ足・足先。後ろ足で立って背中を丸めた、ずんぐりした姿勢。"""

    # 毛のでこぼこの深さと、1m あたりの繰り返しの回数
    FUR_DEPTH = 0.05
    FUR_FREQUENCY = 2.8

    # おなか・胸・丸めた背中（中心, 半径）。おなかの横幅が約 3.0m になる
    BELLY = ((0.0, -0.10, 1.12), (1.45, 1.25, 1.10))
    CHEST = ((0.0, 0.18, 1.95), (1.02, 0.85, 0.80))
    HUNCH = ((0.0, -0.42, 2.10), (0.95, 0.85, 0.85))

    # もも（片側の中心, 半径）
    THIGH_CENTER = (0.92, -0.05, 0.64)
    THIGH_RADIUS = 0.62

    # おなかの明るい毛の範囲（中心, 半径）
    CREAM = ((0.0, 0.85, 1.22), (0.98, 0.95, 1.18))

    def __init__(self, seed):
        self.noise = Noise3D(seed)

        # 首まわりの毛（えり巻き）。首の受けのふちから外・下へ流れる房で、頭を回したときの境目を隠す
        # 王様らしい、厚みのあるたてがみにするため、とがった房を上下2段にずらして並べる
        self.tufts = []
        for ring, (first_deg, drop, reach, radius_start) in enumerate(((-150.0, -0.30, 0.46, 0.24), (-135.0, -0.62, 0.40, 0.22))):
            for step in range(11 - ring):
                angle = math.radians(first_deg + 30.0 * step)
                outward = normalized((math.sin(angle), math.cos(angle), drop))
                start = NECK_JOINT + outward * (NECK_SOCKET_RADIUS - 0.12)
                end = start + normalized(outward + vec(0.0, 0.0, -0.20)) * reach
                self.tufts.append((start, end, radius_start, 0.07))

        # 背骨には房を並べず、胴体の丸みと浅い毛のでこぼこだけを残す

    def shoulder_joint(self, side):
        return SHOULDER_JOINT_RIGHT * vec(side, 1.0, 1.0)

    def foot_distance(self, points, side):
        """足先（かかとから指まで）。細長い足の先に、短く太い指をつける。"""
        heel = vec(side * 0.82, 0.25, 0.21)
        # 指の付け根を前へ寄せ、足全体の長さをほぼ保ったまま指だけを短くする
        toe_base = vec(side * 1.00, 1.42, 0.15)
        d = sd_round_cone(points, heel, toe_base, 0.30, 0.26)
        for spread in (-0.33, -0.11, 0.11, 0.33):
            tip = toe_base + vec(side * 0.02 + spread, 0.26 - abs(spread) * 0.25, -0.035)
            d = smooth_union(d, sd_round_cone(points, toe_base + vec(spread * 0.5, 0.0, 0.0), tip, 0.135, 0.105), 0.04)
        return d

    def torso_distance(self, points):
        """おなか・胸・背中だけ。背骨に突起のない、ずんぐりした丸みを作る。"""
        d = sd_ellipsoid(points - vec(*self.BELLY[0]), self.BELLY[1])
        d = smooth_union(d, sd_ellipsoid(points - vec(*self.CHEST[0]), self.CHEST[1]), 0.35)
        return smooth_union(d, sd_ellipsoid(points - vec(*self.HUNCH[0]), self.HUNCH[1]), 0.35)

    def smooth_distance(self, points):
        """毛のでこぼこを入れる前の、なめらかな体。"""
        d = self.torso_distance(points)
        for side in (1.0, -1.0):
            thigh = vec(side * self.THIGH_CENTER[0], self.THIGH_CENTER[1], self.THIGH_CENTER[2])
            d = smooth_union(d, sd_sphere(points, thigh, self.THIGH_RADIUS), 0.25)
            # すね（ももから、かかとへ）
            d = smooth_union(d, sd_round_cone(points, (side * 0.95, 0.02, 0.55), (side * 0.82, 0.25, 0.24), 0.42, 0.30), 0.14)
            d = smooth_union(d, self.foot_distance(points, side), 0.10)
            # 肩の受け
            d = smooth_union(d, sd_sphere(points, self.shoulder_joint(side), SHOULDER_SOCKET_RADIUS), SHOULDER_SOCKET_BLEND)
        # 首の受けと、尻尾の付け根の毛の袖
        d = smooth_union(d, sd_sphere(points, NECK_JOINT, NECK_SOCKET_RADIUS), 0.25)
        d = smooth_union(d, self.tail_sleeve_distance(points), 0.22)
        return tufts_union(d, points, self.tufts, 0.10)

    @staticmethod
    def tail_sleeve_distance(points):
        """尻尾の付け根を包む、毛の袖と、口のふちの毛の房。"""
        inner = TAIL_JOINT + vec(*TAIL_SLEEVE_INNER)
        outer = TAIL_JOINT + vec(*TAIL_SLEEVE_OUTER)
        d = sd_round_cone(points, inner, outer, *TAIL_SLEEVE_RADII)
        # 房は、袖の軸のまわりに等間隔に並べ、軸に沿って後ろへ、少し内側へ寄せて伸ばす
        axis = normalized(outer - inner)
        across = normalized(np.cross(axis, (0.0, 0.0, 1.0)))
        upward = np.cross(across, axis)
        for index in range(TAIL_FRINGE_COUNT):
            angle = 2.0 * math.pi * (index + 0.5) / TAIL_FRINGE_COUNT
            radial = across * math.cos(angle) + upward * math.sin(angle)
            start = outer + radial * TAIL_FRINGE_ROOT_RADIUS
            end = outer + axis * TAIL_FRINGE_LENGTH + radial * TAIL_FRINGE_TIP_RADIUS
            d = smooth_union(d, sd_round_cone(points, start, end, *TAIL_FRINGE_THICKNESS), 0.06)
        return d

    def feet_only(self, points):
        return np.minimum(self.foot_distance(points, 1.0), self.foot_distance(points, -1.0))

    def distance(self, points):
        clumps = self.noise.fbm(points, self.FUR_FREQUENCY, 2)
        # 足先は肌なので、でこぼこさせない（尻尾の付け根は毛の袖なので、毛のでこぼこを残す）
        bare = smoothstep(0.20, 0.03, self.feet_only(points))
        d = self.smooth_distance(points) - self.FUR_DEPTH * (1.0 - bare) * clumps
        # 足の裏は地面で平らにする
        return smooth_intersect(d, -points[:, 2], 0.04)

    def occluder_distance(self, points):
        """陰を調べるための形。地面も入れて、地面に近い所が暗くなるようにする。"""
        return np.minimum(self.smooth_distance(points), np.abs(points[:, 2]))

    def colors(self, mesh):
        positions = get_positions(mesh)
        normals = get_vertex_normals(mesh)
        patch_noise = self.noise.fbm(positions + 7.0, 1.6, 3)

        rgb = np.tile(COLOR_FUR, (len(positions), 1))
        # 背骨に沿った濃い帯。上から見ても、どちらが背中か（＝どちらを向いているか）が分かる
        spine = smoothstep(0.75, 0.10, np.abs(positions[:, 0]) + patch_noise * 0.20)
        back = smoothstep(-0.10, 0.60, -normals[:, 1] * 0.70 + normals[:, 2] * 0.35 + (patch_noise - 0.5) * 0.12 + 0.12)
        # 上から見た明暗の設計：背中（上・後ろを向いた面）は脇まで暗く、頭とおなかを明るくする。上から見て「頭がどこか」が分かるように
        rgb = mix(rgb, COLOR_FUR_DARK, back * (0.55 + 0.35 * spine))
        # 下のほう（地面の近く・ももの裏）は少し暗く。明るさの段を付ける
        rgb = mix(rgb, COLOR_FUR_DARK, smoothstep(0.95, 0.15, positions[:, 2]) * 0.45)
        # おなかは明るいクリーム色。境目はノイズでぼかして、毛の生えぎわらしくする
        cream = sd_ellipsoid(positions - vec(*self.CREAM[0]), self.CREAM[1])
        rgb = mix(rgb, COLOR_FUR_CREAM, smoothstep(0.14, -0.16, cream + patch_noise * 0.45))
        # 毛の色むら
        rgb = rgb * (1.0 + 0.07 * self.noise.fbm(positions + 3.0, 3.1, 2))[:, None]

        # 足先はピンク。尻尾の付け根の袖は毛のまま（ピンクの尻尾が、毛の中から出てくるように）。
        # 袖の後ろの端（尻尾が出てくる穴のふち）だけ、毛の奥の陰として少し暗くする
        feet_skin = smoothstep(0.07, 0.01, self.feet_only(positions))
        rgb = mix(rgb, COLOR_SKIN_PINK, feet_skin)
        sleeve_mouth = smoothstep(0.34, 0.16, length(positions - (TAIL_JOINT + vec(*TAIL_SLEEVE_OUTER))))
        rgb = mix(rgb, COLOR_FUR_DARK * 0.7, sleeve_mouth * 0.6)
        # 古傷：左のわき腹に、毛の抜けた3本のすじ（猫に引っかかれた跡）
        scar = self.scars_distance(positions)
        scar_amount = smoothstep(0.035, 0.012, scar)
        rgb = mix(rgb, COLOR_SCAR, scar_amount)
        fur = 1.0 - np.maximum(feet_skin, scar_amount)
        return rgb * occlusion_shade(self.occluder_distance, mesh)[:, None], fur

    # 古傷のすじ（横から見た、前後 Y・高さ Z の始点と終点）。左（X がマイナス）のわき腹から背中へ、斜めに走る
    SCARS = (((0.10, 1.80), (-0.55, 2.38)), ((0.00, 1.55), (-0.70, 2.14)), ((-0.12, 1.30), (-0.82, 1.90)))

    def scars_distance(self, points):
        """古傷のすじまでの距離。横から見た線までの距離で測り、左のわき腹（X < -0.6）だけに付ける。"""
        d = np.full(len(points), 1.0, dtype=FLOAT)
        side_view = points[:, 1:3]
        for start, end in self.SCARS:
            start = np.asarray(start, dtype=FLOAT)
            edge = np.asarray(end, dtype=FLOAT) - start
            t = np.clip(((side_view - start) @ edge) / (edge @ edge), 0.0, 1.0)
            # すじの両端は細くする
            gap = np.linalg.norm(side_view - (start + t[:, None] * edge), axis=1) + 0.03 * np.abs(t * 2.0 - 1.0) ** 2
            d = np.minimum(d, gap)
        return d + smoothstep(-0.80, -0.55, points[:, 0])


def build_rat_body(seed):
    shape = RatBodyShape(seed)
    obj = build_object("rat_body", shape.distance, (-1.85, -2.05, -0.15), (1.85, 2.00, 3.25), 0.026, 15000, smooth_iterations=2)
    mesh = obj.data
    rgb, fur = shape.colors(mesh)
    set_fur_colors(mesh, rgb, fur)
    # 足の裏をぴったり高さ 0 に合わせる（面を張るときに、格子の半分ほどずれるため）
    positions = get_positions(mesh)
    positions[:, 2] -= positions[:, 2].min()
    set_positions(mesh, positions)
    return obj


# ---------- 頭 ----------

class RatHeadShape:
    """頭。原点 = 首の関節、鼻先が前（+Y）。目玉と王冠も同じ座標で作る。"""

    FUR_DEPTH = 0.035
    FUR_FREQUENCY = 3.4

    SKULL_CENTER = (0.0, 0.32, 0.58)
    SKULL_RADII = (0.70, 0.72, 0.62)

    # 目の中心（X がプラス側の目。反対側は X の符号を逆にする）・半径・向き
    EYE_CENTER = (0.34, 0.78, 0.78)
    EYE_RADIUS = 0.15
    EYE_LOOK = (0.30, 0.85, 0.30)
    EYE_SOCKET_RADIUS = 0.19

    NOSE_CENTER = (0.0, 1.38, 0.38)
    NOSE_RADIUS = 0.13

    # 出っ歯（片側の中心, 中心から面までの距離）。上あごの真ん中、鼻のすぐ下に、2本並べる。2本の間には、ほんの少しすき間を残す
    # （前は鼻づらの根もと寄り・太く長くしていたので、横から見ると、口の横に牙が1本ぶら下がっているように見えた）
    TOOTH_CENTER = (0.046, 1.29, 0.11)
    TOOTH_HALF_SIZE = (0.040, 0.030, 0.10)
    TOOTH_CORNER = 0.022

    # 耳（片側の中心・半径・厚みの半分・耳の穴が向く向き）。大きな丸い耳は、遠目に「ネズミだ」と分かるいちばんの手がかり
    EAR_CENTER = (0.76, 0.10, 1.18)
    EAR_RADIUS = 0.49
    EAR_HALF_THICKNESS = 0.075
    EAR_FACING = (0.35, 0.93, 0.10)
    # 耳の皿のくぼみを作る大きな球（耳の中心からの距離, 半径）
    EAR_DISH_OFFSET = 1.225
    EAR_DISH_RADIUS = 1.205

    # まゆ（片側の、内側の端 → 外側の端）。内側を低くして、眉間の寄った悪そうな顔にする
    BROW_INNER = (0.09, 1.04, 0.80)
    BROW_OUTER = (0.52, 0.66, 0.97)

    # 左の耳の、ちぎれた切れ込み（中心, 半径）。けんかの跡
    EAR_NOTCHES = (((-1.08, -0.02, 1.52), 0.11), ((-0.80, 0.09, 1.67), 0.065))

    # 右目の上を縦に走る古傷（正面から見た X・Z の始点と終点）
    EYE_SCAR = ((0.20, 1.05), (0.50, 0.50))

    # ひげの付け根のふくらみ（片側の中心）
    WHISKER_PAD = (0.16, 1.12, 0.27)

    WHISKER_SEGMENT_COUNT = 6
    WHISKER_RADIUS_START = 0.030
    WHISKER_RADIUS_END = 0.010

    def __init__(self, seed):
        self.noise = Noise3D(seed)
        # ほおの毛の房（片側ぶん。付け根, 先, 付け根の太さ, 先の太さ）
        self.tufts = []
        for side in (1.0, -1.0):
            for start, end, radius_start, radius_end in (
                    ((0.52, 0.48, 0.36), (0.86, 0.30, 0.40), 0.19, 0.07),
                    ((0.54, 0.46, 0.18), (0.90, 0.26, 0.12), 0.21, 0.07),
                    ((0.44, 0.46, 0.02), (0.76, 0.28, -0.10), 0.19, 0.07)):
                self.tufts.append((vec(side * start[0], start[1], start[2]), vec(side * end[0], end[1], end[2]), radius_start, radius_end))

    @staticmethod
    def mirrored(point, side):
        return vec(side * point[0], point[1], point[2])

    def ear_fields(self, points, side):
        """耳の距離を返す。disc = 丸い円盤、dish = 皿のくぼみを作る球、radial = 耳の中心からの横の距離、depth = 穴の向きへの距離。"""
        facing = normalized((side * self.EAR_FACING[0], self.EAR_FACING[1], self.EAR_FACING[2]))
        offset = points - self.mirrored(self.EAR_CENTER, side)
        depth = offset @ facing
        radial = np.sqrt(np.maximum(np.einsum("ij,ij->i", offset, offset) - depth * depth, 0.0))
        corner = 0.06
        q_radial = radial - (self.EAR_RADIUS - corner)
        q_depth = np.abs(depth) - (self.EAR_HALF_THICKNESS - corner)
        disc = (np.sqrt(np.maximum(q_radial, 0.0) ** 2 + np.maximum(q_depth, 0.0) ** 2)
                + np.minimum(np.maximum(q_radial, q_depth), 0.0) - corner)
        dish = length(offset - facing * self.EAR_DISH_OFFSET) - self.EAR_DISH_RADIUS
        return disc, dish, radial, depth

    def teeth_distance(self, points):
        d = np.full(len(points), 1.0, dtype=FLOAT)
        for side in (1.0, -1.0):
            d = np.minimum(d, sd_box(points - self.mirrored(self.TOOTH_CENTER, side), self.TOOTH_HALF_SIZE, self.TOOTH_CORNER))
        return d

    def brows_distance(self, points):
        d = np.full(len(points), 1.0, dtype=FLOAT)
        for side in (1.0, -1.0):
            d = np.minimum(d, sd_round_cone(points, self.mirrored(self.BROW_INNER, side), self.mirrored(self.BROW_OUTER, side), 0.10, 0.075))
        return d

    def sockets_distance(self, points):
        d = np.full(len(points), 1.0, dtype=FLOAT)
        for side in (1.0, -1.0):
            d = np.minimum(d, sd_sphere(points, self.mirrored(self.EYE_CENTER, side), self.EYE_SOCKET_RADIUS))
        return d

    def smooth_distance(self, points):
        """毛のでこぼこを入れる前の、なめらかな頭。"""
        d = sd_ellipsoid(points - vec(*self.SKULL_CENTER), self.SKULL_RADII)
        # 首。原点の玉が、体の「受け」の中で回る
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.0, 0.0), (0.0, 0.22, 0.42), NECK_BALL_RADIUS, 0.58), 0.15)
        # 長い鼻づら
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.72, 0.47), (0.0, 1.25, 0.36), 0.40, 0.19), 0.16)
        for side in (1.0, -1.0):
            # ほおと、ひげの付け根のふくらみ
            d = smooth_union(d, sd_sphere(points, (side * 0.40, 0.62, 0.30), 0.34), 0.14)
            d = smooth_union(d, sd_sphere(points, self.mirrored(self.WHISKER_PAD, side), 0.16), 0.07)
        # 下あご。鼻づらとは浅くつないで、口の線を残す
        d = smooth_union(d, sd_ellipsoid(points - vec(0.0, 0.78, 0.0), (0.26, 0.36, 0.15)), 0.05)
        d = smooth_union(d, sd_sphere(points, self.NOSE_CENTER, self.NOSE_RADIUS), 0.04)
        d = smooth_union(d, self.teeth_distance(points), 0.015)
        # 目のくぼみと、その上にかぶさる、まゆ
        d = smooth_subtract(d, self.sockets_distance(points), 0.05)
        d = smooth_union(d, self.brows_distance(points), 0.05)
        d = tufts_union(d, points, self.tufts, 0.08)
        d = np.minimum(d, self.crown_cap_distance(points))
        for side in (1.0, -1.0):
            disc, dish, _, _ = self.ear_fields(points, side)
            ear = smooth_subtract(disc, dish, 0.03)
            if side < 0.0:
                for center, radius in self.EAR_NOTCHES:
                    ear = smooth_subtract(ear, sd_sphere(points, center, radius), 0.02)
            d = smooth_union(d, ear, 0.09)
        return d

    def crown_cap_distance(self, points):
        """冠の中の、藍のビロードの帽子（上から見て、冠が輪に見えないように閉じる）。冠と同じ置き方。"""
        local = (points - vec(*CROWN_BASE)) @ rotation(*CROWN_TILT_DEG)
        return sd_ellipsoid(local - vec(0.0, 0.0, CROWN_CAP_CENTER_HEIGHT), CROWN_CAP_RADII)

    def fur_strength(self, points):
        """毛のでこぼこの深さ。鼻・歯・目のまわり・耳は平らにする（部品の形がくずれないように）。"""
        bare = smoothstep(0.12, 0.02, sd_sphere(points, self.NOSE_CENTER, self.NOSE_RADIUS))
        bare = np.maximum(bare, smoothstep(0.08, 0.02, self.teeth_distance(points)))
        bare = np.maximum(bare, smoothstep(0.16, 0.05, self.sockets_distance(points)))
        bare = np.maximum(bare, smoothstep(0.06, 0.0, self.crown_cap_distance(points)))
        for side in (1.0, -1.0):
            disc, _, _, _ = self.ear_fields(points, side)
            bare = np.maximum(bare, smoothstep(0.08, 0.0, disc))
        return self.FUR_DEPTH * (1.0 - bare)

    def distance(self, points):
        return self.smooth_distance(points) - self.fur_strength(points) * self.noise.fbm(points, self.FUR_FREQUENCY, 2)

    def colors(self, mesh):
        positions = get_positions(mesh)
        normals = get_vertex_normals(mesh)
        patch_noise = self.noise.fbm(positions + 7.0, 2.2, 3)

        # 頭は体より明るい毛にする（上から見て、暗い背中とマントの中で、頭がどこかがひと目で分かるように）
        rgb = np.tile(COLOR_FUR_HEAD, (len(positions), 1))
        # 頭のてっぺんの後ろだけ、ほんの少し暗く（色むらを強くすると、ひょうのような斑点に見えたので、弱くしてある）
        top_center = smoothstep(0.66, 0.06, np.abs(positions[:, 0]) + patch_noise * 0.08)
        dark = smoothstep(0.25, 0.95, normals[:, 2] * 0.65 - normals[:, 1] * 0.45 + (patch_noise - 0.5) * 0.15 + 0.2)
        rgb = mix(rgb, COLOR_FUR, dark * (0.20 + 0.40 * top_center))
        # あごの下・ほおの下・口もとは明るいクリーム色
        low = smoothstep(0.36, 0.06, positions[:, 2] + patch_noise * 0.25) * smoothstep(0.0, 0.5, positions[:, 1])
        muzzle = 0.0
        for side in (1.0, -1.0):
            muzzle = np.maximum(muzzle, smoothstep(0.30, 0.12, length(positions - self.mirrored(self.WHISKER_PAD, side))))
        rgb = mix(rgb, COLOR_FUR_CREAM, np.maximum(low, muzzle * 0.8))
        rgb = rgb * (1.0 + 0.07 * self.noise.fbm(positions + 3.0, 4.2, 2))[:, None]

        # まゆは濃くして、目つきをはっきりさせる
        rgb = mix(rgb, COLOR_FUR_DARK * 0.7, smoothstep(0.05, 0.0, self.brows_distance(positions)))
        # 目のくぼみは暗く（目玉を重ねたときに、ふちが引き締まる）
        rgb = mix(rgb, COLOR_SOCKET, smoothstep(0.035, 0.0, self.sockets_distance(positions)))
        # 耳の内側はピンク。奥ほど濃い
        for side in (1.0, -1.0):
            disc, dish, radial, depth = self.ear_fields(positions, side)
            inner = (smoothstep(0.03, 0.0, dish) * smoothstep(self.EAR_RADIUS - 0.05, self.EAR_RADIUS - 0.11, radial)
                     * smoothstep(0.0, 0.02, depth) * smoothstep(0.06, 0.03, disc))
            pink = mix(np.tile(COLOR_SKIN_PINK, (len(positions), 1)), COLOR_SKIN_DEEP, smoothstep(0.34, 0.05, radial))
            rgb = rgb * (1.0 - inner[:, None]) + pink * inner[:, None]
        ear_skin = np.zeros(len(positions), dtype=FLOAT)
        for side in (1.0, -1.0):
            disc, _, _, _ = self.ear_fields(positions, side)
            ear_skin = np.maximum(ear_skin, smoothstep(0.05, 0.0, disc))
        nose = smoothstep(0.03, 0.0, sd_sphere(positions, self.NOSE_CENTER, self.NOSE_RADIUS))
        rgb = mix(rgb, COLOR_NOSE, nose)
        # 歯：根もと（上）ほど濃い黄色
        tooth = smoothstep(0.025, 0.005, self.teeth_distance(positions))
        tooth_color = mix(np.tile(COLOR_TOOTH, (len(positions), 1)), COLOR_TOOTH_ROOT,
                          smoothstep(0.04, 0.20, positions[:, 2]))
        rgb = rgb * (1.0 - tooth[:, None]) + tooth_color * tooth[:, None]
        # 右目の上の古傷
        scar = smoothstep(0.035, 0.012, self.eye_scar_distance(positions))
        rgb = mix(rgb, COLOR_SCAR, scar * (1.0 - tooth))
        sockets = smoothstep(0.03, 0.0, self.sockets_distance(positions))
        cap = smoothstep(0.02, -0.005, self.crown_cap_distance(positions))
        rgb = mix(rgb, COLOR_CROWN_CAP, cap)
        bare = np.maximum.reduce([ear_skin * 0.75, nose, tooth, scar, sockets, cap])
        return rgb * occlusion_shade(self.smooth_distance, mesh)[:, None], 1.0 - bare

    def eye_scar_distance(self, points):
        """右目の上の古傷までの距離（正面から見た線までの距離。顔の前側・右側だけ）。"""
        start = np.asarray(self.EYE_SCAR[0], dtype=FLOAT)
        edge = np.asarray(self.EYE_SCAR[1], dtype=FLOAT) - start
        front_view = points[:, [0, 2]]
        t = np.clip(((front_view - start) @ edge) / (edge @ edge), 0.0, 1.0)
        gap = np.linalg.norm(front_view - (start + t[:, None] * edge), axis=1) + 0.03 * np.abs(t * 2.0 - 1.0) ** 2
        return gap + smoothstep(0.45, 0.25, points[:, 1])

    def whisker_paths(self):
        """ひげ1本ごとの通り道。ひげの付け根のふくらみから外へ伸び、先は少し後ろ・下へしなる。"""
        paths = []
        for side in (1.0, -1.0):
            for rise, whisker_length in ((0.30, 0.80), (0.04, 0.92), (-0.24, 0.78)):
                start = self.mirrored(self.WHISKER_PAD, side) + vec(side * 0.05, -0.02, 0.0)
                direction = normalized((side * 0.90, 0.22, rise))
                points = []
                for step in range(self.WHISKER_SEGMENT_COUNT + 1):
                    t = step / self.WHISKER_SEGMENT_COUNT
                    sag = vec(0.0, -0.14, -0.10) * whisker_length * t * t
                    points.append(start + direction * whisker_length * t + sag)
                paths.append(np.array(points, dtype=FLOAT))
        return paths


def build_rat_head(seed):
    shape = RatHeadShape(seed)
    head = build_object("rat_head_fur", shape.distance, (-1.40, -0.75, -0.70), (1.40, 1.70, 1.85), 0.018, 12500, smooth_iterations=2)
    rgb, fur = shape.colors(head.data)
    set_fur_colors(head.data, rgb, fur)
    # ひげは細すぎて格子では作れないので、管を直接作って頭にまとめる
    whiskers = build_tubes("rat_head_whiskers", shape.whisker_paths(), shape.WHISKER_RADIUS_START, shape.WHISKER_RADIUS_END)
    set_fur_colors(whiskers.data, np.tile(COLOR_WHISKER, (len(whiskers.data.vertices), 1)), 0.0)
    return join_objects("rat_head", [head, whiskers])


# ---------- 目玉 ----------

# 目玉の球を、見ている向きを軸にして輪切りにする角度（度）。ひとみのふちは、すぐとなりに輪を2つ置いて、色の境目をくっきりさせる
EYE_PUPIL_EDGE_DEG = 27.0
EYE_RING_ANGLES_DEG = (13.0, EYE_PUPIL_EDGE_DEG, EYE_PUPIL_EDGE_DEG + 2.5, 46.0, 66.0, 88.0, 110.0, 132.0)
EYE_SIDE_COUNT = 16


def build_rat_eyes(seed):
    """目玉2つ。エンジン側で赤く光らせるので、頂点色は白（ひとみだけ黒）。頭にもぐる裏側は作らない。"""
    vertices = []
    faces = []
    shades = []
    for side in (1.0, -1.0):
        center = RatHeadShape.mirrored(RatHeadShape.EYE_CENTER, side)
        look = normalized((side * RatHeadShape.EYE_LOOK[0], RatHeadShape.EYE_LOOK[1], RatHeadShape.EYE_LOOK[2]))
        across = normalized(np.cross((0.0, 0.0, 1.0), look))
        upward = np.cross(look, across)
        base = len(vertices)
        vertices.append(center + look * RatHeadShape.EYE_RADIUS)
        shades.append(0.0)
        for polar_deg in EYE_RING_ANGLES_DEG:
            polar = math.radians(polar_deg)
            for corner in range(EYE_SIDE_COUNT):
                angle = 2.0 * math.pi * corner / EYE_SIDE_COUNT
                direction = look * math.cos(polar) + (across * math.cos(angle) + upward * math.sin(angle)) * math.sin(polar)
                vertices.append(center + direction * RatHeadShape.EYE_RADIUS)
                shades.append(0.0 if polar_deg <= EYE_PUPIL_EDGE_DEG else 1.0)
        for corner in range(EYE_SIDE_COUNT):
            following = (corner + 1) % EYE_SIDE_COUNT
            faces.append((base, base + 1 + corner, base + 1 + following))
            for ring in range(len(EYE_RING_ANGLES_DEG) - 1):
                inner = base + 1 + ring * EYE_SIDE_COUNT
                outer = inner + EYE_SIDE_COUNT
                faces.append((inner + corner, outer + corner, outer + following, inner + following))
    obj = mesh_object("rat_eyes", vertices, faces)
    set_colors(obj.data, np.repeat(np.array(shades, dtype=FLOAT)[:, None], 3, axis=1))
    return obj


# ---------- 王冠 ----------

CROWN_POINT_COUNT = 5
CROWN_SEGMENTS_PER_POINT = 8
# 上から見ても王様と分かるよう、もとの約 1.3 倍にしてある
CROWN_RADIUS = 0.32
CROWN_PEAK_HEIGHT = 0.46
CROWN_VALLEY_HEIGHT = 0.22
CROWN_WALL_THICKNESS = 0.030
# 上へ行くほど外へ開く割合
# 上から見ても、5つのとがりが外へ張り出した星の形に見えるよう、大きく開く（0.22 では、上から見て金の輪に見えた）
CROWN_FLARE = 0.42
# 下のふちの帯（出っぱり, 高さ）
CROWN_BAND_DEPTH = 0.028
CROWN_BAND_HEIGHT = 0.065
CROWN_BALL_RADIUS = 0.075
# 冠の中の帽子（冠の座標。底からの中心の高さと、半径）。とがりの谷より上まで盛り上げる
CROWN_CAP_CENTER_HEIGHT = 0.06
CROWN_CAP_RADII = (0.30, 0.30, 0.36)
COLOR_CROWN_CAP = display_color(0.22, 0.24, 0.60)
# 帽子のてっぺんの、金の玉（冠の座標）
CROWN_TOP_ORB_RADIUS = 0.085
# 王冠を置く場所（頭の座標。底の中心）と、傾ける角度
CROWN_BASE = (0.02, 0.42, 1.08)
CROWN_TILT_DEG = (-12.0, 13.0, 0.0)
# 王冠の内側の面の明るさ（陰の代わり）
CROWN_INNER_SHADE = 0.55


def build_rat_crown(seed):
    """小さな王冠。耳の間に、少し傾けて乗せる。エンジン側で金属の金にするので、頂点色は白。

    形が単純で角を立てたいので、格子を使わずに頂点を直接並べる。
    """
    work = bmesh.new()
    segment_count = CROWN_POINT_COUNT * CROWN_SEGMENTS_PER_POINT
    shade_layer = work.verts.layers.float.new("shade")
    rings = []
    for segment in range(segment_count):
        angle = 2.0 * math.pi * segment / segment_count
        # とがりの真ん中で 1、谷で 0
        phase = (segment % CROWN_SEGMENTS_PER_POINT) / CROWN_SEGMENTS_PER_POINT
        top = CROWN_VALLEY_HEIGHT + (CROWN_PEAK_HEIGHT - CROWN_VALLEY_HEIGHT) * (1.0 - abs(phase * 2.0 - 1.0))
        top_radius = CROWN_RADIUS + CROWN_FLARE * top
        # 断面（半径, 高さ, 明るさ）を、外側の下からぐるりと一周
        profile = [(CROWN_RADIUS + CROWN_BAND_DEPTH, 0.0, 0.85), (CROWN_RADIUS + CROWN_BAND_DEPTH, CROWN_BAND_HEIGHT, 1.0),
                   (CROWN_RADIUS + CROWN_FLARE * CROWN_BAND_HEIGHT, CROWN_BAND_HEIGHT + 0.012, 0.85), (top_radius, top, 1.0),
                   (top_radius - CROWN_WALL_THICKNESS, top, 0.9),
                   (CROWN_RADIUS - CROWN_WALL_THICKNESS, 0.0, CROWN_INNER_SHADE)]
        ring = []
        for radius, height, shade in profile:
            vertex = work.verts.new((radius * math.cos(angle), radius * math.sin(angle), height))
            vertex[shade_layer] = shade
            ring.append(vertex)
        rings.append(ring)
    for segment in range(segment_count):
        ring = rings[segment]
        following = rings[(segment + 1) % segment_count]
        for index in range(len(ring)):
            after = (index + 1) % len(ring)
            work.faces.new((ring[index], following[index], following[after], ring[after]))

    # とがりの先に、小さな玉を付ける
    for point in range(CROWN_POINT_COUNT):
        angle = 2.0 * math.pi * (point + 0.5) / CROWN_POINT_COUNT
        radius = CROWN_RADIUS + CROWN_FLARE * CROWN_PEAK_HEIGHT - CROWN_WALL_THICKNESS / 2.0
        center = Vector((radius * math.cos(angle), radius * math.sin(angle), CROWN_PEAK_HEIGHT + CROWN_BALL_RADIUS * 0.55))
        ball = bmesh.ops.create_icosphere(work, subdivisions=2, radius=CROWN_BALL_RADIUS, matrix=Matrix.Translation(center))
        for vertex in ball["verts"]:
            vertex[shade_layer] = 1.0
    # 帽子のてっぺんの金の玉
    top = Vector((0.0, 0.0, CROWN_CAP_CENTER_HEIGHT + CROWN_CAP_RADII[2] + CROWN_TOP_ORB_RADIUS * 0.6))
    orb = bmesh.ops.create_icosphere(work, subdivisions=2, radius=CROWN_TOP_ORB_RADIUS, matrix=Matrix.Translation(top))
    for vertex in orb["verts"]:
        vertex[shade_layer] = 1.0
    bmesh.ops.recalc_face_normals(work, faces=work.faces)
    bmesh.ops.triangulate(work, faces=work.faces)

    mesh = bpy.data.meshes.new("rat_crown")
    work.to_mesh(mesh)
    shades = np.array([vertex[shade_layer] for vertex in work.verts], dtype=FLOAT)
    work.free()

    # 頭の上の置き場所へ動かす
    positions = get_positions(mesh) @ rotation(*CROWN_TILT_DEG).T + vec(*CROWN_BASE)
    set_positions(mesh, positions)
    mesh.shade_smooth()
    mesh.set_sharp_from_angle(angle=math.radians(40.0))
    set_colors(mesh, np.repeat(shades[:, None], 3, axis=1))
    obj = bpy.data.objects.new("rat_crown", mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


# ---------- 腕 ----------

class RatArmShape:
    """腕（上腕・前腕・大きめの手・つめ3本）。原点 = 肩の関節。真下へまっすぐ下ろした形。

    side = 1 が右、-1 が左。左は右を鏡に映した形。
    手のひらは後ろ（-Y）を向いている。腕を前へ振り上げると、手のひらが下（たたきつける向き）になる。
    """

    FUR_DEPTH = 0.035
    FUR_FREQUENCY = 3.6

    # 手のひら（平たい。厚みは前後 = Y を薄く）。太い円筒の塊に見えないよう、手首より大きく平たくする
    HAND_RADII = (0.30, 0.18, 0.24)
    # 腕の太さ：肩 → ひじ（こぶ）→ 手首（くびれ）
    UPPER_ARM_RADII = (0.32, 0.24)
    ELBOW_RADIUS = 0.26
    FOREARM_RADII = (0.25, 0.13)

    def __init__(self, seed, side):
        self.noise = Noise3D(seed)
        self.side = side
        # 関節は上から順に、肩（原点）→ ひじ → 手首 → 手
        self.elbow = vec(side * 0.05, -0.05, -0.66)
        self.wrist = vec(side * 0.03, 0.03, -1.08)
        self.hand = vec(side * 0.02, 0.05, -1.30)
        # 指4本の横の位置。親指は内側（体の側）に付ける
        self.finger_x = [side * (0.02 + shift) for shift in (-0.17, 0.0, 0.17)]
        self.thumb = (vec(side * -0.24, 0.02, -1.20), vec(side * -0.36, -0.05, -1.38))

    def hand_distance(self, points):
        d = sd_ellipsoid(points - self.hand, self.HAND_RADII)
        d = smooth_union(d, self.fingers_distance(points), 0.05)
        return smooth_union(d, sd_round_cone(points, self.thumb[0], self.thumb[1], 0.13, 0.10), 0.05)

    def fingers_distance(self, points):
        """指 3 本。手のひらの下から、少し扇形に開いて伸びる（関節のふくらみが見えるように、1 本ずつ分ける）。"""
        d = np.full(len(points), 1.0, dtype=FLOAT)
        for x in self.finger_x:
            d = np.minimum(d, sd_round_cone(points, (x, 0.08, -1.40), self.finger_tip(x), 0.105, 0.085))
        return d

    @staticmethod
    def finger_tip(x):
        return (x * 1.30, 0.09, -1.56)

    def claws_distance(self, points):
        """つめ3本（finger_x の数）。指先から下へ伸びて、手のひらの側へ少し曲がる。"""
        d = np.full(len(points), 1.0, dtype=FLOAT)
        for x in self.finger_x:
            # 付け根から下へ伸びて、先が手のひらの側（-Y）へ曲がる。2つの円すいをつないで、曲がったつめにする
            tip = self.finger_tip(x)
            bend = (tip[0] * 1.03, tip[1] - 0.02, tip[2] - 0.09)
            d = np.minimum(d, sd_round_cone(points, (tip[0], tip[1], tip[2] + 0.02), bend, 0.070, 0.050))
            d = np.minimum(d, sd_round_cone(points, bend, (tip[0] * 1.05, tip[1] - 0.11, tip[2] - 0.17), 0.050, 0.020))
        return d

    def smooth_distance(self, points):
        # 肩の玉。体の「受け」の中で回る
        d = sd_sphere(points, (0.0, 0.0, 0.0), SHOULDER_BALL_RADIUS)
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.0, 0.0), self.elbow, *self.UPPER_ARM_RADII), 0.08)
        # 腕の付け根の毛のふくらみ（肩を包む）
        muff_end = normalized(self.elbow) * SHOULDER_MUFF_LENGTH
        d = smooth_union(d, sd_round_cone(points, (0.0, 0.0, 0.0), muff_end, *SHOULDER_MUFF_RADII), 0.12)
        # ひじのこぶと、手首へ細くなる前腕（手首のくびれで、腕と手の境目を読めるようにする）
        d = smooth_union(d, sd_sphere(points, self.elbow, self.ELBOW_RADIUS), 0.06)
        d = smooth_union(d, sd_round_cone(points, self.elbow, self.wrist, *self.FOREARM_RADII), 0.06)
        # ひじの後ろの毛の房（3つ。後ろ・下へとがって流れる）
        for lift, outward, reach in ((0.10, 0.00, 0.44), (-0.08, 0.10, 0.38), (0.22, -0.08, 0.32)):
            start = self.elbow + vec(self.side * outward, -0.12, lift)
            d = smooth_union(d, sd_round_cone(points, start, start + vec(self.side * outward * 0.8, -reach, -0.18), 0.16, 0.04), 0.07)
        # 手首はくびれを残すため、浅くつなぐ
        d = smooth_union(d, self.hand_distance(points), 0.05)
        return smooth_union(d, self.claws_distance(points), 0.02)

    def distance(self, points):
        # 毛のでこぼこも左右で鏡に映した形にするので、ノイズは「右腕の座標」で調べる
        clumps = self.noise.fbm(points * vec(self.side, 1.0, 1.0), self.FUR_FREQUENCY, 2)
        bare = smoothstep(0.14, 0.03, self.hand_distance(points))
        bare = np.maximum(bare, smoothstep(0.10, 0.02, self.claws_distance(points)))
        return self.smooth_distance(points) - self.FUR_DEPTH * (1.0 - bare) * clumps

    def colors(self, mesh):
        positions = get_positions(mesh)
        normals = get_vertex_normals(mesh)
        mirrored = positions * vec(self.side, 1.0, 1.0)
        patch_noise = self.noise.fbm(mirrored + 7.0, 2.2, 3)

        rgb = np.tile(COLOR_FUR, (len(positions), 1))
        # 外側と後ろは濃い
        rgb = mix(rgb, COLOR_FUR_DARK, smoothstep(0.15, 0.95, normals[:, 0] * self.side * 0.55 - normals[:, 1] * 0.45 + (patch_noise - 0.5) * 0.15 + 0.25))
        rgb = rgb * (1.0 + 0.07 * self.noise.fbm(mirrored + 3.0, 4.2, 2))[:, None]
        # 手のひらと指はピンク。手の甲（前を向いた側）は毛のまま
        palm = np.maximum(smoothstep(0.35, -0.15, normals[:, 1]), smoothstep(0.03, 0.0, self.fingers_distance(positions)))
        skin = smoothstep(0.06, 0.01, self.hand_distance(positions)) * palm
        rgb = mix(rgb, COLOR_SKIN_PINK, skin)
        # つめは根もとが濃い角（つの）の色、先ほど白っぽい
        claw = smoothstep(0.02, 0.0, self.claws_distance(positions)) * smoothstep(-1.48, -1.55, positions[:, 2])
        claw_color = mix(np.tile(COLOR_CLAW, (len(positions), 1)), COLOR_CLAW_TIP, smoothstep(-1.58, -1.72, positions[:, 2]))
        rgb = rgb * (1.0 - claw[:, None]) + claw_color * claw[:, None]
        # 手の甲は毛が短いので、毛すじを弱くする
        bare = np.maximum(np.maximum(skin, claw), smoothstep(0.10, 0.02, self.hand_distance(positions)) * 0.6)
        return rgb * occlusion_shade(self.smooth_distance, mesh)[:, None], 1.0 - bare


def build_arm(name, seed, side):
    shape = RatArmShape(seed, side)
    # 箱は、肩の毛のふくらみ（半径 約 0.5）が切れないよう、上と左右に少し余裕を持たせる
    obj = build_object(name, shape.distance, (-0.66, -0.75, -1.95), (0.66, 0.62, 0.58), 0.016, 5600, smooth_iterations=2)
    rgb, fur = shape.colors(obj.data)
    set_fur_colors(obj.data, rgb, fur)
    return obj


def build_rat_arm_right(seed):
    return build_arm("rat_arm_right", seed, 1.0)


def build_rat_arm_left(seed):
    # 右腕を X の反転で左に使うと面の裏表がひっくり返るので、左は左で作っておく（猫の羽と同じ）
    return build_arm("rat_arm_left", seed, -1.0)


# ---------- 尻尾の1節 ----------

TAIL_SIDE_COUNT = 14
# 1節に入れる横じまのしわの数
# しわの溝は彫らない（ジャバラの管に見えたので）。色だけで、ごく薄く付ける
TAIL_WRINKLE_COUNT = 3
TAIL_WRINKLE_DEPTH = 0.0
TAIL_WRINKLE_SHADE = 0.18
# 両端を閉じる半球を、何段に分けるか
TAIL_CAP_RING_COUNT = 3
# エンジン（BossView.cpp の AddTail の LENGTH_STRETCH）は、節を「長さの向きだけ、太さの 2.8 倍」に引き伸ばして置く。
# 両端の丸みを、長さの向きにこの数で割って作っておくと、引き伸ばした後にちょうど半球になる。
# 前の節の先の半球と、次の節の付け根の半球が、同じ中心・同じ太さの玉として重なるので、曲げても、つなぎ目に段やくびれが出ない
# （前は丸みも一緒に 2.8 倍に引き伸ばされて、細長いとがった玉になり、曲げた所の外側にくびれが出た）
TAIL_LENGTH_STRETCH = 2.8


def build_rat_tail_segment(seed):
    """尻尾の1節。原点 = 節の付け根。前（+Y。エンジンの +Z）へ長さ 1.0 の、両端が丸い筒。

    エンジン側で 10 個ほどつないで、節ごとに縮めて曲げる。両端は半球で閉じてあるので、曲げてもつなぎ目に穴があかない。
    """
    # 断面（前後の位置, 半径, しわの谷なら 1）を、付け根の半球のてっぺんから先の半球のてっぺんまで並べる
    rings = []
    for step in range(TAIL_CAP_RING_COUNT, 0, -1):
        polar = math.pi / 2.0 * step / (TAIL_CAP_RING_COUNT + 1)
        rings.append((-TAIL_RADIUS_ROOT / TAIL_LENGTH_STRETCH * math.sin(polar), TAIL_RADIUS_ROOT * math.cos(polar), 0.0))
    body_ring_count = TAIL_WRINKLE_COUNT * 2 + 1
    for step in range(body_ring_count):
        along = step / (body_ring_count - 1)
        valley = float(step % 2)
        radius = TAIL_RADIUS_ROOT + (TAIL_RADIUS_TIP - TAIL_RADIUS_ROOT) * along - TAIL_WRINKLE_DEPTH * valley
        rings.append((along * TAIL_SEGMENT_LENGTH, radius, valley))
    for step in range(1, TAIL_CAP_RING_COUNT + 1):
        polar = math.pi / 2.0 * step / (TAIL_CAP_RING_COUNT + 1)
        rings.append((TAIL_SEGMENT_LENGTH + TAIL_RADIUS_TIP / TAIL_LENGTH_STRETCH * math.sin(polar), TAIL_RADIUS_TIP * math.cos(polar), 0.0))

    vertices = [vec(0.0, -TAIL_RADIUS_ROOT / TAIL_LENGTH_STRETCH, 0.0)]
    shades = [0.0]
    for along, radius, valley in rings:
        for corner in range(TAIL_SIDE_COUNT):
            angle = 2.0 * math.pi * corner / TAIL_SIDE_COUNT
            vertices.append(vec(radius * math.cos(angle), along, radius * math.sin(angle)))
            shades.append(valley)
    tip = len(vertices)
    vertices.append(vec(0.0, TAIL_SEGMENT_LENGTH + TAIL_RADIUS_TIP / TAIL_LENGTH_STRETCH, 0.0))
    shades.append(0.0)

    faces = []
    last_ring = 1 + (len(rings) - 1) * TAIL_SIDE_COUNT
    for corner in range(TAIL_SIDE_COUNT):
        following = (corner + 1) % TAIL_SIDE_COUNT
        faces.append((0, 1 + corner, 1 + following))
        faces.append((tip, last_ring + following, last_ring + corner))
        for ring in range(len(rings) - 1):
            near = 1 + ring * TAIL_SIDE_COUNT
            far = near + TAIL_SIDE_COUNT
            faces.append((near + corner, far + corner, far + following, near + following))
    obj = mesh_object("rat_tail_segment", vertices, faces, recalc_normals=True)

    # ピンク。しわの谷は濃く、下側（地面に近い側）は少し暗い
    positions = get_positions(obj.data)
    rgb = mix(np.tile(COLOR_SKIN_PINK, (len(positions), 1)), COLOR_SKIN_DEEP, np.array(shades, dtype=FLOAT) * TAIL_WRINKLE_SHADE)
    rgb = rgb * (0.80 + 0.20 * smoothstep(-TAIL_RADIUS_ROOT, TAIL_RADIUS_ROOT * 0.4, positions[:, 2]))[:, None]
    set_fur_colors(obj.data, rgb, 0.0)
    return obj


# ---------- チーズ ----------

CHEESE_HEIGHT = 0.60
# 上から見た三角形の角（反時計回り）。後ろの辺が、丸いチーズの外側（皮）だった所
CHEESE_CORNERS = [(-0.50, -0.40), (0.50, -0.40), (0.0, 0.50)]
# 穴（中心, 半径）。どれも面にかかる位置に置いて、表面に丸いくぼみを作る
CHEESE_HOLES = [
    ((-0.15, -0.14, 0.62), 0.115), ((0.19, -0.22, 0.61), 0.075), ((0.02, 0.17, 0.61), 0.060),
    ((0.31, -0.02, 0.34), 0.120), ((0.15, 0.25, 0.14), 0.070), ((0.41, -0.23, 0.12), 0.065),
    ((-0.25, 0.06, 0.22), 0.105), ((-0.39, -0.19, 0.46), 0.070), ((-0.10, 0.31, 0.44), 0.055),
    ((-0.12, -0.41, 0.25), 0.105), ((0.25, -0.40, 0.42), 0.080), ((0.14, -0.40, 0.11), 0.050),
]
# 穴をくり抜く球の細かさ（2 で三角形 80 枚の球）
CHEESE_HOLE_SUBDIVISIONS = 2
# 頂点が平らな面からこの距離より近ければ、「面の上の頂点」とみなす
CHEESE_FACE_TOLERANCE = 0.002


def cheese_planes():
    """チーズの平らな面（上・下・横3つ）を、「外向きの向き」と「原点からの距離」で返す。"""
    planes = [(vec(0.0, 0.0, 1.0), CHEESE_HEIGHT), (vec(0.0, 0.0, -1.0), 0.0)]
    corner_count = len(CHEESE_CORNERS)
    for index in range(corner_count):
        start = np.array(CHEESE_CORNERS[index], dtype=FLOAT)
        edge = np.array(CHEESE_CORNERS[(index + 1) % corner_count], dtype=FLOAT) - start
        outward = normalized((edge[1], -edge[0], 0.0))
        planes.append((outward, float(outward[0:2] @ start)))
    return planes


def cheese_distance(points):
    """チーズの距離の式。形そのものは下の build_cheese で直接作るので、これは穴の中の陰を調べるためだけに使う。"""
    solid = np.maximum(sd_polygon(points[:, 0:2], CHEESE_CORNERS), np.abs(points[:, 2] - CHEESE_HEIGHT / 2.0) - CHEESE_HEIGHT / 2.0)
    for center, radius in CHEESE_HOLES:
        solid = np.maximum(solid, -sd_sphere(points, center, radius))
    return solid


def build_cheese(seed):
    """三角に切った、穴あきのチーズ。原点 = 底面の中心。

    平らな面と、くっきりした角だけの形なので、格子は使わない（格子から作ると、平らな面が波打って光の筋が出る）。
    三角柱を直接作り、Blender の「ブーリアン」で球の形にくり抜く。
    """
    # 三角柱
    work = bmesh.new()
    bottom = [work.verts.new((x, y, 0.0)) for x, y in CHEESE_CORNERS]
    top = [work.verts.new((x, y, CHEESE_HEIGHT)) for x, y in CHEESE_CORNERS]
    work.faces.new(bottom[::-1])
    work.faces.new(top)
    for index in range(len(CHEESE_CORNERS)):
        following = (index + 1) % len(CHEESE_CORNERS)
        work.faces.new((bottom[index], bottom[following], top[following], top[index]))
    bmesh.ops.recalc_face_normals(work, faces=work.faces)
    wedge_mesh = bpy.data.meshes.new("cheese_wedge")
    work.to_mesh(wedge_mesh)
    work.free()

    # くり抜く球（全部を1つのオブジェクトにまとめる）
    work = bmesh.new()
    for center, radius in CHEESE_HOLES:
        bmesh.ops.create_icosphere(work, subdivisions=CHEESE_HOLE_SUBDIVISIONS, radius=radius, matrix=Matrix.Translation(Vector(center)))
    cutter_mesh = bpy.data.meshes.new("cheese_cutter")
    work.to_mesh(cutter_mesh)
    work.free()
    cutter = bpy.data.objects.new("cheese_cutter", cutter_mesh)
    bpy.context.scene.collection.objects.link(cutter)

    obj = bpy.data.objects.new("cheese", wedge_mesh)
    bpy.context.scene.collection.objects.link(obj)
    boolean = obj.modifiers.new("holes", "BOOLEAN")
    boolean.operation = "DIFFERENCE"
    boolean.solver = "EXACT"
    boolean.object = cutter
    obj.modifiers.new("triangulate", "TRIANGULATE")
    depsgraph = bpy.context.evaluated_depsgraph_get()
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(depsgraph))
    mesh.name = "cheese"
    obj.modifiers.clear()
    obj.data = mesh
    bpy.data.objects.remove(cutter)
    bpy.data.meshes.remove(cutter_mesh)
    bpy.data.meshes.remove(wedge_mesh)
    # 穴の中はなめらかに、穴のふちと角はくっきり
    mesh.shade_smooth()
    mesh.set_sharp_from_angle(angle=math.radians(35.0))

    positions = get_positions(mesh)
    gaps = np.stack([np.abs(positions @ outward - offset) for outward, offset in cheese_planes()], axis=1)
    on_face = gaps.min(axis=1) < CHEESE_FACE_TOLERANCE
    # 平らな面は1色にする。後ろの面だけは皮の色
    rgb = np.tile(COLOR_CHEESE, (len(positions), 1))
    rgb[gaps[:, 2] < CHEESE_FACE_TOLERANCE] = COLOR_CHEESE_RIND
    # 穴の中は少し濃く、奥ほど暗い
    occlusion = compute_occlusion(cheese_distance, positions, get_vertex_normals(mesh), (0.02, 0.05))
    rgb[~on_face] = COLOR_CHEESE_HOLE * (0.55 + 0.45 * occlusion[~on_face])[:, None]
    set_colors(mesh, rgb)
    center_on_ground(mesh)
    return obj


# ---------- 王様の飾り（マント・金の首飾り・宝石・ぬれた鼻） ----------

# マントは藍色。赤は「攻撃の予告と敵の弾」だけの色にするので、ボスの大部分を占めるマントには使わない
# （上から見て、背中とマントを暗く・頭を明るくするため、少し暗めにしてある）
COLOR_VELVET = display_color(0.16, 0.19, 0.50)
COLOR_VELVET_DEEP = display_color(0.07, 0.08, 0.26)
COLOR_ERMINE = display_color(0.97, 0.95, 0.90)
COLOR_ERMINE_SPOT = display_color(0.10, 0.08, 0.09)
COLOR_GEM_RED = display_color(1.00, 0.18, 0.22)
COLOR_GEM_BLUE = display_color(0.25, 0.55, 1.00)
COLOR_NOSE_DEEP = display_color(0.55, 0.22, 0.28)

# マント（体の座標）。体の面から CAPE_OFFSET だけ浮かせた、厚さ CAPE_HALF_THICKNESS × 2 の布
CAPE_OFFSET = 0.11
CAPE_HALF_THICKNESS = 0.045
# 前のふち（これより前 = +Y には掛けない。肩の関節と腕に重ならないように）
CAPE_FRONT_Y = 0.02
# すそ（背中の真ん中の高さ）と、すその波
# （すそを 0.98 まで下げていたときは、上から見てボスの 6 割がマントになり、何の生き物か分からなかった）
CAPE_HEM_Z = 1.90
CAPE_HEM_WAVE = 0.08
# ひだ（布が垂れてできる縦のしわ）の数と深さ。すそへ行くほど深い
CAPE_FOLD_COUNT = 11
CAPE_FOLD_DEPTH = 0.085
# マントの縁取り（白い毛皮 = アーミン）の幅。
# （内側に金の刺しゅうの線も入れてみたが、頂点の色では線がぎざぎざになり、炎のように見えたのでやめた）
CAPE_ERMINE_WIDTH = 0.16
# 背中の三日月の紋章（上から見た中心・半径・欠けさせる円のずれ）と色。赤・橙は使わない（予告の色なので）
CAPE_EMBLEM_CENTER = (0.0, -0.62)
CAPE_EMBLEM_RADIUS = 0.36
CAPE_EMBLEM_BITE = (0.16, 0.10)
COLOR_CAPE_EMBLEM = display_color(0.95, 0.82, 0.48)
# 白い毛皮は、布のふちに沿った丸い巻き（太さの半径）。色の塗り分けだけだと、境目が縦にちぎれたように見えた
CAPE_ERMINE_ROLL_RADIUS = 0.085


class RatCapeShape:
    """背中を覆う赤いマント。首のたてがみの下から背中へ垂れる。"""

    def __init__(self, seed):
        self.body = RatBodyShape(seed)
        self.noise = Noise3D(seed)

    @staticmethod
    def around_angle(points):
        """背中の真ん中を 0 とした、縦の軸まわりの角度。"""
        return np.arctan2(points[:, 0], -(points[:, 1] - CAPE_FRONT_Y))

    def hem_height(self, points):
        angle = self.around_angle(points)
        return CAPE_HEM_Z + CAPE_HEM_WAVE * np.cos(angle * CAPE_FOLD_COUNT * 0.5) + 0.18 * np.abs(np.sin(angle))

    def folds(self, points):
        angle = self.around_angle(points)
        return np.sin(angle * CAPE_FOLD_COUNT) * CAPE_FOLD_DEPTH * smoothstep(3.0, 2.0, points[:, 2])

    def edge_distance(self, points):
        """布のふち（すそ・前のふち）までの距離。"""
        return np.minimum(points[:, 2] - self.hem_height(points), CAPE_FRONT_Y - points[:, 1])

    def cloth_distance(self, points):
        torso = self.body.torso_distance(points)
        shell = np.abs(torso - CAPE_OFFSET - self.folds(points)) - CAPE_HALF_THICKNESS
        return smooth_intersect(shell, -self.edge_distance(points), 0.03)

    def ermine_distance(self, points):
        """ふちに沿った、白い毛皮の丸い巻き。布の面からの高さと、ふちからの距離の2つで測った「管」。"""
        torso = self.body.torso_distance(points)
        lift = torso - CAPE_OFFSET - self.folds(points)
        along = self.edge_distance(points) - CAPE_ERMINE_ROLL_RADIUS * 0.6
        return np.sqrt(lift * lift + along * along) - CAPE_ERMINE_ROLL_RADIUS

    def distance(self, points):
        return smooth_union(self.cloth_distance(points), self.ermine_distance(points), 0.02)

    def colors(self, mesh):
        positions = get_positions(mesh)
        edge = self.edge_distance(positions)
        folds = self.folds(positions) / CAPE_FOLD_DEPTH
        rgb = mix(np.tile(COLOR_VELVET, (len(positions), 1)), COLOR_VELVET_DEEP, smoothstep(0.2, -0.9, folds) * 0.8)
        # ビロードの、細かい色むら
        rgb = rgb * (0.9 + 0.2 * self.noise.fbm(positions * 2.0, 3.0, 2))[:, None]
        # 白い毛皮：巻きの面の上にある頂点（布より巻きのほうが近い所）
        ermine = smoothstep(0.012, -0.012, self.ermine_distance(positions) - self.cloth_distance(positions))
        # 背中のてっぺんに、金の三日月の紋章（上から見える面に、情報を足す）。上から見た X・Y の 2 つの円の差で作る
        top_view = positions[:, 0:2] - np.asarray(CAPE_EMBLEM_CENTER, dtype=FLOAT)
        outer = np.linalg.norm(top_view, axis=1) - CAPE_EMBLEM_RADIUS
        inner = np.linalg.norm(top_view - np.asarray(CAPE_EMBLEM_BITE, dtype=FLOAT), axis=1) - CAPE_EMBLEM_RADIUS * 0.82
        emblem = smoothstep(0.02, -0.01, np.maximum(outer, -inner)) * smoothstep(0.2, 0.5, get_vertex_normals(mesh)[:, 2])
        rgb = mix(rgb, COLOR_CAPE_EMBLEM, emblem)
        rgb = mix(rgb, COLOR_ERMINE, ermine)
        rgb = rgb * occlusion_shade(self.body.smooth_distance, mesh)[:, None]
        # 毛皮のところだけ、ふわふわの毛を付ける
        return rgb, ermine


def build_rat_cape(seed):
    shape = RatCapeShape(seed)
    obj = build_object("rat_cape", shape.distance, (-1.80, -2.00, 0.70), (1.80, 0.25, 3.20), 0.024, 4200, smooth_iterations=1)
    rgb, fur = shape.colors(obj.data)
    set_fur_colors(obj.data, rgb, fur)
    return obj


# 金の首飾り（体の座標）。首の前を回って、胸の真ん中へ垂れる
CHAIN_HALF_ANGLE_DEG = 52.0
CHAIN_BEAD_COUNT = 23
CHAIN_BEAD_RADII = (0.062, 0.042)
CHAIN_CENTER_Z = 1.80
CHAIN_END_Z = 2.20
CHAIN_LIFT = 0.04
MEDALLION_Z = 1.52
MEDALLION_RADIUS = 0.25
MEDALLION_HALF_THICKNESS = 0.035
MEDALLION_LIFT = 0.07
MEDALLION_GEM_RADIUS = 0.11


class RatRegaliaShape:
    """金の首飾り（玉をつないだ鎖）と、胸の大きなメダル。"""

    def __init__(self, seed):
        self.body = RatBodyShape(seed)
        self.beads = []
        for index in range(CHAIN_BEAD_COUNT):
            t = index / (CHAIN_BEAD_COUNT - 1) * 2.0 - 1.0
            angle = math.radians(CHAIN_HALF_ANGLE_DEG) * t
            height = CHAIN_CENTER_Z + (CHAIN_END_Z - CHAIN_CENTER_Z) * t * t
            self.beads.append((self.on_chest(height, angle, CHAIN_LIFT), CHAIN_BEAD_RADII[index % 2]))
        self.medallion_center, self.medallion_normal = self.on_chest_with_normal(MEDALLION_Z, 0.0, MEDALLION_LIFT)

    def on_chest(self, height, angle, lift):
        return self.on_chest_with_normal(height, angle, lift)[0]

    def on_chest_with_normal(self, height, angle, lift):
        """胸の面の上の点（体の中心の軸から、角度 angle の向きへ進んで面に出た所）と、その面の向き。"""
        origin = vec(0.0, 0.25, height)
        direction = vec(math.sin(angle), math.cos(angle), 0.0)
        surface = origin + direction * trace_surface(self.body.torso_distance, origin, direction)
        step = 0.01
        gradient = np.array([
            self.body.torso_distance((surface + vec(*axis) * step)[None, :])[0] - self.body.torso_distance((surface - vec(*axis) * step)[None, :])[0]
            for axis in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))], dtype=FLOAT)
        normal = normalized(gradient)
        return surface + normal * lift, normal

    def medallion_fields(self, points):
        offset = points - self.medallion_center
        depth = offset @ self.medallion_normal
        radial = np.sqrt(np.maximum(np.einsum("ij,ij->i", offset, offset) - depth * depth, 0.0))
        return radial, depth

    def distance(self, points):
        d = np.full(len(points), 1.0, dtype=FLOAT)
        for center, radius in self.beads:
            d = np.minimum(d, sd_sphere(points, center, radius))
        # メダル：ふちが盛り上がった円盤。真ん中は宝石をはめるくぼみ
        radial, depth = self.medallion_fields(points)
        disc = np.maximum(radial - MEDALLION_RADIUS, np.abs(depth) - MEDALLION_HALF_THICKNESS) - 0.012
        rim = np.sqrt((radial - MEDALLION_RADIUS * 0.88) ** 2 + (depth - MEDALLION_HALF_THICKNESS) ** 2) - 0.035
        disc = smooth_union(disc, rim, 0.02)
        # まわりに 8 本の、太陽の光のようなとがり
        angle = np.arctan2(points[:, 0] - self.medallion_center[0], points[:, 2] - self.medallion_center[2])
        ray = np.abs(np.cos(angle * 4.0))
        rays = np.maximum(radial - (MEDALLION_RADIUS + 0.10 * ray ** 6), np.abs(depth) - MEDALLION_HALF_THICKNESS * 0.6) - 0.008
        disc = smooth_union(disc, rays, 0.02)
        disc = smooth_subtract(disc, sd_sphere(points, self.medallion_center + self.medallion_normal * 0.03, MEDALLION_GEM_RADIUS * 1.05), 0.01)
        return np.minimum(d, disc)

    def colors(self, mesh):
        # 金の材質に掛ける明るさ。くぼみだけ暗くする
        shade = occlusion_shade(self.distance, mesh)
        return np.repeat(shade[:, None], 3, axis=1)


def build_rat_regalia(seed):
    shape = RatRegaliaShape(seed)
    obj = build_object("rat_regalia", shape.distance, (-1.15, -0.10, 1.20), (1.15, 1.35, 2.55), 0.012, 5200, smooth_iterations=1)
    set_colors(obj.data, shape.colors(obj.data))
    return obj


def gem_mesh(name, gems):
    """宝石（中心, 半径, 向き, 色）を、カットした石の形（つぶした20面体）で並べる。"""
    work = bmesh.new()
    color_layer = []
    for center, radius, facing, color in gems:
        facing = normalized(facing)
        # 20面体を、向きの方へつぶして、ブリリアントカットのような平たい石にする
        squash = Matrix.Identity(3)
        flat = np.eye(3) - 0.45 * np.outer(facing, facing)
        for row in range(3):
            for column in range(3):
                squash[row][column] = float(flat[row][column])
        matrix = Matrix.Translation(Vector(np.asarray(center, dtype=FLOAT).tolist())) @ squash.to_4x4()
        result = bmesh.ops.create_icosphere(work, subdivisions=1, radius=radius, matrix=matrix)
        color_layer.extend([color] * len(result["verts"]))
    bmesh.ops.triangulate(work, faces=work.faces)
    mesh = bpy.data.meshes.new(name)
    work.to_mesh(mesh)
    work.free()
    # カットした面がきらっと光るよう、面ごとにくっきりさせる
    mesh.shade_flat()
    set_colors(mesh, np.array(color_layer, dtype=FLOAT))
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def build_rat_regalia_gems(seed):
    """胸のメダルの宝石（体の座標）。"""
    shape = RatRegaliaShape(seed)
    center = shape.medallion_center + shape.medallion_normal * 0.03
    return gem_mesh("rat_regalia_gems", [(center, MEDALLION_GEM_RADIUS, shape.medallion_normal, COLOR_GEM_RED)])


# 王冠の宝石。とがりの下の壁に、赤と青を交互に
CROWN_GEM_RADIUS = 0.058
CROWN_GEM_HEIGHT = 0.15


def build_rat_crown_gems(seed):
    """王冠の宝石（頭の座標）。王冠と同じ置き方で、とがりの下の壁にはめる。"""
    gems = []
    tilt = rotation(*CROWN_TILT_DEG)
    for point in range(CROWN_POINT_COUNT):
        angle = 2.0 * math.pi * (point + 0.5) / CROWN_POINT_COUNT
        outward = vec(math.cos(angle), math.sin(angle), 0.0)
        radius = CROWN_RADIUS + CROWN_FLARE * CROWN_GEM_HEIGHT + 0.012
        local = outward * radius + vec(0.0, 0.0, CROWN_GEM_HEIGHT)
        center = tilt @ local + vec(*CROWN_BASE)
        color = COLOR_GEM_RED if point % 2 == 0 else COLOR_GEM_BLUE
        gems.append((center, CROWN_GEM_RADIUS, tilt @ outward, color))
    return gem_mesh("rat_crown_gems", gems)


# ぬれた鼻（頭の座標）。頭の鼻より少しだけ大きい玉に、鼻の穴のくぼみを付ける。つやつやの材質で別に描く
NOSE_SHELL_GROWTH = 0.012
NOSTRILS = (((0.055, 1.47, 0.36), 0.035), ((-0.055, 1.47, 0.36), 0.035))


def build_rat_nose(seed):
    def distance(points):
        d = sd_sphere(points, RatHeadShape.NOSE_CENTER, RatHeadShape.NOSE_RADIUS + NOSE_SHELL_GROWTH)
        # 鼻は少し横長のハート形：上を少しつぶし、左右にふくらませる
        d = smooth_union(d, sd_ellipsoid(points - vec(0.0, 1.37, 0.40), (0.17, 0.11, 0.10)), 0.03)
        for center, radius in NOSTRILS:
            d = smooth_subtract(d, sd_sphere(points, center, radius), 0.015)
        return d

    obj = build_object("rat_nose", distance, (-0.30, 1.10, 0.15), (0.30, 1.65, 0.65), 0.010, 1400, smooth_iterations=1)
    positions = get_positions(obj.data)
    nostril = np.zeros(len(positions), dtype=FLOAT)
    for center, radius in NOSTRILS:
        nostril = np.maximum(nostril, smoothstep(radius + 0.02, radius - 0.01, length(positions - vec(*center))))
    rgb = mix(np.tile(COLOR_NOSE, (len(positions), 1)), COLOR_NOSE_DEEP, nostril)
    set_colors(obj.data, rgb)
    return obj


# ---------- 確認用の画像 ----------

PREVIEW_VIEW_SIZE = 800
# 見る向き（名前, モデルからカメラへ向かう向き）。top50 がゲームのカメラ（斜め上 約50度から見下ろす）に近い
PREVIEW_VIEWS = {
    "front": (0.0, 1.0, 0.10), "side": (1.0, 0.0, 0.08), "top50": (0.20, 0.62, 0.77), "back50": (-0.45, -0.55, 0.77),
    "quarter": (0.70, 0.70, 0.25),
}
# 確認用の画像で、エンジン側が色を決める部品に付ける色。書き出すファイルには影響しない
PREVIEW_TINTS = {"rat_eyes": (1.00, 0.16, 0.10), "rat_crown": (1.00, 0.76, 0.24)}

# 確認用の画像での、ふだんの腕の向き（度）。前へ上げる角度と、外へ開く角度。
# 真下のままだと手が丸いおなかにもぐるので、エンジン側でも、ふだんはこのくらい前へ出しておくとよい
PREVIEW_ARM_FORWARD_DEG = 35.0
PREVIEW_ARM_SPREAD_DEG = 6.0
PREVIEW_ARM_RAISED_DEG = 120.0

PREVIEW_TAIL_COUNT = 10
PREVIEW_TAIL_YAW_STEP_DEG = 15.0


def render_views(objects, camera, file_prefix, view_names, focus_low=None, focus_high=None):
    """objects だけを、指定の向きから1枚ずつ描く。focus_low / focus_high を渡すと、その箱の中だけに寄る。"""
    scene = bpy.context.scene
    for other in scene.objects:
        if other.type == "MESH":
            other.hide_render = other not in objects
    bpy.context.view_layer.update()
    positions = np.vstack([mm.get_world_positions(obj) for obj in objects])
    if focus_low is not None:
        inside = np.all((positions >= np.asarray(focus_low, dtype=FLOAT)) & (positions <= np.asarray(focus_high, dtype=FLOAT)), axis=1)
        positions = positions[inside]
    for view_name in view_names:
        offset = Vector(PREVIEW_VIEWS[view_name]).normalized()
        orientation = (-offset).to_track_quat("-Z", "Y")
        camera.rotation_euler = orientation.to_euler()
        # カメラから見た横と縦の広がりを測って、その真ん中を写す
        right = np.array(orientation @ Vector((1.0, 0.0, 0.0)), dtype=FLOAT)
        upward = np.array(orientation @ Vector((0.0, 1.0, 0.0)), dtype=FLOAT)
        across = positions @ right
        height = positions @ upward
        center = right * (across.min() + across.max()) / 2.0 + upward * (height.min() + height.max()) / 2.0
        camera.location = Vector(center.tolist()) + offset * 30.0
        camera.data.ortho_scale = float(max(np.ptp(across), np.ptp(height))) * 1.08
        scene.render.filepath = os.path.join(PREVIEW_DIR, f"{file_prefix}_{view_name}.png")
        bpy.ops.render.render(write_still=True)
        print(f"[preview] {file_prefix}_{view_name}.png")


def arm_matrix(side, forward_deg, spread_deg):
    """腕を置く行列。forward_deg = 前へ振り上げる角度、spread_deg = 外へ開く角度。"""
    joint = SHOULDER_JOINT_RIGHT * vec(side, 1.0, 1.0)
    return (Matrix.Translation(Vector(joint.tolist())) @ Matrix.Rotation(math.radians(-side * spread_deg), 4, "Y")
            @ Matrix.Rotation(math.radians(forward_deg), 4, "X"))


def place_tail(segment):
    """尻尾の節を 10 個つないで、地面に沿わせながら横へ曲げる。エンジン側の置き方の見本。"""
    objects = []
    position = TAIL_JOINT.copy()
    scale = 1.0
    yaw = math.radians(180.0)
    for index in range(PREVIEW_TAIL_COUNT):
        obj = segment if index == 0 else bpy.data.objects.new(f"rat_tail_{index}", segment.data)
        if index > 0:
            bpy.context.scene.collection.objects.link(obj)
        # 節の先が、次の節の太さぶんだけ地面から浮く高さになるように、下へ傾ける
        segment_length = TAIL_SEGMENT_LENGTH * scale
        drop = max(min(TAIL_RADIUS_TIP * scale + 0.02 - position[2], segment_length * 0.6), -segment_length * 0.6)
        flat = math.sqrt(segment_length ** 2 - drop ** 2)
        direction = vec(math.sin(yaw) * flat, math.cos(yaw) * flat, drop) / segment_length
        across = normalized(np.cross(direction, (0.0, 0.0, 1.0)))
        upward = np.cross(across, direction)
        matrix = Matrix.Identity(4)
        for row in range(3):
            matrix[row][0] = float(across[row]) * scale
            matrix[row][1] = float(direction[row]) * scale
            matrix[row][2] = float(upward[row]) * scale
            matrix[row][3] = float(position[row])
        obj.matrix_world = matrix
        objects.append(obj)
        position = position + direction * segment_length
        # 次の節の付け根の太さを、この節の先の太さに合わせる
        scale *= TAIL_RADIUS_TIP / TAIL_RADIUS_ROOT
        yaw += math.radians(PREVIEW_TAIL_YAW_STEP_DEG)
    return objects


def render_rat_preview(built, camera):
    """部品を関節の位置に組み立てて描く。エンジン側で組み立てたときの見え方を確かめる。"""
    for name, tint in PREVIEW_TINTS.items():
        mesh = built[name].data
        set_colors(mesh, get_colors(mesh)[:, :3] * vec(*tint))

    neck = Matrix.Translation(Vector(NECK_JOINT.tolist()))
    for name in ("rat_head", "rat_eyes", "rat_crown"):
        built[name].matrix_world = neck
    built["rat_arm_right"].matrix_world = arm_matrix(1.0, PREVIEW_ARM_FORWARD_DEG, PREVIEW_ARM_SPREAD_DEG)
    built["rat_arm_left"].matrix_world = arm_matrix(-1.0, PREVIEW_ARM_FORWARD_DEG, PREVIEW_ARM_SPREAD_DEG)
    tail = place_tail(built["rat_tail_segment"])
    rat = [built[name] for name in ("rat_body", "rat_head", "rat_eyes", "rat_crown", "rat_arm_right", "rat_arm_left")] + tail

    render_views(rat, camera, "rat", ("front", "side", "top50", "back50", "quarter"))
    render_views(rat, camera, "rat_face", ("front", "top50", "quarter"), focus_low=(-1.6, 0.3, 2.0), focus_high=(1.6, 3.0, 4.6))

    # 腕を真下に下ろしたまま（モデルの基本の姿勢そのまま）
    built["rat_arm_right"].matrix_world = arm_matrix(1.0, 0.0, 0.0)
    built["rat_arm_left"].matrix_world = arm_matrix(-1.0, 0.0, 0.0)
    render_views(rat, camera, "rat_arms_down", ("front", "quarter"))

    # 右腕を前へ、左腕を横へ、それぞれ 120 度振り上げる（肩に隙間が出ないかを見る）
    built["rat_arm_right"].matrix_world = arm_matrix(1.0, PREVIEW_ARM_RAISED_DEG, 0.0)
    built["rat_arm_left"].matrix_world = arm_matrix(-1.0, 0.0, PREVIEW_ARM_RAISED_DEG)
    render_views(rat, camera, "rat_arms_up", ("front", "side", "top50", "quarter"))


# ---------- ここから実行 ----------

# 名前 → 作る関数。並び順がそのまま乱数の種の番号になるので、新しいモデルは必ず最後に足すこと
RAT_BUILDERS = [
    ("rat_body", build_rat_body),
    ("rat_head", build_rat_head),
    ("rat_eyes", build_rat_eyes),
    ("rat_crown", build_rat_crown),
    ("rat_arm_right", build_rat_arm_right),
    ("rat_arm_left", build_rat_arm_left),
    ("rat_tail_segment", build_rat_tail_segment),
    ("cheese", build_cheese),
    ("rat_cape", build_rat_cape),
    ("rat_regalia", build_rat_regalia),
    ("rat_regalia_gems", build_rat_regalia_gems),
    ("rat_crown_gems", build_rat_crown_gems),
    ("rat_nose", build_rat_nose),
]

# 左腕は右腕を鏡に映した形にするので、右腕と同じ種を使う
SHARED_SEED_NAMES = {"rat_arm_left": "rat_arm_right"}


def main():
    only, preview = mm.parse_arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    camera = None
    if preview:
        os.makedirs(PREVIEW_DIR, exist_ok=True)
        camera = mm.setup_preview_scene()
        bpy.context.scene.render.resolution_x = PREVIEW_VIEW_SIZE
        bpy.context.scene.render.resolution_y = PREVIEW_VIEW_SIZE

    names = [name for name, _ in RAT_BUILDERS]
    built = {}
    for name, builder in RAT_BUILDERS:
        if only is not None and name not in only:
            continue
        start = time.time()
        obj = builder([RAT_SEED, names.index(SHARED_SEED_NAMES.get(name, name))])
        built[name] = obj
        # 頂点色の a に毛の量が入っているので、a を残して書く（ほかのモデルは a = 1）
        mm.export_fbx(obj.data, os.path.join(mm.MODEL_SOURCE_DIR, name + ".fbx"), keep_alpha=True)
        print(f"[build] {name} done in {time.time() - start:.1f} s")

    if preview:
        if all(name in built for name in names if name.startswith("rat_")):
            render_rat_preview(built, camera)
        for name in ("cheese", "rat_tail_segment"):
            if name in built:
                built[name].matrix_world = Matrix.Identity(4)
                render_views([built[name]], camera, name, ("quarter", "top50"))


if __name__ == "__main__":
    main()
