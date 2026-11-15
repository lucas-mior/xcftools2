# xcftools2 migration — Step 5: shared types and data structures

## Scope

This step applies to the complete Step 4 source tree. It changes the shared
application-owned C types and their dependent declarations, definitions,
callers, and the relevant generated-code input. It does not replace the
external library interfaces or perform unrelated module rewrites.

## Changes

- Added typedef-backed CamelCase struct types: `Rect`, `TileDimensions`,
  `XcfTiles`, `XcfLayer`, `XcfImage`, `Tile`, and `FlattenSpec`.
- Replaced the file-local `struct HSV` with typedef-backed `Hsv`.
- Replaced type aliases: `xcfptr_t` -> `XcfPtr`, `rgba` -> `Rgba`,
  `summary_t` -> `TileSummary`, `refcount_t` -> `TileRefcount`,
  `index_t` -> `PaletteIndex`, `lineCallback` -> `LineCallback`,
  `guesser` -> `ColorGuesser`, `convertParams` -> `ConvertParams`.
- Converted standard fixed-width typedefs in authored sources from
  `int64_t` to `int64`, `uint32_t` to `uint32`, and `uint8_t` to `uint8`.
- Updated fixed-width format strings where cbase's `int64` is backed by
  `long long`; `%lld`/`%+lld` now match the actual argument types.
- Replaced `unsigned` with `uint32` in several shared XCF dimensions,
  tile counts, paths, opacity, and pixel count declarations, preserving
  representation and unsigned behavior. The rest of the signed-boundary
  conversion belongs to the per-module steps.
- Updated `mktablec.pl` to generate `Rgba` and cbase byte aliases; updated
  `build.sh`'s generated-table guard and `options.i` for `Rgba`.
  The generated `src/table.c` is included for a consistent source snapshot;
  `build.sh` will regenerate it normally.
- No non-migration changes to cbase or checker suppressions.

## Automated milestone results

| Verification | Result |
|---|---|
| Debug: `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh debug` | Pass: 3 executables, zero warnings |
| Optimized: `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh build` | Pass: 3 executables, zero warnings |
| Optimized precomputed config: `PRECOMPUTED_SCALETABLE=1` with identical compiler flags | Pass: 3 executables, zero warnings (independent copy of tree) |
| Standalone `./cbase/csanecheck --root . --clear-source-roots --source-root src --stats` | 529 findings in 38 files |
| Previous Step 4 count | 567 |
| Net change | **38 fewer findings** |

This step did not run tests or `build.sh check`.

## Remaining issues and follow-up

- The `TYPE-STDINT-T` category decreased from 44 to zero.
- Six `TYPE-CONST-SIGNATURE` findings newly appear because the
  decoder-parameter type's constness is now explicit instead of embedded
  in the former typedef. These will be resolved with the decoder API migration
  rather than silently dropping read-only properties during this type pass.
- `XcfPtr` deliberately retains `uintptr` representation and the image's
  externally decoded dimensions remain unsigned. Signed boundary conversions
  require explicit validation at the XCF reader and external-API boundary.
- Existing warnings in other categories remain for subsequent steps.

## Changed files

- `build.sh`
- `mktablec.pl`
- `options.i`
- `src/flatspec.c`
- `src/flatten.c`
- `src/flatten.h`
- `src/palette.c`
- `src/palette.h`
- `src/pixels.c`
- `src/pixels.h`
- `src/scaletab.c`
- `src/table.c`
- `src/utils.c`
- `src/xcf-general.c`
- `src/xcf2png.c`
- `src/xcf2pnm.c`
- `src/xcfinfo.c`
- `src/xcftools.h`
