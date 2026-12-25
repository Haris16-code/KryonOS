/* The companion walks the same clipped geometry once, independently of
 * native collection/decline/queue replay. Leave the authoritative counters,
 * borrowed logical depth and CPU/native target untouched. */
static int jr_hd_target(m3g_jr *r, m3g_jr *hd)
{
    nj_render_mirror *m;
    m3g_hd_depth *d;
    if (!r->sw.surf || !r->sw.z || !(m = nj_midp_hd_target(r->vm, r->sw.surf))) return 0;
    d = m3g_hd_depth_get(r->vm, r->hd_self, m->target);
    if (!d) {
        nj_midp_hd_invalidate(r->vm, r->sw.surf);
        return 0;
    }
    if (d->fresh) {
        /* Enabling or recovering a mirror midway through a binding must
         * preserve occlusion from geometry already present in logical Z. */
        int k = m->scale;
        for (int y = 0; y < r->sw.surf->height; ++y) {
            nj_s4 *row = d->keys + (nj_size)y * k * d->width;
            const nj_s4 *z = r->sw.z + (nj_size)y * r->sw.surf->width;
            for (int x = 0; x < r->sw.surf->width; ++x)
                for (int i = 0; i < k; ++i) row[x*k+i] = z[x];
            for (int i = 1; i < k; ++i)
                memcpy(row + (nj_size)i*d->width, row, (nj_size)d->width * sizeof(*row));
        }
        d->fresh = 0;
        ++r->vm->hd_depth_epoch;
    }
    *hd = *r;
    hd->sw.surf = m->target;
    hd->sw.z = d->keys;
    hd->hd_scale = m->scale;
    /* The physical material feeds the software sampler and both GPU packets.
     * Java's Texture2D still supplies the filter and mip policy for readback. */
    hd->hd_pixel_art = m->smooth_assets == NJ_ASSET_PIXEL_ART;
    if (m->smooth_assets != NJ_ASSET_NEAREST && m->smooth_assets != NJ_ASSET_PIXEL_ART)
        hd->sw.filt_image = 209; /* FILTER_LINEAR */
    hd->sw.vx *= m->scale; hd->sw.vy *= m->scale;
    hd->sw.vw *= m->scale; hd->sw.vh *= m->scale;
    /* Depth offset is specified in logical viewport pixels. */
    hd->sw.depth_factor *= (float)m->scale;
    return 1;
}

/* A queued physical batch holds mirror pixels by pointer and imports them at
 * flush time; software writers must therefore commit first.  The walkers that
 * write pixels on the CPU (jr_hd_mesh fallback, jr_sprite) run on the logical
 * walker, whose hd_scale is 0, so the journal is what decides the target. */
static void jr_hd_flush_queued(m3g_jr *r)
{
#if NJ_ENABLE_GFX_ACCEL
    const nj_port *port = r->vm->port;
    if (port && port->gfx_hd_journal && r->vm->m3g_journal)
        m3g_journal_flush(r->vm, NJ_M3G_FLUSH_SOFTWARE);
#else
    (void)r;
#endif
}

/* A resident backend owns the HD target between CPU accesses.  Flush the
 * queued GPU batches so they are ordered before this CPU write, then export
 * the GPU result into the CPU target: the writes that follow land on top of
 * it, and the next GPU batch imports them back instead of overwriting them. */
static int jr_hd_sync(m3g_jr *r)
{
    nj_render_mirror *m;
    if (!r->sw.surf || !(m = nj_midp_hd_target(r->vm, r->sw.surf)) || !m->sync) return 1;
    /* The CPU owns the pixels: exporting now would overwrite its frame. */
    if (m->cpu_final) return 1;
    return m->sync(m->sync_ud, m->target) ? 1 : 0;
}

static int jr_hd_mesh(m3g_jr *r)
{
    m3g_jr hd;
    if (jr_hd_target(r, &hd)) {
        nj_render_mirror *mirror = nj_midp_hd_target(r->vm, r->sw.surf);
        /* hd is a copy that walks the physical target, so its triangle counter
         * starts at the logical count and must be folded back: --stats and the
         * HD triangle counter used to report only logical raster work. */
        nj_u4 base = r->drawn;
        /* A frame starts with the GPU copy authoritative; only the CPU
         * rasteriser paths below hand the pixels to the CPU. */
        if (mirror) mirror->cpu_final = 0;
#if NJ_ENABLE_FSR2
        /* Only a real temporal capture needs the queued batch committed first;
         * flushing for every HD pass would defeat the journal batching. */
        if (r->vm->render_quality.fsr2) jr_hd_flush_queued(r);
        hd.hd_temporal = r->vm->render_quality.fsr2 && m3g_temporal_mesh(&hd);
        /* A live capture must visit each original face exactly once. When the
         * binding falls back, draw it through the configured HD backend. */
        if (hd.hd_temporal) {
            jr_draw_walk(&hd);
            if (mirror) mirror->cpu_final = 1;
            r->drawn += hd.drawn - base;
            return 1;
        }
#endif
#if NJ_ENABLE_GFX_ACCEL
        if (jr_draw_accel(&hd)) {
            r->drawn += hd.drawn - base;
            return 1;
        }
#endif
        jr_hd_flush_queued(r);
        jr_hd_sync(r);
        jr_draw_walk(&hd);
        if (mirror) mirror->cpu_final = 1;
        r->drawn += hd.drawn - base;
        return 1;
    }
#if NJ_ENABLE_FSR2
    if (r->vm->render_quality.fsr2) m3g_temporal_invalidate(r->vm);
#endif
    return 0;
}

/* Stack scratch lives only across this synchronous walk. No borrowed
 * texture, Java reference or band job survives return to the VM. */
static void jr_draw_batched(m3g_jr *r)
{
    m3g_batch batch;
    batch.sw = &r->sw;
    batch.textured = r->sw.tex && r->tpos;
    batch.twosided = r->twosided;
    batch.count = 0;
    r->batch = &batch;
    jr_draw_walk(r);
    r->drawn += sw_batch_flush(r->vm, &batch);
    r->batch = NULL;
}

static void jr_draw_software(m3g_jr *r)
{
    /* Per-triangle mip selection mutates the sampler. Keep it, feedback
     * textures and backend callbacks on their immediate paths. */
    if (r->vm->port && r->vm->port->parallel_for && r->sw.surf &&
        !r->sw.sprite && !r->hd_scale &&
        !(r->sw.mips && (r->sw.filt_level == 209 || r->sw.filt_level == 210)) &&
        (r->nstrip > 1 || r->icount >= 6 || r->pcount >= 6) &&
#if NJ_ENABLE_GFX_ACCEL
        !r->vm->port->gfx_raster && !r->triangles &&
#endif
        !sw_texture_aliases_target(&r->sw)) {
        jr_draw_batched(r);
    } else {
        jr_draw_walk(r);
    }
}

static nj_u4 jr_draw(m3g_jr *r)
{
    int hd = 0;
    if (r->vm->render_quality.scale > 1 || r->vm->render_quality.ssaa > 1 ||
        r->vm->render_quality.fsr2) {
#if NJ_ENABLE_GFX_ACCEL
        if (r->vm->port && r->vm->port->gfx_hd_triangles && !r->vm->port->gfx_hd_journal &&
            nj_m3g_pending(r->vm))
            m3g_journal_flush(r->vm, NJ_M3G_FLUSH_ORDER);
#endif
        hd = jr_hd_mesh(r);
    }
#if NJ_ENABLE_GFX_ACCEL
    /* Spend a native transaction on the visible target. Keep the original
     * logical raster for Java observers instead of issuing two GPU readbacks. */
    if ((hd && r->vm->port && r->vm->port->gfx_hd_triangles) || !jr_draw_accel(r)) {
        /* A journaled frame must stay ordered: commit queued draws before the
         * software path writes the same target for this call. */
        if (r->vm->m3g_journal && !(hd && r->vm->port && r->vm->port->gfx_hd_journal))
            m3g_journal_flush(r->vm, NJ_M3G_FLUSH_SOFTWARE);
        jr_draw_software(r);
    }
#else
    (void)hd;
    jr_draw_software(r);
#endif
    /* Commit counters exactly once, including collection failures and DECLINE.
     * No callback means the original software visibility count is unchanged. */
    r->vm->tris += (nj_u8)r->drawn;
    r->vm->m3g_renders++;
    return r->drawn;
}
