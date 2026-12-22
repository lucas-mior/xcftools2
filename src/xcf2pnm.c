/* Convert xcf files to ppm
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

#if !defined(XCF2PNM_C)
#define XCF2PNM_C

#include "cbase.h"
#include "xcftools.h"
#include "flatten.h"
#if HAVE_GETOPT_H
#include <getopt.h>
#else
#include <unistd.h>
#endif
#if !defined(HAVE_GETOPT_LONG)
#define getopt_long(argc, argv, optstring, l1, l2) getopt(argc, argv, optstring)
#endif

#include "xcf2pnm.oi"

static void
usage(FILE *where) {
    char *usage_text = _("Usage: %s [options] filename.xcf[.gz] [layers]\n");
    fmt_fprintf(where, usage_text, progname);
    fmt_fprintf(where, _("Options:\n"));
    opt_usage(where);
    if (where == stderr) {
        exit(1);
    }
    return;
}

static int suppress_byline;
static FlattenSpec flatspec;
static FILE *outfile = NULL;
static FILE *transfile = NULL;

static void
start_writing(FILE **f, int version) {
    char *format[] = {
        "(format zero)", "PBM-ascii", "PGM-ascii", "PPM-ascii",
        "PBM", "PGM", "PPM",
    };

    if (verbose_flag) {
        if (f == &outfile) {
            char *message = _("Writing converted image as %s\n");
            fmt_fprintf(stderr, message, format[version]);
        } else {
            char *message = _("Writing transparency map as %s\n");
            fmt_fprintf(stderr, message, format[version]);
        }
    }

    if (f == &outfile) {
        *f = openout(flatspec.output_filename);
    } else {
        *f = openout(flatspec.transmap_filename);
    }
    fmt_fprintf(*f, "P%d", version);
    if (!suppress_byline) {
        if (f == &outfile) {
            fmt_fprintf(*f, _(" # Converted by xcf2pnm %s"), PACKAGE_VERSION);
        } else {
            char *message = _(" # Transparency map by xcf2pnm %s");
            fmt_fprintf(*f, message, PACKAGE_VERSION);
        }
    }
    fmt_fprintf(*f, "\n%d %d\n", flatspec.dim.width, flatspec.dim.height);
    if (version != 4) {
        fmt_fprintf(*f, "255\n");
    }
    return;
}

int
put_pbm_row(FILE *file, unsigned num, Rgba *pixels, Rgba mask) {
    unsigned out;
    unsigned i;
    int bitsleft = 8;
    out = 0;
    for (i = 0; i < num; i += 1) {
        out <<= 1;
        if ((pixels[i] & mask) == 0) {
            out += 1; /* 1 is black */
        } else if ((pixels[i] & mask) != mask) {
            return 0;
        }
        bitsleft -= 1;
        if (bitsleft == 0) {
            putc(out, file);
            out = 0;
            bitsleft = 8;
        }
    }
    if (bitsleft < 8) {
        putc(out << bitsleft, file);
    }
    return 1;
}

static void
callback_common(unsigned num, Rgba *pixels) {
    if (flatspec.transmap_filename) {
        if (flatspec.partial_transparency_mode == ALLOW_PARTIAL_TRANSPARENCY) {
            unsigned i;
            if (transfile == NULL) {
                start_writing(&transfile, 5);
            }
            for (i = 0; i < num; i += 1) {
                putc(ALPHA(pixels[i]), transfile);
            }
        } else {
            if (transfile == NULL) {
                start_writing(&transfile, 4);
            }
            /* Partial transparency should have been caught in the flattener,
             * so just extract a single byte.
             */
            put_pbm_row(transfile, num, pixels, (Rgba)1 << ALPHA_SHIFT);
        }
    } else if (ALPHA(flatspec.default_pixel) < 128) {
        unsigned i;
        for (i = 0; i < num; i += 1) {
            if (!FULLALPHA(pixels[i])) {
                FatalGeneric(100,
                             _("Transparency found, but -a option not given"));
            }
        }
    }
    xcffree(pixels);
    return;
}

static void
ppm_callback(unsigned num, Rgba *pixels) {
    unsigned i;
    if (outfile == NULL) {
        start_writing(&outfile, 6);
    }
    for (i = 0; i < num; i += 1) {
        putc((pixels[i] >> RED_SHIFT) & 0xFF, outfile);
        putc((pixels[i] >> GREEN_SHIFT) & 0xFF, outfile);
        putc((pixels[i] >> BLUE_SHIFT) & 0xFF, outfile);
    }
    callback_common(num, pixels);
    return;
}

static void
pgm_callback(unsigned num, Rgba *pixels) {
    unsigned i;
    if (outfile == NULL) {
        start_writing(&outfile, 5);
    }
    for (i = 0; i < num; i += 1) {
        int gray = degray_pixel(pixels[i]);
        if (gray == -1) {
            FatalGeneric(
                103,
                _("Grayscale output selected, but colored pixel(s) found"));
        }
        putc(gray, outfile);
    }
    callback_common(num, pixels);
    return;
}

static void
pbm_callback(unsigned num, Rgba *pixels) {
    if (outfile == NULL) {
        start_writing(&outfile, 4);
    }
    if (!put_pbm_row(outfile, num, pixels,
                     ((Rgba)255 << RED_SHIFT) + ((Rgba)255 << GREEN_SHIFT)
                         + ((Rgba)255 << BLUE_SHIFT))) {
        FatalGeneric(103, _("Monochrome output selected, but not all pixels "
                            "are black or white"));
    }
    callback_common(num, pixels);
    return;
}

static enum out_color_mode
guess_color_mode(char *string) {
    int32 length = strlen32(string);
    if (length < 3) {
        return COLOR_BY_FILENAME;
    }

    string += length - 3;
    if (strequal(string, "ppm")) {
        return COLOR_RGB;
    }
    if (strequal(string, "pgm")) {
        return COLOR_GRAY;
    }
    if (strequal(string, "pbm")) {
        return COLOR_MONO;
    }
    return COLOR_BY_FILENAME;
}

static LineCallback
select_callback(void) {
    if (flatspec.transmap_filename && ALPHA(flatspec.default_pixel) >= 128) {
        FatalGeneric(101, _("The -a option was given, "
                            "but the image has no transparency"));
    }

    switch (flatspec.out_color_mode) {
    default:
    case COLOR_RGB:
        return &ppm_callback;
    case COLOR_GRAY:
        return &pgm_callback;
    case COLOR_MONO:
        return &pbm_callback;
    }
}

int
main(int argc, char **argv) {
    int option;
    char *unzipper = NULL;
    char *infile = NULL;

    setlocale(LC_ALL, "");
    progname = argv[0];
    nls_init();

    if (argc <= 1) {
        gpl_blurb();
    }

    init_flatspec(&flatspec);
    flatspec.out_color_mode = COLOR_BY_FILENAME;
    while ((option = getopt_long(argc, argv, "-@#" OPTSTRING, longopts, NULL))
           >= 0) {
        switch (option) {
#define OPTION(char, long, desc, man) case char:
#include "options.i"
        case 1:
            if (infile) {
                add_layer_request(&flatspec, optarg);
            } else {
                infile = optarg;
            }
            break;
        case '?':
            usage(stderr);
        case '@':
            /* Non-documented option for build-time test */
            suppress_byline = 1;
            break;
        case '#':
            /* Non-documented option for xcfview */
            flatspec.default_pixel = CHECKERED_BACKGROUND;
            break;
        default:
            FatalUnexpected("Getopt(_long) unexpectedly returned '%c'", option);
        }
    }
    if (infile == NULL) {
        usage(stderr);
    }

    int32 output_length = strlen32(flatspec.output_filename);
    if (flatspec.out_color_mode == COLOR_BY_FILENAME
        && output_length > 4
        && flatspec.output_filename[output_length - 4] == '.') {
        flatspec.out_color_mode = guess_color_mode(flatspec.output_filename);
    }

    /* If the output filename was not enough cue, see if we're running
     * through a symlink/hardlink that gives the required output format
     */
    if (flatspec.out_color_mode == COLOR_BY_FILENAME
        && strlen32(progname) > 3) {
        flatspec.out_color_mode = guess_color_mode(progname);
    }

    if (flatspec.out_color_mode == COLOR_BY_FILENAME) {
        flatspec.out_color_mode = COLOR_BY_CONTENTS;
    }

    read_or_mmap_xcf(infile, unzipper);
    getBasicXcfInfo();
    init_colormap();

    complete_flatspec(&flatspec, NULL);
    if (flatspec.process_in_memory) {
        Rgba **allPixels = flatten_all(&flatspec);
        analyse_colormode(&flatspec, allPixels, NULL);
        shipoutWithCallback(&flatspec, allPixels, select_callback());
    } else {
        flattenIncrementally(&flatspec, select_callback());
    }
    closeout(outfile, flatspec.output_filename);
    closeout(transfile, flatspec.transmap_filename);
    return 0;
}

#endif /* XCF2PNM_C */
