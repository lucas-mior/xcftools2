# Step 8 — `io-unix.c` cbase migration

Base: Step 7, 440 standalone `csanecheck` findings.

## Modified files

- `src/io-unix.c`: include `cbase.h` first; remove redundant libc/POSIX headers; use `strequal`, `strlen32`, and `fmt_fprintf`; replace heap `malloc`/`realloc`/`free` with tracked `malloc2`/`realloc2`/`free2`. Track allocation capacity separately from XCF bytes read so the allocation is freed with its correct size. Preserve mmap ownership, file-descriptor handling, subprocess exit codes, and stream closure. Fix bracing and assignment wrapping.
- `src/xcftools.h`: match the I/O entry point's cbase-compatible, non-const signature.
- `src/xcfinfo.c`, `src/xcf2pnm.c`, `src/xcf2png.c`: adjust the calling variables to the corresponding non-const signature.

## Automated milestone

| Criterion | Result |
| --- | --- |
| Clang debug compilation (`-Wall -Wextra -Werror`) | passed, 3 executables, no warnings |
| Clang optimized compilation (`-Wall -Wextra -Werror`) | passed, 3 executables, no warnings |
| Standalone `cbase/csanecheck` on entire `src/` | 426 findings |
| Prior Step 7 findings | 440 |
| Net reduction | 14 findings |
| `src/io-unix.c` findings | 0 |

Commands executed:

```sh
CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh debug
CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh build
./cbase/csanecheck --root . --clear-source-roots --source-root src --stats
```

No tests and no `build.sh check` were run. No checker suppressions were introduced. Executable compilation and checker diagnostics alone do not establish functional equivalence; runtime testing is deferred.
