# xcftools2 migration — Step 2: cbase integration

## Scope

- Base: Step 1 source tree (previous formatting changes and Step 1 archive applied).
- Added the cbase include directory and linked `cbase/cbase.c` once into each of the three executables.
- Introduced `#include "cbase.h"` as the first include of the shared `xcftools.h` header.
- Matched cbase's standalone C implementation with `-DTESTING_cbase=0` to prevent a second `main` in application builds.
- Linked `-lm` after application libraries for cbase's math functions.
- Scoped cbase's Clang `-Weverything` behavior to its default mode, with a `CBASE_HOST_WARNINGS` escape hatch for the host application. Unsupported Clang warning groups are guarded with `__has_warning`.
- Resolved gettext macro collisions without changing XCF's translation selection, eliminated redundant `<stddef.h>` and `<stdio.h>` includes, adopted cbase's `uintptr` alias for the pointer type, and fixed legacy `noreturn` attributes.
- Changed the allocator null check in `utils.c` to `ptr == NULL`, fixing one reported style violation.

## Milestones

| Command/check | Result |
|---|---|
| `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh debug` | All three executables compiled, 0 Clang warnings |
| `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh build` | All three executables compiled, 0 Clang warnings |
| `./cbase/csanecheck --root . --clear-source-roots --source-root src --stats` | 587 findings across 38 scanned files |

The checker count decreased **588 → 587** compared with Step 1. No checker suppressions or exception entries were added.

## Changed files

- `build.sh`
- `cbase/warnings.h`
- `src/xcftools.h`
- `src/utils.c`

`cbase/cbase.c` is unchanged; it is now compiled via `build.sh`.

## Constraints

- Neither tests nor `build.sh check` were run.
- `cbase/csanecheck` was invoked as a standalone executable for the milestone.
- Full libc include removal and broader API migration remain for Steps 3–4 onward.
