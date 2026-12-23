/*  Pixel and tile functions for xcftools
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

#if !defined(PIXELS_C)
#define PIXELS_C

#if !defined(TESTING_pixels)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_pixels 1
  #else
  #define TESTING_pixels 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"
#include "pixels.h"
#include <zlib.h>

Rgba colormap[256];
uint32 colormap_length = 0;

int
degray_pixel(Rgba pixel) {
    if (((pixel >> RED_SHIFT) & 255) == ((pixel >> GREEN_SHIFT) & 255)
        && ((pixel >> RED_SHIFT) & 255) == ((pixel >> BLUE_SHIFT) & 255)) {
        return (pixel >> RED_SHIFT) & 255;
    }
    return -1;
}

/* ****************************************************************** */

struct ConvertParams {
    int32 bpp;
    int32 shift[4];
    Rgba base_pixel;
    const Rgba *lookup;
};
#define RGB_SHIFT RED_SHIFT, GREEN_SHIFT, BLUE_SHIFT
#define OPAQUE (255 << ALPHA_SHIFT)
static ConvertParams convertRGB = {3, {RGB_SHIFT}, OPAQUE, 0};
static ConvertParams convertRGBA = {4, {RGB_SHIFT, ALPHA_SHIFT}, 0, 0};
static ConvertParams convertGRAY = {1, {-1}, OPAQUE, graytable};
static ConvertParams convertGRAYA = {2, {-1, ALPHA_SHIFT}, 0, graytable};
static ConvertParams convertINDEXED = {1, {-1}, OPAQUE, colormap};
static ConvertParams convertINDEXEDA =
    {2, {-1, ALPHA_SHIFT}, 0, colormap};

static ConvertParams convertColormap = {3, {RGB_SHIFT}, 0, 0};
static ConvertParams convertChannel = {1, {ALPHA_SHIFT}, 0, 0};

/* ****************************************************************** */

static inline XcfPtr
tileDirectoryOneLevel(TileDimensions *dim, XcfPtr ptr) {
    if (ptr == 0) {
        return 0;
    }

    if (xcfL(ptr) != dim->c.r - dim->c.l
        || xcfL(ptr + 4) != dim->c.b - dim->c.t) {
        FatalBadXCF("Drawable size mismatch at %llX", (uint64)ptr);
    }
    return ptr += 8;
}

static void
initTileDirectory(TileDimensions *dim, XcfTiles *tiles, char *type) {
    XcfPtr ptr;
    XcfPtr data;

    ptr = tiles->hierarchy;
    tiles->hierarchy = 0;
    if ((ptr = tileDirectoryOneLevel(dim, ptr)) == 0) {
        return;
    }

    if (tiles->params == &convertChannel) {
        /* A layer mask is a channel.
         * Skip a name and a property list.
         */
        xcf_string(ptr, &ptr);
        while (xcf_next_prop(&ptr, &data) != PROP_END) {
        }
        ptr = xcf_offset(ptr, 4*4);
        if ((ptr = tileDirectoryOneLevel(dim, ptr)) == 0) {
            return;
        }
    }
    /* The XCF format has a dummy "hierarchy" level which was
     * once meant to mean something, but never happened. It contains
     * the bpp value and a list of "level" pointers; but only the
     * first level actually contains data.
     */
    if (xcfL(ptr) != (uint32)tiles->params->bpp) {
        FatalBadXCF("%" PRIu32 " bytes per pixel for %s drawable", xcfL(ptr),
                    type);
    }
    ptr = xcf_offset(ptr + 4, 3*4);
    if ((ptr = tileDirectoryOneLevel(dim, ptr)) == 0) {
        return;
    }

    xcfCheckspace(ptr, (int32)((dim->ntiles + 1)*xcfPsz),
                  "Tile directory at %llX", (uint64)ptr);
    if (xcfP(ptr + dim->ntiles*xcfPsz) != 0) {
        FatalBadXCF("Wrong sized tile directory at %llX", (uint64)ptr);
    }
#if defined(WORDS_BIGENDIAN)
    if ((xcfPsz == SIZEOF(XcfPtr))
#if !defined(CAN_DO_UNALIGNED_WORDS)
        && ((ptr & (SIZEOF(XcfPtr) - 1)) == 0)
#endif
    ) {
        tiles->tileptrs = (XcfPtr *)(xcf_file + ptr);
    } else
#endif
    {
        XcfPtr *tileptrs = xcfmalloc(dim->ntiles*SIZEOF(*tileptrs));

        for (int32 i = 0; i < (int32)dim->ntiles; i += 1) {
            tileptrs[i] = xcfP(ptr + i*xcfPsz);
        }
        tiles->tileptrs = tileptrs;
    }
}

void
init_layer(XcfLayer *layer) {
    if (layer->dim.ntiles == 0
        || (layer->pixels.hierarchy == 0 && layer->mask.hierarchy == 0)) {
        return;
    }

    switch (layer->type) {
#define DEF(X)                                                                 \
  case GIMP_##X##_IMAGE:                                                       \
    layer->pixels.params = &convert##X;                                        \
    break
        DEF(RGB);
        DEF(RGBA);
        DEF(GRAY);
        DEF(GRAYA);
        DEF(INDEXED);
        DEF(INDEXEDA);
    default:
        FatalUnsupportedXCF(_("Layer type %s"),
                            _(showGimpImageType(layer->type)));
    }
    initTileDirectory(&layer->dim, &layer->pixels,
                      (char *)_(showGimpImageType(layer->type)));
    layer->mask.params = &convertChannel;
    initTileDirectory(&layer->dim, &layer->mask, "layer mask");
    for (XcfEffect *effect = layer->effects; effect; effect = effect->next) {
        effect->mask.params = &convertChannel;
        if (effect->mask.hierarchy != 0) {
            initTileDirectory(&effect->mask_dim, &effect->mask, "effect mask");
        }
    }
    prepare_layer_effects(layer);
}

/* ****************************************************************** */

Tile *
new_tile(Rect r) {
    int64 width = r.r - r.l;
    int64 height = r.b - r.t;
    int64 npixels;
    Tile *data;

    if (width <= 0 || width > TILE_WIDTH || height <= 0
        || height > TILE_HEIGHT) {
        FatalBadXCF("Invalid tile dimensions");
    }
    npixels = width*height;
    data = xcfmalloc(offsetof(Tile, pixels) + npixels*SIZEOF(Rgba));
    data->count = (uint32)npixels;
    data->refcount = 1;
    data->summary = 0;
    return data;
}

Tile *
fork_tile(Tile *tile) {
    if (tile->refcount <= 0
        || tile->refcount == (SIZEOF(TileRefcount) == SIZEOF(int16)
                              ? SHRT_MAX
                              : INT_MAX)) {
        FatalUnsupportedXCF(_("Unbelievably many layers?\n"
                              "More likely to be a bug in %s"),
                            progname);
    }

    tile->refcount += 1;
    return tile;
}

void
free_tile(Tile *tile) {
    ASSERT_GT(tile->refcount, 0);
    tile->refcount -= 1;
    if (tile->refcount == 0) {
        xcffree(tile);
    }
}

TileSummary
tile_summary(Tile *tile) {
    unsigned i;
    TileSummary summary;
    if (tile->summary & TILESUMMARY_UPTODATE) {
        return tile->summary;
    }

    summary = TILESUMMARY_ALLNULL + TILESUMMARY_ALLFULL + TILESUMMARY_CRISP;
    for (i = 0; summary && i < tile->count; i += 1) {
        if (FULLALPHA(tile->pixels[i])) {
            summary &= ~TILESUMMARY_ALLNULL;
        } else if (NULLALPHA(tile->pixels[i])) {
            summary &= ~TILESUMMARY_ALLFULL;
        } else {
            summary = 0;
        }
    }
    summary += TILESUMMARY_UPTODATE;
    tile->summary = summary;
    return summary;
}

void
fill_tile(Tile *tile, Rgba data) {
    unsigned i;
    for (i = 0; i < tile->count; i += 1) {
        tile->pixels[i] = data;
    }
    if (FULLALPHA(data)) {
        tile->summary =
            TILESUMMARY_UPTODATE + TILESUMMARY_ALLFULL + TILESUMMARY_CRISP;
    } else if (NULLALPHA(data)) {
        tile->summary =
            TILESUMMARY_UPTODATE + TILESUMMARY_ALLNULL + TILESUMMARY_CRISP;
    } else {
        tile->summary = TILESUMMARY_UPTODATE;
    }
}

/* ****************************************************************** */

static void
copyDecodedPixels(Rgba *dest, uint32 npixels, uint8 *bp,
                  ConvertParams *params) {
    int32 bpp = params->bpp;
    const Rgba *lookup = params->lookup;
    Rgba base_pixel = params->base_pixel;
    while (npixels--) {
        Rgba pixel = base_pixel;
        int32 i;
        for (i = 0; i < bpp; i += 1) {
            if (params->shift[i] < 0) {
                pixel += lookup[*bp];
                bp += 1;
            } else {
                pixel += *bp << params->shift[i];
                bp += 1;
            }
        }
        *dest = pixel;
        dest += 1;
    }
}

static void
copyStraightPixels(Rgba *dest, uint32 npixels, XcfPtr ptr,
                   ConvertParams *params) {
    int32 bpp = params->bpp;
    uint8 *bp = xcf_file + ptr;
    xcfCheckspace(ptr, bpp*npixels, "pixel array (%u x %d bpp) at %llX",
                                    npixels, bpp, (uint64)ptr);
    copyDecodedPixels(dest, npixels, bp, params);
}

void
init_colormap(void) {
    uint32 ncolors;
    if (XCF.colormapptr == 0) {
        colormap_length = 0;
        return;
    }

    ncolors = xcfL(XCF.colormapptr);
    if (ncolors > 256) {
        FatalUnsupportedXCF(_("Color map has more than 256 entries"));
    }
    copyStraightPixels(colormap, ncolors, XCF.colormapptr + 4,
                       &convertColormap);
    colormap_length = ncolors;
}

static void XCF_NOINLINE
copyTilePixels(Tile *dest, XcfPtr ptr, ConvertParams *params) {
    if (FULLALPHA(params->base_pixel)) {
        dest->summary =
            TILESUMMARY_UPTODATE + TILESUMMARY_ALLFULL + TILESUMMARY_CRISP;
    } else {
        dest->summary = 0;
    }
    switch (XCF.compression) {
    case COMPRESS_NONE:
        copyStraightPixels(dest->pixels, dest->count, ptr, params);
        break;
    case COMPRESS_RLE: {
        uint32 npixels = dest->count;
        uint32 i;
        uint32 j;
        Rgba base_pixel = params->base_pixel;

        /* The indexed byte is always first. */
        if (params->shift[0] < -1) {
            base_pixel = 0;
        }
        for (j = 0; j < npixels; j += 1) {
            dest->pixels[j] = base_pixel;
        }

        for (i = 0; i < (unsigned)params->bpp; i += 1) {
            int shift = params->shift[i];
            if (shift < 0) {
                shift = 0;
            }
            for (j = 0; j < npixels;) {
                int countspec;
                unsigned count;
                xcfCheckspace(ptr, 1, "RLE data stream");
                countspec = (int8)xcf_file[ptr];
                ptr += 1;
                count = countspec >= 0 ? countspec + 1 : -countspec;
                if (count == 128) {
                    xcfCheckspace(ptr, 2, "RLE long count");
                    count = xcf_file[ptr] << 8;
                    ptr += 1;
                    count += xcf_file[ptr];
                    ptr += 1;
                }
                if (count == 0 || count > npixels - j) {
                    FatalBadXCF("Invalid RLE run at %llX (plane %u, %u left)",
                                (uint64)ptr, i, npixels - j);
                }
                if (countspec >= 0) {
                    Rgba data;
                    xcfCheckspace(ptr, 1, "RLE repeated byte");
                    data = (uint32)xcf_file[ptr] << shift;
                    ptr += 1;
                    while (count--) {
                        dest->pixels[j] += data;
                        j += 1;
                    }
                } else {
                    xcfCheckspace(ptr, count, "RLE literal bytes");
                    while (count--) {
                        dest->pixels[j] += (uint32)xcf_file[ptr] << shift;
                        j += 1;
                        ptr += 1;
                    }
                }
            }
            if (i == 0 && params->shift[0] < 0) {
                const Rgba *lookup = params->lookup;
                base_pixel = params->base_pixel;
                for (j = 0; j < npixels; j += 1) {
                    Rgba color = dest->pixels[j] - base_pixel;
                    dest->pixels[j] = lookup[color] + base_pixel;
                }
            }
        }
        break;
    }
    case COMPRESS_ZLIB: {
        uint32 pixels = dest->count;
        z_stream zs;
        int zret;
        uint8 buf[TILE_WIDTH*TILE_HEIGHT*4 + 1];
        size_t expected;
        size_t supplied;
        size_t remaining;
        size_t chunk;
        size_t decoded;

        if (ptr >= xcf_length) {
            FatalBadXCF("Invalid Zlib tile offset at %llX", (uint64)ptr);
        }
        if (pixels == 0 || pixels > TILE_WIDTH*TILE_HEIGHT
            || !BETWEEN(params->bpp, 1, 4)) {
            FatalBadXCF("Invalid Zlib tile size at %llX", (uint64)ptr);
        }

        expected = (size_t)pixels*params->bpp;

        memset64(&zs, 0, SIZEOF(zs));
        zret = inflateInit(&zs);
        if (zret != Z_OK) {
            FatalUnexpected("Cannot initialize Zlib decoder: %s", zError(zret));
        }

        zs.next_out = buf;
        zs.avail_out = (uInt)(expected + 1);
        remaining = xcf_length - ptr;
        supplied = 0;
        while (1) {
            if (zs.avail_in == 0 && supplied < remaining) {
                chunk = remaining - supplied;
                if (chunk > UINT_MAX) {
                    chunk = UINT_MAX;
                }
                zs.next_in = (Bytef *)xcf_file + ptr + supplied;
                zs.avail_in = (uInt)chunk;
                supplied += chunk;
            }
            zret = inflate(&zs, Z_NO_FLUSH);
            if (zret == Z_STREAM_END) {
                break;
            }
            if (zs.avail_out == 0) {
                inflateEnd(&zs);
                FatalBadXCF("Zlib pixel data exceeds %lld bytes at %llX",
                            (int64)expected, (uint64)ptr);
            }
            if (zret != Z_OK) {
                inflateEnd(&zs);
                FatalBadXCF("Invalid Zlib pixel data at %llX: %s", (uint64)ptr,
                            zError(zret));
            }
        }

        decoded = zs.total_out;
        inflateEnd(&zs);
        if (decoded != expected) {
            FatalBadXCF("Wrong Zlib pixel data size at %llX"
                        " (got %lld bytes, expected %lld)",
                        (uint64)ptr, (int64)decoded, (int64)expected);
        }
        copyDecodedPixels(dest->pixels, pixels, buf, params);
        break;
    }
    default:
        FatalUnsupportedXCF(_("%s compression"),
                            _(showXcfCompressionType(XCF.compression)));
    }
}

static XcfPtr
tile_pointer_at(TileDimensions *dim, XcfTiles *tiles, int32 tx, int32 ty) {
    XcfPtr *row = tiles->tileptrs + (int64)ty*dim->tilesx;
    return row[tx];
}

Tile *
read_drawable_tile(TileDimensions *dim, XcfTiles *tiles, Rect want) {
    Tile *tile = new_tile(want);
    Rect area = want;
    int64 width = want.r - want.l;

    if (tiles->tileptrs == NULL) {
        fill_tile(tile, 0);
        return tile;
    }

    if (isSubrect(want, dim->c)
        && (want.l - dim->c.l) % TILE_WIDTH == 0
        && (want.t - dim->c.t) % TILE_HEIGHT == 0) {
        int32 tx = (int32)TILE_NUM(want.l - dim->c.l);
        int32 ty = (int32)TILE_NUM(want.t - dim->c.t);

        if (want.r == TILEXn(*dim, tx + 1)
            && want.b == TILEYn(*dim, ty + 1)) {
            copyTilePixels(tile, tile_pointer_at(dim, tiles, tx, ty),
                           tiles->params);
            return tile;
        }
    }

    if (!isSubrect(want, dim->c)) {
        fill_tile(tile, 0);
        if (area.l < dim->c.l) {
            area.l = dim->c.l;
        }
        if (area.r > dim->c.r) {
            area.r = dim->c.r;
        }
        if (area.t < dim->c.t) {
            area.t = dim->c.t;
        }
        if (area.b > dim->c.b) {
            area.b = dim->c.b;
        }
    } else {
        tile->summary = -1;
    }

    for (int64 y = area.t; y < area.b;) {
        int32 ty = (int32)TILE_NUM(y - dim->c.t);
        int64 top = TILEYn(*dim, ty);
        int64 bottom = TILEYn(*dim, ty + 1);
        int64 rows = (bottom < area.b ? bottom : area.b) - y;
        Rgba *dest_row = tile->pixels + (y - want.t)*width;

        for (int64 x = area.l; x < area.r;) {
            static Tile source;
            int32 tx = (int32)TILE_NUM(x - dim->c.l);
            int64 left = TILEXn(*dim, tx);
            int64 right = TILEXn(*dim, tx + 1);
            int64 cols = (right < area.r ? right : area.r) - x;
            int64 source_width = right - left;
            Rgba *dest_piece = dest_row + x - want.l;

            source.count = (uint32)((right - left)*(bottom - top));
            copyTilePixels(&source, tile_pointer_at(dim, tiles, tx, ty),
                           tiles->params);

            for (int64 row = 0; row < rows; row += 1) {
                Rgba *out = dest_piece + row*width;
                Rgba *in = source.pixels + (row + y - top)*source_width;

                for (int64 col = 0; col < cols; col += 1) {
                    out[col] = in[col + x - left];
                }
            }
            tile->summary &= source.summary;
            x += cols;
        }
        y += rows;
    }
    return tile;
}

void
apply_mask(Tile *tile, Tile *mask) {
    unsigned i;
    assertTileCompatibility(tile, mask);
    ASSERT_EQ(tile->count, mask->count);
    INIT_SCALETABLE_IF(1);
    invalidateSummary(tile, 0);
    for (i = 0; i < tile->count; i += 1) {
        tile->pixels[i] =
            NEWALPHA(tile->pixels[i],
                     scaletable[mask->pixels[i] >> ALPHA_SHIFT]
                               [ALPHA(tile->pixels[i])]);
    }
    free_tile(mask);
}

Tile *
getLayerTile(XcfLayer *layer, Rect *where) {
    Tile *data;

    if (disjointRects(*where, layer->render_bounds) || layer->opacity == 0) {
        data = new_tile(*where);
        fill_tile(data, 0);
        return data;
    }

    data = read_drawable_tile(&layer->dim, &layer->pixels, *where);
    if (layer->effects) {
        apply_dropshadow_tile(layer, data, where);
    }
    if (tile_summary(data) & TILESUMMARY_ALLNULL) {
        return data;
    }

    if (layer->hasMask) {
        Tile *mask = read_drawable_tile(&layer->dim, &layer->mask, *where);
        apply_mask(data, mask);
    }
    if (layer->opacity < 255) {
        const uint8 *ourtable;
        unsigned i;
        invalidateSummary(data, ~(TILESUMMARY_CRISP | TILESUMMARY_ALLFULL));
        INIT_SCALETABLE_IF(1);
        ourtable = scaletable[layer->opacity];
        for (i = 0; i < data->count; i += 1) {
            data->pixels[i] =
                NEWALPHA(data->pixels[i], ourtable[ALPHA(data->pixels[i])]);
        }
    }
    return data;
}

#if TESTING_pixels
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    ASSERT_GE(SIZEOF(XcfPtr), 4);
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_pixels */

#endif /* PIXELS_C */
