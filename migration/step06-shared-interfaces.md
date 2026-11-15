# Step 6 — Shared interface normalization

Applied on top of Step 5. This is an incremental migration, not a claim that
all naming, signature, and macro rules are already satisfied.

## Changes

- Renamed internal functions and shared variables from legacy mixed-case names
  to snake_case. Updated matching definitions, declarations, and call sites,
  including the option-parser source (`options.i`).
- The migrated names include init_layer, init_colormap, degray_pixel,
  new_tile, fork_tile, free_tile, tile_summary, fill_tile, apply_mask,
  flatten_all, xcf_string, xcf_offset, xcf_next_prop,
  last_layer_spec, verbose_flag, palette_size, and colormap_length.
- Changed 59 classic `for`-loop postfix increments to `+= 1`, as required
  by cbase guidelines; none of these increments are value-used expressions.
- Left the broad legacy macro names and the remaining incompatible signatures
  for later coordinated work. No new checker suppressions.

## Automated acceptance

- `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh debug`: pass, all 3 executables, zero warnings.
- `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh build`: pass, all 3 executables, zero warnings.
- `./cbase/csanecheck --root . --clear-source-roots --source-root src --stats`: 470 findings across 38 files.
- Previous count: 529; net reduction: 59.

No tests or `build.sh check` were run. RAR packaging utility unavailable.

## Remaining work

Remaining findings include 97 AST-SWITCH-ALIGN, 63 API-LIBC-PRINTF,
62 FMT-MULTIPLY, 39 TYPE-CONST-SIGNATURE and 28 STYLE-INCDEC.
Other shared macros and long legacy function names remain for follow-up
refactoring so that expression wrapping can be handled with the renames.

## Modified files

- `src/flatspec.c`
- `src/flatten.c`
- `src/flatten.h`
- `src/palette.c`
- `src/palette.h`
- `src/pixels.c`
- `src/pixels.h`
- `src/scaletab.c`
- `src/utils.c`
- `src/xcf-general.c`
- `src/xcf2png.c`
- `src/xcf2pnm.c`
- `src/xcfinfo.c`
- `src/xcftools.h`
- `options.i`
