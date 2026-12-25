/* ---- software rasteriser: depth, texture, culling -------------------
 *
 * The Java call path (Graphics.fillTriangle) can carry a flat colour and
 * nothing else: no depth, no texture, and one interpreter round trip per
 * triangle.  A title that renders a world into an Image or into a bound
 * Graphics wants a depth buffer, and a textured planet wants texture
 * coordinates - so the pixels are written here, straight into the target
 * surface, and the Java call remains the fallback for a target this cannot
 * reach.
 *
 * The depth buffer lives in a Java int[] on the Graphics3D (a C buffer
 * would have to be owned by someone, and the only lifetime the collector
 * understands is a Java one). Entries are reversed 24-bit window Z keys:
 * 1 + round((1 - windowZ) * 16777215). Larger is nearer; zero is reserved
 * for a cleared buffer, so the far plane (key 1) can still be written.
 * Binding a target starts
 * its depth-buffer lifetime; explicit clear() clears it during that binding.
 * JSR 184 uses LEQUAL: in this reversed key domain, equal keys must pass,
 * so the raster loops accept key >= stored (and reject only key < stored).
 */
#if NJ_ENABLE_GFX_ACCEL
/* Private, per-call collection only. No VM/GL work occurs in the raster loop. */
typedef struct {
    nj_gfx_raster packet;
    nj_s4 *keys;
    int unsupported, covered;
} m3g_raster_collect;
#endif

typedef struct {
    nj_surface *surf;
    nj_s4 *z;
    int vx, vy, vw, vh;
#if NJ_ENABLE_GFX_ACCEL
    m3g_raster_collect *collect;
#endif
    const nj_u1 *tex;
    int tex_w, tex_h, tex_bpp;
    int tex_no_alpha;           /* source RGB/LUMINANCE, including RGBA mips */
    int wrap_s, wrap_t;
    int cull;                  /* 160 CULL_BACK, 161 CULL_FRONT, 162 none */
    int winding;               /* 168 CCW, 169 CW */
    int texfunc;               /* 224 ADD .. 228 REPLACE; 227 MODULATE */
    int filt_image;            /* 209 LINEAR / 210 NEAREST (208/129 legacy) */
    int filt_level;            /* 208 BASE_LEVEL / 209 LINEAR / 210 NEAREST: mip choice */
    const nj_u1 *tex_base;     /* original RGBA pixels, before per-triangle LOD */
    const nj_u1 *mips;         /* packed RGBA levels 1..N; level 0 is tex_base */
    int mip_w, mip_h, mip_n;   /* its base size and how many levels it has */
    int blend;                 /* CompositingMode: 64 ALPHA .. 68 REPLACE */
    int athresh;               /* the alpha test, 0..255 */
    int awrite;                /* alphaWriteEnable */
    int dtest, dwrite;          /* independent CompositingMode depth controls */
    float depth_near, depth_far;
    float depth_factor, depth_units; /* window-Z slope / depth-buffer ticks */
    int sprite;                /* sprite-only post-texture alpha and fog */
    int sprite_alpha;
    int sprite_l, sprite_t, sprite_r, sprite_b;
    float sprite_fog;
    nj_u4 sprite_fog_colour;
    int fog;                   /* the Appearance has a Fog: fog per fragment */
    int fog_mode;              /* 81 LINEAR, 192/193 EXPONENTIAL */
    nj_u4 fog_colour;
    float fog_near, fog_far, fog_density;
    float fog_inv_span;     /* 1/(far-near): the linear ramp in one multiply */
    float fog_inv_near;     /* 1/near and 1/far, because the interpolated value
                               is 1/depth: the ramp's saturated halves are
                               comparisons, no reciprocal needed. */
    float fog_inv_far;
} m3g_sw;

#define M3G_SW_BACK  160
#define M3G_SW_FRONT 161
#define M3G_SW_CCW   168

static int sw_depth(nj_vm *vm, nj_ref self, m3g_sw *sw)
{
    nj_field *fz = nj_field_lookup(vm, NJ_C_G3D, "_nj_zbuf", "[I", 0);
    nj_field *fw = nj_field_lookup(vm, NJ_C_G3D, "_nj_zw", "I", 0);
    nj_field *fh = nj_field_lookup(vm, NJ_C_G3D, "_nj_zh", "I", 0);
    nj_field *fr = nj_field_lookup(vm, NJ_C_G3D, "_nj_zframe", "I", 0);
    nj_u8 count = (nj_u8)(unsigned)sw->surf->width * (unsigned)sw->surf->height;
    nj_size n;
    nj_ref a;
    nj_u4 mark;
    nj_s4 zw, zh, zf;
    nj_s4 *p;

    if (!fz || !fw || !fh || !fr || count == 0u || count > 0x3fffffffu) {
        return 0;
    }
    n = (nj_size)count;
    zw = nj_iget(vm, self, fw);
    zh = nj_iget(vm, self, fh);
    zf = nj_iget(vm, self, fr);
    a = nj_rget(vm, self, fz);
    if (!a || zw != sw->surf->width || zh != sw->surf->height || a->length < (nj_u4)n) {
        nj_ref na = nj_array_new(vm, "I", n);

        if (!na) {
            return 0;
        }
        mark = nj_root_mark(vm);
        na = nj_root(vm, na);
        nj_rput(vm, self, fz, na);
        nj_iput(vm, self, fw, sw->surf->width);
        nj_iput(vm, self, fh, sw->surf->height);
        a = na;
        nj_root_release(vm, mark);
        zf = -1;                       /* a fresh array is already "far" */
    }
    if (zf < 0) {                     /* first render after bind or resize */
        p = (nj_s4 *)nj_array_data(a);
        if (p) {
            memset(p, 0, (size_t)n * sizeof(nj_s4));
        }
        nj_iput(vm, self, fr, 0);
    }
    sw->z = (nj_s4 *)nj_array_data(a);
    return sw->z != NULL;
}

/* The destination blend of CompositingMode.  Only reached when the source
   really is translucent (or when the mode multiplies regardless), so an
   opaque sprite still costs one store per pixel. */
static nj_u4 sw_blend(nj_u4 src, nj_u4 dst, int mode, int awrite)
{
    nj_u4 a = (src >> 24) & 0xFFu;
    nj_u4 inv = 255u - a;
    nj_u4 sr = (src >> 16) & 0xFFu, sg = (src >> 8) & 0xFFu, sb = src & 0xFFu;
    nj_u4 dr = (dst >> 16) & 0xFFu, dg = (dst >> 8) & 0xFFu, db = dst & 0xFFu;
    nj_u4 r, g, b, oa;

    if (mode == 65) {                     /* ALPHA_ADD: src*a + dst */
        r = sw_div255(sr * a) + dr;
        g = sw_div255(sg * a) + dg;
        b = sw_div255(sb * a) + db;
    } else if (mode == 66 || mode == 67) {  /* MODULATE, MODULATE_X2 */
        nj_u4 m = (mode == 67) ? 2u : 1u;

        r = sw_div255(sr * dr * m > 65025u ? 65025u : sr * dr * m);
        g = sw_div255(sg * dg * m > 65025u ? 65025u : sg * dg * m);
        b = sw_div255(sb * db * m > 65025u ? 65025u : sb * db * m);
    } else {                              /* 64 ALPHA: src over dst */
        r = sw_div255(sr * a + dr * inv);
        g = sw_div255(sg * a + dg * inv);
        b = sw_div255(sb * a + db * inv);
    }
    if (r > 255u) { r = 255u; }
    if (g > 255u) { g = 255u; }
    if (b > 255u) { b = 255u; }
    if (!awrite) {
        oa = (dst >> 24) & 0xFFu;
    } else if (mode == 64) {
        oa = a + sw_div255(((dst >> 24) & 0xFFu) * inv);
        if (oa > 255u) { oa = 255u; }
    } else {
        oa = 255u;
    }
    return (oa << 24) | (r << 16) | (g << 8) | b;
}

/*
 * The level chain a texture is sampled through.
 *
 * The M3G file format gives a Texture2D one Image2D and no second level, so a
 * hardware sampler's level filter has nothing to choose from; a software
 * rasteriser can build the chain itself, which is the only way a receding
 * textured plane stops aliasing.  The chain is box-filtered from the image's
 * own RGBA pixels, kept as one byte[] on the Image2D (so it is built once and
 * freed with the object), and invalidated whenever the pixels change.
 */
static int m3g_mip_count(int w, int h)
{
    int n = 1;

    while (w > 1 || h > 1) {
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
        n++;
    }
    return n;
}

static void m3g_image_dirty(nj_vm *vm, nj_ref img)
{
    nj_rput(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_mips", "[B"), 0);
}

/*
 * Widen an ALPHA/LUMINANCE/LUMINANCE_ALPHA Image2D to the RGBA byte stream the
 * sampler reads, once per image.
 *
 * Texture2D allows any Image2D format, and the JSR's blending table defines
 * what the narrow ones contribute: ALPHA supplies alpha only (Cv = Cf),
 * LUMINANCE supplies RGB (Cv = Cf * Ct under MODULATE) and LUMINANCE_ALPHA
 * supplies both.
 *
 * The widened pixels are cached in the Image2D's _nj_mips field: for these
 * three formats that field has no other meaning (m3g_image_mips() only builds
 * chains for RGBA and returns immediately otherwise) and m3g_image_dirty()
 * already clears it, so an upload rebuilds the cache.  A new class field
 * would have been clearer, but the snapshot loader compares each saved
 * class's field count, and an extra Image2D field made every existing save
 * state refuse to load.
 *
 * MODULATE, the default blending mode, comes out exactly right through the
 * normal RGBA path.  Two corners stay approximations and are deliberate: an
 * ALPHA image under REPLACE keeps the widened white instead of the fragment
 * colour, and the widened images have no mip chain, so FILTER_NEAREST/LINEAR
 * level filtering samples level 0.
 */
static nj_ref m3g_image_rgba(nj_vm *vm, nj_ref img)
{
    nj_ref px, out = 0;
    const nj_u1 *src;
    nj_u1 *dst;
    nj_s4 w, h, fmt, k, n;
    nj_u4 mark;
    nj_u8 need;

    if (!img) {
        return 0;
    }
    fmt = m3g_image_format(vm, img);
    if (fmt < 96 || fmt > 98) {
        return 0;                  /* RGB and RGBA are already in this form */
    }
    out = nj_rget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_mips", "[B"));
    if (out) {
        return out;
    }
    w = nj_iget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"));
    h = nj_iget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"));
    px = nj_rget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B"));
    if (!px || w <= 0 || h <= 0) {
        return 0;
    }
    need = (nj_u8)(nj_u4)w * (nj_u8)(nj_u4)h * (nj_u8)(fmt == 98 ? 2 : 1);
    if (!nj_array_data(px) || (nj_u8)nj_array_length(px) < need) {
        return 0;
    }
    need = (nj_u8)(nj_u4)w * (nj_u8)(nj_u4)h * 4u;
    if (need > 0x7FFFFFFFu) {
        return 0;                  /* no 2 GB allocations on a phone */
    }
    mark = nj_root_mark(vm);
    nj_root(vm, img);
    nj_root(vm, px);
    out = nj_array_new(vm, "B", (nj_u4)need);
    if (!out) {
        nj_root_release(vm, mark);
        return 0;
    }
    out = nj_root(vm, out);
    dst = (nj_u1 *)nj_array_data(out);
    src = (const nj_u1 *)nj_array_data(px);
    if (!dst || !src) {
        nj_root_release(vm, mark);
        return 0;
    }
    n = w * h;
    for (k = 0; k < n; k++) {
        if (fmt == 96) {           /* ALPHA: white with the stored alpha */
            dst[k * 4 + 0u] = 255u;
            dst[k * 4 + 1u] = 255u;
            dst[k * 4 + 2u] = 255u;
            dst[k * 4 + 3u] = src[k];
        } else if (fmt == 97) {    /* LUMINANCE: grey with opaque alpha */
            nj_u1 l = src[k];

            dst[k * 4 + 0u] = l;
            dst[k * 4 + 1u] = l;
            dst[k * 4 + 2u] = l;
            dst[k * 4 + 3u] = 255u;
        } else {                   /* LUMINANCE_ALPHA: grey plus alpha */
            nj_u1 l = src[k * 2];

            dst[k * 4 + 0u] = l;
            dst[k * 4 + 1u] = l;
            dst[k * 4 + 2u] = l;
            dst[k * 4 + 3u] = src[k * 2 + 1];
        }
    }
    nj_rput(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_mips", "[B"), out);
    nj_root_release(vm, mark);
    return out;
}

static nj_ref m3g_image_mips(nj_vm *vm, nj_ref img)
{
    nj_ref px, mips = 0;
    const nj_u1 *src;
    nj_u1 *dst;
    nj_s4 w, h, lw, lh, n, total;
    nj_u4 mark;

    if (!img) {
        return 0;
    }
    mips = nj_rget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_mips", "[B"));
    if (mips) {
        return mips;               /* built once, freed with the image */
    }
    if (m3g_image_format(vm, img) != 100) {
        return 0;                  /* only RGBA pixels have a known layout */
    }
    w = nj_iget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"));
    h = nj_iget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"));
    px = nj_rget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B"));
    if (!px || w <= 0 || h <= 0) {
        return 0;
    }
    /* 64-bit again: w and h reach here from an Image2D the game built, and
     * w * h * 4 wraps for anything above 536 million pixels. */
    if (!nj_array_data(px) ||
        (nj_u8)nj_array_length(px) < (nj_u8)(nj_u4)w * (nj_u8)(nj_u4)h * 4u) {
        return 0;
    }
    /* The image already owns level 0. Cache only the smaller levels, so a
     * texture never pays for a second full-resolution RGBA buffer. */
    total = 0;
    for (lw = w, lh = h; lw > 1 || lh > 1; ) {
        lw = lw > 1 ? lw / 2 : 1;
        lh = lh > 1 ? lh / 2 : 1;
        total += lw * lh * 4;
    }
    if (!total) {
        return 0;                  /* a 1x1 image needs no mip allocation */
    }
    mark = nj_root_mark(vm);
    nj_root(vm, img);
    nj_root(vm, px);
    mips = nj_array_new(vm, "B", (nj_u4)total);
    if (!mips) {
        nj_root_release(vm, mark);
        return 0;
    }
    mips = nj_root(vm, mips);
    dst = (nj_u1 *)nj_array_data(mips);
    src = (const nj_u1 *)nj_array_data(px);
    if (!dst || !src) {
        nj_root_release(vm, mark);
        return 0;
    }
    lw = w;
    lh = h;
    for (n = 0; (lw > 1 || lh > 1) && n < 16; n++) {
        nj_s4 nw = lw > 1 ? lw / 2 : 1, nh = lh > 1 ? lh / 2 : 1;
        const nj_u1 *up = src;
        nj_u1 *to = dst;
        nj_s4 x, y, c;

        for (y = 0; y < nh; y++) {
            for (x = 0; x < nw; x++) {
                for (c = 0; c < 4; c++) {
                    nj_s4 sx0 = x * 2, sy0 = y * 2;
                    nj_s4 sx1 = (sx0 + 1 < lw) ? sx0 + 1 : sx0;
                    nj_s4 sy1 = (sy0 + 1 < lh) ? sy0 + 1 : sy0;
                    nj_u4 v = up[((nj_size)sy0 * lw + sx0) * 4 + c]
                            + up[((nj_size)sy0 * lw + sx1) * 4 + c]
                            + up[((nj_size)sy1 * lw + sx0) * 4 + c]
                            + up[((nj_size)sy1 * lw + sx1) * 4 + c];

                    to[((nj_size)y * nw + x) * 4 + c] = (nj_u1)((v + 2u) / 4u);
                }
            }
        }
        src = to;
        dst = to + (nj_size)nw * nh * 4;
        lw = nw;
        lh = nh;
    }
    nj_rput(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_mips", "[B"), mips);
    nj_root_release(vm, mark);
    return mips;
}

/* Level 0 belongs to the image; the cache starts at level 1. */
static const nj_u1 *m3g_mip_level(const nj_u1 *base, const nj_u1 *mips,
                                int w, int h, int lv, int *lw, int *lh)
{
    const nj_u1 *p = mips;
    int k;

    for (k = 0; k < lv; k++) {
        if (k > 0) {
            p += (nj_size)w * (nj_size)h * 4;
        }
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    *lw = w;
    *lh = h;
    return lv ? p : base;
}

/* Texture2D's alpha equation is independent of its RGB equation. Keep the
 * source format even when a conversion or mip level supplies RGBA bytes. */
static inline nj_u4 sw_tex_alpha(const m3g_sw *sw, nj_u4 ta, nj_u4 argb)
{
    nj_u4 a = argb >> 24;

    if (a == 255u && sw->texfunc != 226) { return ta; }
    if (sw->texfunc == 226 ||
        (sw->texfunc == 228 && (sw->tex_no_alpha || sw->tex_bpp == 3))) {
        return a;                 /* DECAL, or REPLACE without texture alpha */
    }
    if (sw->texfunc == 228) { return ta; }
    return sw_div255(a * ta + 127u); /* MODULATE, ADD and BLEND */
}

static int sw_filtered(int filter)
{
    return filter == 209 || filter == 129 || filter == NJ_GFX_FILTER_SHARP;
}

static nj_u4 sw_texel(const m3g_sw *sw, float s, float t, nj_u4 argb)
{
    float fs, ft;
    int u, v;
    const nj_u1 *p;
    nj_u4 tr, tg, tb;
    nj_u4 ta = 255u;

    if (!sw->tex || sw->tex_w <= 0 || sw->tex_h <= 0) {
        return argb;
    }
    fs = sw->wrap_s == 240 ? sw_clamp_unit(s) : sw_repeat_unit(s);
    ft = sw->wrap_t == 240 ? sw_clamp_unit(t) : sw_repeat_unit(t);
    if (!sw->sprite && sw->tex_bpp == 4 && sw->wrap_s == 240 && sw->wrap_t == 240 &&
        (sw->filt_image == 209 || sw->filt_image == 129) &&
        sw->tex_w <= 32768 && sw->tex_h <= 32768) {
        nj_u4 texel = sw_linear_rgba(sw->tex, sw->tex_w, sw->tex_h, fs, ft);
        ta = texel >> 24;
        tr = (texel >> 16) & 255u;
        tg = (texel >> 8) & 255u;
        tb = texel & 255u;
    } else if (sw_filtered(sw->filt_image) &&
        (sw->tex_w > 1 || sw->tex_h > 1)) {
        /*
         * FILTER_LINEAR: the four texels around the sample point, weighted by
         * the distance to each.  The weights are 8-bit and sum to 65536, so
         * the blend is integer and the result is exact at the texel centres -
         * which is why a magnified texture stops showing the blocky steps the
         * nearest filter leaves, and why a minified one stops sparkling.
         */
        /* Same convention: texel centres sit at (i + 0.5) / W. */
        float x = fs * (float)sw->tex_w - 0.5f;
        float y = ft * (float)sw->tex_h - 0.5f;
        int u0 = (int)x, v0 = (int)y, u1, v1, fu, fv;
        nj_u4 w00, w10, w01, w11;
        const nj_u1 *p00, *p10, *p01, *p11;
        nj_u4 coverage = 0;

        /* A Sprite3D crop can be one frame in an animation atlas. All four
         * taps must stay in that frame, even when a UV lies on its edge. */
        int left = sw->sprite ? sw->sprite_l : 0;
        int top = sw->sprite ? sw->sprite_t : 0;
        int last_u = (sw->sprite ? sw->sprite_r : sw->tex_w) - 1;
        int last_v = (sw->sprite ? sw->sprite_b : sw->tex_h) - 1;
        if (u0 < left) { u0 = left; }
        if (u0 > last_u) { u0 = last_u; }
        if (v0 < top) { v0 = top; }
        if (v0 > last_v) { v0 = last_v; }
        fu = (int)((x - (float)u0) * 256.0f + 0.5f);
        fv = (int)((y - (float)v0) * 256.0f + 0.5f);
        if (sw->filt_image == NJ_GFX_FILTER_SHARP) {
            fu = (fu - 128) * 4 + 128;
            fv = (fv - 128) * 4 + 128;
        }
        if (fu < 0) { fu = 0; }
        if (fu > 256) { fu = 256; }
        if (fv < 0) { fv = 0; }
        if (fv > 256) { fv = 256; }
        u1 = u0 < last_u ? u0 + 1 : u0;
        v1 = v0 < last_v ? v0 + 1 : v0;
        w00 = (nj_u4)(256 - fu) * (nj_u4)(256 - fv);
        w10 = (nj_u4)fu * (nj_u4)(256 - fv);
        w01 = (nj_u4)(256 - fu) * (nj_u4)fv;
        w11 = (nj_u4)fu * (nj_u4)fv;
        p00 = sw->tex + ((nj_size)v0 * sw->tex_w + u0) * sw->tex_bpp;
        p10 = p00 + (u1 - u0) * sw->tex_bpp;
        p01 = p00 + (nj_size)(v1 - v0) * sw->tex_w * sw->tex_bpp;
        p11 = p01 + (u1 - u0) * sw->tex_bpp;
        if (sw->tex_bpp == 4) {
            ta = (p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11) >> 16;
            if (ta != 255u && (sw->sprite || (sw->filt_image == NJ_GFX_FILTER_SHARP &&
                !sw->tex_no_alpha && sw->texfunc != 226))) {
                /* A transparent sprite texel can carry an arbitrary RGB key.
                 * Weight its visible colour by alpha before interpolation. */
                w00 *= p00[3]; w10 *= p10[3];
                w01 *= p01[3]; w11 *= p11[3];
                coverage = w00 + w10 + w01 + w11;
            }
        }
        tr = p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11;
        tg = p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11;
        tb = p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11;
        if (coverage) {
            tr /= coverage; tg /= coverage; tb /= coverage;
        } else {
            tr >>= 16; tg >>= 16; tb >>= 16;
        }
    } else {
        if (sw->sprite) {
            u = (int)(fs * (float)sw->tex_w);
            v = (int)(ft * (float)sw->tex_h);
            if (u < sw->sprite_l) { u = sw->sprite_l; }
            if (u >= sw->sprite_r) { u = sw->sprite_r - 1; }
            if (v < sw->sprite_t) { v = sw->sprite_t; }
            if (v >= sw->sprite_b) { v = sw->sprite_b - 1; }
        } else {
            /* Texel i covers [i/W, (i+1)/W): fs * W is the index, without
             * the half-texel shift the (W - 1) form added, which put a sample
             * exactly on a tile boundary into the next tile of an atlas. */
            u = (int)(fs * (float)sw->tex_w);
            v = (int)(ft * (float)sw->tex_h);
        }
        if (u < 0) { u = 0; }
        if (u >= sw->tex_w) { u = sw->tex_w - 1; }
        if (v < 0) { v = 0; }
        if (v >= sw->tex_h) { v = sw->tex_h - 1; }
        p = sw->tex + ((nj_size)v * (nj_size)sw->tex_w + (nj_size)u) *
                      (nj_size)sw->tex_bpp;
        tr = p[0]; tg = p[1]; tb = p[2];
        if (sw->tex_bpp == 4) {
            ta = p[3];           /* 100 rgba: four bytes per texel */
        }
    }
    /* FUNC_REPLACE and FUNC_DECAL take the texture's own colour; FUNC_MODULATE
       (the JSR default) tints it with the material colour, which is what the
       light or the vertex colour produced.  FUNC_ADD and FUNC_BLEND need a
       second texture unit, which this rasteriser does not have; MODULATE is
       the stand-in and docs/COMPATIBILITY.md says so. */
    ta = sw_tex_alpha(sw, ta, argb);
    if (sw->texfunc == 228 || sw->texfunc == 226) {
        return (ta << 24) | (tr << 16) | (tg << 8) | tb;
    }
    return (ta << 24)
         | ((sw_div255(tr * ((argb >> 16) & 0xFFu))) << 16)
         | ((sw_div255(tg * ((argb >> 8) & 0xFFu))) << 8)
         | (sw_div255(tb * (argb & 0xFFu)));
}

/* Nearest sampling shared by the flat textured spans. Keep the wrap and
 * rounding expressions identical to sw_texel(), including repeat's treatment
 * of negative coordinates and clamp's inclusive upper edge. */
static inline const nj_u1 *sw_near_texel(const m3g_sw *sw, float s, float t)
{
    int u = sw->wrap_s == 240 ? sw_nearest_coord(s, sw->tex_w)
                              : sw_repeat_coord(s, sw->tex_w);
    int v = sw->wrap_t == 240 ? sw_nearest_coord(t, sw->tex_h)
                              : sw_repeat_coord(t, sw->tex_h);
    return sw->tex + ((nj_size)v * (nj_size)sw->tex_w + (nj_size)u) *
                     (nj_size)sw->tex_bpp;
}

/*
 * Fog, per fragment.
 *
 * The JSR's fog factor is a function of the fragment's depth along the view
 * axis, and a fragment's depth is what the perspective division gives: the
 * rasteriser already carries 1/w per pixel, so the depth is its reciprocal.
 * Applying fog per vertex instead - the obvious thing, and what this used to
 * do - is wrong for any triangle that spans a range of depths: Minecraft's
 * sky is nine quads across the whole view, so per-vertex fog turned its
 * gradient into one flat fog colour.  The reference implementation computes
 * the factor per fragment as well.
 */
static nj_u4 sw_fog(m3g_sw *sw, float invw, nj_u4 c)
{
    float d, f, fr, fg, fb, nf;
    nj_u4 fc;
    union { float f; nj_u4 u; } v;

    if (!sw->fog || !(invw > 0.0f)) {
        return c;
    }
    if (sw->fog_mode == 81 && sw->fog_inv_near > 0.0f) {
        /* invw is 1/depth and the ramp ends are 1/near and 1/far, so the two
           saturated halves - nearer than near leaves the colour alone, farther
           than far is the fog colour - are decided without the reciprocal.
           Sky and most terrain fragments are in one of them. */
        if (invw >= sw->fog_inv_near) {
            return c;
        }
        if (invw <= sw->fog_inv_far) {
            return (c & 0xFF000000u) | sw->fog_colour;
        }
    }
    /* The depth is the reciprocal of the interpolated 1/w, once per pixel.
       A division is the honest way to get it and also the expensive one, so
       this is the usual bit-trick estimate refined by Newton: the first step
       leaves ~0.2% error, which is enough to shift an eight-bit channel by one
       unit at the far end of a linear ramp, and the second step costs two
       multiplies and takes the error below a millionth. */
    v.f = invw;
    v.u = 0x7EF127EAu - v.u;
    d = v.f * (2.0f - invw * v.f);
    d = d * (2.0f - invw * d);
    if (sw->fog_mode == 81) {                /* LINEAR */
        f = (sw->fog_inv_span > 0.0f)
            ? ((sw->fog_far - d) * sw->fog_inv_span) : 1.0f;
    } else {                                 /* EXPONENTIAL */
        f = expf(-sw->fog_density * d);
    }
    if (f < 0.0f) { f = 0.0f; }
    if (f > 1.0f) { f = 1.0f; }
    fc = sw->fog_colour;
    nf = 1.0f - f;
    fr = (float)((c >> 16) & 0xFFu) * f + (float)((fc >> 16) & 0xFFu) * nf;
    fg = (float)((c >> 8) & 0xFFu) * f + (float)((fc >> 8) & 0xFFu) * nf;
    fb = (float)(c & 0xFFu) * f + (float)(fc & 0xFFu) * nf;
    return (c & 0xFF000000u) |
           ((nj_u4)(fr + 0.5f) << 16) | ((nj_u4)(fg + 0.5f) << 8) |
           (nj_u4)(fb + 0.5f);
}


/* The same ramp, but from the depth the pixel loop already has: the loop
 * computes 1/pg once for the texture coordinates, and area/pg is the depth,
 * so asking the fog for a reciprocal of an already available value would be
 * the second division of the pixel. */
static inline nj_u4 sw_fog_d(m3g_sw *sw, float d, nj_u4 c)
{
    float f, fr, fg, fb, nf;
    nj_u4 fc;

    if (!sw->fog || !(d > 0.0f)) {
        return c;
    }
    if (sw->fog_mode == 81) {                /* LINEAR */
        if (d <= sw->fog_near) {
            return c;
        }
        if (d >= sw->fog_far) {
            return (c & 0xFF000000u) | sw->fog_colour;
        }
        f = (sw->fog_far - d) * sw->fog_inv_span;
    } else {                                 /* EXPONENTIAL */
        f = expf(-sw->fog_density * d);
    }
    if (f < 0.0f) { f = 0.0f; }
    if (f > 1.0f) { f = 1.0f; }
    fc = sw->fog_colour;
    nf = 1.0f - f;
    fr = (float)((c >> 16) & 0xFFu) * f + (float)((fc >> 16) & 0xFFu) * nf;
    fg = (float)((c >> 8) & 0xFFu) * f + (float)((fc >> 8) & 0xFFu) * nf;
    fb = (float)(c & 0xFFu) * f + (float)(fc & 0xFFu) * nf;
    return (c & 0xFF000000u) |
           ((nj_u4)(fr + 0.5f) << 16) | ((nj_u4)(fg + 0.5f) << 8) |
           (nj_u4)(fb + 0.5f);
}

/*
 * floor() and ceil() of a float as an int, without a libm dependency.
 *
 * The baseline x86-64 target has no SSE4.1 round-to-integer instruction, so a
 * floorf()/ceilf() the compiler does not inline becomes a PLT call into libm.
 * GCC does inline the six uses in sw_tri() today, as a truncation plus one
 * compare - which is what these helpers spell out.  Doing it explicitly is
 * worth it because the argument is clamped by the caller into the range an int
 * holds: a projection coordinate left enormous by the near-plane clip must not
 * be handed to a conversion whose result the compiler cannot reason about.
 *
 * The arithmetic is exact: truncation differs from floor()/ceil() only when
 * the sign of the fractional part disagrees with the truncation, and
 * (float)i == f holds for every integer a float can represent.
 */
static inline int sw_floor_i(float f)
{
    int i = (int)f;

    if ((float)i > f) { i--; }
    return i;
}

static inline int sw_ceil_i(float f)
{
    int i = (int)f;

    if ((float)i < f) { i++; }
    return i;
}

#include "depth.h"

#include "spans.inc"

#include "triangle.inc"
#include "batch.inc"
