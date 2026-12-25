/* nano_j2me - exact ARGB8888 to RGB565 operations for software and port blitters. */
#ifndef NJ_RGB565_H
#define NJ_RGB565_H

#include "nj_types.h"

static inline nj_u2 nj_argb_to_565(nj_u4 c)
{
    return (nj_u2)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
}

/* Two 8-bit channels in separate 16-bit lanes. Each weighted sum is at
 * most 255*255. Adding the rounding bias and the high byte in each lane
 * gives exactly (sum + 127) / 255, without carries between channels. */
static inline nj_u4 nj_blend_pair(nj_u4 dst, nj_u4 src, nj_u4 a)
{
    const nj_u4 lanes = 0x00ff00ffu;
    nj_u4 sum = src * a + dst * (255u - a) + 0x00800080u;
    return ((sum + ((sum >> 8) & lanes)) >> 8) & lanes;
}

static inline nj_u2 nj_rgb565_blend(nj_u2 v, nj_u4 argb)
{
    nj_u4 a = argb >> 24;
    /* Expand 5-bit red and blue in separate lanes by replicating their
     * three high bits. Green needs two replicated bits. */
    nj_u4 rb = ((v & 0xf800u) << 8) | ((v & 31u) << 3);
    nj_u4 g = (v >> 3) & 0xfcu;
    rb |= (rb >> 5) & 0x00070007u;
    g |= g >> 6;
    rb = nj_blend_pair(rb, argb & 0x00ff00ffu, a);
    g = nj_blend_pair(g, (argb >> 8) & 255u, a);
    return (nj_u2)(((rb >> 8) & 0xf800u) | ((g & 0xfcu) << 3) | ((rb >> 3) & 31u));
}

static inline void nj_rgb565_paint_pixel(nj_u2 *d, nj_u4 c)
{
    if ((c >> 24) == 255u) *d = nj_argb_to_565(c);
    else if (c >> 24) *d = nj_rgb565_blend(*d, c);
}

/* Naturally aligned, non-overlapping rows. Keep the four samples in
 * registers while checking alpha. Fully transparent blocks touch no
 * destination memory, including on a write-allocate framebuffer. */
static inline void nj_rgb565_paint_row(nj_u2 *d, const nj_u4 *s, int n)
{
    while (n >= 4) {
        nj_u4 a = s[0], b = s[1], c = s[2], e = s[3];
        if ((a & b & c & e) >= 0xff000000u) {
            d[0] = nj_argb_to_565(a);
            d[1] = nj_argb_to_565(b);
            d[2] = nj_argb_to_565(c);
            d[3] = nj_argb_to_565(e);
        } else if ((a | b | c | e) >> 24) {
            nj_rgb565_paint_pixel(d, a);
            nj_rgb565_paint_pixel(d + 1, b);
            nj_rgb565_paint_pixel(d + 2, c);
            nj_rgb565_paint_pixel(d + 3, e);
        }
        d += 4;
        s += 4;
        n -= 4;
    }
    while (n-- > 0) nj_rgb565_paint_pixel(d++, *s++);
}

#endif /* NJ_RGB565_H */
