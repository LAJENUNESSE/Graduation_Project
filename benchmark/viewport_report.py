"""汇总 ENGINE_VIEWPORT_BENCHMARK=campus 的 OpenGL 性能日志。"""

import argparse
import csv
import math
from pathlib import Path
from statistics import fmean


SIZES = ("1280x720", "1920x1080", "2560x1440", "3840x2160")
WARMUP, SAMPLES, LATENCY, CAPPED = 120, 600, 8, 180
STAGE = WARMUP + SAMPLES + LATENCY


def summarize(rows, size, phase, indices):
    durations, gpu, cpu = [], [], []
    geometry = set()
    for i in indices:
        row = rows[i]
        actual = f"{row['RenderWidth']}x{row['RenderHeight']}"
        if actual != size:
            raise ValueError(f"第 {i+1} 帧期望 {size}，实际 {actual}")
        ms = (float(rows[i+1]["Timestamp_s"]) - float(row["Timestamp_s"])) * 1000
        if (ms <= 0 or abs(ms - float(row["FrameTime_ms"])) > 0.001
                or abs(1000 / ms - float(row["FPS"])) > 0.1):
            raise ValueError(f"第 {i+1} 帧时间戳与帧耗时不符")
        durations.append(ms)
        cpu.append(float(row["SceneRender_CPU_ms"]))
        geometry.add((int(row["DrawCalls"]), int(row["Triangles"])))
        # OpenGL 整帧查询在第八帧后回读，空白表示无有效结果。
        value = rows[i+LATENCY]["Frame_GPU_ms"]
        if value:
            gpu.append(float(value))
    if len(geometry) != 1 or next(iter(geometry))[1] <= 64:
        raise ValueError(f"{size} 场景几何量不稳定或仅有默认场景: {geometry}")
    draws, triangles = geometry.pop()
    durations.sort()
    count = len(durations)
    low = 1000 / fmean(durations[-math.ceil(count / 100):])
    return dict(Resolution=size, Phase=phase, Frames=count,
                FPS=round(1000 / fmean(durations), 2), Low1_FPS=round(low, 2),
                Mean_ms=round(fmean(durations), 3),
                P95_ms=round(durations[math.ceil(count * .95)-1], 3),
                P99_ms=round(durations[math.ceil(count * .99)-1], 3),
                GPU_ms=round(fmean(gpu), 3) if gpu else "", GPU_samples=len(gpu),
                Scene_CPU_ms=round(fmean(cpu), 3), DrawCalls=draws, Triangles=triangles)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", type=Path)
    args = parser.parse_args()
    with args.csv.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != CAPPED + 8 * STAGE or any(int(r["Frame"]) != i+1 for i, r in enumerate(rows)):
        raise ValueError("需要完整、连续的 6004 帧校园基准日志")
    results = [summarize(rows, SIZES[0], "144cap", range(60, CAPPED-LATENCY))]
    for i, size in enumerate(SIZES):
        both = []
        for stage, phase in ((i, "ascending"), (7-i, "descending")):
            start = CAPPED + stage * STAGE + WARMUP
            indices = range(start, start + SAMPLES)
            results.append(summarize(rows, size, phase, indices))
            both.extend(indices)
        results.append(summarize(rows, size, "combined", both))
    if len({(r["DrawCalls"], r["Triangles"]) for r in results}) != 1:
        raise ValueError("不同档位的场景提交量不一致")
    path = args.csv.with_suffix(".summary.csv")
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=results[0])
        writer.writeheader()
        writer.writerows(results)
    print(path)


if __name__ == "__main__":
    main()
