/* A program that extracts metadata from an XCF file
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

#if !defined(XCFINFO_C)
#define XCFINFO_C

#include "cbase.h"
#include "xcftools.h"
#if HAVE_GETOPT_H
#include <getopt.h>
#else
#include <unistd.h>
#endif
#if !defined(HAVE_GETOPT_LONG)
#define getopt_long(argc, argv, optstring, l1, l2) getopt(argc, argv, optstring)
#endif

#include "xcfinfo.oi"

static void
usage(FILE *where) {
    fmt_fprintf(where, _("Usage: %s [options] filename.xcf[.gz]\n"), progname);
    fmt_fprintf(where, _("Options:\n"));
    opt_usage(where);
    if (where == stderr) {
        exit(1);
    }
    return;
}

static void
print_layer_path(int32 layer_index, char *path_separator) {
    uint32 depth;
    int32 i;

    if (layer_index < 0 || layer_index >= XCF.numLayers) {
        FatalBadXCF("Invalid layer index %d", layer_index);
    }

    depth = XCF.layers[layer_index].pathLength;
    if (depth == 0) {
        return;
    }

    for (i = layer_index + 1; i < XCF.numLayers; i += 1) {
        if (XCF.layers[i].pathLength == depth - 1) {
            break;
        }
    }

    if (i == XCF.numLayers) {
        FatalBadXCF("No parent for layer %d", layer_index);
    }

    print_layer_path(i, path_separator);
    fmt_printf("%s%s", path_separator, XCF.layers[i].name);
    return;
}

int
main(int argc, char **argv) {
    int32 i;
    int32 option;
    char *unzipper = NULL;
    char *infile = NULL;
    char *pathSeparator = "|";

    setlocale(LC_ALL, "");
    progname = argv[0];
    nls_init();

    if (argc <= 1) {
        gpl_blurb();
    }

    while ((option = getopt_long(argc, argv, "-" OPTSTRING, longopts, NULL))
           >= 0) {
        switch (option) {
#define OPTION(char, long, desc, man) case char:
#include "options.i"
        case 1:
            if (infile) {
                FatalGeneric(20,
                             _("Only one XCF file per command line, please"));
            }
            infile = optarg;
            break;
        case '?':
            usage(stderr);
        default:
            FatalUnexpected("Getopt(_long) unexpectedly returned '%c'", option);
        }
    }
    if (infile == NULL) {
        usage(stderr);
    }

    read_or_mmap_xcf(infile, unzipper);
    getBasicXcfInfo();
    fmt_printf(_("Version %d, %dx%d %s, %d layers, compressed %s\n"),
               XCF.version, XCF.width, XCF.height,
               _(showGimpImageBaseType(XCF.type)), XCF.numLayers,
               _(showXcfCompressionType(XCF.compression)));
    for (i = XCF.numLayers - 1; i >= 0; i -= 1) {
        fmt_printf("%c %dx%d%+lld%+lld %s %s",
                   XCF.layers[i].isVisible ? '+' : '-', XCF.layers[i].dim.width,
                   XCF.layers[i].dim.height, XCF.layers[i].dim.c.l,
                   XCF.layers[i].dim.c.t,
                   _(showGimpImageType(XCF.layers[i].type)),
                   _(xcf_layer_mode_name(XCF.layers[i].mode)));
        if (XCF.layers[i].opacity < 255) {
            fmt_printf("/%02d%%", XCF.layers[i].opacity*100 / 255);
        }
        if (XCF.layers[i].hasMask) {
            fmt_printf(_("/mask"));
        }
        if (XCF.layers[i].isGroup) {
            fmt_printf(_("/group"));
        }

        fmt_printf(" ");

        if (XCF.version > 2) {
            print_layer_path(i, pathSeparator);
            fmt_printf("%s", pathSeparator);
        }

        fmt_printf("%s\n", XCF.layers[i].name);
        for (XcfEffect *effect = XCF.layers[i].effects; effect;
             effect = effect->next) {
            fmt_printf("    %c effect %s (%s)%s\n",
                       effect->visible ? '+' : '-', effect->name,
                       effect->operation,
                       effect->mask.hierarchy ? "/mask" : "");
        }
    }

    return 0;
}

#endif /* XCFINFO_C */
