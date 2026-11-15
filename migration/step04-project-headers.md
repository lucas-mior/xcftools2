# xcftools2 migration — Step 4: project header integration

## Scope

The starting point is the complete Step 3 working tree, including Steps 1–3.
Only the following files differ in this step:

- `src/pixels.h`
- `src/flatten.h`
- `src/palette.h`
- `src/pixels.c` (matching signature)
- `src/flatten.c` (matching call-chain signature)
- `src/flatspec.c` (matching signatures)

## Changes

- Made `#include "cbase.h"` the first include in each of the three project headers.
- Placed `#include "xcftools.h"` immediately after `cbase.h` in all three; moved the `pixels.h` dependency after the common project header in `flatten.h` and `palette.h`.
- Replaced the remaining `_t` fixed-width aliases in these headers with cbase `uint32`, `uint8`, and `int8`, retaining API-compatible storage types.
- Replaced `assert` with the cbase `ASSERT` macro in tile compatibility/invalidation macros.
- Corrected the `pixels.h` trailing include-guard comment from `FLATTEN_H` to `PIXELS_H`.
- Removed unsupported `const` qualifications from the three public function declarations and updated their matching implementations / recursive caller signature without changing parameters' use.
- Corrected the `TILE_WIDTH*TILE_HEIGHT` array-declaration multiplication formatting.
- Kept the historical public-domain notices intact and did not modify generators or change build flags.

## Automated milestones

| Check | Result |
|---|---|
| `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh debug` | Passed, 3 executables, zero warnings |
| `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh build` | Passed, 3 executables, zero warnings |
| `./cbase/csanecheck --root . --clear-source-roots --source-root src --stats` | 567 findings, 38 files scanned |
| Step 3 checker findings | 582 |
| Net improvement | **15 fewer findings** |

No tests, `build.sh check`, or manual verification were run. No checker suppressions or rule modifications were added.

## Residual header findings, intentionally deferred

- `flatten.h`: `TYPE-ENUM-TYPEDEF` and `FMT-CALL-SPACING` both flag the valid C function-pointer declaration `typedef enum out_color_mode (*guesser)(struct FlattenSpec *, rgba **);`. Function-pointer typedefs are permitted by `cbase/c-guidelines.md`; these appear to be analyzer misclassifications. No exception was introduced in this step.
- `palette.h`: `SRC-COMMENT-RATIO` flags 31/44 nonblank lines, mostly the original multi-line public-domain dedication and detailed API contract comments. Left the original legal text intact; address this with the cross-cutting comment-density work, without silently removing the author's grant.

Other interface naming and type migrations, including legacy application structs and typedefs, are assigned to Steps 5 and 6.
