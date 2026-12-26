/* Pixel and tile functions for xcftools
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

#if !defined(PIXELS_H)
#define PIXELS_H

#include "cbase.h"
#include "xcftools.h"

/* MACROS FOR INTERNAL PIXEL ORDERING HERE */
/*=========================================*/
/* In principle the internal representation of pixels may change.
 * - this was supposed to allow an optimization where a layer could
 * be represented as a pointer into the mmapped xcf file, if
 * alignment, bpp, and endianness agreed (the point was that the
 * pixel representation had to agree with the endianness).
 *
 * However, it turns out that the current Gimp _always_ saves images
 * with RLE encoding of tiles, so such an effort would be in vain.
 *
 * Just for modularity, nevertheless try to isolate knowledge of
 * the RGBA-to-machine-word packing in this section of the
 * header file. Define new macros if necessary.
 *
 * Given that we don't have to agree with the uncompressed
 * RLE format, we choose to have the alpha in the _least_
 * significant byte on all archs - it is tested and used more
 * often than the visible channels.
 */
typedef uint32 Rgba;

#define ALPHA_SHIFT 0
#define RED_SHIFT 8
#define GREEN_SHIFT 16
#define BLUE_SHIFT 24

#define ALPHA(value) ((uint8)(value))
#define FULLALPHA(value) ((uint8)(value) == 255)
#define NULLALPHA(value) ((uint8)(value) == 0)
#define NEWALPHA(rgb, a) (((Rgba)(rgb) & 0xFFFFFF00) + (a))

#if defined(PRECOMPUTED_SCALETABLE)
extern const uint8 scaletable[256][256];
#define INIT_SCALETABLE_IF(foo) ((void)0)
#else
extern uint8 scaletable[256][256];
extern bool ok_scaletable;
void mk_scaletable(void);
#define INIT_SCALETABLE_IF(foo)                                                \
  (ok_scaletable || !(foo) || (mk_scaletable(), 0))
#endif

extern const Rgba graytable[256];
extern Rgba colormap[256];
extern uint32 colormap_length;
void init_layer(XcfLayer *);
void init_colormap();

int degray_pixel(Rgba); /* returns -1 for non-gray pixels */

/* ******************************************************* */

#define TILEXn(dim, tx)                                                        \
  ((tx) == (int)(dim).tilesx ? (dim).c.r : (dim).c.l + ((tx) * TILE_WIDTH))
#define TILEYn(dim, ty)                                                        \
  ((ty) == (int)(dim).tilesy ? (dim).c.b : (dim).c.t + ((ty) * TILE_HEIGHT))

#if __i386__
/* This is probably the only common architecture where small constants
 * are more efficient for byte operations.
 */
typedef int8 TileSummary;
typedef short int TileRefcount;
#else
typedef int TileSummary;
typedef int TileRefcount;
#endif

#define TILESUMMARY_UPTODATE 8
#define TILESUMMARY_ALLNULL 4
#define TILESUMMARY_ALLFULL 2
#define TILESUMMARY_CRISP 1 /* everyting either null or full */
typedef struct Tile {
    TileRefcount refcount;
    TileSummary summary; /* a combination of TIMESUMMARY_FOO constatns */
    uint32 count;
    Rgba pixels[TILE_WIDTH*TILE_HEIGHT];
} Tile;
/* Actually, the Tile structures that get allocated many not have
 * room for that many pixels. We subtract the space for those we don't
 * use - which is Not Legal C, but ought to be portable.
 *  OTOH, one can also use a static Tile for temporary storage.
 */

#define assertTileCompatibility(t1, t2) ASSERT_EQ((t1)->count, (t2)->count)

Tile *new_tile(Rect);
Tile *fork_tile(Tile *);
void free_tile(Tile *);
#define invalidateSummary(tile, mask)                                          \
  do {                                                                         \
    ASSERT_EQ((tile)->refcount, 1);                                            \
    (tile)->summary &= mask;                                                   \
  } while (0)
TileSummary tile_summary(Tile *) XCF_PURE;

void fill_tile(Tile *, Rgba);

/* apply_mask() destructively changes tile,
 * apply_mask() gets ownership of mask
 */
void apply_mask(Tile *tile, Tile *mask);

Tile *getLayerTile(XcfLayer *, Rect *);
Tile *read_drawable_tile(TileDimensions *, XcfTiles *, Rect);
void prepare_layer_effects(XcfLayer *);
void apply_dropshadow_tile(XcfLayer *, Tile *, Rect *);

#endif /* PIXELS_H */
