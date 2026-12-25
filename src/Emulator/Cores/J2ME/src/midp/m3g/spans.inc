/* Keep sampling paths small enough for register allocation and loop
 * specialization. Span state belongs to one rasterized row; inverse-w and
 * projected depth keep independent interpolation and rounding. */
typedef struct {
    m3g_sw *sw;
    int format, bpp, gouraud, alpha_ramp, tex_near, st_outer, has_tex, depth_constant,
        dtest, dwrite, xl, xr, py;
    nj_u4 flat;
    nj_s4 constant_key;
    nj_s4 *z;
    nj_size o;
    nj_u1 *drow;
    float x0, y0, x1, y1, x2, y2, area, ia, pg, ph, pk, rr, rgc, rbc, ra, dxg, dxh, dxk,
        dxr, dxgc, dxb, dxa;
    m3g_z zi;
    int fog_state;
} m3g_span;

#if NJ_M3G_FAST_PATHS
static nj_u4 sw_span_flat_opaque(const m3g_span *p)
{
    int px;
    nj_u4 drawn = 0u;
    m3g_sw *sw = p->sw;
    int format = p->format;
    int bpp = p->bpp;
    int depth_constant = p->depth_constant;
    int dtest = p->dtest;
    int dwrite = p->dwrite;
    int xl = p->xl;
    int xr = p->xr;
    nj_u4 flat = p->flat;
    nj_s4 constant_key = p->constant_key;
    nj_s4 *z = p->z;
    nj_size o = p->o;
    nj_u1 *drow = p->drow;
    float ia = p->ia;
    float pg = p->pg;
    float dxg = p->dxg;
    m3g_z zi = p->zi;
    int fog_state = p->fog_state;

    const int fog_here = fog_state;
    const nj_u4 fog_const = (flat & 0xFF000000u) | sw->fog_colour;

    if (format == NJ_PIXFMT_ARGB8888 && !sw->fog) {
        /* Opaque ARGB target with no fog: skip the format and fog dispatch. */
        for (px = xl; px <= xr; px++, o++, drow += bpp, pg += dxg) {
            nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
            if (key > 0 && (!dtest || key >= z[o])) {
                if (dwrite) z[o] = key;
                memcpy(drow, &flat, sizeof(flat));
                drawn = 1u;
            }
        }
        return drawn;
    }
    if (format == NJ_PIXFMT_RGB565 && !sw->fog) {
        nj_u2 flat565 = m3g_pack565(flat);
        for (px = xl; px <= xr; px++, o++, drow += bpp, pg += dxg) {
            nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
            if (key > 0 && (!dtest || key >= z[o])) {
                if (dwrite) z[o] = key;
                memcpy(drow, &flat565, sizeof(flat565));
                drawn = 1u;
            }
        }
        return drawn;
    }

    for (px = xl; px <= xr; px++, o++, drow += bpp, pg += dxg) {
        nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);

        if (key > 0 && (!dtest || key >= z[o])) {
            if (dwrite) {
                z[o] = key;
            }
            m3g_pixel_write(
                drow, format,
                fog_here == 2
                    ? fog_const
                    : (fog_here == 0 && sw->fog ? sw_fog(sw, pg * ia, flat) : flat));
            drawn = 1u;
        }
    }

    return drawn;
}
#endif

#if NJ_M3G_FAST_PATHS
/* Nearest RGBA, REPLACE, wrapping on both axes. Keep the two IEEE
 * divisions: a shared reciprocal changes which tile owns a seam. The
 * alpha test must reject a fragment before it can update depth. */
static nj_u4 sw_span_repeat565(const m3g_span *p)
{
    const m3g_sw *sw = p->sw;
    const nj_u1 *tex = sw->tex;
    int w = sw->tex_w, h = sw->tex_h;
    int threshold = sw->athresh, write = p->dwrite;
    nj_s4 *z = p->z + p->o;
    nj_u1 *dst = p->drow;
    float g = p->pg, s = p->ph, t = p->pk;
    const float dg = p->dxg, ds = p->dxh, dt = p->dxk;
    const int constant = p->depth_constant;
    const nj_s4 depth = p->constant_key;
    m3g_z zi = p->zi;
    nj_u4 drawn = 0;
    int count = p->xr - p->xl + 1;

    for (int i = 0; i < count; ++i, dst += 2,
         g += dg, s += ds, t += dt) {
        nj_s4 key = constant ? depth : m3g_z_next(&zi, i);
        if (key <= 0 || key < z[i]) continue;
        int x = sw_repeat_coord(s / g, w);
        int y = sw_repeat_coord(t / g, h);
        const nj_u1 *rgba = tex + ((nj_size)y * w + x) * 4u;
        nj_u4 a = rgba[3];
        if ((int)a < threshold) continue;
        if (write) z[i] = key;
        if (a == 255u) {
            /* RGBA is byte-addressed and may be unaligned. Pack only the
             * visible bits, without assembling an intermediate ARGB word. */
            nj_u2 pixel = (nj_u2)(((rgba[0] & 0xf8u) << 8) |
                                   ((rgba[1] & 0xfcu) << 3) | (rgba[2] >> 3));
            memcpy(dst, &pixel, sizeof(pixel));
        } else if (a) {
            nj_u4 c = (a << 24) | ((nj_u4)rgba[0] << 16) |
                      ((nj_u4)rgba[1] << 8) | rgba[2];
            c = sw_blend_alpha_argb(c, m3g_pixel_read(dst, NJ_PIXFMT_RGB565));
            m3g_pixel_write(dst, NJ_PIXFMT_RGB565, c);
        }
        /* An accepted zero-alpha fragment still participates in depth. */
        drawn = 1;
    }
    return drawn;
}

static nj_u4 sw_span_flat_tex565(const m3g_span *p)
{
    int px;
    nj_u4 drawn = 0u;
    m3g_sw *sw = p->sw;
    int format = p->format;
    int bpp = p->bpp;
    int st_outer = p->st_outer;
    int depth_constant = p->depth_constant;
    int dtest = p->dtest;
    int dwrite = p->dwrite;
    int xl = p->xl;
    int xr = p->xr;
    nj_u4 flat = p->flat;
    nj_s4 constant_key = p->constant_key;
    nj_s4 *z = p->z;
    nj_size o = p->o;
    nj_u1 *drow = p->drow;
    float area = p->area;
    float pg = p->pg;
    float ph = p->ph;
    float pk = p->pk;
    float dxg = p->dxg;
    float dxh = p->dxh;
    float dxk = p->dxk;
    m3g_z zi = p->zi;
    int fog_state = p->fog_state;

    const nj_u4 fr = (flat >> 16) & 0xFFu;
    const nj_u4 fg = (flat >> 8) & 0xFFu;
    const nj_u4 fb = flat & 0xFFu;
    const int blend_alpha = sw->blend != 68;
    const int blend_other = sw->blend >= 65 && sw->blend <= 67;
    const int tint =
        sw->texfunc != 228 && sw->texfunc != 226 && (flat & 0x00FFFFFFu) != 0x00FFFFFFu;
    const int bpp4 = sw->tex_bpp == 4;
    const int awrite = sw->awrite;
    const int fog_here = fog_state;

    if ((fog_here == 1 || (fog_here == 0 && !sw->fog)) && !st_outer &&
        sw->wrap_s == 240 && sw->wrap_t == 240 && sw->texfunc == 227 &&
        sw->tex_w > 0 && sw->tex_h > 0 && sw->tex != NULL &&
        tint && sw->blend == 64 && dtest && dwrite && awrite && bpp4 &&
        !blend_other && sw->athresh == 0) {
        const nj_u1 *texp = sw->tex;
        const int texw = sw->tex_w, texh = sw->tex_h;
        const int texbpp = sw->tex_bpp;
        const nj_u4 flat_a = (flat >> 24) & 0xFFu;
        for (px = xl; px <= xr;
             px++, o++, drow += bpp, pg += dxg, ph += dxh, pk += dxk) {
            nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
            const nj_u1 *tp;
            nj_u4 tr, tg, tb, ta, c;
            float cp;
            if (key <= 0) continue;
            if (key < z[o]) continue;
            cp = 1.0f / pg;
            {
                int uu = sw_nearest_coord(ph * cp, texw);
                int vv = sw_nearest_coord(pk * cp, texh);
                tp = texp +
                     ((nj_size)vv * (nj_size)texw + (nj_size)uu) * (nj_size)texbpp;
            }
            ta = flat_a == 255u ? (nj_u4)tp[3] :
                 sw_div255(flat_a * (nj_u4)tp[3] + 127u);
            tr = sw_div255(tp[0] * fr);
            tg = sw_div255(tp[1] * fg);
            tb = sw_div255(tp[2] * fb);
            z[o] = key;
            if (ta < 255u) {
                nj_u4 d = m3g_pixel_read(drow, NJ_PIXFMT_RGB565);
                c = (ta << 24) | (tr << 16) | (tg << 8) | tb;
                d = sw_blend_alpha_argb(c, d);
                m3g_pixel_write(drow, NJ_PIXFMT_RGB565, d);
            } else {
                nj_u2 v2 = (nj_u2)(((tr >> 3) << 11) | ((tg >> 2) << 5) | (tb >> 3));
                memcpy(drow, &v2, sizeof(v2));
            }
            drawn = 1u;
        }
        return drawn;
    }

    for (px = xl; px <= xr;
         px++, o++, drow += bpp, pg += dxg, ph += dxh, pk += dxk) {
        nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
        const nj_u1 *tp;
        nj_u4 tr, tg, tb, ta, c;
        float cp;

        if (key <= 0) {
            continue;
        }
        if (dtest && key < z[o]) {
            continue;
        }
        cp = 1.0f / pg;
        tp = sw_near_texel(sw, st_outer ? ph / pg : ph * cp,
                           st_outer ? pk / pg : pk * cp);
        ta = sw_tex_alpha(sw, bpp4 ? (nj_u4)tp[3] : 255u, flat);
        if (sw->athresh > 0 && (nj_s4)ta < sw->athresh) {
            continue;
        }
        tr = tp[0];
        tg = tp[1];
        tb = tp[2];
        if (tint) {
            tr = sw_div255(tr * fr);
            tg = sw_div255(tg * fg);
            tb = sw_div255(tb * fb);
        }
        if (fog_here == 2) {
            tr = (sw->fog_colour >> 16) & 0xFFu;
            tg = (sw->fog_colour >> 8) & 0xFFu;
            tb = sw->fog_colour & 0xFFu;
        } else if (fog_here == 0 && sw->fog) {
            nj_u4 fcd = sw_fog_d(sw, cp * area, (tr << 16) | (tg << 8) | tb);

            tr = (fcd >> 16) & 0xFFu;
            tg = (fcd >> 8) & 0xFFu;
            tb = fcd & 0xFFu;
        }
        if (dwrite) {
            z[o] = key;
        }
        if (blend_alpha) {
            if (ta < 255u || blend_other) {
                c = (ta << 24) | (tr << 16) | (tg << 8) | tb;
                m3g_pixel_write(
                    drow, format,
                    sw_blend(c, m3g_pixel_read(drow, format), sw->blend, awrite));
                drawn = 1u;
                continue;
            }
        }
        c = ((tr >> 3) << 11) | ((tg >> 2) << 5) | (tb >> 3);
        {
            nj_u2 v2 = (nj_u2)c;
            memcpy(drow, &v2, sizeof(v2));
        }
        drawn = 1u;
    }

    return drawn;
}
#endif

#if NJ_M3G_FAST_PATHS
static nj_u4 sw_span_flat_texargb(const m3g_span *p)
{
    int px;
    nj_u4 drawn = 0u;
    m3g_sw *sw = p->sw;
    int format = p->format;
    int bpp = p->bpp;
    int st_outer = p->st_outer;
    int depth_constant = p->depth_constant;
    int dtest = p->dtest;
    int dwrite = p->dwrite;
    int xl = p->xl;
    int xr = p->xr;
    nj_u4 flat = p->flat;
    nj_s4 constant_key = p->constant_key;
    nj_s4 *z = p->z;
    nj_size o = p->o;
    nj_u1 *drow = p->drow;
    float area = p->area;
    float pg = p->pg;
    float ph = p->ph;
    float pk = p->pk;
    float dxg = p->dxg;
    float dxh = p->dxh;
    float dxk = p->dxk;
    m3g_z zi = p->zi;
    int fog_state = p->fog_state;

    const nj_u4 fr = (flat >> 16) & 0xFFu;
    const nj_u4 fg = (flat >> 8) & 0xFFu;
    const nj_u4 fb = flat & 0xFFu;
    const int blend_alpha = sw->blend != 68;
    const int blend_other = sw->blend >= 65 && sw->blend <= 67;
    const int tint =
        sw->texfunc != 228 && sw->texfunc != 226 && (flat & 0x00FFFFFFu) != 0x00FFFFFFu;
    const int bpp4 = sw->tex_bpp == 4;
    const int awrite = sw->awrite;
    const int fog_here = fog_state;

    if (!st_outer) {
        /* Both wraps are CLAMP on this path, so the sampler's
           fields do not change inside the triangle. */
        const nj_u1 *texp = sw->tex;
        const int texw = sw->tex_w, texh = sw->tex_h;
        const int texbpp = sw->tex_bpp;
        const int athresh = sw->athresh;

        /* Opaque ARGB target, source-over ALPHA blend mode and no fog:
         * the common opaque/alpha-tested texture case, with the blend branch
         * left for the rare translucent texels. */
        if ((fog_here == 1 || (fog_here == 0 && !sw->fog)) && tint &&
            sw->texfunc == 227 && sw->blend == 64 && dtest && dwrite && awrite &&
            bpp4 && !blend_other) {
            const nj_u4 flat_a = (flat >> 24) & 0xFFu;
            for (px = xl; px <= xr;
                 px++, o++, drow += bpp, pg += dxg, ph += dxh, pk += dxk) {
                nj_s4 key =
                    depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
                const nj_u1 *tp;
                nj_u4 tr, tg, tb, ta, c;
                float cp;

                if (key <= 0) continue;
                if (key < z[o]) continue;
                cp = 1.0f / pg;
                {
                    int uu = sw_nearest_coord(ph * cp, texw);
                    int vv = sw_nearest_coord(pk * cp, texh);
                    tp = texp +
                         ((nj_size)vv * (nj_size)texw + (nj_size)uu) * (nj_size)texbpp;
                }
                ta = flat_a == 255u ? (nj_u4)tp[3] :
                     sw_div255(flat_a * (nj_u4)tp[3] + 127u);
                if (athresh > 0 && (nj_s4)ta < athresh) continue;
                tr = sw_div255(tp[0] * fr);
                tg = sw_div255(tp[1] * fg);
                tb = sw_div255(tp[2] * fb);
                z[o] = key;
                c = (ta << 24) | (tr << 16) | (tg << 8) | tb;
                if (ta < 255u) {
                    nj_u4 d;
                    memcpy(&d, drow, sizeof(d));
                    d = sw_blend_alpha_argb(c, d);
                    memcpy(drow, &d, sizeof(d));
                } else {
                    memcpy(drow, &c, sizeof(c));
                }
                drawn = 1u;
            }
        } else if (fog_here == 1 && tint && !blend_alpha && dtest && dwrite && awrite &&
            bpp4) {
            for (px = xl; px <= xr;
                 px++, o++, drow += bpp, pg += dxg, ph += dxh, pk += dxk) {
                nj_s4 key =
                    depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
                const nj_u1 *tp;
                nj_u4 tr, tg, tb, ta, c;
                float cp;

                if (key <= 0) {
                    continue;
                }
                if (key < z[o]) {
                    continue;
                }
                cp = 1.0f / pg;
                {
                    int uu = sw_nearest_coord(ph * cp, texw);
                    int vv = sw_nearest_coord(pk * cp, texh);
                    tp = texp +
                         ((nj_size)vv * (nj_size)texw + (nj_size)uu) * (nj_size)texbpp;
                }
                ta = sw_tex_alpha(sw, (nj_u4)tp[3], flat);
                if (athresh > 0 && (nj_s4)ta < athresh) {
                    continue;
                }
                tr = tp[0];
                tg = tp[1];
                tb = tp[2];
                tr = sw_div255(tr * fr);
                tg = sw_div255(tg * fg);
                tb = sw_div255(tb * fb);
                z[o] = key;
                c = (ta << 24) | (tr << 16) | (tg << 8) | tb;
                memcpy(drow, &c, sizeof(c));
                drawn = 1u;
            }
        } else {
            for (px = xl; px <= xr;
                 px++, o++, drow += bpp, pg += dxg, ph += dxh, pk += dxk) {
                nj_s4 key =
                    depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
                const nj_u1 *tp;
                nj_u4 tr, tg, tb, ta, c;
                float cp;

                if (key <= 0) {
                    continue;
                }
                if (dtest && key < z[o]) {
                    continue;
                }
                cp = 1.0f / pg;
                {
                    int uu = sw_nearest_coord(ph * cp, texw);
                    int vv = sw_nearest_coord(pk * cp, texh);
                    tp = texp +
                         ((nj_size)vv * (nj_size)texw + (nj_size)uu) * (nj_size)texbpp;
                }
                ta = sw_tex_alpha(sw, bpp4 ? (nj_u4)tp[3] : 255u, flat);
                if (athresh > 0 && (nj_s4)ta < athresh) {
                    continue;
                }
                tr = tp[0];
                tg = tp[1];
                tb = tp[2];
                if (tint) {
                    tr = sw_div255(tr * fr);
                    tg = sw_div255(tg * fg);
                    tb = sw_div255(tb * fb);
                }
                if (fog_here == 2) {
                    tr = (sw->fog_colour >> 16) & 0xFFu;
                    tg = (sw->fog_colour >> 8) & 0xFFu;
                    tb = sw->fog_colour & 0xFFu;
                } else if (fog_here == 0 && sw->fog) {
                    nj_u4 fcd = sw_fog_d(sw, cp * area, (tr << 16) | (tg << 8) | tb);

                    tr = (fcd >> 16) & 0xFFu;
                    tg = (fcd >> 8) & 0xFFu;
                    tb = fcd & 0xFFu;
                }
                if (dwrite) {
                    z[o] = key;
                }
                c = (ta << 24) | (tr << 16) | (tg << 8) | tb;
                if (blend_alpha && (ta < 255u || blend_other)) {
                    m3g_pixel_write(
                        drow, format,
                        sw_blend(c, m3g_pixel_read(drow, format), sw->blend, awrite));
                    drawn = 1u;
                    continue;
                }
                if (!awrite) {
                    c = (c & 0x00FFFFFFu) |
                        (m3g_pixel_read(drow, format) & 0xFF000000u);
                }
                memcpy(drow, &c, sizeof(c));
                drawn = 1u;
            }
        }
    } else {
        for (px = xl; px <= xr;
             px++, o++, drow += bpp, pg += dxg, ph += dxh, pk += dxk) {
            nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
            const nj_u1 *tp;
            nj_u4 tr, tg, tb, ta, c;
            float cp;

            if (key <= 0) {
                continue;
            }
            if (dtest && key < z[o]) {
                continue;
            }
            cp = 1.0f / pg;
            tp = sw_near_texel(sw, st_outer ? ph / pg : ph * cp,
                               st_outer ? pk / pg : pk * cp);
            ta = sw_tex_alpha(sw, bpp4 ? (nj_u4)tp[3] : 255u, flat);
            if (sw->athresh > 0 && (nj_s4)ta < sw->athresh) {
                continue;
            }
            tr = tp[0];
            tg = tp[1];
            tb = tp[2];
            if (tint) {
                tr = sw_div255(tr * fr);
                tg = sw_div255(tg * fg);
                tb = sw_div255(tb * fb);
            }
            if (fog_here == 2) {
                tr = (sw->fog_colour >> 16) & 0xFFu;
                tg = (sw->fog_colour >> 8) & 0xFFu;
                tb = sw->fog_colour & 0xFFu;
            } else if (fog_here == 0 && sw->fog) {
                nj_u4 fcd = sw_fog_d(sw, cp * area, (tr << 16) | (tg << 8) | tb);

                tr = (fcd >> 16) & 0xFFu;
                tg = (fcd >> 8) & 0xFFu;
                tb = fcd & 0xFFu;
            }
            if (dwrite) {
                z[o] = key;
            }
            c = (ta << 24) | (tr << 16) | (tg << 8) | tb;
            if (blend_alpha && (ta < 255u || blend_other)) {
                m3g_pixel_write(
                    drow, format,
                    sw_blend(c, m3g_pixel_read(drow, format), sw->blend, awrite));
                drawn = 1u;
                continue;
            }
            if (!awrite) {
                c = (c & 0x00FFFFFFu) | (m3g_pixel_read(drow, format) & 0xFF000000u);
            }
            memcpy(drow, &c, sizeof(c));
            drawn = 1u;
        }
    }

    return drawn;
}

/* Gouraud-shaded span with a nearest-sampled ARGB texture, MODULATE texfunc,
   opaque blending, no fog and no sprite: the class the general loop below
   serves for most of a textured 3D title's fill (measured on the Doom3
   loading animation: about 49% of spans).  The body mirrors the near-texture
   branch of sw_span() statement by statement, including the per-pixel
   increments and the conditional depth write, so the two paths must agree
   byte for byte; the run-to-run deterministic opening frames of a textured
   3D title are compared against the previous build as a regression check. */
static nj_u4 sw_span_gouraud_texargb(const m3g_span *p)
{
    int px;
    nj_u4 drawn = 0u;
    m3g_sw *sw = p->sw;
    int format = p->format;
    int bpp = p->bpp;
    int st_outer = p->st_outer;
    int depth_constant = p->depth_constant;
    int dtest = p->dtest;
    int dwrite = p->dwrite;
    int xl = p->xl;
    int xr = p->xr;
    nj_u4 flat = p->flat;
    nj_s4 constant_key = p->constant_key;
    nj_s4 *z = p->z;
    nj_size o = p->o;
    nj_u1 *drow = p->drow;
    float ia = p->ia;
    float pg = p->pg;
    float ph = p->ph;
    float pk = p->pk;
    float rr = p->rr;
    float rgc = p->rgc;
    float rbc = p->rbc;
    float dxg = p->dxg, dxh = p->dxh, dxk = p->dxk;
    float dxr = p->dxr, dxgc = p->dxgc, dxb = p->dxb;
    m3g_z zi = p->zi;

    for (px = xl; px <= xr; px++, o++, drow += bpp, pg += dxg, ph += dxh,
        pk += dxk, rr += dxr, rgc += dxgc, rbc += dxb) {
        nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
        nj_u4 c, ca;

        if (key <= 0) {
            continue;
        }
        if (dtest && key < z[o]) {
            continue;
        }
        c = (flat & 0xFF000000u) | ((nj_u4)(rr * ia + 0.5f) << 16) |
            ((nj_u4)(rgc * ia + 0.5f) << 8) | (nj_u4)(rbc * ia + 0.5f);
        {
            float rcp = 1.0f / pg;
            const nj_u1 *tp = sw_near_texel(sw, st_outer ? ph / pg : ph * rcp,
                                            st_outer ? pk / pg : pk * rcp);
            nj_u4 tr = tp[0], tg = tp[1], tb = tp[2];
            nj_u4 ta = sw_tex_alpha(sw, (sw->tex_bpp == 4) ? (nj_u4)tp[3] : 255u, c);

            c = (ta << 24) | (sw_div255(tr * ((c >> 16) & 0xFFu)) << 16) |
                (sw_div255(tg * ((c >> 8) & 0xFFu)) << 8) |
                sw_div255(tb * (c & 0xFFu));
        }
        ca = (c >> 24) & 0xFFu;
        if (dwrite) {
            z[o] = key;
        }
        if (ca < 255u) {
            m3g_pixel_write(
                drow, format,
                sw_blend(c, m3g_pixel_read(drow, format), sw->blend, sw->awrite));
        } else {
            m3g_pixel_write(drow, format,
                            sw->awrite
                                ? c
                                : ((c & 0x00FFFFFFu) |
                                   (m3g_pixel_read(drow, format) & 0xFF000000u)));
        }
        drawn = 1u;
    }
    return drawn;
}

/* Flat alpha and per-vertex alpha share interpolation on both targets. */
static inline nj_u4 sw_span_gouraud(const m3g_span *p, int format)
{
    int px;
    nj_u4 drawn = 0u;
    int bpp = format == NJ_PIXFMT_RGB565 ? 2 : 4;
    int depth_constant = p->depth_constant;
    int dtest = p->dtest;
    int dwrite = p->dwrite;
    int xl = p->xl, xr = p->xr;
    nj_u4 flat = p->flat;
    nj_s4 constant_key = p->constant_key;
    nj_s4 *z = p->z;
    nj_size o = p->o;
    nj_u1 *drow = p->drow;
    float ia = p->ia;
    float rr = p->rr, rgc = p->rgc, rbc = p->rbc, ra = p->ra;
    float dxr = p->dxr, dxgc = p->dxgc, dxb = p->dxb, dxa = p->dxa;
    int alpha_ramp = p->alpha_ramp;
    m3g_z zi = p->zi;

    for (px = xl; px <= xr; px++, o++, drow += bpp,
        rr += dxr, rgc += dxgc, rbc += dxb, ra += dxa) {
        nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
        nj_u4 c;
        if (key <= 0) continue;
        if (dtest && key < z[o]) continue;
        c = (flat & 0xFF000000u) | ((nj_u4)(rr * ia + 0.5f) << 16) |
            ((nj_u4)(rgc * ia + 0.5f) << 8) | (nj_u4)(rbc * ia + 0.5f);
        if (alpha_ramp) {
            float a = ra * ia + 0.5f;
            nj_u4 alpha = a < 0.0f ? 0u : (a > 255.0f ? 255u : (nj_u4)a);
            c = (c & 0x00FFFFFFu) | (alpha << 24);
        }
        if (dwrite) z[o] = key;
        if ((c >> 24) < 255u)
            c = sw_blend_alpha_argb(c, m3g_pixel_read(drow, format));
        m3g_pixel_write(drow, format, c);
        drawn = 1u;
    }
    return drawn;
}

static nj_u4 sw_span_gouraud_argb(const m3g_span *p)
{
    return sw_span_gouraud(p, NJ_PIXFMT_ARGB8888);
}

static nj_u4 sw_span_gouraud_rgb565(const m3g_span *p)
{
    return sw_span_gouraud(p, NJ_PIXFMT_RGB565);
}

/* Smooth-shaded, bilinearly sampled RGBA texture on either target:
 * exact copy of the general loop's LINEAR/CLAMP/MODULATE/ALPHA path with the
 * per-pixel state branches hoisted. */
/* Specialise before register allocation: one shared body with a dynamic
 * format would branch on both the destination load and store per pixel. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
static inline nj_u4 sw_span_gouraud_linear(const m3g_span *p, int format)
{
    int px;
    nj_u4 drawn = 0u;
    m3g_sw *sw = p->sw;
    int bpp = format == NJ_PIXFMT_RGB565 ? 2 : 4;
    int st_outer = p->st_outer;
    int depth_constant = p->depth_constant;
    int dtest = p->dtest;
    int dwrite = p->dwrite;
    int xl = p->xl, xr = p->xr;
    nj_u4 flat = p->flat;
    nj_s4 constant_key = p->constant_key;
    nj_s4 *z = p->z;
    nj_size o = p->o;
    nj_u1 *drow = p->drow;
    float ia = p->ia;
    float pg = p->pg, ph = p->ph, pk = p->pk;
    float rr = p->rr, rgc = p->rgc, rbc = p->rbc, ra = p->ra;
    float dxg = p->dxg, dxh = p->dxh, dxk = p->dxk;
    float dxr = p->dxr, dxgc = p->dxgc, dxb = p->dxb, dxa = p->dxa;
    int alpha_ramp = p->alpha_ramp;
    m3g_z zi = p->zi;
    const nj_u1 *texp = sw->tex;
    const int texw = sw->tex_w, texh = sw->tex_h;


    (void)st_outer; (void)bpp;
    for (px = xl; px <= xr; px++, o++, drow += bpp, pg += dxg, ph += dxh,
        pk += dxk, rr += dxr, rgc += dxgc, rbc += dxb, ra += dxa) {
        nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
        nj_u4 c, tr, tg, tb, ta;

        if (key <= 0) continue;
        if (dtest && key < z[o]) continue;
        c = (flat & 0xFF000000u) | ((nj_u4)(rr * ia + 0.5f) << 16) |
            ((nj_u4)(rgc * ia + 0.5f) << 8) | (nj_u4)(rbc * ia + 0.5f);
        if (alpha_ramp) {
            float a = ra * ia + 0.5f;
            nj_u4 alpha = a < 0.0f ? 0u : (a > 255.0f ? 255u : (nj_u4)a);
            c = (c & 0x00FFFFFFu) | (alpha << 24);
        }
        {
            float rcp = 1.0f / pg;
            nj_u4 texel = sw_linear_rgba(texp, texw, texh, ph * rcp, pk * rcp);
            ta = texel >> 24;
            tr = (texel >> 16) & 255u;
            tg = (texel >> 8) & 255u;
            tb = texel & 255u;
        }
        {
            nj_u4 a = c >> 24;
            if (a != 255u) ta = sw_div255(a * ta + 127u);
            c = (ta << 24) |
                (sw_div255(tr * ((c >> 16) & 0xFFu)) << 16) |
                (sw_div255(tg * ((c >> 8) & 0xFFu)) << 8) |
                sw_div255(tb * (c & 0xFFu));
        }
        if (dwrite) z[o] = key;
        if ((c >> 24) < 255u) {
            c = sw_blend_alpha_argb(c, m3g_pixel_read(drow, format));
        }
        m3g_pixel_write(drow, format, c);
        drawn = 1u;
    }
    return drawn;
}

static nj_u4 sw_span_gouraud_linear_argb(const m3g_span *p)
{
    return sw_span_gouraud_linear(p, NJ_PIXFMT_ARGB8888);
}

static nj_u4 sw_span_gouraud_linear_565(const m3g_span *p)
{
    return sw_span_gouraud_linear(p, NJ_PIXFMT_RGB565);
}

#endif /* NJ_M3G_FAST_PATHS */

static nj_u4 sw_span(const m3g_span *p)
{
    int px;
    nj_u4 drawn = 0u;
    m3g_sw *sw = p->sw;
    int format = p->format;
    int bpp = p->bpp;
    int gouraud = p->gouraud;
    int alpha_ramp = p->alpha_ramp;
    int tex_near = p->tex_near;
    int st_outer = p->st_outer;
    int has_tex = p->has_tex;
    int depth_constant = p->depth_constant;
    int dtest = p->dtest;
    int dwrite = p->dwrite;
    int xl = p->xl;
    int xr = p->xr;
    int py = p->py;
    nj_u4 flat = p->flat;
    nj_s4 constant_key = p->constant_key;
    nj_s4 *z = p->z;
    nj_size o = p->o;
    nj_u1 *drow = p->drow;
    float x0 = p->x0;
    float y0 = p->y0;
    float x1 = p->x1;
    float y1 = p->y1;
    float x2 = p->x2;
    float y2 = p->y2;
    float area = p->area;
    float ia = p->ia;
    float pg = p->pg;
    float ph = p->ph;
    float pk = p->pk;
    float rr = p->rr;
    float rgc = p->rgc;
    float rbc = p->rbc;
    float ra = p->ra;
    float dxg = p->dxg;
    float dxh = p->dxh;
    float dxk = p->dxk;
    float dxr = p->dxr;
    float dxgc = p->dxgc;
    float dxb = p->dxb;
    float dxa = p->dxa;
    m3g_z zi = p->zi;
        for (px = xl; px <= xr; px++, o++, drow += bpp, pg += dxg, ph += dxh,
            pk += dxk, rr += dxr, rgc += dxgc, rbc += dxb, ra += dxa) {
            nj_s4 key = depth_constant ? constant_key : m3g_z_next(&zi, px - xl);
            nj_u4 c, ca;

            if (sw->sprite) {
                const float xx[3] = {x0, x1, x2};
                const float yy[3] = {y0, y1, y2};
                int edge, outside = 0;
                for (edge = 0; edge < 3; edge++) {
                    int next = (edge + 1) % 3;
                    float dx = xx[next] - xx[edge], dy = yy[next] - yy[edge];
                    float e = dx * ((float)py + 0.5f - yy[edge]) -
                              dy * ((float)px + 0.5f - xx[edge]);
                    if (area < 0.0f) {
                        e = -e;
                        dx = -dx;
                        dy = -dy;
                    }
                    if (e < 0.0f ||
                        (e == 0.0f && !(dy < 0.0f || (dy == 0.0f && dx > 0.0f)))) {
                        outside = 1;
                        break;
                    }
                }
                if (outside) {
                    continue;
                }
            }
            if (key <= 0) {
                continue;
            }
            if (dtest && key < z[o]) {
                continue;
            }
            if (gouraud) {
                c = (flat & 0xFF000000u) | ((nj_u4)(rr * ia + 0.5f) << 16) |
                    ((nj_u4)(rgc * ia + 0.5f) << 8) | (nj_u4)(rbc * ia + 0.5f);
            } else {
                c = flat;
            }
            if (alpha_ramp) {
                float a = ra * ia + 0.5f;
                nj_u4 alpha = a < 0.0f ? 0u : a > 255.0f ? 255u : (nj_u4)a;

                c = (c & 0x00FFFFFFu) | (alpha << 24);
            }
            if (has_tex) {
                float rcp = 1.0f / pg;

                if (tex_near) {
                    /* The nearest sample without sw_texel()'s filter and
                       format dispatch.  Same texfunc rule: DECAL and
                       MODULATE hand the texture through, the rest tint it
                       with the Gouraud colour, per sw_texel(). */
                    const nj_u1 *tp = sw_near_texel(sw, st_outer ? ph / pg : ph * rcp,
                                                    st_outer ? pk / pg : pk * rcp);
                    nj_u4 tr = tp[0], tg = tp[1], tb = tp[2];
                    nj_u4 ta =
                        sw_tex_alpha(sw, (sw->tex_bpp == 4) ? (nj_u4)tp[3] : 255u, c);

                    if (sw->texfunc == 228 || sw->texfunc == 226) {
                        c = (ta << 24) | (tr << 16) | (tg << 8) | tb;
                    } else {
                        c = (ta << 24) | (sw_div255(tr * ((c >> 16) & 0xFFu)) << 16) |
                            (sw_div255(tg * ((c >> 8) & 0xFFu)) << 8) |
                            sw_div255(tb * (c & 0xFFu));
                    }
                } else {
                    c = sw_texel(sw, st_outer ? ph / pg : ph * rcp,
                                 st_outer ? pk / pg : pk * rcp, c);
                }
                if (!sw->sprite) {
                    c = sw_fog_d(sw, rcp * area, c);
                }
            } else if (!sw->sprite) {
                c = sw_fog(sw, pg * ia, c);
            }
            if (sw->sprite) {
                nj_u4 a = sw_div255((c >> 24) * (nj_u4)sw->sprite_alpha + 127u);
                float f = sw->sprite_fog;
                int ch;
                nj_u4 fogged = a << 24;
                for (ch = 0; ch < 3; ch++) {
                    int shift = 16 - 8 * ch;
                    float value =
                        (float)((c >> shift) & 255u) * f +
                        (float)((sw->sprite_fog_colour >> shift) & 255u) * (1.0f - f);
                    fogged |= (nj_u4)(value + 0.5f) << shift;
                }
                c = fogged;
            }
            ca = (c >> 24) & 0xFFu;
            /* The alpha test is a test on the fragment, so a discarded
               one leaves no depth behind - which is what lets a cut-out
               sprite pass in front of the thing behind it. */
            if (sw->athresh > 0 && (nj_s4)ca < sw->athresh) {
                continue;
            }
            if (dwrite) {
                z[o] = key;
            }
            if (sw->blend == 68) { /* REPLACE */
                m3g_pixel_write(drow, format,
                                sw->awrite
                                    ? c
                                    : ((c & 0x00FFFFFFu) |
                                       (m3g_pixel_read(drow, format) & 0xFF000000u)));
            } else if (ca < 255u || sw->blend == 65 || sw->blend == 66 ||
                       sw->blend == 67) {
                m3g_pixel_write(
                    drow, format,
                    sw_blend(c, m3g_pixel_read(drow, format), sw->blend, sw->awrite));
            } else {
                m3g_pixel_write(drow, format,
                                sw->awrite
                                    ? c
                                    : ((c & 0x00FFFFFFu) |
                                       (m3g_pixel_read(drow, format) & 0xFF000000u)));
            }
            drawn = 1u;
        }
    return drawn;
}
