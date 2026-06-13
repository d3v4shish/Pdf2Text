# Poppler `pdftotext` Text Extraction Profile

## Source And Build

- Source: Poppler `26.06.0`
- Default local optimized binary: `build-optimized/utils/pdftotext`
- System comparison binary: `/usr/bin/pdftotext`
- Default published corpus: synthetic PDFs in `profile-corpus/`
- Function-level profiling build: `build-gprof`

## Corpus

Committed synthetic corpus:

- `profile-corpus/simple_text_120p.pdf`
- `profile-corpus/columns_80p.pdf`
- `profile-corpus/simple_text_1000p.pdf`
- `profile-corpus/columns_800p.pdf`

Optional local experiments used during development:

- `/usr/share/doc/shared-mime-info/shared-mime-info-spec.pdf`
- `/usr/share/doc/printer-driver-foo2zjs/manual.pdf`

## Main Implementation Changes

1. Single-pass XML escaping and reused buffers in bbox-oriented output.
2. `pdftotext`-only fast extraction mode inside `TextOutputDev`.
3. ASCII fast paths for UTF-8 output in plain, raw, layout, bbox, and TSV modes.
4. Text-only image skip path in `Gfx.cc`.
5. Page-level multithreading via `-threads`.
6. `-unordered` direct `OutputDev` path for pure text dumping without layout reconstruction.

## Correctness Results

Synthetic corpus:

| case | ordered exact vs vanilla | ordered word-bag vs vanilla | unordered exact vs vanilla | unordered word-bag vs vanilla |
| --- | --- | --- | --- | --- |
| `simple_text_120p.pdf` | pass | pass | fail | fail |
| `columns_80p.pdf` | pass | pass | fail | pass |

Development-time local manual checks:

| case | ordered exact vs vanilla | unordered exact vs vanilla | unordered word-bag vs vanilla |
| --- | --- | --- | --- |
| `shared-mime-info-spec.pdf` | pass | fail | fail |
| `foo2zjs/manual.pdf` | pass | fail | fail |

## Runtime Matrix

Published in `profile-results-matrix.csv`.

| case | vanilla | ordered-1 | ordered-4 | ordered-auto | unordered-1 | unordered-2 | unordered-4 | unordered-auto |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| simple | 0.168450 | 0.120720 | 0.036545 | 0.027057 | 0.044090 | 0.026655 | 0.016219 | 0.013260 |
| columns | 0.113443 | 0.080123 | 0.027246 | 0.022761 | 0.030187 | 0.018725 | 0.012933 | 0.011893 |

## Build-Flavor Matrix

Published in `profile-results-build-matrix.csv`.

The compared build flavors are:

- `optimized`
- `lto`
- `pgo-lto`

Each flavor is benchmarked in ordered and unordered modes on the committed synthetic corpus.

| case | vanilla | optimized-ordered-auto | lto-ordered-auto | pgo-lto-ordered-auto | optimized-unordered-auto | lto-unordered-auto | pgo-lto-unordered-auto |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| simple | 0.169696 | 0.027276 | 0.029263 | 0.026981 | 0.013822 | 0.014171 | 0.012886 |
| columns | 0.114232 | 0.021860 | 0.021522 | 0.022426 | 0.010791 | 0.011431 | 0.011073 |

Observed behavior:

- compiler-flavor gains are modest compared with the algorithmic and threading changes
- `simple_text_120p.pdf` favored `pgo-lto` in auto-threaded unordered mode
- `columns_80p.pdf` favored the plain optimized build in auto-threaded unordered mode
- ordered auto mode was within a few percent across optimized, LTO, and PGO+LTO

## Current Hotspots

For the unordered path, the main remaining hotspots are:

| function | flat time |
| --- | ---: |
| `Gfx::doShowText` | 29.03% |
| `Gfx8BitFont::getNextChar` | 16.13% |
| `Lexer::getObj` | 12.90% |
| `Lexer::Lexer` | 9.68% |
| `GfxState::textShiftWithUserCoords` | 9.68% |
| `appendMappedText` | 6.45% |
| `FlateStream::getChar` | 6.45% |

## Practical Takeaway

- Ordered threaded extraction is the safe speedup path.
- Unordered extraction is the maximum-throughput path, but it still needs correctness work.
- LTO and PGO+LTO are useful to measure and publish, but they are secondary to the algorithmic and threading wins.
