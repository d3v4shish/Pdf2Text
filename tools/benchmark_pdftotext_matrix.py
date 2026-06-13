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
DEFAULT_VANILLA_BINARY = Path("/usr/bin/pdftotext")
DEFAULT_CANDIDATE_BINARY = ROOT / "build-optimized" / "utils" / "pdftotext"
DEFAULT_OUTPUT = ROOT / "profile-results-matrix.csv"

CASES = [
    ("simple", ROOT / "profile-corpus" / "simple_text_120p.pdf"),
    ("columns", ROOT / "profile-corpus" / "columns_80p.pdf"),
]

MATRIX_COLUMNS = [
    ("vanilla", "vanilla", ""),
    ("ordered-1", "ordered-threaded", "1"),
    ("ordered-4", "ordered-threaded", "4"),
    ("ordered-auto", "ordered-threaded", "0"),
    ("unordered-1", "unordered-threaded", "1"),
    ("unordered-2", "unordered-threaded", "2"),
    ("unordered-4", "unordered-threaded", "4"),
    ("unordered-auto", "unordered-threaded", "0"),
]


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Benchmark vanilla, ordered-threaded, and unordered-threaded pdftotext variants and print a timing matrix.",
    )
    parser.add_argument("--vanilla-binary", type=Path, default=DEFAULT_VANILLA_BINARY)
    parser.add_argument("--candidate-binary", type=Path, default=DEFAULT_CANDIDATE_BINARY)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--external-pdf", action="append", type=parse_external_pdf, default=[])
    args = parser.parse_args()

    if args.runs < 1:
        parser.error("--runs must be >= 1")

    validate_executable(parser, "--vanilla-binary", args.vanilla_binary)
    validate_executable(parser, "--candidate-binary", args.candidate_binary)
    return args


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


def display_path(path: Path) -> str:
    try:
        return str(path.resolve().relative_to(ROOT))
    except ValueError:
        return str(path.resolve())


def variant_command(vanilla_binary: Path, candidate_binary: Path, variant: str, threads: str, pdf: Path) -> list[str]:
    if variant == "vanilla":
        return [str(vanilla_binary), "-q", str(pdf), "/dev/null"]
    if variant == "ordered-threaded":
        return [str(candidate_binary), "-q", "-threads", threads, str(pdf), "/dev/null"]
    return [str(candidate_binary), "-q", "-unordered", "-threads", threads, str(pdf), "/dev/null"]


def run_one(command: list[str]) -> float:
    start = time.perf_counter()
    subprocess.run(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    return time.perf_counter() - start


def print_markdown_matrix(rows: list[dict[str, str]], cases: list[tuple[str, Path]]) -> None:
    lookup = {
        (row["case"], row["variant"], row["threads"]): row["mean_seconds"]
        for row in rows
    }

    headers = ["case", *[column for column, _, _ in MATRIX_COLUMNS]]
    print("| " + " | ".join(headers) + " |")
    print("| " + " | ".join(["---", *(["---:"] * (len(headers) - 1))]) + " |")
    for case, _pdf in cases:
        values = [case]
        for column, variant, threads in MATRIX_COLUMNS:
            values.append(lookup[(case, variant, threads)])
        print("| " + " | ".join(values) + " |")


def main() -> None:
    args = parse_args()
    cases = list(CASES)
    cases.extend(args.external_pdf)

    rows: list[dict[str, str]] = []
    for case, pdf in cases:
        if not pdf.exists():
            continue
        for _column, variant, threads in MATRIX_COLUMNS:
            command = variant_command(args.vanilla_binary, args.candidate_binary, variant, threads, pdf)
            run_one(command)
            times = [run_one(command) for _ in range(args.runs)]
            mean = statistics.mean(times)
            stdev = statistics.stdev(times) if len(times) > 1 else 0.0
            row = {
                "case": case,
                "variant": variant,
                "threads": threads,
                "pdf": display_path(pdf),
                "runs": str(args.runs),
                "mean_seconds": f"{mean:.6f}",
                "stdev_seconds": f"{stdev:.6f}",
                "min_seconds": f"{min(times):.6f}",
                "max_seconds": f"{max(times):.6f}",
            }
            rows.append(row)
            print(
                f"{case:8s} {variant:18s} threads={threads or '-':>1s} "
                f"mean={row['mean_seconds']}s"
            )

    with args.output.open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(
            f,
            fieldnames=[
                "case",
                "variant",
                "threads",
                "pdf",
                "runs",
                "mean_seconds",
                "stdev_seconds",
                "min_seconds",
                "max_seconds",
            ],
        )
        writer.writeheader()
        writer.writerows(rows)

    print()
    print_markdown_matrix(rows, cases)
    print()
    print(args.output)


if __name__ == "__main__":
    main()
