# 2つのフォルダの、同じ名前の PNG を1ピクセルずつ比べる（描画の最適化で絵が変わっていないかを確かめるため）。
#   python tools\compare_images.py <作業前のフォルダ> <作業後のフォルダ>
# 外部ライブラリは使わず、標準の zlib だけで PNG（8bit の RGB / RGBA、インターレースなし）を読む。
import os
import struct
import sys
import zlib


def ReadPng(path):
    # PNG を読み、(幅, 高さ, 1ピクセルのバイト数, フィルタを戻した行の並び) を返す
    with open(path, "rb") as file:
        data = file.read()
    position = 8
    width = height = 0
    colorType = 0
    compressed = b""
    while position < len(data):
        length = struct.unpack(">I", data[position:position + 4])[0]
        chunkType = data[position + 4:position + 8]
        body = data[position + 8:position + 8 + length]
        if chunkType == b"IHDR":
            width, height, bitDepth, colorType = struct.unpack(">IIBB", body[:10])
        elif chunkType == b"IDAT":
            compressed += body
        position += 12 + length
    bytesPerPixel = {2: 3, 6: 4}[colorType]
    raw = zlib.decompress(compressed)
    stride = width * bytesPerPixel
    rows = []
    previous = bytearray(stride)
    offset = 0
    for _ in range(height):
        filterType = raw[offset]
        line = bytearray(raw[offset + 1:offset + 1 + stride])
        offset += 1 + stride
        for i in range(stride):
            left = line[i - bytesPerPixel] if i >= bytesPerPixel else 0
            up = previous[i]
            upLeft = previous[i - bytesPerPixel] if i >= bytesPerPixel else 0
            if filterType == 1:
                line[i] = (line[i] + left) & 0xFF
            elif filterType == 2:
                line[i] = (line[i] + up) & 0xFF
            elif filterType == 3:
                line[i] = (line[i] + ((left + up) >> 1)) & 0xFF
            elif filterType == 4:
                estimate = left + up - upLeft
                distanceLeft = abs(estimate - left)
                distanceUp = abs(estimate - up)
                distanceUpLeft = abs(estimate - upLeft)
                if distanceLeft <= distanceUp and distanceLeft <= distanceUpLeft:
                    predictor = left
                elif distanceUp <= distanceUpLeft:
                    predictor = up
                else:
                    predictor = upLeft
                line[i] = (line[i] + predictor) & 0xFF
        rows.append(bytes(line))
        previous = line
    return width, height, bytesPerPixel, rows


def CompareFiles(pathA, pathB):
    # 違うピクセルの数と、いちばん大きい差を返す。ファイルの中身がまったく同じなら、読むまでもなく同じ
    with open(pathA, "rb") as fileA, open(pathB, "rb") as fileB:
        if fileA.read() == fileB.read():
            return 0, 0
    widthA, heightA, bppA, rowsA = ReadPng(pathA)
    widthB, heightB, bppB, rowsB = ReadPng(pathB)
    if (widthA, heightA, bppA) != (widthB, heightB, bppB):
        return -1, 0
    differentPixels = 0
    maxDifference = 0
    for rowA, rowB in zip(rowsA, rowsB):
        if rowA == rowB:
            continue
        for x in range(widthA):
            pixelA = rowA[x * bppA:(x + 1) * bppA]
            pixelB = rowB[x * bppB:(x + 1) * bppB]
            if pixelA != pixelB:
                differentPixels += 1
                maxDifference = max(maxDifference, max(abs(a - b) for a, b in zip(pixelA, pixelB)))
    return differentPixels, maxDifference


def Main():
    folderA, folderB = sys.argv[1], sys.argv[2]
    isAllSame = True
    names = [name for name in sorted(os.listdir(folderA)) if name.endswith(".png")]
    if not names:
        print("no png in " + folderA)
        return 1
    for name in names:
        pathB = os.path.join(folderB, name)
        if not os.path.exists(pathB):
            print(name + ": missing")
            isAllSame = False
            continue
        differentPixels, maxDifference = CompareFiles(os.path.join(folderA, name), pathB)
        if differentPixels == 0:
            print(name + ": identical")
        else:
            isAllSame = False
            print(name + ": DIFFERENT pixels " + str(differentPixels) + ", max difference " + str(maxDifference))
    print("ALL IDENTICAL" if isAllSame else "SOME DIFFER")
    return 0 if isAllSame else 1


if __name__ == "__main__":
    sys.exit(Main())
