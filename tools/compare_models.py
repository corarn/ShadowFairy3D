# -*- coding: utf-8 -*-
"""前の形式（.sfm）と新しい形式（.gmdl）のモデルが、同じ形かを比べる。

使い方（ShadowFairy3D フォルダで）:
    python tools/compare_models.py <.sfm のフォルダ> <.gmdl のフォルダ>        … 両方にある名前を全部比べる（中のフォルダまで探す）
    python tools/compare_models.py a.sfm b.gmdl                                  … 1 組だけ
    python tools/compare_models.py a.gmdl b.gmdl                                 … .gmdl どうしでもよい

比べること（どれも頂点や三角形の並び順は無視する）:
    - 三角形の数が同じ
    - 包む箱（位置の最小・最大）の差が TOLERANCE 以内
    - 三角形ごとに、3 つの角の位置・法線・色（rgba）・UV が TOLERANCE 以内で一致する相手がいる
      （角の回る向きも含めて比べるので、三角形の裏表が逆になっていれば合わない）
"""
import os
import struct
import sys

import numpy as np

TOLERANCE = 1e-4
SFM_MAGIC = b"SFM1"
GMDL_MAGIC = b"SF3DGMDL"
GMDL_VERSION = 1
VERTEX_FLOATS = 12
# 並べ替えのための丸め（比べる許容差より粗くして、誤差で並びが入れ替わりにくくする）
SORT_DECIMALS = 3
# 並べ替えで合わなかった三角形を、1 つずつ相手を探し直す上限（これより多ければ、形が違うとみなす）
MAX_REMATCH_COUNT = 3000


def read_sfm(path):
    with open(path, "rb") as file:
        data = file.read()
    assert data[0:4] == SFM_MAGIC, f"{path}: bad magic"
    vertex_count, index_count = struct.unpack("<II", data[4:12])
    end = 12 + vertex_count * VERTEX_FLOATS * 4
    vertices = np.frombuffer(data[12:end], dtype="<f4").reshape(-1, VERTEX_FLOATS)
    indices = np.frombuffer(data[end:end + index_count * 4], dtype="<u4")
    return vertices, indices


def read_gmdl(path):
    """.gmdl を読む（並びは src/model/ModelBinary.h の先頭のコメント）。"""
    with open(path, "rb") as file:
        data = file.read()
    assert data[0:8] == GMDL_MAGIC, f"{path}: bad magic"
    version, chunk_count = struct.unpack("<II", data[8:16])
    assert version == GMDL_VERSION, f"{path}: version {version}"
    position = 16
    vertices = indices = None
    for _ in range(chunk_count):
        chunk_id = data[position:position + 4]
        (size,) = struct.unpack("<Q", data[position + 8:position + 16])
        payload = data[position + 16:position + 16 + size]
        assert len(payload) == size, f"{path}: truncated chunk {chunk_id}"
        if chunk_id == b"VERT":
            count, stride = struct.unpack("<II", payload[0:8])
            vertices = np.frombuffer(payload[8:], dtype="<f4").reshape(count, stride // 4)
        elif chunk_id == b"INDX":
            count, stride = struct.unpack("<II", payload[0:8])
            indices = np.frombuffer(payload[8:], dtype="<u4")
        position += 16 + size
    return vertices, indices


def read_model(path):
    return read_gmdl(path) if path.lower().endswith(".gmdl") else read_sfm(path)


def triangle_records(vertices, indices):
    """三角形ごとに、3 つの角の (位置 3・法線 3・UV 2・色 4) を並べた T×36 の配列にする。

    回る向きを保ったまま、位置がいちばん小さい角が先頭に来るように回す（並び順に左右されないように）。
    """
    corners = vertices[indices.reshape(-1, 3)].astype(np.float64)  # T×3×12
    keys = np.round(corners[:, :, 0:3], SORT_DECIMALS)
    # 3 つの角のうち、(x, y, z) を辞書順で比べていちばん小さいもの
    first = np.zeros(len(corners), dtype=np.int64)
    for corner in (1, 2):
        a = keys[np.arange(len(keys)), first]
        b = keys[:, corner]
        smaller = (b[:, 0] < a[:, 0]) | ((b[:, 0] == a[:, 0]) & ((b[:, 1] < a[:, 1]) | ((b[:, 1] == a[:, 1]) & (b[:, 2] < a[:, 2]))))
        first = np.where(smaller, corner, first)
    rotation = (first[:, None] + np.arange(3)[None, :]) % 3
    rotated = corners[np.arange(len(corners))[:, None], rotation]
    return rotated.reshape(len(corners), -1)


def sort_records(records):
    keys = np.round(records, SORT_DECIMALS)
    order = np.lexsort(keys.T[::-1])
    return records[order]


def compare(path_a, path_b):
    """2 つのモデルを比べて、(合っているか, 説明) を返す。"""
    vertices_a, indices_a = read_model(path_a)
    vertices_b, indices_b = read_model(path_b)
    lines = []
    is_same = True

    triangles_a, triangles_b = len(indices_a) // 3, len(indices_b) // 3
    if triangles_a != triangles_b:
        lines.append(f"triangles differ: {triangles_a} vs {triangles_b}")
        return False, lines

    low_a, high_a = vertices_a[:, 0:3].min(axis=0), vertices_a[:, 0:3].max(axis=0)
    low_b, high_b = vertices_b[:, 0:3].min(axis=0), vertices_b[:, 0:3].max(axis=0)
    bounds_difference = float(max(np.abs(low_a - low_b).max(), np.abs(high_a - high_b).max()))
    if bounds_difference > TOLERANCE:
        is_same = False
        lines.append(f"bounds differ by {bounds_difference:.2e}: min {low_a} vs {low_b}, max {high_a} vs {high_b}")

    records_a = sort_records(triangle_records(vertices_a, indices_a))
    records_b = sort_records(triangle_records(vertices_b, indices_b))
    difference = np.abs(records_a - records_b).reshape(len(records_a), 3, VERTEX_FLOATS)
    bad = np.where(difference.max(axis=(1, 2)) > TOLERANCE)[0]

    # 丸めの境目で並びが入れ替わっただけのものは、残りの中で一致する相手を探して取り除く
    if len(bad) > MAX_REMATCH_COUNT:
        is_same = False
        lines.append(f"{len(bad)} of {triangles_a} triangles differ after sorting (too many to rematch)")
    elif len(bad) > 0:
        rest_a = records_a[bad]
        rest_b = records_b[bad]
        used = np.zeros(len(rest_b), dtype=bool)
        unmatched = 0
        for row in rest_a:
            error = np.abs(rest_b - row).max(axis=1)
            error[used] = np.inf
            best = int(np.argmin(error))
            if error[best] <= TOLERANCE:
                used[best] = True
            else:
                unmatched += 1
        if unmatched > 0:
            is_same = False
            lines.append(f"{unmatched} of {triangles_a} triangles have no match within {TOLERANCE}")

    # 項目ごとの、いちばん大きな差（並べ替えで対応した三角形どうし。食い違いが無いときの目安）
    good = np.setdiff1d(np.arange(len(records_a)), bad)
    if len(good) > 0:
        d = difference[good]
        lines.append(f"max diff  position {d[:, :, 0:3].max():.1e}  normal {d[:, :, 3:6].max():.1e}  "
                     f"uv {d[:, :, 6:8].max():.1e}  color {d[:, :, 8:12].max():.1e}  bounds {bounds_difference:.1e}")
    return is_same, lines


def list_models(folder, preferred_extension):
    """フォルダの中（種類ごとに分けたフォルダの中まで）のモデルを、{拡張子なしの名前: パス} で返す。

    モデルは cat・enemy/tank・stage/ground のようにフォルダに分けてあるが、名前は全体で 1 つずつなので、名前だけで組にできる
    （フォルダ分けの前の版と後の版を比べられる）。同じ名前の .sfm と .gmdl が両方あるときは、preferred_extension のほうを使う。
    """
    paths = {}
    for directory, _, file_names in os.walk(folder):
        for file_name in sorted(file_names):
            name, extension = os.path.splitext(file_name)
            if extension not in (".sfm", ".gmdl"):
                continue
            if name not in paths or extension == preferred_extension:
                paths[name] = os.path.join(directory, file_name)
    return paths


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    a, b = sys.argv[1], sys.argv[2]
    if os.path.isdir(a):
        # 1 つ目のフォルダは .sfm を、2 つ目のフォルダは .gmdl を優先する（同じ名前の両方があるとき）
        names_a = list_models(a, ".sfm")
        names_b = list_models(b, ".gmdl")
        pairs = [(name, names_a[name], names_b[name]) for name in sorted(names_a) if name in names_b]
    else:
        pairs = [(os.path.basename(a), a, b)]

    failed = []
    for name, path_a, path_b in pairs:
        is_same, lines = compare(path_a, path_b)
        print(f"{'ok  ' if is_same else 'DIFF'} {name:24s} {' / '.join(lines)}")
        if not is_same:
            failed.append(name)
    print(f"compared {len(pairs)} models: {len(pairs) - len(failed)} same, {len(failed)} different")
    if failed:
        print("different: " + ", ".join(failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
