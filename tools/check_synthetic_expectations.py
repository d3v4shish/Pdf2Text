#!/usr/bin/env python3
from __future__ import annotations

import subprocess
import sys
from collections import Counter
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
VANILLA = Path("/usr/bin/pdftotext")
CANDIDATE = ROOT / "build-optimized" / "utils" / "pdftotext"
CASES = [
    ("simple", ROOT / "profile-corpus" / "simple_text_120p.pdf", False),
    ("columns", ROOT / "profile-corpus" / "columns_80p.pdf", True),
]


def run_command(command: list[str]) -> bytes:
    completed = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    if completed.returncode != 0:
        stderr = completed.stderr.decode("utf-8", "replace").strip() or "<empty>"
        raise RuntimeError(f"command failed: {' '.join(command)} stderr={stderr}")
    return completed.stdout


def word_bag(data: bytes) -> Counter[str]:
    return Counter(data.decode("utf-8", "replace").split())


def main() -> int:
    failures: list[str] = []

    for label, pdf, unordered_word_bag_should_match in CASES:
        vanilla = run_command([str(VANILLA), "-q", str(pdf), "-"])
        ordered = run_command([str(CANDIDATE), "-q", "-threads", "4", str(pdf), "-"])
        unordered = run_command([str(CANDIDATE), "-q", "-unordered", "-threads", "4", str(pdf), "-"])

        if ordered != vanilla:
            failures.append(f"{label}: ordered exact mismatch vs vanilla")
        if word_bag(ordered) != word_bag(vanilla):
            failures.append(f"{label}: ordered word-bag mismatch vs vanilla")
        if unordered == vanilla:
            failures.append(f"{label}: unordered unexpectedly matched vanilla exactly")

        unordered_matches = word_bag(unordered) == word_bag(vanilla)
        if unordered_matches != unordered_word_bag_should_match:
            expectation = "match" if unordered_word_bag_should_match else "mismatch"
            failures.append(f"{label}: unordered word-bag expected {expectation}")

    if failures:
        for failure in failures:
            print(f"FAIL {failure}")
        return 1

    print("synthetic expectations satisfied")
    return 0


if __name__ == "__main__":
    sys.exit(main())
