/* Public domain: see PUBLIC_DOMAIN_NOTICES.md (Henning Makholm). */

#if !defined(PALETTE_H)
#define PALETTE_H

#include "cbase.h"
#include "xcftools.h"
#include "pixels.h"

#define MAX_PALETTE 256
extern Rgba palette[MAX_PALETTE];
extern int32 palette_size;

typedef uint8 PaletteIndex;

void init_palette_hash(void);

/* lookup_or_intern() returns a negative number if there is no room
 * for the color in the palette.
 */
int32 lookup_or_intern(Rgba color);

/* palettify_row will convert a row of 'Rgba' values into a packed row
 * of 'uint8' indces. If it succeeds without running out of colormap
 * entries, it returns nonzero. On the other hand if it does run out
 * of colormap entries it returns zero _and_ undoes the conversions
 * already done, so that the row is still a full row of 'Rgba' values
 * afterwards.
 */
int32 palettify_row(Rgba *row, int64 ncols);

/* Process multiple rows, rolling back on palette exhaustion. */
int32 palettify_rows(Rgba *rows[], int64 ncols, int64 nlines);

#endif /* PALETTE_H */
