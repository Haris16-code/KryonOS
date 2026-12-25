/* A batch shares one immutable appearance and one screen-space cut.
 * Both CPUs visit commands in submission order, writing disjoint rows.
 * A per-triangle cut would race on overlapping geometry. */
enum { M3G_BATCH_SIZE = 32 };
typedef struct {
    float xy[6], st[6], inv[3];
    double depth[3];
    nj_u4 rgb[3], rgb2[3];
} m3g_command;

typedef struct {
    m3g_sw *sw;
    int textured, twosided, cut;
    nj_u4 count, drawn[2];
    m3g_command commands[M3G_BATCH_SIZE];
} m3g_batch;

static void sw_batch_work(void *context, nj_u4 part)
{
    m3g_batch *b = (m3g_batch *)context;
    nj_u4 mask = 0;
    for (nj_u4 i = 0; i < b->count; ++i) {
        const m3g_command *c = &b->commands[i];
        /* The batch was already culled. Skip the other band's geometry
         * before entering the large triangle setup and double checks. */
        float cut = (float)b->cut;
        if (part ? (c->xy[1] < cut && c->xy[3] < cut && c->xy[5] < cut)
                 : (c->xy[1] >= cut && c->xy[3] >= cut && c->xy[5] >= cut))
            continue;
        if (sw_tri_band(b->sw, c->xy, c->inv, c->depth, c->st, b->textured,
                        c->rgb, c->rgb2, b->twosided, (int)part, b->cut))
            mask |= (nj_u4)1 << i;
    }
    b->drawn[part] = mask;
}

static nj_u4 sw_batch_flush(nj_vm *vm, m3g_batch *b)
{
    nj_u4 drawn = 0;
    if (b->count < 4) {
        /* Tiny tails and individual large triangles keep the existing
         * area threshold and per-triangle load split. */
        for (nj_u4 i = 0; i < b->count; ++i) {
            const m3g_command *c = &b->commands[i];
            drawn += sw_tri(vm, b->sw, c->xy, c->inv, c->depth, c->st, b->textured,
                            c->rgb, c->rgb2, b->twosided);
        }
    } else {
        /* Follow the geometry, not the centre of the display. A mesh
         * can occupy just a few rows near the top of the viewport. */
        float total = 0.0f, weights = 0.0f, work = 0.0f;
        int top = b->sw->vy, bottom = top + b->sw->vh;
        int left = b->sw->vx, right = left + b->sw->vw;
        for (nj_u4 i = 0; i < b->count; ++i) {
            const float *xy = b->commands[i].xy;
            float y0 = sw_coord_min((float)bottom, sw_coord_max((float)top, xy[1]));
            float y1 = sw_coord_min((float)bottom, sw_coord_max((float)top, xy[3]));
            float y2 = sw_coord_min((float)bottom, sw_coord_max((float)top, xy[5]));
            float x0 = sw_coord_min((float)right, sw_coord_max((float)left, xy[0]));
            float x1 = sw_coord_min((float)right, sw_coord_max((float)left, xy[2]));
            float x2 = sw_coord_min((float)right, sw_coord_max((float)left, xy[4]));
            /* Setup costs apply even to a one-pixel primitive. The rest
             * scales with the estimated visible area, especially for roads
             * where near triangles cover many more pixels than distant ones. */
            float weight = 128.0f + fabsf((x1-x0)*(y2-y0) - (x2-x0)*(y1-y0));
            total += (y0 + y1 + y2) * weight;
            weights += weight;
            /* Conservative pixel work: the smaller of the triangle's own
             * area and its viewport-clipped bounding-box area. Bounding
             * boxes alone would charge thin diagonal triangles for empty
             * space, while the full triangle alone would charge off-screen
             * geometry. sw_tri's per-triangle gate is 8192 on both its
             * doubled cross product and its visible box; the batch instead
             * sums actual pixel area against the same 8192-pixel threshold,
             * so a run of smaller triangles can add up to a paid handoff. */
            float area = (xy[2]-xy[0])*(xy[5]-xy[1]) -
                         (xy[4]-xy[0])*(xy[3]-xy[1]);
            float tri = 0.5f * fabsf(area);
            float lx = sw_coord_max((float)left,
                sw_coord_min(sw_coord_min(xy[0], xy[2]), xy[4]));
            float hx = sw_coord_min((float)right,
                sw_coord_max(sw_coord_max(xy[0], xy[2]), xy[4]));
            float ly = sw_coord_max((float)top,
                sw_coord_min(sw_coord_min(xy[1], xy[3]), xy[5]));
            float hy = sw_coord_min((float)bottom,
                sw_coord_max(sw_coord_max(xy[1], xy[3]), xy[5]));
            if (hx > lx && hy > ly) {
                float box = (hx-lx)*(hy-ly);
                work += tri < box ? tri : box;
            }
        }
        if (work >= 8192.0f) {
            float mean = total / (3.0f * weights);
            b->cut = mean >= (float)bottom ? bottom : (int)mean;
            vm->port->parallel_for(vm->port->ud, sw_batch_work, b, 2u);
            /* A triangle spanning both halves still counts only once. */
            nj_u4 mask = b->drawn[0] | b->drawn[1];
            while (mask) { ++drawn; mask &= mask - 1u; }
        } else {
            /* Not enough work to pay for a cross-core handoff. Run serially,
             * but through sw_tri so an individually large triangle still
             * keeps its own per-triangle decision. */
            for (nj_u4 i = 0; i < b->count; ++i) {
                const m3g_command *c = &b->commands[i];
                drawn += sw_tri(vm, b->sw, c->xy, c->inv, c->depth, c->st, b->textured,
                                c->rgb, c->rgb2, b->twosided);
            }
        }
    }
    b->count = 0;
    return drawn;
}
