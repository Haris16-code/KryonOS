/*
 * nano_j2me - nj_gfx.c
 *
 * Software rasterizer for javax.microedition.lcdui.Graphics: every primitive
 * MIDP needs, drawn straight into a linear pixel buffer.  Read nj_gfx.h first;
 * this file fixes the conventions the API leaves open.
 *
 * CONVENTIONS AND RESOLVED SPEC AMBIGUITIES
 * -----------------------------------------
 * Coordinate system (MIDP, Graphics.html):
 *   - A pixel is the unit square, so the rectangle (x, y, w, h) *filled* by
 *     fillRect covers exactly w*h pixels, columns x..x+w-1, rows y..y+h-1.
 *   - DRAW operations are one pixel bigger, exactly as the MIDP javadoc says
 *     ("drawRect ... will cover an area (width + 1) pixels wide by
 *     (height + 1) pixels tall"): drawRect/drawRoundRect/drawArc cover the
 *     box [x, x+w] x [y, y+h].  w == 0 or h == 0 therefore still draws a
 *     degenerate line, while w < 0 or h < 0 draws nothing.  Fill primitives
 *     treat w <= 0 or h <= 0 as "nothing".
 *   - Angles are MIDP degrees: 0 at 3 o'clock, positive counter-clockwise
 *     (so 90 is 12 o'clock on a y-down screen).  They are *parametric*
 *     angles, which is what makes "45 degrees always falls on the line from
 *     the centre of the ellipse to the upper right corner of the bounding
 *     rectangle" true for a non-square bounding box: a point at angle `a` is
 *     (cx + a_axis*cos a, cy - b_axis*sin a).
 *   - fillArc fills the PIE WEDGE bounded by the arc and the two radii from
 *     the centre to the arc endpoints (javadoc, fillArc).
 *   - drawRoundRect/fillRoundRect arcWidth/arcHeight are the FULL width and
 *     height of the corner arcs (diameters), not radii; they are clamped to
 *     the rectangle, and rw <= 0 or rh <= 0 degrades to a plain rectangle.
 *
 * Translation and clipping:
 *   - All user coordinates are offset by (translate_x, translate_y).
 *   - The clip is stored in DEVICE space, always intersected with the surface
 *     bounds, and is never moved by nj_gfx_translate() (MIDP: "Operations on
 *     the coordinate system, such as translate(), do not modify the clip").
 *   - nj_gfx_set_clip() takes USER coordinates and converts by adding the
 *     current translate before intersecting, matching Graphics.setClip();
 *     nj_gfx_clip_rect() intersects the existing clip with a user rectangle.
 *
 * Robustness:
 *   - Every coordinate is widened to 64-bit before arithmetic.  Rectangles are
 *     clipped before any pixel loop runs, so loops are bounded by the clip
 *     (i.e. the surface) even for coordinates like INT_MIN or +/-100000.
 *   - Shape arithmetic (line/triangle/ellipse) clamps coordinates to
 *     +/-NJ_GFX_COORD_LIMIT so that products stay inside 64 bits; the limit is
 *     far outside any real panel, and clipping happens first in practice.
 *
 * Pixel formats:
 *   - nj_surface.bpp is the cached bytes-per-pixel (filled in by nj_gfx_init);
 *     stride is BYTES and may exceed width*bpp, so only width pixels of each
 *     row are ever touched (padding is never read or written).
 *   - nj_surface_get() always returns 0xAARRGGBB; RGB565/RGB888 have no alpha
 *     storage, so they read back as fully opaque RGBA-expanded values.
 *   - nj_surface_format_color() packs 0xAARRGGBB into the surface format; the
 *     alpha byte is dropped by the RGB formats.
 *
 * Painting:
 *   - nj_gfx.color is 0xAARRGGBB.  NJ_BLEND_NONE writes the RGB and ignores
 *     alpha; NJ_BLEND_SRC_OVER composites in 8-bit-per-channel space and
 *     repacks.  Source-over is the default because MIDP images need it.
 *   - While XOR mode is on, primitives write dst ^ xor_color (both values
 *     packed into the surface format, so XOR is well defined on 16-bit
 *     panels) and the blend mode is ignored.
 *   - Midpoint-Bresenham lines; DOTTED alternates one pixel on / one off
 *     along the path, and the phase is carried around rectangle, rounded
 *     rectangle and arc outlines so the dots stay evenly spaced.
 *   - Images: destination-anchored inverse mapping for all 8 Sprite
 *     transforms, which keeps clipping trivially correct and allocates
 *     nothing.  NJ_ROP_SET replaces the destination (even for fully
 *     transparent source pixels), NJ_ROP_PAINT skips fully transparent pixels
 *     and alpha blends the rest.
 *   - An nj_image is a PACKED byte buffer whose layout follows nj_image.format
 *     (RGB565: 2 bytes/pixel, RGB888: 3, ARGB8888: 4; stride = width * bpp),
 *     exactly what nj_codec_image_new() allocates.  RGB565/RGB888 sources are
 *     opaque and expanded to 8 bits per channel while blitting, so a decoder
 *     may hand the rasterizer a half-size RGB565 frame.
 *   - XOR: colour primitives write dst ^ xor_color; an image blit writes
 *     dst ^ source ^ xor_argb, so a sprite can be erased and restored with a
 *     bare dst ^= source.
 */

#include "nj2me/nj_gfx.h"
#include "nj2me/nj_rgb565.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>   /* malloc/free: HD asset-filter row scratch */
#include <string.h>   /* memcpy: alignment-safe 16/32-bit pixel access */

#ifdef NJ_GFX_2D_STATS
#include <stdio.h>
#include <stdlib.h>

/*
 * Dev-only classification of the 2D drawing that follows a deferred M3G
 * batch.  The whole-frame GLES2 renderer can only capture drawing that does
 * not need the destination pixels, so before building it we measure how often
 * the first drawing operation after a 3D commit is capturable.  Compiled only
 * with -DNJ_GFX_2D_STATS and switched on by the NJ_GFX_2D_STATS environment
 * variable; never enabled in release builds.
 */
static const char *const nj2d_names[NJ2D_KIND_COUNT] = {
    "clear", "pixel", "line", "rect", "fill", "roundrect", "fillroundrect",
    "arc", "fillarc", "triangle", "image", "image_rop", "rgb", "text", "char"
};
static struct nj2d_stats {
    int inited, active;
    long intervals_pending, intervals_empty;
    long ops_pending, first_fallback, intervals_with_fallback, max_ops;
    long first_kind[NJ2D_KIND_COUNT];
    long kind_count[NJ2D_KIND_COUNT];
    long cap_total[NJ2D_KIND_COUNT];
    long uncap_total[NJ2D_KIND_COUNT];
    int cur_pending, cur_fallback;
    long cur_ops;
} nj2d;

static void nj2d_dump(void);
static void nj2d_init(void)
{
    if (nj2d.inited) {
        return;
    }
    nj2d.inited = 1;
    nj2d.active = getenv("NJ_GFX_2D_STATS") != NULL;
    if (nj2d.active) {
        atexit(nj2d_dump);
    }
}

static void nj2d_finish(void)
{
    if (!nj2d.cur_pending) {
        nj2d.cur_ops = 0;
        nj2d.cur_fallback = 0;
        return;
    }
    if (nj2d.cur_ops > nj2d.max_ops) {
        nj2d.max_ops = nj2d.cur_ops;
    }
    if (nj2d.cur_fallback) {
        nj2d.intervals_with_fallback++;
    }
    nj2d.cur_ops = 0;
    nj2d.cur_fallback = 0;
}

void nj_gfx_2d_stats_start_interval(int journal_pending)
{
    nj2d_init();
    if (!nj2d.active) {
        return;
    }
    nj2d_finish();
    nj2d.cur_pending = journal_pending != 0;
    if (nj2d.cur_pending) {
        nj2d.intervals_pending++;
    } else {
        nj2d.intervals_empty++;
    }
}

void nj_gfx_2d_note_op(int kind, int capturable)
{
    if (!nj2d.active || kind < 0 || kind >= NJ2D_KIND_COUNT) {
        return;
    }
    nj2d.kind_count[kind]++;
    if (capturable) {
        nj2d.cap_total[kind]++;
    } else {
        nj2d.uncap_total[kind]++;
    }
    if (!nj2d.cur_pending) {
        return;
    }
    if (nj2d.cur_ops == 0) {
        nj2d.first_kind[kind]++;
    }
    nj2d.cur_ops++;
    nj2d.ops_pending++;
    if (!capturable) {
        if (nj2d.cur_ops == 1) {
            nj2d.first_fallback++;
        }
        nj2d.cur_fallback = 1;
    }
}

static void nj2d_dump(void)
{
    int i;

    nj2d_finish();
    fprintf(stderr, "[gfx2d] intervals pending=%ld empty=%ld ops_after_pending=%ld"
            " first_fallback=%ld intervals_with_fallback=%ld max_ops=%ld\n",
            nj2d.intervals_pending, nj2d.intervals_empty, nj2d.ops_pending,
            nj2d.first_fallback, nj2d.intervals_with_fallback, nj2d.max_ops);
    fprintf(stderr, "[gfx2d] first-op:");
    for (i = 0; i < NJ2D_KIND_COUNT; ++i) {
        if (nj2d.first_kind[i]) {
            fprintf(stderr, " %s=%ld", nj2d_names[i], nj2d.first_kind[i]);
        }
    }
    fprintf(stderr, "\n[gfx2d] all-ops:");
    for (i = 0; i < NJ2D_KIND_COUNT; ++i) {
        if (nj2d.kind_count[i]) {
            fprintf(stderr, " %s=%ld(cap=%ld,uncap=%ld)", nj2d_names[i],
                    nj2d.kind_count[i], nj2d.cap_total[i], nj2d.uncap_total[i]);
        }
    }
    fprintf(stderr, "\n");
}

static int nj2d_opaque(const nj_gfx *g)
{
    return g && !g->use_xor && ((g->color >> 24) == 255u);
}
#endif /* NJ_GFX_2D_STATS */

#ifdef NJ_GFX_2D_STATS
#define NJ2D_OP(kind, cap) nj_gfx_2d_note_op((kind), (cap))
#else
#define NJ2D_OP(kind, cap) ((void)0)
#endif

#if defined(__MIPSEL__) || defined(__i386__) || defined(__x86_64__) || defined(__ARMEL__) || (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
static inline nj_u2 nj_get16_ua(const nj_u1 *p)
{
    if (((uintptr_t)p & 1u) == 0u) return *(const nj_u2 *)p;
    return (nj_u2)p[0] | ((nj_u2)p[1] << 8);
}

static inline void nj_put16_ua(nj_u1 *p, nj_u2 v)
{
    if (((uintptr_t)p & 1u) == 0u) *(nj_u2 *)p = v;
    else { p[0] = (nj_u1)v; p[1] = (nj_u1)(v >> 8); }
}

static inline nj_u4 nj_get32_ua(const nj_u1 *p)
{
    if (((uintptr_t)p & 3u) == 0u) return *(const nj_u4 *)p;
    return (nj_u4)p[0] | ((nj_u4)p[1] << 8) | ((nj_u4)p[2] << 16) | ((nj_u4)p[3] << 24);
}

static inline void nj_put32_ua(nj_u1 *p, nj_u4 v)
{
    if (((uintptr_t)p & 3u) == 0u) *(nj_u4 *)p = v;
    else {
        p[0] = (nj_u1)v;
        p[1] = (nj_u1)(v >> 8);
        p[2] = (nj_u1)(v >> 16);
        p[3] = (nj_u1)(v >> 24);
    }
}
#else
static inline nj_u2 nj_get16_ua(const nj_u1 *p) { nj_u2 v; memcpy(&v, p, 2); return v; }
static inline void nj_put16_ua(nj_u1 *p, nj_u2 v) { memcpy(p, &v, 2); }
static inline nj_u4 nj_get32_ua(const nj_u1 *p) { nj_u4 v; memcpy(&v, p, 4); return v; }
static inline void nj_put32_ua(nj_u1 *p, nj_u4 v) { memcpy(p, &v, 4); }
#endif

static inline void nj_copy_bytes_fast(nj_u1 *d, const nj_u1 *s, int n)
{
    if (n >= 256) {
        memcpy(d, s, (size_t)n);
        return;
    }
    if ((((uintptr_t)d | (uintptr_t)s) & 3u) == 0u) {
        nj_u4 *d4 = (nj_u4 *)d;
        const nj_u4 *s4 = (const nj_u4 *)s;
        while (n >= 16) {
            d4[0] = s4[0]; d4[1] = s4[1]; d4[2] = s4[2]; d4[3] = s4[3];
            d4 += 4; s4 += 4; n -= 16;
        }
        while (n >= 4) { *d4++ = *s4++; n -= 4; }
        d = (nj_u1 *)d4; s = (const nj_u1 *)s4;
    } else if ((((uintptr_t)d | (uintptr_t)s) & 1u) == 0u) {
        nj_u2 *d2 = (nj_u2 *)d;
        const nj_u2 *s2 = (const nj_u2 *)s;
        while (n >= 2) { *d2++ = *s2++; n -= 2; }
        d = (nj_u1 *)d2; s = (const nj_u1 *)s2;
    }
    while (n-- > 0) *d++ = *s++;
}

/* ------------------------------------------------------------------ */
/* Limits / fixed point                                                */
/* ------------------------------------------------------------------ */
/* Largest coordinate any shape helper will work with.  Chosen so that every
 * product in this file stays comfortably inside int64_t. */
#define NJ_GFX_COORD_LIMIT ((nj_s8)1 << 24)

/* Sine table resolution: sin(deg) in Q14. */
#define NJ_GFX_FP_BITS 14
#define NJ_GFX_FP_ONE  (1 << NJ_GFX_FP_BITS)

/* Extra precision kept in the fillArc radius vectors (they are only used for
 * the sign of a cross product, so a positive scale is free). */
#define NJ_GFX_VEC_SHIFT 8

/* ------------------------------------------------------------------ */
/* Immutable file-scope data: sin(0..90 degrees) in Q14               */
/* ------------------------------------------------------------------ */
static const nj_s2 nj_gfx_sin_tab[91] = {
        0,   286,   572,   857,  1143,  1428,  1713,  1997,  2280,  2563,
     2845,  3126,  3406,  3686,  3964,  4240,  4516,  4790,  5063,  5334,
     5604,  5872,  6138,  6402,  6664,  6924,  7182,  7438,  7692,  7943,
     8192,  8438,  8682,  8923,  9162,  9397,  9630,  9860, 10087, 10311,
    10531, 10749, 10963, 11174, 11381, 11585, 11786, 11982, 12176, 12365,
    12551, 12733, 12911, 13085, 13255, 13421, 13583, 13741, 13894, 14044,
    14189, 14330, 14466, 14598, 14726, 14849, 14968, 15082, 15191, 15296,
    15396, 15491, 15582, 15668, 15749, 15826, 15897, 15964, 16026, 16083,
    16135, 16182, 16225, 16262, 16294, 16322, 16344, 16362, 16374, 16382,
    16384
};

/* sin of any integer degree, Q14. */
static int nj_sin_q14(int deg)
{
    int d = deg % 360;

    if (d < 0) {
        d += 360;
    }
    if (d <= 90) {
        return nj_gfx_sin_tab[d];
    }
    if (d <= 180) {
        return nj_gfx_sin_tab[180 - d];
    }
    if (d <= 270) {
        return -nj_gfx_sin_tab[d - 180];
    }
    return -nj_gfx_sin_tab[360 - d];
}

static int nj_cos_q14(int deg)
{
    return nj_sin_q14(deg + 90);
}

/* ------------------------------------------------------------------ */
/* Small integer helpers (all 64-bit, never wrap)                      */
/* ------------------------------------------------------------------ */
static nj_s8 nj_min64(nj_s8 a, nj_s8 b) { return a < b ? a : b; }
static nj_s8 nj_max64(nj_s8 a, nj_s8 b) { return a > b ? a : b; }

static nj_s8 nj_clamp64(nj_s8 v, nj_s8 lo, nj_s8 hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static nj_s8 nj_abs64(nj_s8 v) { return v < 0 ? -v : v; }

/* a / b rounded towards -inf; b must be > 0. */
static nj_s8 nj_floor_div(nj_s8 a, nj_s8 b)
{
    nj_s8 q = a / b;

    if ((a % b) != 0 && a < 0) {
        q--;
    }
    return q;
}

/* a / b rounded towards +inf; b must be > 0. */
static nj_s8 nj_ceil_div(nj_s8 a, nj_s8 b)
{
    nj_s8 q = a / b;

    if ((a % b) != 0 && a > 0) {
        q++;
    }
    return q;
}

/* round(v / 2) for a doubled coordinate, symmetric about zero. */
static nj_s8 nj_half(nj_s8 v)
{
    return v >= 0 ? (v + 1) / 2 : -((-v + 1) / 2);
}

/* floor(sqrt(v)), v <= 2^62. */
static nj_u8 nj_isqrt(nj_u8 v)
{
    nj_u8 r = 0u;
    nj_u8 bit = (nj_u8)1 << 62;

    while (bit > v) {
        bit >>= 2;
    }
    while (bit != 0u) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* ------------------------------------------------------------------ */
/* Pixel access                                                        */
/* ------------------------------------------------------------------ */
static int nj_format_bpp(int format)
{
    switch (format) {
    case NJ_PIXFMT_RGB565:   return 2;
    case NJ_PIXFMT_RGB888:   return 3;
    case NJ_PIXFMT_ARGB8888: return 4;
    default:                 return 0;
    }
}

/* Trust the cached bpp, but stay usable when a port built the surface by hand
 * and never called nj_gfx_init(). */
static int nj_surface_bpp(const nj_surface *s)
{
    if (s->bpp > 0) {
        return s->bpp;
    }
    return nj_format_bpp(s->format);
}

/* A surface is only addressable when the row pitch can hold a full row. */
static int nj_surface_ok(const nj_surface *s)
{
    int bpp;

    if (!s || !s->pixels || s->width <= 0 || s->height <= 0) {
        return 0;
    }
    bpp = nj_surface_bpp(s);
    if (bpp == 0) {
        return 0;
    }
    if ((nj_s8)s->stride < (nj_s8)s->width * bpp) {
        return 0;
    }
    return 1;
}

static inline nj_u4 nj_pack_color(int format, nj_u4 argb)
{
    nj_u4 r = (argb >> 16) & 0xFFu;
    nj_u4 g = (argb >> 8) & 0xFFu;
    nj_u4 b = argb & 0xFFu;

    switch (format) {
    case NJ_PIXFMT_RGB565:
        return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    case NJ_PIXFMT_RGB888:
        return (r << 16) | (g << 8) | b;
    default:
        return argb;
    }
}

static inline nj_u4 nj_raw_get(const nj_surface *s, int x, int y, int bpp)
{
    const nj_u1 *p = (const nj_u1 *)s->pixels
                   + (nj_size)y * (nj_size)s->stride + (nj_size)x * (nj_size)bpp;

    switch (s->format) {
    case NJ_PIXFMT_RGB565: {
        if (((uintptr_t)p & 1u) == 0u) return (nj_u4)*(const nj_u2 *)p;
        nj_u2 v;
        memcpy(&v, p, sizeof v);
        return (nj_u4)v;
    }
    case NJ_PIXFMT_RGB888:
        return ((nj_u4)p[0] << 16) | ((nj_u4)p[1] << 8) | (nj_u4)p[2];
    default: {
        if (((uintptr_t)p & 3u) == 0u) return *(const nj_u4 *)p;
        nj_u4 v;
        memcpy(&v, p, sizeof v);
        return v;
    }
    }
}

static inline void nj_raw_set(nj_surface *s, int x, int y, int bpp, nj_u4 packed)
{
    nj_u1 *p = (nj_u1 *)s->pixels + (nj_size)y * (nj_size)s->stride + (nj_size)x * (nj_size)bpp;

    switch (s->format) {
    case NJ_PIXFMT_RGB565: {
        nj_u2 v = (nj_u2)packed;
        if (((uintptr_t)p & 1u) == 0u) *(nj_u2 *)p = v;
        else memcpy(p, &v, sizeof v);
        break;
    }
    case NJ_PIXFMT_RGB888:
        p[0] = (nj_u1)((packed >> 16) & 0xFFu);
        p[1] = (nj_u1)((packed >> 8) & 0xFFu);
        p[2] = (nj_u1)(packed & 0xFFu);
        break;
    default: {
        nj_u4 v = packed;
        if (((uintptr_t)p & 3u) == 0u) *(nj_u4 *)p = v;
        else memcpy(p, &v, sizeof v);
        break;
    }
    }
}

nj_u4 nj_surface_format_color(int format, nj_u4 argb)
{
    return nj_pack_color(format, argb);
}

nj_u4 nj_surface_get(const nj_surface *s, int x, int y)
{
    int bpp;
    nj_u4 v;

    if (!nj_surface_ok(s)) {
        return 0u;
    }
    if (x < 0 || y < 0 || x >= s->width || y >= s->height) {
        return 0u;
    }
    bpp = nj_surface_bpp(s);
    v = nj_raw_get(s, x, y, bpp);

    if (s->format == NJ_PIXFMT_RGB565) {
        nj_u4 r = (v >> 11) & 0x1Fu;
        nj_u4 g = (v >> 5) & 0x3Fu;
        nj_u4 b = v & 0x1Fu;

        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        return 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    if (s->format == NJ_PIXFMT_RGB888) {
        return 0xFF000000u | v;
    }
    return v;
}

void nj_surface_set(nj_surface *s, int x, int y, nj_u4 argb)
{
    int bpp;

    if (!nj_surface_ok(s)) {
        return;
    }
    if (x < 0 || y < 0 || x >= s->width || y >= s->height) {
        return;
    }
    bpp = nj_surface_bpp(s);
    nj_raw_set(s, x, y, bpp, nj_surface_format_color(s->format, argb));
}

void nj_surface_fill(nj_surface *s, nj_u4 argb)
{
    int bpp, x, y;
    nj_u4 packed;

    if (!nj_surface_ok(s)) {
        return;
    }
    bpp = nj_surface_bpp(s);
    packed = nj_surface_format_color(s->format, argb);
    for (y = 0; y < s->height; y++) {
        for (x = 0; x < s->width; x++) {
            nj_raw_set(s, x, y, bpp, packed);
        }
    }
}

void nj_gfx_blend_pixel(nj_surface *s, int x, int y, nj_u4 argb, int alpha)
{
    int bpp, a;
    nj_u4 dst, out;
    nj_u4 sr, sg, sb;
    nj_u4 dr, dg, db, da;
    nj_u4 nr, ng, nb, na;

    if (!nj_surface_ok(s)) {
        return;
    }
    if (x < 0 || y < 0 || x >= s->width || y >= s->height) {
        return;
    }
    if (alpha < 0) {
        alpha = 0;
    }
    if (alpha > 255) {
        alpha = 255;
    }
    bpp = nj_surface_bpp(s);
    a = (int)((argb >> 24) & 0xFFu);
    a = (a * alpha + 127) / 255;         /* coverage-scaled source alpha */
    if (a <= 0) {
        return;                          /* fully transparent: leave dst */
    }
    if (a >= 255) {
        nj_raw_set(s, x, y, bpp, nj_surface_format_color(s->format, argb));
        return;
    }

    dst = nj_surface_get(s, x, y);       /* 0xAARRGGBB */
    sr = (argb >> 16) & 0xFFu;
    sg = (argb >> 8) & 0xFFu;
    sb = argb & 0xFFu;
    dr = (dst >> 16) & 0xFFu;
    dg = (dst >> 8) & 0xFFu;
    db = dst & 0xFFu;
    da = (dst >> 24) & 0xFFu;

    /* Source over destination, 8 bits per channel, round to nearest.  The
     * alpha channel follows Porter-Duff exactly (a + da*(1-a)), which keeps
     * an opaque destination opaque; the colour channels are the usual
     * non-premultiplied lerp. */
    nr = (sr * (nj_u4)a + dr * (nj_u4)(255 - a) + 127u) / 255u;
    ng = (sg * (nj_u4)a + dg * (nj_u4)(255 - a) + 127u) / 255u;
    nb = (sb * (nj_u4)a + db * (nj_u4)(255 - a) + 127u) / 255u;
    na = ((nj_u4)a * 255u + da * (nj_u4)(255 - a) + 127u) / 255u;

    out = (na << 24) | (nr << 16) | (ng << 8) | nb;
    nj_raw_set(s, x, y, bpp, nj_surface_format_color(s->format, out));
}

/* ------------------------------------------------------------------ */
/* Graphics state                                                      */
/* ------------------------------------------------------------------ */
static inline int nj_format_bpp_fast(int format)
{
    switch (format) {
    case NJ_PIXFMT_RGB565:   return 2;
    case NJ_PIXFMT_RGB888:   return 3;
    case NJ_PIXFMT_ARGB8888: return 4;
    default:                 return 0;
    }
}

static inline void nj_gfx_init_core(nj_gfx *g, nj_surface *surf)
{
    g->mirror = NULL;
    g->surf = surf;
    g->color = 0xFF000000u;            /* opaque black */
    g->translate_x = 0;
    g->translate_y = 0;
    g->stroke = NJ_STROKE_SOLID;
    g->blend = NJ_BLEND_SRC_OVER;      /* MIDP composites images */
    g->xor_color = 0u;
    g->use_xor = 0;
    g->fill_rect = NULL;
    g->fill_ud = NULL;
#if NJ_ENABLE_GFX_ACCEL
    g->accel = NULL;
    g->accel_ud = NULL;
#endif
    if (surf) {
        surf->bpp = nj_format_bpp_fast(surf->format);
        if (surf->width > 0 && surf->height > 0) {
            g->clip_x = 0;
            g->clip_y = 0;
            g->clip_w = surf->width;
            g->clip_h = surf->height;
        } else {
            g->clip_x = 0;
            g->clip_y = 0;
            g->clip_w = 0;
            g->clip_h = 0;
        }
    } else {
        g->clip_x = 0;
        g->clip_y = 0;
        g->clip_w = 0;
        g->clip_h = 0;
    }
}

void nj_gfx_init(nj_gfx *g, nj_surface *surf)
{
    if (!g) {
        return;
    }
    nj_gfx_init_core(g, surf);
    g->font = nj_font_builtin(NJ_FONT_SIZE_MEDIUM, NJ_FONT_STYLE_PLAIN);
}

void nj_gfx_init_nofont(nj_gfx *g, nj_surface *surf)
{
    if (!g) {
        return;
    }
    nj_gfx_init_core(g, surf);
    g->font = NULL;
}

void nj_gfx_set_accel(nj_gfx *g, const nj_gfx_accel *backend, void *ud)
{
#if NJ_ENABLE_GFX_ACCEL
    if (g) {
        g->accel = backend && backend->version == NJ_GFX_ACCEL_VERSION
                 ? backend : NULL;
        g->accel_ud = g->accel ? ud : NULL;
    }
#else
    (void)g;
    (void)backend;
    (void)ud;
#endif
}

int nj_gfx_dev_x(const nj_gfx *g, int x)
{
    nj_s8 v;

    if (!g) {
        return x;
    }
    v = (nj_s8)x + g->translate_x;
    v = nj_clamp64(v, -NJ_GFX_COORD_LIMIT, NJ_GFX_COORD_LIMIT);
    return (int)v;
}

int nj_gfx_dev_y(const nj_gfx *g, int y)
{
    nj_s8 v;

    if (!g) {
        return y;
    }
    v = (nj_s8)y + g->translate_y;
    v = nj_clamp64(v, -NJ_GFX_COORD_LIMIT, NJ_GFX_COORD_LIMIT);
    return (int)v;
}

/* ------------------------------------------------------------------ */
/* Clip                                                                */
/* ------------------------------------------------------------------ */
static void nj_clip_empty(nj_gfx *g)
{
    g->clip_x = 0;
    g->clip_y = 0;
    g->clip_w = 0;
    g->clip_h = 0;
}

void nj_gfx_set_clip(nj_gfx *g, int x, int y, int w, int h)
{
    nj_s8 x0, y0, x1, y1;

    if (!g) {
        return;
    }
    if (!g->surf || w <= 0 || h <= 0) {
        nj_clip_empty(g);
        return;
    }
    /* USER coordinates: offset by the translate, then intersect with the
     * surface bounds (never with the previous clip: setClip replaces it). */
    x0 = (nj_s8)x + g->translate_x;
    y0 = (nj_s8)y + g->translate_y;
    x1 = x0 + w;
    y1 = y0 + h;

    x0 = nj_max64(x0, 0);
    y0 = nj_max64(y0, 0);
    x1 = nj_min64(x1, g->surf->width);
    y1 = nj_min64(y1, g->surf->height);

    if (x1 <= x0 || y1 <= y0) {
        nj_clip_empty(g);
        return;
    }
    g->clip_x = (int)x0;
    g->clip_y = (int)y0;
    g->clip_w = (int)(x1 - x0);
    g->clip_h = (int)(y1 - y0);
}

void nj_gfx_clip_rect(nj_gfx *g, int x, int y, int w, int h)
{
    nj_s8 x0, y0, x1, y1;

    if (!g || !g->surf) {
        return;
    }
    if (w <= 0 || h <= 0 || g->clip_w <= 0 || g->clip_h <= 0) {
        nj_clip_empty(g);
        return;
    }
    x0 = (nj_s8)x + g->translate_x;
    y0 = (nj_s8)y + g->translate_y;
    x1 = x0 + w;
    y1 = y0 + h;

    x0 = nj_max64(x0, g->clip_x);
    y0 = nj_max64(y0, g->clip_y);
    x1 = nj_min64(x1, (nj_s8)g->clip_x + g->clip_w);
    y1 = nj_min64(y1, (nj_s8)g->clip_y + g->clip_h);

    if (x1 <= x0 || y1 <= y0) {
        nj_clip_empty(g);
        return;
    }
    g->clip_x = (int)x0;
    g->clip_y = (int)y0;
    g->clip_w = (int)(x1 - x0);
    g->clip_h = (int)(y1 - y0);
}

void nj_gfx_translate(nj_gfx *g, int dx, int dy)
{
    if (!g) {
        return;
    }
    /*
     * Cumulative, and the clip does NOT move with it.  MIDP 2.0 puts it plainly
     * (Graphics.translate): "Operations on the coordinate system, such as
     * translate(), do not modify the clip.  The methods getClipX(), getClipY(),
     * getClipWidth() and getClipHeight() must return a rectangle that, if passed
     * to setClip without an intervening change to the Graphics object's
     * coordinate system, must result in the identical set of pixels in the
     * clip."
     *
     * So the clip is a rectangle of PIXELS on the target and it stays where it
     * is; only the coordinate system moves.  Shifting it here looked harmless
     * and is not: 帝国时代3-亚洲王朝_6288 draws its map by translating the origin
     * by the camera (-336,-216) and then blitting tiles at map coordinates -
     * every tile lands on the screen, but the clip had been dragged off it, so
     * the whole map was clipped away and the campaign showed a black field with
     * only the untranslated HUD on it.  setClip() after a translate() still
     * takes coordinates in the CURRENT system (it adds the translate itself),
     * so the two orders are deliberately not the same thing.
     */
    g->translate_x = (int)nj_clamp64((nj_s8)g->translate_x + dx,
                                     -NJ_GFX_COORD_LIMIT, NJ_GFX_COORD_LIMIT);
    g->translate_y = (int)nj_clamp64((nj_s8)g->translate_y + dy,
                                     -NJ_GFX_COORD_LIMIT, NJ_GFX_COORD_LIMIT);
}

void nj_gfx_get_translate(const nj_gfx *g, int *dx, int *dy)
{
    if (dx) {
        *dx = g ? g->translate_x : 0;
    }
    if (dy) {
        *dy = g ? g->translate_y : 0;
    }
}

int nj_gfx_get_clip_x(const nj_gfx *g) { return g ? g->clip_x : 0; }
int nj_gfx_get_clip_y(const nj_gfx *g) { return g ? g->clip_y : 0; }
int nj_gfx_get_clip_w(const nj_gfx *g) { return g ? g->clip_w : 0; }
int nj_gfx_get_clip_h(const nj_gfx *g) { return g ? g->clip_h : 0; }

/* ------------------------------------------------------------------ */
/* Color / style                                                       */
/* ------------------------------------------------------------------ */
void nj_gfx_set_color(nj_gfx *g, nj_u4 argb)
{
    if (g) {
        g->color = argb;
    }
}

nj_u4 nj_gfx_get_color(const nj_gfx *g)
{
    return g ? g->color : 0u;
}

/* MIDP setColor(red, green, blue) paints with a fully opaque colour, so the
 * alpha byte is forced to 0xFF; use nj_gfx_set_alpha() (or set_color) for
 * transparency. */
void nj_gfx_set_color_rgb(nj_gfx *g, int r, int g_, int b)
{
    if (!g) {
        return;
    }
    g->color = 0xFF000000u
             | ((nj_u4)(r & 0xFF) << 16)
             | ((nj_u4)(g_ & 0xFF) << 8)
             | (nj_u4)(b & 0xFF);
}

void nj_gfx_set_alpha(nj_gfx *g, int alpha0_255)
{
    int a = alpha0_255;

    if (!g) {
        return;
    }
    if (a < 0) {
        a = 0;
    }
    if (a > 255) {
        a = 255;
    }
    g->color = (g->color & 0x00FFFFFFu) | ((nj_u4)a << 24);
}

int nj_gfx_get_alpha(const nj_gfx *g)
{
    return g ? (int)((g->color >> 24) & 0xFFu) : 0;
}

void nj_gfx_set_blend(nj_gfx *g, int mode)
{
    if (g) {
        g->blend = mode;
    }
}

void nj_gfx_set_stroke(nj_gfx *g, int stroke)
{
    if (g) {
        g->stroke = stroke;
    }
}

void nj_gfx_set_font(nj_gfx *g, const nj_font *f)
{
    if (g) {
        g->font = f;
    }
}

void nj_gfx_set_xor(nj_gfx *g, nj_u4 argb)
{
    if (g) {
        g->xor_color = argb;
        g->use_xor = 1;
    }
}

void nj_gfx_clear_xor(nj_gfx *g)
{
    if (g) {
        g->use_xor = 0;
    }
}

/* ------------------------------------------------------------------ */
/* Painting helpers                                                    */
/* ------------------------------------------------------------------ */
static int nj_in_clip(const nj_gfx *g, int x, int y)
{
    return x >= g->clip_x && y >= g->clip_y
        && x < g->clip_x + g->clip_w && y < g->clip_y + g->clip_h;
}

static void nj_plot(nj_gfx *g, int x, int y, nj_u4 argb);
static void nj_span(nj_gfx *g, int x0, int x1, int y, nj_u4 argb);

#include "nj_gfx_hd.inc"

/* Must only be called with a point inside the clip. */
static void nj_plot(nj_gfx *g, int x, int y, nj_u4 argb)
{
    if (g->use_xor) {
        /* XOR mode: the destination is XORed with the configured colour and
         * the drawing colour is ignored ("writes dst ^ xor_color"). */
        nj_u4 dst = nj_surface_get(g->surf, x, y);
        nj_u4 v = nj_surface_format_color(g->surf->format, dst)
                ^ nj_surface_format_color(g->surf->format, g->xor_color);
        nj_raw_set(g->surf, x, y, nj_surface_bpp(g->surf), v);
        return;
    }
    /*
     * An opaque source-over pixel is a plain store: nj_gfx_blend_pixel()
     * reaches its "a >= 255" branch without touching the destination, but it
     * gets there through a call, a surface validity check, two bounds checks,
     * a per-pixel division and a coverage clamp.  Everything a glyph interior
     * (or any opaque fill that is too short for nj_span) writes is opaque, so
     * skip straight to the store.  The blended and XOR cases keep their path.
     */
    if (g->blend == NJ_BLEND_SRC_OVER && ((argb >> 24) & 0xFFu) == 255u) {
        nj_raw_set(g->surf, x, y, nj_surface_bpp(g->surf),
                   nj_surface_format_color(g->surf->format, argb));
        return;
    }
    if (g->blend == NJ_BLEND_SRC_OVER) {
        nj_gfx_blend_pixel(g->surf, x, y, argb, 255);
        return;
    }
    nj_raw_set(g->surf, x, y, nj_surface_bpp(g->surf),
               nj_surface_format_color(g->surf->format, argb));
}

/*
 * Blend the current colour at `coverage` (0..255), honouring translation
 * from user coordinates and the device clip.
 *
 * This is what an antialiased glyph needs and what nj_plot alone cannot give
 * it: coverage scales the colour's alpha per pixel instead of replacing the
 * destination, so the rim of a stroke fades into the background.
 *
 * A fully covered pixel is handed to nj_plot rather than blended, so the solid
 * interior of a glyph keeps the renderer's exact semantics (XOR mode, blend
 * mode, format conversion) and only the antialiased rim pays for a blend.  On
 * a 1bpp font every pixel takes that path, which is why antialiasing costs
 * nothing until a face actually produces partial coverage.
 */
void nj_gfx_blend_coverage(nj_gfx *g, int x, int y, int coverage)
{
    if (!g || coverage <= 0) {
        return;
    }
    x = nj_gfx_dev_x(g, x);
    y = nj_gfx_dev_y(g, y);
    if (!nj_in_clip(g, x, y)) {
        return;
    }
    if (g->mirror) hd_block(g, x, y, 1, 1, coverage);
    if (coverage >= 255) {
        nj_plot(g, x, y, g->color);
        return;
    }
    nj_gfx_blend_pixel(g->surf, x, y, g->color, coverage);
}

static nj_u4 nj_blend_argb(nj_u4 dst, nj_u4 src);

/* Inclusive horizontal run, already clipped to the clip rectangle. */
static inline void nj_span(nj_gfx *g, int x0, int x1, int y, nj_u4 argb)
{
    int x;

    if (x1 < x0) {
        return;
    }
    if (!g->use_xor
        && (g->blend != NJ_BLEND_SRC_OVER || ((argb >> 24) & 0xFFu) == 255u)) {
        int bpp = nj_surface_bpp(g->surf);
        nj_u4 packed = nj_pack_color(g->surf->format, argb);
        nj_u1 *p = (nj_u1 *)g->surf->pixels + (nj_size)y * (nj_size)g->surf->stride
                 + (nj_size)x0 * (nj_size)bpp;
        int n = x1 - x0 + 1;

        if (bpp == 2) {
            nj_u2 v = (nj_u2)packed;
            if (((uintptr_t)p & 1u) == 0u) {
                nj_u2 *d2 = (nj_u2 *)p;
                if (((uintptr_t)d2 & 2u) != 0u && n > 0) {
                    *d2++ = v;
                    n--;
                }
                if (n >= 2) {
                    nj_u4 *d4 = (nj_u4 *)d2;
                    nj_u4 vv = (nj_u4)v | ((nj_u4)v << 16);
                    int pairs = n >> 1;
                    while (pairs >= 4) {
                        d4[0] = vv; d4[1] = vv; d4[2] = vv; d4[3] = vv;
                        d4 += 4; pairs -= 4;
                    }
                    while (pairs-- > 0) *d4++ = vv;
                    d2 = (nj_u2 *)d4;
                    n &= 1;
                }
                if (n) *d2 = v;
            } else {
                for (x = 0; x < n; x++) {
                    memcpy(p, &v, sizeof v);
                    p += 2;
                }
            }
        } else if (bpp == 4) {
            nj_u4 v = packed;
            if (((uintptr_t)p & 3u) == 0u) {
                nj_u4 *d4 = (nj_u4 *)p;
                while (n >= 4) {
                    d4[0] = v; d4[1] = v; d4[2] = v; d4[3] = v;
                    d4 += 4; n -= 4;
                }
                while (n-- > 0) *d4++ = v;
            } else {
                for (x = 0; x < n; x++) {
                    nj_put32_ua(p, v);
                    p += 4;
                }
            }
        } else if (bpp == 3) {
            nj_u1 r = (nj_u1)((packed >> 16) & 0xFFu);
            nj_u1 gg = (nj_u1)((packed >> 8) & 0xFFu);
            nj_u1 b = (nj_u1)(packed & 0xFFu);

            for (x = 0; x < n; x++) {
                p[0] = r;
                p[1] = gg;
                p[2] = b;
                p += 3;
            }
        } else {
            for (x = x0; x <= x1; x++) {
                nj_raw_set(g->surf, x, y, bpp, packed);
            }
        }
        return;
    }
    if (!g->use_xor && g->surf->format == NJ_PIXFMT_ARGB8888 && nj_surface_bpp(g->surf) == 4) {
        nj_u1 *p = (nj_u1 *)g->surf->pixels + (nj_size)y * g->surf->stride + (nj_size)x0 * 4;
        if ((argb >> 24) == 0) return;
        if (((uintptr_t)p & 3u) == 0u) {
            nj_u4 *d4 = (nj_u4 *)p;
            int n = x1 - x0 + 1;
            for (x = 0; x < n; ++x) {
                d4[x] = nj_blend_argb(d4[x], argb);
            }
        } else {
            for (x = x0; x <= x1; ++x, p += 4) {
                nj_u4 dst = nj_blend_argb(nj_get32_ua(p), argb);
                nj_put32_ua(p, dst);
            }
        }
        return;
    }
    for (x = x0; x <= x1; x++) {
        nj_plot(g, x, y, argb);
    }
}

/* User-space rectangle -> inclusive device box clipped to the clip rect.
 * Returns 0 when nothing is visible.  w/h <= 0 is an empty request. */
static int nj_box_from_user(const nj_gfx *g, nj_s8 ux, nj_s8 uy, nj_s8 uw,
                            nj_s8 uh, nj_s8 *bx0, nj_s8 *by0, nj_s8 *bx1,
                            nj_s8 *by1)
{
    nj_s8 x0, y0, x1, y1;

    if (!g || !nj_surface_ok(g->surf)) {
        return 0;
    }
    if (uw <= 0 || uh <= 0 || g->clip_w <= 0 || g->clip_h <= 0) {
        return 0;
    }
    /* Fast 32-bit path on 32-bit targets (MIPS32 XCPU) for ordinary coords. */
    if (((nj_u8)(ux + 0x10000000LL) | (nj_u8)(uy + 0x10000000LL) |
         (nj_u8)uw | (nj_u8)uh) < 0x20000000ULL &&
        ((nj_u4)(g->translate_x + 0x10000000) | (nj_u4)(g->translate_y + 0x10000000) |
         (nj_u4)(g->clip_x + 0x10000000) | (nj_u4)(g->clip_y + 0x10000000) |
         (nj_u4)g->clip_w | (nj_u4)g->clip_h) < 0x20000000u) {
        int ix0 = (int)ux + g->translate_x;
        int iy0 = (int)uy + g->translate_y;
        int ix1 = ix0 + (int)uw - 1;
        int iy1 = iy0 + (int)uh - 1;
        int cx1 = g->clip_x + g->clip_w - 1;
        int cy1 = g->clip_y + g->clip_h - 1;
        if (ix0 < g->clip_x) ix0 = g->clip_x;
        if (iy0 < g->clip_y) iy0 = g->clip_y;
        if (ix1 > cx1) ix1 = cx1;
        if (iy1 > cy1) iy1 = cy1;
        if (ix0 > ix1 || iy0 > iy1) return 0;
        *bx0 = ix0; *by0 = iy0; *bx1 = ix1; *by1 = iy1;
        return 1;
    }
    x0 = ux + g->translate_x;
    y0 = uy + g->translate_y;
    x1 = x0 + uw - 1;
    y1 = y0 + uh - 1;

    x0 = nj_max64(x0, g->clip_x);
    y0 = nj_max64(y0, g->clip_y);
    x1 = nj_min64(x1, (nj_s8)g->clip_x + g->clip_w - 1);
    y1 = nj_min64(y1, (nj_s8)g->clip_y + g->clip_h - 1);

    if (x0 > x1 || y0 > y1) {
        return 0;
    }
    *bx0 = x0;
    *by0 = y0;
    *bx1 = x1;
    *by1 = y1;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Line clipping (Liang-Barsky, exact fixed point) and Bresenham       */
/* ------------------------------------------------------------------ */
#define NJ_GFX_LB_BITS 30
#define NJ_GFX_LB_ONE  ((nj_s8)1 << NJ_GFX_LB_BITS)

/*
 * Clip the segment to the current clip rectangle, in device space.
 * Returns 0 when the segment is invisible; otherwise the endpoints are
 * updated to (approximately) the visible part.  The parameter t in [0,1] is
 * kept as an integer scaled by 2^30, so the test is exact and the routine
 * cannot loop.
 */
static int nj_clip_segment(const nj_gfx *g, nj_s8 *px1, nj_s8 *py1,
                           nj_s8 *px2, nj_s8 *py2)
{
    nj_s8 xmin = g->clip_x;
    nj_s8 ymin = g->clip_y;
    nj_s8 xmax = (nj_s8)g->clip_x + g->clip_w - 1;
    nj_s8 ymax = (nj_s8)g->clip_y + g->clip_h - 1;
    nj_s8 x1 = *px1, y1 = *py1, x2 = *px2, y2 = *py2;
    nj_s8 dx = x2 - x1, dy = y2 - y1;
    nj_s8 n0 = 0, n1 = NJ_GFX_LB_ONE;
    nj_s8 p[4], q[4];
    int i;

    if (g->clip_w <= 0 || g->clip_h <= 0) {
        return 0;
    }

    p[0] = -dx; q[0] = x1 - xmin;
    p[1] =  dx; q[1] = xmax - x1;
    p[2] = -dy; q[2] = y1 - ymin;
    p[3] =  dy; q[3] = ymax - y1;

    for (i = 0; i < 4; i++) {
        if (p[i] == 0) {
            if (q[i] < 0) {
                return 0;                /* parallel and outside */
            }
        } else if (p[i] > 0) {
            nj_s8 lim = nj_floor_div(q[i] * NJ_GFX_LB_ONE, p[i]);
            if (lim < n1) {
                n1 = lim;
            }
        } else {
            nj_s8 lim = nj_ceil_div(-q[i] * NJ_GFX_LB_ONE, -p[i]);
            if (lim > n0) {
                n0 = lim;
            }
        }
    }
    if (n0 > n1) {
        return 0;
    }

    /* Round the start down and the end up: any pixel outside the clip that
     * this produces is discarded by the per-pixel test, while rounding the
     * other way could lose the last visible pixel. */
    *px1 = x1 + nj_floor_div(dx * n0, NJ_GFX_LB_ONE);
    *py1 = y1 + nj_floor_div(dy * n0, NJ_GFX_LB_ONE);
    *px2 = x1 + nj_ceil_div(dx * n1, NJ_GFX_LB_ONE);
    *py2 = y1 + nj_ceil_div(dy * n1, NJ_GFX_LB_ONE);
    return 1;
}

/*
 * Midpoint-Bresenham between two DEVICE points.
 *
 * `phase` carries the DOTTED pattern around a multi-segment outline: on entry
 * it is the parity of the first pixel of the *unclipped* path, and it is left
 * holding the parity for whatever is drawn next.  Clipping only shifts it by
 * the number of major-axis steps that were cut off the front, which is exact
 * because one Bresenham step advances the major axis by exactly one.
 */
static void nj_line_dev(nj_gfx *g, nj_s8 ux1, nj_s8 uy1, nj_s8 ux2, nj_s8 uy2,
                        int *phase)
{
    nj_s8 x1 = nj_clamp64(ux1, -NJ_GFX_COORD_LIMIT, NJ_GFX_COORD_LIMIT);
    nj_s8 y1 = nj_clamp64(uy1, -NJ_GFX_COORD_LIMIT, NJ_GFX_COORD_LIMIT);
    nj_s8 x2 = nj_clamp64(ux2, -NJ_GFX_COORD_LIMIT, NJ_GFX_COORD_LIMIT);
    nj_s8 y2 = nj_clamp64(uy2, -NJ_GFX_COORD_LIMIT, NJ_GFX_COORD_LIMIT);
    nj_s8 dx, dy, adx, ady, steps, cx1, cy1, cx2, cy2, skipped;
    int p0 = phase ? (*phase & 1) : 0;
    int sx, sy, n;
    nj_s8 err;
    int dotted = (g->stroke == NJ_STROKE_DOTTED);

    dx = x2 - x1;
    dy = y2 - y1;
    adx = nj_abs64(dx);
    ady = nj_abs64(dy);
    steps = (adx > ady ? adx : ady) + 1;      /* pixels in the full path */

    if (phase) {
        *phase = (int)((p0 + (int)(steps & 1)) & 1);
    }

    if (adx == 0 && ady == 0) {
        if (nj_in_clip(g, (int)x1, (int)y1)) {
            if (!dotted || p0 == 0) {
                nj_plot(g, (int)x1, (int)y1, g->color);
            }
        }
        return;
    }

    cx1 = x1; cy1 = y1; cx2 = x2; cy2 = y2;
    if (!nj_clip_segment(g, &cx1, &cy1, &cx2, &cy2)) {
        return;
    }
    /* Keep the dot phase aligned with the unclipped path. */
    skipped = (adx >= ady) ? nj_abs64(cx1 - x1) : nj_abs64(cy1 - y1);
    p0 = (int)((p0 + (int)(skipped & 1)) & 1);

    dx = cx2 - cx1;
    dy = cy2 - cy1;
    adx = nj_abs64(dx);
    ady = nj_abs64(dy);
    if (adx + ady > (nj_s8)(g->clip_w + g->clip_h + 4)) {
        /* Defensive: the clipper should already have made the segment small. */
        nj_s8 xmax = (nj_s8)g->clip_x + g->clip_w - 1;
        nj_s8 ymax = (nj_s8)g->clip_y + g->clip_h - 1;
        cx1 = nj_clamp64(cx1, g->clip_x, xmax);
        cy1 = nj_clamp64(cy1, g->clip_y, ymax);
        cx2 = nj_clamp64(cx2, g->clip_x, xmax);
        cy2 = nj_clamp64(cy2, g->clip_y, ymax);
        dx = cx2 - cx1;
        dy = cy2 - cy1;
        adx = nj_abs64(dx);
        ady = nj_abs64(dy);
    }

    sx = dx < 0 ? -1 : 1;
    sy = dy < 0 ? -1 : 1;
    err = adx - ady;

    for (n = 0;; n++) {
        if (nj_in_clip(g, (int)cx1, (int)cy1)) {
            if (!dotted || ((p0 + n) & 1) == 0) {
                nj_plot(g, (int)cx1, (int)cy1, g->color);
            }
        }
        if (cx1 == cx2 && cy1 == cy2) {
            break;
        }
        {
            nj_s8 e2 = 2 * err;

            if (e2 >= -ady) {
                err -= ady;
                cx1 += sx;
            }
            if (e2 <= adx) {
                err += adx;
                cy1 += sy;
            }
        }
    }
}

/* User-space wrapper. */
static void nj_line_impl(nj_gfx *g, nj_s8 ux1, nj_s8 uy1, nj_s8 ux2, nj_s8 uy2,
                         int *phase)
{
    nj_line_dev(g,
                ux1 + g->translate_x, uy1 + g->translate_y,
                ux2 + g->translate_x, uy2 + g->translate_y,
                phase);
}

/*
 * Plot an axis-aligned run in DEVICE space, honouring the dotted phase.
 * Only the visible part of the run is iterated, so a 10^9 pixel edge costs
 * nothing.
 */
static void nj_run(nj_gfx *g, nj_s8 x0, nj_s8 y0, nj_s8 x1, nj_s8 y1, int *phase)
{
    nj_s8 dx = x1 - x0, dy = y1 - y0;
    nj_s8 steps, i, i0 = 0, i1;
    int p = phase ? (*phase & 1) : 0;
    int dotted = (g->stroke == NJ_STROKE_DOTTED);

    if (dx != 0 && dy != 0) {
        return;                          /* runs are axis aligned */
    }
    steps = (dx != 0) ? nj_abs64(dx) : nj_abs64(dy);
    i1 = steps;
    if (phase) {
        *phase = (int)((p + (int)((steps + 1) & 1)) & 1);
    }
    if (g->clip_w <= 0 || g->clip_h <= 0) {
        return;
    }
    if (dx != 0) {
        /* Horizontal run: the fixed row must be inside the clip. */
        if (y0 < g->clip_y || y0 > (nj_s8)g->clip_y + g->clip_h - 1) {
            return;
        }
        if (dx > 0) {
            i0 = nj_max64(i0, (nj_s8)g->clip_x - x0);
            i1 = nj_min64(i1, (nj_s8)g->clip_x + g->clip_w - 1 - x0);
        } else {
            i0 = nj_max64(i0, x0 - ((nj_s8)g->clip_x + g->clip_w - 1));
            i1 = nj_min64(i1, x0 - (nj_s8)g->clip_x);
        }
    } else if (dy != 0) {
        /* Vertical run: the fixed column must be inside the clip. */
        if (x0 < g->clip_x || x0 > (nj_s8)g->clip_x + g->clip_w - 1) {
            return;
        }
        if (dy > 0) {
            i0 = nj_max64(i0, (nj_s8)g->clip_y - y0);
            i1 = nj_min64(i1, (nj_s8)g->clip_y + g->clip_h - 1 - y0);
        } else {
            i0 = nj_max64(i0, y0 - ((nj_s8)g->clip_y + g->clip_h - 1));
            i1 = nj_min64(i1, y0 - (nj_s8)g->clip_y);
        }
    } else {
        /* single pixel */
        if (!nj_in_clip(g, (int)x0, (int)y0)) {
            return;
        }
    }
    if (i0 < 0) {
        i0 = 0;
    }
    if (i0 > i1) {
        return;
    }
    for (i = i0; i <= i1; i++) {
        int px = (int)(x0 + (dx > 0 ? i : (dx < 0 ? -i : 0)));
        int py = (int)(y0 + (dy > 0 ? i : (dy < 0 ? -i : 0)));

        if (dotted && (((p + (int)i) & 1) != 0)) {
            continue;
        }
        nj_plot(g, px, py, g->color);
    }
}

/* ------------------------------------------------------------------ */
/* Primitives                                                          */
/* ------------------------------------------------------------------ */
void nj_gfx_clear(nj_gfx *g, nj_u4 argb)
{
    /* Device space, ignoring clip, translate, blend and XOR: this is the
     * "repaint the whole frame buffer" entry point. */
    if (!g) {
        return;
    }
    NJ2D_OP(NJ2D_CLEAR, 1);
    if (g->mirror) {
        nj_gfx p;
        if (nj_gfx_mirror_context(g, &p)) nj_surface_fill(p.surf, argb);
    }
    nj_surface_fill(g->surf, argb);
}

void nj_gfx_pixel(nj_gfx *g, int x, int y)
{
    int dx, dy;

    if (!g || !nj_surface_ok(g->surf)) {
        return;
    }
    NJ2D_OP(NJ2D_PIXEL, nj2d_opaque(g));
    dx = nj_gfx_dev_x(g, x);
    dy = nj_gfx_dev_y(g, y);
    if (!nj_in_clip(g, dx, dy)) {
        return;
    }
    if (g->mirror) hd_block(g, dx, dy, 1, 1, 255);
    nj_plot(g, dx, dy, g->color);
}

void nj_gfx_line(nj_gfx *g, int x1, int y1, int x2, int y2)
{
    int phase = 0;

    if (!g || !nj_surface_ok(g->surf)) {
        return;
    }
    NJ2D_OP(NJ2D_LINE, nj2d_opaque(g));
    if (g->mirror) hd_polygon(g, x1, y1, x2, y2, x2, y2, 2, 0);
    nj_line_impl(g, x1, y1, x2, y2, &phase);
}

void nj_gfx_rect(nj_gfx *g, int x, int y, int w, int h)
{
    nj_s8 x0, y0, x1, y1;
    int phase = 0;

    if (!g || !nj_surface_ok(g->surf)) {
        return;
    }
    NJ2D_OP(NJ2D_RECT, nj2d_opaque(g));
    if (w < 0 || h < 0) {
        return;                          /* MIDP: nothing */
    }
    x0 = (nj_s8)x + g->translate_x;
    y0 = (nj_s8)y + g->translate_y;
    x1 = x0 + w;                         /* draw covers (w+1) x (h+1) */
    y1 = y0 + h;

    if (g->mirror) hd_curve(g, x, y, w, h, 0, 0, 0, 360, 0, 0);

    /* Perimeter order, corners plotted exactly once. */
    nj_run(g, x0, y0, x1, y0, &phase);
    if (y1 > y0) {
        nj_run(g, x1, y0 + 1, x1, y1, &phase);
    }
    if (y1 > y0 && x1 > x0) {
        nj_run(g, x1 - 1, y1, x0, y1, &phase);
    }
    if (x1 > x0 && y1 > y0) {
        nj_run(g, x0, y1 - 1, x0, y0 + 1, &phase);
    }
}

void nj_gfx_fill_rect(nj_gfx *g, int x, int y, int w, int h)
{
    nj_s8 bx0, by0, bx1, by1, yy;

    if (!g) {
        return;
    }
    NJ2D_OP(NJ2D_FILL, nj2d_opaque(g));
    if (!nj_box_from_user(g, x, y, w, h, &bx0, &by0, &bx1, &by1)) {
        return;
    }
    if (g->mirror) hd_block(g, (int)bx0, (int)by0, (int)(bx1-bx0+1),
                            (int)(by1-by0+1), 255);
#if NJ_ENABLE_GFX_ACCEL
    if (g->accel && g->accel->fill_rect) {
        nj_gfx logical;
        const nj_gfx *backend = g;
        if (g->mirror) {
            logical = *g;
            logical.mirror = NULL;
            backend = &logical;
        }
        if (g->accel->fill_rect(g->accel_ud, backend, (int)bx0, (int)by0,
                                (int)(bx1-bx0+1), (int)(by1-by0+1))
            == NJ_GFX_ACCEL_DONE) return;
    }
#endif
    if (g->fill_rect && !g->use_xor &&
        (g->blend != NJ_BLEND_SRC_OVER || (g->color >> 24) == 255u) &&
        g->fill_rect(g->fill_ud, g->surf, (int)bx0, (int)by0,
                     (int)(bx1-bx0+1), (int)(by1-by0+1),
                     nj_surface_format_color(g->surf->format, g->color))) {
        return;
    }
    if (!g->use_xor) {
        nj_u4 sa = g->color >> 24;
        if (g->blend == NJ_BLEND_SRC_OVER && sa == 0u) {
            return;
        }
        if (g->blend != NJ_BLEND_SRC_OVER || sa == 255u) {
            int x0 = (int)bx0;
            int wpx = (int)(bx1 - bx0 + 1);
            int rows = (int)(by1 - by0 + 1);
            int stride = (int)g->surf->stride;
            nj_u1 *rowp = (nj_u1 *)g->surf->pixels + (nj_s8)by0 * stride;
            if (g->surf->format == NJ_PIXFMT_ARGB8888 &&
                ((((uintptr_t)rowp + (uintptr_t)x0 * 4u) & 3u) == 0u) &&
                ((stride & 3) == 0)) {
                nj_u4 col = g->color;
                nj_u1 *p = rowp + (nj_size)x0 * 4u;
                while (rows-- > 0) {
                    nj_u4 *d4 = (nj_u4 *)p;
                    int n = wpx;
                    while (n >= 4) {
                        d4[0] = col; d4[1] = col; d4[2] = col; d4[3] = col;
                        d4 += 4; n -= 4;
                    }
                    while (n-- > 0) *d4++ = col;
                    p += stride;
                }
                return;
            }
            if (g->surf->format == NJ_PIXFMT_RGB565 &&
                ((((uintptr_t)rowp + (uintptr_t)x0 * 2u) & 1u) == 0u) &&
                ((stride & 1) == 0)) {
                nj_u2 c16 = (nj_u2)nj_surface_format_color(NJ_PIXFMT_RGB565, g->color);
                nj_u4 c32 = (nj_u4)c16 | ((nj_u4)c16 << 16);
                nj_u1 *p = rowp + (nj_size)x0 * 2u;
                while (rows-- > 0) {
                    nj_u2 *d2 = (nj_u2 *)p;
                    int n = wpx;
                    if (((uintptr_t)d2 & 2u) != 0u && n > 0) {
                        *d2++ = c16; n--;
                    }
                    if (n >= 2) {
                        nj_u4 *d4 = (nj_u4 *)d2;
                        while (n >= 8) {
                            d4[0] = c32; d4[1] = c32; d4[2] = c32; d4[3] = c32;
                            d4 += 4; n -= 8;
                        }
                        while (n >= 2) { *d4++ = c32; n -= 2; }
                        d2 = (nj_u2 *)d4;
                    }
                    if (n > 0) *d2 = c16;
                    p += stride;
                }
                return;
            }
        }
    }
    for (yy = by0; yy <= by1; yy++) {
        nj_span(g, (int)bx0, (int)bx1, (int)yy, g->color);
    }
}

/* ------------------------------------------------------------------ */
/* Ellipse geometry (doubled coordinates)                              */
/* ------------------------------------------------------------------ */
/*
 * Every arc is described by a doubled centre and doubled semi-axes:
 *
 *     2X = c2x + a2 * cos(deg)     2Y = c2y - b2 * sin(deg)
 *
 * Doubling keeps half-pixel centres exact.  For a FILL the ellipse covers the
 * pixel box [x, x+w-1] x [y, y+h-1], i.e. c2x = 2x + w, a2 = w.  For a DRAW
 * it covers the (w+1) x (h+1) box, i.e. c2x = 2x + w + 1, a2 = w + 1.
 */
typedef struct nj_ellipse {
    nj_s8 c2x, c2y;      /* doubled centre */
    nj_s8 a2, b2;        /* doubled semi axes */
    nj_s8 x0, y0, x1, y1; /* pixel box the shape may touch (inclusive) */
} nj_ellipse;

/* a / b rounded to nearest, b > 0, symmetric about zero.  Truncating instead
 * would shift the apex of a large ellipse by half a pixel and can make the
 * outline miss its own extreme row. */
static nj_s8 nj_round_div(nj_s8 a, nj_s8 b)
{
    if (a >= 0) {
        return (a + b / 2) / b;
    }
    return -((-a + b / 2) / b);
}

/* Pixel on the ellipse at `deg`, clamped into the shape's pixel box. */
static void nj_ellipse_vertex(const nj_ellipse *e, int deg, int *px, int *py)
{
    nj_s8 x = nj_clamp64(nj_half(e->c2x
                                 + nj_round_div(e->a2 * (nj_s8)nj_cos_q14(deg),
                                                NJ_GFX_FP_ONE)),
                         e->x0, e->x1);
    nj_s8 y = nj_clamp64(nj_half(e->c2y
                                 - nj_round_div(e->b2 * (nj_s8)nj_sin_q14(deg),
                                                NJ_GFX_FP_ONE)),
                         e->y0, e->y1);

    *px = (int)x;
    *py = (int)y;
}

/* Doubled horizontal half-width of the ellipse on a scanline whose doubled
 * centre offset is dy2.  Returns -1 when the row misses the ellipse. */
static nj_s8 nj_ellipse_dx2(nj_s8 a2, nj_s8 b2, nj_s8 dy2)
{
    nj_s8 ady = nj_abs64(dy2);

    if (b2 <= 0 || ady > b2) {
        return -1;
    }
    return nj_round_div(a2 * (nj_s8)nj_isqrt((nj_u8)(b2 * b2 - ady * ady)), b2);
}

/*
 * Stroke an arc.  The outline is a polyline whose vertices sit on the
 * ellipse, which keeps arbitrary start/extent angles trivial and reuses the
 * clipped, dotted-aware line rasterizer.  Segment count is chosen so that
 * consecutive vertices stay roughly one pixel apart.
 */
static void nj_arc_impl(nj_gfx *g, const nj_ellipse *e, int start, int extent,
                        int *phase)
{
    nj_s8 dim, ae, ns;
    int n, i, px, py;

    if (extent == 0) {
        return;
    }
    if (extent > 360) {
        extent = 360;
    }
    if (extent < -360) {
        extent = -360;
    }
    dim = nj_max64(e->a2, e->b2) / 2;            /* boundary semi-axis */
    ae = nj_abs64(extent);
    /* Two vertices per pixel of arc length (~0.55 px chords), so the sampled
     * outline hugs the true curve instead of flattening at the apexes. */
    ns = (dim * ae) / 32 + 2;
    if (ns < 2) {
        ns = 2;
    }
    if (ns > 1024) {
        ns = 1024;
    }
    n = (int)ns;

    nj_ellipse_vertex(e, start, &px, &py);
    for (i = 1; i <= n; i++) {
        int deg = (i == n) ? (start + extent)
                           : (int)((nj_s8)start + ((nj_s8)extent * i) / n);
        int qx, qy;

        nj_ellipse_vertex(e, deg, &qx, &qy);
        if (qx != px || qy != py) {
            nj_line_dev(g, px, py, qx, qy, phase);
        }
        px = qx;
        py = qy;
    }
}

void nj_gfx_arc(nj_gfx *g, int x, int y, int w, int h, int start, int extent)
{
    nj_ellipse e;
    int phase = 0;

    if (!g || !nj_surface_ok(g->surf)) {
        return;
    }
    NJ2D_OP(NJ2D_ARC, nj2d_opaque(g));
    if (w < 0 || h < 0 || extent == 0) {
        return;
    }
    start %= 360;
    if (g->mirror) hd_curve(g, x, y, w, h, w, h, start, extent, 1, 0);
    e.c2x = 2 * ((nj_s8)x + g->translate_x) + w + 1;
    e.c2y = 2 * ((nj_s8)y + g->translate_y) + h + 1;
    e.a2 = (nj_s8)w + 1;
    e.b2 = (nj_s8)h + 1;
    e.x0 = (nj_s8)x + g->translate_x;
    e.y0 = (nj_s8)y + g->translate_y;
    e.x1 = e.x0 + w;
    e.y1 = e.y0 + h;
    nj_arc_impl(g, &e, start, extent, &phase);
}

/* Angular wedge of a pie slice, in doubled coordinates. */
typedef struct nj_wedge {
    int   active;      /* 0 = whole ellipse */
    int   inverted;    /* sweep > 180 degrees: inside is the union test */
    nj_s8 vsx, vsy;    /* radius vector at start, scaled by 2^VEC_SHIFT */
    nj_s8 vex, vey;    /* radius vector at start+extent */
} nj_wedge;

static void nj_wedge_init(nj_wedge *wd, const nj_ellipse *e, int start,
                          int extent)
{
    if (extent == 0 || extent >= 360 || extent <= -360) {
        wd->active = 0;
        wd->inverted = 0;
        wd->vsx = 0; wd->vsy = 0; wd->vex = 0; wd->vey = 0;
        return;
    }
    wd->active = 1;
    wd->inverted = (extent > 180 || extent < -180) ? 1 : 0;
    wd->vsx = (e->a2 * (nj_s8)nj_cos_q14(start)) / (NJ_GFX_FP_ONE >> NJ_GFX_VEC_SHIFT);
    wd->vsy = -(e->b2 * (nj_s8)nj_sin_q14(start)) / (NJ_GFX_FP_ONE >> NJ_GFX_VEC_SHIFT);
    wd->vex = (e->a2 * (nj_s8)nj_cos_q14(start + extent)) / (NJ_GFX_FP_ONE >> NJ_GFX_VEC_SHIFT);
    wd->vey = -(e->b2 * (nj_s8)nj_sin_q14(start + extent)) / (NJ_GFX_FP_ONE >> NJ_GFX_VEC_SHIFT);
}

/*
 * Is the pixel centre (doubled ux2, uy2 relative to the centre) in the wedge?
 *
 * Screen y grows downwards, so a NEGATIVE cross product means "b is
 * counter-clockwise from a" in MIDP's angle convention.  A sweep of at most
 * 180 degrees is therefore "at or CCW from the start radius, and not past the
 * end radius"; a larger sweep is the complement of the small sweep that
 * closes the circle.
 */
static int nj_wedge_inside(const nj_wedge *wd, nj_s8 ux2, nj_s8 uy2)
{
    nj_s8 s1, s2;

    if (!wd->active) {
        return 1;
    }
    s1 = wd->vsx * uy2 - wd->vsy * ux2;      /* cross(start radius, u)  */
    s2 = ux2 * wd->vey - uy2 * wd->vex;      /* cross(u, end radius)    */
    if (wd->inverted) {
        return (s1 <= 0 || s2 <= 0);
    }
    return (s1 <= 0 && s2 <= 0);
}

void nj_gfx_fill_arc(nj_gfx *g, int x, int y, int w, int h, int start,
                     int extent)
{
    nj_ellipse e;
    nj_wedge wd;
    nj_s8 ystart, yend, Y;

    if (!g || !nj_surface_ok(g->surf)) {
        return;
    }
    NJ2D_OP(NJ2D_FILL_ARC, nj2d_opaque(g));
    if (w <= 0 || h <= 0 || extent == 0) {
        return;
    }
    start %= 360;
    if (g->mirror) hd_curve(g, x, y, w, h, w, h, start, extent, 1, 1);
    e.c2x = 2 * ((nj_s8)x + g->translate_x) + w;
    e.c2y = 2 * ((nj_s8)y + g->translate_y) + h;
    e.a2 = w;
    e.b2 = h;
    e.x0 = (nj_s8)x + g->translate_x;
    e.y0 = (nj_s8)y + g->translate_y;
    e.x1 = e.x0 + w - 1;
    e.y1 = e.y0 + h - 1;

    nj_wedge_init(&wd, &e, start, extent);

    ystart = nj_max64(e.y0, g->clip_y);
    yend = nj_min64(e.y1, (nj_s8)g->clip_y + g->clip_h - 1);
    for (Y = ystart; Y <= yend; Y++) {
        nj_s8 uy2 = 2 * Y + 1 - e.c2y;
        nj_s8 dx2 = nj_ellipse_dx2(e.a2, e.b2, uy2);
        nj_s8 lo, hi, X;

        if (dx2 < 0) {
            continue;
        }
        lo = nj_max64(nj_ceil_div(e.c2x - dx2 - 1, 2), g->clip_x);
        lo = nj_max64(lo, e.x0);
        hi = nj_min64(nj_floor_div(e.c2x + dx2 - 1, 2),
                      (nj_s8)g->clip_x + g->clip_w - 1);
        hi = nj_min64(hi, e.x1);
        if (!wd.active) {
            nj_span(g, (int)lo, (int)hi, (int)Y, g->color);
            continue;
        }
        for (X = lo; X <= hi; X++) {
            if (!nj_wedge_inside(&wd, 2 * X + 1 - e.c2x, uy2)) {
                continue;
            }
            nj_plot(g, (int)X, (int)Y, g->color);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Rounded rectangles                                                  */
/* ------------------------------------------------------------------ */
void nj_gfx_round_rect(nj_gfx *g, int x, int y, int w, int h, int rw, int rh)
{
    nj_s8 X, Y;
    nj_ellipse tl, tr, bl, br;
    int phase = 0;
    int p[8];

    if (!g || !nj_surface_ok(g->surf)) {
        return;
    }
    NJ2D_OP(NJ2D_ROUND, nj2d_opaque(g));
    if (w < 0 || h < 0) {
        return;
    }
    /* arcWidth/arcHeight are the FULL corner arc size (diameters), clamped to
     * the rectangle; a non-positive size degrades to a plain rectangle. */
    if (rw > w) {
        rw = w;
    }
    if (rh > h) {
        rh = h;
    }
    if (rw <= 0 || rh <= 0) {
        nj_gfx_rect(g, x, y, w, h);
        return;
    }

    if (g->mirror) hd_curve(g, x, y, w, h, rw, rh, 0, 360, 0, 0);
    X = (nj_s8)x + g->translate_x;
    Y = (nj_s8)y + g->translate_y;

    /* Doubled centres of the four corner arcs; the draw box is (w+1)x(h+1). */
    tl.c2x = 2 * X + rw + 1;
    tl.c2y = 2 * Y + rh + 1;
    tl.a2 = (nj_s8)rw + 1;
    tl.b2 = (nj_s8)rh + 1;
    tl.x0 = X;      tl.y0 = Y;
    tl.x1 = X + rw; tl.y1 = Y + rh;

    tr.c2x = 2 * X + 2 * (nj_s8)w - rw + 1;
    tr.c2y = tl.c2y;
    tr.a2 = tl.a2;
    tr.b2 = tl.b2;
    tr.x0 = X + w - rw; tr.y0 = Y;
    tr.x1 = X + w;      tr.y1 = Y + rh;

    bl.c2x = tl.c2x;
    bl.c2y = 2 * Y + 2 * (nj_s8)h - rh + 1;
    bl.a2 = tl.a2;
    bl.b2 = tl.b2;
    bl.x0 = X;          bl.y0 = Y + h - rh;
    bl.x1 = X + rw;     bl.y1 = Y + h;

    br.c2x = tr.c2x;
    br.c2y = bl.c2y;
    br.a2 = tl.a2;
    br.b2 = tl.b2;
    br.x0 = X + w - rw; br.y0 = Y + h - rh;
    br.x1 = X + w;      br.y1 = Y + h;

    /* Junction points, in perimeter order (clockwise from the top edge). */
    nj_ellipse_vertex(&tl, 90, &p[0], &p[1]);    /* top    left  */
    nj_ellipse_vertex(&tr, 90, &p[2], &p[3]);    /* top    right */
    nj_ellipse_vertex(&tr, 0,  &p[4], &p[5]);    /* right  top   */
    nj_ellipse_vertex(&br, 0,  &p[6], &p[7]);    /* right  bottom */
    nj_line_dev(g, p[0], p[1], p[2], p[3], &phase);
    nj_arc_impl(g, &tr, 0, 90, &phase);
    nj_line_dev(g, p[4], p[5], p[6], p[7], &phase);
    nj_arc_impl(g, &br, 270, 90, &phase);
    nj_ellipse_vertex(&br, 270, &p[0], &p[1]);   /* bottom right */
    nj_ellipse_vertex(&bl, 270, &p[2], &p[3]);   /* bottom left  */
    nj_line_dev(g, p[0], p[1], p[2], p[3], &phase);
    nj_arc_impl(g, &bl, 180, 90, &phase);
    nj_ellipse_vertex(&bl, 180, &p[0], &p[1]);   /* left  bottom */
    nj_ellipse_vertex(&tl, 180, &p[2], &p[3]);   /* left  top    */
    nj_line_dev(g, p[0], p[1], p[2], p[3], &phase);
    nj_arc_impl(g, &tl, 90, 90, &phase);
}

void nj_gfx_fill_round_rect(nj_gfx *g, int x, int y, int w, int h, int rw,
                            int rh)
{
    nj_s8 X, Y, ystart, yend, YY;

    if (!g || !nj_surface_ok(g->surf)) {
        return;
    }
    NJ2D_OP(NJ2D_FILL_ROUND, nj2d_opaque(g));
    if (w <= 0 || h <= 0) {
        return;
    }
    if (rw > w) {
        rw = w;
    }
    if (rh > h) {
        rh = h;
    }
    if (rw <= 0 || rh <= 0) {
        nj_gfx_fill_rect(g, x, y, w, h);
        return;
    }

    if (g->mirror) hd_curve(g, x, y, w, h, rw, rh, 0, 360, 0, 1);
    X = (nj_s8)x + g->translate_x;
    Y = (nj_s8)y + g->translate_y;

    ystart = nj_max64(Y, g->clip_y);
    yend = nj_min64(Y + h - 1, (nj_s8)g->clip_y + g->clip_h - 1);

    for (YY = ystart; YY <= yend; YY++) {
        nj_s8 dy_top = 2 * YY + 1 - (2 * Y + rh);          /* top corner centre */
        nj_s8 dy_bot = 2 * YY + 1 - (2 * (Y + h) - rh);    /* bottom corner centre */
        nj_s8 dxt = nj_ellipse_dx2(rw, rh, dy_top);
        nj_s8 dxb = nj_ellipse_dx2(rw, rh, dy_bot);
        nj_s8 left = X, right = X + w - 1;

        if (dxt >= 0) {
            nj_s8 l = nj_ceil_div(2 * X + rw - dxt - 1, 2);
            nj_s8 r = nj_floor_div(2 * (X + w) - rw + dxt - 1, 2);
            left = nj_max64(left, l);
            right = nj_min64(right, r);
        }
        if (dxb >= 0) {
            nj_s8 l = nj_ceil_div(2 * X + rw - dxb - 1, 2);
            nj_s8 r = nj_floor_div(2 * (X + w) - rw + dxb - 1, 2);
            left = nj_max64(left, l);
            right = nj_min64(right, r);
        }
        left = nj_max64(left, g->clip_x);
        left = nj_max64(left, X);
        right = nj_min64(right, (nj_s8)g->clip_x + g->clip_w - 1);
        right = nj_min64(right, X + w - 1);
        if (left <= right) {
            nj_span(g, (int)left, (int)right, (int)YY, g->color);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Triangles                                                           */
/* ------------------------------------------------------------------ */
static void nj_tri_fill(nj_gfx *g, nj_s8 x1, nj_s8 y1, nj_s8 x2, nj_s8 y2,
                        nj_s8 x3, nj_s8 y3)
{
    nj_s8 ax, ay, bx, by, cx, cy, t;
    nj_s8 ystart, yend, y;

    /* Sort the vertices by y (then x, for a deterministic result). */
    ax = x1; ay = y1; bx = x2; by = y2; cx = x3; cy = y3;
    if (ay > by || (ay == by && ax > bx)) {
        t = ax; ax = bx; bx = t;
        t = ay; ay = by; by = t;
    }
    if (by > cy || (by == cy && bx > cx)) {
        t = bx; bx = cx; cx = t;
        t = by; by = cy; cy = t;
    }
    if (ay > by || (ay == by && ax > bx)) {
        t = ax; ax = bx; bx = t;
        t = ay; ay = by; by = t;
    }
    if (ay == cy) {
        return;                          /* degenerate: no area */
    }

    ystart = nj_max64(ay, g->clip_y);
    yend = nj_min64(cy, (nj_s8)g->clip_y + g->clip_h - 1);
    if (ystart > yend) {
        return;
    }

    /* Exact 32-bit DDA rasterizer for normal coordinates (bit-for-bit identical
     * to C99 truncating division x0 + (dx * (y - y0)) / dy, zero divisions per scanline). */
    if (((nj_u8)(ax + 0x4000) | (nj_u8)(ay + 0x4000) |
         (nj_u8)(bx + 0x4000) | (nj_u8)(by + 0x4000) |
         (nj_u8)(cx + 0x4000) | (nj_u8)(cy + 0x4000)) < 0x8000ULL &&
        !g->use_xor &&
        (g->blend != NJ_BLEND_SRC_OVER || (g->color >> 24) == 0xFFu) &&
        (g->surf->format == NJ_PIXFMT_RGB565 || g->surf->format == NJ_PIXFMT_ARGB8888) &&
        (g->surf->format == NJ_PIXFMT_RGB565
             ? (((uintptr_t)g->surf->pixels & 1u) == 0u &&
                ((nj_u4)g->surf->stride & 1u) == 0u)
             : (((uintptr_t)g->surf->pixels & 3u) == 0u &&
                ((nj_u4)g->surf->stride & 3u) == 0u))) {
        int iax = (int)ax, iay = (int)ay;
        int ibx = (int)bx, iby = (int)by;
        int icx = (int)cx, icy = (int)cy;
        int iys = (int)ystart, iye = (int)yend;
        int cx0 = g->clip_x, cx1 = g->clip_x + g->clip_w - 1;
        int bpp = g->surf->bpp ? g->surf->bpp : nj_format_bpp_fast(g->surf->format);
        int stride = g->surf->stride;
        nj_u4 packed = nj_pack_color(g->surf->format, g->color);
        nj_u1 *row_base = (nj_u1 *)g->surf->pixels + (nj_size)iys * (nj_size)stride;

        typedef struct { int x, sgn, dy, q_step, r_step, rem; } tri_edge_t;
        #define TRI_EDGE_INIT(E, x0_, y0_, x1_, y1_, ycur_) do {       \
            int dx_ = (x1_) - (x0_);                                   \
            int dy_ = (y1_) - (y0_);                                   \
            int adx_ = (dx_ >= 0) ? dx_ : -dx_;                        \
            int dt_ = (ycur_) - (y0_);                                 \
            (E).sgn = (dx_ >= 0) ? 1 : -1;                             \
            (E).dy = dy_;                                              \
            (E).q_step = adx_ / dy_;                                   \
            (E).r_step = adx_ % dy_;                                   \
            if (dt_ > 0) {                                             \
                int num_ = adx_ * dt_;                                 \
                (E).x = (x0_) + (E).sgn * (num_ / dy_);                \
                (E).rem = num_ % dy_;                                  \
            } else {                                                   \
                (E).x = (x0_);                                         \
                (E).rem = 0;                                           \
            }                                                          \
        } while (0)
        #define TRI_EDGE_STEP(E) do {                                  \
            (E).x += (E).sgn * (E).q_step;                             \
            (E).rem += (E).r_step;                                     \
            if ((E).rem >= (E).dy) {                                   \
                (E).x += (E).sgn;                                      \
                (E).rem -= (E).dy;                                     \
            }                                                          \
        } while (0)
        #define TRI_SPAN_FILL(ROW, XLO, XHI) do {                      \
            int lx_ = ((XLO) > cx0) ? (XLO) : cx0;                     \
            int rx_ = ((XHI) < cx1) ? (XHI) : cx1;                     \
            if (lx_ <= rx_) {                                          \
                int n_ = rx_ - lx_ + 1;                                \
                if (bpp == 2) {                                        \
                    nj_u2 *d2_ = (nj_u2 *)((ROW) + (nj_size)lx_ * 2u); \
                    nj_u2 v2_ = (nj_u2)packed;                         \
                    if (((uintptr_t)d2_ & 2u) != 0u) {                 \
                        *d2_++ = v2_;                                  \
                        n_--;                                          \
                    }                                                  \
                    if (n_ >= 2) {                                     \
                        nj_u4 v4_ = (nj_u4)v2_ | ((nj_u4)v2_ << 16);   \
                        nj_u4 *d4_ = (nj_u4 *)d2_;                     \
                        while (n_ >= 8) {                              \
                            d4_[0] = v4_; d4_[1] = v4_;                \
                            d4_[2] = v4_; d4_[3] = v4_;                \
                            d4_ += 4; n_ -= 8;                         \
                        }                                              \
                        while (n_ >= 2) { *d4_++ = v4_; n_ -= 2; }     \
                        d2_ = (nj_u2 *)d4_;                            \
                    }                                                  \
                    if (n_ > 0) *d2_ = v2_;                            \
                } else {                                               \
                    nj_u4 *d4_ = (nj_u4 *)((ROW) + (nj_size)lx_ * 4u); \
                    while (n_ >= 4) {                                  \
                        d4_[0] = packed; d4_[1] = packed;              \
                        d4_[2] = packed; d4_[3] = packed;              \
                        d4_ += 4; n_ -= 4;                             \
                    }                                                  \
                    while (n_-- > 0) *d4_++ = packed;                  \
                }                                                      \
            }                                                          \
        } while (0)

        tri_edge_t e_ac;
        int iy = iys;
        TRI_EDGE_INIT(e_ac, iax, iay, icx, icy, iy);

        if (iy < iby && iay < iby) {
            tri_edge_t e_ab;
            int top_end = (iye < iby - 1) ? iye : (iby - 1);
            TRI_EDGE_INIT(e_ab, iax, iay, ibx, iby, iy);
            for (; iy <= top_end; iy++, row_base += stride) {
                int lo = e_ab.x, hi = e_ac.x;
                if (lo > hi) { int tmp = lo; lo = hi; hi = tmp; }
                TRI_SPAN_FILL(row_base, lo, hi);
                TRI_EDGE_STEP(e_ab);
                TRI_EDGE_STEP(e_ac);
            }
        }
        if (iy == iby && iy <= iye) {
            int lo = ibx, hi = e_ac.x;
            if (lo > hi) { int tmp = lo; lo = hi; hi = tmp; }
            TRI_SPAN_FILL(row_base, lo, hi);
            row_base += stride;
            iy++;
            if (iy <= iye) TRI_EDGE_STEP(e_ac);
        }
        if (iy <= iye && iby < icy) {
            tri_edge_t e_bc;
            TRI_EDGE_INIT(e_bc, ibx, iby, icx, icy, iy);
            for (; iy <= iye; iy++, row_base += stride) {
                int lo = e_bc.x, hi = e_ac.x;
                if (lo > hi) { int tmp = lo; lo = hi; hi = tmp; }
                TRI_SPAN_FILL(row_base, lo, hi);
                TRI_EDGE_STEP(e_bc);
                TRI_EDGE_STEP(e_ac);
            }
        }
        #undef TRI_EDGE_INIT
        #undef TRI_EDGE_STEP
        #undef TRI_SPAN_FILL
        return;
    }

    for (y = ystart; y <= yend; y++) {
        nj_s8 xa, xb, lo, hi;

        if (y < by) {
            xa = ax + ((bx - ax) * (y - ay)) / (by - ay);
            xb = ax + ((cx - ax) * (y - ay)) / (cy - ay);
        } else if (y > by) {
            xa = bx + ((cx - bx) * (y - by)) / (cy - by);
            xb = ax + ((cx - ax) * (y - ay)) / (cy - ay);
        } else {
            xa = bx;
            xb = ax + ((cx - ax) * (y - ay)) / (cy - ay);
        }
        if (xa > xb) {
            t = xa; xa = xb; xb = t;
        }
        lo = nj_max64(xa, g->clip_x);
        hi = nj_min64(xb, (nj_s8)g->clip_x + g->clip_w - 1);
        if (lo <= hi) {
            nj_span(g, (int)lo, (int)hi, (int)y, g->color);
        }
    }
}

void nj_gfx_triangle(nj_gfx *g, int x1, int y1, int x2, int y2, int x3, int y3,
                     int filled)
{
    if (!g || !nj_surface_ok(g->surf)) {
        return;
    }
    NJ2D_OP(NJ2D_TRI, nj2d_opaque(g));
    if (g->mirror) hd_polygon(g, x1, y1, x2, y2, x3, y3, 3, filled);
    if (!filled) {
        nj_gfx logical;
        if (g->mirror) {
            logical = *g;
            logical.mirror = NULL;
            g = &logical;
        }
        nj_gfx_line(g, x1, y1, x2, y2);
        nj_gfx_line(g, x2, y2, x3, y3);
        nj_gfx_line(g, x3, y3, x1, y1);
        return;
    }
    if (g->clip_w <= 0 || g->clip_h <= 0) {
        return;
    }
    nj_tri_fill(g,
                (nj_s8)x1 + g->translate_x, (nj_s8)y1 + g->translate_y,
                (nj_s8)x2 + g->translate_x, (nj_s8)y2 + g->translate_y,
                (nj_s8)x3 + g->translate_x, (nj_s8)y3 + g->translate_y);
}

/* ------------------------------------------------------------------ */
/* Images                                                              */
/* ------------------------------------------------------------------ */
/* Alignment-safe ARGB8888 word read (source buffers may be arbitrarily
 * aligned byte streams, e.g. nj_gfx_draw_rgb over an int[] payload). */
static inline nj_u4 nj_word_get(const nj_u1 *base, ptrdiff_t index)
{
    if (((uintptr_t)base & 3u) == 0u) {
        return ((const nj_u4 *)base)[index];
    }
    return nj_get32_ua(base + index * 4);
}

/* Bytes per pixel of a source image, or 0 when the format is unknown. */
static int nj_image_bpp(int format)
{
    switch (format) {
    case NJ_PIXFMT_RGB565:   return 2;
    case NJ_PIXFMT_RGB888:   return 3;
    case NJ_PIXFMT_ARGB8888: return 4;
    default:                 return 0;
    }
}

/*
 * Source pixel at byte offset `off` -> 0xAARRGGBB.
 *
 * An nj_image is a packed byte buffer: RGB565 is two bytes per pixel (native
 * 16-bit order), RGB888 three, ARGB8888 four (native 32-bit order).  That is
 * what nj_codec_image_new() allocates (w * h * nj_codec_pixel_bytes(fmt)
 * bytes), so a decoder can hand the rasterizer an RGB565 frame to halve the
 * memory a full-screen background costs.
 */
static inline nj_u4 nj_src_pixel(const nj_u1 *base, nj_s8 off, int format)
{
    if (format == NJ_PIXFMT_RGB565) {
        nj_u2 v;
        nj_u4 r, g, b;

        v = nj_get16_ua(base + off);
        r = ((nj_u4)v >> 11) & 0x1Fu;
        g = ((nj_u4)v >> 5) & 0x3Fu;
        b = (nj_u4)v & 0x1Fu;
        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        return 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    if (format == NJ_PIXFMT_RGB888) {
        return 0xFF000000u
             | ((nj_u4)base[off] << 16)
             | ((nj_u4)base[off + 1] << 8)
             | (nj_u4)base[off + 2];
    }
    /* off is a byte offset; an odd row pitch must not round it down. */
    return nj_word_get(base + off, 0);
}

/* Destination pixel at `p` from 0xAARRGGBB, in the surface's own format. */
static inline void nj_dst_pixel(nj_u1 *p, int bpp, int format, nj_u4 argb)
{
    if (bpp == 2) {
        nj_put16_ua(p, (nj_u2)nj_pack_color(format, argb));
    } else if (bpp == 4) {
        nj_put32_ua(p, argb);
    } else {
        p[0] = (nj_u1)((argb >> 16) & 0xFFu);
        p[1] = (nj_u1)((argb >> 8) & 0xFFu);
        p[2] = (nj_u1)(argb & 0xFFu);
    }
}

/* Destination size of a transformed region: 90/270 swap width and height. */
static void nj_trans_size(int transform, int sw, int sh, int *tw, int *th)
{
    switch (transform) {
    case NJ_TRANS_ROT90:
    case NJ_TRANS_ROT270:
    case NJ_TRANS_MIRROR_ROT90:
    case NJ_TRANS_MIRROR_ROT270:
        *tw = sh;
        *th = sw;
        break;
    default:
        *tw = sw;
        *th = sh;
        break;
    }
}

/*
 * Inverse transform: destination-local (i, j) -> source-local (u, v).
 *
 * Forward definitions, which are the MIDP ones ("mirror about the vertical
 * centre, then rotate clockwise by the transform angle"):
 *   ROT90        (a,b) -> (sh-1-b, a)
 *   ROT270       (a,b) -> (b, sw-1-a)
 *   ROT180       (a,b) -> (sw-1-a, sh-1-b)
 *   MIRROR       (a,b) -> (sw-1-a, b)
 *   MIRROR_ROT90 (a,b) -> (sh-1-b, sw-1-a)
 *   MIRROR_ROT180(a,b) -> (a, sh-1-b)
 *   MIRROR_ROT270(a,b) -> (b, a)
 */
static void nj_trans_inverse(int transform, int i, int j, int sw, int sh,
                             int *u, int *v)
{
    switch (transform) {
    case NJ_TRANS_MIRROR_ROT180:
        *u = i;             *v = sh - 1 - j; break;
    case NJ_TRANS_MIRROR:
        *u = sw - 1 - i;    *v = j;          break;
    case NJ_TRANS_ROT180:
        *u = sw - 1 - i;    *v = sh - 1 - j; break;
    case NJ_TRANS_MIRROR_ROT270:
        *u = j;             *v = i;          break;
    case NJ_TRANS_ROT90:
        *u = j;             *v = sh - 1 - i; break;
    case NJ_TRANS_ROT270:
        *u = sw - 1 - j;    *v = i;          break;
    case NJ_TRANS_MIRROR_ROT90:
        *u = sw - 1 - j;    *v = sh - 1 - i; break;
    case NJ_TRANS_NONE:
    default:
        *u = i;             *v = j;          break;
    }
}

/* Source byte step along a destination row, including backwards traversal. */
static nj_s8 nj_trans_row_step(int transform, int bpp, nj_s8 stride)
{
    switch (transform) {
    case NJ_TRANS_MIRROR:
    case NJ_TRANS_ROT180:
        return -bpp;
    case NJ_TRANS_MIRROR_ROT270:
    case NJ_TRANS_ROT270:
        return stride;
    case NJ_TRANS_ROT90:
    case NJ_TRANS_MIRROR_ROT90:
        return -stride;
    default:
        return bpp;
    }
}

/*
 * Shared blit for drawImage / drawImageROP / drawRGB / drawRegion.
 *
 * `src` points at the first pixel of the packed source buffer, whose row
 * pitch is src_stride_bytes; the region [sx, sy, sw, sh] is given in PIXELS
 * and lives inside it.  The
 * transform is applied by iterating the DESTINATION rectangle and inverse
 * mapping, so clipping is just an intersection with the clip rectangle and no
 * rotated copy is ever allocated.
 *
 * rop NJ_ROP_SET replaces the destination (even where the source is fully
 * transparent).  rop NJ_ROP_PAINT leaves fully transparent source pixels
 * alone and alpha blends the rest with `alpha` (0..255) as an extra coverage
 * multiplier.
 *
 * `mask`, when non-NULL, is an ARGB8888 image indexed by destination-local
 * coordinates; a destination pixel is written only where the mask pixel is
 * not fully transparent.  Coordinates outside the mask's actual dimensions
 * are transparent, even when it is smaller than the transformed source.
 */
/*
 * One translucent ARGB8888 source pixel onto an RGB565 destination, with the
 * exact arithmetic of nj_gfx_blend_pixel() at full source weight: read the
 * destination, expand its five/six/five bits the way nj_surface_get() does,
 * interpolate, and pack again the way nj_surface_format_color() does.  The
 * caller supplies a row pointer it already clipped, so this does no bounds
 * checks and no format switches.
 *
 * Doom 3 paints a screenful of a translucent ARGB image every frame - its
 * 900-frame profile had 14.9 M nj_gfx_blend_pixel() calls, all from that one
 * blit - and each of them went through three nested calls and a handle on the
 * surface to rediscover the same format.
 */
static inline void nj_blend565(nj_u1 *dp, nj_u4 argb)
{
    nj_put16_ua(dp, nj_rgb565_blend(nj_get16_ua(dp), argb));
}

static inline nj_u4 nj_blend_argb(nj_u4 dst, nj_u4 src)
{
    const nj_u4 lanes = 0x00ff00ffu;
    nj_u4 a = src >> 24;
    nj_u4 rb = nj_blend_pair(dst & lanes, src & lanes, a);
    /* Source-over adds full coverage in the alpha lane. */
    nj_u4 ag = nj_blend_pair((dst >> 8) & lanes, 0x00ff0000u | ((src >> 8) & 255u), a);
    return rb | (ag << 8);
}

/*
 * One pixel of an ARGB8888 image painted (ROP PAINT) onto an ARGB8888 surface:
 * a fully opaque pixel replaces, a translucent one is composited, and a
 * transparent one leaves the destination alone.
 */
static inline void nj_paint_argb_pixel(nj_u1 *dp, nj_u4 c)
{
    int sa = (int)((c >> 24) & 0xFFu);

    if (sa >= 255) {
        nj_put32_ua(dp, c);
    } else if (sa > 0) {
        nj_u4 d = nj_word_get(dp, 0);
        nj_u4 o = nj_blend_argb(d, c);

        nj_put32_ua(dp, o);
    }
}

/* Pixels converted per pass by the opaque and ARGB paint blit loops. */
#define NJ_GFX_BLIT_GROUP 8

/*
 * Two facts that let the blit stop re-reading alpha per pixel:
 *
 * nj_argb_row_opaque() folds a whole row into one opaque answer.  A painted
 * image is usually copied whole, and the copy is a memcpy or a straight
 * conversion, so finding that out once per row is cheaper than testing each
 * pixel on the way past.
 *
 * nj_565_row_from_argb() converts an opaque row to rgb565 two pixels per
 * 64-bit word; it is the same arithmetic the group loop uses, just without
 * the group bookkeeping.
 */
static inline int nj_argb_row_opaque(const nj_u1 *p, int n)
{
    if (((uintptr_t)p & 3u) == 0u) {
        const nj_u4 *q = (const nj_u4 *)p;
        while (n >= 16) {
            nj_u4 a = q[0] & q[1] & q[2] & q[3]
                    & q[4] & q[5] & q[6] & q[7]
                    & q[8] & q[9] & q[10] & q[11]
                    & q[12] & q[13] & q[14] & q[15];
            if ((a & 0xFF000000u) != 0xFF000000u) return 0;
            q += 16; n -= 16;
        }
        if (n > 0) {
            nj_u4 all = 0xFFFFFFFFu;
            for (int t = 0; t < n; t++) all &= q[t];
            if ((all & 0xFF000000u) != 0xFF000000u) return 0;
        }
        return 1;
    }
    while (n > 0) {
        nj_u4 all = 0xFFFFFFFFu;
        int m = n > 16 ? 16 : n;
        for (int t = 0; t < m; t++) all &= nj_word_get(p, t);
        if ((all & 0xFF000000u) != 0xFF000000u) return 0;
        p += (nj_size)m * 4u;
        n -= m;
    }
    return 1;
}

static inline void nj_565_row_from_argb(nj_u1 *dp, const nj_u1 *sp, int n, int bpp)
{
    if (((uintptr_t)sp & 3u) == 0u && bpp == 2 && ((uintptr_t)dp & 1u) == 0u) {
        const nj_u4 *s = (const nj_u4 *)sp;
        nj_u2 *d2 = (nj_u2 *)dp;
        if (((uintptr_t)d2 & 2u) != 0u && n > 0) {
            *d2++ = nj_argb_to_565(*s++);
            n--;
        }
        if (n >= 2) {
            nj_u4 *d4 = (nj_u4 *)d2;
            while (n >= 4) {
                nj_u4 c0 = s[0], c1 = s[1], c2 = s[2], c3 = s[3];
                d4[0] = (nj_u4)nj_argb_to_565(c0) | ((nj_u4)nj_argb_to_565(c1) << 16);
                d4[1] = (nj_u4)nj_argb_to_565(c2) | ((nj_u4)nj_argb_to_565(c3) << 16);
                s += 4; d4 += 2; n -= 4;
            }
            while (n >= 2) {
                nj_u4 c0 = s[0], c1 = s[1];
                *d4++ = (nj_u4)nj_argb_to_565(c0) | ((nj_u4)nj_argb_to_565(c1) << 16);
                s += 2; n -= 2;
            }
            d2 = (nj_u2 *)d4;
        }
        if (n > 0) *d2 = nj_argb_to_565(*s);
        return;
    }
    for (int t = 0; t < n; t++) {
        nj_u2 v = nj_argb_to_565(nj_word_get(sp, t));
        nj_put16_ua(dp + (nj_size)t * (nj_size)bpp, v);
    }
}

/* Image mirrors are borrowed for this call only. In particular drawRGB's
 * transient buffer never enters the mutable-image lookup. */
static const nj_surface *hd_image(const nj_gfx *g, const void *pixels, int w, int h)
{
    nj_render_mirror *m = g->mirror;
    const nj_surface *s;
    if (!pixels || w <= 0 || h <= 0 || !m->lookup) return NULL;
    s = m->lookup(m->ud, pixels, w, h);
    if (!hd_surface_ok(s) || (nj_s8)w * m->scale != s->width ||
        (nj_s8)h * m->scale != s->height || s->pixels == m->target->pixels) return NULL;
    return s;
}

static void hd_blit_span(nj_gfx *p, int x, int last, int y, nj_u4 src,
                         int rop, int opaque, int xor_on, nj_u4 xor_argb, int alpha)
{
    if (opaque) src |= 0xff000000u;
    if (rop != NJ_ROP_SET) {
        int weight = ((int)(src >> 24) * alpha + 127) / 255;
        if (!weight) return;
        if (!xor_on) src = (src & 0xffffffu) | ((nj_u4)weight << 24);
    }
    p->xor_color = src ^ xor_argb;
    nj_span(p, x, last, y, src);
}

/* A bitmap texel covers a scale-by-scale block. Expand each run of replacement
 * pixels on its first scanline and copy just that run to its remaining rows.
 * Transparent texels leave the underlying geometry visible. Translucent ones
 * must blend with each individual physical sample. */
static void hd_repeat_row(nj_u1 *row, int pitch, size_t bytes, int scale)
{
    if (bytes) {
        for (int y = 1; y < scale; ++y)
            memcpy(row + (nj_s8)y * pitch, row, bytes);
    }
}

static void hd_bitmap_row(nj_u1 *row, int pitch, int scale, int count,
                          const nj_u1 *source, nj_s8 offset, nj_s8 step, int format,
                          int replace, int force_opaque, int alpha)
{
    size_t cell_bytes = (size_t)scale * sizeof(nj_u4);
    nj_u1 *run = row;
    /* A full background usually has contiguous ARGB rows. Check the actual
     * alpha bytes once, then expand the row without a per-texel blend test. */
    if (format == NJ_PIXFMT_ARGB8888 && step == 4 && alpha == 255 && !force_opaque &&
        count >= 32 && (replace || nj_argb_row_opaque(source + offset, count))) {
        const nj_u1 *src = source + offset;
        for (int i = 0; i < count; ++i, row += cell_bytes, src += 4) {
            nj_u4 color = nj_word_get(src, 0);
            for (int x = 0; x < scale; ++x) memcpy(row + (size_t)x * 4, &color, 4);
        }
        hd_repeat_row(run, pitch, (size_t)(row - run), scale);
        return;
    }
    for (int i = 0; i < count; ++i, offset += step, row += cell_bytes) {
        nj_u4 color = nj_src_pixel(source, offset, format) | (force_opaque ? 0xff000000u : 0u);
        unsigned coverage = ((color >> 24) * (unsigned)alpha + 127u) / 255u;
        if (replace || coverage == 255) {
            for (int x = 0; x < scale; ++x) memcpy(row + (size_t)x * 4, &color, 4);
            continue;
        }
        hd_repeat_row(run, pitch, (size_t)(row - run), scale);
        run = row + cell_bytes;
        if (coverage) {
            color = (color & 0x00ffffffu) | ((nj_u4)coverage << 24);
            for (int y = 0; y < scale; ++y) {
                nj_u1 *dst = row + (nj_s8)y * pitch;
                for (int x = 0; x < scale; ++x, dst += 4) {
                    nj_u4 blended = nj_blend_argb(nj_word_get(dst, 0), color);
                    memcpy(dst, &blended, 4);
                }
            }
        }
    }
    hd_repeat_row(run, pitch, (size_t)(row - run), scale);
}

static void nj_region_draw(nj_gfx *g, const nj_u1 *src, nj_s8 src_stride_bytes,
                           int image_height,
                           int src_format, const nj_u1 *mask,
                           int mask_stride, int mask_height,
                           int sx, int sy, int sw, int sh,
                           int transform, int rop, int xor_on, nj_u4 xor_argb,
                           int dx, int dy, int alpha);

#include "nj_gfx_asset_filter.inc"
#include "nj_gfx_pixel_art.inc"
#include "nj_gfx_fsr1_asset.inc"

/* Walk clipped logical destination cells and transform their physical samples
 * inside the cell separately. Thus even a rotated 1x1 HD source region keeps
 * all of its detail. Masks remain anchored to the destination. */
static void hd_blit(nj_gfx *g, const nj_u1 *src, nj_s8 stride, int format,
                    int img_height, const nj_u1 *mask, int mw, int mh,
                    int sx, int sy, int sw, int sh, int transform, int rop,
                    int opaque, int xor_on, nj_u4 xor_argb, int alpha,
                    nj_s8 dx, nj_s8 dy, int x0, int y0, int x1, int y1)
{
    nj_gfx p;
    int k = nj_gfx_mirror_context(g, &p), bpp = nj_image_bpp(format);
    const nj_surface *image, *mask_image;
    int x,y;
    if (!k) return;
    image = img_height ? hd_image(g, src, (int)(stride/bpp), img_height) : NULL;
    if (image && !mask) {
        /* A mutable back buffer may cover the whole display every frame.
         * Reuse the physical row-copy, transform and alpha fast paths. The
         * visible intersection and validated image dimensions bound dx*k. */
        p.translate_x = p.translate_y = 0;
        nj_region_draw(&p, (const nj_u1 *)image->pixels, image->stride, 0,
                       image->format, NULL, 0, 0, sx*k, sy*k, sw*k, sh*k,
                       transform, opaque ? NJ_ROP_OPAQUE : rop, xor_on,
                       xor_argb, (int)(dx*k), (int)(dy*k), alpha);
        return;
    }
    if (!image && !mask && !xor_on) {
        if (g->mirror->smooth_assets && k > 1 && img_height &&
            rop == NJ_ROP_PAINT && !opaque && alpha == 255) {
            if (g->mirror->smooth_assets == NJ_ASSET_PIXEL_ART)
                hd_pixel_art_bitmap(p.surf, k, src, stride, format, bpp, sx, sy, sw, sh,
                                    transform, dx, dy, x0, y0, x1, y1);
            else if (g->mirror->smooth_assets == NJ_ASSET_FSR1)
                hd_fsr1_bitmap(p.surf, k, src, stride, format, bpp, sx, sy, sw, sh,
                               transform, dx, dy, x0, y0, x1, y1, HD_FSR1_SHARP);
            else if (g->mirror->smooth_assets == NJ_ASSET_FSR1_STRONG)
                hd_fsr1_bitmap(p.surf, k, src, stride, format, bpp, sx, sy, sw, sh,
                               transform, dx, dy, x0, y0, x1, y1, HD_FSR1_SHARP_STRONG);
            else
                hd_filter_bitmap(p.surf, k, src, stride, format, bpp, sx, sy, sw, sh,
                                 transform, dx, dy, x0, y0, x1, y1);
            return;
        }
        nj_s8 step = nj_trans_row_step(transform, bpp, stride);
        for (y = y0; y <= y1; ++y) {
            int u, v;
            nj_u1 *row = (nj_u1 *)p.surf->pixels + (nj_s8)y * k * p.surf->stride + (nj_s8)x0 * k * 4;
            nj_trans_inverse(transform, (int)(x0 - dx), (int)(y - dy), sw, sh, &u, &v);
            nj_s8 offset = ((nj_s8)sy + v) * stride + ((nj_s8)sx + u) * bpp;
            hd_bitmap_row(row, p.surf->stride, k, x1 - x0 + 1, src, offset, step,
                          format, rop == NJ_ROP_SET, opaque, alpha);
        }
        return;
    }
    mask_image = hd_image(g, mask, mw, mh);
    p.use_xor = xor_on;
    p.blend = rop == NJ_ROP_SET ? NJ_BLEND_NONE : NJ_BLEND_SRC_OVER;
    for (y=y0; y<=y1; y++) {
        int j=(int)(y-dy);
        for (x=x0; x<=x1; x++) {
            int i=(int)(x-dx), u,v, px,py;
            nj_u4 color = 0;
            if (mask && !mask_image && !(nj_word_get(mask,(nj_s8)j*mw+i)>>24)) continue;
            nj_trans_inverse(transform,i,j,sw,sh,&u,&v);
            if (!image) color = nj_src_pixel(src, ((nj_s8)sy+v)*stride + ((nj_s8)sx+u)*bpp, format);
            for (py=0; py<k; py++) {
                int yy=y*k+py;
                if (!image && !mask_image) {
                    hd_blit_span(&p,x*k,(x+1)*k-1,yy,color,rop,opaque,xor_on,xor_argb,alpha);
                    continue;
                }
                for (px=0; px<k; px++) {
                    int xx=x*k+px;
                    if (mask_image && !(nj_raw_get(mask_image,i*k+px,j*k+py,4)>>24)) continue;
                    if (image) {
                        int subx,suby;
                        nj_trans_inverse(transform,px,py,k,k,&subx,&suby);
                        color = nj_raw_get(image,(sx+u)*k+subx,(sy+v)*k+suby,4);
                    }
                    hd_blit_span(&p,xx,xx,yy,color,rop,opaque,xor_on,xor_argb,alpha);
                }
            }
        }
    }
}

static void nj_region_draw(nj_gfx *g, const nj_u1 *src, nj_s8 src_stride_bytes,
                           int image_height,
                           int src_format, const nj_u1 *mask,
                           int mask_stride, int mask_height,
                           int sx, int sy, int sw, int sh,
                           int transform, int rop, int xor_on, nj_u4 xor_argb,
                           int dx, int dy, int alpha)
{
    int tw, th, bpp, src_bpp;
    int opaque = rop == NJ_ROP_OPAQUE;
#if NJ_ENABLE_GFX_ACCEL
    int requested_rop = rop;
#endif
    nj_s8 X0, Y0, cx0, cy0, cx1, cy1, X, Y;

    if (!g || !nj_surface_ok(g->surf) || !src) {
        return;
    }
    src_bpp = nj_image_bpp(src_format);
    if (sw <= 0 || sh <= 0 || src_bpp == 0
        || src_stride_bytes < (nj_s8)sw * src_bpp) {
        return;
    }
    if (g->clip_w <= 0 || g->clip_h <= 0) {
        return;
    }
    if (alpha < 0) {
        alpha = 0;
    }
    if (alpha > 255) {
        alpha = 255;
    }
    /* Ignore the source alpha without manufacturing an opaque image copy.
     * Global alpha still applies; at full weight this is a replacement. */
    if (opaque) rop = alpha == 255 ? NJ_ROP_SET : NJ_ROP_PAINT;
    bpp = nj_surface_bpp(g->surf);
    nj_trans_size(transform, sw, sh, &tw, &th);

    X0 = (nj_s8)dx + g->translate_x;
    Y0 = (nj_s8)dy + g->translate_y;

    cx0 = nj_max64(X0, g->clip_x);
    cy0 = nj_max64(Y0, g->clip_y);
    cx1 = nj_min64(X0 + tw - 1, (nj_s8)g->clip_x + g->clip_w - 1);
    cy1 = nj_min64(Y0 + th - 1, (nj_s8)g->clip_y + g->clip_h - 1);
    if (mask) {
        /* Mask coordinates remain relative to the original destination,
         * independent of clipping, translation and the source transform. */
        cx1 = nj_min64(cx1, X0 + mask_stride - 1);
        cy1 = nj_min64(cy1, Y0 + mask_height - 1);
    }
    if (cx0 > cx1 || cy0 > cy1) {
        return;
    }

    if (g->mirror) {
        hd_blit(g, src, src_stride_bytes, src_format, image_height, mask,
                mask_stride, mask_height, sx, sy, sw, sh, transform, rop,
                opaque, xor_on, xor_argb, alpha, X0, Y0, (int)cx0, (int)cy0,
                (int)cx1, (int)cy1);
    }
#if NJ_ENABLE_GFX_ACCEL
    if (g->accel && g->accel->blit) {
        nj_gfx_blit command;
        command.pixels = src;
        command.stride = src_stride_bytes;
        command.format = src_format;
        command.mask = mask;
        command.mask_width = mask_stride;
        command.mask_height = mask_height;
        command.sx = sx;
        command.sy = sy;
        command.width = sw;
        command.height = sh;
        command.transform = transform;
        command.rop = requested_rop;
        command.xor_enabled = xor_on;
        command.xor_color = xor_argb;
        command.dx = dx;
        command.dy = dy;
        command.alpha = alpha;
        command.clip_x = (int)cx0;
        command.clip_y = (int)cy0;
        command.clip_w = (int)(cx1-cx0+1);
        command.clip_h = (int)(cy1-cy0+1);
        nj_gfx logical;
        const nj_gfx *backend = g;
        if (g->mirror) {
            logical = *g;
            logical.mirror = NULL;
            backend = &logical;
        }
        if (g->accel->blit(g->accel_ud, backend, &command) == NJ_GFX_ACCEL_DONE) {
            return;
        }
    }
#endif

    /*
     * The common case by a wide margin is a sprite blit: no transform, no
     * mask, full opacity, and a source whose format is the destination's, so
     * every pixel of the row lands unchanged.  The general loop below asks
     * nj_trans_inverse(), nj_src_pixel() and nj_raw_set() once per pixel (and
     * nj_gfx_blend_pixel() whenever alpha is below 255); a title that blits a
     * full screen every frame lives in there - nj_region_draw was 44% of a
     * profiled run of 合金弹头4(完美汉化版)_4053, with 59M pixels through
     * nj_gfx_blend_pixel - so copy whole rows instead.
     *
     * An RGB565 or RGB888 source carries no alpha at all, which is why PAINT
     * and SET are the same write here; an ARGB8888 source can only be copied
     * when the caller asked for SET, because PAINT has to blend the pixels
     * whose alpha is below 255.
     */
    if (transform == NJ_TRANS_NONE && mask == NULL && !xor_on
        && src_format == g->surf->format && src_bpp == bpp
        && alpha == 255
        && !(opaque && src_format == NJ_PIXFMT_ARGB8888)
        && (src_format != NJ_PIXFMT_ARGB8888 || rop == NJ_ROP_SET)) {
        int row_bytes = (int)(cx1 - cx0 + 1) * bpp;
        int first = (int)(cx0 - X0);
        nj_u1 *dst = (nj_u1 *)g->surf->pixels;

        for (Y = cy0; Y <= cy1; Y++) {
            int j = (int)(Y - Y0);
            const nj_u1 *srow = src
                + (nj_s8)(sy + j) * src_stride_bytes
                + (nj_s8)(sx + first) * src_bpp;
            nj_u1 *drow = dst + (nj_s8)Y * g->surf->stride
                        + (nj_s8)cx0 * bpp;

            nj_copy_bytes_fast(drow, srow, row_bytes);
        }
        return;
    }

    /*
     * That copy, through a transform.  合金弹头2013BT版_678 blits a 120x320
     * rotated column and a 21x19 mirrored sprite every frame, and every one of
     * those 54,000 pixels a frame went through nj_trans_inverse() plus two
     * format switches (nj_src_pixel and nj_dst_pixel) to be copied unchanged.
     * Along a destination row, the source advances by one pixel or one row
     * (possibly backwards).  Compute that byte step once, inverse-map only
     * the first pixel of each clipped row, and use fixed-size copies so the
     * compiler can inline the unaligned loads/stores for each pixel format.
     */
    if (mask == NULL && !xor_on && alpha == 255
        && src_format == g->surf->format && src_bpp == bpp
        && !(opaque && src_format == NJ_PIXFMT_ARGB8888)
        && (src_format != NJ_PIXFMT_ARGB8888 || rop == NJ_ROP_SET)) {
        nj_u1 *dst = (nj_u1 *)g->surf->pixels;
        nj_s8 step;
        int first = (int)(cx0 - X0);
        int n = (int)(cx1 - cx0 + 1);

        /* Every Sprite transform is the identity for a 1x1 source region. */
        if (sw == 1 && sh == 1) {
            nj_u1 *dp = dst + cy0 * g->surf->stride + cx0 * bpp;
            const nj_u1 *sp = src + (nj_s8)sy * src_stride_bytes
                           + (nj_s8)sx * src_bpp;

            if (bpp == 2) {
                nj_put16_ua(dp, nj_get16_ua(sp));
            } else if (bpp == 3) {
                dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2];
            } else {
                nj_put32_ua(dp, nj_get32_ua(sp));
            }
            return;
        }
        step = nj_trans_row_step(transform, src_bpp, src_stride_bytes);
        for (Y = cy0; Y <= cy1; Y++) {
            int u, v, i;
            nj_s8 off;
            nj_u1 *dp = dst + Y * g->surf->stride + cx0 * bpp;

            nj_trans_inverse(transform, first, (int)(Y - Y0), sw, sh, &u, &v);
            off = (nj_s8)(sy + v) * src_stride_bytes + (nj_s8)(sx + u) * src_bpp;
            /* Keep an integer offset: a backwards step after the final
             * pixel must not form a pointer before the source buffer. */
            if (bpp == 2) {
                for (i = 0; i < n; i++, off += step, dp += 2) {
                    nj_put16_ua(dp, nj_get16_ua(src + off));
                }
            } else if (bpp == 3) {
                for (i = 0; i < n; i++, off += step, dp += 3) {
                    const nj_u1 *s3 = src + off;
                    dp[0] = s3[0]; dp[1] = s3[1]; dp[2] = s3[2];
                }
            } else {
                /* Four independent address calculations for a strided row.
                 * Keep each load beside its store for overlapping views. */
                for (i = 0; i <= n - 4; i += 4, off += 4 * step, dp += 16) {
                    for (int j = 0; j < 4; ++j)
                        nj_put32_ua(dp + 4 * j, nj_get32_ua(src + (off + j * step)));
                }
                for (; i < n; i++, off += step, dp += 4)
                    nj_put32_ua(dp, nj_get32_ua(src + off));
            }
        }
        return;
    }

    /*
     * Same run, but the source is in another pixel format: 合金弹头4(完美汉化版)
     * blits a full screen of decoded ARGB8888 onto an RGB565 surface every
     * frame, which is 76800 calls to nj_src_pixel() and nj_raw_set() per frame
     * through the general loop below.  The conversions still happen per pixel,
     * but nothing else does: no inverse transform, no clip arithmetic, no
     * surface checks, no format switch per pixel for the destination.
     */
    if (transform == NJ_TRANS_NONE && mask == NULL && !xor_on
        && src_format != NJ_PIXFMT_ARGB8888 && alpha == 255) {
        int first = (int)(cx0 - X0);
        int n = (int)(cx1 - cx0 + 1);
        int i;
        nj_u1 *dst = (nj_u1 *)g->surf->pixels;

        for (Y = cy0; Y <= cy1; Y++) {
            int j = (int)(Y - Y0);
            const nj_u1 *sp = src
                + (nj_s8)(sy + j) * src_stride_bytes
                + (nj_s8)(sx + first) * src_bpp;
            nj_u1 *dp = dst + (nj_s8)Y * g->surf->stride + (nj_s8)cx0 * bpp;

            for (i = 0; i < n; i++) {
                nj_dst_pixel(dp, bpp, g->surf->format,
                             nj_src_pixel(sp, 0, src_format));
                sp += src_bpp;
                dp += bpp;
            }
        }
        return;
    }

    /*
     * ARGB8888 sprites onto a 16-bit screen: 浴火银河2完整版_7689 paints a
     * screenful of them every frame, and until this branch existed every one
     * of those pixels went through the general loop below - two function calls
     * (nj_src_pixel and nj_gfx_blend_pixel) per pixel to rediscover that an
     * alpha of 255 means "replace".  Same rule as the ARGB-to-ARGB branch: an
     * opaque pixel goes through the destination format, a translucent one is
     * blended, a transparent one is left alone, and SET copies whatever the
     * source holds.
     */
    if (transform == NJ_TRANS_NONE && mask == NULL && !xor_on
        && alpha == 255 && src_format == NJ_PIXFMT_ARGB8888
        && g->surf->format != NJ_PIXFMT_ARGB8888 && bpp != 4) {
        int first = (int)(cx0 - X0);
        int n = (int)(cx1 - cx0 + 1);
        int i;
        nj_u1 *dst = (nj_u1 *)g->surf->pixels;
        /*
         * RGB565 is what both desktop ports present, and it is the format the
         * branch above was written for: walk the rows with a two-byte
         * destination pointer and inline the blend instead of calling
         * nj_gfx_blend_pixel() per translucent pixel.  An opaque pixel and a
         * PAINT via NJ_ROP_SET still take the same packed write as the
         * general loop, so the pictures do not move.
         */
        if (g->surf->format == NJ_PIXFMT_RGB565) {
            for (Y = cy0; Y <= cy1; Y++) {
                int j = (int)(Y - Y0);
                const nj_u1 *sp = src
                    + (nj_s8)(sy + j) * src_stride_bytes
                    + (nj_s8)(sx + first) * src_bpp;
                nj_u1 *dp = dst + (nj_s8)Y * g->surf->stride
                          + (nj_s8)cx0 * bpp;
                if (rop == NJ_ROP_SET || (n >= 32 && nj_argb_row_opaque(sp, n))) {
                    nj_565_row_from_argb(dp, sp, n, bpp);
                } else if (((uintptr_t)sp & 3u) == 0 && ((uintptr_t)dp & 1u) == 0) {
                    nj_rgb565_paint_row((nj_u2 *)dp, (const nj_u4 *)sp, n);
                } else {
                    for (i = 0; i < n; ++i, dp += 2) {
                        nj_u4 c = nj_word_get(sp, i);
                        if ((c >> 24) == 255u) nj_put16_ua(dp, nj_argb_to_565(c));
                        else if (c >> 24) nj_blend565(dp, c);
                    }
                }
            }
            return;
        }

        for (Y = cy0; Y <= cy1; Y++) {
            int j = (int)(Y - Y0);
            const nj_u1 *sp = src
                + (nj_s8)(sy + j) * src_stride_bytes
                + (nj_s8)(sx + first) * src_bpp;
            nj_u1 *dp = dst + (nj_s8)Y * g->surf->stride
                      + (nj_s8)cx0 * bpp;

            for (i = 0; i < n; i++) {
                nj_u4 c = nj_word_get(sp, 0);
                int sa = (int)((c >> 24) & 0xFFu);

                if (rop == NJ_ROP_SET || sa >= 255) {
                    nj_dst_pixel(dp, bpp, g->surf->format, c);
                } else if (sa > 0) {
                    nj_gfx_blend_pixel(g->surf, (int)cx0 + i, (int)Y, c, 255);
                }
                sp += src_bpp;
                dp += bpp;
            }
        }
        return;
    }

    /*
     * An ARGB8888 source under rop PAINT cannot be copied blindly, but most
     * titles paint opaque images: 合金弹头4(完美汉化版) drawRegions a full
     * screen of decoded ARGB8888 onto an ARGB8888 surface every frame, and
     * every one of those pixels has alpha 255 - so the general loop below
     * spends its time rediscovering that.  Read the pixel, take the copy when
     * it is opaque, and blend only where the image really is translucent.
     */
    if (transform == NJ_TRANS_NONE && mask == NULL && !xor_on
        && alpha == 255 && src_format == NJ_PIXFMT_ARGB8888
        && g->surf->format == NJ_PIXFMT_ARGB8888 && src_bpp == bpp
        && (rop != NJ_ROP_SET || opaque)) {
        int first = (int)(cx0 - X0);
        int n = (int)(cx1 - cx0 + 1);
        nj_u1 *dst = (nj_u1 *)g->surf->pixels;

        for (Y = cy0; Y <= cy1; Y++) {
            int j = (int)(Y - Y0);
            const nj_u1 *sp = src
                + (nj_s8)(sy + j) * src_stride_bytes
                + (nj_s8)(sx + first) * src_bpp;
            nj_u1 *dp = dst + (nj_s8)Y * g->surf->stride + (nj_s8)cx0 * bpp;
            nj_u4 probe[NJ_GFX_BLIT_GROUP];
            int probe_n = 0;
            int left = n;
            int use_groups = 0;

            if (opaque) {
                /* drawRGB(processAlpha=false) onto an ARGB render target:
                 * one read and write per pixel, no staging allocation/copy. */
                int t;
                for (t = 0; t < n; ++t) {
                    nj_put32_ua(dp, nj_word_get(sp, 0) | 0xFF000000u);
                    sp += 4;
                    dp += 4;
                }
                continue;
            }

            /*
             * An opaque row of a painted image is a plain copy; the probe
             * below would arrive at the same answer eight pixels at a time.
             * Short rows - HUD sprites, text strips - are cheaper to walk
             * eight pixels at a time than to scan for an answer that is
             * usually no, so the row test only pays for itself from 32
             * pixels on.
             */
            if (n >= 32 && nj_argb_row_opaque(sp, n)) {
                nj_copy_bytes_fast(dp, sp, n * 4);
                continue;
            }

            /*
             * Two thirds of the pixels of such a painted image are fully
             * transparent or fully opaque, and both are whole-group facts:
             * OR the alpha bytes and a zero result means the whole group can
             * be skipped, AND them and 0xFF means it can be copied 32 bytes at
             * a time.  A row of a sprite is usually uniform in that respect,
             * so one probe group decides the row; an image of soft-edged
             * overlays, where every group would fail the probe, keeps the
             * per-pixel loop and pays only eight reads for the probe.
             */
            if (n >= NJ_GFX_BLIT_GROUP) {
                nj_u4 probe_and = 0xFFFFFFFFu;
                nj_u4 probe_or = 0u;
                int t;

                for (t = 0; t < NJ_GFX_BLIT_GROUP; t++) {
                    nj_u4 p = nj_word_get(sp + (nj_s8)t * 4, 0);

                    probe[t] = p;
                    probe_and &= p;
                    probe_or |= p;
                }
                probe_n = NJ_GFX_BLIT_GROUP;
                use_groups = (((probe_or >> 24) & 0xFFu) == 0u)
                          || (((probe_and >> 24) & 0xFFu) == 0xFFu);
            }
            if (!use_groups) {
                int t;

                for (t = 0; t < probe_n; t++) {
                    nj_paint_argb_pixel(dp + (nj_s8)t * 4, probe[t]);
                }
                sp += (nj_s8)probe_n * 4;
                dp += (nj_s8)probe_n * 4;
                left -= probe_n;
                while (left > 0) {
                    nj_paint_argb_pixel(dp, nj_word_get(sp, 0));
                    sp += 4;
                    dp += 4;
                    left--;
                }
                continue;
            }
            {
                int mixed = 0;

                while (left > 0) {
                    nj_u4 grp[NJ_GFX_BLIT_GROUP];
                    nj_u4 acc_and = 0xFFFFFFFFu;
                    nj_u4 acc_or = 0u;
                    int m = left > NJ_GFX_BLIT_GROUP ? NJ_GFX_BLIT_GROUP : left;
                    int t;

                    for (t = 0; t < m; t++) {
                        grp[t] = nj_word_get(sp + (nj_s8)t * 4, 0);
                        acc_and &= grp[t];
                        acc_or |= grp[t];
                    }
                    if (((acc_or >> 24) & 0xFFu) == 0u) {
                        /* every pixel is transparent: nothing to write */
                    } else if (((acc_and >> 24) & 0xFFu) == 0xFFu) {
                        nj_copy_bytes_fast(dp, (const nj_u1 *)grp, m * 4);
                    } else {
                        for (t = 0; t < m; t++) {
                            nj_paint_argb_pixel(dp + (nj_s8)t * 4, grp[t]);
                        }
                        /*
                         * A row whose probe passed but that keeps handing back
                         * partial groups is a soft gradient, not an opaque
                         * sprite: after a few, the plain loop is cheaper than
                         * the group machinery.
                         */
                        if (++mixed > 4) {
                            sp += (nj_s8)m * 4;
                            dp += (nj_s8)m * 4;
                            left -= m;
                            break;
                        }
                    }
                    sp += (nj_s8)m * 4;
                    dp += (nj_s8)m * 4;
                    left -= m;
                }
                while (left > 0) {
                    nj_paint_argb_pixel(dp, nj_word_get(sp, 0));
                    sp += 4;
                    dp += 4;
                    left--;
                }
            }
        }
        return;
    }

    /* Transformed ARGB PAINT: inverse-map once per clipped row, then advance
     * the source by a signed byte step.  Reuse the exact source-over helpers
     * from the untransformed blits; zero alpha skips, 255 replaces, and all
     * intermediate values retain the same integer rounding.  Mask and XOR
     * keep their general path below. */
    if (mask == NULL && !xor_on && alpha == 255 && rop != NJ_ROP_SET
        && src_format == NJ_PIXFMT_ARGB8888
        && (g->surf->format == NJ_PIXFMT_ARGB8888
            || g->surf->format == NJ_PIXFMT_RGB565)) {
        nj_s8 step;
        nj_u1 *dst = (nj_u1 *)g->surf->pixels;
        int first = (int)(cx0 - X0), n = (int)(cx1 - cx0 + 1);
        /* Grouped reads must not observe a different source when a C caller
         * supplies overlapping image views. Keep the old pixel order then. */
        uintptr_t sbase = (uintptr_t)src, dbase = (uintptr_t)dst;
        int grouped_width = n;
        if (image_height <= 0 ||
            (sbase <= dbase ? (nj_u8)(dbase - sbase) < (nj_u8)src_stride_bytes * image_height
                            : (nj_u8)(sbase - dbase) < (nj_u8)g->surf->stride * g->surf->height))
            grouped_width = 0;

        if (sw == 1 && sh == 1) {
            nj_u4 c = nj_word_get(src + (nj_s8)sy * src_stride_bytes + (nj_s8)sx * 4, 0);
            nj_u1 *dp = dst + cy0 * g->surf->stride + cx0 * bpp;

            if (bpp == 4) {
                nj_paint_argb_pixel(dp, c);
            } else if ((c >> 24) == 255) {
                nj_dst_pixel(dp, 2, NJ_PIXFMT_RGB565, c);
            } else if ((c >> 24) != 0) {
                nj_blend565(dp, c);
            }
            return;
        }
        step = nj_trans_row_step(transform, 4, src_stride_bytes);
        for (Y = cy0; Y <= cy1; Y++) {
            int u, v, i;
            nj_s8 off;
            nj_u1 *dp = dst + Y * g->surf->stride + cx0 * bpp;

            nj_trans_inverse(transform, first, (int)(Y - Y0), sw, sh, &u, &v);
            off = (nj_s8)(sy + v) * src_stride_bytes + (nj_s8)(sx + u) * 4;
            /* Advance an integer offset so the final backwards step never
             * constructs a pointer before the source allocation. */
            if (bpp == 4) {
                /* Rotated sprites often have runs of opaque colour. Copy four
                 * sampled texels together when all four replace the target. */
                for (i = 0; i <= grouped_width - 4; i += 4, off += 4 * step, dp += 16) {
                    nj_u4 p[4];
                    for (int j = 0; j < 4; ++j)
                        p[j] = nj_word_get(src + (off + j * step), 0);
                    if (((p[0] & p[1] & p[2] & p[3]) >> 24) == 255u) {
                        memcpy(dp, p, sizeof p);
                    } else {
                        for (int j = 0; j < 4; ++j)
                            nj_paint_argb_pixel(dp + 4 * j, p[j]);
                    }
                }
                for (; i < n; i++, off += step, dp += 4)
                    nj_paint_argb_pixel(dp, nj_word_get(src + off, 0));
            } else {
                for (i = 0; i < n; i++, off += step, dp += 2) {
                    nj_u4 c = nj_word_get(src + off, 0);
                    nj_u4 a = c >> 24;

                    if (a == 255) {
                        nj_dst_pixel(dp, 2, NJ_PIXFMT_RGB565, c);
                    } else if (a != 0) {
                        nj_blend565(dp, c);
                    }
                }
            }
        }
        return;
    }

    for (Y = cy0; Y <= cy1; Y++) {
        int j = (int)(Y - Y0);

        for (X = cx0; X <= cx1; X++) {
            int i = (int)(X - X0);
            int u, v, sa;
            nj_u4 sp;

            nj_trans_inverse(transform, i, j, sw, sh, &u, &v);
            sp = nj_src_pixel(src, ((nj_s8)(sy + v)) * src_stride_bytes
                                   + (nj_s8)(sx + u) * src_bpp,
                              src_format);
            if (opaque) sp |= 0xFF000000u;

            if (mask) {
                nj_u4 mp = nj_word_get(mask, (nj_s8)j * mask_stride + i);
                if (((mp >> 24) & 0xFFu) == 0u) {
                    continue;
                }
            }

            sa = (src_format == NJ_PIXFMT_ARGB8888)
               ? (int)((sp >> 24) & 0xFFu) : 255;
            sa = (sa * alpha + 127) / 255;

            if (xor_on) {
                /* XOR blit: the destination is XORed with the source pixel,
                 * with xor_argb as an extra mask (0 for a plain dst ^= src,
                 * which is how the game package erases and restores a
                 * sprite without knowing the background). */
                nj_u4 dst, val;
                if (rop != NJ_ROP_SET && sa == 0) {
                    continue;
                }
                dst = nj_surface_get(g->surf, (int)X, (int)Y);
                val = nj_surface_format_color(g->surf->format, dst)
                    ^ nj_surface_format_color(g->surf->format, sp)
                    ^ nj_surface_format_color(g->surf->format, xor_argb);
                nj_raw_set(g->surf, (int)X, (int)Y, bpp, val);
                continue;
            }
            if (rop == NJ_ROP_SET) {
                nj_raw_set(g->surf, (int)X, (int)Y, bpp,
                           nj_surface_format_color(g->surf->format, sp));
                continue;
            }
            if (sa == 0) {
                continue;
            }
            if (sa >= 255) {
                nj_raw_set(g->surf, (int)X, (int)Y, bpp,
                           nj_surface_format_color(g->surf->format, sp));
                continue;
            }
            nj_gfx_blend_pixel(g->surf, (int)X, (int)Y, sp, alpha);
        }
    }
}

void nj_gfx_blit_software(const nj_gfx *g, const nj_gfx_blit *blit)
{
    nj_gfx software;
    if (!g || !blit) {
        return;
    }
    software = *g;
    software.mirror = NULL; /* backend replay of an already mirrored blit */
    nj_gfx_set_accel(&software, NULL, NULL);
    software.fill_rect = NULL;
    software.fill_ud = NULL;
    nj_region_draw(&software, blit->pixels, blit->stride, 0, blit->format,
                   blit->mask, blit->mask_width, blit->mask_height,
                   blit->sx, blit->sy, blit->width, blit->height,
                   blit->transform, blit->rop, blit->xor_enabled,
                   blit->xor_color, blit->dx, blit->dy, blit->alpha);
}

/* Clamp a requested source region to the image; 0 when nothing is left. */
static int nj_image_region(const nj_image *img, int *sx, int *sy, int *sw,
                           int *sh)
{
    if (!img || !img->pixels || *sw <= 0 || *sh <= 0) {
        return 0;
    }
    if (*sx < 0) {
        *sw += *sx;
        *sx = 0;
    }
    if (*sy < 0) {
        *sh += *sy;
        *sy = 0;
    }
    if (*sx >= img->width || *sy >= img->height) {
        return 0;
    }
    /* Origins are now nonnegative and inside the image.  Compare with the
     * remaining extent rather than adding an untrusted width/height, which
     * can overflow even for a tiny image (e.g. sx=1, sw=INT_MAX). */
    if (*sw > img->width - *sx) {
        *sw = img->width - *sx;
    }
    if (*sh > img->height - *sy) {
        *sh = img->height - *sy;
    }
    return (*sw > 0 && *sh > 0) ? 1 : 0;
}

/* Effective source format of an nj_image; unknown values mean ARGB8888. */
static int nj_image_format(const nj_image *img)
{
    if (img->format == NJ_PIXFMT_RGB565 || img->format == NJ_PIXFMT_RGB888) {
        return img->format;
    }
    return NJ_PIXFMT_ARGB8888;
}

static inline int nj_try_full_rgb565_blit(nj_gfx *g, const nj_image *img,
                                          int fmt, int dx, int dy,
                                          int sx, int sy, int sw, int sh)
{
    if (fmt == NJ_PIXFMT_RGB565 && g->surf && g->surf->format == NJ_PIXFMT_RGB565 &&
        !g->use_xor && !g->mirror &&
        dx == 0 && dy == 0 && sx == 0 && sy == 0 &&
        g->translate_x == 0 && g->translate_y == 0 &&
        g->clip_x == 0 && g->clip_y == 0 &&
        sw == img->width && sw == g->surf->width &&
        g->clip_w == sw && sh <= g->surf->height && g->clip_h >= sh &&
        g->surf->stride == sw * 2 && g->surf->pixels && img->pixels) {
        memcpy(g->surf->pixels, img->pixels, (size_t)sh * (size_t)sw * 2u);
        return 1;
    }
    return 0;
}

void nj_gfx_draw_image(nj_gfx *g, const nj_image *img, int dx, int dy,
                       int sx, int sy, int sw, int sh)
{
    int rop, fmt;

    if (!g || !nj_image_region(img, &sx, &sy, &sw, &sh)) {
        return;
    }
    NJ2D_OP(NJ2D_IMAGE, !g->use_xor && !img->has_alpha);
    fmt = nj_image_format(img);
    if (nj_try_full_rgb565_blit(g, img, fmt, dx, dy, sx, sy, sw, sh)) {
        return;
    }
    /* No ROP parameter: the blend mode decides.  SRC_OVER (the default) is
     * the MIDP drawImage rule — transparent pixels leave the destination
     * alone, partially transparent pixels are composited. */
    rop = (g->blend == NJ_BLEND_SRC_OVER) ? NJ_ROP_PAINT : NJ_ROP_SET;
    nj_region_draw(g, (const nj_u1 *)img->pixels,
                   (nj_s8)img->width * nj_image_bpp(fmt), img->height, fmt,
                   NULL, 0, 0, sx, sy, sw, sh, NJ_TRANS_NONE, rop,
                   g->use_xor, g->xor_color, dx, dy, 255);
}

void nj_gfx_draw_image_rop(nj_gfx *g, const nj_image *img, int dx, int dy,
                           int sx, int sy, int sw, int sh, int rop,
                           int transform)
{
    int fmt;

    if (!g || !nj_image_region(img, &sx, &sy, &sw, &sh)) {
        return;
    }
    NJ2D_OP(NJ2D_IMAGE_ROP, !g->use_xor && transform == 0
            && (rop == NJ_ROP_SET || (!img->has_alpha && rop == NJ_ROP_PAINT)));
    fmt = nj_image_format(img);
    if (transform == NJ_TRANS_NONE &&
        nj_try_full_rgb565_blit(g, img, fmt, dx, dy, sx, sy, sw, sh)) {
        return;
    }
    nj_region_draw(g, (const nj_u1 *)img->pixels,
                   (nj_s8)img->width * nj_image_bpp(fmt), img->height, fmt,
                   NULL, 0, 0, sx, sy, sw, sh, transform, rop,
                   g->use_xor, g->xor_color, dx, dy, 255);
}

void nj_gfx_draw_rgb(nj_gfx *g, const nj_u1 *rgb, int scanlen, int alpha,
                     int dx, int dy, int sx, int sy, int sw, int sh,
                     int rop, int transform)
{
    /* `rgb` is a tightly packed 3-byte-per-pixel RGB stream (what the MIDP
     * drawRGB path repacks its int[] into); `scanlen` is the row pitch in
     * BYTES, (sx, sy) is the region origin in PIXELS, and `alpha` is the
     * global opacity (255 = opaque) because this layout carries no per-pixel
     * alpha. */
    if (!g || !rgb || sw <= 0 || sh <= 0 || scanlen <= 0) {
        return;
    }
    NJ2D_OP(NJ2D_RGB, !g->use_xor && transform == 0
            && (rop == NJ_ROP_SET || (alpha == 255 && rop == NJ_ROP_PAINT)));
    nj_region_draw(g, rgb, scanlen, 0, NJ_PIXFMT_RGB888, NULL, 0, 0,
                   sx, sy, sw, sh, transform, rop,
                   g->use_xor, g->xor_color, dx, dy, alpha);
}

void nj_gfx_draw_region(nj_gfx *g, const nj_image *src, int sx, int sy, int sw,
                        int sh, int transform, int is_xor, nj_u4 xor_argb,
                        const nj_image *clip_src, int dx, int dy, int rop)
{
    const nj_u1 *mask = NULL;
    int mask_stride = 0, mask_height = 0;
    int xor_on, fmt;

    if (!g || !nj_image_region(src, &sx, &sy, &sw, &sh)) {
        return;
    }
    if (clip_src && clip_src->pixels && clip_src->width > 0
        && clip_src->height > 0) {
        mask = (const nj_u1 *)clip_src->pixels;
        mask_stride = clip_src->width;
        mask_height = clip_src->height;
    }
    /* The caller's is_xor/xor_argb pair drives sprite drawing; the graphics
     * context's own XOR mode also applies. */
    xor_on = is_xor || g->use_xor;
    NJ2D_OP(NJ2D_IMAGE_ROP, !xor_on && transform == 0 && mask == NULL
            && !src->has_alpha && rop == NJ_ROP_PAINT);
    fmt = nj_image_format(src);
    nj_region_draw(g, (const nj_u1 *)src->pixels,
                   (nj_s8)src->width * nj_image_bpp(fmt), src->height, fmt,
                   mask, mask_stride, mask_height, sx, sy, sw, sh, transform, rop,
                   xor_on, is_xor ? xor_argb : g->xor_color, dx, dy, 255);
}
