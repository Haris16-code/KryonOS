#if NJ_ENABLE_GFX_ACCEL
/* Restrict transfers/validation to a conservative batch footprint. Coordinates
 * remain double until BOTH bounds have been clipped to the valid surface
 * rectangle: a finite projected vertex can still be far outside int range.
 * Return -1 for an invalid clip/input, 0 for an empty intersection, 1 for ROI. */
static int jr_triangle_roi(nj_gfx_triangles *p)
{
    double left, top, right, bottom, minx, miny, maxx, maxy;
    nj_u4 i;
    int k;
    if (!p->surface || p->x < 0 || p->y < 0 || p->width <= 0 || p->height <= 0 ||
        (nj_s8)p->x + p->width > p->surface->width ||
        (nj_s8)p->y + p->height > p->surface->height || !p->count || !p->triangles)
        return -1;
    left = p->x; top = p->y;
    right = left + p->width; bottom = top + p->height;
    minx = right; miny = bottom; maxx = left; maxy = top;
    for (i = 0; i < p->count; ++i) {
        for (k = 0; k < 3; ++k) {
            double x = p->triangles[i].vertices[k].x;
            double y = p->triangles[i].vertices[k].y;
            if (!isfinite(x) || !isfinite(y)) return -1;
            if (x < minx) minx = x;
            if (x > maxx) maxx = x;
            if (y < miny) miny = y;
            if (y > maxy) maxy = y;
        }
    }
    if (minx < left) minx = left;
    if (maxx > right) maxx = right;
    if (miny < top) miny = top;
    if (maxy > bottom) maxy = bottom;
    if (minx >= maxx || miny >= maxy) return 0;
    /* One extra pixel covers native edge/rounding differences. Clamp again
     * after expansion, before ANY floating-to-integer conversion. */
    minx = floor(minx) - 1.0; maxx = ceil(maxx) + 1.0;
    miny = floor(miny) - 1.0; maxy = ceil(maxy) + 1.0;
    if (minx < left) minx = left;
    if (maxx > right) maxx = right;
    if (miny < top) miny = top;
    if (maxy > bottom) maxy = bottom;
    p->x = (int)minx; p->y = (int)miny;
    p->width = (int)maxx - p->x; p->height = (int)maxy - p->y;
    return 1;
}


#if NJ_ENABLE_GFX_ACCEL
/*
 * Deferred triangle journal.
 *
 * Inside one Graphics3D bind()..release() section a JSR-184 title may queue
 * many render() calls into the same target, and it may not look at the target
 * in between (the specification defers the pixels to releaseTarget, or to the
 * first read).  Submitting each call through the single-packet callback pays
 * the fixed colour/depth import + seed + readback cost per call, which on a
 * real title is several times the rasterisation itself.  So consecutive calls
 * are collected here and committed by ONE ordered-list call.
 *
 * The journal is a pure core-side buffer; the port keeps its atomic
 * DONE/DECLINE contract.  A DECLINE replays every collected packet through
 * the same software rasteriser the original path would have used, so the
 * fallback stays complete.  Textures are copied at collection time: a Java
 * write to a texture between two queued render() calls must not change what
 * an earlier call drew.
 *
 * Everything is flushed before anything may observe the target: another
 * binding, release, clear, viewport change, a 2D Graphics call, a read, a
 * present, or a capacity limit.  The journal therefore lives only inside one
 * bind()..release() section, and the borrowed Java arrays it references are
 * the ones the running MIDlet keeps alive for that section.
 */
#define M3G_JOURNAL_TEXTURE_MAX ((nj_size)16u * 1024u * 1024u)
/* Keep one native transaction small: the backend allocates per-transaction
 * scratch proportional to the triangle count, and a huge batch is also a
 * latency spike. Larger frames are split into several ordered transactions. */
#define M3G_JOURNAL_BATCH_MAX 8192u

/* Dev-only profiling for the optional GPU journal (never in release builds). */
#ifndef NJ_M3G_PROFILE
#define NJ_M3G_PROFILE 0
#endif
#if NJ_M3G_PROFILE
struct m3g_timeval { long tv_sec; long tv_usec; };
extern int gettimeofday(struct m3g_timeval *tv, void *tz);
static double m3g_now(void)
{
    struct m3g_timeval tv;
    gettimeofday(&tv, 0);
    return (double)tv.tv_sec * 1000000.0 + (double)tv.tv_usec;
}
static struct m3g_prof {
    unsigned long long walks, appends, pumps, commits, texcount;
    unsigned long long journal_ok, journal_fail, list_ok, list_fail, replay, destroy;
    nj_size texbytes;
    double walk, append, pump, commit;
} m3g_prof;
static int m3g_prof_registered;
static void m3g_prof_print(const char *when);
static void m3g_prof_exit(void) { m3g_prof_print("exit"); }
static void m3g_prof_init(void)
{
    if (!m3g_prof_registered) {
        m3g_prof_registered = 1;
        atexit(m3g_prof_exit);
    }
}
static void m3g_prof_print(const char *when)
{
    fprintf(stderr,
            "M3GPROF %s walks=%llu walk=%.1fms appends=%llu append=%.1fms "
            "pumps=%llu pump=%.1fms commits=%llu commit=%.1fms "
            "tex=%llu/%.1fKB ok=%llu fail=%llu list=%llu/%llu replay=%llu destroy=%llu\n",
            when, m3g_prof.walks, m3g_prof.walk/1000.0, m3g_prof.appends,
            m3g_prof.append/1000.0, m3g_prof.pumps, m3g_prof.pump/1000.0,
            m3g_prof.commits, m3g_prof.commit/1000.0,
            m3g_prof.texcount, (double)m3g_prof.texbytes/1024.0,
            m3g_prof.journal_ok, m3g_prof.journal_fail,
            m3g_prof.list_ok, m3g_prof.list_fail, m3g_prof.replay,
            m3g_prof.destroy);
    fflush(stderr);
}
#endif

typedef struct m3g_journal_tex {
    const nj_u1 *source;   /* texture pointer when the call was collected */
    nj_size offset;        /* into the journal's pool */
    int w, h, bpp, no_alpha;
} m3g_journal_tex;

typedef struct m3g_journal_entry {
    nj_gfx_triangle_cmd *triangles;
    nj_u4 count;
    int x, y, width, height;
} m3g_journal_entry;

typedef struct m3g_journal {
    nj_surface surface_copy;    /* the caller's nj_surface may be a stack copy */
    nj_surface *surface;
    nj_s4 *depth;
    int depth_stride;
    m3g_journal_entry *entries;
    nj_u4 count, capacity;
    nj_u4 total;
    m3g_journal_tex *textures;
    nj_u4 ntextures, tex_capacity;
    nj_u1 *pool;
    nj_size pool_size, pool_used;
    /* Persistent port session: entries [0, submitted) are queued on the GPU,
     * entries [submitted, count) are not, and the open session covers
     * (sx, sy, sw, sh).  The CPU buffers stay stale until end() commits. */
    int session;
    nj_u4 submitted;
    int sx, sy, sw, sh;
    /* Scratch descriptor arrays reused across pump/commit so a barrier does
     * not allocate two host blocks per transaction. */
    nj_gfx_triangles *descriptors;
    const nj_gfx_triangles **packets;
    nj_u4 scratch;
    /* Diagnostic limit from NJ_M3G_JOURNAL_MAX (0 = protocol maximum). */
    nj_u4 batch_cap;
    /* True when the queued packets target the physical (HD) mirror.  Only the
     * HD path touches the resident depth on the CPU, so only it may ask the
     * backend to keep the GPU depth between sessions. */
    int hd;
} m3g_journal;

static void m3g_journal_destroy(nj_vm *vm)
{
    m3g_journal *j = (m3g_journal *)vm->m3g_journal;
    nj_u4 i;
    if (!j) return;
#if NJ_M3G_PROFILE
    ++m3g_prof.destroy;
#endif
    if (j->session && vm->port && vm->port->gfx_triangles_abort) {
        vm->port->gfx_triangles_abort(vm->port->gfx_triangles_session_ud);
        j->session = 0;
    }
    for (i = 0; i < j->count; ++i) {
        if (j->entries[i].triangles)
            nj_host_free(vm, j->entries[i].triangles);
    }
    if (j->entries) nj_host_free(vm, j->entries);
    if (j->textures) nj_host_free(vm, j->textures);
    if (j->pool) nj_host_free(vm, j->pool);
    if (j->descriptors) nj_host_free(vm, j->descriptors);
    if (j->packets) nj_host_free(vm, j->packets);
    nj_host_free(vm, j);
    vm->m3g_journal = NULL;
}

/* Replay one collected packet through the software rasteriser.  The command
 * already carries the post-clip geometry, the per-triangle mip level the
 * software path would have picked, and the depth bias, so a local state struct
 * is enough; nothing in sw_tri_band() reads a field the command cannot
 * provide. */
static nj_u4 m3g_replay_packet(nj_vm *vm, const nj_gfx_triangles *p)
{
    nj_u4 drawn = 0u, i;
    int k;
    if (!p->surface || !p->surface->pixels || !p->depth ||
        p->depth_stride != p->surface->width) return 0u;
    for (i = 0; i < p->count; ++i) {
        const nj_gfx_triangle_cmd *t = &p->triangles[i];
        m3g_sw sw;
        float xy[6], inv[3], st[6];
        double depth[3];
        nj_u4 rgb[3];
        int has_tex = t->texture != NULL && t->texture_width > 0 &&
                      t->texture_height > 0 && t->texture_bpp > 0;
        memset(&sw, 0, sizeof(sw));
        sw.surf = p->surface;
        sw.z = p->depth;
        sw.vx = p->x; sw.vy = p->y;
        sw.vw = p->width; sw.vh = p->height;
        /* Culling and winding were applied when the packet was collected. */
        sw.cull = 162;              /* no cull */
        sw.winding = M3G_SW_CCW;
        sw.tex = has_tex ? t->texture : NULL;
        sw.tex_w = t->texture_width;
        sw.tex_h = t->texture_height;
        sw.tex_bpp = t->texture_bpp;
        sw.tex_no_alpha = t->texture_no_alpha;
        sw.wrap_s = t->wrap_s;
        sw.wrap_t = t->wrap_t;
        sw.texfunc = t->texture_function;
        sw.filt_image = t->filter;
        sw.filt_level = 208;        /* the command already names its level */
        sw.tex_base = t->texture;
        sw.blend = t->blend;
        sw.athresh = t->alpha_threshold;
        sw.awrite = t->alpha_write;
        sw.dtest = t->depth_test;
        sw.dwrite = t->depth_write;
        sw.depth_near = 0.0f;
        sw.depth_far = 1.0f;
        sw.depth_factor = 0.0f;     /* the bias is already in the vertices */
        sw.depth_units = 0.0f;
        sw.fog = t->fog ? 1 : 0;
        sw.fog_mode = t->fog == 81 ? 81 : 80;
        sw.fog_colour = t->fog_color;
        sw.fog_near = t->fog_near;
        sw.fog_far = t->fog_far;
        sw.fog_density = t->fog_density;
        sw.fog_inv_span = (sw.fog_far > sw.fog_near)
            ? 1.0f / (sw.fog_far - sw.fog_near) : 0.0f;
        sw.fog_inv_near = (sw.fog_near > 0.0f) ? 1.0f / sw.fog_near : 0.0f;
        sw.fog_inv_far = (sw.fog_far > 0.0f) ? 1.0f / sw.fog_far : 0.0f;
        for (k = 0; k < 3; ++k) {
            xy[k * 2] = t->vertices[k].x;
            xy[k * 2 + 1] = t->vertices[k].y;
            inv[k] = t->vertices[k].inv_w;
            depth[k] = t->vertices[k].depth;
            st[k * 2] = t->vertices[k].u;
            st[k * 2 + 1] = t->vertices[k].v;
            rgb[k] = t->vertices[k].color;
        }
        drawn += sw_tri(vm, &sw, xy, inv, depth, st, has_tex, rgb, rgb, 0);
    }
    return drawn;
}

static int m3g_journal_reserve(nj_vm *vm, m3g_journal *j, nj_u4 entries,
                               nj_u4 textures, nj_size pool)
{
    if (entries > j->capacity) {
        nj_u4 cap = j->capacity ? j->capacity : 16u;
        m3g_journal_entry *more;
        while (cap < entries) cap *= 2u;
        more = (m3g_journal_entry *)nj_host_alloc(vm, (nj_size)cap * sizeof(*more));
        if (!more) return 0;
        memset(more, 0, (nj_size)cap * sizeof(*more));
        if (j->entries) {
            memcpy(more, j->entries, (nj_size)j->count * sizeof(*more));
            nj_host_free(vm, j->entries);
        }
        j->entries = more;
        j->capacity = cap;
    }
    if (textures > j->tex_capacity) {
        nj_u4 cap = j->tex_capacity ? j->tex_capacity : 16u;
        m3g_journal_tex *more;
        while (cap < textures) cap *= 2u;
        more = (m3g_journal_tex *)nj_host_alloc(vm, (nj_size)cap * sizeof(*more));
        if (!more) return 0;
        memset(more, 0, (nj_size)cap * sizeof(*more));
        if (j->textures) {
            memcpy(more, j->textures, (nj_size)j->ntextures * sizeof(*more));
            nj_host_free(vm, j->textures);
        }
        j->textures = more;
        j->tex_capacity = cap;
    }
    if (pool > j->pool_size) {
        nj_u1 *more;
        nj_u1 *old = j->pool;
        nj_size used = j->pool_used;
        nj_size cap = j->pool_size ? j->pool_size : 65536u;
        while (cap < pool) cap *= 2u;
        more = (nj_u1 *)nj_host_alloc(vm, cap);
        if (!more) return 0;
        memset(more, 0, cap);
        if (old) memcpy(more, old, used);
        j->pool = more;
        j->pool_size = cap;
        if (old) {
            /* The triangles queued so far point straight into the pool, so
             * moving the pool has to move those pointers with it. */
            nj_u4 e, n;
            for (e = 0; e < j->count; ++e) {
                nj_gfx_triangle_cmd *tris = j->entries[e].triangles;
                for (n = 0; n < j->entries[e].count; ++n) {
                    const nj_u1 *tex = tris[n].texture;
                    if (tex && tex >= old && tex < old + used)
                        tris[n].texture = more + (tex - old);
                }
            }
            nj_host_free(vm, old);
        }
    }
    return 1;
}

static void m3g_journal_flush(nj_vm *vm, int why);
static void m3g_journal_commit(nj_vm *vm);
static void m3g_journal_pump(nj_vm *vm);
static int m3g_journal_append(m3g_jr *r, const nj_gfx_triangles *p);
static void m3g_journal_replay_all(nj_vm *vm);
static int m3g_journal_end(nj_vm *vm);
static void m3g_journal_abort(nj_vm *vm);

/* Drop the first n entries; their effect is already committed. */
static void m3g_journal_drop(nj_vm *vm, m3g_journal *j, nj_u4 n)
{
    nj_u4 i;
    if (!n || n > j->count) return;
    for (i = 0; i < n; ++i) {
        if (j->entries[i].triangles) nj_host_free(vm, j->entries[i].triangles);
        j->total -= j->entries[i].count;
    }
    if (n < j->count) {
        memmove(j->entries, j->entries + n,
                (nj_size)(j->count - n) * sizeof(*j->entries));
    }
    j->count -= n;
    j->submitted = j->submitted > n ? j->submitted - n : 0u;
}

static void m3g_journal_abort(nj_vm *vm)
{
    m3g_journal *j = (m3g_journal *)vm->m3g_journal;
    if (!j) return;
    if (j->session && vm->port && vm->port->gfx_triangles_abort) {
        vm->port->gfx_triangles_abort(vm->port->gfx_triangles_session_ud);
        j->session = 0;
    }
}

/* Replay every collected packet through the software rasteriser.  Only valid
 * while the CPU buffers still hold the pre-session state, i.e. after a port
 * that never committed anything (begin/end decline or abort). */
static void m3g_journal_replay_all(nj_vm *vm)
{
    m3g_journal *j = (m3g_journal *)vm->m3g_journal;
    nj_u4 i;
    if (!j) return;
#if NJ_M3G_PROFILE
    ++m3g_prof.replay;
#endif
    for (i = 0; i < j->count; ++i) {
        m3g_journal_entry *e = &j->entries[i];
        nj_gfx_triangles d;
        memset(&d, 0, sizeof(d));
        d.version = NJ_GFX_TRIANGLES_VERSION;
        d.surface = j->surface;
        d.depth = j->depth;
        d.depth_stride = j->depth_stride;
        d.x = e->x; d.y = e->y;
        d.width = e->width; d.height = e->height;
        d.triangles = e->triangles;
        d.count = e->count;
        vm->tris += m3g_replay_packet(vm, &d);
    }
    m3g_journal_destroy(vm);
}

/* Close the open session: read back and commit the queued packets, then drop
 * them from the journal.  Returns 1 on success; on failure the CPU buffers are
 * unchanged and the caller must abort and replay. */
static int m3g_journal_end(nj_vm *vm)
{
    m3g_journal *j = (m3g_journal *)vm->m3g_journal;
    nj_u4 done = 0u;
    int rc;
    if (!j || !j->session) return 1;
    if (!vm->port || !vm->port->gfx_triangles_end) {
        m3g_journal_abort(vm);
        return 0;
    }
    rc = vm->port->gfx_triangles_end(vm->port->gfx_triangles_session_ud, &done);
    j->session = 0;
    if (rc != NJ_GFX_ACCEL_DONE) return 0;
    vm->tris += done;
    m3g_journal_drop(vm, j, j->submitted);
    return 1;
}

/* Grow the descriptor scratch arrays to hold `need` packets. */
static int m3g_journal_scratch(nj_vm *vm, m3g_journal *j, nj_u4 need)
{
    nj_gfx_triangles *descriptors;
    const nj_gfx_triangles **packets;
    if (j->scratch >= need && j->descriptors && j->packets) return 1;
    descriptors = (nj_gfx_triangles *)nj_host_alloc(
        vm, (nj_size)need * sizeof(*descriptors));
    packets = (const nj_gfx_triangles **)nj_host_alloc(
        vm, (nj_size)need * sizeof(*packets));
    if (!descriptors || !packets) {
        if (descriptors) nj_host_free(vm, descriptors);
        if (packets) nj_host_free(vm, packets);
        return 0;
    }
    if (j->descriptors) nj_host_free(vm, j->descriptors);
    if (j->packets) nj_host_free(vm, j->packets);
    j->descriptors = descriptors;
    j->packets = packets;
    j->scratch = need;
    return 1;
}

/* Submit the pending entries into the open (or a new) session.  Entries are
 * retained until end() so a later decline can replay them in software. */
static void m3g_journal_pump(nj_vm *vm)
{
    m3g_journal *j = (m3g_journal *)vm->m3g_journal;
    nj_u4 i;
    if (!j || !j->count || j->submitted >= j->count) return;
    if (!vm->port || !vm->port->gfx_triangles_begin ||
        !vm->port->gfx_triangles_end) {
        m3g_journal_commit(vm);
        return;
    }
    while (j->submitted < j->count) {
        if (j->session) {
            int fits = 1;
            for (i = j->submitted; i < j->count; ++i) {
                m3g_journal_entry *e = &j->entries[i];
                if (e->x < j->sx || e->y < j->sy ||
                    e->x + e->width > j->sx + j->sw ||
                    e->y + e->height > j->sy + j->sh) {
                    fits = 0;
                    break;
                }
            }
            if (fits) break;
            if (!m3g_journal_end(vm)) {
                m3g_journal_abort(vm);
                m3g_journal_replay_all(vm);
                return;
            }
            j = (m3g_journal *)vm->m3g_journal;
            if (!j) return;
            continue;
        }
        {
            nj_gfx_triangles_session desc;
            nj_gfx_session_rect dirty;
            int x0, y0, x1, y1;
            x0 = j->entries[j->submitted].x;
            y0 = j->entries[j->submitted].y;
            x1 = x0 + j->entries[j->submitted].width;
            y1 = y0 + j->entries[j->submitted].height;
            for (i = j->submitted + 1u; i < j->count; ++i) {
                m3g_journal_entry *e = &j->entries[i];
                if (e->x < x0) x0 = e->x;
                if (e->y < y0) y0 = e->y;
                if (e->x + e->width > x1) x1 = e->x + e->width;
                if (e->y + e->height > y1) y1 = e->y + e->height;
            }
            memset(&desc, 0, sizeof(desc));
            desc.version = NJ_GFX_TRIANGLES_SESSION_VERSION;
            desc.surface = j->surface;
            desc.depth = j->depth;
            desc.depth_stride = j->depth_stride;
            desc.x = x0; desc.y = y0;
            desc.width = x1 - x0; desc.height = y1 - y0;
            /* The HD mirror is still the CPU's authority for everything the
             * last session did not touch: ask the backend to keep its resident
             * result and re-import only the whole session rectangle's colour.
             * The resident depth may be skipped entirely while the CPU has not
             * written the keys since the previous session. */
            if (j->hd) {
                memset(&dirty, 0, sizeof(dirty));
                dirty.x = x0;
                dirty.y = y0;
                dirty.width = desc.width;
                dirty.height = desc.height;
                desc.retain = 1;
                desc.dirty = &dirty;
                desc.dirty_count = 1;
                desc.depth_retain =
                    vm->hd_session_valid && vm->hd_session_epoch == vm->hd_depth_epoch;
            }
            if (vm->port->gfx_triangles_begin(
                    vm->port->gfx_triangles_session_ud, &desc) !=
                NJ_GFX_ACCEL_DONE) {
                /* No persistent session: use the stateless list transaction. */
                m3g_journal_commit(vm);
                return;
            }
            j->session = 1;
            j->sx = x0; j->sy = y0; j->sw = desc.width; j->sh = desc.height;
            if (j->hd) {
                vm->hd_session_valid = 1;
                vm->hd_session_epoch = vm->hd_depth_epoch;
            }
        }
    }
    {
        nj_gfx_triangles *descriptors;
        const nj_gfx_triangles **packets;
        nj_u4 pending = j->count - j->submitted;
        nj_u4 submitted = 0u;
        int done = 0;
        if (m3g_journal_scratch(vm, j, pending)) {
            descriptors = j->descriptors;
            packets = j->packets;
            nj_gfx_triangles_list list;
            for (i = 0; i < pending; ++i) {
                m3g_journal_entry *e = &j->entries[j->submitted + i];
                nj_gfx_triangles *d = &descriptors[i];
                memset(d, 0, sizeof(*d));
                d->version = NJ_GFX_TRIANGLES_VERSION;
                d->surface = j->surface;
                d->depth = j->depth;
                d->depth_stride = j->depth_stride;
                d->x = e->x; d->y = e->y;
                d->width = e->width; d->height = e->height;
                d->triangles = e->triangles;
                d->count = e->count;
                packets[i] = d;
            }
            memset(&list, 0, sizeof(list));
            list.version = NJ_GFX_TRIANGLES_LIST_VERSION;
            list.surface = j->surface;
            list.depth = j->depth;
            list.depth_stride = j->depth_stride;
            list.packets = packets;
            list.count = pending;
            if (vm->port->gfx_triangles_list_trusted) {
                int rc = vm->port->gfx_triangles_list_trusted(
                    vm->port->gfx_triangles_list_trusted_ud, &list, &submitted);
                done = rc == NJ_GFX_ACCEL_DONE;
            } else if (nj_gfx_triangles_list_validate(&list, &submitted)) {
                int rc = vm->port->gfx_triangles_list(
                    vm->port->gfx_triangles_list_ud, &list, &submitted);
                done = rc == NJ_GFX_ACCEL_DONE;
            }
        }
        if (!done) {
            m3g_journal_abort(vm);
            m3g_journal_replay_all(vm);
            return;
        }
        j->submitted = j->count;
    }
}

/* Commit the collected packets in order and release the journal.  The caller
 * must already have made the target unobservable (no packet may run after a
 * Java read of the same pixels). */
static void m3g_journal_commit(nj_vm *vm)
{
    m3g_journal *j = (m3g_journal *)vm->m3g_journal;
    nj_gfx_triangles *descriptors = NULL;
    const nj_gfx_triangles **packets = NULL;
    nj_u4 i, submitted = 0u;
    int done = 0;
    if (!j) return;
    if (j->session) {
        m3g_journal_pump(vm);
        j = (m3g_journal *)vm->m3g_journal;
        if (!j) return;
        if (!m3g_journal_end(vm)) {
            m3g_journal_abort(vm);
            m3g_journal_replay_all(vm);
            return;
        }
        j = (m3g_journal *)vm->m3g_journal;
        if (!j) return;
        if (!j->count) {
            m3g_journal_destroy(vm);
            return;
        }
    }
    if (j->count && vm->port && vm->port->gfx_triangles_list) {
        if (m3g_journal_scratch(vm, j, j->count)) {
            descriptors = j->descriptors;
            packets = j->packets;
            nj_gfx_triangles_list list;
            for (i = 0; i < j->count; ++i) {
                m3g_journal_entry *e = &j->entries[i];
                nj_gfx_triangles *d = &descriptors[i];
                memset(d, 0, sizeof(*d));
                d->version = NJ_GFX_TRIANGLES_VERSION;
                d->surface = j->surface;
                d->depth = j->depth;
                d->depth_stride = j->depth_stride;
                d->x = e->x; d->y = e->y;
                d->width = e->width; d->height = e->height;
                d->triangles = e->triangles;
                d->count = e->count;
                packets[i] = d;
            }
            memset(&list, 0, sizeof(list));
            list.version = NJ_GFX_TRIANGLES_LIST_VERSION;
            list.surface = j->surface;
            list.depth = j->depth;
            list.depth_stride = j->depth_stride;
            list.packets = packets;
            list.count = j->count;
            if (vm->port->gfx_triangles_list_trusted) {
                int rc = vm->port->gfx_triangles_list_trusted(
                    vm->port->gfx_triangles_list_trusted_ud, &list, &submitted);
                done = rc == NJ_GFX_ACCEL_DONE;
            } else if (nj_gfx_triangles_list_validate(&list, &submitted)) {
                int rc = vm->port->gfx_triangles_list(
                    vm->port->gfx_triangles_list_ud, &list, &submitted);
                done = rc == NJ_GFX_ACCEL_DONE;
            }
        }
#if NJ_M3G_PROFILE
        if (done) ++m3g_prof.list_ok; else ++m3g_prof.list_fail;
#endif
    }
    if (done) {
        vm->tris += submitted;
    } else if (j->count && vm->port && vm->port->gfx_triangles) {
        /* A port without a list hook (or a failed list transaction) keeps the
         * original per-packet contract; a declined packet falls back to the
         * software rasteriser for exactly the packets that were collected. */
        for (i = 0; i < j->count; ++i) {
            m3g_journal_entry *e = &j->entries[i];
            nj_gfx_triangles d;
            nj_u4 got = 0u;
            memset(&d, 0, sizeof(d));
            d.version = NJ_GFX_TRIANGLES_VERSION;
            d.surface = j->surface;
            d.depth = j->depth;
            d.depth_stride = j->depth_stride;
            d.x = e->x; d.y = e->y;
            d.width = e->width; d.height = e->height;
            d.triangles = e->triangles;
            d.count = e->count;
            if (nj_gfx_triangles_validate(&d, &got)) {
                int rc = vm->port->gfx_triangles(vm->port->gfx_triangles_ud,
                                                 &d, &got);
                if (rc == NJ_GFX_ACCEL_DONE) {
                    vm->tris += got <= e->count ? got : e->count;
                    continue;
                }
            }
            vm->tris += m3g_replay_packet(vm, &d);
        }
    } else {
        for (i = 0; i < j->count; ++i) {
            nj_gfx_triangles d;
            m3g_journal_entry *e = &j->entries[i];
            memset(&d, 0, sizeof(d));
            d.version = NJ_GFX_TRIANGLES_VERSION;
            d.surface = j->surface;
            d.depth = j->depth;
            d.depth_stride = j->depth_stride;
            d.x = e->x; d.y = e->y;
            d.width = e->width; d.height = e->height;
            d.triangles = e->triangles;
            d.count = e->count;
            vm->tris += m3g_replay_packet(vm, &d);
        }
    }
    m3g_journal_destroy(vm);
}

#if defined(NJ_M3G_FLUSH_PROFILE) && NJ_M3G_FLUSH_PROFILE
static struct m3g_flush_dbg {
    int inited, on;
    long calls, nonempty;
    long reason[NJ_M3G_FLUSH_REASONS];
    long reason_hits[NJ_M3G_FLUSH_REASONS];
} m3g_flush_dbg_state;

static void m3g_flush_dbg_dump(void)
{
    static const char *names[NJ_M3G_FLUSH_REASONS] = {
        "target", "limit", "tex", "order", "software", "observer",
        "bind", "clear", "present", "gfx", "readback", "surf"
    };
    int i;
    fprintf(stderr, "[m3gflush] calls=%ld nonempty=%ld",
            m3g_flush_dbg_state.calls, m3g_flush_dbg_state.nonempty);
    for (i = 0; i < NJ_M3G_FLUSH_REASONS; ++i) {
        if (m3g_flush_dbg_state.reason[i]) {
            fprintf(stderr, " %s=%ld", names[i], m3g_flush_dbg_state.reason[i]);
        }
    }
    fprintf(stderr, "\n[m3gflush] hits=...");
    for (i = 0; i < NJ_M3G_FLUSH_REASONS; ++i) {
        if (m3g_flush_dbg_state.reason_hits[i]) {
            fprintf(stderr, " %s=%ld", names[i], m3g_flush_dbg_state.reason_hits[i]);
        }
    }
    fprintf(stderr, "\n");
}

static void m3g_flush_dbg_count(int why, int nonempty)
{
    if (!m3g_flush_dbg_state.inited) {
        m3g_flush_dbg_state.inited = 1;
        m3g_flush_dbg_state.on = getenv("NJ_M3G_FLUSH_DBG") != NULL;
        if (m3g_flush_dbg_state.on) {
            atexit(m3g_flush_dbg_dump);
        }
    }
    if (!m3g_flush_dbg_state.on) {
        return;
    }
    if (why < 0 || why >= NJ_M3G_FLUSH_REASONS) {
        why = NJ_M3G_FLUSH_OBSERVER;
    }
    m3g_flush_dbg_state.calls++;
    m3g_flush_dbg_state.reason[why]++;
    if (nonempty) {
        m3g_flush_dbg_state.nonempty++;
        m3g_flush_dbg_state.reason_hits[why]++;
    }
}
#else
static void m3g_flush_dbg_count(int why, int nonempty)
{
    (void)why;
    (void)nonempty;
}
#endif

static void m3g_journal_flush(nj_vm *vm, int why)
{
    m3g_flush_dbg_count(why, vm && vm->m3g_journal != NULL && ((m3g_journal *)vm->m3g_journal)->count > 0);
    if (!vm || !vm->m3g_journal) return;
    m3g_journal_commit(vm);
}
static int m3g_journal_append(m3g_jr *r, const nj_gfx_triangles *p)
{
    nj_vm *vm = r->vm;
    m3g_journal *j = (m3g_journal *)vm->m3g_journal;
    nj_gfx_triangle_cmd *copy;
    nj_u4 i, k, new_tex = 0;
    nj_size need = 0;

    if (!p->count || p->count > NJ_GFX_TRIANGLES_LIST_MAX_TOTAL) return 0;
    if (!j) {
        j = (m3g_journal *)nj_host_alloc(vm, sizeof(*j));
        if (!j) return 0;
        memset(j, 0, sizeof(*j));
        {
            /* Diagnostic only: cap how many packets one list transaction may
             * carry.  The default is the protocol maximum, so nothing changes
             * unless a caller sets NJ_M3G_JOURNAL_MAX.  Forcing one packet per
             * transaction is how the per-packet and single-packet paths were
             * shown to agree exactly. */
            const char *cap = getenv("NJ_M3G_JOURNAL_MAX");
            j->batch_cap = cap && cap[0] ? (nj_u4)atoi(cap) : 0;
        }
        if (r->hd_scale) {
            /* The HD target is the render mirror's physical surface, which
             * lives inside the HD store for as long as the binding.  A
             * resident backend aliases its pixels into the mirror readback
             * buffer; keeping the pointer (instead of a snapshot) makes that
             * aliasing visible to the present path that syncs the same
             * surface.  A non-HD caller may pass a stack surface, so only
             * that path needs the copy. */
            j->surface = (nj_surface *)p->surface;
        } else {
            j->surface_copy = *p->surface;
            j->surface = &j->surface_copy;
        }
        j->depth = p->depth;
        j->depth_stride = p->depth_stride;
        j->hd = r->hd_scale ? 1 : 0;
        vm->m3g_journal = j;
    }
    if (j->count && ((j->hd
                          ? j->surface != p->surface ||
                                j->surface->width != p->surface->width ||
                                j->surface->height != p->surface->height
                          : j->surface_copy.pixels != p->surface->pixels ||
                                j->surface_copy.width != p->surface->width ||
                                j->surface_copy.height != p->surface->height ||
                                j->surface_copy.format != p->surface->format ||
                                j->surface_copy.bpp != p->surface->bpp ||
                                j->surface_copy.stride != p->surface->stride) ||
                     j->depth != p->depth ||
                     j->depth_stride != p->depth_stride)) {
        m3g_journal_flush(vm, NJ_M3G_FLUSH_TARGET);
        return m3g_journal_append(r, p);
    }
    {
        nj_u4 cap = j->batch_cap;
        if (j->count >= NJ_GFX_TRIANGLES_LIST_MAX_PACKETS ||
            (cap && j->count >= cap) ||
            p->count > NJ_GFX_TRIANGLES_LIST_MAX_TOTAL - j->total ||
            (j->total && j->total + p->count > M3G_JOURNAL_BATCH_MAX)) {
            m3g_journal_flush(vm, NJ_M3G_FLUSH_LIMIT);
            return m3g_journal_append(r, p);
        }
    }
    /* Count the textures this packet needs snapshotted: one copy per distinct
     * pointer, both against the journal so far and against this packet. */
    for (i = 0; i < p->count; ++i) {
        const nj_gfx_triangle_cmd *t = &p->triangles[i];
        int seen = 0;
        if (!t->texture) continue;
        if (t->texture_width <= 0 || t->texture_height <= 0 ||
            t->texture_bpp <= 0 || t->texture_bpp > 4) return 0;
        for (k = 0; k < j->ntextures; ++k) {
            if (j->textures[k].source == t->texture &&
                j->textures[k].w == t->texture_width &&
                j->textures[k].h == t->texture_height &&
                j->textures[k].bpp == t->texture_bpp) { seen = 1; break; }
        }
        for (k = 0; !seen && k < i; ++k) {
            if (p->triangles[k].texture == t->texture &&
                p->triangles[k].texture_width == t->texture_width &&
                p->triangles[k].texture_height == t->texture_height &&
                p->triangles[k].texture_bpp == t->texture_bpp) seen = 1;
        }
        if (seen) continue;
        need += (nj_size)t->texture_width * (nj_size)t->texture_height *
                (nj_size)t->texture_bpp;
        ++new_tex;
    }
    if (need > M3G_JOURNAL_TEXTURE_MAX - j->pool_used) {
        m3g_journal_flush(vm, NJ_M3G_FLUSH_TEX);
        return m3g_journal_append(r, p);
    }
    if (!m3g_journal_reserve(vm, j, j->count + 1u, j->ntextures + new_tex,
                             j->pool_used + need)) return 0;
    copy = (nj_gfx_triangle_cmd *)nj_host_alloc(
        vm, (nj_size)p->count * sizeof(*copy));
    if (!copy) return 0;
    memset(copy, 0, (nj_size)p->count * sizeof(*copy));
    memcpy(copy, p->triangles, (nj_size)p->count * sizeof(*copy));
    for (i = 0; i < p->count; ++i) {
        nj_gfx_triangle_cmd *t = &copy[i];
        nj_u4 found = j->ntextures;
        if (!t->texture) continue;
        for (k = 0; k < j->ntextures; ++k) {
            if (j->textures[k].source == t->texture &&
                j->textures[k].w == t->texture_width &&
                j->textures[k].h == t->texture_height &&
                j->textures[k].bpp == t->texture_bpp) { found = k; break; }
        }
        if (found == j->ntextures) {
            m3g_journal_tex *tx = &j->textures[j->ntextures];
            nj_size bytes = (nj_size)t->texture_width *
                            (nj_size)t->texture_height *
                            (nj_size)t->texture_bpp;
            tx->source = t->texture;
            tx->offset = j->pool_used;
            tx->w = t->texture_width;
            tx->h = t->texture_height;
            tx->bpp = t->texture_bpp;
            tx->no_alpha = t->texture_no_alpha;
            memcpy(j->pool + j->pool_used, t->texture, bytes);
            j->pool_used += bytes;
            ++j->ntextures;
#if NJ_M3G_PROFILE
            ++m3g_prof.texcount; m3g_prof.texbytes += bytes;
#endif
        } else {
            t->texture_no_alpha = j->textures[found].no_alpha;
        }
        t->texture = j->pool + j->textures[found == j->ntextures
                                          ? j->ntextures - 1u : found].offset;
    }
    {
        m3g_journal_entry *e = &j->entries[j->count++];
        e->triangles = copy;
        e->count = p->count;
        e->x = p->x; e->y = p->y;
        e->width = p->width; e->height = p->height;
        j->total += p->count;
    }
    return 1;
}

#endif /* NJ_ENABLE_GFX_ACCEL */

/*
 * Auto-selection for ports that opt into `gfx_triangles_auto`.
 *
 * A native triangle transaction pays a fixed cost per commit (colour and depth
 * import, FBO seeding, two synchronous readbacks and the CPU write-back); the
 * software rasterizer pays only for covered pixels.  Which side wins depends on
 * the device: a fast desktop CPU beats the round trip, an emulated or weak CPU
 * does not.  Measure both on one representative batch once, keep the faster
 * one, and log the decision.  This runs only when the port asks for it, so the
 * pure software path is untouched.
 */
#define M3G_CALIB_CELLS 512u          /* two triangles per cell => 1024 */
#define M3G_CALIB_SIZE  128
#define M3G_CALIB_REPS  3u
#define M3G_CALIB_TEX   16

static nj_u4 m3g_calib_us(void)
{
#if NJ_USE_LIBC
    return (nj_u4)(((nj_u8)clock() * 1000000u) / (nj_u8)CLOCKS_PER_SEC);
#else
    return 0u;
#endif
}

static void m3g_calib_reset(const nj_gfx_triangles *p)
{
    memset(p->surface->pixels, 0,
           (nj_size)p->surface->stride * p->surface->height);
    memset(p->depth, 0,
           (nj_size)M3G_CALIB_SIZE * M3G_CALIB_SIZE * sizeof(nj_s4));
}

static nj_u4 m3g_calib_software(nj_vm *vm, const nj_gfx_triangles *p,
                                const nj_u1 *tex)
{
    nj_u4 best = 0xFFFFFFFFu, rep;
    for (rep = 0; rep <= M3G_CALIB_REPS; ++rep) {
        nj_u4 start, stop, i, k;
        m3g_calib_reset(p);
        start = m3g_calib_us();
        for (i = 0; i < p->count; ++i) {
            const nj_gfx_triangle_cmd *t = &p->triangles[i];
            m3g_sw sw;
            float xy[6], inv[3], st[6];
            double depth[3];
            nj_u4 rgb[3];
            memset(&sw, 0, sizeof(sw));
            sw.surf = p->surface;
            sw.z = p->depth;
            sw.vx = 0; sw.vy = 0;
            sw.vw = M3G_CALIB_SIZE; sw.vh = M3G_CALIB_SIZE;
            sw.cull = 162;
            sw.winding = M3G_SW_CCW;
            sw.tex = tex;
            sw.tex_w = M3G_CALIB_TEX; sw.tex_h = M3G_CALIB_TEX;
            sw.tex_bpp = 4;
            sw.tex_no_alpha = 0;
            sw.wrap_s = 240; sw.wrap_t = 240;
            sw.texfunc = 227;
            sw.filt_image = 208;
            sw.filt_level = 208;
            sw.tex_base = tex;
            sw.blend = 68;
            sw.athresh = 0;
            sw.awrite = 1;
            sw.dtest = 1; sw.dwrite = 1;
            sw.depth_near = 0.0f; sw.depth_far = 1.0f;
            for (k = 0; k < 3; ++k) {
                xy[k * 2] = t->vertices[k].x;
                xy[k * 2 + 1] = t->vertices[k].y;
                inv[k] = t->vertices[k].inv_w;
                depth[k] = t->vertices[k].depth;
                st[k * 2] = t->vertices[k].u;
                st[k * 2 + 1] = t->vertices[k].v;
                rgb[k] = t->vertices[k].color;
            }
            sw_tri(vm, &sw, xy, inv, depth, st, 1, rgb, rgb, 0);
        }
        stop = m3g_calib_us();
        if (rep && stop - start < best) best = stop - start;
    }
    return best;
}

static nj_u4 m3g_calib_native(nj_vm *vm, const nj_gfx_triangles *p)
{
    nj_u4 best = 0xFFFFFFFFu, rep;
    for (rep = 0; rep <= M3G_CALIB_REPS; ++rep) {
        nj_u4 start, stop, submitted = 0u;
        int rc;
        m3g_calib_reset(p);
        start = m3g_calib_us();
        rc = vm->port->gfx_triangles(vm->port->gfx_triangles_ud, p, &submitted);
        stop = m3g_calib_us();
        if (rc != NJ_GFX_ACCEL_DONE) return 0xFFFFFFFFu;
        if (rep && stop - start < best) best = stop - start;
    }
    return best;
}

static void m3g_calib_vertex(nj_gfx_triangle_vertex *v, float x, float y)
{
    v->x = x; v->y = y;
    v->depth = 0.5;
    v->inv_w = 1.0f;
    v->u = x / (float)M3G_CALIB_SIZE;
    v->v = y / (float)M3G_CALIB_SIZE;
    v->color = 0xFFFFFFFFu;
}

static void m3g_calib_triangle(nj_gfx_triangle_cmd *t, float x0, float y0,
                               float x1, float y1, float x2, float y2,
                               const nj_u1 *tex)
{
    memset(t, 0, sizeof(*t));
    m3g_calib_vertex(&t->vertices[0], x0, y0);
    m3g_calib_vertex(&t->vertices[1], x1, y1);
    m3g_calib_vertex(&t->vertices[2], x2, y2);
    t->texture = tex;
    t->texture_width = M3G_CALIB_TEX;
    t->texture_height = M3G_CALIB_TEX;
    t->texture_bpp = 4;
    t->texture_no_alpha = 0;
    t->wrap_s = 240; t->wrap_t = 240;
    t->filter = 208;
    t->texture_function = 227;
    t->blend = 68;
    t->alpha_threshold = 0;
    t->alpha_write = 1;
    t->depth_test = 1;
    t->depth_write = 1;
    t->fog = 0;
}

static int m3g_calibrate(nj_vm *vm, const nj_surface *like)
{
    nj_surface surf;
    nj_s4 *depth = NULL;
    nj_gfx_triangle_cmd *tris = NULL;
    nj_u1 *tex = NULL;
    nj_gfx_triangles packet;
    nj_u4 i, count = M3G_CALIB_CELLS * 2u;
    nj_u4 sw_us = 0u, gpu_us = 0u, submitted = 0u;
    nj_size pixels;
    int enabled = 0;
    if (!vm || !vm->port || !vm->port->gfx_triangles || !like) return 0;
    memset(&surf, 0, sizeof(surf));
    surf.width = M3G_CALIB_SIZE;
    surf.height = M3G_CALIB_SIZE;
    surf.format = like->format;
    surf.bpp = like->bpp > 0 ? like->bpp : 4;
    surf.stride = surf.width * surf.bpp;
    pixels = (nj_size)surf.stride * surf.height;
    surf.pixels = nj_host_alloc(vm, pixels);
    depth = (nj_s4 *)nj_host_alloc(
        vm, (nj_size)M3G_CALIB_SIZE * M3G_CALIB_SIZE * sizeof(nj_s4));
    tris = (nj_gfx_triangle_cmd *)nj_host_alloc(
        vm, (nj_size)count * sizeof(*tris));
    tex = (nj_u1 *)nj_host_alloc(
        vm, (nj_size)M3G_CALIB_TEX * M3G_CALIB_TEX * 4u);
    if (!surf.pixels || !depth || !tris || !tex) goto done;
    memset(surf.pixels, 0, pixels);
    memset(depth, 0,
           (nj_size)M3G_CALIB_SIZE * M3G_CALIB_SIZE * sizeof(nj_s4));
    for (i = 0; i < (nj_u4)M3G_CALIB_TEX * M3G_CALIB_TEX; ++i) {
        tex[i * 4u + 0u] = (nj_u1)(0x40u + (i & 0x3Fu));
        tex[i * 4u + 1u] = (nj_u1)(0x80u + ((i >> 2) & 0x3Fu));
        tex[i * 4u + 2u] = (nj_u1)(0xC0u + ((i >> 4) & 0x3Fu));
        tex[i * 4u + 3u] = 0xFFu;
    }
    memset(tris, 0, (nj_size)count * sizeof(*tris));
    for (i = 0; i < M3G_CALIB_CELLS; ++i) {
        int cx = (int)(i % 32u);
        int cy = (int)(i / 32u);
        float x0 = (float)(cx * 4);
        float y0 = (float)(cy * 8);
        float x1 = x0 + 4.0f;
        float y1 = y0 + 8.0f;
        m3g_calib_triangle(&tris[i * 2u], x0, y0, x1, y0, x0, y1, tex);
        m3g_calib_triangle(&tris[i * 2u + 1u], x1, y0, x1, y1, x0, y1, tex);
    }
    memset(&packet, 0, sizeof(packet));
    packet.version = NJ_GFX_TRIANGLES_VERSION;
    packet.surface = &surf;
    packet.depth = depth;
    packet.depth_stride = surf.width;
    packet.x = 0;
    packet.y = 0;
    packet.width = M3G_CALIB_SIZE;
    packet.height = M3G_CALIB_SIZE;
    packet.triangles = tris;
    packet.count = count;
    if (nj_gfx_triangles_validate(&packet, &submitted)) {
        sw_us = m3g_calib_software(vm, &packet, tex);
        gpu_us = m3g_calib_native(vm, &packet);
        if (sw_us != 0u && gpu_us != 0xFFFFFFFFu) {
            /* Require a real margin: a near tie keeps the simpler software
             * path, because the transaction also costs thread handoffs and
             * cache traffic that this batch cannot see. */
            enabled = ((nj_u8)gpu_us * 100u < (nj_u8)sw_us * 85u);
        }
    }
done:
    if (surf.pixels) nj_host_free(vm, surf.pixels);
    if (depth) nj_host_free(vm, depth);
    if (tris) nj_host_free(vm, tris);
    if (tex) nj_host_free(vm, tex);
    if (gpu_us == 0xFFFFFFFFu) {
        nj_logf(vm, 2, "m3g: accel calibration: native backend declined "
                       "(software=%luus) -> software kept",
                (unsigned long)sw_us);
    } else {
        nj_logf(vm, 2, "m3g: accel calibration gpu=%luus software=%luus -> %s",
                (unsigned long)gpu_us, (unsigned long)sw_us,
                enabled ? "enabled" : "disabled (software is faster)");
    }
    return enabled;
}

static int jr_draw_accel(m3g_jr *r)
{
    m3g_triangle_collect c;
    m3g_jr collector;
    nj_gfx_triangles packet;
    nj_u4 submitted = 0u;
    int result = NJ_GFX_ACCEL_DECLINE;
    int deferred = 0;
    int journaled;
    const nj_port *port = r->vm->port;
    nj_gfx_triangles_fn draw;
    void *ud;
    if (!port) return 0;
    draw = r->hd_scale ? port->gfx_hd_triangles : port->gfx_triangles;
    ud = r->hd_scale ? port->gfx_hd_triangles_ud : port->gfx_triangles_ud;
    if (!draw || !r->sw.surf ||
        !r->sw.surf->pixels || !r->sw.z || r->sw.sprite || r->triangles) return 0;
    /* Ports that ask for auto-selection calibrate once, then keep whichever
     * path measured faster on this device. NJ_M3G_FORCE_ACCEL=1 is a debug
     * switch that skips the calibration and always takes the native path, so
     * the same binary can A/B the two renderers. */
    if (!r->hd_scale && port->gfx_triangles_auto) {
        if (r->vm->m3g_accel_auto == 0u) {
#if NJ_USE_LIBC
            const char *force = getenv("NJ_M3G_FORCE_ACCEL");
            if (force && force[0] && !(force[0] == '0' && !force[1])) {
                r->vm->m3g_accel_auto = 1u;
                nj_logf(r->vm, 2, "m3g: accel forced by NJ_M3G_FORCE_ACCEL");
            } else
#endif
            r->vm->m3g_accel_auto =
                (nj_u1)(m3g_calibrate(r->vm, r->sw.surf) ? 1u : 2u);
        }
        if (r->vm->m3g_accel_auto == 2u) return 0;
    }
    /* Queue into the journal only when the port can commit a whole list in
     * one transaction; otherwise keep the original synchronous callback.  A
     * resident-HD port marks its lists HD-only, so the 1x path stays exactly
     * the shipped synchronous one. */
    journaled = port->gfx_triangles_list != NULL &&
                (r->hd_scale ? port->gfx_hd_journal : !port->gfx_triangles_hd_only);
    memset(&c, 0, sizeof(c));
    collector = *r;
    collector.triangles = &c;
    collector.drawn = 0u;
    /* surf may point at r->scratch. It stays alive throughout this synchronous
     * call, and collection only reads it. All mutable mip state is in the copy. */
#if NJ_M3G_PROFILE
    double tw = m3g_now();
#endif
    jr_draw_walk(&collector);
#if NJ_M3G_PROFILE
    m3g_prof_init();
    ++m3g_prof.walks; m3g_prof.walk += m3g_now() - tw;
#endif
    memset(&packet, 0, sizeof(packet));
    packet.version = NJ_GFX_TRIANGLES_VERSION;
    packet.surface = r->sw.surf;
    packet.depth = r->sw.z;
    packet.depth_stride = r->sw.surf->width;
    packet.x = r->sw.vx; packet.y = r->sw.vy;
    packet.width = r->sw.vw; packet.height = r->sw.vh;
    packet.triangles = c.triangles;
    packet.count = c.count;
    if (!c.failed) {
        if (!c.count) {
            result = NJ_GFX_ACCEL_DONE; /* Clipped/culled/degenerate only. */
        } else {
            int roi = jr_triangle_roi(&packet);
            if (roi == 0) {
                result = NJ_GFX_ACCEL_DONE; /* Entire batch outside the clip. */
            } else if (roi > 0 &&
                       (journaled ? nj_gfx_triangles_validate_fast(&packet, &submitted)
                                  : nj_gfx_triangles_validate(&packet, &submitted))) {
#if NJ_M3G_PROFILE
                double ta = m3g_now();
#endif
                int queued = journaled ? m3g_journal_append(r, &packet) : 0;
                if (queued) {
                    /* The journal copied the commands; release the collector's
                     * array or every queued batch leaks one command block. */
                    nj_host_free(r->vm, c.triangles);
                    c.triangles = NULL;
                    deferred = 1;
                    result = NJ_GFX_ACCEL_DONE;
                } else {
                    /* Never submit out of order: commit what is queued first. */
                    if (journaled) m3g_journal_flush(r->vm, NJ_M3G_FLUSH_ORDER);
                    result = draw(ud, &packet, &submitted);
                }
#if NJ_M3G_PROFILE
                ++m3g_prof.appends; m3g_prof.append += m3g_now() - ta;
                if (journaled) {
                    if (queued) ++m3g_prof.journal_ok;
                    else ++m3g_prof.journal_fail;
                }
                if ((m3g_prof.appends % 600u) == 0u) m3g_prof_print("600");
#endif
            }
        }
    }
    if (c.triangles) nj_host_free(r->vm, c.triangles);
    if (result != NJ_GFX_ACCEL_DONE) return 0;
    /* Native submission is a work counter, not a software visibility query.
     * The callback contract requires submitted <= count; do not replay a DONE
     * transaction even if a broken backend misreports this profiling value. */
    if (!deferred) r->drawn += submitted <= c.count ? submitted : c.count;
    r->sw.tex = collector.sw.tex;
    r->sw.tex_w = collector.sw.tex_w;
    r->sw.tex_h = collector.sw.tex_h;
    r->sw.tex_bpp = collector.sw.tex_bpp;
    return 1;
}
#endif
