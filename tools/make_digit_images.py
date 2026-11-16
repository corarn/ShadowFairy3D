"""数字（0～9）と「/」の画像を、パソコンに入っている書体で描き直して、ゲームが読める形式（.sft）で書き出す。

    python tools\\make_digit_images.py

    →  assets/text/digit_0.sft ～ digit_9.sft, slash.sft（金）
       assets/text/white_digit_0.sft ～ white_digit_9.sft, white_slash.sft（白。色を掛けて使う）

なぜ作り直したか
    Cool Text の「Fantasy」書体の数字は、「1」が縦棒だけで「I」に、「0」が丸くて「O」に見えた。
    点数やダメージが読めないので、数字と「/」だけを、見分けやすい書体で描き直す。
    英字の画像（STAGE・SCORE・タイトルのロゴなど）は、そのまま使う（ユーザーが選んだもの）。

書体の選び方
    Cambria Bold を使う。「1」に旗と土台があり、「0」が細長い楕円で、「3 6 8 9」も小さくして見分けられる。
    セリフ（文字の端の飾り）があるので、英字の画像（Fantasy もセリフ書体）と並べても違和感が少ない。

色・ふち・影
    色は HUD の金色（GameHud.cpp の GOLD = 1.0, 0.72, 0.22。HP のマスと日本語の見出しと同じ色）に合わせて、上を明るく・下を暗くする。
    英字の画像と同じように、浮き彫り（左上が明るく右下が暗いふち）と、暗いふち取り・右下へ落ちる影を付ける。

画像の大きさ
    高さは英字の画像（stage.sft など）とほぼ同じ 176 ピクセル。数字の高さは英字の大文字より少し低い 132 ピクセルにして、
    下のそろい線（ベースライン）を、英字の画像の文字の下端に合わせる。
    （HudImages.h の DIGIT_HEIGHT_RATIO を 1.0 にすると、単語と同じ高さで並ぶ）

Pillow（PIL）が必要。無ければ「pip install pillow」で入れる。
"""
import os
import struct

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

OUTPUT_DIR = os.path.join("assets", "text")
MAGIC = b"SFT1"

# 使う書体（Windows に入っている）
FONT_PATH = os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "Fonts", "cambriab.ttf")

# 画像の高さと、数字の高さ・下のそろい線の位置（ピクセル）
IMAGE_HEIGHT = 176
DIGIT_HEIGHT = 150
BASELINE_Y = 167

# 文字の左右の余白（影とふち取りが切れないように）
SIDE_PADDING = 10

# 大きく描いてから縮めると、ふちがなめらかになる
SUPERSAMPLE = 4

# 色（0～255）。上の明るい金 → 下の濃い金
TOP_COLOR = (255, 234, 150)
BOTTOM_COLOR = (232, 166, 56)
OUTLINE_COLOR = (58, 30, 8)
SHADOW_COLOR = (12, 6, 16)

# ふち取りの太さ・影のずれとぼかし（縮めた後のピクセル）
OUTLINE_PX = 3
SHADOW_OFFSET = (4, 4)
SHADOW_BLUR = 3
SHADOW_ALPHA = 0.75

# 浮き彫りの強さ（左上のふちを明るく、右下のふちを暗く）
BEVEL_PX = 3
BEVEL_LIGHT = 0.45
BEVEL_DARK = 0.40

GLYPHS = [("digit_%d" % n, str(n)) for n in range(10)] + [("slash", "/")]

# 書き出す色の組。金（HUD の点数・リングのダメージ）と、白（色を掛けて使う、弾・雷・よけたときの数字）。
# 金の画像に水色を掛けると、金 × 水色 = にごったオリーブ色になって、決めた色に見えなかった。
# 色を変えて使う数字は、ほぼ白（少しだけ灰色のグラデーションと浮き彫り）の画像に色を掛ける。ふち取りは色みの無い暗い色にする
STYLES = [
    {"prefix": "", "top": TOP_COLOR, "bottom": BOTTOM_COLOR, "outline": OUTLINE_COLOR},
    {"prefix": "white_", "top": (255, 255, 255), "bottom": (206, 210, 218), "outline": (16, 16, 26)},
]


def find_font_size():
    """「0」の高さが DIGIT_HEIGHT になる書体の大きさを探す（大きく描く倍率込み）。"""
    target = DIGIT_HEIGHT * SUPERSAMPLE
    size = target
    for _ in range(8):
        font = ImageFont.truetype(FONT_PATH, size)
        top, bottom = font.getbbox("0")[1], font.getbbox("0")[3]
        size = max(1, int(round(size * target / (bottom - top))))
    return ImageFont.truetype(FONT_PATH, size)


def render_mask(font, text):
    """文字の形（白黒の濃さ）を描いて、IMAGE_HEIGHT の高さの画像にする。

    数字は、下のそろい線を BASELINE_Y に合わせる。「/」は数字より背が高いので、数字の高さの真ん中に合わせて、上下が切れないように縮める。
    横は、インクのある所 + 余白だけに切り詰める（この書体の数字は「1」も「0」と同じ幅の枠を持っているので、そのままだと「1」の両わきが空きすぎる）。
    """
    scale = SUPERSAMPLE
    # まず、十分に大きい板に描いて、インクのある範囲を測る
    canvas_size = font.size * 3
    big = Image.new("L", (canvas_size, canvas_size), 0)
    ImageDraw.Draw(big).text((font.size, font.size), text, font=font, fill=255)
    left, top, right, bottom = big.getbbox()
    zero = Image.new("L", (canvas_size, canvas_size), 0)
    ImageDraw.Draw(zero).text((font.size, font.size), "0", font=font, fill=255)
    zero_top, zero_bottom = zero.getbbox()[1], zero.getbbox()[3]
    glyph = big.crop((left, top, right, bottom))

    if text.isdigit():
        # 数字：「0」の下端（= そろい線）が BASELINE_Y に来るように置く
        glyph_top = BASELINE_Y * scale - (zero_bottom - top)
    else:
        # 記号：数字の高さ + 少しの範囲に収まるよう縮めて、数字の真ん中にそろえる
        limit = int((DIGIT_HEIGHT + 20) * scale)
        if glyph.height > limit:
            glyph = glyph.resize((max(1, glyph.width * limit // glyph.height), limit), Image.LANCZOS)
        digit_center = (BASELINE_Y - DIGIT_HEIGHT / 2.0) * scale
        glyph_top = int(digit_center - glyph.height / 2.0)

    width = glyph.width + SIDE_PADDING * 2 * scale
    width += (-width) % scale
    mask = Image.new("L", (width, IMAGE_HEIGHT * scale), 0)
    mask.paste(glyph, (SIDE_PADDING * scale, int(glyph_top)))
    return mask.resize((width // scale, IMAGE_HEIGHT), Image.LANCZOS)


def vertical_gradient(width, height, top_color, bottom_color):
    gradient = Image.new("RGB", (width, height))
    pixels = gradient.load()
    for y in range(height):
        amount = min(max((y - (BASELINE_Y - DIGIT_HEIGHT)) / float(DIGIT_HEIGHT), 0.0), 1.0)
        color = tuple(int(top_color[i] + (bottom_color[i] - top_color[i]) * amount) for i in range(3))
        for x in range(width):
            pixels[x, y] = color
    return gradient


def compose(mask, style):
    width, height = mask.size

    # 浮き彫り：形を左上・右下へずらした差から、光が当たるふちと陰になるふちを作る
    shifted_light = ImageChops.offset(mask, BEVEL_PX, BEVEL_PX)
    shifted_dark = ImageChops.offset(mask, -BEVEL_PX, -BEVEL_PX)
    light_edge = ImageChops.subtract(mask, shifted_light).filter(ImageFilter.GaussianBlur(1))
    dark_edge = ImageChops.subtract(mask, shifted_dark).filter(ImageFilter.GaussianBlur(1))

    fill = vertical_gradient(width, height, style["top"], style["bottom"])
    fill_pixels = fill.load()
    light = light_edge.load()
    dark = dark_edge.load()
    for y in range(height):
        for x in range(width):
            r, g, b = fill_pixels[x, y]
            up = light[x, y] / 255.0 * BEVEL_LIGHT
            down = dark[x, y] / 255.0 * BEVEL_DARK
            r = r + (255 - r) * up
            g = g + (255 - g) * up
            b = b + (255 - b) * up
            fill_pixels[x, y] = (int(r * (1.0 - down)), int(g * (1.0 - down)), int(b * (1.0 - down)))

    # ふち取り：形を太らせたもの
    outline_mask = mask.filter(ImageFilter.MaxFilter(OUTLINE_PX * 2 + 1))

    # 影：ふち取りの形を右下へずらして、ぼかす
    shadow_mask = ImageChops.offset(outline_mask, *SHADOW_OFFSET).filter(ImageFilter.GaussianBlur(SHADOW_BLUR))
    shadow_mask = shadow_mask.point(lambda value: int(value * SHADOW_ALPHA))

    image = Image.new("RGBA", (width, height), SHADOW_COLOR + (0,))
    image.putalpha(shadow_mask)
    outline_layer = Image.new("RGBA", (width, height), style["outline"] + (255,))
    outline_layer.putalpha(outline_mask)
    image.alpha_composite(outline_layer)
    fill_layer = fill.convert("RGBA")
    fill_layer.putalpha(mask)
    image.alpha_composite(fill_layer)
    return image


def fill_transparent_color(image):
    """完全に透明なピクセルの色を、文字の色の平均に塗り替える（拡大・縮小したときに、ふちに黒いにじみが出ないように）。"""
    pixels = image.load()
    width, height = image.size
    total = [0, 0, 0]
    count = 0
    for y in range(height):
        for x in range(width):
            r, g, b, a = pixels[x, y]
            if a > 200:
                total[0] += r
                total[1] += g
                total[2] += b
                count += 1
    if count == 0:
        return
    average = tuple(value // count for value in total)
    for y in range(height):
        for x in range(width):
            if pixels[x, y][3] == 0:
                pixels[x, y] = average + (0,)


def write_sft(name, image):
    path = os.path.join(OUTPUT_DIR, name + ".sft")
    with open(path, "wb") as out:
        out.write(MAGIC)
        out.write(struct.pack("<II", image.width, image.height))
        out.write(image.tobytes("raw", "RGBA"))
    print("  %-14s %4d x %3d" % (name + ".sft", image.width, image.height))


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    os.chdir(root)
    os.makedirs(OUTPUT_DIR, exist_ok=True)
    font = find_font_size()
    for style in STYLES:
        for name, text in GLYPHS:
            image = compose(render_mask(font, text), style)
            fill_transparent_color(image)
            write_sft(style["prefix"] + name, image)


if __name__ == "__main__":
    main()
