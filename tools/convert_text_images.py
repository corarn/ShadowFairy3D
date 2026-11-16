"""Cool Text（https://ja.cooltext.com/）で作った文字の画像（PNG）を、ゲームが読める形式（.sft）に変換する。

    python tools\\convert_text_images.py

    assets/text_source/*.png  →  assets/text/*.sft

ゲーム本体は外部ライブラリを使わない決まりなので、PNG を読む処理を持っていない。
そこで、遊ぶ前にこのスクリプトで「幅・高さ・色の並びだけ」の単純な形式に直しておく（モデルの .sfm と同じ考え方）。

.sft の中身（数値はリトルエンディアン）
    4 バイト      目印の文字 "SFT1"
    uint32        幅
    uint32        高さ
    幅×高さ×4     色（1ピクセル 4 バイト：赤・緑・青・不透明度）。左上から右へ

digits.png（「0 1 2 … 9 /」を1枚に並べた画像）は、文字と文字のすき間を見つけて1文字ずつに切り分け、
digit_0.sft ～ digit_9.sft と slash.sft にする。スコアなど、数が変わる表示に使う。

PNG の読み込みは Python の標準ライブラリ（zlib）だけで行う。対応するのは「8bit の RGBA・インターレースなし」だけ
（Cool Text が出す形式）。それ以外の PNG を渡すとエラーで止まる。
"""
import os
import struct
import zlib

SOURCE_DIR = os.path.join("assets", "text_source")
OUTPUT_DIR = os.path.join("assets", "text")
MAGIC = b"SFT1"

# digits.png に並んでいる文字（左から順）
DIGIT_NAMES = ["digit_%d" % n for n in range(10)] + ["slash"]

# これ以下の不透明度は「何も描かれていない」とみなす（文字のまわりの、ごく薄い影のすそを切り捨てるため）
EMPTY_ALPHA = 10

# 文字の左右に残す余白（ピクセル）。ぴったり切ると、影の端が切れて見える
GLYPH_PADDING = 4


def read_png(path):
    """PNG を読んで (幅, 高さ, RGBA のバイト列) を返す。"""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("%s は PNG ではありません" % path)

    position = 8
    compressed = b""
    width = height = 0
    while position < len(data):
        length, kind = struct.unpack(">I4s", data[position:position + 8])
        body = data[position + 8:position + 8 + length]
        position += 12 + length
        if kind == b"IHDR":
            width, height, depth, color_type, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if depth != 8 or color_type != 6 or interlace != 0:
                raise ValueError("%s: 8bit RGBA・インターレースなしの PNG だけ読めます" % path)
        elif kind == b"IDAT":
            compressed += body
        elif kind == b"IEND":
            break

    # PNG は、1行ごとに「前のピクセルや上の行との差」で保存されている。行の先頭の1バイトが、その方式の番号
    raw = zlib.decompress(compressed)
    bytes_per_pixel = 4
    stride = width * bytes_per_pixel
    pixels = bytearray(stride * height)
    previous = bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        method = raw[start]
        line = bytearray(raw[start + 1:start + 1 + stride])
        if method == 1:    # 左との差
            for i in range(bytes_per_pixel, stride):
                line[i] = (line[i] + line[i - bytes_per_pixel]) & 0xFF
        elif method == 2:  # 上との差
            for i in range(stride):
                line[i] = (line[i] + previous[i]) & 0xFF
        elif method == 3:  # 左と上の平均との差
            for i in range(stride):
                left = line[i - bytes_per_pixel] if i >= bytes_per_pixel else 0
                line[i] = (line[i] + ((left + previous[i]) >> 1)) & 0xFF
        elif method == 4:  # 左・上・左上のうち、いちばん近いものとの差（Paeth）
            for i in range(stride):
                left = line[i - bytes_per_pixel] if i >= bytes_per_pixel else 0
                up = previous[i]
                up_left = previous[i - bytes_per_pixel] if i >= bytes_per_pixel else 0
                estimate = left + up - up_left
                distance_left = abs(estimate - left)
                distance_up = abs(estimate - up)
                distance_up_left = abs(estimate - up_left)
                if distance_left <= distance_up and distance_left <= distance_up_left:
                    nearest = left
                elif distance_up <= distance_up_left:
                    nearest = up
                else:
                    nearest = up_left
                line[i] = (line[i] + nearest) & 0xFF
        elif method != 0:
            raise ValueError("%s: 知らない保存方式 %d" % (path, method))
        pixels[y * stride:(y + 1) * stride] = line
        previous = line
    return width, height, pixels


def fill_transparent_color(width, height, pixels):
    """完全に透明なピクセルの色を、文字の色の平均に塗り替える（不透明度は 0 のまま）。

    拡大・縮小して表示するとき、GPU はとなりのピクセルと色を混ぜる。透明な所の色が白や黒のままだと、
    文字のふちに白や黒のにじみが出る。文字と同じ色にしておけば、混ざっても目立たない。
    """
    total = [0, 0, 0]
    count = 0
    for i in range(0, width * height * 4, 4):
        if pixels[i + 3] > 200:
            total[0] += pixels[i]
            total[1] += pixels[i + 1]
            total[2] += pixels[i + 2]
            count += 1
    if count == 0:
        return
    average = [value // count for value in total]
    for i in range(0, width * height * 4, 4):
        if pixels[i + 3] == 0:
            pixels[i], pixels[i + 1], pixels[i + 2] = average


def write_sft(name, width, height, pixels):
    path = os.path.join(OUTPUT_DIR, name + ".sft")
    with open(path, "wb") as out:
        out.write(MAGIC)
        out.write(struct.pack("<II", width, height))
        out.write(bytes(pixels))
    print("  %-14s %4d x %3d" % (name + ".sft", width, height))


def crop_columns(width, height, pixels, left, right):
    """left 列から right 列の手前までを切り出す（高さはそのまま）。"""
    cropped = bytearray()
    for y in range(height):
        cropped += pixels[(y * width + left) * 4:(y * width + right) * 4]
    return right - left, height, cropped


def split_glyphs(width, height, pixels):
    """何か描かれている列のかたまり（＝1文字）ごとに、(左端, 右端) を返す。"""
    used = [False] * width
    for x in range(width):
        for y in range(height):
            if pixels[(y * width + x) * 4 + 3] > EMPTY_ALPHA:
                used[x] = True
                break

    spans = []
    start = None
    for x in range(width + 1):
        is_used = x < width and used[x]
        if is_used and start is None:
            start = x
        elif not is_used and start is not None:
            spans.append((max(start - GLYPH_PADDING, 0), min(x + GLYPH_PADDING, width)))
            start = None
    return spans


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    os.chdir(root)
    os.makedirs(OUTPUT_DIR, exist_ok=True)

    for file_name in sorted(os.listdir(SOURCE_DIR)):
        if not file_name.lower().endswith(".png"):
            continue
        name = os.path.splitext(file_name)[0]
        width, height, pixels = read_png(os.path.join(SOURCE_DIR, file_name))
        fill_transparent_color(width, height, pixels)

        if name == "digits":
            # 数字は tools/make_digit_images.py で、見分けやすい書体で描き直している。ここで上書きしない
            print("  digits.png は飛ばした（数字は make_digit_images.py で作る）")
            continue
        if name != "digits":
            write_sft(name, width, height, pixels)
            continue

        spans = split_glyphs(width, height, pixels)
        if len(spans) != len(DIGIT_NAMES):
            raise ValueError("digits.png から %d 文字見つかりました（%d 文字のはず）" % (len(spans), len(DIGIT_NAMES)))
        for glyph_name, (left, right) in zip(DIGIT_NAMES, spans):
            write_sft(glyph_name, *crop_columns(width, height, pixels, left, right))


if __name__ == "__main__":
    main()
