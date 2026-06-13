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
DEFAULT_OPTIMIZED_BINARY = ROOT / "build-optimized" / "utils" / "pdftotext"
DEFAULT_LTO_BINARY = ROOT / "build-lto" / "utils" / "pdftotext"
DEFAULT_PGO_LTO_BINARY = ROOT / "build-pgo-use" / "utils" / "pdftotext"
DEFAULT_OUTPUT = ROOT / "profile-results-build-matrix.csv"

CASES = [
    ("simple", ROOT / "profile-corpus" / "simple_text_120p.pdf"),
    ("columns", ROOT / "profile-corpus" / "columns_80p.pdf"),
]

MATRIX_COLUMNS = [
    ("vanilla", "vanilla", "vanilla", ""),
    ("optimized-ordered-1", "optimized", "ordered", "1"),
    ("optimized-ordered-4", "optimized", "ordered", "4"),
    ("optimized-ordered-auto", "optimized", "ordered", "0"),
    ("optimized-unordered-1", "optimized", "unordered", "1"),
    ("optimized-unordered-2", "optimized", "unordered", "2"),
    ("optimized-unordered-4", "optimized", "unordered", "4"),
    ("optimized-unordered-auto", "optimized", "unordered", "0"),
    ("lto-ordered-1", "lto", "ordered", "1"),
    ("lto-ordered-4", "lto", "ordered", "4"),
    ("lto-ordered-auto", "lto", "ordered", "0"),
    ("lto-unordered-1", "lto", "unordered", "1"),
    ("lto-unordered-2", "lto", "unordered", "2"),
    ("lto-unordered-4", "lto", "unordered", "4"),
    ("lto-unordered-auto", "lto", "unordered", "0"),
    ("pgo-lto-ordered-1", "pgo-lto", "ordered", "1"),
    ("pgo-lto-ordered-4", "pgo-lto", "ordered", "4"),
    ("pgo-lto-ordered-auto", "pgo-lto", "ordered", "0"),
    ("pgo-lto-unordered-1", "pgo-lto", "unordered", "1"),
    ("pgo-lto-unordered-2", "pgo-lto", "unordered", "2"),
    ("pgo-lto-unordered-4", "pgo-lto", "unordered", "4"),
    ("pgo-lto-unordered-auto", "pgo-lto", "unordered", "0"),
]


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Benchmark runtime modes across optimized, LTO, and PGO+LTO pdftotext builds.",
    )
    parser.add_argument("--vanilla-binary", type=Path, default=DEFAULT_VANILLA_BINARY)
    parser.add_argument("--optimized-binary", type=Path, default=DEFAULT_OPTIMIZED_BINARY)
    parser.add_argument("--lto-binary", type=Path, default=DEFAULT_LTO_BINARY)
    parser.add_argument("--pgo-lto-binary", type=Path, default=DEFAULT_PGO_LTO_BINARY)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--external-pdf", action="append", type=parse_external_pdf, default=[])
    args = parser.parse_args()

    if args.runs < 1:
        parser.error("--runs must be >= 1")

    validate_executable(parser, "--vanilla-binary", args.vanilla_binary)
    validate_executable(parser, "--optimized-binary", args.optimized_binary)
    validate_executable(parser, "--lto-binary", args.lto_binary)
    validate_executable(parser, "--pgo-lto-binary", args.pgo_lto_binary)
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


def command_for(
    args: argparse.Namespace,
    build: str,
    mode: str,
    threads: str,
    pdf: Path,
) -> list[str]:
    if build == "vanilla":
        return [str(args.vanilla_binary), "-q", str(pdf), "/dev/null"]

    if build == "optimized":
        binary = args.optimized_binary
    elif build == "lto":
        binary = args.lto_binary
    else:
        binary = args.pgo_lto_binary

    command = [str(binary), "-q"]
    if mode == "unordered":
        command.append("-unordered")
    command.extend(["-threads", threads, str(pdf), "/dev/null"])
    return command


def run_one(command: list[str]) -> float:
    start = time.perf_counter()
    subprocess.run(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    return time.perf_counter() - start


def print_markdown_matrix(rows: list[dict[str, str]], cases: list[tuple[str, Path]]) -> None:
    lookup = {
        (row["case"], row["label"]): row["mean_seconds"]
        for row in rows
    }

    headers = ["case", *[label for label, _build, _mode, _threads in MATRIX_COLUMNS]]
    print("| " + " | ".join(headers) + " |")
    print("| " + " | ".join(["---", *(["---:"] * (len(headers) - 1))]) + " |")
    for case, _pdf in cases:
        values = [case]
        for label, _build, _mode, _threads in MATRIX_COLUMNS:
            values.append(lookup[(case, label)])
        print("| " + " | ".join(values) + " |")


def main() -> None:
    args = parse_args()
    cases = list(CASES)
    cases.extend(args.external_pdf)

    rows: list[dict[str, str]] = []
    for case, pdf in cases:
        for label, build, mode, threads in MATRIX_COLUMNS:
            command = command_for(args, build, mode, threads, pdf)
            run_one(command)
            times = [run_one(command) for _ in range(args.runs)]
            mean = statistics.mean(times)
            stdev = statistics.stdev(times) if len(times) > 1 else 0.0
            row = {
                "case": case,
                "label": label,
                "build": build,
                "mode": mode,
                "threads": threads,
                "pdf": display_path(pdf),
                "runs": str(args.runs),
                "mean_seconds": f"{mean:.6f}",
                "stdev_seconds": f"{stdev:.6f}",
                "min_seconds": f"{min(times):.6f}",
                "max_seconds": f"{max(times):.6f}",
            }
            rows.append(row)
            print(f"{case:8s} {label:24s} mean={row['mean_seconds']}s")

    with args.output.open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(
            f,
            fieldnames=[
                "case",
                "label",
                "build",
                "mode",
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
