static nj_u4 sw_tri_band(m3g_sw *sw, const float xy[6], const float inv[3],
                    const double depth[3], const float st[6], int has_tex,
                    const nj_u4 rgb[3], const nj_u4 rgb2[3], int twosided, int band, int cut)
{
    float x0 = xy[0], y0 = xy[1], x1 = xy[2], y1 = xy[3], x2 = xy[4], y2 = xy[5];
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    float ia;
    int cull = sw->cull ? sw->cull : M3G_SW_BACK;
    int wind = sw->winding ? sw->winding : M3G_SW_CCW;
    int back, minx, maxx, miny, maxy, py;
    float e0, e1, e2, g, h, k;
    float dxe0, dye0, dxe1, dye1, dxe2, dye2, dxg, dyg, dxh, dyh, dxk, dyk;
    double zrow = 1.0, dxz = 0.0, dyz = 0.0;
    m3g_span span;
    m3g_z_plane plane = {0};
    int depth_clamp = 0, depth_constant;
    nj_s4 constant_key;
    nj_u1 *dst;
    int format, bpp;
    nj_u4 drawn = 0u;
    /* Gouraud: the three vertex colours, interpolated like 1/w.  A flat
       triangle (the same colour three times, which is every unlit one) keeps
       the single-colour loop.  Both are filled in below, after the facing is
       known, so a two-sided polygon can start from its back-face colours. */
    int gouraud;
    nj_u4 flat;
    float cr = 0.0f, cg = 0.0f, cb = 0.0f;
    float dxr = 0.0f, dyr = 0.0f, dxgc = 0.0f, dygc = 0.0f, dxb = 0.0f, dyb = 0.0f;
    float ca_row = 0.0f, dxa = 0.0f, dya = 0.0f;
    int alpha_ramp;
    int tex_near = 0;
    float r0f = 0.0f, g0f = 0.0f, b0f = 0.0f;
    float r1f = 0.0f, g1f = 0.0f, b1f = 0.0f;
    float r2f = 0.0f, g2f = 0.0f, b2f = 0.0f;
#if NJ_M3G_FAST_PATHS
    int flat_opaque;
    int flat_tex, flat_tex565, flat_texargb;
    int gouraud_texargb;
#endif
#if NJ_M3G_FAST_PATHS
    int fog_state = 0; /* 0 per pixel, 1 no fog, 2 fully fogged */
#endif
    int st_outer; /* a texture coordinate range that a reciprocal
                   * cannot be trusted with: see the sampler note */

    if (!sw->surf || !sw->z || !sw->surf->pixels) {
        return 0u;
    }
    format = sw->surf->format;
    if (format != NJ_PIXFMT_ARGB8888 && format != NJ_PIXFMT_RGB565 &&
        format != NJ_PIXFMT_RGB888) {
        return 0u;
    }
    if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1) ||
        !isfinite(x2) || !isfinite(y2) || !isfinite(area) || !isfinite(depth[0]) ||
        !isfinite(depth[1]) || !isfinite(depth[2]) || !isfinite(inv[0]) ||
        !isfinite(inv[1]) || !isfinite(inv[2]) || area == 0.0f) {
        return 0u;
    }
    /* In NDC (y up) the JSR's front face is counter-clockwise; the
       projection flips y for the screen, so a front face has a NEGATIVE
       signed area here.  tests/m3gdemo pins both directions: the triangle it
       renders is front-facing and must appear, and the same triangle with
       two of its vertices swapped is back-facing and must not. */
    back = (wind == M3G_SW_CCW) ? (area > 0.0f) : (area < 0.0f);
    if ((cull == M3G_SW_BACK && back) || (cull == M3G_SW_FRONT && !back)) {
        return 0u;
    }
    /* Two-sided lighting: the back side of a lit polygon uses the colour set
       jr_fetch() computed with the negated normals.  Selecting here, before
       any shading flag or colour is read, keeps the per-pixel loops unchanged
       and costs nothing for the (overwhelmingly common) one-sided case. */
    if (twosided && back && rgb2 != NULL) {
        rgb = rgb2;
    }
    gouraud = ((rgb[0] & 0x00FFFFFFu) != (rgb[1] & 0x00FFFFFFu) ||
               (rgb[1] & 0x00FFFFFFu) != (rgb[2] & 0x00FFFFFFu));
    alpha_ramp = ((rgb[0] >> 24) != (rgb[1] >> 24) || (rgb[1] >> 24) != (rgb[2] >> 24));
    flat = rgb[0];
#if NJ_ENABLE_GFX_ACCEL
    if (sw->collect) {
        /* Apply the same face/colour selection above even with FAST_PATHS=0.
         * Every state outside this first exact subset keeps its software path. */
        if (has_tex || gouraud || alpha_ramp || (flat >> 24) != 255u ||
            sw->fog || sw->sprite || !sw->awrite || sw->athresh > 255 ||
            (sw->blend != 64 && sw->blend != 68)) {
            sw->collect->unsupported = 1;
            return 0u;
        }
        sw->collect->packet.color = flat;
    }
#endif
#if NJ_M3G_FAST_PATHS
    /* Hoist flat/nearest texture dispatch out of the pixel loop. Clamp,
     * replace/decal and non-default compositing are common in real scenes;
     * none needs the general Gouraud/sprite/filter branch tree. Alpha testing
     * still precedes depth writes and all blend modes use sw_blend unchanged. */
    flat_opaque = !has_tex && !gouraud && !alpha_ramp && (flat >> 24) == 255u &&
                  !sw->sprite && sw->awrite && sw->athresh <= 255 &&
                  (sw->blend == 64 || sw->blend == 68);
    flat_tex = has_tex && !gouraud && !alpha_ramp && !sw->sprite && sw->tex != NULL &&
               sw->tex_bpp >= 3 && sw->tex_w > 0 && sw->tex_h > 0 &&
               !sw_filtered(sw->filt_image);
    flat_tex565 = flat_tex && format == NJ_PIXFMT_RGB565;
    flat_texargb = flat_tex && format == NJ_PIXFMT_ARGB8888;
    /* The nearest-filtered texture case, without the sprite and the
       filter dispatch sw_texel() carries: the Gouraud loop below runs
       it per pixel for most of a 3D title's fill. */
#ifdef NJ_AB_NOTEXNEAR
    tex_near = 0;
#else
    tex_near = has_tex && sw->tex != NULL && sw->tex_bpp >= 3 && sw->tex_w > 0 &&
               sw->tex_h > 0 && !sw->sprite && !sw_filtered(sw->filt_image);
#endif
    /* The general loop's Gouraud + nearest ARGB texture + MODULATE class has
       a dedicated span loop; it must see exactly the state the general loop
       would, so only the branches proven absent from that class are skipped. */
    gouraud_texargb = tex_near && format == NJ_PIXFMT_ARGB8888 && gouraud &&
                      !alpha_ramp && sw->tex_bpp == 4 && sw->texfunc == 227 &&
                      !sw->fog && sw->blend == 64 && sw->athresh == 0 &&
                      sw->awrite;
#endif
    ia = 1.0f / area;
    /* The linear ramp's two saturated halves can be decided per triangle:
       the depths are the reciprocals of the vertices' 1/w, so the same
       comparisons sw_fog() makes per pixel are made once here.  "none" means
       every pixel is nearer than near (the fog leaves the colour alone) and
       "full" means every pixel is past far (the fog replaces its RGB). */
#if NJ_M3G_FAST_PATHS
    if (sw->fog && sw->fog_mode == 81 && sw->fog_inv_near > 0.0f &&
        sw->fog_inv_far > 0.0f) {
        if (inv[0] >= sw->fog_inv_near && inv[1] >= sw->fog_inv_near &&
            inv[2] >= sw->fog_inv_near) {
            fog_state = 1;
        } else if (inv[0] <= sw->fog_inv_far && inv[1] <= sw->fog_inv_far &&
                   inv[2] <= sw->fog_inv_far) {
            fog_state = 2;
        }
    }
#endif
    /* Interpolating s/w and 1/w and dividing once per pixel is not bit-exact
       with dividing each coordinate.  That is harmless under WRAP_CLAMP -
       the clamp lands both roundings on the same texel edge - but a repeat
       sample exactly on a tile boundary can pick the other tile, so repeat
       wrapping keeps the divisions. */
    st_outer = has_tex && (sw->wrap_s != 240 || sw->wrap_t != 240);
    /*
     * The bounds are the triangle's extents rounded out to whole pixels.  The
     * extents are clamped to just outside the viewport before the integer
     * conversion: the two clamps below do the same to the resulting integers,
     * so this cannot change a drawn pixel, and it keeps every conversion in
     * the range an int holds - which is what makes the libm-free
     * sw_floor_i()/sw_ceil_i() below safe.  A coordinate outside the viewport
     * is clamped to a value whose floor/ceil is still outside it, so the
     * integer clamps then land on exactly the same edges.
     */
    {
        const float cxl = (float)sw->vx - 1.0f;
        const float cxa = (float)(sw->vx + sw->vw);
        const float cyl = (float)sw->vy - 1.0f;
        const float cya = (float)(sw->vy + sw->vh);
        float lx = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
        float hx = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
        float ly = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
        float hy = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);

        if (lx < cxl) {
            lx = cxl;
        } else if (lx > cxa) {
            lx = cxa;
        }
        if (hx < cxl) {
            hx = cxl;
        } else if (hx > cxa) {
            hx = cxa;
        }
        if (ly < cyl) {
            ly = cyl;
        } else if (ly > cya) {
            ly = cya;
        }
        if (hy < cyl) {
            hy = cyl;
        } else if (hy > cya) {
            hy = cya;
        }
        minx = sw_floor_i(lx);
        maxx = sw_ceil_i(hx);
        miny = sw_floor_i(ly);
        maxy = sw_ceil_i(hy);
    }
    if (minx < sw->vx) {
        minx = sw->vx;
    }
    if (miny < sw->vy) {
        miny = sw->vy;
    }
    if (maxx > sw->vx + sw->vw - 1) {
        maxx = sw->vx + sw->vw - 1;
    }
    if (maxy > sw->vy + sw->vh - 1) {
        maxy = sw->vy + sw->vh - 1;
    }
    if (minx > maxx || miny > maxy ||
        (cut >= 0 && (band == 0 ? miny >= cut : maxy < cut))) {
        return 0u;
    }
    dst = (nj_u1 *)sw->surf->pixels;
    bpp = format == NJ_PIXFMT_RGB565 ? 2 : format == NJ_PIXFMT_RGB888 ? 3 : 4;
    /* The edge functions are evaluated once per scanline and then stepped
       by a constant, which is what makes this affordable: a triangle that
       covers a third of a 240x320 screen used to cost three multiplies per
       pixel per edge.  The same trick covers the interpolation - s/w, t/w
       and 1/w are all linear in screen space, so each is one accumulator
       and one add per pixel. */
    dxe0 = -(y1 - y0);
    dye0 = (x1 - x0);
    dxe1 = -(y2 - y1);
    dye1 = (x2 - x1);
    dxe2 = -(y0 - y2);
    dye2 = (x0 - x2);
    e0 = (x1 - x0) * ((float)miny + 0.5f - y0) - (y1 - y0) * ((float)minx + 0.5f - x0);
    e1 = (x2 - x1) * ((float)miny + 0.5f - y1) - (y2 - y1) * ((float)minx + 0.5f - x1);
    e2 = (x0 - x2) * ((float)miny + 0.5f - y2) - (y0 - y2) * ((float)minx + 0.5f - x2);
    /* 1/w and the two texture coordinates, in the same stepping scheme. */
    g = e1 * inv[0] + e2 * inv[1] + e0 * inv[2];
    h = e1 * st[0] * inv[0] + e2 * st[2] * inv[1] + e0 * st[4] * inv[2];
    k = e1 * st[1] * inv[0] + e2 * st[3] * inv[1] + e0 * st[5] * inv[2];
    dxg = dxe1 * inv[0] + dxe2 * inv[1] + dxe0 * inv[2];
    dyg = dye1 * inv[0] + dye2 * inv[1] + dye0 * inv[2];
    dxh = dxe1 * st[0] * inv[0] + dxe2 * st[2] * inv[1] + dxe0 * st[4] * inv[2];
    dyh = dye1 * st[0] * inv[0] + dye2 * st[2] * inv[1] + dye0 * st[4] * inv[2];
    dxk = dxe1 * st[1] * inv[0] + dxe2 * st[3] * inv[1] + dxe0 * st[5] * inv[2];
    dyk = dye1 * st[1] * inv[0] + dye2 * st[3] * inv[1] + dye0 * st[5] * inv[2];
    if (alpha_ramp) {
        float a0 = (float)(rgb[0] >> 24);
        float a1 = (float)(rgb[1] >> 24);
        float a2 = (float)(rgb[2] >> 24);

        ca_row = e1 * a0 + e2 * a1 + e0 * a2;
        dxa = dxe1 * a0 + dxe2 * a1 + dxe0 * a2;
        dya = dye1 * a0 + dye2 * a1 + dye0 * a2;
    }
    if (gouraud) {
        /* e1 carries vertex 0, e2 vertex 1 and e0 vertex 2 - the pairing the
           texture coordinates and 1/w already use.  The colours are
           interpolated affinely, which is what Gouraud shading means. */
        r0f = (float)((rgb[0] >> 16) & 0xFFu);
        g0f = (float)((rgb[0] >> 8) & 0xFFu);
        b0f = (float)(rgb[0] & 0xFFu);
        r1f = (float)((rgb[1] >> 16) & 0xFFu);
        g1f = (float)((rgb[1] >> 8) & 0xFFu);
        b1f = (float)(rgb[1] & 0xFFu);
        r2f = (float)((rgb[2] >> 16) & 0xFFu);
        g2f = (float)((rgb[2] >> 8) & 0xFFu);
        b2f = (float)(rgb[2] & 0xFFu);
        cr = e1 * r0f + e2 * r1f + e0 * r2f;
        cg = e1 * g0f + e2 * g1f + e0 * g2f;
        cb = e1 * b0f + e2 * b1f + e0 * b2f;
        dxr = dxe1 * r0f + dxe2 * r1f + dxe0 * r2f;
        dyr = dye1 * r0f + dye2 * r1f + dye0 * r2f;
        dxgc = dxe1 * g0f + dxe2 * g1f + dxe0 * g2f;
        dygc = dye1 * g0f + dye2 * g1f + dye0 * g2f;
        dxb = dxe1 * b0f + dxe2 * b1f + dxe0 * b2f;
        dyb = dye1 * b0f + dye2 * b1f + dye0 * b2f;
    }
    /*
     * The span solve below bounds every scanline by the three edges: an edge
     * crosses the scanline at minx - w/d and bounds it on the left when the
     * edge runs one way and on the right when it runs the other.  The
     * direction of an edge, and the sign that turns its interpolant into
     * "inside", are constant over the triangle - so they are decided once
     * here, and the scanline loop below is straight-line code with no branch
     * on an edge direction and no internal loop.  The interpolants keep the
     * same values they had: w is the signed accumulator that used to be
     * computed as sgn * e, and multiplying by +/-1 is exact, so  w += dw
     * reaches the same floats as (sgn * e) += (sgn * dye) did.
     */
    float sgn = (area > 0.0f) ? 1.0f : -1.0f;
    float sd0 = sgn * dxe0, sd1 = sgn * dxe1, sd2 = sgn * dxe2;
    float sw0 = sgn * dye0, sw1 = sgn * dye1, sw2 = sgn * dye2;
    float w0 = sgn * e0, w1 = sgn * e1, w2 = sgn * e2;
    int dir0 = (sd0 > 0.0f) ? 1 : ((sd0 < 0.0f) ? -1 : 0);
    int dir1 = (sd1 > 0.0f) ? 1 : ((sd1 < 0.0f) ? -1 : 0);
    int dir2 = (sd2 > 0.0f) ? 1 : ((sd2 < 0.0f) ? -1 : 0);
    float fminx = (float)minx;
    float fmaxx = (float)maxx + 1.0f; /* Exclusive upper pixel-index bound. */
    int dtest = sw->dtest;
    int dwrite = sw->dwrite;
    nj_s4 *z = sw->z;

    if ((dtest || dwrite) && depth[0] == depth[1] && depth[0] == depth[2] &&
        sw->depth_factor == 0.0f && sw->depth_units == 0.0f) {
        zrow = 1.5 + (1.0 - depth[0]) * 16777215.0;
        depth_clamp = 1;
    } else if (dtest || dwrite) {
        double ax = (double)x1 - x0, ay = (double)y1 - y0;
        double bx = (double)x2 - x0, by = (double)y2 - y0;
        double da = ax * by - bx * ay;
        double dz1 = depth[1] - depth[0], dz2 = depth[2] - depth[0];
        double slope, bias = 0.0;

        if (da == 0.0 || !isfinite(da)) {
            return 0u;
        }
        dxz = (dz1 * by - dz2 * ay) / da;
        dyz = (ax * dz2 - bx * dz1) / da;
        slope = fabs(dxz) > fabs(dyz) ? fabs(dxz) : fabs(dyz);
        if (sw->depth_factor != 0.0f) {
            bias = slope * sw->depth_factor;
        }
        if (sw->depth_units != 0.0f) {
            bias += (double)sw->depth_units / 16777215.0;
        }
        zrow = depth[0] + dxz * ((double)minx + 0.5 - x0) +
               dyz * ((double)miny + 0.5 - y0) + bias;
        /* Scale the affine plane once, including round-to-nearest. A linear
         * plane's extrema over the whole raster bounding box are at corners.
         * Prove the ordinary casts safe there; only saturated/non-finite
         * triangles need the per-pixel clamp. Leave one key of safety margin
         * for incremental floating-point rounding at a boundary. */
        zrow = 1.5 + (1.0 - zrow) * 16777215.0;
        dxz *= -16777215.0;
        dyz *= -16777215.0;
        {
            double zx = dxz * (double)(maxx - minx);
            double zy = dyz * (double)(maxy - miny);
            double low = zrow + (zx < 0.0 ? zx : 0.0) + (zy < 0.0 ? zy : 0.0);
            double high = zrow + (zx > 0.0 ? zx : 0.0) + (zy > 0.0 ? zy : 0.0);
            depth_clamp =
                !isfinite(low) || !isfinite(high) || low < 2.0 || high >= 16777216.0;
            m3g_z_prepare(&plane, zrow, dxz, dyz, low, high,
                          maxx - minx, maxy - miny, depth_clamp);
        }
    }
    depth_constant = dxz == 0.0 && dyz == 0.0;
    constant_key = depth_constant ? sw_depth_key(zrow, depth_clamp) : 0;
    /* Everything the span loops read that is a property of the triangle,
       not of the scanline, is written once here.  The band loop below then
       refreshes only the per-row state (bounds, interpolation seeds, row
       pointers), which keeps the exact values and their order unchanged. */
    span.sw = sw;
    span.format = format;
    span.bpp = bpp;
    span.gouraud = gouraud;
    span.alpha_ramp = alpha_ramp;
    span.tex_near = tex_near;
    span.st_outer = st_outer;
    span.has_tex = has_tex;
    /* A plane may slope vertically yet have exactly one key per row.
     * Test the original double step: a zero Q32 step alone can still
     * cross a depth tie in the reference iterator. */
    span.depth_constant = dxz == 0.0;
    int reject_hidden = dtest && span.depth_constant;
#if NJ_ENABLE_GFX_ACCEL
    /* The coverage collector must return every candidate to its backend. */
    if (sw->collect) reject_hidden = 0;
#endif
    span.zi = (m3g_z){0};
    span.dtest = dtest;
    span.dwrite = dwrite;
    span.flat = flat;
    span.constant_key = constant_key;
    span.z = z;
    span.x0 = x0;
    span.y0 = y0;
    span.x1 = x1;
    span.y1 = y1;
    span.x2 = x2;
    span.y2 = y2;
    span.area = area;
    span.ia = ia;
    span.dxg = dxg;
    span.dxh = dxh;
    span.dxk = dxk;
    span.dxr = dxr;
    span.dxgc = dxgc;
    span.dxb = dxb;
    span.dxa = dxa;
    /* All rows in this band share a shader. Select it once so the
     * register-heavy general loop is never entered on a dedicated path. */
    nj_u4 (*shade)(const m3g_span *) = sw_span;
#if NJ_M3G_FAST_PATHS
    span.fog_state = fog_state;
    if (flat_opaque) shade = sw_span_flat_opaque;
    else if (flat_tex565 && sw->texfunc == 228 && sw->tex_bpp == 4 &&
             sw->wrap_s != 240 && sw->wrap_t != 240 && !sw->fog &&
             sw->blend == 64 && dtest && (!sw->tex_no_alpha || (flat >> 24) == 255u))
        shade = sw_span_repeat565;
    else if (flat_tex565) shade = sw_span_flat_tex565;
    else if (flat_texargb) shade = sw_span_flat_texargb;
    else if (gouraud_texargb) shade = sw_span_gouraud_texargb;
    else if (gouraud && !sw->sprite && !sw->fog && sw->blend == 64 &&
             sw->awrite && sw->athresh == 0) {
        if (!has_tex) {
            if (format == NJ_PIXFMT_ARGB8888) shade = sw_span_gouraud_argb;
            else if (format == NJ_PIXFMT_RGB565) shade = sw_span_gouraud_rgb565;
        } else if (!tex_near && !st_outer &&
                   (format == NJ_PIXFMT_ARGB8888 || format == NJ_PIXFMT_RGB565) &&
                   sw->wrap_s == 240 && sw->wrap_t == 240 && sw->tex &&
                   sw->tex_bpp == 4 && sw->texfunc == 227 &&
                   sw->tex_w > 0 && sw->tex_h > 0 && sw->tex_w <= 32768 && sw->tex_h <= 32768 &&
                   (sw->filt_image == 209 || sw->filt_image == 129) &&
                   (sw->tex_w > 1 || sw->tex_h > 1)) {
            shade = format == NJ_PIXFMT_RGB565 ? sw_span_gouraud_linear_565 :
                                                sw_span_gouraud_linear_argb;
        }
    }
#endif
    /* Keep the serial accumulator order in both bands. Jumping directly to
     * the second band's first row changes floating-point rounding at shared
     * edges and depth ties. Only pixel work is skipped before the midpoint. */
    int rows = maxy - miny + 1;
    int split = (int)((long long)rows * NJ_PARALLEL_SPLIT_PERMILLE / 1000);
    if (split < 1) split = 1;
    if (split > rows) split = rows;
    int midpoint = cut >= 0 ? cut : miny + split;
    int endy = band == 0 && midpoint <= maxy ? midpoint - 1 : maxy;
    for (py = miny; py <= endy; py++) {
      if (band != 1 || py >= midpoint) {
        float rg = g, rh = h, rk = k;
        float rr = cr, rgc = cg, rbc = cb, ra = ca_row;
        float lo = fminx, hi = fmaxx;
        int xl, xr;
        nj_size o;
        nj_u1 *drow;
        int empty = 0;

        if (dir0 > 0) {
            float x = fminx + (-w0) / sd0;
            if (x > lo) {
                lo = x;
            }
        } else if (dir0 < 0) {
            float x = fminx + w0 / (-sd0);
            if (x < hi) {
                hi = x;
            }
        } else if (w0 < 0.0f || (w0 == 0.0f && sw0 < 0.0f)) {
            empty = 1;
        }
        if (dir1 > 0) {
            float x = fminx + (-w1) / sd1;
            if (x > lo) {
                lo = x;
            }
        } else if (dir1 < 0) {
            float x = fminx + w1 / (-sd1);
            if (x < hi) {
                hi = x;
            }
        } else if (w1 < 0.0f || (w1 == 0.0f && sw1 < 0.0f)) {
            empty = 1;
        }
        if (dir2 > 0) {
            float x = fminx + (-w2) / sd2;
            if (x > lo) {
                lo = x;
            }
        } else if (dir2 < 0) {
            float x = fminx + w2 / (-sd2);
            if (x < hi) {
                hi = x;
            }
        } else if (w2 < 0.0f || (w2 == 0.0f && sw2 < 0.0f)) {
            empty = 1;
        }
        /* Near-horizontal edges can cross far outside the integer range.
         * Reject crossed bounds before converting either endpoint. */
        if (!(lo < hi)) empty = 1;
        if (!empty) {
            /* The edge accumulators were seeded at (minx + 0.5, miny + 0.5),
             * so minx - w / sd already gives a crossing in pixel-index
             * coordinates. Subtracting another half pixel here covers centres
             * outside the triangle and extrapolates attributes across its edge
             * (negative texture u can repeat into the opposite texture border).
             * Left edges are inclusive and right edges exclusive. Together with
             * the horizontal-edge test above this is the top-left ownership rule,
             * so shared edges blend once even with depth writes disabled.
             * lo and hi start at fminx/fmaxx and only move inward, so both are
             * inside the viewport's pixel range; the round-to-int is safe. */
            xl = sw_ceil_i(lo);
            xr = sw_ceil_i(hi) - 1;
            if (xl < minx) {
                xl = minx;
            }
            if (xr > maxx) {
                xr = maxx;
            }
            if (xl > xr) {
                empty = 1;
            }
        }
        if (!empty) {
            o = (nj_size)py * (nj_size)sw->surf->width + (nj_size)xl;
            if (!depth_constant) {
                m3g_z_begin(&span.zi, &plane, py - miny, xl - minx);
                if (span.depth_constant) span.constant_key = m3g_z_next(&span.zi, 0);
            }
            /* Only inspect long, constant-depth spans. A hidden span can
             * skip all interpolation seeds, texture work and shader setup. */
            if (reject_hidden && xr - xl >= 7 &&
                m3g_z_hidden(z + o, xr - xl + 1, span.constant_key))
                empty = 1;
        }
        if (!empty) {
            float skip = (float)(xl - minx);
            float pg = rg + dxg * skip;
            float ph = rh + dxh * skip, pk = rk + dxk * skip;

            rr += dxr * skip;
            rgc += dxgc * skip;
            rbc += dxb * skip;
            ra += dxa * skip;
            drow = dst + (nj_size)py * (nj_size)sw->surf->stride + (nj_size)xl * bpp;
            /* Per-row state only: the rest was written once before the
             * band loop. */
            span.xl = xl;
            span.xr = xr;
            span.py = py;
            span.o = o;
            span.drow = drow;
            span.pg = pg;
            span.ph = ph;
            span.pk = pk;
            span.rr = rr;
            span.rgc = rgc;
            span.rbc = rbc;
            span.ra = ra;
#if NJ_ENABLE_GFX_ACCEL
            if (sw->collect) {
                double pz = depth_constant ? zrow :
                    m3g_z_reference(&plane, py - miny, xl - minx);
                m3g_raster_collect *c = sw->collect;
                nj_size row = (nj_size)(py - c->packet.y) *
                              (nj_size)c->packet.key_stride;
                int px;
                /* Keep exactly the software span's double addition order;
                 * analytical interpolation or GPU floats change depth ties. */
                for (px = xl; px <= xr; ++px, pz += dxz) {
                    nj_s4 key = depth_constant ? constant_key :
                                               sw_depth_key(pz, depth_clamp);
                    if (key > NJ_GFX_RASTER_MAX_KEY) {
                        c->unsupported = 1;
                        return 0u;
                    }
                    if (key > 0) {
                        c->keys[row + (nj_size)(px - c->packet.x)] = key;
                        c->covered = 1;
                    }
                }
            } else
#endif
            drawn |= shade(&span);
        }
      }
        w0 += sw0;
        w1 += sw1;
        w2 += sw2;
        g += dyg;
        h += dyh;
        k += dyk;
        cr += dyr;
        cg += dygc;
        cb += dyb;
        ca_row += dya;
    }
    return drawn;
}

typedef struct {
    m3g_sw *sw;
    const float *xy, *inv, *st;
    const double *depth;
    const nj_u4 *rgb, *rgb2;
    int has_tex, twosided;
    nj_u4 drawn[2];
} m3g_triangle_job;

static void sw_triangle_work(void *context, nj_u4 part)
{
    m3g_triangle_job *job = (m3g_triangle_job *)context;
    job->drawn[part] = sw_tri_band(job->sw, job->xy, job->inv, job->depth,
        job->st, job->has_tex, job->rgb, job->rgb2, job->twosided, (int)part, -1);
}

/* An embedder may expose aliased image storage. Feedback sampling is not
 * independent row work: preserve its serial read/write order. */
static int sw_texture_aliases_target(const m3g_sw *sw)
{
    if (!sw->tex || !sw->surf || !sw->surf->pixels) return 0;
    if (sw->tex_w <= 0 || sw->tex_h <= 0 || sw->tex_bpp <= 0 || sw->tex_bpp > 4 ||
        sw->surf->height <= 0 || sw->surf->stride <= 0) return 1;
    nj_u8 texture_bytes = (nj_u8)sw->tex_w * sw->tex_h * sw->tex_bpp;
    nj_u8 target_bytes = (nj_u8)sw->surf->height * sw->surf->stride;
    uintptr_t texture = (uintptr_t)sw->tex, target = (uintptr_t)sw->surf->pixels;
    return texture <= target ? (nj_u8)(target-texture) < texture_bytes
                             : (nj_u8)(texture-target) < target_bytes;
}

#if NJ_ENABLE_GFX_ACCEL
/* Attempt on the caller thread BEFORE dispatching either software row band.
 * The bounded scratch contains only candidate keys; neither CPU target is
 * touched until the synchronous backend accepts the complete primitive. */
static int sw_tri_accel(nj_vm *vm, m3g_sw *sw, const float xy[6], const float inv[3],
                       const double depth[3], const float st[6], int has_tex,
                       const nj_u4 rgb[3], const nj_u4 rgb2[3], int twosided,
                       nj_u4 *drawn)
{
    m3g_raster_collect c;
    m3g_sw collector;
    nj_surface *s = sw->surf;
    nj_u8 count;
    int bpp, result;
    if (!vm->port || !vm->port->gfx_raster || !s || !s->pixels || !sw->z ||
        has_tex || sw->fog || sw->sprite || !sw->awrite ||
        (sw->blend != 64 && sw->blend != 68) || sw->athresh > 255)
        return 0;
    bpp = s->format == NJ_PIXFMT_ARGB8888 ? 4 :
          s->format == NJ_PIXFMT_RGB888 ? 3 : s->format == NJ_PIXFMT_RGB565 ? 2 : 0;
    if (!bpp || s->width <= 0 || s->height <= 0 ||
        (nj_s8)s->stride < (nj_s8)s->width * bpp ||
        sw->vx < 0 || sw->vy < 0 || sw->vw <= 0 || sw->vh <= 0 ||
        (nj_s8)sw->vx + sw->vw > s->width || (nj_s8)sw->vy + sw->vh > s->height ||
        (nj_u8)s->height * (nj_u8)s->stride > (nj_u8)PTRDIFF_MAX ||
        (nj_u8)s->width * (nj_u8)s->height > (nj_u8)PTRDIFF_MAX / sizeof(nj_s4))
        return 0;
    /* Limit one primitive to 1M candidates (4 MiB), including on 32-bit hosts.
     * A larger viewport keeps the unchanged, allocation-free software path. */
    count = (nj_u8)sw->vw * (nj_u8)sw->vh;
    if (count > 1024u * 1024u || count > UINT32_MAX / sizeof(nj_s4) ||
        count > SIZE_MAX / sizeof(nj_s4)) return 0;
    memset(&c, 0, sizeof(c));
    c.keys = (nj_s4 *)nj_host_alloc(vm, (nj_size)(count * sizeof(nj_s4)));
    if (!c.keys) return 0;
    c.packet.version = NJ_GFX_RASTER_VERSION;
    c.packet.surface = s;
    c.packet.x = sw->vx; c.packet.y = sw->vy;
    c.packet.width = sw->vw; c.packet.height = sw->vh;
    c.packet.keys = c.keys; c.packet.key_stride = sw->vw;
    c.packet.depth = sw->z; c.packet.depth_stride = s->width;
    c.packet.depth_test = sw->dtest != 0; c.packet.depth_write = sw->dwrite != 0;
    collector = *sw;
    collector.collect = &c;
    (void)sw_tri_band(&collector, xy, inv, depth, st, has_tex, rgb, rgb2, twosided, -1, -1);
    if (c.unsupported) {
        nj_host_free(vm, c.keys);
        return 0;
    }
    if (!c.covered) {
        *drawn = 0u;
        nj_host_free(vm, c.keys);
        return 1;
    }
    result = vm->port->gfx_raster(vm->port->gfx_raster_ud, &c.packet, drawn);
    nj_host_free(vm, c.keys);
    return result == NJ_GFX_ACCEL_DONE;
}
#endif

/* Area has already been checked for finiteness in sw_tri or jr_emit.
 * These bounds only guide work distribution. On RV32 the libc fminf/fmaxf
 * wrappers test for signalling NaNs with out-of-line calls per operand. */
static inline float sw_coord_min(float a, float b) { return a < b ? a : b; }
static inline float sw_coord_max(float a, float b) { return a > b ? a : b; }

static nj_u4 sw_tri(nj_vm *vm, m3g_sw *sw, const float xy[6], const float inv[3],
                    const double depth[3], const float st[6], int has_tex,
                    const nj_u4 rgb[3], const nj_u4 rgb2[3], int twosided)
{
#if NJ_ENABLE_GFX_ACCEL
    nj_u4 drawn = 0u;
    if (sw_tri_accel(vm, sw, xy, inv, depth, st, has_tex, rgb, rgb2, twosided, &drawn))
        return drawn;
#endif
    /* Small triangles cost less than a cross-core handoff. Dispatch only
     * substantial visible bounds; no heap/VM operation occurs in a worker. */
    if (vm->port && vm->port->parallel_for &&
        (!has_tex || !sw_texture_aliases_target(sw))) {
        float area = (xy[2]-xy[0])*(xy[5]-xy[1]) -
                     (xy[4]-xy[0])*(xy[3]-xy[1]);
        if (isfinite(area) && fabsf(area) >= 8192.0f) {
            float lx = sw_coord_max((float)sw->vx, sw_coord_min(xy[0], sw_coord_min(xy[2], xy[4])));
            float hx = sw_coord_min((float)(sw->vx+sw->vw), sw_coord_max(xy[0], sw_coord_max(xy[2], xy[4])));
            float ly = sw_coord_max((float)sw->vy, sw_coord_min(xy[1], sw_coord_min(xy[3], xy[5])));
            float hy = sw_coord_min((float)(sw->vy+sw->vh), sw_coord_max(xy[1], sw_coord_max(xy[3], xy[5])));
            if (hy-ly >= 16.0f && (hx-lx)*(hy-ly) >= 8192.0f) {
                m3g_triangle_job job = {sw, xy, inv, st, depth, rgb, rgb2,
                                       has_tex, twosided, {0u, 0u}};
                vm->port->parallel_for(vm->port->ud, sw_triangle_work, &job, 2u);
                return job.drawn[0] | job.drawn[1];
            }
        }
    }
    return sw_tri_band(sw, xy, inv, depth, st, has_tex, rgb, rgb2, twosided, -1, -1);
}
