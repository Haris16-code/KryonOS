/* ------------------------------------------------------------------ */
/* com.nokia.mid.ui.DirectGraphics                                     */
/* ------------------------------------------------------------------ */
/*
 * Nokia's DirectGraphics is an INTERFACE and twelve of the titles collected
 * under tests/games call it.  The interface itself is declared next door in
 * nj_lib_nokia.c; the METHODS live here for two reasons.  This is the file
 * that can reach the nj_gfx primitives, and invokeinterface dispatches on the
 * receiver's runtime class - so the object DirectUtils.getDirectGraphics()
 * hands back is the Graphics itself, and for the call to resolve the methods
 * have to be on Graphics.
 *
 * Pixel formats below use the Nokia SDK's public numeric constants.
 */

NJFN(dg_setARGBColor)
{
    /* Zero alpha is transparent, including subsequent MIDP drawing. */
    fput_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT, NJ_ARG_INT(args, 0));
    return NJ_OK;
}

NJFN(dg_getNativePixelFormat)
{
    nj_gfx g;
    nj_surface sc;
    if (!gfx_load(vm, NJ_THIS(args), &g, &sc)) return NJ_ERR;
    ret->i = g.surf->format == NJ_PIXFMT_RGB565 ? 565
           : g.surf->format == NJ_PIXFMT_RGB888 ? 888 : 8888;
    return NJ_OK;
}

/* Nokia rotates counterclockwise, then flips the resulting image along
 * its destination axes. MIDP's eight transforms cover all combinations. */
NJFN(dg_drawImage)
{
    static const nj_u1 transforms[4][4] = {
        {NJ_TRANS_NONE, NJ_TRANS_MIRROR, NJ_TRANS_MIRROR_ROT180, NJ_TRANS_ROT180},
        {NJ_TRANS_ROT270, NJ_TRANS_MIRROR_ROT90, NJ_TRANS_MIRROR_ROT270, NJ_TRANS_ROT90},
        {NJ_TRANS_ROT180, NJ_TRANS_MIRROR_ROT180, NJ_TRANS_MIRROR, NJ_TRANS_NONE},
        {NJ_TRANS_ROT90, NJ_TRANS_MIRROR_ROT270, NJ_TRANS_MIRROR_ROT90, NJ_TRANS_ROT270}
    };
    nj_s4 manipulation = NJ_ARG_INT(args, 4);
    nj_s4 rotation = manipulation & ~0x6000;
    nj_ref img = NJ_ARG_REF(args, 0);
    int w, h;
    nj_value a[10];

    if (!img) return nj_throw(vm, "java/lang/NullPointerException", "image is null");
    if (rotation < 0 || rotation > 270 || rotation % 90 != 0)
        return nj_throw(vm, "java/lang/IllegalArgumentException", "invalid image manipulation");
    if (!img_dims(vm, img, &w, &h))
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image has no dimensions");
    a[0].r = NJ_THIS(args);
    a[1].r = img;
    a[2].i = a[3].i = 0;
    a[4].i = w; a[5].i = h;
    a[6].i = transforms[rotation / 90][(manipulation >> 13) & 3];
    a[7] = args[1]; a[8] = args[2]; a[9] = args[3];
    return g_drawRegion(vm, th, a + 1, ret);
}

/* ceil(x at y). Each coordinate difference is at most UINT32_MAX, so the
 * unsigned product fits uint64_t even when its signed equivalent would not. */
static nj_s8 dg_edge_ceil(nj_s4 x0, nj_s4 y0, nj_s4 x1, nj_s4 y1, nj_s8 y)
{
    nj_s8 dx;
    nj_u8 dy, t, product;
    if (y0 > y1) {
        nj_s4 swap = x0; x0 = x1; x1 = swap;
        swap = y0; y0 = y1; y1 = swap;
    }
    dx = (nj_s8)x1 - x0;
    dy = (nj_u8)((nj_s8)y1 - y0);
    t = (nj_u8)(y - y0);
    product = (nj_u8)(dx < 0 ? -dx : dx) * t;
    return dx < 0 ? (nj_s8)x0 - (nj_s8)(product / dy)
                  : (nj_s8)x0 + (nj_s8)(product / dy) + (product % dy != 0);
}

static inline nj_s4 dg_edge_ceil32(nj_s4 x0, nj_s4 y0, nj_s4 x1, nj_s4 y1, nj_s4 y)
{
    nj_s4 dx, dy, t;
    nj_u4 adx, prod;
    if (y0 > y1) {
        nj_s4 swap = x0; x0 = x1; x1 = swap;
        swap = y0; y0 = y1; y1 = swap;
    }
    dx = x1 - x0;
    dy = y1 - y0;
    t = y - y0;
    adx = (nj_u4)(dx < 0 ? -dx : dx);
    prod = adx * (nj_u4)t;
    return dx < 0 ? x0 - (nj_s4)(prod / (nj_u4)dy)
                  : x0 + (nj_s4)(prod / (nj_u4)dy) + ((prod % (nj_u4)dy) != 0u);
}

static nj_status dg_fill_poly(nj_vm *vm, nj_gfx *g,
                              const nj_s4 *xs, const nj_s4 *ys, nj_s4 n)
{
    nj_s8 cross_stack[64];
    nj_s8 ymin, ymax, y, *crossings;
    nj_s4 i, j;
    int heap_buf = 0;
    int fits32 = 1;
    if (n < 3 || g->clip_w <= 0 || g->clip_h <= 0 || !(g->color >> 24))
        return NJ_OK;
    ymin = ymax = ys[0];
    for (i = 0; i < n; ++i) {
        nj_s4 vx = xs[i], vy = ys[i];
        if (vy < ymin) ymin = vy;
        if (vy > ymax) ymax = vy;
        if (vx < -32768 || vx > 32767 || vy < -32768 || vy > 32767) fits32 = 0;
    }
    if (g->translate_x < -32768 || g->translate_x > 32767 ||
        g->translate_y < -32768 || g->translate_y > 32767) fits32 = 0;
    ymin += g->translate_y; ymax += g->translate_y;
    if (ymin < g->clip_y) ymin = g->clip_y;
    if (ymax > (nj_s8)g->clip_y + g->clip_h) ymax = (nj_s8)g->clip_y + g->clip_h;
    if (ymin >= ymax) return NJ_OK;
    if (n <= 64) {
        crossings = cross_stack;
    } else {
        nj_u8 bytes = (nj_u8)n * sizeof(*crossings);
        if (bytes > (nj_size)-1) return nj_throw_oom(vm);
        crossings = (nj_s8 *)nj_host_alloc(vm, (nj_size)bytes);
        if (!crossings) return nj_throw_oom(vm);
        heap_buf = 1;
    }
    if (fits32) {
        nj_s4 cross32_stack[64];
        nj_s4 *c32 = (n <= 64) ? cross32_stack : (nj_s4 *)crossings;
        nj_s4 tx = (nj_s4)g->translate_x;
        nj_s4 ty = (nj_s4)g->translate_y;
        nj_s4 cx0 = (nj_s4)g->clip_x;
        nj_s4 cx1 = cx0 + (nj_s4)g->clip_w;
        nj_gfx row = *g;
        row.translate_x = row.translate_y = 0;
        row.blend = 1; row.use_xor = 0;
        for (nj_s4 y32 = (nj_s4)ymin; y32 < (nj_s4)ymax; ++y32) {
            nj_s4 uy = y32 - ty;
            nj_s4 count = 0;
            for (i = 0, j = n - 1; i < n; j = i++) {
                nj_s4 yi = ys[i], yj = ys[j];
                if ((yi <= uy && yj > uy) || (yj <= uy && yi > uy)) {
                    nj_s4 val = dg_edge_ceil32(xs[i], yi, xs[j], yj, uy) + tx;
                    nj_s4 k = count++;
                    while (k > 0 && c32[k - 1] > val) {
                        c32[k] = c32[k - 1];
                        k--;
                    }
                    c32[k] = val;
                }
            }
            for (i = 0; i + 1 < count; i += 2) {
                nj_s4 left = c32[i], right = c32[i + 1];
                if (left < cx0) left = cx0;
                if (right > cx1) right = cx1;
                if (left >= right) continue;
                nj_gfx_fill_rect(&row, (int)left, (int)y32, (int)(right - left), 1);
            }
        }
    } else {
        for (y = ymin; y < ymax; ++y) {
            nj_s8 uy = y - g->translate_y;
            nj_s4 count = 0;
            for (i = 0, j = n - 1; i < n; j = i++) {
                if (((nj_s8)ys[i] <= uy && (nj_s8)ys[j] > uy) ||
                    ((nj_s8)ys[j] <= uy && (nj_s8)ys[i] > uy)) {
                    nj_s8 val = dg_edge_ceil(xs[i], ys[i], xs[j], ys[j], uy)
                              + g->translate_x;
                    nj_s4 k = count++;
                    while (k > 0 && crossings[k - 1] > val) {
                        crossings[k] = crossings[k - 1];
                        k--;
                    }
                    crossings[k] = val;
                }
            }
            for (i = 0; i + 1 < count; i += 2) {
                nj_s8 left = crossings[i], right = crossings[i + 1];
                nj_gfx row = *g;
                if (left < g->clip_x) left = g->clip_x;
                if (right > (nj_s8)g->clip_x + g->clip_w)
                    right = (nj_s8)g->clip_x + g->clip_w;
                if (left >= right) continue;
                row.translate_x = row.translate_y = 0;
                row.blend = 1; row.use_xor = 0;
                nj_gfx_fill_rect(&row, (int)left, (int)y, (int)(right - left), 1);
            }
        }
    }
    if (heap_buf) nj_host_free(vm, crossings);
    return NJ_OK;
}

/* A closed outline is one coverage operation: shared vertices, retraced edges
 * and crossings must not blend a translucent source more than once. */
static void dg_mark_edge(nj_u1 *mask, const nj_gfx *g,
                          nj_s4 ux0, nj_s4 uy0, nj_s4 ux1, nj_s4 uy1)
{
    nj_s8 x0 = (nj_s8)ux0 + g->translate_x, y0 = (nj_s8)uy0 + g->translate_y;
    nj_s8 dx = (nj_s8)ux1 - ux0, dy = (nj_s8)uy1 - uy0;
    nj_s8 sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    nj_s8 ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int horizontal = ax >= ay;
    nj_s8 major = horizontal ? ax : ay, minor = horizontal ? ay : ax;
    nj_s8 start = horizontal ? x0 : y0, sign = horizontal ? sx : sy;
    nj_s8 low = horizontal ? g->clip_x : g->clip_y;
    nj_s8 high = low + (horizontal ? g->clip_w : g->clip_h) - 1;
    nj_s8 first = sign > 0 ? low - start : start - high;
    nj_s8 last = sign > 0 ? high - start : start - low, k;
    if (first < 0) first = 0;
    if (last > major) last = major;
    for (k = first; k <= last; ++k) {
        nj_s8 step = major ? (nj_s8)(((nj_u8)minor * (nj_u8)k + (nj_u8)major / 2)
                                    / (nj_u8)major) : 0;
        nj_s8 x = x0 + sx * (horizontal ? k : step);
        nj_s8 y = y0 + sy * (horizontal ? step : k);
        nj_u8 bit;
        if (x < g->clip_x || x >= (nj_s8)g->clip_x + g->clip_w ||
            y < g->clip_y || y >= (nj_s8)g->clip_y + g->clip_h ||
            (g->stroke == NJ_STROKE_DOTTED && (k & 1))) continue;
        bit = (nj_u8)(y - g->clip_y) * (nj_u8)g->clip_w + (nj_u8)(x - g->clip_x);
        mask[bit >> 3] |= (nj_u1)(1u << (bit & 7));
    }
}

static nj_status dg_draw_poly(nj_vm *vm, nj_gfx *g,
                              const nj_s4 *xs, const nj_s4 *ys, nj_s4 n)
{
    nj_u1 *mask;
    nj_u8 pixels, bytes, bit;
    nj_s8 left, top, right, bottom;
    nj_s4 i;
    nj_gfx dev = *g;
    if (n <= 0 || g->clip_w <= 0 || g->clip_h <= 0 || !(g->color >> 24))
        return NJ_OK;
    left = right = xs[0]; top = bottom = ys[0];
    for (i = 1; i < n; ++i) {
        if (xs[i] < left) left = xs[i];
        if (xs[i] > right) right = xs[i];
        if (ys[i] < top) top = ys[i];
        if (ys[i] > bottom) bottom = ys[i];
    }
    left += g->translate_x; right += (nj_s8)g->translate_x + 1;
    top += g->translate_y; bottom += (nj_s8)g->translate_y + 1;
    if (left < g->clip_x) left = g->clip_x;
    if (top < g->clip_y) top = g->clip_y;
    if (right > (nj_s8)g->clip_x + g->clip_w) right = (nj_s8)g->clip_x + g->clip_w;
    if (bottom > (nj_s8)g->clip_y + g->clip_h) bottom = (nj_s8)g->clip_y + g->clip_h;
    if (left >= right || top >= bottom) return NJ_OK;
    dev.clip_x = (int)left; dev.clip_y = (int)top;
    dev.clip_w = (int)(right - left); dev.clip_h = (int)(bottom - top);
    pixels = (nj_u8)dev.clip_w * (nj_u8)dev.clip_h;
    bytes = (pixels + 7) / 8;
    if (bytes > (nj_size)-1) return nj_throw_oom(vm);
    mask = (nj_u1 *)nj_host_alloc(vm, (nj_size)bytes);
    if (!mask) return nj_throw_oom(vm);
    memset(mask, 0, (size_t)bytes);
    for (i = 0; i < n; ++i)
        dg_mark_edge(mask, &dev, xs[i], ys[i], xs[i + 1 < n ? i + 1 : 0],
                     ys[i + 1 < n ? i + 1 : 0]);
    dev.translate_x = dev.translate_y = 0;
    dev.blend = 1; dev.use_xor = 0;
    for (bit = 0; bit < pixels; ++bit) {
        if (mask[bit >> 3] & (1u << (bit & 7)))
            nj_gfx_pixel(&dev, dev.clip_x + (int)(bit % (nj_u8)dev.clip_w),
                          dev.clip_y + (int)(bit / (nj_u8)dev.clip_w));
    }
    nj_host_free(vm, mask);
    return NJ_OK;
}

NJFN(dg_fillTriangle)
{
    nj_gfx g;
    nj_surface sc;
    nj_s4 xs[3], ys[3];
    int i;
    if (!gfx_load_ex(vm, NJ_THIS(args), &g, &sc, 0)) return NJ_ERR;
    for (i = 0; i < 3; ++i) {
        xs[i] = NJ_ARG_INT(args, 2 * i); ys[i] = NJ_ARG_INT(args, 2 * i + 1);
    }
    nj_gfx_set_color(&g, (nj_u4)NJ_ARG_INT(args, 6));
    return dg_fill_poly(vm, &g, xs, ys, 3);
}

/* Shared argument marshalling for the two polygon calls. */
static int dg_poly_args(nj_vm *vm, nj_value *args, nj_gfx *g,
                        nj_s4 **xs_out, nj_s4 **ys_out, nj_s4 *n_out)
{
    nj_ref xa = NJ_ARG_REF(args, 0);
    nj_s4 xoff = NJ_ARG_INT(args, 1);
    nj_ref ya = NJ_ARG_REF(args, 2);
    nj_s4 yoff = NJ_ARG_INT(args, 3);
    nj_s4 n = NJ_ARG_INT(args, 4);
    nj_s4 xlen = xa ? (nj_s4)xa->length : 0;
    nj_s4 ylen = ya ? (nj_s4)ya->length : 0;

    if (!xa || !ya) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL) == NJ_OK;
    }
    if (xoff < 0 || yoff < 0 || n < 0 || xoff > xlen || yoff > ylen ||
        n > xlen - xoff || n > ylen - yoff) {
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException",
                        NULL) == NJ_OK;
    }
    *xs_out = (nj_s4 *)xa->u.bytes + xoff;
    *ys_out = (nj_s4 *)ya->u.bytes + yoff;
    *n_out = n;
    (void)g;
    return 1;
}

NJFN(dg_fillPolygon)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;
    nj_s4 *xs = NULL, *ys = NULL, n = 0;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    if (!dg_poly_args(vm, args, &g, &xs, &ys, &n)) {
        return NJ_ERR;
    }
    nj_gfx_set_color(&g, (nj_u4)NJ_ARG_INT(args, 5));
    return dg_fill_poly(vm, &g, xs, ys, n);
}

NJFN(dg_drawPolygon)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;
    nj_s4 *xs = NULL, *ys = NULL, n = 0;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    if (!dg_poly_args(vm, args, &g, &xs, &ys, &n)) {
        return NJ_ERR;
    }
    nj_gfx_set_color(&g, (nj_u4)NJ_ARG_INT(args, 5));
    return dg_draw_poly(vm, &g, xs, ys, n);
}

/* Nokia's formats are SDK literal values, not internal surface enums. */
static int dg_pixel_format(int elem, int fmt)
{
    if (elem == 4) return fmt == 888 || fmt == 8888;
    return fmt == 444 || fmt == 555 || fmt == 565 || fmt == 4444 || fmt == 1555;
}

/* Validate both ends before touching any pixels, including clipped draws.
 * Row starts are monotonic even for negative or overlapping scanlines. */
static nj_status dg_pixel_range(nj_vm *vm, nj_ref pixels, nj_s4 off,
                                nj_s4 scan, nj_s4 w, nj_s4 h)
{
    nj_s8 last, lo, hi;
    if (w == 0 || h == 0) return NJ_OK;
    last = (nj_s8)off + (nj_s8)(h - 1) * scan;
    lo = last < off ? last : off;
    hi = (last > off ? last : off) + w - 1;
    if (lo < 0 || hi >= (nj_s8)pixels->length)
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", "pixel array range");
    return NJ_OK;
}

static nj_u4 dg_expand5(nj_u4 v) { return (v << 3) | (v >> 2); }
static nj_u4 dg_expand6(nj_u4 v) { return (v << 2) | (v >> 4); }

static nj_u4 dg_pixel_decode(nj_u4 v, int fmt)
{
    switch (fmt) {
    case 888: return v | 0xFF000000u;
    case 8888: return v;
    case 444: case 4444:
        return (fmt == 444 ? 0xFF000000u : ((v >> 12) & 15u) * 17u << 24)
             | (((v >> 8) & 15u) * 17u << 16)
             | (((v >> 4) & 15u) * 17u << 8) | ((v & 15u) * 17u);
    case 565:
        return 0xFF000000u | (dg_expand5((v >> 11) & 31u) << 16)
             | (dg_expand6((v >> 5) & 63u) << 8) | dg_expand5(v & 31u);
    default: /* 555 / 1555 */
        return (fmt == 555 || (v & 0x8000u) ? 0xFF000000u : 0u)
             | (dg_expand5((v >> 10) & 31u) << 16)
             | (dg_expand5((v >> 5) & 31u) << 8) | dg_expand5(v & 31u);
    }
}

static nj_u4 dg_pixel_encode(nj_u4 v, int fmt)
{
    switch (fmt) {
    case 888: return v & 0xFFFFFFu;
    case 8888: return v;
    case 444: case 4444:
        return (fmt == 444 ? 0u : (v >> 16) & 0xF000u)
             | ((v >> 12) & 0xF00u) | ((v >> 8) & 0xF0u) | ((v >> 4) & 15u);
    case 565:
        return ((v >> 8) & 0xF800u) | ((v >> 5) & 0x7E0u) | ((v >> 3) & 31u);
    default:
        return (fmt == 555 ? 0u : (v >> 16) & 0x8000u)
             | ((v >> 9) & 0x7C00u) | ((v >> 6) & 0x3E0u) | ((v >> 3) & 31u);
    }
}

static nj_status dg_draw_pixels(nj_vm *vm, nj_value *args, int elem)
{
    nj_ref px = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 2), scan = NJ_ARG_INT(args, 3);
    nj_s4 x = NJ_ARG_INT(args, 4), y = NJ_ARG_INT(args, 5);
    nj_s4 w = NJ_ARG_INT(args, 6), h = NJ_ARG_INT(args, 7);
    nj_s4 op = NJ_ARG_INT(args, 8), fmt = NJ_ARG_INT(args, 9);
    nj_s4 rot = op & ~0x6000;
    nj_gfx g;
    nj_surface sc;
    nj_s8 x0, y0, x1, y1, left, top, dx, dy;
    nj_s4 dw, dh;
    int alpha = NJ_ARG_INT(args, 1) != 0;
    if (!px) return nj_throw(vm, "java/lang/NullPointerException", "pixels is null");
    if (w < 0 || h < 0 || rot < 0 || rot > 270 || rot % 90 != 0 || !dg_pixel_format(elem, fmt))
        return nj_throw(vm, "java/lang/IllegalArgumentException", "pixel dimensions, manipulation or format");
    if (dg_pixel_range(vm, px, off, scan, w, h) != NJ_OK) return NJ_ERR;
    if (w == 0 || h == 0) return NJ_OK;
    if (!gfx_load(vm, NJ_THIS(args), &g, &sc)) return NJ_ERR;
    dw = rot == 90 || rot == 270 ? h : w;
    dh = rot == 90 || rot == 270 ? w : h;
    left = (nj_s8)x + g.translate_x; top = (nj_s8)y + g.translate_y;
    x0 = left; y0 = top; x1 = left + dw; y1 = top + dh;
    if (x0 < g.clip_x) x0 = g.clip_x;
    if (y0 < g.clip_y) y0 = g.clip_y;
    if (x1 > (nj_s8)g.clip_x + g.clip_w) x1 = (nj_s8)g.clip_x + g.clip_w;
    if (y1 > (nj_s8)g.clip_y + g.clip_h) y1 = (nj_s8)g.clip_y + g.clip_h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g.surf->width) x1 = g.surf->width;
    if (y1 > g.surf->height) y1 = g.surf->height;
    /* Device coordinates are now bounded; keep every Java Graphics field.
     * Inverse-map only visible pixels, so huge clipped dimensions stay cheap. */
    g.translate_x = g.translate_y = 0;
    for (dy = y0; dy < y1; ++dy) for (dx = x0; dx < x1; ++dx) {
        nj_s8 u = dx - left, v = dy - top, sx, sy, at;
        nj_u4 color;
        if (op & 0x2000) u = dw - 1 - u;
        if (op & 0x4000) v = dh - 1 - v;
        switch (rot) {
        case 90: sx = w - 1 - v; sy = u; break;
        case 180: sx = w - 1 - u; sy = h - 1 - v; break;
        case 270: sx = v; sy = h - 1 - u; break;
        default: sx = u; sy = v; break;
        }
        at = (nj_s8)off + sy * scan + sx;
        color = elem == 4 ? ((const nj_u4 *)px->u.bytes)[at] : ((const nj_u2 *)px->u.bytes)[at];
        color = dg_pixel_decode(color, fmt);
        if (!alpha) color |= 0xFF000000u;
        nj_gfx_set_color(&g, color);
        nj_gfx_pixel(&g, (int)dx, (int)dy);
    }
    return NJ_OK;
}

NJFN(dg_drawPixels)
{
    return dg_draw_pixels(vm, args, 2);
}

/* Reads apply translation but not the Graphics clip. Reject rectangles that
 * leave the surface before writing anything: Nokia leaves that case unspecified. */
static nj_status dg_get_pixels(nj_vm *vm, nj_value *args, nj_value *ret, int elem)
{
    nj_ref dest = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1), scan = NJ_ARG_INT(args, 2);
    nj_s4 x = NJ_ARG_INT(args, 3), y = NJ_ARG_INT(args, 4);
    nj_s4 w = NJ_ARG_INT(args, 5), h = NJ_ARG_INT(args, 6), fmt = NJ_ARG_INT(args, 7);
    nj_gfx g;
    nj_surface sc;
    nj_s8 left, top;
    nj_s4 row, col;
    (void)ret;
    if (!dest) return nj_throw(vm, "java/lang/NullPointerException", "pixels is null");
    if (x < 0 || y < 0 || w < 0 || h < 0 || !dg_pixel_format(elem, fmt))
        return nj_throw(vm, "java/lang/IllegalArgumentException", "pixel rectangle or format");
    if (dg_pixel_range(vm, dest, off, scan, w, h) != NJ_OK) return NJ_ERR;
    if (w == 0 || h == 0) return NJ_OK;
    if (!gfx_load(vm, NJ_THIS(args), &g, &sc)) return NJ_ERR;
    left = (nj_s8)x + g.translate_x; top = (nj_s8)y + g.translate_y;
    if (left < 0 || top < 0 || left + w > g.surf->width || top + h > g.surf->height)
        return nj_throw(vm, "java/lang/IllegalArgumentException", "pixel rectangle leaves surface");
    for (row = 0; row < h; ++row) for (col = 0; col < w; ++col) {
        nj_s8 at = (nj_s8)off + (nj_s8)row * scan + col;
        nj_u4 v = dg_pixel_encode(nj_surface_get(g.surf, (int)left + col, (int)top + row), fmt);
        if (elem == 4) ((nj_u4 *)dest->u.bytes)[at] = v;
        else ((nj_u2 *)dest->u.bytes)[at] = (nj_u2)v;
    }
    return NJ_OK;
}

NJFN(dg_getPixels)
{
    nj_m3g_flush_why(vm, NJ_M3G_FLUSH_READBACK);   /* read only after queued 3D work commits */
    return dg_get_pixels(vm, args, ret, 2);
}

NJFN(dg_getPixelsInt)
{
    return dg_get_pixels(vm, args, ret, 4);
}

/* Triangle and polygon outlines share the same single-coverage joins. */
NJFN(dg_drawTriangle)
{
    nj_gfx g;
    nj_surface sc;
    nj_s4 xs[3], ys[3];
    int i;
    if (!gfx_load(vm, NJ_THIS(args), &g, &sc)) return NJ_ERR;
    for (i = 0; i < 3; ++i) {
        xs[i] = NJ_ARG_INT(args, 2 * i); ys[i] = NJ_ARG_INT(args, 2 * i + 1);
    }
    nj_gfx_set_color(&g, (nj_u4)NJ_ARG_INT(args, 6));
    return dg_draw_poly(vm, &g, xs, ys, 3);
}

NJFN(dg_drawPixelsInt)
{
    return dg_draw_pixels(vm, args, 4);
}

/* Byte formats use pixel offsets, including when several pixels share a byte.
 * Vertical 1-bit pixels follow the Nokia UI 1.1 formula: pages of eight rows,
 * left-to-right bytes, top pixel in the LSB. Its formula divides by scanlength;
 * zero/negative vertical scanlength is deliberately rejected as unsupported. */
static int dg_byte_bits(int fmt)
{
    if (fmt == -1) return 1;
    if (fmt == 332) return 8;
    return fmt == 1 || fmt == 2 || fmt == 4 || fmt == 8 ? fmt : 0;
}

static nj_status dg_byte_range(nj_vm *vm, nj_ref arr, nj_s4 off,
                               nj_s4 scan, nj_s4 w, nj_s4 h, int fmt, int bits)
{
    nj_s8 lo, hi;
    if (w == 0 || h == 0) return NJ_OK;
    if (fmt == -1) {
        lo = off;
        hi = off < 0 ? -1 : (((nj_s8)off / scan + h - 1) / 8) * scan
                            + off % scan + w - 1;
        if (lo >= 0 && hi < (nj_s8)arr->length) return NJ_OK;
    } else {
        nj_s8 last = (nj_s8)off + (nj_s8)(h - 1) * scan;
        lo = last < off ? last : off;
        hi = (last > off ? last : off) + w - 1;
        /* Compare in pixels, avoiding multiplication of huge indices by bits. */
        if (lo >= 0 && hi < (nj_s8)arr->length * (8 / bits)) return NJ_OK;
    }
    return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", "byte pixel array range");
}

static nj_s8 dg_byte_index(nj_s4 off, nj_s4 scan, nj_s8 x, nj_s8 y,
                           int fmt, int bits, int *shift)
{
    if (fmt == -1) {
        nj_s8 row = (nj_s8)off / scan + y;
        *shift = (int)(row % 8);
        return (row / 8) * scan + off % scan + x;
    } else {
        nj_s8 at = (nj_s8)off + y * scan + x;
        int per_byte = 8 / bits;
        *shift = 8 - bits - (int)(at % per_byte) * bits;
        return at / per_byte;
    }
}

static nj_u4 dg_byte_read(nj_ref arr, nj_s8 at, int shift, nj_u4 mask)
{
    return ((const nj_u1 *)arr->u.bytes)[at] >> shift & mask;
}

static void dg_byte_write(nj_ref arr, nj_s8 at, int shift, nj_u4 mask, nj_u4 value)
{
    nj_u1 *bytes = (nj_u1 *)arr->u.bytes;
    bytes[at] = (nj_u1)((bytes[at] & ~(mask << shift)) | (value << shift));
}

static nj_u4 dg_byte_color(nj_u4 value, int fmt, nj_u4 max)
{
    if (fmt == 332)
        return 0xFF000000u | (((value >> 5) * 255u / 7u) << 16)
             | ((((value >> 2) & 7u) * 255u / 7u) << 8) | ((value & 3u) * 85u);
    /* Nokia gray values describe ink density: zero is white, max is black. */
    value = 255u - value * 255u / max;
    return 0xFF000000u | value << 16 | value << 8 | value;
}

NJFN(dg_drawPixelsBytes)
{
    nj_ref px = NJ_ARG_REF(args, 0), mask = NJ_ARG_REF(args, 1);
    nj_s4 off = NJ_ARG_INT(args, 2), scan = NJ_ARG_INT(args, 3);
    nj_s4 x = NJ_ARG_INT(args, 4), y = NJ_ARG_INT(args, 5);
    nj_s4 w = NJ_ARG_INT(args, 6), h = NJ_ARG_INT(args, 7);
    nj_s4 op = NJ_ARG_INT(args, 8), fmt = NJ_ARG_INT(args, 9);
    nj_s4 rot = op & ~0x6000, dw, dh;
    int bits = dg_byte_bits(fmt);
    nj_u4 max;
    nj_gfx g;
    nj_surface sc;
    nj_s8 left, top, x0, y0, x1, y1, dx, dy;
    if (!px) return nj_throw(vm, "java/lang/NullPointerException", "pixels is null");
    if (!bits || w < 0 || h < 0 || rot < 0 || rot > 270 || rot % 90 != 0
        || (fmt == -1 && scan <= 0))
        return nj_throw(vm, "java/lang/IllegalArgumentException", "byte pixel dimensions, manipulation or format");
    if (dg_byte_range(vm, px, off, scan, w, h, fmt, bits) != NJ_OK) return NJ_ERR;
    if (mask && dg_byte_range(vm, mask, off, scan, w, h, fmt, bits) != NJ_OK) return NJ_ERR;
    if (w == 0 || h == 0) return NJ_OK;
    if (!gfx_load(vm, NJ_THIS(args), &g, &sc)) return NJ_ERR;
    max = (1u << bits) - 1u;
    dw = rot == 90 || rot == 270 ? h : w;
    dh = rot == 90 || rot == 270 ? w : h;
    left = (nj_s8)x + g.translate_x; top = (nj_s8)y + g.translate_y;
    x0 = left; y0 = top; x1 = left + dw; y1 = top + dh;
    if (x0 < g.clip_x) x0 = g.clip_x;
    if (y0 < g.clip_y) y0 = g.clip_y;
    if (x1 > (nj_s8)g.clip_x + g.clip_w) x1 = (nj_s8)g.clip_x + g.clip_w;
    if (y1 > (nj_s8)g.clip_y + g.clip_h) y1 = (nj_s8)g.clip_y + g.clip_h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g.surf->width) x1 = g.surf->width;
    if (y1 > g.surf->height) y1 = g.surf->height;
    /* Only traverse visible destination pixels, even for huge or sparse input.
     * All temporary state stays local; the Graphics current color is preserved. */
    g.translate_x = g.translate_y = 0;
    for (dy = y0; dy < y1; ++dy) for (dx = x0; dx < x1; ++dx) {
        nj_s8 u = dx - left, v = dy - top, sx, sy, at;
        nj_u4 color;
        int shift;
        if (op & 0x2000) u = dw - 1 - u;
        if (op & 0x4000) v = dh - 1 - v;
        switch (rot) {
        case 90: sx = w - 1 - v; sy = u; break;
        case 180: sx = w - 1 - u; sy = h - 1 - v; break;
        case 270: sx = v; sy = h - 1 - u; break;
        default: sx = u; sy = v; break;
        }
        at = dg_byte_index(off, scan, sx, sy, fmt, bits, &shift);
        color = dg_byte_color(dg_byte_read(px, at, shift, max), fmt, max);
        if (mask) color = (color & 0xFFFFFFu) | (dg_byte_read(mask, at, shift, max) * 255u / max << 24);
        nj_gfx_set_color(&g, color);
        nj_gfx_pixel(&g, (int)dx, (int)dy);
    }
    return NJ_OK;
}

static nj_status dg_get_pixels_bytes(nj_vm *vm, nj_value *args)
{
    nj_ref dest = NJ_ARG_REF(args, 0), mask = NJ_ARG_REF(args, 1);
    nj_s4 off = NJ_ARG_INT(args, 2), scan = NJ_ARG_INT(args, 3);
    nj_s4 x = NJ_ARG_INT(args, 4), y = NJ_ARG_INT(args, 5);
    nj_s4 w = NJ_ARG_INT(args, 6), h = NJ_ARG_INT(args, 7), fmt = NJ_ARG_INT(args, 8);
    int bits = dg_byte_bits(fmt);
    nj_u4 max;
    nj_gfx g;
    nj_surface sc;
    nj_s8 left, top;
    nj_s4 row, col;
    if (!dest) return nj_throw(vm, "java/lang/NullPointerException", "pixels is null");
    if (!bits || x < 0 || y < 0 || w < 0 || h < 0 || (fmt == -1 && scan <= 0))
        return nj_throw(vm, "java/lang/IllegalArgumentException", "byte pixel rectangle or format");
    if (dg_byte_range(vm, dest, off, scan, w, h, fmt, bits) != NJ_OK) return NJ_ERR;
    if (mask && dg_byte_range(vm, mask, off, scan, w, h, fmt, bits) != NJ_OK) return NJ_ERR;
    if (w == 0 || h == 0) return NJ_OK;
    if (!gfx_load(vm, NJ_THIS(args), &g, &sc)) return NJ_ERR;
    left = (nj_s8)x + g.translate_x; top = (nj_s8)y + g.translate_y;
    if (left < 0 || top < 0 || left + w > g.surf->width || top + h > g.surf->height)
        return nj_throw(vm, "java/lang/IllegalArgumentException", "pixel rectangle leaves surface");
    max = (1u << bits) - 1u;
    for (row = 0; row < h; ++row) for (col = 0; col < w; ++col) {
        nj_u4 color = nj_surface_get(g.surf, (int)left + col, (int)top + row);
        nj_u4 r = (color >> 16) & 255u, green = (color >> 8) & 255u, b = color & 255u;
        nj_u4 value, a;
        nj_s8 at;
        int shift;
        if (fmt == 332) value = (r & 0xE0u) | ((green >> 3) & 0x1Cu) | (b >> 6);
        else value = (255u - ((r * 77u + green * 151u + b * 28u) >> 8)) >> (8 - bits);
        at = dg_byte_index(off, scan, col, row, fmt, bits, &shift);
        dg_byte_write(dest, at, shift, max, value);
        if (mask) {
            a = g.surf == &vm->screen ? 255u : color >> 24;
            value = a * max / 255u;
            if (a && !value) value = 1; /* Nonzero source alpha stays nonzero. */
            dg_byte_write(mask, at, shift, max, value);
        }
    }
    return NJ_OK;
}

NJFN(dg_getPixelsBytes)
{
    return dg_get_pixels_bytes(vm, args);
}

/*
 * getAlphaComponent(): the alpha channel the direct colour draws with.  The
 * DirectGraphics colour is ARGB, so this is its top byte - a game saves the
 * blend it had and puts it back afterwards.
 */
NJFN(dg_getAlphaComponent)
{
    nj_u4 color = (nj_u4)fget_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT);
    ret->i = (nj_s4)(color >> 24);
    return NJ_OK;
}
