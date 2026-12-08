"""Redraw the UR2PhD comparison figures from the archived measurements."""

import argparse
from collections import Counter
import csv
import gzip
from itertools import accumulate
import math
from pathlib import Path
import re

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import PercentFormatter

ROOT = Path(__file__).resolve().parent
FINAL_COMMIT = "dc3e1b490dcbc46626eb267f96c78fe5ff7ce15e"
ALGORITHMS = {
    "aemax": "AE-Max", "aemin": "AE-Min", "fastcdc": "FastCDC", "gear": "Gear",
    "maxcdc": "MaxCDC", "rabins": "Rabin", "ram": "RAM", "repmaxcdc": "RepMaxCDC",
}


def load_cloudlab(dataset):
    log = ROOT / "cloudlab" / f"{dataset}.log"
    measurements = {}
    for block in log.read_text().split("==================")[1:]:
        algorithm = re.search(r"(\w+)_8kb\.conf", block)[1].lower()
        measurements[algorithm] = {
            "bytes": int(re.search(r"Total bytes without dedup: (\d+)", block)[1]),
            "unique_bytes": int(re.search(r"Total bytes with dedup: (\d+)", block)[1]),
            "chunks": int(re.search(r"Read (\d+) records", block)[1]),
            "mib_s": float(re.search(r"Chunking Throughput \(MB/sec\): ([\d.]+)", block)[1]),
        }
    if set(measurements) != set(ALGORITHMS):
        raise ValueError(f"Expected all eight algorithms in {log}")
    for row in measurements.values():
        row["mean_kib"] = row["bytes"] / row["chunks"] / 1024
        row["der"] = row["bytes"] / row["unique_bytes"]
    return measurements


def load_distributions():
    result = {}
    with gzip.open(ROOT / "distribution/chunk-length-histograms.csv.gz", "rt", newline="") as source:
        for row in csv.DictReader(source):
            key = (row["dataset"], row["algorithm"])
            result.setdefault(key, Counter())[int(row["chunk_bytes"])] = int(row["count"])
    return result


def stats(histogram):
    chunks = sum(histogram.values())
    mean = sum(size * count for size, count in histogram.items()) / chunks
    variance = sum((size - mean) ** 2 * count for size, count in histogram.items()) / chunks
    sd = math.sqrt(variance)
    return mean, sd, sd / mean, min(histogram), max(histogram)


def cdf(axis, histogram, label, color, linestyle="-", scale=1024):
    sizes = sorted(histogram)
    count = sum(histogram.values())
    x = [0] + [size / scale for size in sizes]
    y = [0] + [total / count for total in accumulate(histogram[size] for size in sizes)]
    axis.step(x, y, where="post", color=color, linestyle=linestyle, label=label, linewidth=1.5)


def save(figure, output, name):
    figure.savefig(output / f"{name}.png", dpi=300, facecolor="white")
    figure.savefig(output / f"{name}.svg", facecolor="white")
    plt.close(figure)


def comparative_charts(output):
    measurements = [load_cloudlab(dataset) for dataset in ("linux-archives", "vdi-images")]
    metrics = [
        ("mib_s", "Chunking throughput (MiB/s)", "throughput", 0, 2050),
        ("der", "Deduplication elimination ratio", "deduplication", 1, 2.32),
        ("mean_kib", "Observed mean chunk size (KiB)", "mean-chunk-size", 0, 14.3),
    ]
    for key, ylabel, filename, low, high in metrics:
        fig, axis = plt.subplots(figsize=(7.15, 2.43), layout="constrained")
        for rows, label, color, offset in zip(
            measurements, ("Linux archives", "VDI images"), ("#3f71a2", "#d78d43"), (-.18, .18),
        ):
            axis.bar([i + offset for i in range(len(ALGORITHMS))],
                     [rows[algorithm][key] for algorithm in ALGORITHMS],
                     width=.33, color=color, label=label)
        if key == "mean_kib":
            axis.axhline(8, linestyle="--", color="#455a6c", linewidth=1, label="8 KiB target")
        axis.set(ylim=(low, high), ylabel=ylabel)
        axis.set_xticks(range(len(ALGORITHMS)), ALGORITHMS.values())
        axis.legend(loc="upper center", bbox_to_anchor=(.5, 1.19), ncol=3, frameon=False)
        save(fig, output, filename)


def distribution_charts(output):
    histograms = load_distributions()
    fig, axes = plt.subplots(1, 2, figsize=(7.15, 2.32), sharey=True, layout="constrained")
    for axis, (dataset, label) in zip(axes, (
        ("linux-archives", "Two Linux kernel TAR archives"),
        ("packaged-vmdk", "Six packaged VMDK images"),
    )):
        for algorithm, color, style in (
            ("repmaxcdc", "#087c73", "-"), ("maxcdc", "#35628c", "--"), ("fastcdc", "#ba682a", "-."),
        ):
            histogram = histograms[dataset, algorithm]
            mean = stats(histogram)[0]
            cdf(axis, histogram, ALGORITHMS[algorithm], color, style, scale=mean)
        axis.set(xlabel="Chunk size / observed mean", title=label, xlim=(0, 3.7), ylim=(0, 1.02))
    axes[0].set_ylabel("Share at or below this size")
    axes[0].yaxis.set_major_formatter(PercentFormatter(1))
    axes[1].legend(loc="lower right", frameon=False)
    save(fig, output, "measured-distributions")

    fig, axis = plt.subplots(figsize=(7.15, 2.3), layout="constrained")
    simulated = histograms["simulated-7", "repmaxcdc"] + histograms["simulated-11", "repmaxcdc"]
    axis.axvspan(6124 / 1024, 12248 / 1024, color="#e8f2f0", zorder=0)
    cdf(axis, histograms["linux-archives", "repmaxcdc"], "Linux archives", "#087c73")
    cdf(axis, histograms["packaged-vmdk", "repmaxcdc"], "Packaged VMDKs", "#765197", ":")
    cdf(axis, simulated, "Algorithm 8 simulation", "#223d59", "--")
    axis.set(xlabel="Chunk size (KiB)", ylabel="Share at or below this size",
             xlim=(5.6, 12.35), ylim=(0, 1.02))
    axis.yaxis.set_major_formatter(PercentFormatter(1))
    axis.legend(loc="lower right", frameon=False)
    save(fig, output, "simulation-distribution")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    plt.rcParams.update({
        "font.size": 8.6, "axes.axisbelow": True, "axes.grid": True,
        "axes.grid.axis": "y", "grid.color": "#e1e8ed", "grid.linewidth": .6,
        "axes.spines.top": False, "axes.spines.right": False,
        "axes.edgecolor": "#78909e", "axes.labelcolor": "#223847",
        "text.color": "#223847", "xtick.color": "#223847", "ytick.color": "#223847",
    })
    comparative_charts(args.out)
    distribution_charts(args.out)


if __name__ == "__main__":
    main()
