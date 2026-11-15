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

#define DEBUG
#include "pixels.h"
#include "xcftools.h"
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

Rgba colormap[256];
unsigned colormap_length = 0;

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
    int bpp;
    int shift[4];
    uint32 base_pixel;
    const Rgba *lookup;
};
#define RGB_SHIFT RED_SHIFT, GREEN_SHIFT, BLUE_SHIFT
#define OPAQUE (255 << ALPHA_SHIFT)
static const ConvertParams convertRGB = {3, {RGB_SHIFT}, OPAQUE, 0};
static const ConvertParams convertRGBA = {4, {RGB_SHIFT, ALPHA_SHIFT}, 0, 0};
static const ConvertParams convertGRAY = {1, {-1}, OPAQUE, graytable};
static const ConvertParams convertGRAYA = {2, {-1, ALPHA_SHIFT}, 0, graytable};
static const ConvertParams convertINDEXED = {1, {-1}, OPAQUE, colormap};
static const ConvertParams convertINDEXEDA =
    {2, {-1, ALPHA_SHIFT}, 0, colormap};

static const ConvertParams convertColormap = {3, {RGB_SHIFT}, 0, 0};
static const ConvertParams convertChannel = {1, {ALPHA_SHIFT}, 0, 0};

/* ****************************************************************** */

static inline XcfPtr
tileDirectoryOneLevel(TileDimensions *dim, XcfPtr ptr) {
    if (ptr == 0) {
        return 0;
    }
    if (xcfL(ptr) != dim->c.r - dim->c.l
        || xcfL(ptr + 4) != dim->c.b - dim->c.t) {
        FatalBadXCF("Drawable size mismatch at %" PRIXPTR, ptr);
    }
    return ptr += 8;
}

static void
initTileDirectory(TileDimensions *dim, XcfTiles *tiles, const char *type) {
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
        while (xcf_next_prop(&ptr, &data) != PROP_END)
            ;
        ptr = xcf_offset(ptr, 4 * 4);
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
    ptr = xcf_offset(ptr + 4, 3 * 4);
    if ((ptr = tileDirectoryOneLevel(dim, ptr)) == 0) {
        return;
    }

    xcfCheckspace(ptr, (dim->ntiles + 1) * xcfPsz,
                  "Tile directory at %" PRIXPTR, ptr);
    if (xcfP(ptr + dim->ntiles * xcfPsz) != 0) {
        FatalBadXCF("Wrong sized tile directory at %" PRIXPTR, ptr);
    }
#if defined(WORDS_BIGENDIAN)
    if ((xcfPsz == sizeof(XcfPtr))
#if !defined(CAN_DO_UNALIGNED_WORDS)
        && ((ptr & (sizeof(XcfPtr) - 1)) == 0)
#endif
    )
        tiles->tileptrs = (XcfPtr *)(xcf_file + ptr);
    else
#endif
    {
        unsigned i;
        tiles->tileptrs = xcfmalloc(dim->ntiles * sizeof(XcfPtr));
        for (i = 0; i < dim->ntiles; i += 1) {
            tiles->tileptrs[i] = xcfP(ptr + i * xcfPsz);
        }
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
                      _(showGimpImageType(layer->type)));
    layer->mask.params = &convertChannel;
    initTileDirectory(&layer->dim, &layer->mask, "layer mask");
}
static void copyStraightPixels(Rgba *dest, unsigned npixels, XcfPtr ptr,
                               const ConvertParams *params);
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
#if defined(xDEBUG)
    {
        unsigned j;
        fprintf(stderr, "Colormap decoding OK\n");
        for (j = 0; j < ncolors; j += 1) {
            if (j % 8 == 0) {
                fprintf(stderr, "\n");
            }
            fprintf(stderr, " %08x", colormap[j]);
        }
        fprintf(stderr, "\n");
    }
#endif
}

/* ****************************************************************** */

Tile *
new_tile(Rect r) {
    unsigned npixels = (unsigned)(r.b - r.t) * (unsigned)(r.r - r.l);
    Tile *data
        = xcfmalloc(sizeof(Tile)
                    - sizeof(Rgba) * (TILE_HEIGHT * TILE_WIDTH - npixels));
    data->count = npixels;
    data->refcount = 1;
    data->summary = 0;
    return data;
}

Tile *
fork_tile(Tile *tile) {
    if (++tile->refcount <= 0) {
        FatalUnsupportedXCF(_("Unbelievably many layers?\n"
                              "More likely to be a bug in %s"),
                            progname);
    }
    return tile;
}

void
free_tile(Tile *tile) {
    if (--tile->refcount == 0) {
        xcffree(tile);
    }
}

TileSummary
tile_summary(Tile *tile) {
    unsigned i;
    TileSummary summary;
    if ((tile->summary & TILESUMMARY_UPTODATE) != 0) {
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
        tile->summary
            = TILESUMMARY_UPTODATE + TILESUMMARY_ALLFULL + TILESUMMARY_CRISP;
    } else if (NULLALPHA(data)) {
        tile->summary
            = TILESUMMARY_UPTODATE + TILESUMMARY_ALLNULL + TILESUMMARY_CRISP;
    } else {
        tile->summary = TILESUMMARY_UPTODATE;
    }
}

/* ****************************************************************** */

static void
copyDecodedPixels(Rgba *dest, unsigned npixels, uint8 *bp,
                  const ConvertParams *params) {
    unsigned bpp = params->bpp;
    const Rgba *lookup = params->lookup;
    Rgba base_pixel = params->base_pixel;
    while (npixels--) {
        Rgba pixel = base_pixel;
        unsigned i;
        for (i = 0; i < bpp; i += 1) {
            if (params->shift[i] < 0) {
                pixel += lookup[*bp++];
            } else {
                pixel += *bp++ << params->shift[i];
            }
        }
        *dest++ = pixel;
    }
}

static void
copyStraightPixels(Rgba *dest, unsigned npixels, XcfPtr ptr,
                   const ConvertParams *params) {
    unsigned bpp = params->bpp;
    uint8 *bp = xcf_file + ptr;
    xcfCheckspace(ptr, bpp * npixels, "pixel array (%u x %d bpp) at %" PRIXPTR,
                  npixels, bpp, ptr);
    copyDecodedPixels(dest, npixels, bp, params);
}

static void
copyDeflatedPixels(Rgba *dest, unsigned pixels, XcfPtr ptr,
                   const ConvertParams *params) {
    z_stream zs;
    int zret;
    uint8 buf[TILE_WIDTH * TILE_HEIGHT * 4 + 1];
    size_t expected;
    size_t supplied;
    size_t remaining;
    size_t chunk;
    size_t decoded;

    if (ptr >= xcf_length) {
        FatalBadXCF("Invalid Zlib tile offset at %llX", (uint64)ptr);
    }
    if (pixels == 0 || pixels > TILE_WIDTH * TILE_HEIGHT || params->bpp < 1
        || params->bpp > 4) {
        FatalBadXCF("Invalid Zlib tile size at %llX", (uint64)ptr);
    }

    expected = (size_t)pixels * params->bpp;

    memset(&zs, 0, sizeof(zs));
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
    copyDecodedPixels(dest, pixels, buf, params);
}

static inline void
copyRLEpixels(Rgba *dest, unsigned npixels, XcfPtr ptr,
              const ConvertParams *params) {
    unsigned i;
    unsigned j;
    Rgba base_pixel = params->base_pixel;

#if defined(xDEBUG)
    fprintf(stderr,
            "RLE stream at %" PRIXPTR ", want %u x %u pixels, base %x\n", ptr,
            params->bpp, npixels, base_pixel);
#endif

    /* This algorithm depends on the indexed byte always being the first one */
    if (params->shift[0] < -1) {
        base_pixel = 0;
    }
    for (j = npixels; j--;) {
        dest[j] = base_pixel;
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
            countspec = (int8_t)xcf_file[ptr++];
            count = countspec >= 0 ? countspec + 1 : -countspec;
            if (count == 128) {
                xcfCheckspace(ptr, 2, "RLE long count");
                count = xcf_file[ptr++] << 8;
                count += xcf_file[ptr++];
            }
            if (count == 0 || count > npixels - j) {
                FatalBadXCF("Invalid RLE run at %llX (plane %u, %u left)",
                            (uint64)ptr, i, npixels - j);
            }
            if (countspec >= 0) {
                Rgba data;
                xcfCheckspace(ptr, 1, "RLE repeated byte");
                data = (uint32)xcf_file[ptr++] << shift;
                while (count--) {
                    dest[j++] += data;
                }
            } else {
                xcfCheckspace(ptr, count, "RLE literal bytes");
                while (count--) {
                    dest[j++] += (uint32)xcf_file[ptr++] << shift;
                }
            }
        }
        if (i == 0 && params->shift[0] < 0) {
            const Rgba *lookup = params->lookup;
            base_pixel = params->base_pixel;
            for (j = npixels; j--;) {
                dest[j] = lookup[dest[j] - base_pixel] + base_pixel;
            }
        }
    }
#if defined(xDEBUG)
    fprintf(stderr, "RLE decoding OK at %" PRIXPTR "\n", ptr);
    /*
    for( j = 0 ; j < npixels ; j += 1 ) {
      if( j % 8 == 0 ) fprintf(stderr,"\n");
      fprintf(stderr," %8x",dest[j]);
    }
    fprintf(stderr,"\n");
    */
#endif
}

static inline void
copyTilePixels(Tile *dest, XcfPtr ptr, const ConvertParams *params) {
    if (FULLALPHA(params->base_pixel)) {
        dest->summary
            = TILESUMMARY_UPTODATE + TILESUMMARY_ALLFULL + TILESUMMARY_CRISP;
    } else {
        dest->summary = 0;
    }
    switch (XCF.compression) {
    case COMPRESS_NONE:
        copyStraightPixels(dest->pixels, dest->count, ptr, params);
        break;
    case COMPRESS_RLE:
        copyRLEpixels(dest->pixels, dest->count, ptr, params);
        break;
    case COMPRESS_ZLIB:
        copyDeflatedPixels(dest->pixels, dest->count, ptr, params);
        break;
    default:
        FatalUnsupportedXCF(_("%s compression"),
                            _(showXcfCompressionType(XCF.compression)));
    }
}

static Tile *
getMaskOrLayerTile(TileDimensions *dim, XcfTiles *tiles, Rect want) {
    Tile *tile = new_tile(want);

    assert(want.l < want.r && want.t < want.b);
    if (tiles->tileptrs == 0) {
        fill_tile(tile, 0);
        return tile;
    }

#if defined(xDEBUG)
    fprintf(stderr, "getMaskOrLayer: (%d-%d),(%d-%d)\n", left, right, top,
            bottom);
#endif

    if (isSubrect(want, dim->c) && (want.l - dim->c.l) % TILE_WIDTH == 0
        && (want.t - dim->c.t) % TILE_HEIGHT == 0) {
        int tx = TILE_NUM(want.l - dim->c.l);
        int ty = TILE_NUM(want.t - dim->c.t);
        if (want.r == TILEXn(*dim, tx + 1) && want.b == TILEYn(*dim, ty + 1)) {
            /* The common case? An entire single tile from the layer */
            copyTilePixels(tile, tiles->tileptrs[tx + ty * dim->tilesx],
                           tiles->params);
            return tile;
        }
    }

    /* OK, we must construct the wanted tile as a jigsaw */
    {
        unsigned width = want.r - want.l;
        Rgba *pixvert = tile->pixels;
        Rgba *pixhoriz;
        int y;
        int ty;
        int l0;
        int l1;
        int x;
        int tx;
        int c0;
        int c1;
        unsigned lstart;
        unsigned lnum;
        unsigned cstart;
        unsigned cnum;

        if (!isSubrect(want, dim->c)) {
            if (want.l < dim->c.l) {
                pixvert += (dim->c.l - want.l), want.l = dim->c.l;
            }
            if (want.r > dim->c.r) {
                want.r = dim->c.r;
            }
            if (want.t < dim->c.t) {
                pixvert += (dim->c.t - want.t) * width, want.t = dim->c.t;
            }
            if (want.b > dim->c.b) {
                want.b = dim->c.b;
            }
            fill_tile(tile, 0);
        } else {
            tile->summary = -1; /* I.e. whatever the jigsaw pieces say */
        }

#if defined(xDEBUG)
        fprintf(stderr, "jig0 (%d-%d),(%d-%d)\n", left, right, top, bottom);
#endif

        for (y = want.t, ty = TILE_NUM(want.t - dim->c.t),
            l0 = TILEYn(*dim, ty);
             y < want.b; pixvert += lnum * width, ty++, y = l0 = l1) {
            l1 = TILEYn(*dim, ty + 1);
            lstart = y - l0;
            lnum = (l1 > want.b ? want.b : l1) - y;

            pixhoriz = pixvert;
            for (x = want.l, tx = TILE_NUM(want.l - dim->c.l),
                c0 = TILEXn(*dim, tx);
                 x < want.r; pixhoriz += cnum, tx++, x = c0 = c1) {
                c1 = TILEXn(*dim, tx + 1);
                cstart = x - c0;
                cnum = (c1 > want.r ? want.r : c1) - x;

                {
                    static Tile tmptile;
                    unsigned dwidth = c1 - c0;
                    unsigned i;
                    unsigned j;
                    tmptile.count = (c1 - c0) * (l1 - l0);
#if defined(xDEBUG)
                    fprintf(
                        stderr,
                        "jig ty=%u(%u-%u-%u)(%u+%u) tx=%u(%u-%u-%u)(%u+%u)\n",
                        ty, l0, y, l1, lstart, lnum, tx, c0, x, c1, cstart,
                        cnum);
#endif
                    copyTilePixels(&tmptile,
                                   tiles->tileptrs[tx + ty * dim->tilesx],
                                   tiles->params);
                    for (i = 0; i < lnum; i += 1) {
                        for (j = 0; j < cnum; j += 1) {
                            pixhoriz[i * width + j]
                                = tmptile.pixels[(i + lstart) * dwidth
                                                 + (j + cstart)];
                        }
                    }
                    tile->summary &= tmptile.summary;
                }
            }
        }
    }
    return tile;
}

void
apply_mask(Tile *tile, Tile *mask) {
    unsigned i;
    assertTileCompatibility(tile, mask);
    assert(tile->count == mask->count);
    INIT_SCALETABLE_IF(1);
    invalidateSummary(tile, 0);
    for (i = 0; i < tile->count; i += 1) {
        tile->pixels[i] = NEWALPHA(
            tile->pixels[i],
            scaletable[mask->pixels[i] >> ALPHA_SHIFT][ALPHA(tile->pixels[i])]);
    }
    free_tile(mask);
}

Tile *
getLayerTile(XcfLayer *layer, Rect *where) {
    Tile *data;

#if defined(xDEBUG)
    fprintf(stderr, "getLayerTile(%s): (%d-%d),(%d-%d)\n", layer->name,
            where->l, where->r, where->t, where->b);
#endif

    if (disjointRects(*where, layer->dim.c) || layer->opacity == 0) {
        data = new_tile(*where);
        fill_tile(data, 0);
        return data;
    }

    data = getMaskOrLayerTile(&layer->dim, &layer->pixels, *where);
    if ((data->summary & TILESUMMARY_ALLNULL) != 0) {
        return data;
    }
    if (layer->hasMask) {
        Tile *mask
            = getMaskOrLayerTile(&layer->dim, &layer->mask, *where);
        apply_mask(data, mask);
    }
    if (layer->opacity < 255) {
        const uint8 *ourtable;
        unsigned i;
        invalidateSummary(data, ~(TILESUMMARY_CRISP | TILESUMMARY_ALLFULL));
        INIT_SCALETABLE_IF(1);
        ourtable = scaletable[layer->opacity];
        for (i = 0; i < data->count; i += 1) {
            data->pixels[i]
                = NEWALPHA(data->pixels[i], ourtable[ALPHA(data->pixels[i])]);
        }
    }
    return data;
}
