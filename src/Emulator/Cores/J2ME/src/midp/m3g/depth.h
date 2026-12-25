/* Internal window-depth iterator. Each raster band owns a separate plane. */
#ifndef NJ_M3G_DEPTH_H
#define NJ_M3G_DEPTH_H

#include "nj2me/nj_types.h"
#include <math.h>
#include <stdint.h>

static inline nj_s4 sw_depth_key(double key, int clamp)
{
    if (!clamp) return (nj_s4)key;
    if (key != key) return 0;
    if (key <= 1.0) return 1;
    if (key >= 16777216.0) return 16777216;
    return (nj_s4)key;
}

/* Q32 puts the key and fraction in separate RV32 registers. Convert the
 * plane once per triangle, including the vertical step. Retain a lazy
 * reference row for the uncommon cases requiring exact double rounding. */
typedef struct {
    double row, dx, dy;
    int reference_y, clamp, fast;
    int64_t fixed, step_x, step_y;
} m3g_z_plane;

typedef struct {
    m3g_z_plane *plane;
    int64_t fixed, step;
    double value;
    int skip, y, fast;
} m3g_z;

static inline void m3g_z_prepare(m3g_z_plane *p, double row, double dx, double dy,
                                 double low, double high, int width, int height, int clamp)
{
    p->row = row;
    p->dx = dx;
    p->dy = dy;
    p->reference_y = 0;
    p->clamp = clamp;
    /* The bounding-box extrema also bound every intermediate row and
     * horizontal displacement. Check slopes separately for one-pixel boxes. */
    p->fast = width <= 2048 && height <= 2048 &&
              low >= -33554432.0 && high <= 33554432.0 &&
              fabs(dx) <= 67108864.0 && fabs(dy) <= 67108864.0 && isfinite(row);
    if (p->fast) {
        p->fixed = (int64_t)(row * 4294967296.0);
        p->step_x = (int64_t)(dx * 4294967296.0);
        p->step_y = (int64_t)(dy * 4294967296.0);
    }
}

static inline double m3g_z_reference(m3g_z_plane *p, int y, int skip)
{
    while (p->reference_y < y) {
        p->row += p->dy;
        ++p->reference_y;
    }
    return p->row + p->dx * (double)skip;
}

static inline void m3g_z_begin(m3g_z *z, m3g_z_plane *p, int y, int skip)
{
    z->plane = p;
    z->y = y;
    z->skip = skip;
    z->fast = p->fast;
    if (p->fast) {
        z->fixed = p->fixed + y * p->step_y + skip * p->step_x;
        z->step = p->step_x;
    } else {
        z->value = m3g_z_reference(p, y, skip);
    }
}

/* A tie can occur repeatedly (e.g. an exactly integral slope). Replay
 * the prefix just once, then keep stepping doubles for the rest of the row. */
static nj_s4 m3g_z_slow(m3g_z *z, int index)
{
    m3g_z_plane *p = z->plane;
    if (z->fast) {
        z->value = m3g_z_reference(p, z->y, z->skip);
        for (int i = 0; i < index; ++i) z->value += p->dx;
        z->fast = 0;
    }
    nj_s4 key = sw_depth_key(z->value, p->clamp);
    z->value += p->dx;
    return key;
}

/* Reversed keys: an equal depth passes. A single hole anywhere along
 * the scanline must keep it alive. Stop at the first possible write. */
static inline int m3g_z_hidden(const nj_s4 *stored, int count, nj_s4 key)
{
    while (count >= 4) {
        if (stored[0] <= key || stored[1] <= key ||
            stored[2] <= key || stored[3] <= key) return 0;
        stored += 4;
        count -= 4;
    }
    while (count-- > 0) if (*stored++ <= key) return 0;
    return 1;
}

static inline nj_s4 m3g_z_next(m3g_z *z, int index)
{
    /* At most 4096 increments. Inside +/-2^25 each double addition
     * rounds by <= 2^-28 and Q32 truncates by < 2^-32 per step. The
     * 2^-15 guard also covers the one multiply/add at the span start. */
    const uint32_t guard = 1u << 17;
    if (z->fast && (uint32_t)z->fixed - guard < 0u - 2u * guard) {
        int64_t v = z->fixed;
        z->fixed += z->step;
        if (z->plane->clamp) {
            if (v < 0) return 1;
            if (v >= (INT64_C(16777216) << 32)) return 16777216;
            if (v < (INT64_C(1) << 32)) return 1;
        }
        return (nj_s4)((uint64_t)v >> 32);
    }
    return m3g_z_slow(z, index);
}
#endif
