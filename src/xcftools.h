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
typedef uintptr XcfPtr;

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
void read_or_mmap_xcf(char *filename, char *unzipper);
void free_or_close_xcf(void);

/* ****************************************************************** */
/* utils.c */

extern char *progname;
extern int32 verbose_flag;

void *xcfmalloc(int64 size);
void xcffree(void *);

noreturn void FatalGeneric(int32 status, char *format, ...)
    ATTR_PRINTF(2, 3);
noreturn void FatalUnexpected(char *format, ...)
    ATTR_PRINTF(1, 2);
noreturn void FatalBadXCF(char *format, ...)
    ATTR_PRINTF(1, 2);
noreturn void FatalUnsupportedXCF(char *format, ...)
    ATTR_PRINTF(1, 2);

noreturn void gpl_blurb(void);

FILE *openout(char *);
void closeout(FILE *, char *);

typedef struct Rect {
    int64 t;
    int64 b;
    int64 l;
    int64 r;
} Rect;

#define isSubrect(A, B)                                                        \
  ((A).l >= (B).l && (A).r <= (B).r && (A).t >= (B).t && (A).b <= (B).b)
#define disjointRects(A, B)                                                    \
  ((A).l >= (B).r || (A).r <= (B).l || (A).t >= (B).b || (A).b <= (B).t)

/* ****************************************************************** */
/* xcf-general.c */

extern uint8 *xcf_file;
extern size_t xcf_length;
extern int use_utf8;

void xcfCheckspace(XcfPtr addr, int32 spaceafter, char *format, ...)
    ATTR_PRINTF(3, 4);
XcfPtr xcf_offset(XcfPtr addr, int spaceafter);

int xcf_next_prop(XcfPtr *master, XcfPtr *body);
char *xcf_string(XcfPtr ptr, XcfPtr *after);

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

typedef struct TileDimensions {
    Rect c;
    uint32 width;
    uint32 height;
    uint32 tilesx;
    uint32 tilesy;
    uint32 ntiles;
} TileDimensions;
/* computeDimensions assumes that width, height, c.l, and c.t are set */
void computeDimensions(TileDimensions *);

typedef struct ConvertParams ConvertParams;

typedef struct XcfTiles {
    ConvertParams *params;
    XcfPtr *tileptrs;
    XcfPtr hierarchy;
} XcfTiles;

typedef struct XcfEffect {
    struct XcfEffect *next;
    char *name;
    char *operation;
    char *version;
    bool visible;
    uint32 mode;
    uint32 composite_mode;
    uint32 region;
    double opacity;
    double x;
    double y;
    double radius;
    double grow_radius;
    double shadow_opacity;
    int32 grow_shape;
    double color[4];
    TileDimensions mask_dim;
    XcfTiles mask;
    double mask_opacity;
    Rect bounds;
    Rect cache_bounds;
    float *alpha;
} XcfEffect;

typedef struct XcfLayer {
    TileDimensions dim;
    const char *name;
    enum GimpLayerModeEffects mode;
    enum GimpImageType type;
    uint32 opacity;
    int isVisible;
    int hasMask;
    XcfPtr propptr;
    XcfTiles pixels;
    XcfTiles mask;
    int isGroup;
    uint32 pathLength;
    uint32 *path;
    XcfEffect *effects;
    Rect render_bounds;
} XcfLayer;

typedef struct XcfImage {
    int version;
    uint32 width;
    uint32 height;
    enum GimpImageBaseType type;
    enum GimpPrecision pformat;
    enum XcfCompressionType compression;
    int numLayers;
    XcfLayer *layers;
    XcfPtr colormapptr;
} XcfImage;

extern XcfImage XCF;

// GIMP 3.0 filter properties are absent from the bundled legacy enum.
#define PROP_FLOAT_OPACITY 33
#define PROP_COMPOSITE_MODE 35
#define PROP_FILTER_REGION 44
#define PROP_FILTER_ARGUMENT 45

// Modern XCF modes are distinct from the obsolete GIMP layer-mode enum.
#define XCF_MODERN_MODE_OFFSET 1024

enum GimpLayerModeEffects xcf_decode_layer_mode(uint32 value, int version);
char *xcf_layer_mode_name(enum GimpLayerModeEffects mode);

void getBasicXcfInfo(void);

#endif /* XCFTOOLS_H */
