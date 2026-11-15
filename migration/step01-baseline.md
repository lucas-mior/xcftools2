# xcftools2 migration — Step 1: Clang and csanecheck baselines

## Scope

- Input: `xcftools2.zip`, with the preceding formatting-only patch applied.
- Clang: 17.0.0, C11, Debug mode (`-g3 -Og`).
- Compilation: `CC=clang ./build.sh debug` and `CC=clang CFLAGS="-Wall -Wextra" ./build.sh debug`.
- Checker: `./cbase/csanecheck --root . --clear-source-roots --source-root src --stats`.
- No tests and no `build.sh check` were run.
- No `csanecheck.conf` exceptions or suppressions were added.

## Milestone

| Criterion | Before Step 1 changes | After Step 1 changes |
|---|---:|---:|
| Clang builds successful (`xcfinfo`, `xcf2pnm`, `xcf2png`) | 3 / 3 | 3 / 3 |
| Default Clang warnings | 0 | 0 |
| `-Wall -Wextra` warnings across the 3 compiler invocations | 52 | 0 |
| `csanecheck` violations | 597 | 588 |
| `csanecheck` files scanned | 38 | 38 |

The compiler-warning total counts repeated diagnostics from common source files compiled separately into different executables.

## Initial stricter Clang warnings

| Warning category | Occurrences |
|---|---:|
| `-Wsign-compare` | 46 |
| `-Wunused-parameter` | 4 |
| `-Wunused-label` | 2 |

| Originating file | Occurrences |
|---|---:|
| `pixels.c` | 18 |
| `flatspec.c` | 14 |
| `options.i` | 10 |
| `xcf-general.c` | 3 |
| `utils.c` | 3 |
| `flatten.c` | 2 |
| `xcf2png.c` | 2 |

## `csanecheck` findings by rule

| Rule | Initial | After Step 1 | Delta |
|---|---:|---:|---:|
| `AST-SWITCH-ALIGN` | 97 | 97 | +0 |
| `STYLE-INCDEC` | 96 | 87 | -9 |
| `API-LIBC-PRINTF` | 63 | 63 | +0 |
| `FMT-MULTIPLY` | 62 | 62 | +0 |
| `TYPE-STDINT-T` | 49 | 49 | +0 |
| `TYPE-CONST-SIGNATURE` | 45 | 45 | +0 |
| `SRC-COLUMNS` | 25 | 25 | +0 |
| `FMT-ASSIGN-EQ` | 21 | 21 | +0 |
| `API-CBASE-ONLY` | 20 | 20 | +0 |
| `FMT-COMMA-SPACING` | 16 | 16 | +0 |
| `FMT-ARG-ALIGN` | 15 | 15 | +0 |
| `PP-SIZEOF` | 13 | 13 | +0 |
| `STYLE-STRCMP` | 11 | 11 | +0 |
| `AST-BRACES` | 10 | 10 | +0 |
| `FMT-FORMAT-LINE` | 9 | 9 | +0 |
| `TYPE-ENUM-TYPEDEF` | 7 | 7 | +0 |
| `AST-DECL-ONE` | 6 | 6 | +0 |
| `STYLE-BITWISE-NONZERO` | 5 | 5 | +0 |
| `STYLE-MANUAL-2D-INDEX` | 4 | 4 | +0 |
| `STYLE-STATIC-ONCE` | 4 | 4 | +0 |
| `FMT-CALL-FIRST` | 3 | 3 | +0 |
| `SRC-COMMENT-RATIO` | 3 | 3 | +0 |
| `FMT-ARITH-ALIGN` | 2 | 2 | +0 |
| `FMT-BINARY-SPACING` | 2 | 2 | +0 |
| `FMT-IF-COMPARATOR-WRAP` | 2 | 2 | +0 |
| `STYLE-POINTER-NOT` | 2 | 2 | +0 |
| `AST-ARTIFICIAL-BLOCK` | 1 | 1 | +0 |
| `FMT-ASSIGN-SPACING` | 1 | 1 | +0 |
| `FMT-CALL-SPACING` | 1 | 1 | +0 |
| `FMT-TRAILING-COMMA` | 1 | 1 | +0 |
| `PP-DEFINED` | 1 | 1 | +0 |

**Total:** 597 → 588 (9 fewer findings).

## `csanecheck` findings by file

| `src/` file | Initial | After Step 1 | Delta |
|---|---:|---:|---:|
| `enums.c` | 127 | 127 | +0 |
| `flatten.c` | 98 | 98 | +0 |
| `pixels.c` | 91 | 91 | +0 |
| `xcf-general.c` | 45 | 45 | +0 |
| `xcf2png.c` | 37 | 37 | +0 |
| `enums.h` | 32 | 32 | +0 |
| `xcf2pnm.c` | 30 | 30 | +0 |
| `flatspec.c` | 29 | 20 | -9 |
| `utils.c` | 28 | 28 | +0 |
| `palette.c` | 16 | 16 | +0 |
| `xcfinfo.c` | 16 | 16 | +0 |
| `xcftools.h` | 15 | 15 | +0 |
| `io-unix.c` | 12 | 12 | +0 |
| `pixels.h` | 8 | 8 | +0 |
| `scaletab.c` | 6 | 6 | +0 |
| `flatten.h` | 4 | 4 | +0 |
| `palette.h` | 2 | 2 | +0 |
| `table.c` | 1 | 1 | +0 |

## Changes made in this step

- Align signed and unsigned comparisons in XCF offsets, byte counts, tile geometry, layer indices, and palette indices.
- Mark unused callback parameters explicitly to preserve callback signatures.
- Guard the option-parser NLS-only label and fix option-argument length comparisons, including rejecting unparsed/empty numeric arguments.
- Replace straightforward increment expressions in `flatspec.c` with `+= 1` as required by `c-format.md`.
- No changes to the cbase integration or wider API migration; those are scheduled for later steps.

## Follow-up

Step 2 is ready: integrate `cbase/cbase.c` into each executable and introduce `#include "cbase.h"` into `xcftools.h`, retaining a zero-warning Clang build and reducing the checker count from 588.
