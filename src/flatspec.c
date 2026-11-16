/* Public domain: see PUBLIC_DOMAIN_NOTICES.md (Henning Makholm). */

#if !defined(FLATSPEC_C)
#define FLATSPEC_C

#if !defined(TESTING_flatspec)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_flatspec 1
  #else
  #define TESTING_flatspec 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"
#include "flatten.h"

void
init_flatspec(FlattenSpec *spec) {
    spec->window_mode = USE_CANVAS;
    spec->default_pixel = PERHAPS_ALPHA_CHANNEL;
    spec->numLayers = 0;
    spec->layers = NULL;
    spec->transmap_filename = NULL;
    spec->output_filename = "-";
    spec->out_color_mode = COLOR_BY_CONTENTS;
    spec->partial_transparency_mode = ALLOW_PARTIAL_TRANSPARENCY;
    spec->process_in_memory = 0;
    spec->gimpish_indexed = 1;
}

void
add_layer_request(FlattenSpec *spec, char *layer) {
    if (spec->numLayers == INT32_MAX) {
        FatalGeneric(20, _("Too many requested layers"));
    }
    spec->layers = realloc2(spec->layers, spec->numLayers,
                            spec->numLayers + 1, SIZEOF(*spec->layers));
    spec->layers[spec->numLayers].name = layer;
    spec->layers[spec->numLayers].mode = (enum GimpLayerModeEffects)-1;
    spec->layers[spec->numLayers].opacity = 9999;
    spec->layers[spec->numLayers].hasMask = -1;
    spec->numLayers += 1;
}

XcfLayer *
last_layer_spec(FlattenSpec *spec, char *option) {
    if (spec->numLayers == 0) {
        FatalGeneric(20,
                     _("The %s option must follow a layer name on the "
                       "command line"),
                     option);
    }
    return spec->layers + (spec->numLayers - 1);
}

static enum out_color_mode
color_by_layers(FlattenSpec *spec) {
    bool colormap_is_colored = false;
    enum out_color_mode grayish;
    int32 i;

    if (spec->default_pixel == CHECKERED_BACKGROUND) {
        grayish = COLOR_GRAY;
    } else {
        int32 degrayed = degray_pixel(spec->default_pixel);
        if (degrayed < 0) {
            return COLOR_RGB;
        }
        if (spec->gimpish_indexed && (degrayed == 0 || degrayed == 255)) {
            grayish = COLOR_MONO;
        } else {
            grayish = COLOR_GRAY;
        }
    }
    for (i = 0; i < (int32)colormap_length; i += 1) {
        if (colormap[i] == NEWALPHA(0, 0) || colormap[i] == NEWALPHA(-1, 0)) {
            continue;
        }
        if (degray_pixel(colormap[i]) == -1) {
            colormap_is_colored = true;
            break;
        }
        grayish = COLOR_GRAY;
    }
    for (i = 0; i < spec->numLayers; i += 1) {
        switch (spec->layers[i].type) {
        case GIMP_RGB_IMAGE:
        case GIMP_RGBA_IMAGE:
            return COLOR_RGB;
        case GIMP_GRAY_IMAGE:
        case GIMP_GRAYA_IMAGE:
            grayish = COLOR_GRAY;
            break;
        case GIMP_INDEXED_IMAGE:
        case GIMP_INDEXEDA_IMAGE:
            if (colormap_is_colored) {
                return COLOR_RGB;
            }
            break;
        }
    }
    return grayish;
}

void
complete_flatspec(FlattenSpec *spec, ColorGuesser guess_callback) {
    int32 i;
    bool any_partial = false;

    /* Find the layers to convert.
     */
    if (spec->numLayers == 0) {
        spec->layers = XCF.layers;
        spec->numLayers = XCF.numLayers;
    } else {
        for (i = 0; i < spec->numLayers; i += 1) {
            enum GimpLayerModeEffects mode;
            int32 opacity;
            int32 hasMask;
            int32 j;

            for (j = 0;; j += 1) {
                if (j == XCF.numLayers) {
                    FatalGeneric(22, _("The image has no layer called '%s'"),
                                 spec->layers[i].name);
                }
                if (strequal((char *)spec->layers[i].name,
                             (char *)XCF.layers[j].name)) {
                    break;
                }
            }
            mode = spec->layers[i].mode;
            opacity = spec->layers[i].opacity;
            hasMask = spec->layers[i].hasMask;
            if (mode == (enum GimpLayerModeEffects)-1) {
                mode = XCF.layers[j].mode;
            }
            if (opacity == 9999) {
                opacity = XCF.layers[j].opacity;
            }
            if (hasMask == -1) {
                hasMask = XCF.layers[j].hasMask;
            }
            if (hasMask && !XCF.layers[j].hasMask
                && XCF.layers[j].mask.hierarchy == 0) {
                FatalGeneric(22, _("Layer '%s' has no layer mask to enable"),
                             spec->layers[i].name);
            }
            spec->layers[i] = XCF.layers[j];
            spec->layers[i].mode = mode;
            spec->layers[i].opacity = opacity;
            spec->layers[i].hasMask = hasMask;
            spec->layers[i].isVisible = 1;
        }
    }

    /* Force the mode of the lowest visible layer to be Normal or Dissolve.
     * That may not be logical, but the Gimp does it
     */
    for (i = 0; i < spec->numLayers; i += 1) {
        if (spec->layers[i].isVisible) {
            if (spec->layers[i].mode != GIMP_DISSOLVE_MODE) {
                spec->layers[i].mode = GIMP_NORMAL_MODE;
            }
            break;
        }
    }

    /* Mimic the Gimp's behavior on indexed layers */
    if (XCF.type == GIMP_INDEXED && spec->gimpish_indexed) {
        for (i = 0; i < spec->numLayers; i += 1) {
            if (spec->layers[i].mode != GIMP_DISSOLVE_MODE) {
                spec->layers[i].mode = GIMP_NORMAL_NOPARTIAL_MODE;
            }
        }
    } else {
        spec->gimpish_indexed = 0;
    }

    /* compute dimensions of the window */
    if (spec->window_mode == AUTOCROP) {
        bool first = true;
        for (i = 0; i < spec->numLayers; i += 1) {
            if (spec->layers[i].isVisible) {
                computeDimensions(&spec->layers[i].dim);
                if (first) {
                    spec->dim = spec->layers[i].dim;
                    first = false;
                } else {
                    if (spec->dim.c.l > spec->layers[i].render_bounds.l) {
                        spec->dim.c.l = spec->layers[i].render_bounds.l;
                    }
                    if (spec->dim.c.r < spec->layers[i].render_bounds.r) {
                        spec->dim.c.r = spec->layers[i].render_bounds.r;
                    }
                    if (spec->dim.c.t > spec->layers[i].render_bounds.t) {
                        spec->dim.c.t = spec->layers[i].render_bounds.t;
                    }
                    if (spec->dim.c.b < spec->layers[i].render_bounds.b) {
                        spec->dim.c.b = spec->layers[i].render_bounds.b;
                    }
                }
            }
        }
        if (first) {
            spec->window_mode = USE_CANVAS;
        } else {
            int64 width = spec->dim.c.r - spec->dim.c.l;
            int64 height = spec->dim.c.b - spec->dim.c.t;
            if (width < 0 || height < 0
                || width > UINT32_MAX || height > UINT32_MAX) {
                FatalBadXCF("Layer bounds exceed supported dimensions");
            }
            spec->dim.width = (uint32)width;
            spec->dim.height = (uint32)height;
        }
    }
    if (spec->window_mode != AUTOCROP) {
        if ((spec->window_mode & MANUAL_OFFSET) == 0) {
            spec->dim.c.t = spec->dim.c.l = 0;
        }
        if ((spec->window_mode & MANUAL_CROP) == 0) {
            spec->dim.height = XCF.height;
            spec->dim.width = XCF.width;
        }
    }
    computeDimensions(&spec->dim);

    /* Turn off layers that we don't hit at all */
    for (i = 0; i < spec->numLayers; i += 1) {
        if (spec->layers[i].isVisible
            && disjointRects(spec->dim.c, spec->layers[i].render_bounds)) {
            spec->layers[i].isVisible = 0;
        }
    }

    /* See if there is a completely covering layer somewhere in the stack */
    /* Also check if partial transparency is possible */
    for (i = spec->numLayers; i > 0;) {
        i -= 1;
        if (!spec->layers[i].isVisible) {
            continue;
        }
        if ((spec->layers[i].type != GIMP_RGB_IMAGE
            && spec->layers[i].type != GIMP_GRAY_IMAGE
            && spec->layers[i].type != GIMP_INDEXED_IMAGE)) {
            if (spec->layers[i].mode == GIMP_NORMAL_MODE) {
                any_partial = true;
            }
        } else if (isSubrect(spec->dim.c, spec->layers[i].dim.c)
                   && !spec->layers[i].hasMask
                   && (spec->layers[i].mode == GIMP_NORMAL_MODE
                       || spec->layers[i].mode == GIMP_NORMAL_NOPARTIAL_MODE
                       || spec->layers[i].mode == GIMP_DISSOLVE_MODE)) {
            /* This layer fills out the entire image.
             * Turn off anly lower layers, and note that we cannot have
             * transparency at all.
             */
            while (i) {
                i -= 1;
                spec->layers[i].isVisible = 0;
            }
            if (spec->default_pixel != FORCE_ALPHA_CHANNEL) {
                spec->default_pixel = NEWALPHA(colormap[0], 255);
            }
            any_partial = false;
            break;
        }
    }
    if (spec->partial_transparency_mode == ALLOW_PARTIAL_TRANSPARENCY
        && (!any_partial || ALPHA(spec->default_pixel) >= 128)) {
        spec->partial_transparency_mode = PARTIAL_TRANSPARENCY_IMPOSSIBLE;
    }

    /* Initialize layers and print overview if we're verbose */
    for (i = spec->numLayers; i > 0;) {
        i -= 1;
        if (spec->layers[i].isVisible) {
            init_layer(&spec->layers[i]);
            if (verbose_flag) {
                XcfLayer *layer = &spec->layers[i];
                int64 dx = layer->dim.c.l - spec->dim.c.l;
                int64 dy = layer->dim.c.t - spec->dim.c.t;
                fmt_fprintf(stderr, "%ux%u%+lld%+lld %s %s",
                                    layer->dim.width, layer->dim.height,
                                    dx, dy, _(showGimpImageType(layer->type)),
                                    _(xcf_layer_mode_name(layer->mode)));
                if (spec->layers[i].opacity < 255) {
                    fmt_fprintf(stderr, "/%02d%%",
                                        spec->layers[i].opacity*100 / 255);
                }
                if (XCF.layers[i].hasMask) {
                    fmt_fprintf(stderr, _("/mask"));
                }
                fmt_fprintf(stderr, " %s\n", spec->layers[i].name);
            }
        }
    }

    /* Resolve color mode unless we wait until we have the entire image */
    if (spec->out_color_mode == COLOR_BY_CONTENTS && !spec->process_in_memory) {
        if (guess_callback) {
            spec->out_color_mode = guess_callback(spec, NULL);
        }
        if (spec->out_color_mode == COLOR_BY_CONTENTS) {
            spec->out_color_mode = color_by_layers(spec);
        }
    }
}

void
analyse_colormode(FlattenSpec *spec, Rgba **allPixels,
                  ColorGuesser guess_callback) {
    uint32 x;
    uint32 y;
    int32 status;
    /* 8 - looking for any transparency
     * 4 - looking for partially transparent pixels
     * 2 - looking for pixels other than black and white
     * 1 - looking for colored pixels
     */
    int32 known_absent = 0;
    int32 assume_present = 0;

    if (spec->out_color_mode == COLOR_BY_CONTENTS && guess_callback) {
        spec->out_color_mode = guess_callback(spec, allPixels);
    }

    if (spec->out_color_mode == COLOR_RGB) {
        assume_present |= 3;
    }
    if (spec->out_color_mode == COLOR_INDEXED) {
        assume_present |= 3;
    }
    if (spec->out_color_mode == COLOR_GRAY) {
        assume_present |= 2;
    }
    switch (color_by_layers(spec)) {
    case COLOR_GRAY:
        known_absent |= 1;
        break;
    case COLOR_MONO:
        known_absent |= 3;
        break;
    default:
        break;
    }
    if (spec->partial_transparency_mode == DISSOLVE_PARTIAL_TRANSPARENCY
        || spec->partial_transparency_mode == PARTIAL_TRANSPARENCY_IMPOSSIBLE) {
        known_absent |= 4;
    }
    if (ALPHA(spec->default_pixel) >= 128) {
        known_absent |= 12;
    } else if (spec->default_pixel == FORCE_ALPHA_CHANNEL) {
        assume_present |= 8;
    }

    status = 15 - (known_absent | assume_present);

    for (y = 0; status && y < spec->dim.height; y += 1) {
        Rgba *row = allPixels[y];
        if (status & 3) {
            /* We're still interested in color */
            for (x = 0; status && x < spec->dim.width; x += 1) {
                if (NULLALPHA(row[x])) {
                    status &= ~8;
                } else {
                    Rgba full = row[x] | (255 << ALPHA_SHIFT);
                    if (!FULLALPHA(row[x])) {
                        status &= ~12;
                    }
                    if (full != NEWALPHA(0, 255)
                        && full != NEWALPHA(-1, 255)) {
                        if (degray_pixel(row[x]) != -1) {
                            status &= ~2; /* gray */
                        } else {
                            status &= ~3; /* color */
                        }
                    }
                }
            }
        } else {
            /* Not interested in color */
            for (x = 0; status && x < spec->dim.width; x += 1) {
                if (NULLALPHA(row[x])) {
                    status &= ~8;
                } else if (!FULLALPHA(row[x])) {
                    status &= ~12;
                }
            }
        }
    }

    status |= known_absent;

    switch (spec->out_color_mode) {
    case COLOR_INDEXED: /* The caller takes responsibility */
    case COLOR_RGB:     /* Everything is fine. */
        break;
    case COLOR_GRAY:
        if ((status & 1) == 0) {
            FatalGeneric(
                103,
                _("Grayscale output selected, but colored pixel(s) found"));
        }
        break;
    case COLOR_MONO:
        if ((status & 2) == 0) {
            FatalGeneric(103,
                         _("Monochrome output selected, but not all pixels "
                           "are black or white"));
        }
        break;
    case COLOR_BY_FILENAME: /* Should not happen ... */
    case COLOR_BY_CONTENTS:
        if ((status & 1) == 0) {
            spec->out_color_mode = COLOR_RGB;
        } else if ((status & 2) == 0) {
            spec->out_color_mode = COLOR_GRAY;
        } else {
            spec->out_color_mode = COLOR_MONO;
        }
        break;
    }

    if ((status & 12) == 12) { /* No transparency found */
        spec->default_pixel = NEWALPHA(colormap[0], 255);
    } else if ((status & 12) == 4) {
        spec->partial_transparency_mode = PARTIAL_TRANSPARENCY_IMPOSSIBLE;
    }
}

#if TESTING_flatspec
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    ASSERT_GE(SIZEOF(XcfPtr), 4);
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_flatspec */

#endif /* FLATSPEC_C */
