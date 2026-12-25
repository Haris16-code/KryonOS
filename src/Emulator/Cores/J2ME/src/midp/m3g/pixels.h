#ifndef NJ_M3G_PIXELS_H
#define NJ_M3G_PIXELS_H

#include "nj2me/nj_types.h"

/* For 0 <= n <= 255*255+127, floor(n/255) = ((n+1)*257)>>16.
 * RV32 GCC otherwise emits a hardware division for every channel. */
static inline nj_u4 sw_div255(nj_u4 n)
{
    return ((n + 1u) * 257u) >> 16;
}

/* The two halves each hold a sum of products with total weight 255.
 * Adding 1 and the high byte cannot carry into the adjacent half. */
static inline nj_u4 sw_pair_div255(nj_u4 pair)
{
    const nj_u4 mask = 0x00ff00ffu;
    return ((pair + 0x00010001u + ((pair >> 8) & mask)) >> 8) & mask;
}

static inline nj_u4 sw_blend_alpha_argb(nj_u4 src, nj_u4 dst)
{
    const nj_u4 mask = 0x00ff00ffu;
    nj_u4 a = src >> 24, inv = 255u - a;
    nj_u4 rb = (src & mask) * a + (dst & mask) * inv;
    /* Alpha out = a + dst_alpha * inv / 255. */
    nj_u4 ag = (((src >> 8) & 255u) | 0x00ff0000u) * a +
               ((dst >> 8) & mask) * inv;
    return sw_pair_div255(rb) | (sw_pair_div255(ag) << 8);
}

/* Keep the clamp in the texel domain. RV32F's unsigned conversion
 * saturates negative inputs to zero and positive overflow to UINT_MAX.
 * Use the explicit instruction only on RISC-V, since an out-of-range C
 * float-to-unsigned cast would be undefined. */
static inline nj_u4 sw_tex_coord(float x, nj_u4 last)
{
#if defined(__riscv) && defined(__riscv_flen) && __riscv_flen >= 32
    nj_u4 u;
    __asm__("fcvt.wu.s %0, %1, rtz" : "=r"(u) : "f"(x));
    return u < last ? u : last;
#else
    if (x <= 0.f) return 0;
    if (!(x < (float)last)) return last;
    return (nj_u4)x;
#endif
}

static inline int sw_nearest_coord(float s, int size)
{
    return (int)sw_tex_coord(s * (float)size, (nj_u4)size - 1u);
}

/* Every finite binary32 coordinate of magnitude >= 2^23 has no
 * fractional part. A non-finite projection samples the tile origin.
 * Avoid converting either case to an out-of-range signed integer. */
static inline float sw_repeat_unit(float s)
{
#if defined(__riscv) && defined(__riscv_flen) && __riscv_flen >= 32
    /* The F extension can round down directly. Clamp infinities and NaNs
     * to integral tile boundaries before converting. fmin.s/fmax.s return
     * the numeric operand when exactly one operand is NaN. */
    nj_s4 tile;
    float bounded, f;
    __asm__("fmin.s %0, %1, %2" : "=f"(bounded) : "f"(s), "f"(8388608.f));
    __asm__("fmax.s %0, %1, %2" : "=f"(bounded) : "f"(bounded), "f"(-8388608.f));
    __asm__("fcvt.w.s %0, %1, rdn" : "=r"(tile) : "f"(bounded));
    f = bounded - (float)tile;
#else
    if (s >= 0.f && s < 1.f) return s;
    if (!(s > -8388608.f && s < 8388608.f)) return 0.f;
    float f = s - (float)(nj_s4)s;
    if (f < 0.f) f += 1.f;
#endif
    /* A tiny negative fraction may round to exactly one. Keep the
     * last texel even on large textures, where 0.999 skips columns. */
    return f < 1.f ? f : 0x1.fffffep-1f;
}

static inline float sw_clamp_unit(float s)
{
    return !(s > 0.f) ? 0.f : s < 1.f ? s : 1.f;
}

static inline int sw_repeat_coord(float s, int size)
{
    /* A normalized fraction is strictly below one. With positive int
     * texture dimensions the product rounds below the upper edge. */
    return (int)(sw_repeat_unit(s) * (float)size);
}

/* Rounded Q8 coordinate relative to the first texel centre. A weight of
 * 256 selects the next texel with weight zero. Dimensions are <= 32768
 * so the rounding bias is representable even at the far edge. */
static inline nj_u4 sw_clamp_q8(float s, int size)
{
    float x = s * (float)size - 0.5f;
    if (x != x) return 0;
    return sw_tex_coord(x * 256.0f + 0.5f, (nj_u4)(size - 1) << 8);
}

/* RGBA bytes in memory, ARGB word at the call site. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
static inline nj_u4 sw_linear_rgba(const nj_u1 *tex, int w, int h, float s, float t)
{
    nj_u4 x = sw_clamp_q8(s, w), y = sw_clamp_q8(t, h);
    nj_u4 u = x >> 8, v = y >> 8;
    nj_size right = u + 1u < (nj_u4)w ? 4u : 0u;
    nj_size below = v + 1u < (nj_u4)h ? (nj_size)w * 4u : 0u;
    const nj_u1 *p = tex + ((nj_size)v * (nj_size)w + u) * 4u;
    const nj_u1 *q = p + right, *r = p + below, *b = r + right;
    /* Reuse the four weights for each channel. Byte loads also cover
     * unaligned image data and require no endian-specific unpacking. */
    nj_u4 fu = x & 255u, fv = y & 255u;
    nj_u4 w11 = fu * fv;
    nj_u4 w10 = (fu << 8) - w11, w01 = (fv << 8) - w11;
    nj_u4 w00 = 65536u - w10 - w01 - w11;
    nj_u4 red   = p[0]*w00 + q[0]*w10 + r[0]*w01 + b[0]*w11;
    nj_u4 green = p[1]*w00 + q[1]*w10 + r[1]*w01 + b[1]*w11;
    nj_u4 blue  = p[2]*w00 + q[2]*w10 + r[2]*w01 + b[2]*w11;
    nj_u4 alpha = p[3]*w00 + q[3]*w10 + r[3]*w01 + b[3]*w11;
    return ((alpha >> 16) << 24) | (red & 0x00ff0000u) |
           ((green >> 16) << 8) | (blue >> 16);
}
#endif
