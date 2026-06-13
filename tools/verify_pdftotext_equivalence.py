#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import os
import subprocess
import sys
from collections import Counter
from dataclasses import dataclass
from pathlib import Path
from typing import Literal


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_VANILLA_BINARY = Path("/usr/bin/pdftotext")
DEFAULT_CANDIDATE_BINARY = ROOT / "build-optimized" / "utils" / "pdftotext"
DIFF_WINDOW_RADIUS = 32
DEFAULT_TOP_DIFFS = 10
CompareMode = Literal["exact", "word-bag", "both"]


@dataclass(frozen=True)
class Variant:
    name: str
    command: list[str]


@dataclass(frozen=True)
class VariantResult:
    variant: Variant
    returncode: int
    stdout: bytes
    stderr: bytes

    @property
    def ok(self) -> bool:
        return self.returncode == 0


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Verify strict output equivalence across vanilla, ordered-threaded, and unordered-threaded pdftotext.",
    )
    parser.add_argument("pdfs", metavar="PDF", nargs="+", type=Path)
    parser.add_argument("--vanilla-binary", type=Path, default=DEFAULT_VANILLA_BINARY)
    parser.add_argument("--candidate-binary", type=Path, default=DEFAULT_CANDIDATE_BINARY)
    parser.add_argument("--threads", type=int, default=4)
    parser.add_argument("--compare", choices=("exact", "word-bag", "both"), default="exact")
    parser.add_argument("--top-diffs", type=int, default=DEFAULT_TOP_DIFFS)
    args = parser.parse_args()

    if args.threads < 2:
        parser.error("--threads must be >= 2")
    if args.top_diffs < 1:
        parser.error("--top-diffs must be >= 1")

    for label, binary in (
        ("--vanilla-binary", args.vanilla_binary),
        ("--candidate-binary", args.candidate_binary),
    ):
        validate_executable(parser, label, binary)

    for pdf in args.pdfs:
        if not pdf.exists():
            parser.error(f"PDF does not exist: {pdf}")
        if not pdf.is_file():
            parser.error(f"PDF is not a file: {pdf}")

    return args


def validate_executable(parser: argparse.ArgumentParser, label: str, path: Path) -> None:
    if not path.exists():
        parser.error(f"{label} does not exist: {path}")
    if not path.is_file():
        parser.error(f"{label} is not a file: {path}")
    if not os.access(path, os.X_OK):
        parser.error(f"{label} is not executable: {path}")


def display_path(path: Path) -> str:
    try:
        return str(path.resolve().relative_to(ROOT))
    except ValueError:
        return str(path.resolve())


def build_variants(args: argparse.Namespace, pdf: Path) -> list[Variant]:
    return [
        Variant(
            "vanilla",
            [str(args.vanilla_binary), "-q", str(pdf), "-"],
        ),
        Variant(
            "ordered-threaded",
            [str(args.candidate_binary), "-q", "-threads", str(args.threads), str(pdf), "-"],
        ),
        Variant(
            "unordered-threaded",
            [str(args.candidate_binary), "-q", "-unordered", "-threads", str(args.threads), str(pdf), "-"],
        ),
    ]


def run_variant(variant: Variant) -> VariantResult:
    completed = subprocess.run(
        variant.command,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    return VariantResult(
        variant=variant,
        returncode=completed.returncode,
        stdout=completed.stdout,
        stderr=completed.stderr,
    )


def sha256_digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def first_difference(left: bytes, right: bytes) -> tuple[int | None, str]:
    limit = min(len(left), len(right))
    for index in range(limit):
        if left[index] != right[index]:
            return index, "different byte"
    if len(left) != len(right):
        return limit, "one output ended early"
    return None, "match"


def escaped_window(data: bytes, offset: int) -> str:
    start = max(0, offset - DIFF_WINDOW_RADIUS)
    end = min(len(data), offset + DIFF_WINDOW_RADIUS)
    return data[start:end].decode("utf-8", "replace").encode("unicode_escape").decode("ascii")


def tokenize_output(data: bytes) -> list[str]:
    return data.decode("utf-8", "replace").split()


def print_variant_result(result: VariantResult) -> None:
    if result.ok:
        tokens = tokenize_output(result.stdout)
        print(
            f"  {result.variant.name}: OK bytes={len(result.stdout)} "
            f"sha256={sha256_digest(result.stdout)} "
            f"tokens={len(tokens)} unique_tokens={len(set(tokens))}"
        )
        return

    stderr = result.stderr.decode("utf-8", "replace").strip()
    if not stderr:
        stderr = "<empty>"
    print(
        f"  {result.variant.name}: FAIL rc={result.returncode} stderr={stderr.encode('unicode_escape').decode('ascii')}"
    )


def compare_exact_pair(left: VariantResult, right: VariantResult) -> tuple[bool, bool]:
    label = f"{left.variant.name} vs {right.variant.name}"
    if not left.ok or not right.ok:
        print(f"  compare exact {label}: SKIP command failure")
        return False, True

    offset, reason = first_difference(left.stdout, right.stdout)
    if offset is None:
        print(f"  compare exact {label}: MATCH")
        return True, False

    print(f"  compare exact {label}: MISMATCH offset={offset} reason={reason}")
    print(f"    left : {escaped_window(left.stdout, offset)}")
    print(f"    right: {escaped_window(right.stdout, offset)}")
    return False, False


def compare_word_bag_pair(left: VariantResult, right: VariantResult, top_diffs: int) -> tuple[bool, bool]:
    label = f"{left.variant.name} vs {right.variant.name}"
    if not left.ok or not right.ok:
        print(f"  compare word-bag {label}: SKIP command failure")
        return False, True

    left_bag = Counter(tokenize_output(left.stdout))
    right_bag = Counter(tokenize_output(right.stdout))
    if left_bag == right_bag:
        print(
            f"  compare word-bag {label}: MATCH total_tokens={sum(left_bag.values())} unique_tokens={len(left_bag)}"
        )
        return True, False

    print(
        f"  compare word-bag {label}: MISMATCH "
        f"left_total_tokens={sum(left_bag.values())} right_total_tokens={sum(right_bag.values())} "
        f"left_unique_tokens={len(left_bag)} right_unique_tokens={len(right_bag)}"
    )
    extra = (right_bag - left_bag).most_common(top_diffs)
    missing = (left_bag - right_bag).most_common(top_diffs)
    print(f"    extra_in_{right.variant.name}: {extra}")
    print(f"    missing_from_{right.variant.name}: {missing}")
    return False, False


def selected_compare_modes(compare: CompareMode) -> tuple[str, ...]:
    if compare == "both":
        return ("exact", "word-bag")
    return (compare,)


def main() -> int:
    args = parse_args()

    pair_checks = 0
    pair_matches = 0
    pair_mismatches = 0
    command_failures = 0

    for pdf in args.pdfs:
        print(f"PDF {display_path(pdf)}")
        results = [run_variant(variant) for variant in build_variants(args, pdf)]
        by_name = {result.variant.name: result for result in results}

        for result in results:
            print_variant_result(result)
            if not result.ok:
                command_failures += 1

        for compare_mode in selected_compare_modes(args.compare):
            for left_name, right_name in (
                ("vanilla", "ordered-threaded"),
                ("vanilla", "unordered-threaded"),
                ("ordered-threaded", "unordered-threaded"),
            ):
                pair_checks += 1
                if compare_mode == "exact":
                    matched, skipped = compare_exact_pair(by_name[left_name], by_name[right_name])
                else:
                    matched, skipped = compare_word_bag_pair(by_name[left_name], by_name[right_name], args.top_diffs)
                if skipped:
                    pair_mismatches += 1
                elif matched:
                    pair_matches += 1
                else:
                    pair_mismatches += 1
        print()

    print(
        "Summary "
        f"pdfs={len(args.pdfs)} "
        f"pair_checks={pair_checks} "
        f"pair_matches={pair_matches} "
        f"pair_failures={pair_mismatches} "
        f"command_failures={command_failures}"
    )

    return 0 if pair_mismatches == 0 and command_failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
