/*
 * The JSR 184 caps a Graphics3D at eight lights; leave room for a title that
 * sets a few more slots than that and clamp whatever is beyond.  This is the
 * fixed size of the per-draw light table below.
 */
#define NJ_M3G_LIGHTS 16

#if NJ_ENABLE_GFX_ACCEL
/* One jr_draw transaction. Only host scratch grows while Java buffers are
 * borrowed; failed collection must never fall through to a pixel writer. */
typedef struct {
    nj_gfx_triangle_cmd *triangles;
    nj_u4 count, capacity;
    int failed;
} m3g_triangle_collect;
#endif

typedef struct {
    nj_vm *vm;
    const nj_s2 *pos;
    const nj_s2 *col;
    nj_s4 pcomp, pfirst, ptype, pcount, ccomp, cfirst, ccount;
    float pfac;                   /* VertexBuffer's scale (stored as _nj_bias) */
    float pbias[4];               /* ... and its bias (stored as _nj_scale) */
    float mvp[16];
    float proj[16];               /* clip = proj * (camera space) */
    int vx, vy, vw, vh;
    float hw, hh;                 /* 0.5f * viewport w/h, hoisted per draw */
    m3g_java_target jt;
    nj_u4 dif;
    nj_u4 default_colour;
    nj_u4 drawn;
    int hd_scale;               /* positive only in the companion geometry walk */
    int hd_pixel_art;
    nj_ref hd_self;
#if NJ_ENABLE_FSR2
    int hd_temporal;              /* capture enabled for this mesh */
    nj_ref hd_vb, hd_ib, hd_node;
#endif
#if NJ_ENABLE_GFX_ACCEL
    m3g_triangle_collect *triangles;
#endif
    const nj_s4 *idx;             /* the index buffer, when the mesh has one */
    nj_s4 icount;
    nj_s4 ilimit;                 /* how many ints idx really points at */
    const nj_s4 *lens;            /* a strip array's strip lengths */
    nj_s4 nstrip;
    nj_s4 ifirst;
    m3g_sw sw;
    m3g_batch *batch;
    nj_surface scratch;        /* the target view sw.surf points into */                    /* the target surface, when reachable */
    const nj_s2 *tpos;            /* texture coordinates, unit 0 */
    nj_s4 tcomp, tfirst, tcount, ttype;
    float tscale;                 /* VertexBuffer's texCoordScale */
    const float *tmat;            /* Texture2D component/general transform */
    float tbias[4];               /* ... and its texCoordBias[3] */
    /*
     * Lighting.  JSR 184 lights a Material with the Light objects of the
     * Graphics3D: emission always, ambient from the ambient lights, and one
     * diffuse and specular term per remaining light, all evaluated per vertex
     * and interpolated across the triangle (Gouraud).  Without a Material or
     * without normals the buffer's colours are used as they are, which is
     * what the specification says an unlit appearance means.
     */
    const nj_s2 *nrm;             /* vertex normals, when the buffer has them */
    nj_s4 ncomp, nfirst, ncount, ntype;
    float mv[16];                 /* view * model: model space -> eye space */
    float view[16];               /* world -> eye, for the lights */
    int fog;                      /* a Fog is attached to the appearance */
    int fog_mode;                 /* 80 EXPONENTIAL, 81 LINEAR */
    nj_u4 fog_colour;
    float fog_density, fog_near, fog_far;
    nj_ref lights;                /* Graphics3D._nj_lights */
    nj_ref lmats;                 /* ... and one float[16] per light */
    const nj_ref *slights;        /* the World's own Light nodes, when given */
    const float *slmats;
    nj_s4 nlights;
    /*
     * The lights, read out of their Java objects once per draw.  jr_lit() runs
     * per vertex and per light, and a profile of Doom 3 showed its six
     * nj_field_lookup() calls and field reads there as the largest single cost
     * in the 3D path (29.6 M lookups for 3.3 M vertices).  Mode 0 means "no
     * light object at this index", which jr_lit() skips.
     */
    nj_u4 lmode[NJ_M3G_LIGHTS];
    nj_u4 lcol[NJ_M3G_LIGHTS];
    float lint[NJ_M3G_LIGHTS];
    float latt[NJ_M3G_LIGHTS][3];
    float lspot_angle[NJ_M3G_LIGHTS];
    float lspot_exp[NJ_M3G_LIGHTS];
    int lit;
    int twosided;                 /* PolygonMode asked for two-sided lighting */
    int material, flat_alpha;     /* alpha source and pre-clip provoking vertex */
    nj_u4 emi, amb, spc;          /* the material's other colours */
    float shin;
    int vcolor;
    /*
     * A SkinnedMesh's posed vertices, three floats per vertex in the mesh's
     * own space.  NULL for every other mesh, and for a skinned one whose rig
     * cannot be evaluated - the bind pose then draws through the ordinary
     * quantised path, which is the fallback that keeps a malformed skin from
     * turning a visible model into nothing.
     */
    const float *posed_pos;
    const float *posed_nrm;
    nj_s4 posed_n;
} m3g_jr;

/*
 * A matrix from Java, projected.  The matrices this path works with come
 * from the Java API - Camera.getProjection, setCamera's Transform, the
 * Transform handed to render() - and the runtime stores those ROW-MAJOR with
 * the translation in the last COLUMN (m[3], m[7], m[11]), which is what
 * m3g_xf_transform and mat_translate implement.  nj_m3g_project() reads the
 * transpose of that (the layout the M3G file loader produces), so this path
 * needs its own reader: the plain column-vector product, w from the fourth
 * row.  Mixing the two conventions is what made every model and view
 * transform silently do nothing.
 */
static void jr_project(const float m[16], const float v[3], float hw, float hh,
                       float out[2], float *inv, float *ndc_z)
{
    float x = m[0] * v[0] + m[1] * v[1] + m[2]  * v[2] + m[3];
    float y = m[4] * v[0] + m[5] * v[1] + m[6]  * v[2] + m[7];
    float ww = m[12] * v[0] + m[13] * v[1] + m[14] * v[2] + m[15];

    inv[0] = 0.0f;
    if (ndc_z) { *ndc_z = 0.0f; }
    if (ww == 0.0f) {
        out[0] = 0.0f;               /* a vertex at infinity has no pixel */
        out[1] = 0.0f;
        return;
    }
    /* (t * 0.5f) * w and t * (0.5f * w) are the same float for every viewport
       an int is wide enough to hold: 0.5f * w is exact for w < 2^24, so both
       sides round (t * w / 2) once.  hw/hh are that exact half, hoisted out of
       the per-vertex call. */
    if (ndc_z) {
        float z = m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11];
        *ndc_z = z / ww;
    }
    out[0] = (x / ww + 1.0f) * hw;
    out[1] = (1.0f - y / ww) * hh;
    if (ww > 1.0e-6f) { inv[0] = 1.0f / ww; }
}

static int jr_vertex(m3g_jr *r, nj_u4 v, float xy[2], float *inv, float st[2],
                     float pe[3], float ne[3], float *ndc_z)
{
    float p[4];
    nj_u4 k;
    const nj_s2 *s;

    /* jr_fetch(), the only caller, zeroes every output field before the call
       - it has to, because a vertex it cannot fetch must come back as zeros.
       Repeating those stores here cost eight float stores per vertex across
       the whole scene.  Only p starts as zero here: it is local, and a
       position with fewer than three components is padded with zero before
       the projection. */
    p[0] = p[1] = p[2] = 0.0f;
    p[3] = 1.0f;
    if (!r->pos || v >= (nj_u4)r->pcount) {
        xy[0] = xy[1] = 0.0f;
        return 0;
    }
    if (r->posed_pos && r->posed_n > 0 &&
        (nj_s4)((nj_u4)r->pfirst + v) < r->posed_n) {
        const float *pp = r->posed_pos +
            ((nj_size)r->pfirst + (nj_size)v) * 3u;

        p[0] = pp[0];
        p[1] = pp[1];
        p[2] = pp[2];
        p[3] = 1.0f;                 /* a skinned position is not quantised */
    } else {
        s = r->pos + ((nj_size)r->pfirst + (nj_size)v) * (nj_size)r->pcomp;
        for (k = 0u; k < 4u && k < (nj_u4)r->pcomp; k++) {
            float raw = (float)s[k];

            /* A 4-byte component is 16.16 fixed point; the short store keeps
               the integer half, and that is what a render can honestly use. */
            if (r->ptype == 2) { raw = (float)(raw / 65536.0f); }
            p[k] = raw * r->pfac + r->pbias[k];
        }
    }
    /* Texture and fog keep 1/w; depth independently uses projected Z/w. */
    jr_project(r->mvp, p, r->hw, r->hh, xy, inv, ndc_z);
    /*
     * The eye-space position, which the lights need.  mv is view * model in
     * the Java layout jr_project reads (translation in m[3], m[7], m[11]).
     */
    /*
     * The camera-space position, which the lights and the fog need - and the
     * near-plane clip, which is what keeps a ground plane that passes behind
     * the camera from projecting to hundreds of thousands of pixels.  It is
     * computed for every vertex, lit or not, because the clip needs it.
     */
    pe[0] = r->mv[0] * p[0] + r->mv[1] * p[1] + r->mv[2]  * p[2] + r->mv[3];
    pe[1] = r->mv[4] * p[0] + r->mv[5] * p[1] + r->mv[6]  * p[2] + r->mv[7];
    pe[2] = r->mv[8] * p[0] + r->mv[9] * p[1] + r->mv[10] * p[2] + r->mv[11];
    {
    int have_normal = 0;
    float nx = 0.0f, ny = 0.0f, nz = 0.0f;

    if (r->posed_nrm && r->posed_n > 0 &&
        (nj_s4)((nj_u4)r->pfirst + v) < r->posed_n) {
        const float *pn = r->posed_nrm +
            ((nj_size)r->pfirst + (nj_size)v) * 3u;

        nx = pn[0]; ny = pn[1]; nz = pn[2];
        have_normal = 1;
    } else if (r->lit && r->nrm && v < (nj_u4)r->ncount &&
               r->ncomp >= 3) {
        const nj_s2 *q = r->nrm +
            ((nj_size)r->nfirst + (nj_size)v) * (nj_size)r->ncomp;

        nx = (float)q[0]; ny = (float)q[1]; nz = (float)q[2];
        if (r->ntype == 2) {
            nx /= 65536.0f; ny /= 65536.0f; nz /= 65536.0f;
        }
        have_normal = 1;
    }
    if (have_normal) {
        float len;

        /* Rotating a normal means the upper 3x3 of the model-view matrix.
           A title that only translates, rotates or scales uniformly gets the
           right answer; a non-uniform scale would need the inverse
           transpose, and is not attempted here. */
        ne[0] = r->mv[0] * nx + r->mv[1] * ny + r->mv[2]  * nz;
        ne[1] = r->mv[4] * nx + r->mv[5] * ny + r->mv[6]  * nz;
        ne[2] = r->mv[8] * nx + r->mv[9] * ny + r->mv[10] * nz;
        len = ne[0] * ne[0] + ne[1] * ne[1] + ne[2] * ne[2];
        if (len > 1.0e-12f) {
            len = 1.0f / sqrtf(len);
            ne[0] *= len; ne[1] *= len; ne[2] *= len;
        } else {
            ne[0] = ne[1] = ne[2] = 0.0f;
        }
    }
    }
    /*
     * A buffer with no texture coordinates samples the first texel, and the
     * caller's array is not initialised: writing the zero here is what makes
     * that true instead of leaving whatever the stack held, which drew the
     * rally title's track as a moire of unrelated texels.
     */
    st[0] = 0.0f;
    st[1] = 0.0f;
    if (r->tpos && v < (nj_u4)r->tcount && r->tcomp >= 2) {
        const nj_s2 *q = r->tpos +
            ((nj_size)r->tfirst + (nj_size)v) * (nj_size)r->tcomp;
        float su = (float)q[0];
        float tv = (float)q[1];

        if (r->ttype == 2) { su /= 65536.0f; tv /= 65536.0f; }
        /* The buffer's scale and bias come last: they are the file's way of
           placing one texture across many meshes. */
        st[0] = su * r->tscale + r->tbias[0];
        st[1] = tv * r->tscale + r->tbias[1];
        if (r->tmat) {
            float u = st[0], vtex = st[1];
            st[0] = r->tmat[0] * u + r->tmat[1] * vtex + r->tmat[3];
            st[1] = r->tmat[4] * u + r->tmat[5] * vtex + r->tmat[7];
        }
    }
    return 1;
}

/*
 * The colour of one unlit vertex.
 *
 * This replaces a three-way average of the vertex with itself: jr_fetch()
 * used to call jr_colour(r, v, v, v), which summed the same three components
 * three times and divided every sum by three - exactly the component it
 * started from, but at the cost of three integer divisions per vertex (77
 * million of them over a 1200-frame in-world run).  The identity is exact:
 * the summed values are 3*x with
 * 0 <= x <= 255 after the mask, and 3*x/3 == x in integer arithmetic, so the
 * RGB this returns is bit-identical. jr_fetch() now also retains the alpha;
 * an RGB array supplies implicit 255, while RGBA supplies its fourth byte.
 */
static nj_u4 jr_vertex_colour(m3g_jr *r, nj_u4 v)
{
    const nj_s2 *s;

    if (!r->col || r->ccomp < 3 || v >= (nj_u4)r->ccount) {
        return r->default_colour;
    }
    s = r->col + ((nj_size)r->cfirst + (nj_size)v) * (nj_size)r->ccomp;
    return ((r->ccomp >= 4 ? (nj_u4)(nj_u1)(s[3] & 0xFF) : 255u) << 24) |
           ((nj_u4)(nj_u1)(s[0] & 0xFF) << 16) |
           ((nj_u4)(nj_u1)(s[1] & 0xFF) << 8) |
           (nj_u4)(nj_u1)(s[2] & 0xFF);
}

/*
 * The lighting equation, one vertex at a time.  JSR 184's model is: the
 * emission colour is always there; the ambient lights give material.ambient
 * times their colour; every other light gives material.diffuse times
 * max(0, N.L) and, when the material has a shininess, material.specular times
 * (N.H)^shininess - each scaled by the light's intensity, by its distance
 * attenuation and, for a spot, by its cone.  The viewer sits at the origin of
 * eye space, which is why the caller passes eye-space positions.
 *
 * What is not attempted: local vs infinite viewer (the specular term uses the
 * vertex-to-eye direction), and the per-light "vertex colour tracking"
 * nuances beyond multiplying ambient and diffuse by the vertex colour.  Two-
 * sided lighting is not in this function: jr_fetch() calls it a second time
 * with the negated normal and keeps that colour for back faces, so the
 * equation itself stays one-sided.
 */
static void jr_lit(m3g_jr *r, const float pe[3], const float ne[3],
                   nj_u4 vcol, float out[3])
{
    float acc[3];
    float mod[3];
    float mamb[3], mdif[3], mspc[3];
    float amb[3] = { 0.0f, 0.0f, 0.0f };
    float spec_scale = r->shin;
    nj_s4 i;

    if (spec_scale < 0.0f) { spec_scale = 0.0f; }
    if (spec_scale > 128.0f) { spec_scale = 128.0f; }

    mod[0] = mod[1] = mod[2] = 1.0f;
    if (r->vcolor) {
        float vr = (float)((vcol >> 16) & 0xFFu) / 255.0f;
        float vg = (float)((vcol >> 8) & 0xFFu) / 255.0f;
        float vb = (float)(vcol & 0xFFu) / 255.0f;

        if (vr > 0.0f || vg > 0.0f || vb > 0.0f) {
            mod[0] = vr; mod[1] = vg; mod[2] = vb;
        }
    }
    mamb[0] = (float)((r->amb >> 16) & 0xFFu) / 255.0f * mod[0];
    mamb[1] = (float)((r->amb >> 8) & 0xFFu) / 255.0f * mod[1];
    mamb[2] = (float)(r->amb & 0xFFu) / 255.0f * mod[2];
    mdif[0] = (float)((r->dif >> 16) & 0xFFu) / 255.0f * mod[0];
    mdif[1] = (float)((r->dif >> 8) & 0xFFu) / 255.0f * mod[1];
    mdif[2] = (float)(r->dif & 0xFFu) / 255.0f * mod[2];
    mspc[0] = (float)((r->spc >> 16) & 0xFFu) / 255.0f;
    mspc[1] = (float)((r->spc >> 8) & 0xFFu) / 255.0f;
    mspc[2] = (float)(r->spc & 0xFFu) / 255.0f;

    acc[0] = (float)((r->emi >> 16) & 0xFFu);
    acc[1] = (float)((r->emi >> 8) & 0xFFu);
    acc[2] = (float)(r->emi & 0xFFu);

    /* First pass: the ambient lights, whose colour is the ambient light. */
    for (i = 0; i < r->nlights; i++) {
        nj_u4 col;
        float inten;

        if (r->lmode[i] != 128u) { continue; }   /* not an AMBIENT light */
        col = r->lcol[i];
        inten = r->lint[i];
        amb[0] += (float)((col >> 16) & 0xFFu) / 255.0f * inten;
        amb[1] += (float)((col >> 8) & 0xFFu) / 255.0f * inten;
        amb[2] += (float)(col & 0xFFu) / 255.0f * inten;
    }
    acc[0] += mamb[0] * amb[0] * 255.0f;
    acc[1] += mamb[1] * amb[1] * 255.0f;
    acc[2] += mamb[2] * amb[2] * 255.0f;

    /* Second pass: everything else, brightest first is not needed - the
       terms add up. */
    for (i = 0; i < r->nlights; i++) {
        const float *xf = r->slmats
            ? r->slmats + (nj_size)i * 16u
            : ((r->lmats &&
               nj_array_length(r->lmats) >= (nj_u4)(i + 1) * 16u)
               ? (const float *)nj_array_data(r->lmats) + (nj_size)i * 16u
               : NULL);
        const float *att;
        nj_u4 col;
        float inten, spot = 1.0f;
        float lx, ly, lz, dist = 0.0f, ndl;
        float lr, lg, lb;
        int mode = (int)r->lmode[i];

        if (mode == 0) { continue; }             /* no light object at this index */
        if (mode == 128) { continue; }           /* ambient, done above */
        col   = r->lcol[i];
        inten = r->lint[i];
        att   = r->latt[i];
        /*
         * The light's transform is in world space.  A directional light
         * shines along the negative z axis of that transform; a positional
         * light sits at its origin.  Both are brought into eye space with
         * the view matrix, the same convention the camera's own matrix uses.
         */
        {
            float lw[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            float le[4];
            float dx, dy, dz;

            if (xf) {
                const float *m = xf;
                /* The transform's origin and z axis, read the way
                   nj_m3g_project() reads a matrix (the same convention the
                   camera's own matrix is applied with, so a light and the
                   geometry agree about where the world is). */
                /* Origin m[3], m[7], m[11] and z axis m[2], m[6], m[10]:
                   the Java layout jr_project reads, not the transposed one
                   nj_m3g_project uses. */
                lw[0] = m[3]; lw[1] = m[7]; lw[2] = m[11];
                le[0] = r->view[0] * lw[0] + r->view[1] * lw[1] +
                        r->view[2] * lw[2] + r->view[3];
                le[1] = r->view[4] * lw[0] + r->view[5] * lw[1] +
                        r->view[6] * lw[2] + r->view[7];
                le[2] = r->view[8] * lw[0] + r->view[9] * lw[1] +
                        r->view[10] * lw[2] + r->view[11];
                /* The light's z axis, rotated into eye space. */
                dx = r->view[0] * m[2] + r->view[1] * m[6] + r->view[2]  * m[10];
                dy = r->view[4] * m[2] + r->view[5] * m[6] + r->view[6]  * m[10];
                dz = r->view[8] * m[2] + r->view[9] * m[6] + r->view[10] * m[10];
            } else {
                /* No transform: the identity, whose z axis is +z. */
                le[0] = 0.0f; le[1] = 0.0f; le[2] = 0.0f;
                dx = 0.0f; dy = 0.0f; dz = 1.0f;
            }
            if (mode == 129) {                            /* DIRECTIONAL */
                /* A light shines along the NEGATIVE z axis of its own
                   transform, so the direction towards it is +z. */
                lx = dx; ly = dy; lz = dz;
            } else {                                      /* OMNI and SPOT */
                float dl = sqrtf(dx * dx + dy * dy + dz * dz);

                lx = le[0] - pe[0];
                ly = le[1] - pe[1];
                lz = le[2] - pe[2];
                dist = sqrtf(lx * lx + ly * ly + lz * lz);
                if (dl > 0.0f) { dx /= dl; dy /= dl; dz /= dl; }
                if (dist > 0.0f) {
                    float cosang;

                    if (mode == 131) {                    /* SPOT */
                        float half_angle = r->lspot_angle[i] * 0.5f;
                        float limit = (float)cos((double)(half_angle * 0.017453292f));
                        float ex = r->lspot_exp[i];

                        cosang = (lx * dx + ly * dy + lz * dz) / dist;
                        if (cosang <= limit) {
                            continue;                     /* outside the cone */
                        }
                        if (cosang < 1.0f && ex > 0.0f) {
                            spot = (float)pow((double)cosang, (double)ex);
                        }
                    }
                }
            }
            {
                float ll = sqrtf(lx * lx + ly * ly + lz * lz);

                if (ll <= 1.0e-9f) { continue; }
                lx /= ll; ly /= ll; lz /= ll;
            }
            ndl = ne[0] * lx + ne[1] * ly + ne[2] * lz;
            if (ndl <= 0.0f) { continue; }                /* facing away */
            lr = (float)((col >> 16) & 0xFFu) / 255.0f * inten;
            lg = (float)((col >> 8) & 0xFFu) / 255.0f * inten;
            lb = (float)(col & 0xFFu) / 255.0f * inten;
            if (mode != 129) {
                float den = att[0] + att[1] * dist + att[2] * dist * dist;

                if (den > 0.0f) { lr /= den; lg /= den; lb /= den; }
            }
            lr *= spot; lg *= spot; lb *= spot;
            acc[0] += mdif[0] * lr * ndl * 255.0f;
            acc[1] += mdif[1] * lg * ndl * 255.0f;
            acc[2] += mdif[2] * lb * ndl * 255.0f;
            if (spec_scale > 0.0f) {
                float vx = -pe[0], vy = -pe[1], vz = -pe[2];
                float vl = sqrtf(vx * vx + vy * vy + vz * vz);
                float hx, hy, hz, hl, ndh, sp;

                if (vl > 1.0e-9f) {
                    vx /= vl; vy /= vl; vz /= vl;
                    hx = lx + vx; hy = ly + vy; hz = lz + vz;
                    hl = sqrtf(hx * hx + hy * hy + hz * hz);
                    if (hl > 1.0e-9f) {
                        hx /= hl; hy /= hl; hz /= hl;
                        ndh = ne[0] * hx + ne[1] * hy + ne[2] * hz;
                        if (ndh > 0.0f) {
                            sp = (float)pow((double)ndh, (double)spec_scale);
                            acc[0] += mspc[0] * lr * sp * 255.0f;
                            acc[1] += mspc[1] * lg * sp * 255.0f;
                            acc[2] += mspc[2] * lb * sp * 255.0f;
                        }
                    }
                }
            }
        }
    }
    out[0] = acc[0] < 0.0f ? 0.0f : (acc[0] > 255.0f ? 255.0f : acc[0]);
    out[1] = acc[1] < 0.0f ? 0.0f : (acc[1] > 255.0f ? 255.0f : acc[1]);
    out[2] = acc[2] < 0.0f ? 0.0f : (acc[2] > 255.0f ? 255.0f : acc[2]);
}

/*
 * One vertex, ready to rasterise: its screen position, its texture
 * coordinates, its camera-space position and normal (what the lighting and
 * the near-plane clip need), and the colour it carries.
 */
typedef struct {
    float xy[2];
    float inv;                     /* 1 / w: texture and fog only */
    float ndc_z;                   /* clip Z / clip W, reprojected after clipping */
    float st[2];
    float clip[2];                 /* signed distances to near and far */
    float pe[3];                   /* camera space: z is negative in front */
    float ne[3];
    nj_u4 rgb;                     /* front-face lit colour */
    nj_u4 rgb2;                    /* back-face lit colour (two-sided only) */
#if NJ_ENABLE_FSR2
    nj_u4 source_index;
#endif
} jr_vtx;

/* The camera-space point is shared by all its incident triangles. Keep
 * both plane equations with it, including for newly clipped vertices. */
static inline void jr_clip_distances(const float m[16], jr_vtx *v)
{
    const float *p = v->pe;
    float z = m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11];
    float w = m[12] * p[0] + m[13] * p[1] + m[14] * p[2] + m[15];
    v->clip[0] = w + z;
    v->clip[1] = w - z;
}

static int jr_fetch(m3g_jr *r, nj_u4 v, jr_vtx *o)
{
    float col[3];
    nj_u4 argb, alpha, vc;

    o->xy[0] = o->xy[1] = 0.0f;
#if NJ_ENABLE_FSR2
    o->source_index = v;
#endif
    o->inv = o->ndc_z = 0.0f;
    o->st[0] = o->st[1] = 0.0f;
    o->pe[0] = o->pe[1] = o->pe[2] = 0.0f;
    o->ne[0] = o->ne[1] = o->ne[2] = 0.0f;
    o->rgb = 0u;
    o->rgb2 = 0u;
    if (!jr_vertex(r, v, o->xy, &o->inv, o->st, o->pe, o->ne, &o->ndc_z)) {
        return 0;
    }
    jr_clip_distances(r->proj, o);
    vc = jr_vertex_colour(r, v);
    alpha = (r->material && !r->vcolor ? r->dif : vc) & 0xFF000000u;
    if (r->lit) {
        jr_lit(r, o->pe, o->ne, vc, col);
        /*
         * Two-sided lighting: a back-facing polygon is lit by the same lights
         * with its normal reversed (JSR 184, PolygonMode.TWO_SIDED_LIGHTING).
         * Which side a triangle shows is only known after projection, so both
         * colours are computed here and sw_tri() selects between them.
         */
        if (r->twosided) {
            float col2[3], back[3];

            back[0] = -o->ne[0];
            back[1] = -o->ne[1];
            back[2] = -o->ne[2];
            jr_lit(r, o->pe, back, vc, col2);
            o->rgb2 = alpha | ((nj_u4)(col2[0] + 0.5f) << 16) |
                      ((nj_u4)(col2[1] + 0.5f) << 8) |
                      (nj_u4)(col2[2] + 0.5f);
        }
    } else {
        /* Retain the historical RGB material selection independently of alpha. */
        argb = r->dif != 0xFFFFFFFFu ? r->dif : vc;
        o->rgb = alpha | (argb & 0x00FFFFFFu);
        o->rgb2 = alpha;
        return 1;
    }
    o->rgb = alpha | ((nj_u4)(col[0] + 0.5f) << 16) |
             ((nj_u4)(col[1] + 0.5f) << 8) |
             (nj_u4)(col[2] + 0.5f);
    o->rgb2 = (o->rgb2 & 0x00FFFFFFu) | alpha;
    return 1;
}

/*
 * A point on a clip plane.  Every attribute is linear in camera space, so
 * the cut vertex is a weighted sum of the two ends - and its screen position
 * comes from projecting the interpolated camera-space point, not from
 * interpolating two projected ones (which is not linear).
 */
static void jr_blend(m3g_jr *r, const jr_vtx *a, const jr_vtx *b, float t,
                     jr_vtx *o)
{
    float c0[3], c1[3];
    int i;
#if NJ_ENABLE_FSR2
    o->source_index = UINT32_MAX; /* camera-space clipping creates a new vertex */
#endif

    for (i = 0; i < 2; i++) {
        o->st[i] = a->st[i] + (b->st[i] - a->st[i]) * t;
    }
    for (i = 0; i < 3; i++) {
        o->pe[i] = a->pe[i] + (b->pe[i] - a->pe[i]) * t;
        o->ne[i] = a->ne[i] + (b->ne[i] - a->ne[i]) * t;
    }
    c0[0] = (float)((a->rgb >> 16) & 0xFFu);
    c0[1] = (float)((a->rgb >> 8) & 0xFFu);
    c0[2] = (float)(a->rgb & 0xFFu);
    c1[0] = (float)((b->rgb >> 16) & 0xFFu);
    c1[1] = (float)((b->rgb >> 8) & 0xFFu);
    c1[2] = (float)(b->rgb & 0xFFu);
    o->rgb = ((nj_u4)((float)(a->rgb >> 24) +
                  ((float)(b->rgb >> 24) - (float)(a->rgb >> 24)) * t + 0.5f) << 24) |
             ((nj_u4)(c0[0] + (c1[0] - c0[0]) * t + 0.5f) << 16) |
             ((nj_u4)(c0[1] + (c1[1] - c0[1]) * t + 0.5f) << 8) |
             (nj_u4)(c0[2] + (c1[2] - c0[2]) * t + 0.5f);
    if (r->twosided) {
        c0[0] = (float)((a->rgb2 >> 16) & 0xFFu);
        c0[1] = (float)((a->rgb2 >> 8) & 0xFFu);
        c0[2] = (float)(a->rgb2 & 0xFFu);
        c1[0] = (float)((b->rgb2 >> 16) & 0xFFu);
        c1[1] = (float)((b->rgb2 >> 8) & 0xFFu);
        c1[2] = (float)(b->rgb2 & 0xFFu);
        o->rgb2 = (o->rgb & 0xFF000000u) |
                  ((nj_u4)(c0[0] + (c1[0] - c0[0]) * t + 0.5f) << 16) |
                  ((nj_u4)(c0[1] + (c1[1] - c0[1]) * t + 0.5f) << 8) |
                  (nj_u4)(c0[2] + (c1[2] - c0[2]) * t + 0.5f);
    } else {
        o->rgb2 = 0u;
    }
    jr_clip_distances(r->proj, o);
    jr_project(r->proj, o->pe, r->hw, r->hh, o->xy, &o->inv, &o->ndc_z);
}

#if NJ_ENABLE_GFX_ACCEL
/* Capture after clipping and the existing per-triangle mip choice. Culling,
 * two-sided colour and depth offset are resolved here, so no private M3G/VM
 * state or graphics API type crosses the optional C interface. */
static void jr_collect_triangle(m3g_jr *r, const float xy[6], const float inv[3],
                                const double depth[3], const float st[6],
                                const nj_u4 rgb[3], const nj_u4 rgb2[3])
{
    m3g_triangle_collect *c = r->triangles;
    const m3g_sw *sw = &r->sw;
    float area = (xy[2] - xy[0]) * (xy[5] - xy[1]) -
                 (xy[4] - xy[0]) * (xy[3] - xy[1]);
    int cull = sw->cull ? sw->cull : M3G_SW_BACK;
    int wind = sw->winding ? sw->winding : M3G_SW_CCW;
    int back, k, textured = sw->tex != NULL && r->tpos != NULL;
    double bias = 0.0;
    nj_gfx_triangle_cmd *t;

    if (c->failed) return;
    /* These are also no-ops in sw_tri_band(), before it touches the target. */
    if (!isfinite(area) || area == 0.0f) return;
    for (k = 0; k < 3; ++k) {
        if (!isfinite(xy[k * 2]) || !isfinite(xy[k * 2 + 1]) ||
            !isfinite(depth[k]) || !isfinite(inv[k])) return;
    }
    back = wind == M3G_SW_CCW ? area > 0.0f : area < 0.0f;
    if ((cull == M3G_SW_BACK && back) || (cull == M3G_SW_FRONT && !back)) return;
    if (r->twosided && back) rgb = rgb2;
    if (sw->sprite || (textured && sw_texture_aliases_target(sw))) {
        c->failed = 1;
        return;
    }
    /* Match the software double window-Z slope/units calculation. Applying
     * the same bias to all three vertex depths leaves the affine plane intact.
     * Native coverage/interpolation still deliberately has its own rounding. */
    if (sw->dtest || sw->dwrite) {
        double ax = (double)xy[2] - xy[0], ay = (double)xy[3] - xy[1];
        double bx = (double)xy[4] - xy[0], by = (double)xy[5] - xy[1];
        double da = ax * by - bx * ay;
        double dz1 = depth[1] - depth[0], dz2 = depth[2] - depth[0];
        double dxz, dyz, slope;
        if (da == 0.0 || !isfinite(da)) return;
        dxz = (dz1 * by - dz2 * ay) / da;
        dyz = (ax * dz2 - bx * dz1) / da;
        slope = fabs(dxz) > fabs(dyz) ? fabs(dxz) : fabs(dyz);
        if (sw->depth_factor != 0.0f) bias = slope * sw->depth_factor;
        if (sw->depth_units != 0.0f) bias += (double)sw->depth_units / 16777215.0;
    }
    if (c->count == c->capacity) {
        nj_u4 capacity = c->capacity ? c->capacity * 2u : 128u;
        nj_gfx_triangle_cmd *more;
        if (capacity > NJ_GFX_TRIANGLES_MAX_COUNT) capacity = NJ_GFX_TRIANGLES_MAX_COUNT;
        if (capacity <= c->count ||
            (nj_u8)capacity * sizeof(*more) > UINT32_MAX ||
            (nj_u8)capacity * sizeof(*more) > SIZE_MAX) {
            c->failed = 1;
            return;
        }
        more = (nj_gfx_triangle_cmd *)nj_host_alloc(r->vm,
                         (nj_size)((nj_u8)capacity * sizeof(*more)));
        if (!more) {
            c->failed = 1;
            return;
        }
        if (c->count) memcpy(more, c->triangles, c->count * sizeof(*more));
        if (c->triangles) nj_host_free(r->vm, c->triangles);
        c->triangles = more;
        c->capacity = capacity;
    }
    t = &c->triangles[c->count++];
    for (k = 0; k < 3; ++k) {
        t->vertices[k].x = xy[k * 2];
        t->vertices[k].y = xy[k * 2 + 1];
        t->vertices[k].depth = depth[k] + bias;
        t->vertices[k].inv_w = inv[k];
        t->vertices[k].u = st[k * 2];
        t->vertices[k].v = st[k * 2 + 1];
        t->vertices[k].color = rgb[k];
    }
    t->texture = textured ? sw->tex : NULL;
    t->texture_width = textured ? sw->tex_w : 0;
    t->texture_height = textured ? sw->tex_h : 0;
    t->texture_bpp = textured ? sw->tex_bpp : 0;
    t->texture_no_alpha = textured && sw->tex_no_alpha;
    t->wrap_s = sw->wrap_s;
    t->wrap_t = sw->wrap_t;
    t->filter = sw->filt_image == NJ_GFX_FILTER_SHARP ? NJ_GFX_FILTER_SHARP :
                sw_filtered(sw->filt_image) ? 209 : 208;
    t->texture_function = sw->texfunc;
    t->blend = sw->blend;
    t->alpha_threshold = sw->athresh;
    t->alpha_write = sw->awrite != 0;
    t->depth_test = sw->dtest != 0;
    t->depth_write = sw->dwrite != 0;
    t->fog = sw->fog ? (sw->fog_mode == 81 ? 81 : 80) : 0;
    t->fog_color = sw->fog_colour;
    t->fog_near = sw->fog_near;
    t->fog_far = sw->fog_far;
    t->fog_density = sw->fog_density;
}
#endif

/* Immediate software and native collection consume the very same physical
 * edges, depth bias and texture level, including the optional four children. */
static void jr_hd_triangle(m3g_jr *r, const float xy[6], const float inv[3],
                           const double depth[3], const float st[6], int textured,
                           const nj_u4 rgb[3], const nj_u4 rgb2[3])
{
#if NJ_ENABLE_GFX_ACCEL
    if (r->triangles) {
        jr_collect_triangle(r, xy, inv, depth, st, rgb, rgb2);
        return;
    }
#endif
    sw_tri_band(&r->sw, xy, inv, depth, st, textured, rgb, rgb2, r->twosided, -1, -1);
}

/* Linear surface subdivision. Split each edge at its projected midpoint.
 * Attributes in the rasterizer's affine domain (Z/w, 1/w and Gouraud
 * colors) use their ordinary midpoint. UV is linear in object space, so
 * interpolate UV/w before dividing by the midpoint 1/w. */
static nj_u4 jr_hd_color_mid(nj_u4 a, nj_u4 b)
{
    return (a & b) + (((a ^ b) & 0xfefefefeu) >> 1);
}

static void jr_hd_raster(m3g_jr *r, const float xy[6], const float inv[3],
                         const double depth[3], const float st[6], int textured,
                         const nj_u4 rgb[3], const nj_u4 rgb2[3])
{
    float x[6][2], uv[6][2], iw[6];
    double z[6];
    nj_u4 colors[6], back[6];
    static const unsigned char order[4][3] = {{0,3,5},{3,1,4},{5,4,2},{3,4,5}};
    /* Coverage along interior edges of a blended face must be evaluated
     * once. Preserve a single primitive for those modes and for sprites. */
    int split = r->vm->render_quality.subdivide && !r->sw.sprite &&
                (r->sw.blend == 68 || (r->sw.blend == 64 &&
                 (!textured || r->sw.tex_no_alpha) &&
                 ((rgb[0] & rgb[1] & rgb[2]) >> 24) == 255u));
    if (!split || !(inv[0] > 0 && inv[1] > 0 && inv[2] > 0)) {
        jr_hd_triangle(r, xy, inv, depth, st, textured, rgb, rgb2);
        return;
    }
    for (int i=0; i<3; ++i) {
        int j = (i+1)%3;
        double a = inv[i], b = inv[j];
        iw[i] = inv[i]; iw[i+3] = (float)((a+b)*0.5);
        z[i] = depth[i]; z[i+3] = (depth[i]+depth[j])*0.5;
        colors[i] = rgb[i]; colors[i+3] = jr_hd_color_mid(rgb[i],rgb[j]);
        back[i] = rgb2[i]; back[i+3] = jr_hd_color_mid(rgb2[i],rgb2[j]);
        for (int k=0; k<2; ++k) {
            x[i][k] = xy[2*i+k];
            x[i+3][k] = (float)(((double)xy[2*i+k]+xy[2*j+k])*0.5);
            uv[i][k] = st[2*i+k];
            uv[i+3][k] = (float)((a*st[2*i+k]+b*st[2*j+k])/(a+b));
        }
    }
    for (int face=0; face<4; ++face) {
        float fx[6], fst[6], fi[3];
        nj_u4 fc[3], fb[3];
        double fz[3];
        for (int k=0; k<3; ++k) {
            int i = order[face][k];
            memcpy(fx+k*2,x[i],sizeof(x[i])); memcpy(fst+k*2,uv[i],sizeof(uv[i]));
            fi[k]=iw[i]; fz[k]=z[i]; fc[k]=colors[i]; fb[k]=back[i];
        }
        jr_hd_triangle(r, fx, fi, fz, fst, textured, fc, fb);
    }
}

#if NJ_ENABLE_FSR2
#include "temporal.inc"
#endif

/* Bound the perspective-correct texel footprint over this physical face.
 * For UV = (UV*q)/q, the derivative numerator d(UV*q) - UV*dq is affine
 * in UV; its norm is bounded by the largest vertex value. Divide by the
 * smallest q. A receding or edge-on face keeps its game's image filter. */
static int jr_hd_magnified(const m3g_sw *sw, const float xy[6], const float st[6],
                           const float q[3])
{
    double ax = xy[2]-xy[0], ay = xy[3]-xy[1], bx = xy[4]-xy[0], by = xy[5]-xy[1];
    double det = (ax*by-bx*ay) * fmin(q[0], fmin(q[1],q[2]));
    int w = sw->mips ? sw->mip_w : sw->tex_w;
    int h = sw->mips ? sw->mip_h : sw->tex_h;
    for (int i=0; i<3; ++i) {
        double u[3], v[3];
        for (int j=0; j<3; ++j) {
            u[j] = ((double)st[2*j]-st[2*i]) * q[j] * (w>1 ? w : 0);
            v[j] = ((double)st[2*j+1]-st[2*i+1]) * q[j] * (h>1 ? h : 0);
        }
        double ux = (u[1]-u[0])*by - (u[2]-u[0])*ay;
        double vx = (v[1]-v[0])*by - (v[2]-v[0])*ay;
        double uy = (u[2]-u[0])*ax - (u[1]-u[0])*bx;
        double vy = (v[2]-v[0])*ax - (v[1]-v[0])*bx;
        if (!(ux*ux+vx*vx < det*det && uy*uy+vy*vy < det*det)) return 0;
    }
    return 1;
}

static void jr_emit(m3g_jr *r, const jr_vtx *v0, const jr_vtx *v1,
                    const jr_vtx *v2)
{
    m3g_command local;
    m3g_batch *batch = r->batch;
    m3g_command *cmd = batch ? &batch->commands[batch->count] : &local;
    float *xy = cmd->xy, *st = cmd->st, *inv = cmd->inv;
    double *depth = cmd->depth;
    nj_u4 *rgb = cmd->rgb, *rgb2 = cmd->rgb2;

    xy[0] = v0->xy[0]; xy[1] = v0->xy[1];
    xy[2] = v1->xy[0]; xy[3] = v1->xy[1];
    xy[4] = v2->xy[0]; xy[5] = v2->xy[1];
    if (batch) {
        /* Cull before the software-double viewport transform. The
         * accelerator collector and the HD pass have their own rules. */
        float area = (xy[2]-xy[0])*(xy[5]-xy[1]) - (xy[4]-xy[0])*(xy[3]-xy[1]);
        int back = (!r->sw.winding || r->sw.winding == M3G_SW_CCW) ? area > 0 : area < 0;
        if (!isfinite(area) || area == 0.0f ||
            ((!r->sw.cull || r->sw.cull == M3G_SW_BACK) && back) ||
            (r->sw.cull == M3G_SW_FRONT && !back)) return;
        float left = (float)r->sw.vx - 1.0f, top = (float)r->sw.vy - 1.0f;
        float right = (float)(r->sw.vx + r->sw.vw), bottom = (float)(r->sw.vy + r->sw.vh);
        if ((xy[0] <= left && xy[2] <= left && xy[4] <= left) ||
            (xy[0] >= right && xy[2] >= right && xy[4] >= right) ||
            (xy[1] <= top && xy[3] <= top && xy[5] <= top) ||
            (xy[1] >= bottom && xy[3] >= bottom && xy[5] >= bottom)) return;
    }
    st[0] = v0->st[0]; st[1] = v0->st[1];
    st[2] = v1->st[0]; st[3] = v1->st[1];
    st[4] = v2->st[0]; st[5] = v2->st[1];
    inv[0] = v0->inv; inv[1] = v1->inv; inv[2] = v2->inv;
    if (r->sw.depth_near == 0.0f && r->sw.depth_far == 1.0f) {
        depth[0] = 0.5 * ((double)v0->ndc_z + 1.0);
        depth[1] = 0.5 * ((double)v1->ndc_z + 1.0);
        depth[2] = 0.5 * ((double)v2->ndc_z + 1.0);
    } else {
        double near = r->sw.depth_near;
        double span = (double)r->sw.depth_far - near;
        depth[0] = near + 0.5 * ((double)v0->ndc_z + 1.0) * span;
        depth[1] = near + 0.5 * ((double)v1->ndc_z + 1.0) * span;
        depth[2] = near + 0.5 * ((double)v2->ndc_z + 1.0) * span;
    }
    rgb[0] = v0->rgb; rgb[1] = v1->rgb; rgb[2] = v2->rgb;
    rgb2[0] = v0->rgb2; rgb2[1] = v1->rgb2; rgb2[2] = v2->rgb2;
    if (batch) {
        if (++batch->count == M3G_BATCH_SIZE)
            r->drawn += sw_batch_flush(r->vm, batch);
        return;
    }
    if (r->sw.surf) {
        /* How many texels does one pixel cover?  The triangle's screen area
           and its area in texture space answer that, and the answer picks the
           level: 0 for a magnified texture, higher for a receding one, which
           is what stops the far field from sparkling.  Per triangle, not per
           fragment: a triangle small enough to alias is a triangle whose
           pixels all want the same level, and this rasteriser has no room for
           a derivative per pixel. */
        /* levelFilter decides whether a mip level may be chosen at all:
           208 (FILTER_BASE_LEVEL, the class default, and also the zero an
           unfiltered field still holds) always samples level 0, while 209 and
           210 ask for the nearest or interpolated level.  imageFilter is
           independent of it and only says how the texels inside the chosen
           level are filtered.  Games that ask for BASE_LEVEL mean it: the
           per-tile atlas UVs would otherwise pick a level whose box filter
           mixes neighbouring atlas tiles together. */
        if (r->sw.mips && r->tpos != NULL && r->sw.mip_n > 1 &&
            (r->sw.filt_level == 209 || r->sw.filt_level == 210)) {
            float sa = (xy[2] - xy[0]) * (xy[5] - xy[1]) -
                       (xy[4] - xy[0]) * (xy[3] - xy[1]);
            float ta = (st[2] - st[0]) * (st[5] - st[1]) -
                       (st[4] - st[0]) * (st[3] - st[1]);
            float ratio;
            int lv, lw, lh;
            const nj_u1 *p;

            if (sa < 0.0f) { sa = -sa; }
            if (ta < 0.0f) { ta = -ta; }
            sa *= 0.5f;
            if (r->hd_scale) sa *= (float)(r->hd_scale * r->hd_scale);
            ta *= 0.5f * (float)(r->sw.mip_w * r->sw.mip_h);
            ratio = ta / (sa > 0.25f ? sa : 0.25f);
            lv = 0;
            while (ratio > 4.0f && lv < r->sw.mip_n - 1) {
                ratio *= 0.25f;    /* one level is half the size each way */
                lv++;
            }
            p = m3g_mip_level(r->sw.tex_base, r->sw.mips,
                              r->sw.mip_w, r->sw.mip_h, lv, &lw, &lh);
            if (p) {
                r->sw.tex = p;
                r->sw.tex_w = lw;
                r->sw.tex_h = lh;
                r->sw.tex_bpp = 4;   /* the chain is RGBA at every level */
            }
        }
#if NJ_ENABLE_GFX_ACCEL
        if (r->triangles && !r->hd_scale) {
            jr_collect_triangle(r, xy, inv, depth, st, rgb, rgb2);
            return; /* Including failed collection: never write part of a batch. */
        }
#endif
        if (r->hd_scale) {
#if NJ_ENABLE_FSR2
            if (r->hd_temporal)
                m3g_temporal_triangle(r, v0, v1, v2, xy, inv, depth, st, rgb, rgb2);
#endif
            for (int i = 0; i < 6; ++i) xy[i] *= (float)r->hd_scale;
            int textured = r->sw.tex && (r->tpos || r->sw.sprite);
            int game_filter = r->sw.filt_image;
            if (textured && r->hd_pixel_art && jr_hd_magnified(&r->sw, xy, st, inv))
                r->sw.filt_image = NJ_GFX_FILTER_SHARP;
            jr_hd_raster(r, xy, inv, depth, st, textured, rgb, rgb2);
            r->sw.filt_image = game_filter;
            return;
        }
        /* The rasteriser writes the pixels: depth, texture, culling. */
        if (sw_tri(r->vm, &r->sw, xy, inv, depth, st,
                   r->sw.tex != NULL && (r->tpos != NULL || r->sw.sprite),
                   rgb, rgb2, r->twosided) != 0u) {
            r->drawn++;
        }
        return;
    }
    if (emit_to_java(&r->jt, xy, 0xFF000000u | v0->rgb) != 0u) {
        r->drawn++;
    }
}

/* The projection's depth half-spaces, in camera coordinates. Using the
 * actual z and w rows also handles parallel and caller-supplied projections. */
/* Clip before rasterisation: jr_project divides clip coordinates by w. Clipping a
 * convex polygon against one plane adds at most one vertex, so a triangle
 * needs at most four vertices after near and five after far. Both workspaces
 * are bounded stack arrays; jr_blend interpolates attributes and reprojects
 * every new camera-space intersection. */
static void jr_triangle_v(m3g_jr *r, const jr_vtx *v0, const jr_vtx *v1,
                          const jr_vtx *v2)
{
    jr_vtx poly[2][5], flat[3];
    int n = 3, plane, k;

    /* FLAT uses the original third vertex, even if clipping replaces it.
     * Keep the existing RGB shading unchanged; this fixes alpha only. */
    if (r->flat_alpha && (((v0->rgb ^ v2->rgb) | (v1->rgb ^ v2->rgb) |
                          (v0->rgb2 ^ v2->rgb) | (v1->rgb2 ^ v2->rgb) |
                          (v2->rgb2 ^ v2->rgb)) >> 24)) {
        nj_u4 a = v2->rgb & 0xFF000000u;

        flat[0] = *v0; flat[1] = *v1; flat[2] = *v2;
        for (k = 0; k < 3; k++) {
            flat[k].rgb = (flat[k].rgb & 0x00FFFFFFu) | a;
            flat[k].rgb2 = (flat[k].rgb2 & 0x00FFFFFFu) | a;
        }
        v0 = &flat[0]; v1 = &flat[1]; v2 = &flat[2];
    }

#if NJ_M3G_FAST_PATHS
    /* Most submitted triangles are already inside both depth planes. The
     * clipping passes would only copy these vertices, in this same order.
     * Keep the original comparisons (including points exactly on a plane)
     * and leave every crossing triangle to the general clipper below. */
    if (v0->clip[0] >= 0.0f &&
        v1->clip[0] >= 0.0f &&
        v2->clip[0] >= 0.0f &&
        v0->clip[1] >= 0.0f &&
        v1->clip[1] >= 0.0f &&
        v2->clip[1] >= 0.0f) {
        jr_emit(r, v0, v1, v2);
        return;
    }
#endif
    poly[0][0] = *v0; poly[0][1] = *v1; poly[0][2] = *v2;
    for (plane = 0; plane < 2; plane++) {
        const jr_vtx *src = poly[plane];
        jr_vtx *dst = poly[1 - plane];
        int count = 0;

        for (k = 0; k < n; k++) {
            int j = (k + 1) % n;
            float d0 = src[k].clip[plane];
            float d1 = src[j].clip[plane];
            int in0 = d0 >= 0.0f, in1 = d1 >= 0.0f;

            if (in0) {
                dst[count++] = src[k];
            }
            if (in0 != in1) {
                float t = d0 / (d0 - d1);

                if (t < 0.0f) { t = 0.0f; }
                if (t > 1.0f) { t = 1.0f; }
                jr_blend(r, &src[k], &src[j], t, &dst[count++]);
            }
        }
        n = count;
        if (n < 3) {
            return;
        }
    }
    for (k = 2; k < n; k++) {
        jr_emit(r, &poly[0][0], &poly[0][k - 1], &poly[0][k]);
    }
}

/* Post-transform reuse across strips and indexed triangle lists. The
 * cache is private to a single draw, so camera, poses, lights and attributes
 * are constant. Pin the first two results until the triangle is submitted,
 * even when all three indices map to the same slot. */
enum { JR_CACHE_COUNT = 16 };
typedef struct {
    nj_u4 valid;
    nj_u4 indices[JR_CACHE_COUNT];
    jr_vtx vertices[JR_CACHE_COUNT];
} jr_cache;

static inline const jr_vtx *jr_cached_vertex(m3g_jr *r, jr_cache *cache,
                                            nj_u4 index, nj_u4 *pinned)
{
    nj_u4 slot = index & (JR_CACHE_COUNT - 1u);
    while ((*pinned >> slot) & 1u) slot = (slot + 1u) & (JR_CACHE_COUNT - 1u);
    nj_u4 bit = (nj_u4)1u << slot;
    if (!(cache->valid & bit) || cache->indices[slot] != index) {
        cache->valid &= ~bit;
        if (!jr_fetch(r, index, &cache->vertices[slot])) return NULL;
        cache->indices[slot] = index;
        cache->valid |= bit;
    }
    *pinned |= bit;
    return &cache->vertices[slot];
}

static void jr_primitives(m3g_jr *r, jr_cache *cache, const nj_s4 *idx,
                          nj_s4 count, nj_s4 first, int strip)
{
    /* Arithmetic stays unsigned after validation. A malformed implicit
     * strip near INT_MAX must never wrap back to the start of the mesh. */
    if (first < 0 || count < 3) return;
    nj_u4 base = (nj_u4)first, n = (nj_u4)count;
    if (n > 0x80000000u - base) n = 0x80000000u - base;
    if (n < 3u) return;
    for (nj_u4 i = 0u; i <= n - 3u; i += strip ? 1u : 3u) {
        nj_u4 start = base + i;
        nj_u4 a = idx ? (nj_u4)idx[start] : start;
        nj_u4 b = idx ? (nj_u4)idx[start + 1u] : start + 1u;
        nj_u4 c = idx ? (nj_u4)idx[start + 2u] : start + 2u;
        if (a == b || b == c || a == c) continue;
        nj_u4 pinned = 0u;
        const jr_vtx *v0 = jr_cached_vertex(r, cache, a, &pinned);
        if (!v0) continue;
        const jr_vtx *v1 = jr_cached_vertex(r, cache, b, &pinned);
        if (!v1) continue;
        const jr_vtx *v2 = jr_cached_vertex(r, cache, c, &pinned);
        if (!v2) continue;
        if (strip && (i & 1u)) jr_triangle_v(r, v1, v0, v2);
        else jr_triangle_v(r, v0, v1, v2);
        /* Java fallback callbacks may change vertex data between triangles. */
        if (!r->sw.surf) cache->valid = 0u;
    }
}

/*
 * The frame half of a draw: target, viewport, surface, depth buffer, camera,
 * view and projection, and the light set.  A render(World) pass draws every
 * mesh of the scene through the same Graphics3D, so all of this is resolved
 * once per pass (jr_frame_resolve) instead of once per mesh (jr_setup).
 *
 * The cache is a local of the World draw loop (m3g_world_draw), never a file
 * static: every piece of mutable state belongs to the VM or to one call, which
 * is what tools/check_no_statics.sh enforces.  It cannot go stale because it
 * lives no longer than one m3g_world_draw() call, and no Java code runs inside
 * one, so nothing can change the Graphics3D underneath it.
 */
typedef struct m3g_frame {
    nj_vm *vm;
    nj_ref self, world;
    nj_ref g;
    int vb;                       /* mesh draw: an Image target gets Graphics */
    int vx, vy, vw, vh;
    m3g_sw sw;
    nj_surface scratch;
    float view[16], proj[16], pv[16];
    nj_ref lights, lmats;
    nj_s4 nlights;
    const nj_ref *slights;
    const float *slmats;
    nj_s4 snlights;
    nj_u4 lmode[NJ_M3G_LIGHTS];
    nj_u4 lcol[NJ_M3G_LIGHTS];
    float lint[NJ_M3G_LIGHTS];
    float latt[NJ_M3G_LIGHTS][3];
    float lspot_angle[NJ_M3G_LIGHTS];
    float lspot_exp[NJ_M3G_LIGHTS];
    int valid;                    /* 1 once the fields above are for the key */
} m3g_frame;

static int jr_frame_resolve(nj_vm *vm, nj_ref self, nj_ref vb, nj_ref world,
                            const nj_ref *slights, const float *slmats,
                            nj_s4 snlights, m3g_frame *f)
{
    nj_ref target, g, cam, arr;
    int world_cam = 0;
    const char *cn;
    float view[16], proj[16];

    f->valid = 0;
    /* The light override belongs to the pass, not to the draw: set it before
       anything reads it, so a previous pass's pointer can never be walked. */
    f->slights = slights;
    f->slmats = slmats;
    f->snlights = snlights;

    target = m3g_ref(vm, self, NJ_HF_M3G_G3D_TARGET);
    if (!target || !nj_heap_owns(vm, target)) {
        return 0;                            /* nothing bound, nothing drawn */
    }
    g = target;
    cn = nj_ref_class_name(g);
    if (!cn || strcmp(cn, "javax/microedition/lcdui/Graphics") != 0) {
        nj_value got;
        if (!cn || strcmp(cn, "javax/microedition/lcdui/Image") != 0) {
            return 0;                        /* neither a Graphics nor an Image */
        }
        if (vb) {
            got.r = 0;
            if (nj_call(vm, g, "javax/microedition/lcdui/Image", "getGraphics",
                        "()Ljavax/microedition/lcdui/Graphics;", NULL, &got) != NJ_OK
                || !got.r) {
                return 0;
            }
            g = got.r;
        } /* Sprites draw to the native surface without a Java Graphics. */
    }

    f->vm = vm;
    f->vx = (int)m3g_int(vm, self, NJ_HF_M3G_G3D_VX);
    f->vy = (int)m3g_int(vm, self, NJ_HF_M3G_G3D_VY);
    f->vw = (int)m3g_int(vm, self, NJ_HF_M3G_G3D_VW);
    f->vh = (int)m3g_int(vm, self, NJ_HF_M3G_G3D_VH);
    if (f->vw <= 0 || f->vh <= 0) {
        int tw = 0, th = 0;           /* no setViewport: the whole target */
        if (!vb && cn && strcmp(cn, "javax/microedition/lcdui/Image") == 0) {
            nj_surface scratch;
            nj_surface *surface = nj_midp_surface(vm, target, &scratch);
            if (!surface) { return 0; }
            tw = surface->width; th = surface->height;
        } else if (m3g_target_graphics(vm, g, &tw, &th) == 0) {
            return 0;
        }
        if (tw <= 0 || th <= 0) { return 0; }
        f->vx = f->vy = 0;
        f->vw = tw;
        f->vh = th;
    }

    /* The surface the pixels go into.  nj_midp_surface() answers the whole
       image, or the screen for a null target; the Java call stays the
       fallback for a target this cannot reach. */
    memset(&f->sw, 0, sizeof(f->sw));
    f->sw.depth_near = bits2f(m3g_int(vm, self, NJ_HF_M3G_G3D_DRNEAR));
    f->sw.depth_far = bits2f(m3g_int(vm, self, NJ_HF_M3G_G3D_DRFAR));
    {
        int x0, y0, x1, y1;
        nj_surface *s = m3g_target_surface(vm, target, &f->scratch);
        nj_s8 vx = (nj_s8)f->vx + m3g_int(vm, self, NJ_HF_M3G_G3D_BTX);
        nj_s8 vy = (nj_s8)f->vy + m3g_int(vm, self, NJ_HF_M3G_G3D_BTY);
        if (vx < (-2147483647 - 1) || vx > 2147483647 ||
            vy < (-2147483647 - 1) || vy > 2147483647) return 0;
        f->vx = (int)vx; f->vy = (int)vy;
        if (s) {
            /* An empty visible rectangle is a no-op, never a Java fallback. */
            if (!m3g_target_bounds(vm, self, s, &x0, &y0, &x1, &y1)) return 0;
            f->sw.surf = s;
            f->sw.vx = x0; f->sw.vy = y0;
            f->sw.vw = x1 - x0; f->sw.vh = y1 - y0;
            if (!sw_depth(vm, self, &f->sw)) return 0;
        }
    }
    memset(view, 0, sizeof(view));
    view[0] = view[5] = view[10] = view[15] = 1.0f;
    cam = m3g_ref(vm, self, NJ_HF_M3G_G3D_CAMERA);
    if (world && nj_ref_class_name(world) &&
        strcmp(nj_ref_class_name(world), NJ_C_WORLD) == 0) {
        /*
         * World.setActiveCamera() names the camera for render(World), and it
         * wins over one assigned with setCamera(): a title that has both (The
         * Run does) sets the camera node's transform every frame and renders
         * the World, and reading setCamera's older Transform instead left the
         * camera where the last menu put it.  The World's camera is placed by
         * its node chain, so setCamera's matrix must not be used for it.
         */
        nj_ref wc = m3g_ref(vm, world, NJ_HF_M3G_WORLD_CAM);
        if (wc) {
            cam = wc;
            world_cam = 1;
        }
    }

    arr = world_cam ? NULL
                    : m3g_ref(vm, self, NJ_HF_M3G_G3D_CAM_M);
    if ((!arr || nj_array_length(arr) < 16) && cam) {
        float cw[16];
        int gotw = 0;

        /*
         * No setCamera() Transform: the camera is a node in the scene, and
         * what places it is its matrix relative to the World - the chain from
         * the World down to it, because a chase camera is a child of the
         * group that carries the car.  The node's own matrix is the fallback
         * for a scene where the camera is not in the World's graph at all.
         */
        gotw = (world && cam_walk(vm, world, cam, cw, 0)) ? 1 : 0;
        if (gotw) {
            memcpy(view, cw, sizeof(view));
            mat_invert(view);
            arr = NULL;
        } else {
            arr = m3g_ref(vm, cam, NJ_HF_M3G_XABLE_M);
        }
    }
    if (arr && nj_array_length(arr) >= 16) {
        memcpy(view, nj_array_data(arr), sizeof(float) * 16u);
        /*
         * setCamera's Transform PLACES the camera in world space, so the
         * view matrix is its inverse: the stored matrix stays exactly what
         * the title set (getCamera hands it back), and the inverse is taken
         * here.  Using the transform itself as the view put the world in
         * front of a camera that was looking the other way.
         */
        mat_invert(view);
    }
    /* cam_proj_fill, not m3g_cam_projection: a Camera that never had its
       angles set is the JSR's default perspective (45 degrees, aspect 1,
       near 1, far 1000), and the viewport origin is added by the emitter
       rather than baked into the matrix. */
    if (!cam_proj_fill(vm, cam, proj)) {
        return 0;                            /* a camera this runtime cannot use */
    }
    /* All three matrices are Java ones, so they multiply with mat_mul() (the
       row-major product) and not with m3g_mat_mul(), whose convention is the
       file loader's: clip = P * V * M * v, and mv = V * M for the lights.
       P * V belongs to the frame; each draw completes the product with its
       own model matrix, which is why the cache stops there. */
    memcpy(f->proj, proj, sizeof(f->proj));
    memcpy(f->view, view, sizeof(f->view));
    mat_mul(proj, view, f->pv);
    f->lights = m3g_ref(vm, self, NJ_HF_M3G_G3D_LIGHTS);
    f->lmats = m3g_ref(vm, self, NJ_HF_M3G_G3D_LMATS);
    f->nlights = m3g_int(vm, self, NJ_HF_M3G_G3D_NLIGHTS);
    if (f->nlights < 0) { f->nlights = 0; }
    if (f->lights && f->nlights > (nj_s4)f->lights->length) {
        f->nlights = (nj_s4)f->lights->length;
    }
    if (!f->lights) { f->nlights = 0; }
    /*
     * render(World) is lit by the Light nodes that belong to that World, not
     * by whatever addLight() left on the Graphics3D and not by the lights of
     * the World drawn before it.  The walk in m3g_render_scene() hands that
     * set down here; the immediate-mode paths pass no override.
     */
    if (slights) {
        f->slights = slights;
        f->slmats = slmats;
        f->nlights = snlights;
    }
    /*
     * Read each light out of its Java object here, once, instead of inside
     * jr_lit(): that function runs per vertex per light, and the field lookups
     * and field reads dominated a profile of Doom 3.  Nothing between this
     * point and the last triangle can change a Light, because no Java code runs
     * while a native render does.
     */
    if (f->nlights > (nj_s4)NJ_M3G_LIGHTS) { f->nlights = (nj_s4)NJ_M3G_LIGHTS; }
    {
        nj_field *fm = nj_field_lookup(vm, NJ_C_LIGHT, "_nj_mode", "I", 0);
        nj_field *fi = nj_field_lookup(vm, NJ_C_LIGHT, "_nj_intensity", "F", 0);
        nj_field *fc = nj_field_lookup(vm, NJ_C_LIGHT, "_nj_color", "I", 0);
        nj_field *fa = nj_field_lookup(vm, NJ_C_LIGHT, "_nj_atten", "[F", 0);
        nj_field *fsa = nj_field_lookup(vm, NJ_C_LIGHT, "_nj_spotAngle", "F", 0);
        nj_field *fse = nj_field_lookup(vm, NJ_C_LIGHT, "_nj_spotExp", "F", 0);
        nj_s4 i;

        for (i = 0; i < f->nlights; i++) {
            nj_ref lt = f->slights ? f->slights[i]
                                  : nj_array_get_ref(f->lights, (nj_u4)i);

            f->lmode[i] = 0u;
            f->lcol[i] = 0xFFFFFFFFu;
            f->lint[i] = 1.0f;
            f->latt[i][0] = 1.0f; f->latt[i][1] = 0.0f; f->latt[i][2] = 0.0f;
            f->lspot_angle[i] = 45.0f;
            f->lspot_exp[i] = 0.0f;
            if (!lt || !fm || !fi || !fc) { continue; }
            f->lmode[i] = (nj_u4)nj_iget(vm, lt, fm);
            f->lcol[i] = (nj_u4)nj_iget(vm, lt, fc);
            f->lint[i] = bits2f(nj_iget(vm, lt, fi));
            if (fa) {
                nj_ref a = nj_rget(vm, lt, fa);

                if (a && nj_array_length(a) >= 3) {
                    const float *pp = (const float *)nj_array_data(a);

                    f->latt[i][0] = pp[0];
                    f->latt[i][1] = pp[1];
                    f->latt[i][2] = pp[2];
                }
            }
            if (!(f->latt[i][0] > 0.0f) && f->latt[i][1] == 0.0f &&
                f->latt[i][2] == 0.0f) {
                f->latt[i][0] = 1.0f;      /* the JSR default attenuation */
            }
            if (fsa) { f->lspot_angle[i] = bits2f(nj_iget(vm, lt, fsa)); }
            if (fse) { f->lspot_exp[i] = bits2f(nj_iget(vm, lt, fse)); }
        }
    }
    f->self = self;
    f->world = world;
    f->vb = (vb != 0);
    f->g = g;
    f->valid = 1;
    return 1;
}

/*
 * The draw reaches a vertex attribute through (first + vertex) * components.
 * set_values() validates that range for a VertexArray built through the Java
 * API, but one the file loader builds keeps its first/count/numVerts words
 * from the container.  A corrupt or unexpected record used to make the
 * texcoord fetch read from an address the stored first index spelled out -
 * the stranded2 dinosaur scene crashed exactly there - so a draw only accepts
 * an attribute whose whole range fits its data array, the same way the
 * sampler below checks that an Image2D's pixels cover the image.  A file
 * reference can also name an object that is not a VertexArray at all, which
 * is refused first for the reason the VertexBuffer check above gives.
 */
static int jr_attr_is_varr(nj_ref o)
{
    const char *cn = o ? nj_ref_class_name(o) : NULL;

    return cn != NULL && strcmp(cn, NJ_C_VARR) == 0;
}

static int jr_attr_fits(nj_ref data, nj_s4 first, nj_s4 nverts, nj_s4 comp)
{
    nj_u8 need;

    if (!data || first < 0 || nverts < 0 || comp < 1 || comp > 4) {
        return 0;
    }
    /* nj_size is 32 bits, and a corrupt first may be near Integer.MAX_VALUE:
       the range has to be measured in 64 bits or the product wraps and a wild
       attribute passes for one that fits. */
    need = ((nj_u8)(nj_u4)first + (nj_u8)(nj_u4)nverts) * (nj_u8)(nj_u4)comp;
    return need <= (nj_u8)nj_array_length(data);
}

/*
 * Everything the software pipeline needs, gathered from the Graphics3D (the
 * target, the viewport, the camera and the lights), the VertexBuffer, the
 * index buffer, the Appearance and the model matrix.  The World path and the
 * immediate render(VertexBuffer, IndexBuffer, Appearance, Transform, int)
 * path differ only in where those come from, so both build this same state
 * and then hand the triangles to jr_draw().  The Graphics3D half - target,
 * frame, matrices and lights - comes from the per-pass cache above, so only
 * the mesh half is read here.
 *
 * A 1 means the state is complete and the caller may draw.  A 0 means the
 * scene cannot be drawn at all - no target, no camera, no positions - which
 * the JSR answers with a render that draws nothing rather than an exception.
 */
static int jr_setup(nj_vm *vm, nj_ref self, nj_ref vb, nj_ref ib, nj_ref app,
                    nj_ref world, const nj_ref *slights, const float *slmats,
                    nj_s4 snlights, const float *model_in, m3g_frame *fc,
                    m3g_jr *out)
{
    nj_ref d, arr, mat = 0;
    const char *cn;
    nj_s4 nverts, icount = 0, ifirst = 0, ilimit = 0;
    const nj_s4 *idx = NULL, *lens = NULL;
    nj_s4 nstrip = 0;
    float model[16];
    m3g_frame local, *f;
    m3g_jr r;
    nj_s4 i;

    memset(&r, 0, sizeof(r));
    /*
     * A Mesh loaded from a file names its vertex buffer with a raw reference,
     * and the loader stores whatever that reference resolves to.  Nothing
     * requires it to be a VertexBuffer, so reading VertexBuffer fields out of
     * a Camera (or any other object) turned one of that object's fields into
     * an array reference: UBSan reported "member access within misaligned
     * address 0x000000050001 for type 'struct nj_object'" in nj_array_data,
     * reached from the _nj_positions read below.  JSR 184 answers a scene it
     * cannot draw with a render that draws nothing, so a mesh whose buffer is
     * not a VertexBuffer is refused before any field is read.
     */
    if (vb) {
        const char *vcn = nj_ref_class_name(vb);
        if (!vcn || strcmp(vcn, NJ_C_VBUF) != 0) {
            return 0;
        }
    }
    /*
     * Everything that belongs to the Graphics3D rather than to this mesh is
     * resolved once per render pass and copied here.  The two matrices that
     * depend on the draw (clip = P * V * M, mv = V * M) are still completed
     * with this mesh's model matrix, in the same order and with the same
     * mat_mul() the uncached code used, so the result is bit-for-bit what it
     * always was.
     */
    if (!fc) {
        local.valid = 0;
        fc = &local;
    }
    if (!fc->valid || fc->self != self || fc->world != world ||
        fc->vb != (vb != 0) || fc->slights != slights ||
        fc->slmats != slmats || fc->snlights != snlights) {
        if (!jr_frame_resolve(vm, self, vb, world, slights, slmats, snlights,
                              fc)) {
            return 0;
        }
    }
    f = fc;
    r.vm = f->vm;
    r.hd_self = self;
#if NJ_ENABLE_FSR2
    r.hd_vb = vb; r.hd_ib = ib;
#endif
    r.vx = f->vx; r.vy = f->vy; r.vw = f->vw; r.vh = f->vh;
    r.hw = 0.5f * (float)r.vw;
    r.hh = 0.5f * (float)r.vh;
    r.sw = f->sw;
    if (f->sw.surf == &f->scratch) {
        r.scratch = f->scratch;
        r.sw.surf = &r.scratch;
    }
    memcpy(r.proj, f->proj, sizeof(r.proj));
    memcpy(r.view, f->view, sizeof(r.view));
    memset(model, 0, sizeof(model));
    model[0] = model[5] = model[10] = model[15] = 1.0f;
    if (model_in) {
        memcpy(model, model_in, sizeof(float) * 16u);
    }
    mat_mul(f->pv, model, r.mvp);
    mat_mul(f->view, model, r.mv);
    r.lights = f->lights;
    r.lmats = f->lmats;
    r.nlights = f->nlights;
    r.slights = f->slights;
    r.slmats = f->slmats;
    for (i = 0; i < f->nlights; i++) {
        r.lmode[i] = f->lmode[i];
        r.lcol[i] = f->lcol[i];
        r.lint[i] = f->lint[i];
        r.latt[i][0] = f->latt[i][0];
        r.latt[i][1] = f->latt[i][1];
        r.latt[i][2] = f->latt[i][2];
        r.lspot_angle[i] = f->lspot_angle[i];
        r.lspot_exp[i] = f->lspot_exp[i];
    }

    /* The vertex buffer's positions.  setPositions(vb, scale, bias) stores the
       scalar in _nj_bias and the per-component bias in _nj_scale. */
    if (vb) {
        d = m3g_ref(vm, vb, NJ_HF_M3G_VBUF_POSITIONS);
        if (!d || !jr_attr_is_varr(d)) {
            return 0;
        }
        arr = m3g_ref(vm, d, NJ_HF_M3G_VARR_DATA);
        if (!arr) {
            return 0;
        }
        r.pos    = (const nj_s2 *)nj_array_data(arr);
        r.pcomp  = m3g_int(vm, d, NJ_HF_M3G_VARR_NUMCOMP);
        r.pfirst = m3g_int(vm, d, NJ_HF_M3G_VARR_FIRST);
        r.ptype  = m3g_int(vm, d, NJ_HF_M3G_VARR_CTYPE);
        r.pcount = m3g_int(vm, d, NJ_HF_M3G_VARR_COUNT);
        nverts   = m3g_int(vm, d, NJ_HF_M3G_VARR_NUMVERTS);
        if (!r.pos || r.pcomp < 2 || nverts <= 0 ||
            !jr_attr_fits(arr, r.pfirst, nverts, r.pcomp)) {
            return 0;
        }
        if (r.pcount <= 0 || r.pcount > nverts) { r.pcount = nverts; }
        r.pfac = bits2f(m3g_int(vm, vb, NJ_HF_M3G_VBUF_BIAS));
        if (!(r.pfac > 0.0f) && !(r.pfac < 0.0f)) { r.pfac = 1.0f; }
        {
            nj_ref b = m3g_ref(vm, vb, NJ_HF_M3G_VBUF_SCALE);
            nj_u4 k;
            for (k = 0u; k < 4u; k++) { r.pbias[k] = 0.0f; }
            if (b && nj_array_length(b) >= 3) {
                memcpy(r.pbias, nj_array_data(b), sizeof(float) * 3u);
            }
        }


        /* Colours, and the material that overrides them. */
        r.col = NULL;
        r.ccomp = r.cfirst = r.ccount = 0;
        d = m3g_ref(vm, vb, NJ_HF_M3G_VBUF_COLORS);
        if (d && jr_attr_is_varr(d)) {
            nj_ref cd = m3g_ref(vm, d, NJ_HF_M3G_VARR_DATA);
            nj_s4 ccomp = m3g_int(vm, d, NJ_HF_M3G_VARR_NUMCOMP);
            nj_s4 cfirst = m3g_int(vm, d, NJ_HF_M3G_VARR_FIRST);
            nj_s4 ccount = m3g_int(vm, d, NJ_HF_M3G_VARR_NUMVERTS);

            if (cd && jr_attr_fits(cd, cfirst, ccount, ccomp)) {
                r.col    = (const nj_s2 *)nj_array_data(cd);
                r.ccomp  = ccomp;
                r.cfirst = cfirst;
                r.ccount = ccount;
            }
        }
        r.default_colour = (nj_u4)m3g_int(vm, vb, NJ_HF_M3G_VBUF_DEFCOLOR);
        r.dif = 0xFFFFFFFFu;
        mat = app ? m3g_ref(vm, app, NJ_HF_M3G_APPEAR_MAT) : 0;
        r.material = mat != NULL;
        if (mat) {
            r.dif = (nj_u4)m3g_int(vm, mat, NJ_HF_M3G_MAT_C_DIF);
        }
        /*
         * The rest of the material and the lights.  A surface is lit when the
         * appearance carries a Material and the buffer carries normals - that is
         * the JSR's own condition, and it is why an unlit buffer keeps its own
         * colours.  Nothing here reads the light list unless lighting is on.
         */
        r.emi = r.amb = r.spc = 0u;
        r.shin = 0.0f;
        r.vcolor = 0;
        if (mat) {
            r.emi = (nj_u4)m3g_int(vm, mat, NJ_HF_M3G_MAT_C_EMI);
            r.amb = (nj_u4)m3g_int(vm, mat, NJ_HF_M3G_MAT_C_AMB);
            r.spc = (nj_u4)m3g_int(vm, mat, NJ_HF_M3G_MAT_C_SPEC);
            r.shin = bits2f(m3g_int(vm, mat, NJ_HF_M3G_MAT_SHININESS));
            r.vcolor = (int)m3g_int(vm, mat, NJ_HF_M3G_MAT_VCOLOR);
        }
        r.nrm = NULL;
        r.ncomp = r.nfirst = r.ncount = r.ntype = 0;
        d = m3g_ref(vm, vb, NJ_HF_M3G_VBUF_NORMALS);
        if (d && jr_attr_is_varr(d)) {
            nj_ref nd = m3g_ref(vm, d, NJ_HF_M3G_VARR_DATA);
            nj_s4 ncomp = m3g_int(vm, d, NJ_HF_M3G_VARR_NUMCOMP);
            nj_s4 nfirst = m3g_int(vm, d, NJ_HF_M3G_VARR_FIRST);
            nj_s4 ncount = m3g_int(vm, d, NJ_HF_M3G_VARR_NUMVERTS);

            if (nd && jr_attr_fits(nd, nfirst, ncount, ncomp)) {
                r.nrm    = (const nj_s2 *)nj_array_data(nd);
                r.ncomp  = ncomp;
                r.nfirst = nfirst;
                r.ncount = ncount;
                r.ntype  = m3g_int(vm, d, NJ_HF_M3G_VARR_CTYPE);
            }
        }
    } /* Mesh vertex and material state; sprites supply their own vertices. */
    /*
     * Lighting uses the Material, normals and collected lights. Without
     * normals or lights this renderer keeps the surface's unlit colours.
     * World rendering collects Light nodes separately from addLight calls.
     */
    r.lit = (mat != 0 && r.nrm != NULL && r.ncomp >= 3 && r.nlights > 0);
    r.fog = 0;
    if (app) {
        nj_ref fog = m3g_ref(vm, app, NJ_HF_M3G_APPEAR_FOG);

        if (fog) {
            r.fog = 1;
            r.fog_mode = (int)m3g_int(vm, fog, NJ_HF_M3G_FOG_MODE);
            r.fog_colour = (nj_u4)m3g_int(vm, fog, NJ_HF_M3G_FOG_COLOR) & 0x00FFFFFFu;
            r.fog_density = bits2f(m3g_int(vm, fog, NJ_HF_M3G_FOG_DENSITY));
            r.fog_near = bits2f(m3g_int(vm, fog, NJ_HF_M3G_FOG_NEAR));
            r.fog_far = bits2f(m3g_int(vm, fog, NJ_HF_M3G_FOG_FAR));
        }
    }
    r.sw.fog = r.fog;
    r.sw.fog_mode = r.fog_mode;
    r.sw.fog_colour = r.fog_colour;
    r.sw.fog_near = r.fog_near;
    r.sw.fog_far = r.fog_far;
    r.sw.fog_density = r.fog_density;
    r.sw.fog_inv_span = (r.fog_far > r.fog_near)
        ? 1.0f / (r.fog_far - r.fog_near) : 0.0f;
    r.sw.fog_inv_near = (r.fog_near > 0.0f) ? 1.0f / r.fog_near : 0.0f;
    r.sw.fog_inv_far = (r.fog_far > 0.0f) ? 1.0f / r.fog_far : 0.0f;

    /* Texture unit 0 and the polygon mode: a textured title says so in the
       Appearance, and the PolygonMode is where culling and winding live
       (the JSR defaults are CULL_BACK and CCW). */
    r.sw.cull = 0;
    r.sw.winding = 0;
    r.twosided = 0;
    /* The JSR defaults when the appearance carries no CompositingMode:
       ALPHA blending with no alpha test, and the alpha channel written. */
    r.sw.texfunc = 227;
    r.sw.blend = 64;
    r.sw.athresh = 0;
    r.sw.awrite = 1;
    r.sw.dtest = 1;
    r.sw.dwrite = 1;
    if (app) {
        nj_ref pm = m3g_ref(vm, app, NJ_HF_M3G_APPEAR_PM);

        if (vb && pm) {
            r.flat_alpha = m3g_int(vm, pm, NJ_HF_M3G_POLY_SHADING) == 164;
            r.sw.cull = (int)m3g_int(vm, pm, NJ_HF_M3G_POLY_CULLING);
            r.sw.winding = (int)m3g_int(vm, pm, NJ_HF_M3G_POLY_WINDING);
            r.twosided = m3g_int(vm, pm, NJ_HF_M3G_POLY_TWOSIDED) ? 1 : 0;
        }
        {
            nj_ref cm = m3g_ref(vm, app, NJ_HF_M3G_APPEAR_CM);

            if (cm) {
                r.sw.depth_factor = bits2f(m3g_int(vm, cm, NJ_HF_M3G_COMP_DOFACT));
                r.sw.depth_units = bits2f(m3g_int(vm, cm, NJ_HF_M3G_COMP_DOUNITS));
                r.sw.dtest = (int)m3g_int(vm, cm, NJ_HF_M3G_COMP_DTEST);
                r.sw.dwrite = (int)m3g_int(vm, cm, NJ_HF_M3G_COMP_DWRITE);
                r.sw.blend = (int)m3g_int(vm, cm, NJ_HF_M3G_COMP_BLEND);
                r.sw.awrite = (int)m3g_int(vm, cm, NJ_HF_M3G_COMP_AWRITE);
                r.sw.athresh = (int)(bits2f(m3g_int(vm, cm, NJ_HF_M3G_COMP_ATHRESH))
                                     * 255.0f + 0.5f);
                if (r.sw.athresh < 0) { r.sw.athresh = 0; }
                if (r.sw.athresh > 255) { r.sw.athresh = 255; }
            }
        }
        {
            nj_ref tex = m3g_ref(vm, app, NJ_HF_M3G_APPEAR_TEX0);
            if (vb && tex) {
                nj_ref im2 = m3g_ref(vm, tex, NJ_HF_M3G_TEX2D_IMG);
                r.tmat = mat_of(vm, tex, NJ_C_XABLE, "_nj_m");
                r.sw.wrap_s = (int)m3g_int(vm, tex, NJ_HF_M3G_TEX2D_WRAPS);
                r.sw.wrap_t = (int)m3g_int(vm, tex, NJ_HF_M3G_TEX2D_WRAPT);
                r.sw.texfunc = (int)m3g_int(vm, tex, NJ_HF_M3G_TEX2D_BLEND);
                r.sw.filt_image = (int)m3g_int(vm, tex, NJ_HF_M3G_TEX2D_FILTIMAGE);
                r.sw.filt_level = (int)m3g_int(vm, tex, NJ_HF_M3G_TEX2D_FILTLEVEL);
                if (im2) {
                    nj_ref px;
                    nj_ref mipref;
                    nj_s4 fmt = m3g_image_format(vm, im2);

                    r.sw.tex_no_alpha = fmt == 97 || fmt == 99;

                    r.sw.tex_w = (int)m3g_int(vm, im2, NJ_HF_M3G_IMAGE2D_W);
                    r.sw.tex_h = (int)m3g_int(vm, im2, NJ_HF_M3G_IMAGE2D_H);
                    /*
                     * ALPHA, LUMINANCE and LUMINANCE_ALPHA are legal texture
                     * formats; they arrive widened to RGBA through the cached
                     * conversion.  The RGB and RGBA images are sampled in
                     * place, as before.
                     */
                    if (fmt >= 96 && fmt <= 98) {
                        px = m3g_image_rgba(vm, im2);
                        if (px) {
                            fmt = 100;
                        }
                    } else {
                        px = m3g_ref(vm, im2, NJ_HF_M3G_IMAGE2D_PIXELS);
                    }
                    if (px && r.sw.tex_w > 0 && r.sw.tex_h > 0 &&
                        (fmt == 99 || fmt == 100) &&
                        /* The sampler addresses w*h texels of bpp bytes with
                           no per-texel length check, so the pixel array must
                           actually cover the image.  A file-loaded Image2D's
                           fields can disagree (the constructors validate the
                           Java path), and this is the one place that turns
                           such an image into a pointer. */
                        (nj_u8)nj_array_length(px) >=
                            (nj_u8)(nj_u4)r.sw.tex_w *
                            (nj_u8)(nj_u4)r.sw.tex_h *
                            (nj_u8)((fmt == 100) ? 4u : 3u)) {
                        r.sw.tex = (const nj_u1 *)nj_array_data(px);
                        r.sw.tex_bpp = (fmt == 100) ? 4 : 3;
                        /* Smaller RGBA levels share the original pixels as
                           their level 0. Keep that pointer across LOD changes. */
                        mipref = m3g_image_mips(vm, im2);
                        if (mipref) {
                            r.sw.tex_base = r.sw.tex;
                            r.sw.mips = (const nj_u1 *)nj_array_data(mipref);
                            r.sw.mip_w = r.sw.tex_w;
                            r.sw.mip_h = r.sw.tex_h;
                            r.sw.mip_n = m3g_mip_count(r.sw.tex_w, r.sw.tex_h);
                        }
                    }
                }
            }
        }
    }

    /* Texture coordinates, unit 0.  The JSR's per-unit scale and bias are
       not applied yet; the arrays titles ship already carry the mapping. */
    r.tpos = NULL;
    r.tcomp = r.tfirst = r.tcount = r.ttype = 0;
    r.tscale = 1.0f;
    r.tbias[0] = r.tbias[1] = r.tbias[2] = 0.0f;
    if (vb) {
        d = m3g_ref(vm, vb, NJ_HF_M3G_VBUF_TEX0);
        if (d && jr_attr_is_varr(d)) {
            nj_ref td = m3g_ref(vm, d, NJ_HF_M3G_VARR_DATA);
            nj_s4 tcomp = m3g_int(vm, d, NJ_HF_M3G_VARR_NUMCOMP);
            nj_s4 tfirst = m3g_int(vm, d, NJ_HF_M3G_VARR_FIRST);
            nj_s4 tcount = m3g_int(vm, d, NJ_HF_M3G_VARR_NUMVERTS);

            if (td && jr_attr_fits(td, tfirst, tcount, tcomp)) {
                r.tpos   = (const nj_s2 *)nj_array_data(td);
                r.tcomp  = tcomp;
                r.tfirst = tfirst;
                r.tcount = tcount;
                r.ttype  = m3g_int(vm, d, NJ_HF_M3G_VARR_CTYPE);
            }
        }
        /*
         * The buffer's own texture-coordinate transform.  A loaded VertexBuffer
         * carries a scale and a three-float bias per texture unit, and they are
         * not optional decoration: a rally car's skin is placed by them, so a
         * sampler that reads the raw coordinates draws the right shape with the
         * wrong piece of the texture on it.  Defaults (1, 0) leave a buffer built
         * through the API, which has none, exactly as it was.
         */
        {
            nj_ref tb = m3g_ref(vm, vb, NJ_HF_M3G_VBUF_TEXBIAS);

            r.tscale = bits2f(m3g_int(vm, vb, NJ_HF_M3G_VBUF_TEXSCALE));
            if (!(r.tscale > 0.0f) && !(r.tscale < 0.0f)) {
                r.tscale = 1.0f;        /* nobody set one: the raw coordinates */
            }
            if (tb != 0) {
                const float *tp = (const float *)nj_array_data(tb);

                if (tp != NULL && nj_array_length(tb) >= 2) {
                    r.tbias[0] = tp[0];
                    r.tbias[1] = tp[1];
                    if (nj_array_length(tb) >= 3) {
                        r.tbias[2] = tp[2];
                    }
                }
            }
        }

    }

    /* The index buffer.  A TriangleStripArray carries strip lengths; a plain
       IndexBuffer is a list.  Neither carries a vertex count, so a strip with
       lengths walks its own count and a list walks the vertex range. */
    if (ib) {
        nj_field *f;

        /* The object's own class decides which fields exist: a strip has
           lengths, a plain IndexBuffer does not. */
        cn = nj_ref_class_name(ib);
        if (!cn) { cn = NJ_C_IBUF; }
        f = nj_field_lookup(vm, cn, "_nj_ib_data", "[I", 0);
        if (f) {
            nj_ref a = nj_rget(vm, ib, f);
            if (a) {
                idx = (const nj_s4 *)nj_array_data(a);
                ilimit = (nj_s4)a->length;
            }
        }
        f = nj_field_lookup(vm, cn, "_nj_ib_count", "I", 0);
        if (f) { icount = nj_iget(vm, ib, f); }
        f = nj_field_lookup(vm, cn, "_nj_lengths", "[I", 0);
        if (f) {
            nj_ref a = nj_rget(vm, ib, f);
            if (a) {
                lens = (const nj_s4 *)nj_array_data(a);
                nstrip = (nj_s4)a->length;
            }
        }
        f = nj_field_lookup(vm, cn, "_nj_first", "I", 0);
        if (f) { ifirst = nj_iget(vm, ib, f); }
    }
    r.idx = idx;
    r.icount = icount;
    r.ilimit = ilimit;
    r.lens = lens;
    r.nstrip = nstrip;
    r.ifirst = ifirst;

    r.jt.vm = vm;
    r.jt.g = f->g;
    r.jt.ox = r.vx;
    r.jt.oy = r.vy;
    r.drawn = 0u;
    if (!m3g_int(vm, self, NJ_HF_M3G_G3D_DEPTH)) {
        r.sw.dtest = r.sw.dwrite = 0;
    }
    *out = r;
    /*
     * sw.surf is the one field that points into the draw state itself: the
     * scratch above, filled by nj_midp_surface().  Copying the struct leaves
     * it aimed at this frame, which is dead the moment jr_setup returns - the
     * rasteriser then writes the picture into whatever the next call puts
     * there.  It has to follow the copy.
     */
    if (r.sw.surf == &r.scratch) {
        out->sw.surf = &out->scratch;
    }
    return 1;
}

/*
 * Draw what jr_setup() described: a strip array walks its own lengths (the
 * winding flips on every second triangle, which jr_strip handles), a plain
 * index buffer walks its indices, and a mesh with neither is the JSR's
 * implicit list over the vertex range.
 */
static void jr_draw_walk(m3g_jr *r)
{
    jr_cache cache;
    cache.valid = 0u;
    if (r->nstrip > 0 && r->lens) {
        nj_s4 i;
        nj_s8 base = (nj_s8)r->ifirst;

        for (i = 0; i < r->nstrip; i++) {
            nj_s4 len = r->lens[i];

            /*
             * The constructors validate strip tables now, so a well-formed
             * one can never ask for more indices than the array has.  A file
             * loader can still hand the renderer a malformed table, though,
             * and a title can reach the private fields through reflection; a
             * clamp keeps either from turning into a heap read overrun.  Only
             * the explicit-index form needs it: the implicit form's indices
             * are generated and jr_vertex() rejects those past the buffer.
             *
             * base is 64-bit on purpose: a loader-built implicit strip can
             * carry a firstIndex near Integer.MAX_VALUE in _nj_first, and
             * accumulating the strip lengths in int overflowed here too
             * (UBSan: "signed integer overflow: 2147483647 + 3").  A base
             * that cannot be an int ends the table instead.
             */
            if (r->idx) {
                if (base < 0 || base >= (nj_s8)r->ilimit) {
                    break;
                }
                if ((nj_s8)len > (nj_s8)r->ilimit - base) {
                    len = (nj_s4)((nj_s8)r->ilimit - base);
                }
            }
            if (base < 0 || base > (nj_s8)0x7FFFFFFF) {
                break;
            }
            jr_primitives(r, &cache, r->idx, len, (nj_s4)base, 1);
            base += (nj_s8)r->lens[i];
        }
    } else if (r->idx && r->icount > 0) {
        nj_s4 count = r->icount;

        /* Same defensive bound for a plain triangle list. */
        if (r->ifirst < 0 || r->ifirst >= r->ilimit) return;
        if (count > r->ilimit - r->ifirst) {
            count = r->ilimit - r->ifirst;
        }
        jr_primitives(r, &cache, r->idx, count, r->ifirst, 0);
    } else {
        /*
         * A submesh is allowed to leave its index buffer out.  What such a
         * mesh draws is its whole vertex buffer as ONE triangle strip - the
         * reference implementation's index buffer is always a strip, and the
         * file format writes null when the strip is simply "all of them".
         * Drawing it as a triangle list instead connects every third vertex,
         * which is what smeared the rally car's texture across the screen.
         */
        jr_primitives(r, &cache, NULL, r->pcount, r->ifirst, 1);
    }
}
