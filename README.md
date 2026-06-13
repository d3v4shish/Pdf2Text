# Faster `pdftotext` Experiments

This repository contains a patched Poppler `26.06.0` source tree plus tooling and benchmark artifacts for faster text-only `pdftotext` extraction.

Current status:

- ordered threaded extraction is substantially faster than vanilla `pdftotext` and matches vanilla output on the checked synthetic corpus
- unordered extraction is faster again, but it is still experimental and does not preserve vanilla output semantics on all checked PDFs

## Usage

To get text from a PDF as fast as possible, use the PGO+LTO unordered auto-threaded build:

```bash
build-pgo-use/utils/pdftotext -q -unordered -threads 0 input.pdf -
```

That is the fastest command measured in this repo. It is also the least compatible mode, because `-unordered` does not preserve vanilla `pdftotext` semantics on all PDFs.

If you need the fast path that still matches vanilla output on the checked synthetic corpus, use the ordered auto-threaded build:

```bash
build-pgo-use/utils/pdftotext -q -threads 0 input.pdf -
```

## Repo Layout

- `poppler-26.06.0/`: vendored patched Poppler source tree
- `tools/`: build helpers, verifiers, and benchmarks
- `profile-corpus/`: committed synthetic benchmark PDFs
- `docs/`: write-up and detailed technical profile
- `profile-results-matrix.csv`: runtime variant benchmark matrix
- `profile-results-build-matrix.csv`: build-flavor benchmark matrix, including LTO and PGO+LTO

## Build

Prerequisites on Ubuntu:

```bash
sudo apt-get install build-essential cmake pkg-config libfreetype-dev libfontconfig1-dev ghostscript
```

Build all local variants:

```bash
./tools/build_variants.sh
```

That script creates these local build directories:

- `build-optimized`
- `build-gprof`
- `build-lto`
- `build-pgo-gen`
- `build-pgo-use`

None of them are intended to be committed.

## Verify

Ordered vs unordered behavior can be checked with:

```bash
./tools/verify_pdftotext_equivalence.py --compare both \
  profile-corpus/simple_text_120p.pdf \
  profile-corpus/columns_80p.pdf
```

The synthetic expectation check used by CI is:

```bash
./tools/check_synthetic_expectations.py
```

Expected result:

- ordered threaded passes exact and word-bag comparison against vanilla
- unordered fails exact comparison on both synthetic PDFs
- unordered passes word-bag on `columns_80p.pdf`
- unordered fails word-bag on `simple_text_120p.pdf`

## Benchmark

Runtime matrix, 5-run mean seconds on the committed synthetic corpus:

| case | vanilla | ordered-1 | ordered-4 | ordered-auto | unordered-1 | unordered-2 | unordered-4 | unordered-auto |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| simple | 0.168450 | 0.120720 | 0.036545 | 0.027057 | 0.044090 | 0.026655 | 0.016219 | 0.013260 |
| columns | 0.113443 | 0.080123 | 0.027246 | 0.022761 | 0.030187 | 0.018725 | 0.012933 | 0.011893 |

Runtime speedups vs vanilla:

| case | vanilla | ordered-1 | ordered-4 | ordered-auto | unordered-1 | unordered-2 | unordered-4 | unordered-auto |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| simple | 1.00x | 1.40x | 4.61x | 6.23x | 3.82x | 6.32x | 10.39x | 12.70x |
| columns | 1.00x | 1.42x | 4.16x | 4.98x | 3.76x | 6.06x | 8.77x | 9.54x |

Build-flavor speedups vs vanilla, 5-run mean seconds from `profile-results-build-matrix.csv`:

Ordered modes:

| case | vanilla | optimized-1 | optimized-4 | optimized-auto | lto-1 | lto-4 | lto-auto | pgo-lto-1 | pgo-lto-4 | pgo-lto-auto |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| simple | 1.00x | 1.46x | 4.67x | 6.22x | 1.47x | 4.69x | 5.80x | 1.48x | 4.74x | 6.29x |
| columns | 1.00x | 1.44x | 4.32x | 5.23x | 1.42x | 4.41x | 5.31x | 1.44x | 4.30x | 5.09x |

Unordered modes:

| case | vanilla | optimized-1 | optimized-2 | optimized-4 | optimized-auto | lto-1 | lto-2 | lto-4 | lto-auto | pgo-lto-1 | pgo-lto-2 | pgo-lto-4 | pgo-lto-auto |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| simple | 1.00x | 3.87x | 6.58x | 10.55x | 12.28x | 3.60x | 6.59x | 10.62x | 11.97x | 3.81x | 6.45x | 10.29x | 13.17x |
| columns | 1.00x | 3.76x | 6.40x | 9.37x | 10.59x | 3.79x | 6.15x | 9.12x | 9.99x | 3.76x | 6.28x | 9.24x | 10.32x |

Fastest measured commands:

- `simple_text_120p.pdf`: `build-pgo-use/utils/pdftotext -q -unordered -threads 0 input.pdf -`
- `columns_80p.pdf`: `build-optimized/utils/pdftotext -q -unordered -threads 0 input.pdf -`

Runtime-mode benchmark matrix for a single local binary:

```bash
./tools/benchmark_pdftotext_matrix.py
```

Build-flavor benchmark matrix, including LTO and PGO+LTO:

```bash
./tools/benchmark_pdftotext_build_matrix.py
```

By default, both scripts benchmark only the committed synthetic corpus. Optional local real-world PDFs can be added explicitly:

```bash
./tools/benchmark_pdftotext_matrix.py \
  --external-pdf mime=/usr/share/doc/shared-mime-info/shared-mime-info-spec.pdf \
  --external-pdf foo2zjs=/usr/share/doc/printer-driver-foo2zjs/manual.pdf
```

## Docs

- [docs/SPEEDING_UP_PDFTOTEXT.md](docs/SPEEDING_UP_PDFTOTEXT.md)
- [docs/TEXT_EXTRACTION_PROFILE.md](docs/TEXT_EXTRACTION_PROFILE.md)

## License

This repo is built on vendored Poppler sources and should be treated as GPL-licensed work. See `NOTICE.md` and the upstream files in `poppler-26.06.0/`:

- `COPYING`
- `COPYING3`
- `AUTHORS`
