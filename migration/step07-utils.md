# Step 7 — Utility and allocation wrapper migration

Base: Step 6 (`xcftools2-step06`). This is an incremental change; apply this
archive on top of Steps 1–6. The 3 modified source/header files are listed below.

## Source changes

- `src/utils.c`: put `cbase.h` before the shared header and remove redundant
  libc includes. Use cbase `fmt_vdprintf` and `fmt_fprintf` in the existing
  fatal-error and user-help flows, and `strequal` for the output filename check.
- Preserve the program-specific fatal statuses 20, 21, 22, 100–103, 123,
  125, 126, and 127. In particular, continue to use `exit(status)` in the
  existing fatal wrappers: `cbase/fatal` raises SIGILL in debug builds, and
  using it here would change the CLI's documented exit status behavior.
  Capture `errno` at wrapper entry before producing diagnostic prefixes.
- Reimplement `xcfmalloc` using `malloc2` and `xcffree` using `free2`. A
  max-aligned allocation prefix records the total byte allocation, so the
  original one-argument `xcffree` interface remains correct pending the
  planned call-site-by-call-site conversion in subsequent steps. The mapped
  XCF buffer remains non-owning, and `xcffree` still ignores its interior
  pointers. Use integer-address bounds rather than undefined relational
  comparisons between unrelated C objects. Guard the allocation size.
- `src/xcftools.h`: match the updated `char *` format parameter types,
  `int32` status/flag types, `int64` allocation size, and output file
  declarations.
- `src/flatten.h`: change output filename fields to `char *` to match the
  shared utility signatures and their current `optarg` assignments.

## Automated milestone

| Criterion | Result |
| --- | --- |
| Clang debug build (`-Wall -Wextra -Werror`) | passed, 3 executables, no warnings |
| Clang optimized build (`-Wall -Wextra -Werror`) | passed, 3 executables, no warnings |
| Standalone `cbase/csanecheck` scanning `src/` | 440 findings in 38 files |
| Prior Step 6 findings | 470 |
| Net reduction | 30 (6.4%) |
| `utils.c` checker findings | 27 -> 0 |

Commands used:

```sh
CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh debug
CC=clang CFLAGS='-Wall -Wextra -Werror' ./build.sh build
./cbase/csanecheck --root . --clear-source-roots --source-root src --stats
```

No tests or `build.sh check` were executed. No new checker suppressions were
introduced. Remaining issues in other source files are outside Step 7.
