#!/usr/bin/env python3
from __future__ import annotations

import argparse
import csv
import os
import statistics
import subprocess
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_BINARY = ROOT / "build-optimized" / "utils" / "pdftotext"
DEFAULT_OUTPUT = ROOT / "profile-results.csv"


CASES = [
    ("simple-default", ROOT / "profile-corpus" / "simple_text_120p.pdf", []),
    ("simple-raw", ROOT / "profile-corpus" / "simple_text_120p.pdf", ["-raw"]),
    ("simple-layout", ROOT / "profile-corpus" / "simple_text_120p.pdf", ["-layout"]),
    ("columns-default", ROOT / "profile-corpus" / "columns_80p.pdf", []),
    ("columns-raw", ROOT / "profile-corpus" / "columns_80p.pdf", ["-raw"]),
    ("columns-layout", ROOT / "profile-corpus" / "columns_80p.pdf", ["-layout"]),
    ("columns-bbox", ROOT / "profile-corpus" / "columns_80p.pdf", ["-bbox"]),
]


def run_one(binary: Path, pdf: Path, options: list[str]) -> float:
    start = time.perf_counter()
    subprocess.run(
        [str(binary), "-q", *options, str(pdf), "/dev/null"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        check=True,
    )
    return time.perf_counter() - start


def validate_executable(parser: argparse.ArgumentParser, label: str, path: Path) -> None:
    if not path.exists():
        parser.error(f"{label} does not exist: {path}")
    if not path.is_file():
        parser.error(f"{label} is not a file: {path}")
    if not os.access(path, os.X_OK):
        parser.error(f"{label} is not executable: {path}")


def parse_external_pdf(value: str) -> tuple[str, Path]:
    if "=" not in value:
        raise argparse.ArgumentTypeError("external PDFs must use label=/absolute/or/relative/path syntax")
    label, path_str = value.split("=", 1)
    if not label:
        raise argparse.ArgumentTypeError("external PDF label can not be empty")
    path = Path(path_str)
    if not path.exists():
        raise argparse.ArgumentTypeError(f"external PDF does not exist: {path}")
    if not path.is_file():
        raise argparse.ArgumentTypeError(f"external PDF is not a file: {path}")
    return label, path


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, default=DEFAULT_BINARY)
    parser.add_argument("--runs", type=int, default=7)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--external-pdf", action="append", type=parse_external_pdf, default=[])
    args = parser.parse_args()

    if args.runs < 1:
        parser.error("--runs must be >= 1")
    validate_executable(parser, "--binary", args.binary)

    cases = list(CASES)
    for label, pdf in args.external_pdf:
        cases.append((f"{label}-default", pdf, []))

    rows = []
    for name, pdf, options in cases:
        if not pdf.exists():
            continue
        run_one(args.binary, pdf, options)
        times = [run_one(args.binary, pdf, options) for _ in range(args.runs)]
        mean = statistics.mean(times)
        stdev = statistics.stdev(times) if len(times) > 1 else 0.0
        rows.append(
            {
                "case": name,
                "options": " ".join(options),
                "pdf": str(pdf),
                "runs": args.runs,
                "mean_seconds": f"{mean:.6f}",
                "stdev_seconds": f"{stdev:.6f}",
                "min_seconds": f"{min(times):.6f}",
                "max_seconds": f"{max(times):.6f}",
            }
        )
        print(f"{name:18s} mean={mean:.6f}s stdev={stdev:.6f}s")

    with args.output.open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)


if __name__ == "__main__":
    main()
