/* XCF 20+ non-destructive layer effects. */

#if !defined(EFFECTS_C)
#define EFFECTS_C

#if !defined(TESTING_effects)
  #if defined(__INCLUDE_LEVEL__) && (__INCLUDE_LEVEL__ == 0)
  #define TESTING_effects 1
  #else
  #define TESTING_effects 0
  #endif
#endif

#include "cbase.h"
#include "xcftools.h"
#include "pixels.h"
#include <math.h>

static inline float *
alpha_at(float *alpha, int64 width, int64 x, int64 y) {
    return alpha + y*width + x;
}

static float *
alloc_alpha(int64 width, int64 height) {
    int64 pixels = width*height;
    float *alpha;

    if (width <= 0 || height <= 0 || pixels > 64000000) {
        FatalUnsupportedXCF("Drop shadow exceeds supported dimensions");
    }
    alpha = xcfmalloc(pixels*SIZEOF(*alpha));
    memset64(alpha, 0, pixels*SIZEOF(*alpha));
    return alpha;
}

static void
morph_alpha(float *src, float *dst, int32 width, int32 height,
            int32 radius, int32 shape, bool grow) {
    for (int32 y = 0; y < height; y += 1) {
        for (int32 x = 0; x < width; x += 1) {
            float result = grow ? 0 : 1;

            for (int32 dy = -radius; dy <= radius; dy += 1) {
                for (int32 dx = -radius; dx <= radius; dx += 1) {
                    int32 xx = x + dx;
                    int32 yy = y + dy;
                    float value = 0;

                    if (shape == 1 && dx*dx + dy*dy > radius*radius) {
                        continue;
                    }
                    if (shape == 2 && abs(dx) + abs(dy) > radius) {
                        continue;
                    }
                    if (xx >= 0 && xx < width && yy >= 0 && yy < height) {
                        value = *alpha_at(src, width, xx, yy);
                    }
                    if (grow && value > result) {
                        result = value;
                    }
                    if (!grow && value < result) {
                        result = value;
                    }
                }
            }
            *alpha_at(dst, width, x, y) = result;
        }
    }
}

static void
blur_alpha(float *src, float *dst, int32 width, int32 height,
           double radius, bool horizontal) {
    int32 range = (int32)ceil(radius*3);
    double norm = 0;
    double *weights = xcfmalloc((range + 1)*SIZEOF(*weights));

    for (int32 k = 0; k <= range; k += 1) {
        weights[k] = exp(-0.5*k*k/(radius*radius));
        norm += (k == 0 ? 1 : 2)*weights[k];
    }
    for (int32 y = 0; y < height; y += 1) {
        for (int32 x = 0; x < width; x += 1) {
            double total = weights[0]**alpha_at(src, width, x, y);

            for (int32 k = 1; k <= range; k += 1) {
                int32 x1 = x;
                int32 x2 = x;
                int32 y1 = y;
                int32 y2 = y;

                if (horizontal) {
                    x1 = x - k;
                    x2 = x + k;
                } else {
                    y1 = y - k;
                    y2 = y + k;
                }

                if (x1 >= 0 && y1 >= 0) {
                    total += weights[k]**alpha_at(src, width, x1, y1);
                }
                if (x2 < width && y2 < height) {
                    total += weights[k]**alpha_at(src, width, x2, y2);
                }
            }
            *alpha_at(dst, width, x, y) = total / norm;
        }
    }
    xcffree(weights);
}

void
prepare_layer_effects(XcfLayer *layer) {
    XcfEffect *active = NULL;
    XcfEffect *effect;
    int32 pad;
    int64 width;
    int64 height;
    float *scratch;
    int32 grow;
    Rect region;
    double reach;

    for (XcfEffect *effect = layer->effects; effect; effect = effect->next) {
        if (!effect->visible) {
            continue;
        }
        if (active) {
            FatalUnsupportedXCF("Multiple active layer effects on '%s'",
                                layer->name);
        }
        active = effect;
    }
    if (active == NULL) {
        return;
    }
    effect = active;
    if (!strequal(effect->operation, "gegl:dropshadow")) {
        FatalUnsupportedXCF("Unsupported layer effect '%s' (%s)",
                            effect->name, effect->operation);
    }
    if (effect->mode != 28 && effect->mode != 0) {
        FatalUnsupportedXCF("Unsupported drop shadow layer mode %u",
                            effect->mode);
    }
    if (effect->composite_mode != 1 || effect->region != 1) {
        FatalUnsupportedXCF("Unsupported composite settings");
    }
    if (!isfinite(effect->radius) || !isfinite(effect->grow_radius)
        || !isfinite(effect->x) || !isfinite(effect->y)
        || !isfinite(effect->opacity)
        || !isfinite(effect->shadow_opacity)
        || effect->radius < 0 || effect->radius > 100
        || effect->grow_radius < -100 || effect->grow_radius > 100
        || effect->x < -4096 || effect->x > 4096
        || effect->y < -4096 || effect->y > 4096
        || effect->grow_shape < 0 || effect->grow_shape > 2) {
        FatalUnsupportedXCF("Invalid or unsupported drop shadow parameters");
    }
    for (int32 i = 0; i < 4; i += 1) {
        if (!isfinite(effect->color[i]) || effect->color[i] < 0
            || effect->color[i] > 1) {
            FatalUnsupportedXCF("Unsupported drop shadow color");
        }
    }
    reach = effect->radius*3;
    if (effect->grow_radius > 0) {
        reach += effect->grow_radius;
    }
    pad = (int32)ceil(reach) + 3;
    width = (int64)layer->dim.width + 2*pad;
    height = (int64)layer->dim.height + 2*pad;
    grow = (int32)ceil(fabs(effect->grow_radius));
    if (width > INT32_MAX || height > INT32_MAX) {
        FatalUnsupportedXCF("Drop shadow dimensions overflow");
    }
    effect->cache_bounds.l = layer->dim.c.l - pad;
    effect->cache_bounds.t = layer->dim.c.t - pad;
    effect->cache_bounds.r = effect->cache_bounds.l + width;
    effect->cache_bounds.b = effect->cache_bounds.t + height;
    effect->alpha = alloc_alpha(width, height);
    for (region.t = layer->dim.c.t; region.t < layer->dim.c.b;
         region.t = region.b) {
        region.b = region.t + TILE_HEIGHT;
        if (region.b > layer->dim.c.b) {
            region.b = layer->dim.c.b;
        }
        for (region.l = layer->dim.c.l; region.l < layer->dim.c.r;
             region.l = region.r) {
            Tile *tile;
            int32 tw;
            int32 th;

            region.r = region.l + TILE_WIDTH;
            if (region.r > layer->dim.c.r) {
                region.r = layer->dim.c.r;
            }
            tile = read_drawable_tile(&layer->dim, &layer->pixels, region);
            tw = region.r - region.l;
            th = region.b - region.t;
            for (int32 j = 0; j < th; j += 1) {
                for (int32 i = 0; i < tw; i += 1) {
                    int64 x = i + region.l - layer->dim.c.l + pad;
                    int64 y = j + region.t - layer->dim.c.t + pad;
                    Rgba *row = tile->pixels + j*tw;

                    *alpha_at(effect->alpha, width, x, y) =
                        ALPHA(row[i]) / 255.0f;
                }
            }
            free_tile(tile);
        }
    }
    if (grow > 0 || effect->radius > 0) {
        scratch = alloc_alpha(width, height);
        if (grow > 0) {
            morph_alpha(effect->alpha, scratch, (int32)width,
                        (int32)height, grow, effect->grow_shape,
                        effect->grow_radius > 0);
            memcpy64(effect->alpha, scratch,
                     width*height*SIZEOF(*scratch));
        }
        if (effect->radius > 0) {
            blur_alpha(effect->alpha, scratch, (int32)width,
                       (int32)height, effect->radius, true);
            blur_alpha(scratch, effect->alpha, (int32)width,
                       (int32)height, effect->radius, false);
        }
        xcffree(scratch);
    }
}

static double
sample_shadow(XcfEffect *effect, double x, double y) {
    int64 width = effect->cache_bounds.r - effect->cache_bounds.l;
    int64 height = effect->cache_bounds.b - effect->cache_bounds.t;
    double fx = x - effect->x - effect->cache_bounds.l;
    double fy = y - effect->y - effect->cache_bounds.t;
    int64 xx;
    int64 yy;
    double ax;
    double ay;
    double a00;
    double a01;
    double a10;
    double a11;

    if (fx < 0 || fy < 0 || fx >= width - 1 || fy >= height - 1) {
        return 0;
    }
    xx = (int64)fx;
    yy = (int64)fy;
    ax = fx - xx;
    ay = fy - yy;
    a00 = *alpha_at(effect->alpha, width, xx, yy);
    a01 = *alpha_at(effect->alpha, width, xx + 1, yy);
    a10 = *alpha_at(effect->alpha, width, xx, yy + 1);
    a11 = *alpha_at(effect->alpha, width, xx + 1, yy + 1);
    return (a00*(1 - ax) + a01*ax)*(1 - ay)
           + (a10*(1 - ax) + a11*ax)*ay;
}

static Rgba
shadow_composite(Rgba base, XcfEffect *effect, double alpha) {
    if (alpha < 0) {
        alpha = 0;
    } else if (alpha > 1) {
        alpha = 1;
    }
    uint32 sa = (uint32)(alpha*255 + 0.5);
    uint32 ba = ALPHA(base);
    uint32 oa = ba + (255 - ba)*sa/255;
    Rgba output = oa;
    int32 shifts[3] = {RED_SHIFT, GREEN_SHIFT, BLUE_SHIFT};

    if (oa == 0) {
        return 0;
    }
    for (int32 i = 0; i < 3; i += 1) {
        uint32 src = (base >> shifts[i]) & 255;
        uint32 shadow = (uint32)(255*effect->color[i] + 0.5);
        uint32 part = src*ba*255 + shadow*sa*(255 - ba);
        uint32 color = (part + oa*255/2)/(oa*255);

        if (color > 255) {
            color = 255;
        }
        output |= color << shifts[i];
    }
    return output;
}

void
apply_dropshadow_tile(XcfLayer *layer, Tile *data, Rect *where) {
    int32 width = where->r - where->l;
    int32 height = where->b - where->t;

    for (XcfEffect *effect = layer->effects; effect; effect = effect->next) {
        Tile *mask = NULL;

        if (!effect->visible || effect->alpha == NULL) {
            continue;
        }
        if (effect->mask.tileptrs) {
            mask = read_drawable_tile(&effect->mask_dim, &effect->mask, *where);
        }
        invalidateSummary(data, 0);
        for (int32 j = 0; j < height; j += 1) {
            for (int32 i = 0; i < width; i += 1) {
                int32 index = j*width + i;
                double alpha = sample_shadow(effect, where->l + i,
                                             where->t + j);

                alpha *= effect->opacity*effect->shadow_opacity
                         *effect->color[3];
                if (mask) {
                    alpha *= (ALPHA(mask->pixels[index]) / 255.0)
                             *effect->mask_opacity;
                }
                if (alpha > 0) {
                    data->pixels[index] = shadow_composite(data->pixels[index],
                                                           effect, alpha);
                }
            }
        }
        if (mask) {
            free_tile(mask);
        }
    }
}

#if TESTING_effects
#define CBASE_IMPLEMENT 1
#include "cbase.h"

int main(void) {
    ASSERT_GE(SIZEOF(XcfEffect), SIZEOF(void *));
    exit(EXIT_SUCCESS);
}
#endif /* TESTING_effects */

#endif /* EFFECTS_C */
