"""生成 Word 论文修订所用的正式基准图。"""

from __future__ import annotations

import argparse
import csv
from collections import defaultdict
from pathlib import Path
from statistics import fmean

from plot_results import BACKENDS, configure_plotting, load_rows, plot_compute_time, save_figure


def plot_pcisph_frame_timing(plt, raw_path: Path, output_dir: Path) -> None:
    particle_counts = (5_000, 50_000)
    samples = defaultdict(dict)
    with raw_path.open(newline="", encoding="utf-8-sig") as stream:
        for row in csv.DictReader(stream):
            if row["Solver"] != "PCISPH" or row["SampleValid"].lower() not in {"1", "true"}:
                continue
            count = int(row["Particles"])
            if count not in particle_counts:
                continue
            key = (count, row["Backend"], int(row["Frame"]))
            run = int(row["Run"])
            if run in samples[key]:
                raise ValueError(f"重复的计时样本 {key}, run={run}")
            samples[key][run] = float(row["Compute_ms"])

    frames = range(1, 1001)
    expected_runs = set(range(1, 6))
    figure, axes = plt.subplots(1, 2, figsize=(7.0, 2.9), sharex=True)
    colors = ("#0072B2", "#D55E00", "#009E73")
    line_styles = ("-", "--", "-.")
    for axis, count in zip(axes, particle_counts, strict=True):
        axis.set_title(f"{count:,} 粒子")
        for backend, color, style in zip(BACKENDS, colors, line_styles, strict=True):
            values = []
            for frame in frames:
                row = samples[count, backend, frame]
                if row.keys() != expected_runs:
                    raise ValueError(f"{backend} / {count} / 第 {frame} 帧缺少五次独立运行的完整数据")
                values.append(fmean(row.values()))
            axis.plot(frames, values, color=color, linestyle=style, linewidth=1.0, label=backend)
        axis.set_xlim(1, 1000)
        axis.set_ylim(bottom=0)
        axis.set_xticks([1, 250, 500, 750, 1000])
        axis.set_xlabel("采样帧序号")
        axis.axvspan(1, 100, color="0.90", zorder=0)
        axis.axvspan(901, 1000, color="0.90", zorder=0)
        axis.grid(axis="y", linewidth=0.45, alpha=0.45)
    axes[0].set_ylabel("GPU 计算耗时（ms）")
    axes[0].legend(frameon=False, loc="upper left")
    figure.text(0.5, 0.01, "曲线为五次运行按帧求均值，灰色区域标出首末各 100 帧。",
                ha="center", fontsize=8)
    figure.tight_layout(rect=(0, 0.075, 1, 1))
    save_figure(figure, output_dir, "pcisph-frame-timing")
    plt.close(figure)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--results-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    plt = configure_plotting(args.output_dir / ".matplotlib-cache")
    grouped = load_rows(args.results_dir / "summary.csv")
    plot_compute_time(plt, grouped, args.output_dir, show_error_bar_note=True)
    plot_pcisph_frame_timing(plt, args.results_dir / "raw_results.csv", args.output_dir)


if __name__ == "__main__":
    main()
