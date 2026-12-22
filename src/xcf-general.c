/* Generic functions for reading XCF files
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

#if !defined(XCF_GENERAL_C)
#define XCF_GENERAL_C

#if !defined(TESTING_xcf_general)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_xcf_general 1
  #else
  #define TESTING_xcf_general 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"
#if defined(HAVE_ICONV)
#include <iconv.h>
#elif !defined(ICONV_CONST)
#define ICONV_CONST const
#endif

uint8 *xcf_file = NULL;
XcfPtr xcf_length;
int use_utf8 = 0;

XcfPtr
xcf_offset(XcfPtr addr, int spaceafter) {
    XcfPtr apparent;

    xcfCheckspace(addr, xcfPsz, "(xcfOffset)");
    apparent = xcfP(addr);
    xcfCheckspace(apparent, spaceafter,
                  "Too large offset (%llX) at position %llX",
                  (uint64)apparent, (uint64)addr);
    return apparent;
}

int
xcf_next_prop(XcfPtr *master, XcfPtr *body) {
    XcfPtr ptr = *master;
    uint32 length;
    uint32 minlength;
    int64 total;
    enum PropType type;

    xcfCheckspace(ptr, 8, "(property header)");
    type = xcfL(ptr);
    length = xcfL(ptr + 4);

    switch (type) {
    case PROP_COLORMAP: {
        uint32 ncolors;

        xcfCheckspace(ptr + 8, 4, "(colormap length)");
        ncolors = xcfL(ptr + 8);
        if (ncolors > 256) {
            FatalBadXCF("Colormap has %u entries", ncolors);
        }
        /* Older Gimp versions wrote the wrong colormap length. The reader
         * consumed three bytes per color instead of trusting the length.
         */
        length = 4 + 3*ncolors;
        minlength = length;
        break;
    }
    case PROP_COMPRESSION:
        minlength = 1;
        break;
    case PROP_OPACITY:
    case PROP_VISIBLE:
    case PROP_APPLY_MASK:
    case PROP_MODE:
        minlength = 4;
        break;
    case PROP_OFFSETS:
        minlength = 8;
        break;
    default:
        minlength = 0;
        break;
    }

    if (length < minlength) {
        FatalBadXCF("Short %s property at %llX (%u<%u)",
                    showPropType(type), (uint64)ptr, length, minlength);
    }

    // Calculate in a signed wide type so malformed lengths cannot wrap.
    total = 8 + (int64)length;
    if (type != PROP_END) {
        total += 8;
    }
    if (total > INT32_MAX) {
        FatalBadXCF("Overlong property at %llX", (uint64)ptr);
    }
    xcfCheckspace(ptr, (int32)total, "Overlong property at %llX", (uint64)ptr);

    *body = ptr + 8;
    *master = ptr + 8 + length;
    return type;
}

char *
xcf_string(XcfPtr ptr, XcfPtr *after) {
    int64 length;
    int64 i;
    char *utf8master;

    xcfCheckspace(ptr, 4, "(string length)");
    length = xcfL(ptr);
    ptr += 4;
    if (length > INT32_MAX) {
        FatalBadXCF("Overlong string at %llX", (uint64)(ptr - 4));
    }
    xcfCheckspace(ptr, (int32)length, "(string)");
    utf8master = (char *)(xcf_file + ptr);
    if (after) {
        *after = ptr + length;
    }
    if ((length == 0) || (utf8master[length - 1] != 0)) {
        FatalBadXCF("String at %llX not zero-terminated", (uint64)(ptr - 4));
    }
    length -= 1;

    if (use_utf8) {
        return utf8master;
    }

    /* The local character set includes ASCII. Convert only when needed. */
    for (i = 0; i < length; i += 1) {
        if (utf8master[i] == 0) {
            FatalBadXCF("String at %llX has embedded zeroes",
                        (uint64)(ptr - 4));
        }
        if ((int8)utf8master[i] < 0) {
            break;
        }
    }
    if (i == length) {
        return utf8master;
    }

#if defined(HAVE_ICONV)
    {
        int64 targetsize = length + 1;
        bool sloppy_translation = false;
        iconv_t cd = iconv_open("//TRANSLIT", "UTF-8");

        if (cd == (iconv_t)(-1)) {
            cd = iconv_open("", "UTF-8");
            sloppy_translation = true;
        }
        if (cd != (iconv_t)(-1)) {
            while (true) {
                char *buffer = xcfmalloc(targetsize);
                ICONV_CONST char *inbuf = utf8master;
                char *outbuf = buffer;
                size_t incount = (size_t)length;
                size_t outcount = (size_t)targetsize;

                while (true) {
                    size_t result = iconv(cd, &inbuf, &incount, &outbuf,
                                          &outcount);

                    if ((result == (size_t)-1) && (errno == EILSEQ)
                        && sloppy_translation && (incount > 0)
                        && (outcount > 0)) {
                        *outbuf = '?';
                        outbuf += 1;
                        outcount -= 1;
                        // Skip the invalid character and continuation bytes.
                        do {
                            inbuf += 1;
                            incount -= 1;
                        } while ((incount > 0) && ((int8)*inbuf < 0));
                        continue;
                    }
                    if (result != (size_t)-1) {
                        if (outcount == 0) {
                            errno = E2BIG;
                        } else {
                            *outbuf = 0;
                            iconv_close(cd);
                            return buffer;
                        }
                    }
                    break;
                }
                if ((errno == EILSEQ) || (errno == EINVAL)) {
                    FatalBadXCF("Bad UTF-8 encoding '%s' at %llX", inbuf,
                                (uint64)(ptr + (inbuf - utf8master)));
                }
                if (errno == E2BIG) {
                    if (targetsize > INT64_MAX - 1 - (int64)incount) {
                        FatalBadXCF("Layer name is too long");
                    }
                    targetsize += 1 + (int64)incount;
                    xcffree(buffer);
                    continue;
                }
                FatalUnexpected("!iconv on layer name at %llX", (uint64)ptr);
            }
        }
    }
#endif
    {
        static bool warned = false;

        if (!warned) {
            fmt_fprintf(stderr,
                        _("Warning: one or more layer names could not be\n"
                          "         translated to the local character set.\n"));
            warned = true;
        }
    }
    return utf8master;
}

/* ****************************************************************** */

void
computeDimensions(TileDimensions *d) {
    int64 right = d->c.l + d->width;
    int64 bottom = d->c.t + d->height;
    int64 tilesx = ((int64)d->width + TILE_WIDTH - 1) / TILE_WIDTH;
    int64 tilesy = ((int64)d->height + TILE_HEIGHT - 1) / TILE_HEIGHT;
    int64 ntiles = tilesx*tilesy;

    // Prevent overflow in row allocations and later tile-table bounds checks.
    if (right > INT32_MAX/4) {
        fmt_fprintf(stderr, "Width is too large (%lld)! "
                            "Stopping execution...\n", right);
        exit(EXIT_FAILURE);
    }
    if (bottom > INT32_MAX/4) {
        fmt_fprintf(stderr, "Height is too large (%lld)! "
                            "Stopping execution...\n", bottom);
        exit(EXIT_FAILURE);
    }
    if (ntiles > (INT32_MAX/xcfPsz - 1)) {
        FatalBadXCF("Too many tiles (%lld)", ntiles);
    }

    d->c.r = right;
    d->c.b = bottom;
    d->tilesx = (uint32)tilesx;
    d->tilesy = (uint32)tilesy;
    d->ntiles = (uint32)ntiles;
    return;
}

XcfImage XCF;

enum GimpLayerModeEffects
xcf_decode_layer_mode(uint32 value, int version) {
    if (version < 9 || value <= GIMP_COLOR_ERASE_MODE) {
        return (enum GimpLayerModeEffects)value;
    }
    if (value == 28) {
        return GIMP_NORMAL_MODE;
    }
    if (value > INT32_MAX - XCF_MODERN_MODE_OFFSET) {
        return (enum GimpLayerModeEffects)INT32_MAX;
    }
    return (enum GimpLayerModeEffects)(value + XCF_MODERN_MODE_OFFSET);
}

char *
xcf_layer_mode_name(enum GimpLayerModeEffects mode) {
    static char *modern_names[39] = {
        "Overlay", "Hue (LCH)", "Chroma (LCH)", "Color (LCH)",
        "Lightness (LCH)", "Normal", "Behind", "Multiply", "Screen",
        "Difference", "Addition", "Subtract", "Darken only",
        "Lighten only", "Hue (HSV)", "Saturation (HSV)", "Color (HSL)",
        "Value (HSV)", "Divide", "Dodge", "Burn", "Hard light",
        "Soft light", "Grain extract", "Grain merge", "Vivid light",
        "Pin light", "Linear light", "Hard mix", "Exclusion",
        "Linear burn", "Luma darken only", "Luma lighten only",
        "Luminance", "Color erase", "Erase", "Merge", "Split",
        "Pass through",
    };
    static char unknown[64];
    int32 value = (int32)mode - XCF_MODERN_MODE_OFFSET;

    if (value >= 23 && value <= 61) {
        return modern_names[value - 23];
    }
    if ((int32)mode >= XCF_MODERN_MODE_OFFSET) {
        fmt_snprintf(unknown, SIZEOF(unknown), "(GimpLayerMode:%d)", value);
        return unknown;
    }
    return showGimpLayerModeEffects(mode);
}

static double
xcf_float(XcfPtr ptr) {
    uint32 bits;
    float value;

    xcfCheckspace(ptr, 4, "(XCF float)");
    bits = xcfL(ptr);
    memcpy64(&value, &bits, SIZEOF(value));
    return value;
}

static void
xcf_effect_argument(XcfEffect *effect, XcfPtr ptr, uint32 length) {
    XcfPtr end = ptr + length;
    char *name;

    if (length < 4 || xcfL(ptr) > length - 4) {
        FatalBadXCF("Invalid effect argument name");
    }
    name = xcf_string(ptr, &ptr);
    uint32 type;
    double value;

    if (ptr > end || end - ptr < 4) {
        FatalBadXCF("Short effect argument");
    }
    type = xcfL(ptr);
    ptr += 4;
    if (strequal(name, "color")) {
        if (type != 8) {
            FatalUnsupportedXCF("Unexpected effect color argument type");
        }
        {
            char *format;
            uint32 count;
            double components[4] = {0, 0, 0, 1,};
            int32 n;

            if (ptr > end || end - ptr < 4
                || xcfL(ptr) > end - ptr - 4) {
                FatalBadXCF("Invalid effect color format");
            }
            format = xcf_string(ptr, &ptr);
            if (ptr > end || end - ptr < 4) {
                FatalBadXCF("Short effect color");
            }
            count = xcfL(ptr);
            ptr += 4;
            if (count > end - ptr || count % 4 != 0 || count > 16) {
                FatalBadXCF("Invalid effect color data");
            }
            n = count / 4;
            for (int32 i = 0; i < n; i += 1) {
                uint32 bits;
                float component;
                XcfPtr at = ptr + 4*i;

                xcfCheckspace(at, 4, "(effect color float)");
                bits = (uint32)xcf_file[at] | ((uint32)xcf_file[at + 1] << 8)
                       | ((uint32)xcf_file[at + 2] << 16)
                       | ((uint32)xcf_file[at + 3] << 24);
                memcpy64(&component, &bits, SIZEOF(component));
                components[i] = component;
            }
            if (strequal(format, "HSV float")
                || strequal(format, "HSVA float")) {
                double hue = components[0]*6;
                double sat = components[1];
                double val = components[2];
                double chroma = val*sat;
                double mid;
                double r = 0;
                double g = 0;
                double b = 0;
                int32 sector;

                // HSV hue is cyclic; floats are stored in native byte order.
                if (hue < 0 || hue > 6 || sat < 0 || sat > 1) {
                    FatalUnsupportedXCF("Unsupported drop shadow HSV color");
                }
                sector = (int32)hue;
                if (sector >= 6) {
                    sector = 0;
                }
                mid = chroma*(1 - (hue - (int32)hue));
                if (sector == 0) { r = chroma; g = chroma - mid; }
                if (sector == 1) { r = mid; g = chroma; }
                if (sector == 2) { g = chroma; b = chroma - mid; }
                if (sector == 3) { g = mid; b = chroma; }
                if (sector == 4) { r = chroma - mid; b = chroma; }
                if (sector == 5) { r = chroma; b = mid; }
                effect->color[0] = r + val - chroma;
                effect->color[1] = g + val - chroma;
                effect->color[2] = b + val - chroma;
            } else if (strequal(format, "R'G'B'A float")
                       || strequal(format, "RGBA float")
                       || strequal(format, "R'G'B' float")
                       || strequal(format, "RGB float")) {
                for (int32 i = 0; i < 3; i += 1) {
                    effect->color[i] = components[i];
                }
            } else {
                FatalUnsupportedXCF("Unsupported drop shadow color format '%s'",
                                    format);
            }
            effect->color[3] = n == 4 ? components[3] : 1;
        }
        return;
    }

    if (end - ptr != 4 || (type != 3 && type != 1 && type != 5)) {
        FatalUnsupportedXCF("Unsupported drop shadow argument '%s'", name);
    }
    value = type == 3 ? xcf_float(ptr) : (int32)xcfL(ptr);
    if (strequal(name, "x")) {
        effect->x = value;
    } else if (strequal(name, "y")) {
        effect->y = value;
    } else if (strequal(name, "radius")) {
        effect->radius = value;
    } else if (strequal(name, "grow-radius")) {
        effect->grow_radius = value;
    } else if (strequal(name, "grow-shape")) {
        effect->grow_shape = (int32)value;
    } else if (strequal(name, "opacity")) {
        effect->shadow_opacity = value;
    } else {
        FatalUnsupportedXCF("Unknown drop shadow argument '%s'", name);
    }
}

static XcfEffect *
xcf_read_effect(XcfPtr ptr) {
    XcfEffect *effect = xcfmalloc(SIZEOF(*effect));
    XcfPtr data;
    int32 type;

    *effect = (XcfEffect){0};
    effect->name = xcf_string(ptr, &ptr);
    xcf_string(ptr, &ptr);
    effect->operation = xcf_string(ptr, &ptr);
    if (XCF.version >= 22) {
        effect->version = xcf_string(ptr, &ptr);
    }
    effect->visible = true;
    effect->mode = 28;
    effect->composite_mode = 1;
    effect->region = 1;
    effect->opacity = 1;
    effect->shadow_opacity = 0.5;
    effect->radius = 10;
    effect->grow_shape = 1;
    effect->color[3] = 1;
    effect->mask_opacity = 1;
    while ((type = xcf_next_prop(&ptr, &data)) != PROP_END) {
        uint32 length = xcfL(data - 4);

        if ((type == PROP_VISIBLE || type == PROP_MODE
             || type == PROP_FLOAT_OPACITY || type == PROP_FILTER_REGION
             || type == PROP_COMPOSITE_MODE) && length < 4) {
            FatalBadXCF("Short layer effect property");
        }
        switch (type) {
        case PROP_VISIBLE:
            effect->visible = xcfL(data) != 0;
            break;
        case PROP_MODE:
            effect->mode = xcfL(data);
            break;
        case PROP_FLOAT_OPACITY:
            effect->opacity = xcf_float(data);
            break;
        case PROP_FILTER_REGION:
            effect->region = xcfL(data);
            break;
        case PROP_COMPOSITE_MODE:
            effect->composite_mode = xcfL(data);
            break;
        case PROP_FILTER_ARGUMENT:
            if (strequal(effect->operation, "gegl:dropshadow")) {
                xcf_effect_argument(effect, data, length);
            }
            break;
        default:
            break;
        }
    }
    effect->mask.hierarchy = xcf_offset(ptr, 8);
    effect->mask.tileptrs = NULL;
    if (effect->mask.hierarchy != 0) {
        XcfPtr channel = effect->mask.hierarchy;

        effect->mask_dim.width = xcfL(channel);
        effect->mask_dim.height = xcfL(channel + 4);
        effect->mask_dim.c.l = 0;
        effect->mask_dim.c.t = 0;
        channel += 8;
        xcf_string(channel, &channel);
        while ((type = xcf_next_prop(&channel, &data)) != PROP_END) {
            uint32 length = xcfL(data - 4);

            if ((type == PROP_OFFSETS && length < 8)
                || ((type == PROP_OPACITY || type == PROP_FLOAT_OPACITY)
                    && length < 4)) {
                FatalBadXCF("Short effect mask property");
            }
            if (type == PROP_OFFSETS) {
                effect->mask_dim.c.l = (int32)xcfL(data);
                effect->mask_dim.c.t = (int32)xcfL(data + 4);
            } else if (type == PROP_FLOAT_OPACITY) {
                effect->mask_opacity = xcf_float(data);
            } else if (type == PROP_OPACITY) {
                effect->mask_opacity = xcfL(data) / 255.0;
            }
        }
        computeDimensions(&effect->mask_dim);
    }
    return effect;
}

void
getBasicXcfInfo(void) {
    XcfPtr ptr;
    XcfPtr data;
    XcfPtr layerfile;
    enum PropType type;
    int32 i;

    xcfCheckspace(0, 14 + 7*4, "(very short)");
    if (STREQUAL((char *)xcf_file, 13, "gimp xcf file")
        && (xcf_file[13] == 0)) {
        XCF.version = 0;
    } else if (BEGINS_WITH((char *)xcf_file, 14, "gimp xcf v")
               && (xcf_file[13] == 0)) {
        llong version;
        int32 count = parse_integer((char *)xcf_file + 10, 3, &version);

        if ((count <= 0) || (count > 3) || (xcf_file[10 + count] != 0)
            || (version < 0) || (version > INT32_MAX)) {
            FatalBadXCF(_("Not an XCF file at all (magic not recognized)"));
        }
        XCF.version = (int32)version;
    } else {
        FatalBadXCF(_("Not an XCF file at all (magic not recognized)"));
    }

    if (!((XCF.version >= 0) && (XCF.version <= 3))
        && !((XCF.version >= 7) && (XCF.version <= 12))) {
        fmt_fprintf(stderr,
                    _("Warning: XCF version %d not supported "
                      "(trying anyway...)\n"),
                    XCF.version);
    }

    XCF.compression = COMPRESS_NONE;
    XCF.colormapptr = 0;

    ptr = 14;
    XCF.width = xcfL(ptr);
    ptr += 4;
    XCF.height = xcfL(ptr);
    ptr += 4;
    XCF.type = xcfL(ptr);
    ptr += 4;
    XCF.pformat = GIMP_PRECISION_U8_NON_LINEAR;
    if (XCF.version >= 4) {
        XCF.pformat = xcfL(ptr);
        ptr += 4;
    }
    if (XCF.pformat != GIMP_PRECISION_U8_NON_LINEAR) {
        fmt_fprintf(stderr,
                    _("Warning: XCF non-unorm8-gamma pixels format not "
                      "supported (trying anyway...)\n"));
    }

    while ((type = xcf_next_prop(&ptr, &data)) != PROP_END) {
        switch (type) {
        case PROP_COLORMAP:
            XCF.colormapptr = data;
            break;
        case PROP_COMPRESSION:
            XCF.compression = xcf_file[data];
            break;
        default:
            // Unknown properties are permitted by the XCF format.
            break;
        }
    }

    layerfile = ptr;
    XCF.numLayers = 0;
    while (xcf_offset(ptr, 8*4) != 0) {
        if (XCF.numLayers == INT32_MAX) {
            FatalBadXCF("Too many XCF layers");
        }
        XCF.numLayers += 1;
        ptr += xcfPsz;
    }

    XCF.layers = xcfmalloc(XCF.numLayers*SIZEOF(*XCF.layers));
    for (i = 0; i < XCF.numLayers; i += 1) {
        XcfLayer *layer = XCF.layers + i;
        XcfPtr entry = layerfile + xcfPsz*(XCF.numLayers - 1 - i);

        ptr = xcfP(entry);
        layer->mode = GIMP_NORMAL_MODE;
        layer->opacity = 255;
        layer->isVisible = 1;
        layer->hasMask = 0;
        layer->dim.width = xcfL(ptr);
        ptr += 4;
        layer->dim.height = xcfL(ptr);
        ptr += 4;
        layer->type = xcfL(ptr);
        ptr += 4;
        layer->name = xcf_string(ptr, &ptr);
        layer->propptr = ptr;
        layer->isGroup = 0;
        layer->pathLength = 0;
        layer->path = NULL;
        layer->effects = NULL;
        layer->dim.c.l = 0;
        layer->dim.c.t = 0;

        while ((type = xcf_next_prop(&ptr, &data)) != PROP_END) {
            switch (type) {
            case PROP_OPACITY:
                layer->opacity = xcfL(data);
                if (layer->opacity > 255) {
                    layer->opacity = 255;
                }
                break;
            case PROP_VISIBLE:
                layer->isVisible = xcfL(data) != 0;
                break;
            case PROP_APPLY_MASK:
                layer->hasMask = xcfL(data) != 0;
                break;
            case PROP_OFFSETS:
                layer->dim.c.l = (int32)xcfL(data);
                layer->dim.c.t = (int32)xcfL(data + 4);
                break;
            case PROP_MODE:
                layer->mode = xcf_decode_layer_mode(xcfL(data), XCF.version);
                break;
            case PROP_GROUP_ITEM:
                layer->isGroup = 1;
                break;
            case PROP_ITEM_PATH:
                if (ptr - data < 2) {
                    FatalBadXCF("Short item path for layer %s", layer->name);
                }
                layer->pathLength = (uint32)((ptr - data - 2) / 4);
                if (layer->pathLength == 0) {
                    break;
                }
                layer->path = xcfmalloc(layer->pathLength*SIZEOF(*layer->path));
                for (int64 j = 0; j < layer->pathLength; j += 1) {
                    layer->path[j] = xcfL(data + 4*j);
                }
                break;
            default:
                // Ignore properties unknown to this decoder.
                break;
            }
        }
        xcfCheckspace(ptr, 2*xcfPsz, "(end of layer %s)", layer->name);
        layer->pixels.tileptrs = NULL;
        layer->pixels.hierarchy = xcf_offset(ptr, 4*3 + xcfPsz*2);
        layer->mask.tileptrs = NULL;
        layer->mask.hierarchy = xcf_offset(ptr + xcfPsz, 4*3 + xcfPsz*2);

        computeDimensions(&layer->dim);
        layer->render_bounds = layer->dim.c;
        if (XCF.version >= 20) {
            XcfEffect **tail = &layer->effects;
            XcfPtr effect_ptr = ptr + 2*xcfPsz;
            int32 count = 0;

            while (true) {
                XcfPtr offset = xcf_offset(effect_ptr, 4);
                XcfEffect *effect;
                double reach;
                int64 extension;
                int64 dx;
                int64 dy;

                if (offset == 0) {
                    break;
                }
                if (count >= 1024) {
                    FatalBadXCF("Too many layer effects");
                }
                effect = xcf_read_effect(offset);
                *tail = effect;
                tail = &effect->next;
                effect_ptr += xcfPsz;
                count += 1;
                if (!effect->visible
                    || !strequal(effect->operation, "gegl:dropshadow")) {
                    continue;
                }
                reach = effect->grow_radius;
                if (reach < 0) {
                    reach = 0;
                }
                reach += 3*effect->radius;
                if (reach < 0 || reach > 4096
                    || effect->x < -4096 || effect->x > 4096
                    || effect->y < -4096 || effect->y > 4096) {
                    continue;
                }
                extension = (int64)reach + 3;
                dx = (int64)effect->x;
                dy = (int64)effect->y;
                effect->bounds.l = layer->dim.c.l + dx - extension;
                effect->bounds.r = layer->dim.c.r + dx + extension;
                effect->bounds.t = layer->dim.c.t + dy - extension;
                effect->bounds.b = layer->dim.c.b + dy + extension;
                if (effect->bounds.l < layer->render_bounds.l) {
                    layer->render_bounds.l = effect->bounds.l;
                }
                if (effect->bounds.r > layer->render_bounds.r) {
                    layer->render_bounds.r = effect->bounds.r;
                }
                if (effect->bounds.t < layer->render_bounds.t) {
                    layer->render_bounds.t = effect->bounds.t;
                }
                if (effect->bounds.b > layer->render_bounds.b) {
                    layer->render_bounds.b = effect->bounds.b;
                }
            }
        }
    }
    return;
}

#if TESTING_xcf_general
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    ASSERT_GE(SIZEOF(XcfPtr), 4);
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_xcf_general */

#endif /* XCF_GENERAL_C */
