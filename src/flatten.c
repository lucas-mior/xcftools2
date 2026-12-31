/* Flattning functions for xcftools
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

#if !defined(FLATTEN_C)
#define FLATTEN_C

#if !defined(TESTING_flatten)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_flatten 1
  #else
  #define TESTING_flatten 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"
#include "flatten.h"
#include "pixels.h"

static Rgba XCF_NOINLINE XCF_CONST_FN
composite_one(Rgba bot, Rgba top) {
    unsigned tfrac;
    unsigned alpha;

    tfrac = ALPHA(top);
    alpha = 255;
    if (!FULLALPHA(bot)) {
        alpha = 255 ^ scaletable[255 - ALPHA(bot)][255 - ALPHA(top)];
        /* This peculiar combination of ^ and - makes the GCC code
         * generator for i386 particularly happy.
         */
        tfrac = (256*ALPHA(top) - 1) / alpha;
        /* Tfrac is the fraction of the coposited pixel's covered area
         * that comes from the top pixel.
         * For mathematical accuracy we ought to scale by 255 and
         * subtract alpha/2, but this is faster, and never misses the
         * true value by more than one 1/255. This effect is completely
         * overshadowed by the linear interpolation in the first place.
         * (I.e. gamma is ignored when combining intensities).
         *   [In any case, complete fairness is not possible: if the
         *    bottom pixel had alpha=170 and the top has alpha=102,
         *    each should contribute equally to the color of the
         *    resulting alpha=204 pixel, which is not possible in general]
         * Subtracting one helps the topfrac never be 256, which would
         * be bad.
         * On the other hand it means that we would get tfrac=-1 if the
         * top pixel is completely transparent, and we get a division
         * by zero if _both_ pixels are fully transparent. These cases
         * must be handled by all callers.
         *    More snooping in the Gimp sources reveal that it uses
         *    floating-point for its equivalent of tfrac when the
         *    bottom layer has an alpha channel. (alphify() macro
         *    in paint-funcs.c). What gives?
         */
    }
    return (alpha << ALPHA_SHIFT)
           + ((uint32)scaletable[tfrac][255 & (top >> RED_SHIFT)]
              << RED_SHIFT)
           + ((uint32)scaletable[tfrac][255 & (top >> GREEN_SHIFT)]
              << GREEN_SHIFT)
           + ((uint32)scaletable[tfrac][255 & (top >> BLUE_SHIFT)]
              << BLUE_SHIFT)
           + ((uint32)scaletable[255 ^ tfrac][255 & (bot >> RED_SHIFT)]
              << RED_SHIFT)
           + ((uint32)scaletable[255 ^ tfrac][255 & (bot >> GREEN_SHIFT)]
              << GREEN_SHIFT)
           + ((uint32)scaletable[255 ^ tfrac][255 & (bot >> BLUE_SHIFT)]
              << BLUE_SHIFT);
}

/* merge_normal() takes ownership of bot.
 * merge_normal() will share ownership of top.
 * Return: may be shared.
 */
static XCF_NOINLINE Tile *
merge_normal(Tile *bot, Tile *top) {
    unsigned i;

    assertTileCompatibility(bot, top);

    /* See if there is an easy winner */
    if ((bot->summary & TILESUMMARY_ALLNULL)
        || (top->summary & TILESUMMARY_ALLFULL)) {
        free_tile(bot);
        return top;
    }
    if (top->summary & TILESUMMARY_ALLNULL) {
        free_tile(top);
        return bot;
    }

    /* Try hard to make top win */
    for (i = 0;; i += 1) {
        if (i == top->count) {
            free_tile(bot);
            return top;
        }
        if (!(NULLALPHA(bot->pixels[i]) || FULLALPHA(top->pixels[i]))) {
            break;
        }
    }

    INIT_SCALETABLE_IF(!(top->summary & TILESUMMARY_CRISP));

    /* Otherwise bot wins, but is forever changed ... */
    if ((top->summary & TILESUMMARY_ALLNULL) == 0) {
        unsigned i;
        invalidateSummary(bot, 0);
        for (i = 0; i < top->count; i += 1) {
            if (!NULLALPHA(top->pixels[i])) {
                if (FULLALPHA(top->pixels[i]) || NULLALPHA(bot->pixels[i])) {
                    bot->pixels[i] = top->pixels[i];
                } else {
                    bot->pixels[i] =
                        composite_one(bot->pixels[i], top->pixels[i]);
                }
            }
        }
    }
    free_tile(top);
    return bot;
}

#define exotic_combinator static inline unsigned XCF_CONST_FN

exotic_combinator
ucombine_ADDITION(uint8 bot, uint8 top) {
    return bot + top > 255 ? 255 : bot + top;
}

exotic_combinator
ucombine_SUBTRACT(uint8 bot, uint8 top) {
    return top > bot ? 0 : bot - top;
}

exotic_combinator
ucombine_LIGHTEN_ONLY(uint8 bot, uint8 top) {
    return top > bot ? top : bot;
}

exotic_combinator
ucombine_DARKEN_ONLY(uint8 bot, uint8 top) {
    return top < bot ? top : bot;
}

exotic_combinator
ucombine_DIFFERENCE(uint8 bot, uint8 top) {
    return top > bot ? top - bot : bot - top;
}

exotic_combinator
ucombine_MULTIPLY(uint8 bot, uint8 top) {
    return scaletable[bot][top];
}

exotic_combinator
ucombine_DIVIDE(uint8 bot, uint8 top) {
    int result = (int)bot*256 / (1 + top);
    return result >= 256 ? 255 : result;
}

exotic_combinator
ucombine_SCREEN(uint8 bot, uint8 top) {
    /* An inverted version of "multiply" */
    return 255 ^ scaletable[255 - bot][255 - top];
}

exotic_combinator
ucombine_OVERLAY(uint8 bot, uint8 top) {
    return scaletable[bot][bot]
           + 2*scaletable[top][scaletable[bot][255 - bot]];
    /* This strange formula is equivalent to
     *   (1-top)*(bot^2) + top*(1-(1-top)^2)
     * that is, the top value is used to interpolate between
     * the self-multiply and the self-screen of the bottom.
     */
    /* Note: This is exactly what the "Soft light" effect also
     * does, though with different code in the Gimp.
     */
}

exotic_combinator
ucombine_DODGE(uint8 bot, uint8 top) {
    return ucombine_DIVIDE(bot, 255 - top);
}

exotic_combinator
ucombine_BURN(uint8 bot, uint8 top) {
    return 255 - ucombine_DIVIDE(255 - bot, top);
}

exotic_combinator
ucombine_HARDLIGHT(uint8 bot, uint8 top) {
    if (top >= 128) {
        return 255 ^ scaletable[255 - bot][2*(255 - top)];
    } else {
        return scaletable[bot][2*top];
    }
    /* The code that implements "hardlight" in Gimp 2.2.10 has some
     * rounding errors, but this is undoubtedly what is meant.
     */
}

exotic_combinator
ucombine_GRAIN_EXTRACT(uint8 bot, uint8 top) {
    int temp = (int)bot - (int)top + 128;
    if (temp < 0) {
        return 0;
    }
    if (temp >= 256) {
        return 255;
    }
    return temp;
}

exotic_combinator
ucombine_GRAIN_MERGE(uint8 bot, uint8 top) {
    int temp = (int)bot + (int)top - 128;
    if (temp < 0) {
        return 0;
    }
    if (temp >= 256) {
        return 255;
    }
    return temp;
}

typedef struct Hsv {
    enum {
        HUE_RED_GREEN_BLUE,
        HUE_RED_BLUE_GREEN,
        HUE_BLUE_RED_GREEN,
        HUE_BLUE_GREEN_RED,
        HUE_GREEN_BLUE_RED,
        HUE_GREEN_RED_BLUE
    } hue;
    unsigned ch1;
    unsigned ch2;
    unsigned ch3;
} Hsv;

static void
RGBtoHSV(Rgba rgb, Hsv *hsv) {
    unsigned RED = (uint8)(rgb >> RED_SHIFT);
    unsigned GREEN = (uint8)(rgb >> GREEN_SHIFT);
    unsigned BLUE = (uint8)(rgb >> BLUE_SHIFT);
#define HEXTANT(b, m, t)                                                       \
  hsv->ch1 = b, hsv->ch2 = m, hsv->ch3 = t, hsv->hue = HUE_##b##_##m##_##t
    if (GREEN <= RED) {
        if (BLUE <= RED) {
            if (GREEN <= BLUE) {
                HEXTANT(GREEN, BLUE, RED);
            } else {
                HEXTANT(BLUE, GREEN, RED);
            }
        } else {
            HEXTANT(GREEN, RED, BLUE);
        }
    } else if (BLUE <= RED) {
        HEXTANT(BLUE, RED, GREEN);
    } else if (BLUE <= GREEN) {
        HEXTANT(RED, BLUE, GREEN);
    } else {
        HEXTANT(RED, GREEN, BLUE);
    }
#undef HEXTANT
}

/* merge_exotic() destructively updates bot.
 * merge_exotic() reads but does not free top.
 */
static void XCF_NOINLINE
merge_exotic(Tile *bot, Tile *top, enum GimpLayerModeEffects mode) {
    unsigned i;

    assertTileCompatibility(bot, top);
    if (bot->summary & TILESUMMARY_ALLNULL) {
        return;
    }
    if (top->summary & TILESUMMARY_ALLNULL) {
        return;
    }

    ASSERT_EQ(bot->refcount, 1);
    /* The transparency status of bot never changes */

    INIT_SCALETABLE_IF(1);

    for (i = 0; i < top->count; i += 1) {
        uint32 RED;
        uint32 GREEN;
        uint32 BLUE;
        if (NULLALPHA(bot->pixels[i]) || NULLALPHA(top->pixels[i])) {
            continue;
        }
#define UNIFORM(mode)                                                          \
  case GIMP_##mode##_MODE:                                                     \
    RED = ucombine_##mode(bot->pixels[i] >> RED_SHIFT,                         \
                          top->pixels[i] >> RED_SHIFT);                        \
    GREEN = ucombine_##mode(bot->pixels[i] >> GREEN_SHIFT,                     \
                            top->pixels[i] >> GREEN_SHIFT);                    \
    BLUE = ucombine_##mode(bot->pixels[i] >> BLUE_SHIFT,                       \
                           top->pixels[i] >> BLUE_SHIFT);                      \
    break;
        switch (mode) {
        case GIMP_NORMAL_MODE:
        case GIMP_DISSOLVE_MODE:
            FatalUnexpected("Normal and Dissolve mode can't happen here!");
            UNIFORM(ADDITION);
            UNIFORM(SUBTRACT);
            UNIFORM(LIGHTEN_ONLY);
            UNIFORM(DARKEN_ONLY);
            UNIFORM(DIFFERENCE);
            UNIFORM(MULTIPLY);
            UNIFORM(DIVIDE);
            UNIFORM(SCREEN);
        case GIMP_SOFTLIGHT_MODE: /* A synonym for "overlay"! */
            UNIFORM(OVERLAY);
            UNIFORM(DODGE);
            UNIFORM(BURN);
            UNIFORM(HARDLIGHT);
            UNIFORM(GRAIN_EXTRACT);
            UNIFORM(GRAIN_MERGE);
        case GIMP_HUE_MODE:
        case GIMP_SATURATION_MODE:
        case GIMP_VALUE_MODE:
        case GIMP_COLOR_MODE: {
            static Hsv hsvTop;
            static Hsv hsvBot;
            RGBtoHSV(top->pixels[i], &hsvTop);
            if (mode == GIMP_HUE_MODE && hsvTop.ch1 == hsvTop.ch3) {
                continue;
            }
            RGBtoHSV(bot->pixels[i], &hsvBot);
            if (mode == GIMP_VALUE_MODE) {
                if (hsvBot.ch3) {
                    hsvBot.ch1 = (hsvBot.ch1*hsvTop.ch3 + hsvBot.ch3 / 2)
                                 / hsvBot.ch3;
                    hsvBot.ch2 = (hsvBot.ch2*hsvTop.ch3 + hsvBot.ch3 / 2)
                                 / hsvBot.ch3;
                    hsvBot.ch3 = hsvTop.ch3;
                } else {
                    hsvBot.ch1 = hsvBot.ch2 = hsvBot.ch3 = hsvTop.ch3;
                }
            } else {
                unsigned mfNum;
                unsigned mfDenom;
                if (mode == GIMP_HUE_MODE || mode == GIMP_COLOR_MODE) {
                    mfNum = hsvTop.ch2 - hsvTop.ch1;
                    mfDenom = hsvTop.ch3 - hsvTop.ch1;
                    hsvBot.hue = hsvTop.hue;
                } else {
                    mfNum = hsvBot.ch2 - hsvBot.ch1;
                    mfDenom = hsvBot.ch3 - hsvBot.ch1;
                }
                if (mode == GIMP_SATURATION_MODE) {
                    if (hsvTop.ch3 == 0) {
                        hsvBot.ch1 = hsvBot.ch3; /* Black has no saturation */
                    } else {
                        hsvBot.ch1 = (hsvTop.ch1*hsvBot.ch3 + hsvTop.ch3 / 2)
                                     / hsvTop.ch3;
                    }
                } else if (mode == GIMP_COLOR_MODE) {
                    /* GIMP_COLOR_MODE works in HSL space instead of HSV. We
                     * must transfer H and S, keeping the L = ch1+ch3 of the
                     * bottom pixel, but the S we transfer works differently
                     * from the S in HSV.
                     */
                    unsigned L = hsvTop.ch1 + hsvTop.ch3;
                    unsigned sNum = hsvTop.ch3 - hsvTop.ch1;
                    unsigned sDenom = L < 256 ? L : 510 - L;
                    if (sDenom == 0) {
                        sDenom = 1; /* sNum will be 0 */
                    }
                    L = hsvBot.ch1 + hsvBot.ch3;
                    if (L < 256) {
                        /* Ideally we want to compute L/2*(1-sNum/sDenom)
                         * But shuffle this a bit so we can use integer
                         * arithmetic. The "-1" in the rounding prevents us from
                         * ending up with ch1 > ch3.
                         */
                        hsvBot.ch1 =
                            (L*(sDenom - sNum) + sDenom - 1) / (2*sDenom);
                        hsvBot.ch3 = L - hsvBot.ch1;
                    } else {
                        /* Here our goal is 255 - (510-L)/2*(1-sNum/sDenom) */
                        unsigned numerator =
                            (510 - L)*(sDenom - sNum) + sDenom - 1;
                        hsvBot.ch3 = 255 - numerator/(2*sDenom);
                        hsvBot.ch1 = L - hsvBot.ch3;
                    }
                    ASSERT_LE(hsvBot.ch3, 255);
                    ASSERT_GE_VAR(hsvBot.ch3, hsvBot.ch1);
                }
                if (mfDenom == 0) {
                    hsvBot.ch2 = hsvBot.ch1;
                } else {
                    unsigned numerator =
                        mfNum*(hsvBot.ch3 - hsvBot.ch1) + mfDenom/2;
                    hsvBot.ch2 = hsvBot.ch1 + numerator/mfDenom;
                }
            }
            switch (hsvBot.hue) {
#define HEXTANT(b, m, t)                                                       \
  case HUE_##b##_##m##_##t:                                                    \
    b = hsvBot.ch1;                                                            \
    m = hsvBot.ch2;                                                            \
    t = hsvBot.ch3;                                                            \
    break;
                HEXTANT(RED, GREEN, BLUE);
                HEXTANT(RED, BLUE, GREEN);
                HEXTANT(BLUE, RED, GREEN);
                HEXTANT(BLUE, GREEN, RED);
                HEXTANT(GREEN, BLUE, RED);
                HEXTANT(GREEN, RED, BLUE);
#undef HEXTANT
            default:
                FatalUnexpected("Hue hextant is %d", hsvBot.hue);
            }
            break;
        }
        default:
            FatalUnsupportedXCF(_("'%s' layer mode"),
                                _(xcf_layer_mode_name(mode)));
        }
        if (FULLALPHA(bot->pixels[i] & top->pixels[i])) {
            bot->pixels[i] = (bot->pixels[i] & (255 << ALPHA_SHIFT))
                             + (RED << RED_SHIFT) + (GREEN << GREEN_SHIFT)
                             + (BLUE << BLUE_SHIFT);
        } else {
            Rgba bp = bot->pixels[i];
            /* In a sane world, the alpha of the top pixel would simply be
             * used to interpolate linearly between the bottom pixel's base
             * color and the effect-computed color.
             * But no! What the Gimp actually does is empirically
             * described by the following (which borrows code from
             * composite_one() that makes no theoretical sense here):
             */
            unsigned tfrac = ALPHA(top->pixels[i]);
            if (!FULLALPHA(bp)) {
                unsigned pseudotop = (tfrac < ALPHA(bp) ? tfrac : ALPHA(bp));
                unsigned alpha =
                    255 ^ scaletable[255 - ALPHA(bp)][255 - pseudotop];
                tfrac = (256*pseudotop - 1) / alpha;
            }
            bot->pixels[i] =
                (bp & (255 << ALPHA_SHIFT))
                  + ((Rgba)scaletable[tfrac][RED] << RED_SHIFT)
                  + ((Rgba)scaletable[tfrac][GREEN] << GREEN_SHIFT)
                  + ((Rgba)scaletable[tfrac][BLUE] << BLUE_SHIFT)
                  + ((Rgba)scaletable[255 ^ tfrac][255 & (bp >> RED_SHIFT)]
                     << RED_SHIFT)
                  + ((Rgba)scaletable[255 ^ tfrac][255 & (bp >> GREEN_SHIFT)]
                     << GREEN_SHIFT)
                  + ((Rgba)scaletable[255 ^ tfrac][255 & (bp >> BLUE_SHIFT)]
                     << BLUE_SHIFT);
        }
    }
    return;
}

static void
dissolveTile(Tile *tile) {
    unsigned i;
    TileSummary summary;

    ASSERT_EQ(tile->refcount, == 1);

    if ((tile->summary & TILESUMMARY_CRISP)) {
        return;
    }

    summary = TILESUMMARY_UPTODATE + TILESUMMARY_ALLNULL + TILESUMMARY_ALLFULL
              + TILESUMMARY_CRISP;
    for (i = 0; i < tile->count; i += 1) {
        if (FULLALPHA(tile->pixels[i])) {
            summary &= ~TILESUMMARY_ALLNULL;
        } else if (NULLALPHA(tile->pixels[i])) {
            summary &= ~TILESUMMARY_ALLFULL;
        } else if (ALPHA(tile->pixels[i]) > (uint32)rand_int() % 0xFF) {
            tile->pixels[i] |= 255 << ALPHA_SHIFT;
            summary &= ~TILESUMMARY_ALLNULL;
        } else {
            tile->pixels[i] = 0;
            summary &= ~TILESUMMARY_ALLFULL;
        }
    }
    tile->summary = summary;
}

static void
roundAlpha(Tile *tile) {
    unsigned i;
    TileSummary summary;
    ASSERT_EQ(tile->refcount, 1);
    if ((tile->summary & TILESUMMARY_CRISP)) {
        return;
    }

    summary = TILESUMMARY_UPTODATE + TILESUMMARY_ALLNULL + TILESUMMARY_ALLFULL
              + TILESUMMARY_CRISP;
    for (i = 0; i < tile->count; i += 1) {
        if (ALPHA(tile->pixels[i]) >= 128) {
            tile->pixels[i] |= 255 << ALPHA_SHIFT;
            summary &= ~TILESUMMARY_ALLNULL;
        } else {
            tile->pixels[i] = 0;
            summary &= ~TILESUMMARY_ALLFULL;
        }
    }
    tile->summary = summary;
}

/* flattenTopdown() shares ownership of top.
 * The return value may be a shared tile.
 */
static Tile *
flattenTopdown(FlattenSpec *spec, Tile *top, unsigned nlayers, Rect *where) {
    Tile *tile;

    while (nlayers > 0) {
        nlayers -= 1;
        if (tile_summary(top) & TILESUMMARY_ALLFULL) {
            return top;
        }

        if (!spec->layers[nlayers].isVisible) {
            continue;
        }

        tile = getLayerTile(&spec->layers[nlayers], where);

        if (tile->summary & TILESUMMARY_ALLNULL) {
            continue; /* Simulate a tail call */
        }

        switch (spec->layers[nlayers].mode) {
        case GIMP_NORMAL_NOPARTIAL_MODE:
            roundAlpha(tile);
            top = merge_normal(tile, top);
            break;
        case GIMP_DISSOLVE_MODE:
            dissolveTile(tile);
            top = merge_normal(tile, top);
            break;
        case GIMP_NORMAL_MODE:
            top = merge_normal(tile, top);
            break;
        default: {
            Tile *below;
            Tile *above;
            unsigned i;
            if (!(top->summary & TILESUMMARY_ALLNULL)) {
                Rgba tile_or = 0;
                invalidateSummary(tile, 0);
                for (i = 0; i < top->count; i += 1) {
                    if (FULLALPHA(top->pixels[i])) {
                        tile->pixels[i] = 0;
                    } else {
                        tile_or |= tile->pixels[i];
                    }
                }
                /* If the tile only has pixels that will be covered by 'top'
                 * anyway, forget it anyway.
                 */
                if (ALPHA(tile_or) == 0) {
                    free_tile(tile);
                    break; /* from the switch, which will continue the while */
                }
            }
            /* Create a dummy top for the layers below this */
            if (top->summary & TILESUMMARY_CRISP) {
                above = fork_tile(top);
            } else {
                TileSummary summary = TILESUMMARY_ALLNULL;
                above = new_tile(*where);
                for (i = 0; i < top->count; i += 1) {
                    if (FULLALPHA(top->pixels[i])) {
                        above->pixels[i] = -1;
                        summary = 0;
                    } else {
                        above->pixels[i] = 0;
                    }
                }
                above->summary =
                    TILESUMMARY_UPTODATE + TILESUMMARY_CRISP + summary;
            }
            below = flattenTopdown(spec, above, nlayers, where);
            if (below->refcount > 1) {
                ASSERT(below == top);
                /* This can only happen if 'below' is a copy of 'top'
                 * THROUGH 'above', which in turn means that none of all
                 * this is visible after all. So just free it and return 'top'.
                 */
                free_tile(below);
                return top;
            }

            merge_exotic(below, tile, spec->layers[nlayers].mode);
            free_tile(tile);
            top = merge_normal(below, top);
            return top;
        }
        }
    }
    return top;
}

static void
addBackground(FlattenSpec *spec, Tile *tile, unsigned ncols) {
    unsigned i;

    if (tile_summary(tile) & TILESUMMARY_ALLFULL) {
        return;
    }

    switch (spec->partial_transparency_mode) {
    case FORBID_PARTIAL_TRANSPARENCY:
        if (!(tile_summary(tile) & TILESUMMARY_CRISP)) {
            FatalGeneric(102,
                         _("Flattened image has partially transparent pixels"));
        }
        break;
    case DISSOLVE_PARTIAL_TRANSPARENCY:
        dissolveTile(tile);
        break;
    case ALLOW_PARTIAL_TRANSPARENCY:
    case PARTIAL_TRANSPARENCY_IMPOSSIBLE:
        break;
    }

    if (spec->default_pixel == CHECKERED_BACKGROUND) {
        INIT_SCALETABLE_IF(!(tile->summary & TILESUMMARY_CRISP));
        for (i = 0; i < tile->count; i += 1) {
            if (!FULLALPHA(tile->pixels[i])) {
                Rgba fillwith = ((i / ncols) ^ (i % ncols)) & 8 ? 0x66 : 0x99;
                fillwith = graytable[fillwith] + (255 << ALPHA_SHIFT);
                if (NULLALPHA(tile->pixels[i])) {
                    tile->pixels[i] = fillwith;
                } else {
                    tile->pixels[i] = composite_one(fillwith, tile->pixels[i]);
                }
            }
        }
        tile->summary =
            TILESUMMARY_UPTODATE + TILESUMMARY_ALLFULL + TILESUMMARY_CRISP;
        return;
    }
    if (!FULLALPHA(spec->default_pixel)) {
        return;
    }

    if (tile_summary(tile) & TILESUMMARY_ALLNULL) {
        fill_tile(tile, spec->default_pixel);
    } else {
        INIT_SCALETABLE_IF(!(tile->summary & TILESUMMARY_CRISP));
        for (i = 0; i < tile->count; i += 1) {
            if (NULLALPHA(tile->pixels[i])) {
                tile->pixels[i] = spec->default_pixel;
            } else if (!FULLALPHA(tile->pixels[i])) {
                tile->pixels[i] =
                    composite_one(spec->default_pixel, tile->pixels[i]);
            }
        }

        tile->summary =
            TILESUMMARY_UPTODATE + TILESUMMARY_ALLFULL + TILESUMMARY_CRISP;
    }
}

void
flattenIncrementally(FlattenSpec *spec, LineCallback callback) {
    Rgba *rows[TILE_HEIGHT];
    unsigned i;
    unsigned y;
    unsigned nrows;
    unsigned ncols;
    Rect where;
    Tile *tile;
    static Tile toptile;

    toptile.count = TILE_HEIGHT*TILE_WIDTH;
    fill_tile(&toptile, 0);

    for (where.t = spec->dim.c.t; where.t < spec->dim.c.b; where.t = where.b) {
        where.b = TILE_TOP(where.t) + TILE_HEIGHT;
        if (where.b > spec->dim.c.b) {
            where.b = spec->dim.c.b;
        }
        nrows = where.b - where.t;
        for (y = 0; y < nrows; y += 1) {
            rows[y] = xcfmalloc(4*(spec->dim.c.r - spec->dim.c.l));
        }

        for (where.l = spec->dim.c.l; where.l < spec->dim.c.r;
             where.l = where.r) {
            where.r = TILE_LEFT(where.l) + TILE_WIDTH;
            if (where.r > spec->dim.c.r) {
                where.r = spec->dim.c.r;
            }
            ncols = where.r - where.l;

            toptile.count = ncols*nrows;
            toptile.refcount = 2; /* For bug checking */
            ASSERT_EQ(toptile.summary,
                      TILESUMMARY_UPTODATE
                      + TILESUMMARY_ALLNULL
                      + TILESUMMARY_CRISP);
            tile = flattenTopdown(spec, &toptile, spec->numLayers, &where);
            toptile.refcount -= 1; /* addBackground may change destructively */
            addBackground(spec, tile, ncols);

            for (i = 0; i < tile->count; i += 1) {
                if (NULLALPHA(tile->pixels[i])) {
                    tile->pixels[i] = 0;
                }
            }
            for (y = 0; y < nrows; y += 1) {
                memcpy64(rows[y] + (where.l - spec->dim.c.l),
                         tile->pixels + y*ncols, ncols*4);
            }

            if (tile == &toptile) {
                fill_tile(&toptile, 0);
            } else {
                free_tile(tile);
            }
        }
        for (y = 0; y < nrows; y += 1) {
            callback(spec->dim.width, rows[y]);
        }
    }
}

static Rgba **collect_pointer;

static void
collector(unsigned num, Rgba *row) {
    (void)num;
    *collect_pointer = row;
    collect_pointer += 1;
}

Rgba **
flatten_all(FlattenSpec *spec) {
    Rgba **rows = xcfmalloc(spec->dim.height*SIZEOF(Rgba *));
    if (verbose_flag) {
        fmt_fprintf(stderr, _("Flattening image ..."));
    }
    collect_pointer = rows;
    flattenIncrementally(spec, collector);
    if (verbose_flag) {
        fmt_fprintf(stderr, "\n");
    }
    return rows;
}

void
shipoutWithCallback(FlattenSpec *spec, Rgba **pixels, LineCallback callback) {
    unsigned i;
    for (i = 0; i < spec->dim.height; i += 1) {
        callback(spec->dim.width, pixels[i]);
    }
    xcffree(pixels);
}

#if TESTING_flatten
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    ASSERT_GE(SIZEOF(XcfPtr), 4);
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_flatten */

#endif /* FLATTEN_C */
