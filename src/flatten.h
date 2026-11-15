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

#if !defined(FLATTEN_H)
#define FLATTEN_H

#include "cbase.h"
#include "xcftools.h"
#include "pixels.h"

#define PERHAPS_ALPHA_CHANNEL (NEWALPHA(0, 1))
#define FORCE_ALPHA_CHANNEL (NEWALPHA(0, 2))
#define CHECKERED_BACKGROUND (NEWALPHA(0, 200))
typedef struct FlattenSpec {
    TileDimensions dim;
    Rgba default_pixel;
    int numLayers;
    XcfLayer *layers;

    const char *transmap_filename;
    const char *output_filename;
    enum out_color_mode {
        COLOR_BY_FILENAME,
        COLOR_BY_CONTENTS,
        COLOR_INDEXED,
        COLOR_RGB,
        COLOR_GRAY,
        COLOR_MONO
    } out_color_mode;
    enum {
        ALLOW_PARTIAL_TRANSPARENCY,
        DISSOLVE_PARTIAL_TRANSPARENCY,
        FORBID_PARTIAL_TRANSPARENCY,
        PARTIAL_TRANSPARENCY_IMPOSSIBLE
    } partial_transparency_mode;
    enum {
        USE_CANVAS = 0,
        MANUAL_OFFSET = 1,
        MANUAL_CROP = 2,
        AUTOCROP = 4
    } window_mode;
    int process_in_memory;
    int gimpish_indexed;
} FlattenSpec;

/* From flatspec.c */

void init_flatspec(FlattenSpec *);

void add_layer_request(FlattenSpec *, char *name);
XcfLayer *last_layer_spec(FlattenSpec *, char *option);

typedef enum out_color_mode (*ColorGuesser)(FlattenSpec *, Rgba **);

/* Call this after processing options, and after opening the XCF file */
void complete_flatspec(FlattenSpec *, ColorGuesser);
void analyse_colormode(FlattenSpec *, Rgba **allPixels, ColorGuesser);

/* From flatten.c */

typedef void (*LineCallback)(unsigned num, Rgba *pixels);
void flattenIncrementally(FlattenSpec *, LineCallback);
Rgba **flatten_all(FlattenSpec *);
void shipoutWithCallback(FlattenSpec *, Rgba **pixels, LineCallback);

#endif /* FLATTEN_H */
