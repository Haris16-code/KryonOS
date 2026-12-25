/* ------------------------------------------------------------------ */
/* Image                                                               */
/* ------------------------------------------------------------------ */
/* An Image is { imgWidth, imgHeight, imgPixels ([I, ARGB8888), imgMutable }. */

static int img_dims(nj_vm *vm, nj_ref img, int *w, int *h)
{
    nj_field *fw, *fh;

    if (!img) {
        return 0;
    }
    /* These three fields are read for every Image on the blit path (the
     * renderer asks for the same Image dozens of times per draw), so resolve
     * them once per VM instead of hashing class/member/descriptor triples. */
    fw = nj_hot_field(vm, NJ_HF_IMG_W, NJ_C_IMAGE, F_IMG_W, D_INT);
    fh = nj_hot_field(vm, NJ_HF_IMG_H, NJ_C_IMAGE, F_IMG_H, D_INT);
    if (!fw || !fh) {
        return 0;
    }
    if (w) { *w = nj_field_read_int(vm, img, fw); }
    if (h) { *h = nj_field_read_int(vm, img, fh); }
    return 1;
}

/* Allocate a transparent-black Image of w x h, or NULL with an exception. */
/*
 * True when w*h pixels fit in a Java int[] length, which is what the
 * Image's pixel array has to be.  Without this check the pixel count is
 * computed in 32-bit arithmetic and wraps: Image.createImage(65536, 65536)
 * asked for a zero-length array and then the white-fill loop wrote 2^32
 * pixels past it.  A count that cannot be represented is an allocation the
 * device cannot satisfy, so it is an OutOfMemoryError, not an IAE.
 */
static int img_pixels_fit(int w, int h)
{
    return w > 0 && h > 0 &&
           (nj_u8)(nj_u4)w * (nj_u8)(nj_u4)h <= 0x7FFFFFFFu;
}

static nj_ref img_alloc_fmt(nj_vm *vm, int w, int h, int mutable, int fmt)
{
    nj_ref img;
    nj_ref px;
    nj_field *fw, *fh, *fp, *fm;
    nj_u4 mark;

    if (!vm) {
        return NULL;
    }
    if (w <= 0 || h <= 0) {
        (void)nj_throw(vm, "java/lang/IllegalArgumentException",
                       "image dimensions must be positive");
        return NULL;
    }
    if (!img_pixels_fit(w, h)) {
        (void)nj_throw_oom(vm);
        return NULL;
    }
    fw = nj_hot_field(vm, NJ_HF_IMG_W, NJ_C_IMAGE, F_IMG_W, D_INT);
    fh = nj_hot_field(vm, NJ_HF_IMG_H, NJ_C_IMAGE, F_IMG_H, D_INT);
    fp = nj_hot_field(vm, NJ_HF_IMG_PX, NJ_C_IMAGE, F_IMG_PX, D_INTARR);
    fm = fld(vm, NJ_C_IMAGE, F_IMG_MUT, D_BOOL, 0);
    if (!fw || !fh || !fp || !fm) {
        (void)nj_throw(vm, "java/lang/InternalError", "Image layout");
        return NULL;
    }
    mark = nj_root_mark(vm);
    img = nj_object_new(vm, NJ_C_IMAGE);
    if (!img) {
        nj_root_release(vm, mark);
        return NULL;
    }
    img = nj_root(vm, img);
    if (nj_root_mark(vm) != mark + 1u) {
        nj_root_release(vm, mark);
        (void)nj_throw_oom(vm);
        return NULL;
    }
    px = (fmt == NJ_PIXFMT_RGB565)
         ? nj_short_array_new(vm, (nj_u4)w * (nj_u4)h)
         : nj_int_array_new(vm, (nj_u4)w * (nj_u4)h);
    if (!px) {
        nj_root_release(vm, mark);
        return NULL;
    }
    px = nj_root(vm, px);
    if (nj_root_mark(vm) != mark + 2u) {
        nj_root_release(vm, mark);
        (void)nj_throw_oom(vm);
        return NULL;
    }
    if (mutable) {
        if (fmt == NJ_PIXFMT_RGB565) {
            nj_u2 *mp2 = (nj_u2 *)px->u.bytes;
            nj_size n = (nj_size)w * (nj_size)h, k;
            for (k = 0; k < n; k++) mp2[k] = 0xFFFFu;
        } else {
            nj_u4 *mp = (nj_u4 *)px->u.bytes;
            nj_size n = (nj_size)w * (nj_size)h, k;
            for (k = 0; k < n; k++) mp[k] = 0xFFFFFFFFu;
        }
    }
    nj_field_write_int(vm, img, fw, w);
    nj_field_write_int(vm, img, fh, h);
    nj_field_write_int(vm, img, fm, mutable ? 1 : 0);
    nj_field_write_ref(vm, img, fp, px);
    nj_root_release(vm, mark);
    return img;
}

static nj_ref img_alloc(nj_vm *vm, int w, int h, int mutable)
{
    return img_alloc_fmt(vm, w, h, mutable, NJ_PIXFMT_ARGB8888);
}

static inline int img_pixel_store(nj_vm *vm, nj_ref img, void **out_px,
                                  int *out_fmt, int *out_w, int *out_h)
{
    nj_field *fw = nj_hot_field(vm, NJ_HF_IMG_W, NJ_C_IMAGE, F_IMG_W, D_INT);
    nj_field *fh = nj_hot_field(vm, NJ_HF_IMG_H, NJ_C_IMAGE, F_IMG_H, D_INT);
    nj_field *fp = nj_hot_field(vm, NJ_HF_IMG_PX, NJ_C_IMAGE, F_IMG_PX, D_INTARR);
    nj_ref px;
    if (!fw || !fh || !fp) return 0;
    px = nj_field_read_ref(vm, img, fp);
    if (!px || px->kind != NJ_OBJ_ARRAY) return -1;
    if (px->aflags == NJ_ARRAY_T_SHORT) *out_fmt = NJ_PIXFMT_RGB565;
    else if (px->aflags == NJ_ARRAY_T_INT) *out_fmt = NJ_PIXFMT_ARGB8888;
    else return -1;
    *out_px = px->u.bytes;
    *out_w = nj_field_read_int(vm, img, fw);
    *out_h = nj_field_read_int(vm, img, fh);
    return 1;
}

/* Build a stack nj_image view over an Image for the blitters. */
int nj_midp_image_view(nj_vm *vm, nj_ref img, nj_image *out)
{
    int w = 0, h = 0, fmt = NJ_PIXFMT_ARGB8888;
    void *px = NULL;

    if (!img || !out) {
        return 0;
    }
    if (img_pixel_store(vm, img, &px, &fmt, &w, &h) <= 0 || w <= 0 || h <= 0) {
        return 0;
    }
    out->width = w;
    out->height = h;
    out->format = fmt;
    out->pixels = px;
    out->has_alpha = 0;
    return 1;
}

nj_ref nj_midp_image_new(nj_vm *vm, int w, int h, int mutable)
{
    return img_alloc(vm, w, h, mutable);
}

nj_ref nj_midp_image_new_screen_fmt(nj_vm *vm, int w, int h, int mutable)
{
    int fmt = (vm && vm->screen.format == NJ_PIXFMT_RGB565 &&
               vm->render_quality.scale <= 1 &&
               vm->render_quality.ssaa <= 1)
              ? NJ_PIXFMT_RGB565 : NJ_PIXFMT_ARGB8888;
    return img_alloc_fmt(vm, w, h, mutable, fmt);
}

nj_ref nj_midp_image_adopt(nj_vm *vm, nj_u4 *pixels, int w, int h)
{
    nj_ref img;
    nj_ref px;
    nj_field *fp;

    if (!vm || !pixels || w <= 0 || h <= 0) {
        return NULL;
    }
    img = img_alloc(vm, w, h, 0);
    if (!img) {
        return NULL;
    }
    fp = fld(vm, NJ_C_IMAGE, F_IMG_PX, D_INTARR, 0);
    px = fp ? nj_field_read_ref(vm, img, fp) : NULL;
    if (!px) {
        return NULL;
    }
    memcpy(px->u.bytes, pixels, (nj_size)w * (nj_size)h * sizeof(nj_u4));
    return img;
}

int nj_midp_image_size(nj_vm *vm, nj_ref image_obj, int *w, int *h)
{
    int rw = 0, rh = 0;

    if (!img_dims(vm, image_obj, &rw, &rh)) {
        return 0;
    }
    if (w) { *w = rw; }
    if (h) { *h = rh; }
    return 1;
}

nj_u4 *nj_midp_image_pixels(nj_vm *vm, nj_ref image_obj)
{
    nj_field *fp;
    nj_ref px;

    if (!image_obj) {
        return NULL;
    }
    fp = nj_hot_field(vm, NJ_HF_IMG_PX, NJ_C_IMAGE, F_IMG_PX, D_INTARR);
    px = fp ? nj_field_read_ref(vm, image_obj, fp) : NULL;
    if (!px || px->kind != NJ_OBJ_ARRAY || px->aflags != NJ_ARRAY_T_INT) {
        return NULL;
    }
    return (nj_u4 *)px->u.bytes;
}

/*
 * Expose an Image's Java int[] or short[] pixel store as an nj_surface
 * without copying: the rasterizer writes straight into the Java heap, which
 * is what makes double-buffered MIDlets cheap.  Public Images are ARGB8888;
 * Canvas and GameCanvas backing Images may use RGB565 where the display does.
 */
nj_surface *nj_midp_surface(nj_vm *vm, nj_ref image_obj, nj_surface *scratch)
{
    void *px = NULL;
    int w = 0, h = 0, fmt = NJ_PIXFMT_ARGB8888;
    int st;

    if (!vm || !scratch) {
        return NULL;
    }
    if (!image_obj) {
        return nj_midp_screen(vm);
    }
    st = img_pixel_store(vm, image_obj, &px, &fmt, &w, &h);
    if (st == 0 || w <= 0 || h <= 0) {
        (void)nj_throw(vm, "java/lang/NullPointerException", "image is null");
        return NULL;
    }
    if (st < 0 || !px) {
        (void)nj_throw(vm, "java/lang/IllegalStateException",
                       "image has no pixel store");
        return NULL;
    }
    scratch->pixels = px;
    scratch->width = w;
    scratch->height = h;
    if (fmt == NJ_PIXFMT_RGB565) {
        scratch->stride = w * 2;
        scratch->format = NJ_PIXFMT_RGB565;
        scratch->bpp = 2;
    } else {
        scratch->stride = w * 4;
        scratch->format = NJ_PIXFMT_ARGB8888;
        scratch->bpp = 4;
    }
    return scratch;
}

/* ================================================================== */
/* The framebuffer                                                     */
/* ================================================================== */
/*
 * The screen buffer belongs to the VM (host allocation) so that
 * nj_vm_destroy() releases it, and vm->screen views it.  nj_midp_screen()
 * creates it lazily: nothing is allocated during nj_vm_create() that a MIDlet
 * without a user interface would have to pay for.
 */
nj_surface *nj_midp_screen(nj_vm *vm)
{
    int w, h, fmt = NJ_PIXFMT;
    nj_u1 *buf;
    int bpp;

    if (!vm) {
        return NULL;
    }
    /*
     * Already up?  Ask the SURFACE, not the ownership flag.
     *
     * The original guard was `screen_pixels && screen.pixels == screen_pixels`,
     * which is only true when the runtime allocated the buffer itself.  With a
     * port-owned framebuffer screen_pixels is NULL, so the guard never fired:
     * the second caller fell through, skipped the w<=0 block (screen_w was now
     * set), and allocated a fresh private buffer over the top.  The first
     * caller got the port's memory and everyone after got a private copy, so
     * the runtime rendered into one buffer while the port presented the other -
     * a permanently black screen with no error anywhere.
     */
    if (vm->screen.pixels && vm->screen_w > 0 && vm->screen_h > 0) {
        return &vm->screen;
    }
    w = (int)vm->screen_w;
    h = (int)vm->screen_h;
    if (w <= 0 || h <= 0) {
        int pw = 0, ph = 0, pstride = 0;
        void *ppixels = NULL;
        if (vm->port && vm->port->display_init) {
            int pf = vm->port->display_init(vm->port->ud, &pw, &ph, &pstride,
                                            &ppixels);
            if (pf >= 0) {
                fmt = pf;
            }
        }
        w = (pw > 0) ? pw : NJ_SCREEN_WIDTH;
        h = (ph > 0) ? ph : NJ_SCREEN_HEIGHT;

        /*
         * USE THE PORT'S BUFFER.
         *
         * display_init() is not a way to ask for the screen size - it is how a
         * port publishes the framebuffer it wants drawn into, and the port
         * presents from exactly that memory (the headless port writes its PPM
         * frames from it, an ESP32 DMAs it to the panel, an Android port copies
         * it into the window).
         *
         * Allocating a second, private buffer here looks harmless and is the
         * worst possible failure: the runtime renders correctly into one
         * buffer, the port faithfully presents the other, and the screen is
         * black forever with no error anywhere.  It survived a long time
         * because every unit test reads the framebuffer through this function
         * rather than through the port.
         *
         * The port owns this memory and releases it in its shutdown hook, so
         * screen_pixels stays NULL to mark it as "not ours to free".
         */
        if (ppixels && pstride > 0) {
            int bpp0 = (fmt == NJ_PIXFMT_ARGB8888) ? 4
                       : ((fmt == NJ_PIXFMT_RGB888) ? 3 : 2);
            vm->screen_pixels = NULL;
            vm->screen.pixels = ppixels;
            vm->screen.width = w;
            vm->screen.height = h;
            vm->screen.stride = pstride;
            vm->screen.format = fmt;
            vm->screen.bpp = bpp0;
            vm->screen_w = (nj_u2)w;
            vm->screen_h = (nj_u2)h;
            goto screen_ready;
        }
    }
    if (vm->port) {
        if (vm->port->width > 0)  { w = vm->port->width; }
        if (vm->port->height > 0) { h = vm->port->height; }
    }
    bpp = (fmt == NJ_PIXFMT_ARGB8888) ? 4 : ((fmt == NJ_PIXFMT_RGB888) ? 3 : 2);
    buf = (nj_u1 *)nj_host_alloc(vm, (nj_size)w * (nj_size)h * (nj_size)bpp);
    if (!buf) {
        return NULL;
    }
    vm->screen_pixels = buf;
    vm->screen.pixels = buf;
    vm->screen.width = w;
    vm->screen.height = h;
    vm->screen.stride = w * bpp;
    vm->screen.format = fmt;
    vm->screen.bpp = bpp;
    vm->screen_w = (nj_u2)w;
    vm->screen_h = (nj_u2)h;

screen_ready:
    /*
     * What can this device do?  Ports describe themselves through the port
     * struct and the pixel format; Canvas.hasPointerEvents() and friends read
     * the answer back from these bits.
     */
    vm->midp_flags = 0u;
    if (vm->port && vm->port->input_poll) {
        vm->midp_flags |= NJ_MIDP_HAS_POINTER;
    }
    vm->midp_flags |= NJ_MIDP_HAS_SOFTKEYS;
    if (fmt == NJ_PIXFMT_ARGB8888) {
        vm->midp_flags |= NJ_MIDP_SUPPORTS_ALPHA;
    }
    if (!vm->fonts.initialized) {
        nj_fontset_init(&vm->fonts);
    }
    return &vm->screen;
}

void nj_midp_repaint(nj_vm *vm)
{
    if (vm) {
        vm->repaint_pending = NJ_MIDP_REPAINT_FRESH;
    }
}

/*
 * A full-screen, opaque Canvas at an integer render scale already holds the
 * finished frame in its own physical companion: every draw in paint() was
 * expanded into it as it happened.  Expanding that same logical image into
 * the screen's companion a second time is what it costs to copy the frame at
 * 8x - measured at 6.8 ms of a 9.2 ms frame for a full-screen 2D title - and
 * it cannot change a pixel, because at an integer scale the nearest-sample
 * expansion of a composite equals the composite of the expansions, and the
 * canvas is opaque, so nothing under it can show through.
 *
 * Anything that makes the two pictures differ opts out: a canvas that does
 * not cover the screen, a translucent canvas (the present blit would blend
 * it over the screen's pixels), asset filtering (the filter is applied per
 * draw, not to the composite), SSAA (the screen companion is the supersampled
 * one that gets resolved), direct video (drawn over the canvas afterwards)
 * and a port without display_hd.  The old path also remains the fallback if
 * the canvas turns out to have no companion at the frame's scale.
 */
static int present_canvas_opaque(const nj_image *view)
{
    int y, x;

    if (view->format != NJ_PIXFMT_ARGB8888) {
        return 1;
    }
    for (y = 0; y < view->height; ++y) {
        const nj_u4 *row = view->pixels +
                            (nj_size)y * (nj_size)view->width;
        for (x = 0; x < view->width; x += 8) {
            int n = view->width - x;
            if (n >= 8) {
                nj_u4 a = (row[x] & 0xff000000u) & (row[x + 1] & 0xff000000u) &
                          (row[x + 2] & 0xff000000u) & (row[x + 3] & 0xff000000u);
                nj_u4 b = (row[x + 4] & 0xff000000u) & (row[x + 5] & 0xff000000u) &
                          (row[x + 6] & 0xff000000u) & (row[x + 7] & 0xff000000u);
                if ((a & b) != 0xff000000u) {
                    return 0;
                }
            } else {
                int i;
                for (i = 0; i < n; ++i) {
                    if ((row[x + i] & 0xff000000u) != 0xff000000u) {
                        return 0;
                    }
                }
            }
        }
    }
    return 1;
}

static int present_canvas_direct(nj_vm *vm, const nj_surface *scr,
                                 const nj_image *view)
{
#if !NJ_PRESENT_CANVAS_DIRECT
    (void)vm; (void)scr; (void)view;
    return 0;
#else
    if (!vm->port || !vm->port->display_hd) {
        return 0;
    }
    /* Only a presenter that consumes the surface it is handed can show the
     * Canvas companion.  The Vulkan resident blits the screen mirror it
     * adopted and uploads only what the mirror sync reported as touched, so
     * handing it another surface is outside its contract: there the VM keeps
     * the second expansion and the frame is unchanged from 0.5.54. */
    if (!vm->port->hd_present_any_surface) {
        return 0;
    }
    /* A GPU-resident presenter owns its physical target between presents.
     * Even a port that advertises hd_present_any_surface must not receive a
     * foreign Canvas companion until that presentation path has its own
     * device regression coverage; otherwise a Canvas whose companion lost a
     * layer (the 0.6.0 HUD flicker) would be presented as-is. */
    if (vm->port->hd_present_gpu) {
        return 0;
    }
    if (vm->render_quality.scale < 2 || vm->render_quality.ssaa != 1) {
        return 0;
    }
    /* The FSR2 post pass owns the frame it uploads and upsamples; handing it a
     * surface it did not produce is what 0.5.55 got wrong, so keep the screen
     * mirror path there until the combination is verified on a device. */
    if (vm->render_quality.fsr2) {
        return 0;
    }
    /* The Canvas' own companion already holds the sampled pixels: the sampler
     * ran while paint() drew into it, and the fallback copy of a k-sized
     * companion into the screen mirror is a plain 1:1 row copy.  Presenting
     * the companion directly therefore gives the same frame whatever sampler
     * is configured. */
    if (view->width != scr->width || view->height != scr->height) {
        return 0;
    }
    return present_canvas_opaque(view);
#endif
}

void nj_midp_present(nj_vm *vm)
{
    int video_active;
    int direct = 0;
    nj_image direct_view;

    if (!vm) {
        return;
    }
    /* Publish every deferred 3D batch before the frame is read. */
    nj_m3g_flush_why(vm, NJ_M3G_FLUSH_PRESENT);
    /* Safety net for frames the runner did not paint itself: the Alert
     * timeout still fires at the frame boundary. */
    alert_frame_check(vm);
    /* Queried before the canvas blit: a presented Canvas must not take the
     * direct path while a video overlay is drawn over it afterwards. */
    video_active = nj_media_video_overlay(vm);
    {
        /*
         * Mirror the current Canvas' buffer onto the screen HERE, at the frame
         * boundary, rather than at the end of nj_midp_paint().  A title may
         * keep the Graphics that paint() handed it and go on drawing with it
         * after returning; a blit taken at the end of paint() can never show
         * that drawing, and the pixels it wrote are then overwritten by the
         * next paint.  合金弹头2013BT版_678 loses its foreground scenery layer
         * on alternate frames for exactly that reason.
         *
         * canvas_ensure_buffer() is deliberately not called: a present must not
         * change the canvas' geometry, it only shows what is already there.
         */
        nj_ref cur = nj_midp_current(vm);

        if (cur && isa(vm, cur, NJ_C_CANVAS) && !isa(vm, cur, NJ_C_GAMECANVAS)
            && vm->screen.pixels) {
            nj_surface *scr = nj_midp_screen(vm);
            nj_ref buf = rget(vm, cur, NJ_C_CANVAS, F_C_BUFFER, D_IMAGE);
            nj_image view;

            if (scr && buf && nj_midp_image_view(vm, buf, &view)) {
                int unchanged = (!vm->painted_in_frame && !video_active &&
                                 cur == vm->present_canvas &&
                                 vm->gfx_calls == vm->present_gfx_calls &&
                                 vm->heap.gc_count == vm->present_gc &&
                                 view.width == vm->present_w &&
                                 view.height == vm->present_h &&
                                 vm->render_quality.scale <= 1 &&
                                 vm->render_quality.ssaa <= 1);
                if (unchanged && vm->port && vm->port->display_idle) {
                    vm->port->display_idle(vm->port->ud);
                    return;
                }
                if (!unchanged) {
                    nj_gfx blit;
                    direct = !video_active && present_canvas_direct(vm, scr, &view);
                    nj_midp_gfx_init(vm, &blit, scr);
                    if (direct) {
                        /* Only the logical screen; the physical frame is the
                           canvas' own companion, presented below. */
                        direct_view = view;
                        blit.mirror = NULL;
                    }
                    nj_gfx_draw_image(&blit, &view, 0, 0, 0, 0, view.width,
                                      view.height);
                    vm->present_canvas = cur;
                    vm->present_gfx_calls = vm->gfx_calls;
                    vm->present_gc = vm->heap.gc_count;
                    vm->present_w = view.width;
                    vm->present_h = view.height;
                }
            }
        } else {
            vm->present_canvas = NULL;
        }
    }
    /*
     * Direct video (MMAPI VideoControl, USE_DIRECT_VIDEO): the movie is not
     * part of the Canvas' own paint(); it is drawn over the display after the
     * Canvas content and before the port presents, which is where a handset's
     * video overlay also sits.  A no-op unless a started video Player asked
     * for it and this displayable is the Canvas it registered.
     */
    /* A producer-owned GameCanvas cannot change the committed screen between
     * flushes. Keep input/audio/frame pacing and the host HUD ticking, without
     * making the port compare the same large framebuffer on every VM slice.
     * Ordinary Canvas and legacy GameCanvas still require their old presents;
     * direct video also bypasses this optimization. Ports opt in explicitly. */
    if (vm->port && vm->port->display_idle && !video_active &&
        !vm->painted_in_frame && (vm->app_painted & 2u)) {
        nj_ref current = nj_midp_current(vm);
        if (current && isa(vm, current, NJ_C_GAMECANVAS)) {
            vm->port->display_idle(vm->port->ud);
            return;
        }
    }
    if (vm->render_quality.scale > 1 || vm->render_quality.ssaa > 1) {
        if (direct && nj_midp_hd_present_image(vm, &direct_view)) {
            return;
        }
        if (direct) {
            /* The canvas had no companion at the frame's scale after all (a
               quality change or a failed resident sync): expand it now. */
            nj_surface *scr = nj_midp_screen(vm);
            nj_gfx blit;
            nj_midp_gfx_init(vm, &blit, scr);
            nj_gfx_draw_image(&blit, &direct_view, 0, 0, 0, 0,
                              direct_view.width, direct_view.height);
        }
        if (nj_midp_hd_present(vm)) {
            return;
        }
    }
    if (vm->port && vm->port->display_present && vm->screen.pixels) {
        vm->port->display_present(vm->port->ud, 0, 0, vm->screen.width,
                                  vm->screen.height);
    }
}

nj_fontset *nj_midp_fonts(nj_vm *vm)
{
    if (!vm) {
        return NULL;
    }
    if (!vm->fonts.initialized) {
        nj_fontset_init(&vm->fonts);
    }
    return &vm->fonts;
}

const nj_font *nj_midp_font_for(nj_vm *vm, nj_ref font_obj)
{
    int style, size;

    if (!vm) {
        return NULL;
    }
    if (!vm->fonts.initialized) {
        nj_fontset_init(&vm->fonts);
    }
    if (!font_obj) {
        return nj_fontset_get(&vm->fonts, NJ_FONT_SIZE_MEDIUM,
                              NJ_FONT_STYLE_PLAIN);
    }
    style = (int)fget_hot(vm, font_obj, NJ_HF_FONT_STYLE, NJ_C_FONT,
                          F_FONT_STYLE, D_INT);
    size = (int)fget_hot(vm, font_obj, NJ_HF_FONT_SIZE, NJ_C_FONT,
                         F_FONT_SIZE, D_INT);
    return nj_fontset_get(&vm->fonts, size, style);
}
