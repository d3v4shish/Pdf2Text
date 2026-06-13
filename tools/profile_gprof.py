#!/usr/bin/env python3
from __future__ import annotations

import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / "build-gprof" / "utils" / "pdftotext"
OUT = ROOT / "profile-gprof"


CASES = [
    ("simple-default", ROOT / "profile-corpus" / "simple_text_1000p.pdf", []),
    ("simple-raw", ROOT / "profile-corpus" / "simple_text_1000p.pdf", ["-raw"]),
    ("columns-layout", ROOT / "profile-corpus" / "columns_800p.pdf", ["-layout"]),
    ("columns-bbox", ROOT / "profile-corpus" / "columns_800p.pdf", ["-bbox"]),
]


def main() -> None:
    OUT.mkdir(exist_ok=True)
    gmon = OUT / "gmon.out"
    if gmon.exists():
        gmon.unlink()
    for name, pdf, options in CASES:
        subprocess.run(
            [str(BINARY), "-q", *options, str(pdf), "/dev/null"],
            cwd=OUT,
            check=True,
        )
        case_gmon = OUT / f"{name}.gmon.out"
        if case_gmon.exists():
            case_gmon.unlink()
        gmon.rename(case_gmon)
        report = OUT / f"{name}.txt"
        with report.open("w", encoding="utf-8") as f:
            subprocess.run(["gprof", str(BINARY), str(case_gmon)], stdout=f, check=True)
        print(report)


if __name__ == "__main__":
    main()
