/* Generic functions and macros for reading XCF files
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

#if !defined(XCFTOOLS_H)
#define XCFTOOLS_H

#include "cbase.h"
#include "config.h"
#include "enums.h"

// Preserve the XCF application's gettext selection over cbase's defaults.
#undef _
#undef N_

#if defined(HAVE_GETTEXT) && defined(ENABLE_NLS)
#include <libintl.h>
#define _(s) gettext(s)
void nls_init(void);
#else
#define _(s) (s)
#define nls_init() (void)0
#endif
#define N_(s) (s)

// cbase.h provides standard integer types and printf format macros.
typedef uintptr xcfptr_t;

// Preserve the original optimization attributes behind cbase compiler flags.
#if CC_GCC || CC_CLANG
#define XCF_NOINLINE __attribute__((noinline))
#define XCF_PURE __attribute__((pure))
#define XCF_CONST_FN __attribute__((const))
#else
#define XCF_NOINLINE
#define XCF_PURE
#define XCF_CONST_FN
#endif

// cbase/libc.h already provides the POSIX network headers on Unix targets.
// Targets without those headers use the bytewise XCF decoding path below.
#if !defined(HAVE_STRCASECMP)
#define strcasecmp strcmp
#endif

/* Read a single word value from the XCF file */

/* Assemble big-endian words from bytes when platform conversion is absent. */
#define xcfBE(a)                                                               \
  (((uint32)xcf_file[(a)] << 24) + ((uint32)xcf_file[(a) + 1] << 16) +         \
   ((uint32)xcf_file[(a) + 2] << 8) + ((uint32)xcf_file[(a) + 3]))

#if OS_UNIX && CAN_DO_UNALIGNED_WORDS
#define xcfL(a) ntohl(*(uint32 *)(xcf_file + (a)))
#elif OS_UNIX
#define xcfL(a) ((a) & 3 ? xcfBE(a) : ntohl(*(uint32 *)(xcf_file + (a))))
#else
#define xcfL(a) xcfBE(a)
#endif

/* An XCF doubleword is two consecutive big-endian words. */
#define xcfLL(a) (((uint64)xcfL(a) << 32) + xcfL((a) + 4))

/* Simiarly, for pointer values */

#define xcfP(a) (XCF.version >= 11 ? xcfLL(a) : xcfL(a))
#define xcfPsz (XCF.version >= 11 ? 8 : 4)

/* ****************************************************************** */

/* The following are exported from am OS-specific source file;
 * io-unix.c on unixish systems.
 */
void read_or_mmap_xcf(const char *filename, const char *unzipper);
void free_or_close_xcf(void);

/* ****************************************************************** */
/* utils.c */

extern const char *progname;
extern int verboseFlag;

void *xcfmalloc(size_t size);
void xcffree(void *);

noreturn void FatalGeneric(int status, const char *format, ...)
    ATTR_PRINTF(2, 3);
noreturn void FatalUnexpected(const char *format, ...)
    ATTR_PRINTF(1, 2);
noreturn void FatalBadXCF(const char *format, ...)
    ATTR_PRINTF(1, 2);
noreturn void FatalUnsupportedXCF(const char *format, ...)
    ATTR_PRINTF(1, 2);

noreturn void gpl_blurb(void);

FILE *openout(const char *);
void closeout(FILE *, const char *);

struct rect {
    int64_t t;
    int64_t b;
    int64_t l;
    int64_t r;
};

#define isSubrect(A, B)                                                        \
  ((A).l >= (B).l && (A).r <= (B).r && (A).t >= (B).t && (A).b <= (B).b)
#define disjointRects(A, B)                                                    \
  ((A).l >= (B).r || (A).r <= (B).l || (A).t >= (B).b || (A).b <= (B).t)

/* ****************************************************************** */
/* xcf-general.c */

extern uint8 *xcf_file;
extern size_t xcf_length;
extern int use_utf8;

void xcfCheckspace(xcfptr_t addr, int spaceafter, const char *format, ...)
    ATTR_PRINTF(3, 4);
xcfptr_t xcfOffset(xcfptr_t addr, int spaceafter);

int xcfNextprop(xcfptr_t *master, xcfptr_t *body);
const char *xcfString(xcfptr_t ptr, xcfptr_t *after);

/* These are hardcoded in the Gimp sources: */
#define TILE_SHIFT 6
#define TILE_WIDTH (1 << TILE_SHIFT)
#define TILE_HEIGHT (1 << TILE_SHIFT)
/* These definitions of TILE_LEFT and TILE_TOP work correctly for negative
 * numbers, but on the other hand depend on TILE_WIDTH and TILE_HEIGHT
 * being powers of 2. That's okay, because the tile size cannot change
 * anyway.
 */
#define TILE_LEFT(x) ((x) & -TILE_WIDTH)
#define TILE_TOP(y) ((y) & -TILE_HEIGHT)
#define TILE_NUM(x) ((x) >> TILE_SHIFT)

struct tileDimensions {
    struct rect c;
    unsigned width;
    unsigned height;
    unsigned tilesx;
    unsigned tilesy;
    unsigned ntiles;
};
/* computeDimensions assumes that width, height, c.l, and c.t are set */
void computeDimensions(struct tileDimensions *);

struct xcfTiles {
    const struct _convertParams *params;
    xcfptr_t *tileptrs;
    xcfptr_t hierarchy;
};

struct xcfLayer {
    struct tileDimensions dim;
    const char *name;
    GimpLayerModeEffects mode;
    GimpImageType type;
    unsigned int opacity;
    int isVisible;
    int hasMask;
    xcfptr_t propptr;
    struct xcfTiles pixels;
    struct xcfTiles mask;
    int isGroup;
    unsigned pathLength;
    unsigned *path;
};

extern struct xcfImage {
    int version;
    unsigned width;
    unsigned height;
    GimpImageBaseType type;
    GimpPrecision pformat;
    XcfCompressionType compression;
    int numLayers;
    struct xcfLayer *layers;
    xcfptr_t colormapptr;
} XCF;

void getBasicXcfInfo(void);

#endif /* XCFTOOLS_H */
