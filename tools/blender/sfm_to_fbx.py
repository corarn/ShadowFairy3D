# -*- coding: utf-8 -*-
"""今ある .sfm（前の形式）を読んで、同じ形の FBX（assets/models_src/<フォルダ>/<名前>.fbx）に書き出す。1 回きりの移し替えの道具。
（移し替えは済んでいて、今は lobby_ 以外の .sfm は無い。書く場所だけ、フォルダ分けに合わせてある）

使い方（ShadowFairy3D フォルダで。ウィンドウは出ない）:
    blender -b -P tools/blender/sfm_to_fbx.py                       … lobby_ 以外の .sfm を全部
    blender -b -P tools/blender/sfm_to_fbx.py -- --only cat_body     … 一部だけ

なぜ要るか:
    モデルを作るスクリプト（make_*.py）を全部動かし直すと何時間もかかり、乱数や Blender の版の違いで形が少し変わることもある。
    検査済みの .sfm の形を、そのまま FBX に移せば、見た目を変えずに「FBX → コンバーター → .gmdl」の流れに乗り換えられる。

やること:
    .sfm はエンジンの座標（左手系・Y が上）で、三角形の向きも逆にしてある（make_models.py の export_sfm）。
    それを Blender の座標（Y と Z を入れ替える）と向きに戻し、同じ位置の頂点を 1 つにまとめて（Maya などで開いたときに
    継ぎ目が切れて見えないように）、角ごとの法線・色（a も）・UV を付けて、make_models.write_fbx で書き出す。
控室（lobby_*.sfm）は持ち主が作り直している最中なので、移さない。
"""
import os
import struct
import sys

import numpy as np

sys.path.append(os.path.dirname(os.path.abspath(__file__)))
import make_models as mm  # noqa: E402

SFM_HEADER_BYTES = 12
SFM_VERTEX_FLOATS = 12
SKIPPED_PREFIX = "lobby_"


def read_sfm(path):
    """.sfm を読んで、(頂点 N×12 の float32, インデックス M の uint32) を返す。"""
    with open(path, "rb") as file:
        data = file.read()
    if data[0:4] != mm.SFM_MAGIC:
        raise RuntimeError(f"{path}: not an SFM1 file")
    vertex_count, index_count = struct.unpack("<II", data[4:12])
    vertex_end = SFM_HEADER_BYTES + vertex_count * SFM_VERTEX_FLOATS * 4
    vertices = np.frombuffer(data[SFM_HEADER_BYTES:vertex_end], dtype="<f4").reshape(vertex_count, SFM_VERTEX_FLOATS)
    indices = np.frombuffer(data[vertex_end:vertex_end + index_count * 4], dtype="<u4")
    return vertices, indices


def convert(name):
    vertices, indices = read_sfm(os.path.join(mm.MODEL_DIR, name + ".sfm"))

    # エンジンの三角形 (a, b, c) を、Blender の向き (c, b, a) に戻す
    triangles_engine = indices.reshape(-1, 3).astype(np.int64)
    triangles_blender = triangles_engine[:, ::-1]
    corner_vertex = triangles_blender.ravel()

    # エンジン (x, y, z) → Blender (x, z, y)（入れ替えは、もう一度やると元に戻る）
    position_blender = vertices[:, 0:3][:, [0, 2, 1]]
    normal_blender = vertices[:, 3:6][:, [0, 2, 1]]

    # 同じ位置の頂点を 1 つにまとめる（法線・色・UV は角ごとに持つので、まとめても失われない）
    unique_positions, welded = np.unique(position_blender, axis=0, return_inverse=True)
    welded = welded.ravel()
    triangles = welded[corner_vertex].reshape(-1, 3)

    # 面積 0 の三角形（2 つの角が同じ位置）は、まとめると同じ頂点を 2 回使う形になり、Blender に消されてしまう。
    # 三角形の数を変えないため、その三角形の角だけは、まとめずに別の頂点にする
    degenerate = np.where((triangles[:, 0] == triangles[:, 1]) | (triangles[:, 1] == triangles[:, 2])
                          | (triangles[:, 0] == triangles[:, 2]))[0]
    if len(degenerate) > 0:
        extra_positions = position_blender[corner_vertex.reshape(-1, 3)[degenerate].ravel()]
        triangles[degenerate] = (len(unique_positions) + np.arange(len(degenerate) * 3)).reshape(-1, 3)
        unique_positions = np.vstack([unique_positions, extra_positions])
        print(f"[sfm_to_fbx] {name}: {len(degenerate)} zero-area triangles kept with separate vertices")

    mm.write_fbx(name, unique_positions, triangles,
                 normal_blender[corner_vertex], vertices[corner_vertex, 8:12], vertices[corner_vertex, 6:8],
                 mm.model_source_path(name))


def main():
    import bpy
    only, _ = mm.parse_arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    names = sorted(os.path.splitext(file_name)[0] for file_name in os.listdir(mm.MODEL_DIR)
                   if file_name.endswith(".sfm") and not file_name.startswith(SKIPPED_PREFIX))
    for name in names:
        if only is not None and name not in only:
            continue
        convert(name)
    print(f"[sfm_to_fbx] done")


if __name__ == "__main__":
    main()
