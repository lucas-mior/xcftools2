/* Generic support functions for Xcftools
 *
 * This file was written by Henning Makholm <henning@makholm.net>
 * It is hereby in the public domain.
 *
 * In jurisdictions that do not recognise grants of copyright to the
 * public domain: I, the author and (presumably, in those jurisdictions)
 * copyright holder, hereby permit anyone to distribute and use this code,
 * in source code or binary form, with or without modifications. This
 * permission is world-wide and irrevocable.
 *
 * Of course, I will not be liable for any errors or shortcomings in the
 * code, since I give it away without asking any compenstations.
 *
 * If you use or distribute this code, I would appreciate receiving
 * credit for writing it, in whichever way you find proper and customary.
 */

#if !defined(UTILS_C)
#define UTILS_C

#if !defined(TESTING_utils)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_utils 1
  #else
  #define TESTING_utils 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"

char *progname = "$0";
int32 verbose_flag = 0;

typedef struct XcfAllocation {
    _Alignas(max_align_t) int64 size;
} XcfAllocation;

static noreturn void
v_fatal_generic(int32 status, char *format, va_list args, int32 saved_errno) {
    if (format) {
        if (*format == '!') {
            fmt_vdprintf(STDERR_FILENO, format + 1, args);
            fmt_fprintf(stderr, ": %s\n", strerror(saved_errno));
        } else {
            fmt_vdprintf(STDERR_FILENO, format, args);
            fmt_fprintf(stderr, "\n");
        }
    }

    // Preserve XCF-specific exit statuses, including in debug builds.
    exit(status);
}

noreturn void
FatalGeneric(int32 status, char *format, ...) {
    int32 saved_errno = errno;
    va_list args;

    va_start(args, format);
    if (format) {
        fmt_fprintf(stderr, "%s: ", progname);
    }
    v_fatal_generic(status, format, args, saved_errno);
}

noreturn void
FatalUnexpected(char *format, ...) {
    int32 saved_errno = errno;
    va_list args;

    va_start(args, format);
    fmt_fprintf(stderr, "%s: ", progname);
    v_fatal_generic(127, format, args, saved_errno);
}

noreturn void
FatalBadXCF(char *format, ...) {
    int32 saved_errno = errno;
    va_list args;
    char *message = _("Corrupted or malformed XCF file");

    va_start(args, format);
    fmt_fprintf(stderr, "%s: %s:\n ", progname, message);
    v_fatal_generic(125, format, args, saved_errno);
}

void
xcfCheckspace(XcfPtr addr, int32 spaceafter, char *format, ...) {
    if (spaceafter < 0 || xcf_length < (size_t)spaceafter
        || addr > xcf_length - (size_t)spaceafter) {
        int32 saved_errno = errno;
        va_list args;
        char *message = _("Corrupted or truncated XCF file");

        va_start(args, format);
        fmt_fprintf(stderr, "%s: %s\n ", progname, message);
        fmt_fprintf(stderr, "(0x%llX bytes): ", (uint64)xcf_length);
        v_fatal_generic(125, format, args, saved_errno);
    }
    return;
}

noreturn void
FatalUnsupportedXCF(char *format, ...) {
    int32 saved_errno = errno;
    va_list args;
    char *message = _("The image contains features not understood by this "
                      "program:");

    va_start(args, format);
    fmt_fprintf(stderr, "%s: %s\n ", progname, message);
    v_fatal_generic(123, format, args, saved_errno);
}

noreturn void
gpl_blurb(void) {
    fmt_fprintf(stderr, PACKAGE_STRING "\n");
    fmt_fprintf(stderr,
                _("Type \"%s -h\" to get an option summary.\n"), progname);
    exit(1);
}

void *
xcfmalloc(int64 size) {
    XcfAllocation *allocation;
    int64 alloc_size;

    if (!BETWEEN(size, 0, INT64_MAX - SIZEOF(*allocation))) {
        FatalUnexpected(_("Invalid XCF allocation size"));
    }

    alloc_size = size + SIZEOF(*allocation);
    allocation = malloc2(alloc_size);
    allocation->size = alloc_size;
    return allocation + 1;
}

void
xcffree(void *block) {
    XcfAllocation *allocation;

    if (block == NULL) {
        return;
    }

    // XCF strings can point directly into the mapped input buffer.
    if (xcf_file && (uintptr)block >= (uintptr)xcf_file
        && (uintptr)block - (uintptr)xcf_file < xcf_length) {
        return;
    }

    allocation = (XcfAllocation *)block - 1;
    free2(allocation, allocation->size);
    return;
}

FILE *
openout(char *name) {
    FILE *newfile;

    if (strequal(name, "-")) {
        return stdout;
    }

    newfile = fopen(name, "wb");
    if (newfile == NULL) {
        FatalUnexpected(_("!Cannot create file %s"), name);
    }
    return newfile;
}

void
closeout(FILE *f, char *name) {
    if (f == NULL) {
        return;
    }

    if (fflush(f) == 0) {
        errno = 0;
        if (!ferror(f)) {
            if (fclose(f) == 0) {
                return;
            }
        } else if (errno == 0) {
            // Coax a useful errno out of a stream with a failed write.
            if (fputc('\0', f) != EOF && fflush(f) == 0) {
                errno = EIO;
            }
        }
    }
    FatalUnexpected(_("!Error writing file %s"), name);
}

#if TESTING_utils
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    ASSERT_GE(SIZEOF(XcfPtr), 4);
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_utils */

#endif /* UTILS_C */
