/* Public domain: see PUBLIC_DOMAIN_NOTICES.md (Henning Makholm). */

#if !defined(PALETTE_C)
#define PALETTE_C

#if !defined(TESTING_palette)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_palette 1
  #else
  #define TESTING_palette 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"
#include "palette.h"

/* The prime 1711 minimizes collisions for common RGB and grayscale palettes. */
#define HASH_SIZE 1711

int32 palette_size;
Rgba palette[MAX_PALETTE];
static int32 masterhash[HASH_SIZE];
static int32 bucketlinks[MAX_PALETTE];

void
init_palette_hash(void) {
    for (int32 i = 0; i < HASH_SIZE; i += 1) {
        masterhash[i] = -1;
    }
    for (int32 i = 0; i < MAX_PALETTE; i += 1) {
        bucketlinks[i] = -1;
    }
    palette_size = 0;
    return;
}

int32
lookup_or_intern(Rgba color) {
    int32 *target = &masterhash[color % HASH_SIZE];
    while (*target >= 0) {
        if (palette[*target] == color) {
            return *target;
        }
        target = &bucketlinks[*target];
    }
    if (palette_size >= MAX_PALETTE) {
        return -1;
    }

    int32 index = palette_size;
    *target = index;
    palette[index] = color;
    palette_size += 1;
    return index;
}

static void
unpalettify_row(Rgba *row, int64 ncols) {
    PaletteIndex *newrow = (PaletteIndex *)row;
    for (int64 i = ncols; i > 0;) {
        i -= 1;
        row[i] = palette[newrow[i]];
    }
    return;
}

int32
palettify_row(Rgba *row, int64 ncols) {
    PaletteIndex *newrow = (PaletteIndex *)row;
    ASSERT_LE(SIZEOF(PaletteIndex), SIZEOF(Rgba));
    for (int64 i = 0; i < ncols; i += 1) {
        int32 j = lookup_or_intern(row[i]);
        if (j < 0) {
            unpalettify_row(row, i);
            return 0;
        }
        newrow[i] = (PaletteIndex)j;
    }
    return 1;
}

int32
palettify_rows(Rgba *rows[], int64 ncols, int64 nlines) {
    for (int64 i = 0; i < nlines; i += 1) {
        if (!palettify_row(rows[i], ncols)) {
            while (i > 0) {
                i -= 1;
                unpalettify_row(rows[i], ncols);
            }
            return 0;
        }
    }
    return 1;
}

#if TESTING_palette
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    Rgba color_a = NEWALPHA(0x11223300, 255);
    Rgba color_b = NEWALPHA(0x44556600, 255);
    Rgba row[3] = {color_a, color_b, color_a};
    PaletteIndex *indices = (PaletteIndex *)row;

    init_palette_hash();
    ASSERT_EQ(palette_size, 0);
    ASSERT_EQ(lookup_or_intern(color_a), 0);
    ASSERT_EQ(lookup_or_intern(color_a), 0);
    ASSERT_EQ(lookup_or_intern(color_b), 1);
    ASSERT_EQ(palette_size, 2);

    init_palette_hash();
    ASSERT(palettify_row(row, 3));
    ASSERT_EQ(palette_size, 2);
    ASSERT_EQ(indices[0], 0);
    ASSERT_EQ(indices[1], 1);
    ASSERT_EQ(indices[2], 0);

    init_palette_hash();
    for (int32 i = 0; i < MAX_PALETTE; i += 1) {
        ASSERT_EQ(lookup_or_intern((Rgba)i), i);
    }
    ASSERT_EQ(lookup_or_intern((Rgba)MAX_PALETTE), -1);
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_palette */

#endif /* PALETTE_C */
