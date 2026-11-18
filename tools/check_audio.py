# -*- coding: utf-8 -*-
"""計算で作った音（wav）を、鳴らさずに数値で検査する。

使い方（ShadowFairy3D フォルダで）:
    bin\\Debug\\ShadowFairy3D.exe --dump-audio captures/audio
    python tools/check_audio.py captures/audio

調べること:
    形式     … 16bit・モノラル・48000Hz で書けているか
    長さ     … 音ごとに決めた範囲に入っているか
    ピーク   … 0.95 以下か（1.0 に届くと音が割れる）
    RMS      … 小さすぎないか（無音のファイルを書いていないか）
    DC       … 平均がほぼ 0 か（波形の中心がずれていると、鳴り終わりで「ボツッ」と鳴る）
    効果音   … 最初の1個がほぼ 0 か、最後の 5ms がほぼ無音か（途中で切れた音は「プチッ」と鳴る）
    BGM      … 終わりと始まりが、値も傾きもつながっているか（ループの継ぎ目で「プチッ」と鳴らないか）

Python の標準ライブラリだけで動く。1つでも不合格があれば、終了コード 1 で終わる。
"""
import math
import os
import struct
import sys
import wave

EXPECTED_SAMPLE_RATE = 48000
EXPECTED_CHANNELS = 1
EXPECTED_SAMPLE_BYTES = 2
INT16_SCALE = 32767.0

MAX_PEAK = 0.95
MIN_RMS = 0.01
MAX_DC = 0.002

# 効果音の端：最初の1個と、最後の 5ms の一番大きい値。0.003 は約 -50dB で、ふつうの音量ではまず聞こえない
MAX_START_VALUE = 0.003
TAIL_MS = 5.0
MAX_TAIL_VALUE = 0.003

# BGM の継ぎ目：継ぎ目をまたぐ所の「段差」と「傾きの変化」を、その前後 10ms のふつうの値と比べる。
# ふつうの 1.5 倍以内（＋16bit に丸めた誤差ぶん）なら、継ぎ目は周りと区別がつかない
SEAM_WINDOW_MS = 10.0
SEAM_RATIO = 1.5
SEAM_ROUNDING = 3.0 / INT16_SCALE

MUSIC_NAME = "music_loop"

# 音ごとの長さの範囲（ms）。短すぎれば作り損ね、長すぎれば次の音とかぶって邪魔になる
LENGTH_RANGE_MS = {
    "ring_hit": (200, 900),
    "bullet_hit": (50, 300),
    "enemy_killed": (200, 800),
    "player_hurt": (450, 900),       # いちばん「まずい！」と分かる音。割れる音・「ドン」・下がる 2 音が全部聞こえる長さ
    "player_shot": (80, 350),        # 0.3 秒ごとに鳴るので、長くても 350ms まで
    "enemy_shot": (100, 450),
    "aoe_started": (200, 700),       # 1 秒後の爆発より前に鳴り終わること
    "aoe_exploded": (300, 1200),
    "stage_cleared": (800, 3000),
    "upgrade_chosen": (500, 3000),
    "game_over": (1500, 4000),
    "game_cleared": (1200, 4000),
    "lightning": (300, 1500),
    "shockwave": (200, 1200),
    "cursor_moved": (30, 300),
    "boss_windup": (200, 800),
    "boss_slam": (400, 2200),
    "boss_roar": (500, 1500),
    "boss_break": (500, 3000),
    "gimmick_cleared": (200, 1500),
    "shard_collected": (100, 900),
    "fusion_ready": (400, 2000),
    "fusion_started": (800, 3500),
    "fusion_ended": (300, 1800),
    "dodged": (150, 1200),
    "orb_collected": (60, 500),          # 1 分に何十回も鳴るので、短く
    "orb_collected_step1": (60, 500),
    "orb_collected_step2": (60, 500),
    "orb_collected_step3": (60, 500),
    "level_up": (600, 3000),
    "timing_hit": (100, 700),
    "kill_heavy": (350, 900),            # 倒した後の短いスローに合う、低音の余韻
    "multi_kill_2": (150, 600),          # 続けて鳴るので、長くても 600ms まで
    "multi_kill_3": (150, 600),
    "multi_kill_4": (150, 600),
    "multi_kill_5": (150, 600),
    "turret_fire": (150, 500),
    "shell_fizzle": (100, 400),
    "timing_charged": (150, 500),        # 何度も鳴るので、短く
    "boss_break_hit": (500, 1400),       # 長いスロー（0.45 秒）に合う、低い余韻
    "player_hurt_double": (600, 1200),   # 2 体とも食らった音。player_hurt より重く長い
    MUSIC_NAME: (16000, 32000),
}


def read_wav(path):
    """wav を読んで、(-1～1 の float のリスト, 形式が正しいか) を返す。"""
    with wave.open(path, "rb") as reader:
        is_format_ok = (
            reader.getnchannels() == EXPECTED_CHANNELS
            and reader.getsampwidth() == EXPECTED_SAMPLE_BYTES
            and reader.getframerate() == EXPECTED_SAMPLE_RATE
        )
        frames = reader.readframes(reader.getnframes())
    count = len(frames) // EXPECTED_SAMPLE_BYTES
    values = struct.unpack("<%dh" % count, frames[: count * EXPECTED_SAMPLE_BYTES])
    return [value / INT16_SCALE for value in values], is_format_ok


def ms_to_samples(ms):
    return int(EXPECTED_SAMPLE_RATE * ms / 1000.0)


def check_effect_edges(samples, problems):
    """効果音は、無音から始まって無音で終わっていること。"""
    start_value = abs(samples[0])
    tail_value = max(abs(value) for value in samples[-ms_to_samples(TAIL_MS):])
    if start_value > MAX_START_VALUE:
        problems.append("starts at %.4f (click at start)" % start_value)
    if tail_value > MAX_TAIL_VALUE:
        problems.append("last %.0fms reaches %.4f (cut off before silence)" % (TAIL_MS, tail_value))
    return "tail %.4f" % tail_value


def check_loop_seam(samples, problems):
    """BGM は、最後の後ろに最初をつなげても、波がなめらかに続いていること。"""
    window = ms_to_samples(SEAM_WINDOW_MS)

    # 継ぎ目をまたいだ波形：[終わりの 10ms] + [始まりの 10ms]。継ぎ目は真ん中（index = window）に来る
    around = samples[-window:] + samples[:window]
    steps = [around[i + 1] - around[i] for i in range(len(around) - 1)]
    bends = [steps[i + 1] - steps[i] for i in range(len(steps) - 1)]

    # 段差（となりの値との差）。steps[window - 1] が「最後の1個 → 最初の1個」
    seam_step = abs(steps[window - 1])
    usual_step = max(abs(step) for i, step in enumerate(steps) if i != window - 1)

    # 傾きの変化（段差の差）。継ぎ目にかかるのは bends[window - 2] と bends[window - 1]
    seam_bend = max(abs(bends[window - 2]), abs(bends[window - 1]))
    usual_bend = max(abs(bend) for i, bend in enumerate(bends) if i not in (window - 2, window - 1))

    if seam_step > usual_step * SEAM_RATIO + SEAM_ROUNDING:
        problems.append("seam step %.5f is larger than usual %.5f (click at loop point)" % (seam_step, usual_step))
    if seam_bend > usual_bend * SEAM_RATIO + SEAM_ROUNDING:
        problems.append("seam bend %.5f is larger than usual %.5f (kink at loop point)" % (seam_bend, usual_bend))
    return "seam step %.5f (usual %.5f)  bend %.5f (usual %.5f)" % (seam_step, usual_step, seam_bend, usual_bend)


def check_file(folder, name):
    """1つのファイルを検査して、(結果の1行, 問題のリスト) を返す。"""
    path = os.path.join(folder, name + ".wav")
    if not os.path.isfile(path):
        return "%-15s" % name, ["file not found"]

    samples, is_format_ok = read_wav(path)
    problems = []
    if not is_format_ok:
        problems.append("format is not 16bit mono %dHz" % EXPECTED_SAMPLE_RATE)
    if not samples:
        return "%-15s" % name, problems + ["empty"]

    length_ms = len(samples) * 1000.0 / EXPECTED_SAMPLE_RATE
    peak = max(abs(value) for value in samples)
    rms = math.sqrt(sum(value * value for value in samples) / len(samples))
    dc = sum(samples) / len(samples)

    min_ms, max_ms = LENGTH_RANGE_MS[name]
    if not min_ms <= length_ms <= max_ms:
        problems.append("length %.0fms is outside %d-%dms" % (length_ms, min_ms, max_ms))
    if peak > MAX_PEAK:
        problems.append("peak %.3f is over %.2f (clipping)" % (peak, MAX_PEAK))
    if rms < MIN_RMS:
        problems.append("rms %.4f is under %.2f (silent?)" % (rms, MIN_RMS))
    if abs(dc) > MAX_DC:
        problems.append("dc offset %.4f" % dc)

    if name == MUSIC_NAME:
        detail = check_loop_seam(samples, problems)
    else:
        detail = check_effect_edges(samples, problems)

    line = "%-15s %6.0f ms  peak %.3f  rms %.3f  dc %+.4f  %s" % (name, length_ms, peak, rms, dc, detail)
    return line, problems


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join("captures", "audio")
    failed_count = 0
    for name in LENGTH_RANGE_MS:
        line, problems = check_file(folder, name)
        print("%s  %s" % ("OK  " if not problems else "FAIL", line))
        for problem in problems:
            print("       -> " + problem)
        failed_count += 1 if problems else 0

    total = len(LENGTH_RANGE_MS)
    print("")
    print("%d / %d files passed" % (total - failed_count, total))
    return 1 if failed_count else 0


if __name__ == "__main__":
    sys.exit(main())
