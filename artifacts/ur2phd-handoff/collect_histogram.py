"""Summarize the chunk lengths in DedupBench fingerprint output."""

import argparse
from collections import Counter
import csv
from pathlib import Path
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dataset", choices=("linux-archives", "packaged-vmdk"), required=True)
    parser.add_argument("--hash-dir", type=Path, required=True)
    args = parser.parse_args()
    output = csv.writer(sys.stdout, lineterminator="\n")
    output.writerow(("dataset", "algorithm", "chunk_bytes", "count"))
    for algorithm in ("repmaxcdc", "maxcdc", "fastcdc"):
        path = args.hash_dir / f"{algorithm}_8kb.out"
        counts = Counter()
        with path.open(newline="") as stream:
            for line_number, line in enumerate(csv.reader(stream), 1):
                if len(line) != 2 or not line[0] or not line[1].isdigit() or int(line[1]) < 1:
                    raise ValueError(f"{path}:{line_number}: expected a fingerprint and positive chunk length")
                counts[int(line[1])] += 1
        if not counts:
            raise ValueError(f"No chunk records in {path}")
        for length, count in sorted(counts.items()):
            output.writerow((args.dataset, algorithm, length, count))


if __name__ == "__main__":
    main()
