#!/usr/bin/env python3
from __future__ import annotations

import argparse
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "profile-corpus"


def ps_escape(text: str) -> str:
    return text.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")


def write_simple_text(ps_path: Path, pages: int, lines_per_page: int) -> None:
    with ps_path.open("w", encoding="ascii") as f:
        f.write("%!PS-Adobe-3.0\n")
        f.write("%%Pages: {}\n".format(pages))
        f.write("/Helvetica findfont 9 scalefont setfont\n")
        for page in range(1, pages + 1):
            f.write("%%Page: {} {}\n".format(page, page))
            y = 780
            for line in range(lines_per_page):
                text = (
                    "Page {:03d} line {:03d}: "
                    "The quick brown fox jumps over the lazy dog. "
                    "Invoices, receipts, dates, names, totals, and addresses. "
                    "0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                ).format(page, line + 1)
                f.write("50 {} moveto ({}) show\n".format(y, ps_escape(text)))
                y -= 10
            f.write("showpage\n")
        f.write("%%EOF\n")


def write_columns(ps_path: Path, pages: int, rows_per_col: int) -> None:
    with ps_path.open("w", encoding="ascii") as f:
        f.write("%!PS-Adobe-3.0\n")
        f.write("%%Pages: {}\n".format(pages))
        f.write("/Helvetica findfont 8 scalefont setfont\n")
        for page in range(1, pages + 1):
            f.write("%%Page: {} {}\n".format(page, page))
            for col, x in enumerate((45, 220, 395), start=1):
                y = 780
                for row in range(rows_per_col):
                    text = (
                        "P{:03d} C{} R{:03d} "
                        "SKU-{:05d} qty {:02d} price {:04d}.{:02d}"
                    ).format(
                        page,
                        col,
                        row + 1,
                        page * 1000 + col * 100 + row,
                        (row % 19) + 1,
                        10 + row % 900,
                        (row * 7) % 100,
                    )
                    f.write("{} {} moveto ({}) show\n".format(x, y, ps_escape(text)))
                    y -= 10
            f.write("showpage\n")
        f.write("%%EOF\n")


def ps_to_pdf(ps_path: Path) -> None:
    pdf_path = ps_path.with_suffix(".pdf")
    subprocess.run(
        ["ps2pdf", "-dCompatibilityLevel=1.7", str(ps_path), str(pdf_path)],
        check=True,
    )


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--keep-ps", action="store_true", help="keep intermediate PostScript files")
    args = parser.parse_args()

    OUT.mkdir(exist_ok=True)
    simple = OUT / "simple_text_120p.ps"
    columns = OUT / "columns_80p.ps"
    simple_large = OUT / "simple_text_1000p.ps"
    columns_large = OUT / "columns_800p.ps"
    write_simple_text(simple, pages=120, lines_per_page=72)
    write_columns(columns, pages=80, rows_per_col=72)
    write_simple_text(simple_large, pages=1000, lines_per_page=72)
    write_columns(columns_large, pages=800, rows_per_col=72)
    ps_to_pdf(simple)
    ps_to_pdf(columns)
    ps_to_pdf(simple_large)
    ps_to_pdf(columns_large)
    if not args.keep_ps:
        simple.unlink(missing_ok=True)
        columns.unlink(missing_ok=True)
        simple_large.unlink(missing_ok=True)
        columns_large.unlink(missing_ok=True)
    print(simple.with_suffix(".pdf"))
    print(columns.with_suffix(".pdf"))
    print(simple_large.with_suffix(".pdf"))
    print(columns_large.with_suffix(".pdf"))


if __name__ == "__main__":
    main()
