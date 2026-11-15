# xcftools2 migration — Step 3: shared-header cleanup

## Changes

- Removed redundant `<inttypes.h>` and the legacy integer typedef / printf-format fallbacks from `src/xcftools.h`. Cbase already provides the standard integer headers and format macros.
- Removed direct `<netinet/in.h>` and `<arpa/inet.h>` includes from the common header. `cbase/libc.h` provides them on Unix. Platforms without these headers use bytewise XCF word decoding.
- Replaced the legacy `__ATTRIBUTE__` compiler-detection wrapper with C11 `noreturn`, `ATTR_PRINTF`, and named `XCF_*` optimization attributes selected with `CC_GCC` / `CC_CLANG`. Adjusted uses in `src/utils.c`, `src/flatten.c`, and `src/pixels.h`.
- Replaced `be64toh`-dependent XCF doubleword decoding with two big-endian 32-bit reads. The new decoding does not require a platform-specific 64-bit endian helper. Retained the Unix `ntohl` 32-bit fast path.
- Adopted `uint32`, `uint64`, and `uint8` where the header could do so without changing the storage types of existing interface members.
- Split `rect` fields into separate declarations to comply with the declaration formatting rule. The fields remain `int64_t`: switching them to cbase `int64` changes their underlying printf format type on this platform and requires a coordinated interface/format migration in a later step.
- Preserved the NLS-specific `<libintl.h>` include and the `strcasecmp` fallback because cbase does not supply those for every target.

## Automated milestones

| Check | Result |
|---|---|
| `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh debug` | Pass, three executables, zero warnings |
| `CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh build` | Pass, three executables, zero warnings |
| `./cbase/csanecheck --root . --clear-source-roots --source-root src --stats` | 582 findings, 38 files scanned |
| Previous Step 2 findings | 587 |
| Net change | **-5 findings** |

No tests, `build.sh check`, suppressions, or checker-rule modifications were used.

## Files changed

- `src/xcftools.h`
- `src/utils.c`
- `src/pixels.h`
- `src/flatten.c`

## Remaining migration

The next planned step is to migrate `pixels.h`, `flatten.h`, and `palette.h` to the cbase-first include order and remove redundant standard-library includes. Wider type and function-signature migrations are deferred to the relevant planned steps.

## Remaining checker findings by rule (top 12)

- `AST-SWITCH-ALIGN`: 97
- `STYLE-INCDEC`: 87
- `API-LIBC-PRINTF`: 63
- `FMT-MULTIPLY`: 62
- `TYPE-STDINT-T`: 49
- `TYPE-CONST-SIGNATURE`: 40
- `SRC-COLUMNS`: 25
- `FMT-ASSIGN-EQ`: 21
- `API-CBASE-ONLY`: 20
- `FMT-COMMA-SPACING`: 16
- `FMT-ARG-ALIGN`: 15
- `PP-SIZEOF`: 13
