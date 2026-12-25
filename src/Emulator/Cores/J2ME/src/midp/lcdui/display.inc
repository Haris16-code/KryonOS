/* ================================================================== */
/* nj_midp_paint - one frame                                           */
/* ================================================================== */
static nj_status nj_midp_paint_body(nj_vm *vm);

/*
 * A paint is atomic, and it may block: a title that loads assets from paint()
 * sleeps between the reads.  While that sleep runs, vm_invoke()'s pump offers
 * a frame (nj_midp_frame() refuses it while vm->paint_active is set), and a
 * title whose paint state machine is advanced twice hangs itself - see the
 * comment at the field in nj_internal.h and
 * docs/notes/2026-10-27-street-fighter-loader-hang.md.
 *
 * The flag is saved and restored rather than cleared so a synchronous paint
 * requested from a UI callback (serviceRepaints) nests correctly.
 */
nj_status nj_midp_paint(nj_vm *vm)
{
    nj_status st;
    nj_u1 prev;
    nj_thread *prev_owner;

    if (!vm) {
        return NJ_ERR;
    }
    prev = vm->paint_active;
    prev_owner = vm->paint_owner;
    vm->paint_owner = vm->cur;
    vm->paint_active = 1u;
    st = nj_midp_paint_body(vm);
    vm->paint_active = prev;
    vm->paint_owner = prev_owner;
    if (st == NJ_OK && vm->fresh_paint &&
        vm->fresh_paint_ref == nj_midp_current(vm)) {
        /* An explicit paint of the newly current Displayable (a title's own
         * serviceRepaints() right after setCurrent, or a caller that paints
         * once for itself) satisfies the pending first-paint request. */
        vm->fresh_paint = 0u;
        vm->fresh_paint_ref = 0;
    }
    if (prev == 0u) {
        /* A serviceRepaints() caller on another thread was waiting for this
         * paint; it may continue after the attempt - including a failed one,
         * or the waiter would park for ever (都市赛车6火线追击_2230 exhausted
         * the scheduler this way and showed a black screen). */
        nj_vm_paint_done(vm);
    }
    return st;
}

static nj_status nj_midp_paint_body(nj_vm *vm)
{
    int show_only;

    if (!vm) {
        return NJ_ERR;
    }
    vm->paints++;
    /* Remember that this frame has been painted: the runner paints on top of
     * whatever the application did only when the application did not paint
     * itself (see the frame hook in nj_lib_midlet.c). */
    if (vm->in_paint) {
        vm->app_painted |= 1u;   /* serviceRepaints() asked for this one */
        vm->app_painted_frame = 1u;
    }
    vm->painted_in_frame = 1u;
    /* Consume this request before callbacks: repaint() from paint/showNotify
     * belongs to a later cycle and must survive this paint's return. */
    show_only = vm->repaint_pending == NJ_MIDP_REPAINT_SHOW;
    vm->repaint_pending = 0u;
    nj_ref d;
    nj_surface *scr;
    nj_ref buf = NULL;
    nj_surface buf_surf;
    int w, h;

    /* An Alert timeout that came due since the last frame is the frame-pump
     * equivalent of the reference timer thread waking up on the event
     * thread: dismiss before this frame paints, so the restored screen is
     * what the frame shows. */
    alert_frame_check(vm);
    scr = nj_midp_screen(vm);
    if (!scr) {
        return NJ_ERR;
    }
    d = nj_midp_current(vm);
    if (!d) {
        nj_surface_fill(scr, 0xFF000000u);
        nj_midp_hd_invalidate(vm, scr);
        return NJ_OK;
    }
    w = scr->width;
    h = scr->height;

    if (isa(vm, d, NJ_C_CANVAS) && !isa(vm, d, NJ_C_GAMECANVAS)) {
        nj_ref g;
        buf = canvas_ensure_buffer(vm, d, w, h);
        if (!buf) {
            nj_clear_exception(vm);
            return NJ_ERR;
        }
        /*
         * The application draws into its own buffer through a Graphics that
         * targets it; paint() is abstract on Canvas, so a subclass that does
         * not implement it gets AbstractMethodError rather than a silent blank
         * frame.
         */
        g = frame_graphics(vm, buf);
        if (!g) {
            return NJ_ERR;   /* names the class; not a silent blank frame */
        }
        {
            int why = 0;
            if (!canvas_call_paint_rooted(vm, d, g, &why)) {
                /*
                 * Leave a real exception pending if there is one: paint() is
                 * abstract on Canvas, so "method not implemented" is exactly
                 * what the caller must see.
                 *
                 * If there is NO exception, do not invent one.  The old code
                 * fabricated "AbstractMethodError: paint" here for any failure,
                 * including ones that have nothing to do with abstractness -
                 * which sent a whole debugging session after the wrong bug.
                 * Say what is actually known instead: the class and the
                 * nj_status the call returned (NJ_ERR_HALT, NJ_ERR_NOMEM, ...)
                 * are the two facts that discriminate the real causes.
                 *
                 * NJ_ERR_HALT (-3) is not a paint failure at all: it means the
                 * RUN is ending (the frame budget ran out while this paint was
                 * in flight, run_frame_hook returned stop and vm_invoke
                 * abandoned the call).  Fabricating a RuntimeException there
                 * made 火影忍者汉化版_10735 report "exception escaped into the
                 * frame loop" on a normal, successful run - a fault where none
                 * exists, at teardown, after the last frame.  Report it as the
                 * benign stop it is and leave no exception for the caller.
                 */
                if (why == NJ_ERR_HALT) {
                    if (vm->exception) {
                        nj_clear_exception(vm);
                    }
                    return NJ_OK;
                }
                if (!vm->exception) {
                    char mbuf[192];
                    nj_u4 n = 0u;
                    const char *q = "paint() on ";
                    const char *c = (d && d->cls) ? d->cls->name : "?";
                    const char *t = " failed without raising an exception (status ";
                    char num[16];
                    int ni = 0;
                    int v = why;
                    while (*q && n + 1u < sizeof(mbuf)) { mbuf[n++] = *q++; }
                    while (*c && n + 1u < sizeof(mbuf)) { mbuf[n++] = *c++; }
                    while (*t && n + 1u < sizeof(mbuf)) { mbuf[n++] = *t++; }
                    if (v < 0) {
                        if (n + 1u < sizeof(mbuf)) { mbuf[n++] = '-'; }
                        v = -v;
                    }
                    if (v == 0) {
                        num[ni++] = '0';
                    }
                    while (v > 0 && ni < (int)sizeof(num)) {
                        num[ni++] = (char)('0' + (v % 10));
                        v /= 10;
                    }
                    while (ni > 0 && n + 1u < sizeof(mbuf)) {
                        mbuf[n++] = num[--ni];
                    }
                    if (n + 2u < sizeof(mbuf)) { mbuf[n++] = ')'; }
                    mbuf[n] = '\0';
                    (void)nj_throw(vm, "java/lang/RuntimeException", mbuf);
                }
                return NJ_ERR;
            }
        }
        /*
         * Nokia CanvasItem overlays are composited onto the same backing
         * image after the canvas paint, so items draw on top of it.
         */
        nj_nokia_paint_canvas_items(vm, d, buf);
        /*
         * No blit here.  The buffer is mirrored onto the screen by
         * nj_midp_present() at the frame boundary, because a title may keep
         * drawing through the Graphics paint() was given after it returns.
         */
    } else if (isa(vm, d, NJ_C_GAMECANVAS)) {
        /* A flush can precede the queued first paint. The producer may
         * already be drawing the next map, even outside a partial flush.
         * Deliver visibility callbacks without recopying that buffer. */
        if (show_only && (vm->app_painted & 2u)) {
            (void)canvas_visible(vm, d);
            nj_clear_exception(vm);
            return NJ_OK;
        }
        /*
         * The game package owns GameCanvas; this is only the fallback path for
         * a GameCanvas subclass that implements paint() too.
         */
        buf = canvas_ensure_buffer(vm, d, w, h);
        if (buf) {
            nj_ref g = frame_graphics(vm, buf);
            if (g) {
                (void)canvas_call_paint_rooted(vm, d, g, NULL);
                nj_clear_exception(vm);
                nj_nokia_paint_canvas_items(vm, d, buf);
            }
            if (nj_midp_surface(vm, buf, &buf_surf)) {
                nj_gfx blit;
                nj_image view;
                if (nj_midp_image_view(vm, buf, &view)) {
                    nj_midp_gfx_init(vm, &blit, scr);
                    nj_gfx_draw_image(&blit, &view, 0, 0, 0, 0, view.width,
                                      view.height);
                }
            }
        } else {
            nj_clear_exception(vm);
        }
    } else {
        /* An Image is a legitimate paint target for the built-in renderers. */
        buf = canvas_ensure_buffer(vm, d, w, h);
        if (!buf) {
            nj_clear_exception(vm);
            return NJ_ERR;
        }
        if (nj_midp_surface(vm, buf, &buf_surf)) {
            nj_gfx g;
            nj_image view;
            nj_midp_gfx_init(vm, &g, &buf_surf);
            displayable_render(vm, &g, d);
            /* A Screen has no buffer field of its own - canvas_ensure_buffer
             * returns a fresh image for it - so the screen must be updated
             * here, before the temporary is dropped. */
            if (nj_midp_image_view(vm, buf, &view)) {
                nj_gfx blit;
                nj_midp_gfx_init(vm, &blit, scr);
                nj_gfx_draw_image(&blit, &view, 0, 0, 0, 0, view.width,
                                  view.height);
            }
        }
    }
    return NJ_OK;
}

/* ================================================================== */
/* Display                                                             */
/* ================================================================== */
nj_ref nj_midp_display(nj_vm *vm)
{
    nj_ref d;

    if (!vm) {
        return NULL;
    }
    if (vm->display) {
        return vm->display;
    }
    d = nj_object_new(vm, NJ_C_DISPLAY);
    if (!d) {
        return NULL;   /* the pending exception names the class */
    }
    rput(vm, d, NJ_C_DISPLAY, F_DISP_CUR, D_DISPLAY, NULL);
    rput(vm, d, NJ_C_DISPLAY, F_DISP_ALERT, D_DISPLAY, NULL);
    rputs(vm, NJ_C_DISPLAY, "sDisplay", D_DISPLAYS, d);
    vm->display = d;
    return d;
}

nj_ref nj_midp_current(nj_vm *vm)
{
    nj_ref d;

    if (!vm) {
        return NULL;
    }
    if (vm->current_displayable) {
        return vm->current_displayable;
    }
    d = nj_midp_display(vm);
    if (!d) {
        return NULL;
    }
    return rget(vm, d, NJ_C_DISPLAY, F_DISP_CUR, D_DISPLAY);
}

/* Tell the outgoing Canvas it is no longer visible. */
static void displayable_hide(nj_vm *vm, nj_ref d)
{
    if (!d) {
        return;
    }
    if (isa(vm, d, NJ_C_CANVAS) &&
        fget(vm, d, NJ_C_CANVAS, F_C_VISIBLE, D_BOOL)) {
        (void)canvas_call(vm, d, "hideNotify", 0, NULL);
        fput(vm, d, NJ_C_CANVAS, F_C_VISIBLE, D_BOOL, 0);
        fput(vm, d, NJ_C_CANVAS, F_C_PRESSED, D_BOOL, 0);
        if (vm->exception) {
            nj_clear_exception(vm);
        }
    }
}

nj_status nj_midp_set_current(nj_vm *vm, nj_ref d)
{
    nj_ref disp;
    int gamecanvas;

    if (!vm) {
        return NJ_ERR;
    }
    disp = nj_midp_display(vm);
    if (!disp) {
        return NJ_ERR;
    }
    gamecanvas = d && isa(vm, d, NJ_C_GAMECANVAS);
    {
        nj_ref old = nj_midp_current(vm);
        if (old && old != d) {
            displayable_hide(vm, old);
        }
        if (old != d) {
            /* A new screen must not inherit the previous game's flush rate. */
            vm->app_painted = 0u;
            vm->app_paint_idle = 0u;
            vm->app_paint_period = 0u;
            /* A pending repaint of the outgoing screen belongs to it. */
            if (gamecanvas) vm->repaint_pending = 0u;
        }
    }
    rput(vm, disp, NJ_C_DISPLAY, F_DISP_CUR, D_DISPLAY, d);
    vm->current_displayable = d;
    vm->fresh_paint = 1u;
    vm->fresh_paint_ref = d;
    if (vm->port != NULL && vm->port->async_show) {
        /* Queue a handset-style show event.  d is rooted through
         * vm->current_displayable until delivery (or replacement). */
        vm->show_pending = 1u;
        vm->show_ref = d;
    }
    /*
     * Deliver the first sizeChanged() while the MIDlet thread that called
     * setCurrent() still owns the stack.  This is what a handset does: the
     * Canvas is already screen-sized when setCurrent() returns, and games such
     * as NeonRunner depend on that callback landing before their own game
     * thread starts running.  A title that throws here (some assume state that
     * only exists after startApp() returns) keeps the old lazy delivery: the
     * exception is dropped and canvas_visible() retries on the first paint.
     */
    if (isa(vm, d, NJ_C_CANVAS) &&
        !fget(vm, d, NJ_C_CANVAS, F_C_VISIBLE, D_BOOL) &&
        !canvas_deliver_size(vm, d)) {
        nj_clear_exception(vm);
    }
    /*
     * showNotify() is deliberately NOT delivered here.
     *
     * On a real device setCurrent() returns before the Displayable is shown:
     * showNotify() arrives later, on the event thread, and the first paint
     * follows it.  Delivering it synchronously made the Canvas "visible" the
     * instant setCurrent() returned, which changes what the MIDlet is allowed
     * to do next - Displayable.setFullScreenMode() must throw
     * IllegalStateException while the Displayable is visible, so
     *
     *     Display.getDisplay(this).setCurrent(canvas);
     *     canvas.setFullScreenMode(true);
     *
     * threw during construction for 开心农场.  That sequence is legal on the
     * phones these titles were written for, and there is no other way to ask
     * for full screen before the first frame.
     *
     * The paint path calls canvas_visible() before paint(), so showNotify()
     * still runs first - it just runs on the frame that shows the Canvas
     * rather than inside setCurrent().
     */
    /* Keep a real repaint queued by sizeChanged(), or by the application
     * before it reselected this same canvas. A later repaint() replaces
     * SHOW with FRESH through nj_midp_repaint(). */
    if (vm->current_displayable != d) return NJ_OK;
    if (gamecanvas) {
        if (!vm->repaint_pending) vm->repaint_pending = NJ_MIDP_REPAINT_SHOW;
    } else {
        nj_midp_repaint(vm);
    }
    c_paint_now(vm);
    return NJ_OK;
}

NJFN(disp_getDisplay)
{
    nj_ref d = nj_midp_display(vm);
    if (!d) {
        return new_failed(vm);
    }
    ret->r = d;
    return NJ_OK;
}

NJFN(disp_setCurrent)
{
    nj_ref arg = NJ_ARG_REF(args, 0);

    /*
     * Display.setCurrent(Alert) remembers the current screen as the Alert's
     * next screen before showing it (Display.java calls setNextScreen()), so
     * the timeout/default command can return to it.  The two-argument form
     * below does the same explicitly.
     */
    if (arg && isa(vm, arg, NJ_C_ALERT)) {
        nj_ref disp = nj_midp_display(vm);
        nj_ref cur = nj_midp_current(vm);

        if (!disp) {
            return NJ_ERR;
        }
        if (cur && cur != arg) {
            rput(vm, disp, NJ_C_DISPLAY, F_DISP_ALERT, D_DISPLAY, cur);
        }
        alert_timer_consume_stale(vm, arg);
    }
    return nj_midp_set_current(vm, arg);
}

NJFN(disp_setCurrent_alert)
{
    nj_ref alert = NJ_ARG_REF(args, 0);
    nj_ref next = NJ_ARG_REF(args, 1);
    nj_ref disp = nj_midp_display(vm);

    if (!disp) {
        return NJ_ERR;
    }
    if (!alert) {
        return nj_throw(vm, "java/lang/NullPointerException", "alert is null");
    }
    if (!next) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "next displayable is null");
    }
    if (isa(vm, next, NJ_C_ALERT)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "next must not be an Alert");
    }
    rput(vm, disp, NJ_C_DISPLAY, F_DISP_ALERT, D_DISPLAY, next);
    alert_timer_consume_stale(vm, alert);
    return nj_midp_set_current(vm, alert);
}

/*
 * setCurrentItem(Item): the screen the item belongs to becomes current and the
 * built-in renderer focuses that row.  It is a hint, so an item that is not on
 * any screen is simply ignored.
 */
NJFN(disp_setCurrentItem)
{
    nj_ref item = NJ_ARG_REF(args, 0);
    nj_ref owner;

    if (!item) {
        return nj_throw(vm, "java/lang/NullPointerException", "item is null");
    }
    owner = rget(vm, item, NJ_C_ITEM, "itOwner", D_FORM);
    if (!owner) {
        owner = rget(vm, item, NJ_C_ITEM, "itOwner", NJ_C_DISPLAYABLE);
    }
    if (!owner) {
        return NJ_OK;
    }
    {
        nj_ref items = rget(vm, owner, NJ_C_FORM, "fmItems", D_ITEMARR);
        nj_s4 n = fget(vm, owner, NJ_C_FORM, "fmCount", D_INT);
        nj_s4 i;
        for (i = 0; i < n && items && (nj_u4)i < items->length; i++) {
            if (nj_array_get_ref(items, (nj_u4)i) == item) {
                fput(vm, owner, NJ_C_FORM, "fmIndex", D_INT, i);
                break;
            }
        }
    }
    return nj_midp_set_current(vm, owner);
}

NJFN(disp_getCurrent)
{
    ret->r = nj_midp_current(vm);
    return NJ_OK;
}

NJFN(disp_isColor)
{
    /*
     * Every pixel format this runtime supports is a colour format.  RGB565 has
     * 65536 of them; calling it "not colour" is exactly backwards, and it is
     * the kind of backwards that only shows up when a game gates on it:
     *
     *     if (!myDisplay.isColor() || myDisplay.numColors() < 256)
     *         throw new Exception("game requires full-color screen");
     *
     * which is how three of the corpus titles came to refuse to start on a
     * 16-bit display that is perfectly capable of running them.
     *
     * There is no monochrome format to test for.  If one is ever added, this is
     * where the test goes.
     */
    ret->i = 1;
    return NJ_OK;
}

NJFN(disp_numColors)
{
    ret->i = (vm->screen.format == NJ_PIXFMT_RGB565) ? 65536 : 16777216;
    return NJ_OK;
}

NJFN(disp_numAlphaLevels)
{
    ret->i = (vm->midp_flags & NJ_MIDP_SUPPORTS_ALPHA) ? 256 : 1;
    return NJ_OK;
}

NJFN(disp_flashBacklight)
{
    NJ_UNUSED(args);
    return NJ_OK;   /* no backlight on a desktop port */
}

NJFN(disp_vibrate)
{
    nj_s4 ms = NJ_ARG_INT(args, 0);
    if (ms < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "negative duration");
    }
    if (vm->port && vm->port->vibrate) {
        vm->port->vibrate(vm->port->ud, (int)ms);
    }
    return NJ_OK;
}

NJFN(disp_getBestImageWidth)
{
    nj_s4 lvl = NJ_ARG_INT(args, 0);
    nj_surface *s = nj_midp_screen(vm);
    ret->i = s ? s->width : (nj_s4)NJ_SCREEN_WIDTH;
    NJ_UNUSED(lvl);
    return NJ_OK;
}

NJFN(disp_getBestImageHeight)
{
    nj_s4 lvl = NJ_ARG_INT(args, 0);
    nj_surface *s = nj_midp_screen(vm);
    ret->i = s ? s->height : (nj_s4)NJ_SCREEN_HEIGHT;
    NJ_UNUSED(lvl);
    return NJ_OK;
}

/*
 * getColor(int colorSpecifier): the colour the device paints each of the six
 * documented screen parts with.  The palette below IS the one the runtime
 * paints with, so a game that themes itself from these values matches the
 * system screens instead of guessing.
 */
static const nj_u4 disp_palette[6] = {
    UI_BG,      /* COLOR_BACKGROUND             */
    UI_TEXT,    /* COLOR_FOREGROUND             */
    UI_SEL_BG,  /* COLOR_HIGHLIGHTED_BACKGROUND */
    UI_SEL_FG,  /* COLOR_HIGHLIGHTED_FOREGROUND */
    UI_BORDER,  /* COLOR_BORDER                 */
    UI_BORDER   /* COLOR_HIGHLIGHTED_BORDER     */
};

NJFN(disp_getColor)
{
    nj_s4 spec = NJ_ARG_INT(args, 0);

    if (spec < 0 || spec > 5) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "invalid color specifier");
    }
    ret->i = (nj_s4)(disp_palette[spec] & 0x00FFFFFFu);   /* 0x00RRGGBB */
    return NJ_OK;
}

/* The boolean spelling of the same query, which some compile stubs declare:
 * "does the device support this colour".  Every specifier above is supported,
 * and an invalid one throws exactly as the int form does. */
NJFN(disp_getColor_bool)
{
    nj_s4 spec = NJ_ARG_INT(args, 0);

    if (spec < 0 || spec > 5) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "invalid color specifier");
    }
    ret->i = 1;
    return NJ_OK;
}

/* getBorderStyle(boolean highlighted): this runtime draws a solid border in
 * both states (Graphics.SOLID is 0), so that is the honest answer. */
NJFN(disp_getBorderStyle)
{
    NJ_UNUSED(args);
    ret->i = 0;   /* Graphics.SOLID */
    return NJ_OK;
}

/* MIDP serializes these callbacks after the pending repaint cycle, including
 * its buffer switch. The frame pump captures a prefix before painting and
 * delivers it after present; painting itself is not the event queue driver. */
NJFN(disp_callSerially)
{
    nj_ref self = NJ_THIS(args);
    nj_ref r = NJ_ARG_REF(args, 0);
    nj_ref q;
    nj_u4 roots = vm->nroots;
    nj_status st;
    nj_value a[1];

    if (!r) {
        return nj_throw(vm, "java/lang/NullPointerException", "runnable is null");
    }
    q = rget(vm, self, NJ_C_DISPLAY, "dpQueue", D_VECTOR);
    if (!q) {
        q = nj_object_new(vm, "java/util/Vector");
        if (!q) {
            return nj_throw_oom(vm);
        }
        (void)nj_root(vm, q);
        if (vm->nroots != roots + 1u) {
            return nj_throw_oom(vm);
        }
        st = nj_call_special(vm, q, "java/util/Vector", "<init>", "()V",
                             NULL, NULL);
        if (st != NJ_OK) {
            vm->nroots = roots;
            return st;
        }
        rput(vm, self, NJ_C_DISPLAY, "dpQueue", D_VECTOR, q);
    }
    a[0].r = r;
    st = nj_call(vm, q, "java/util/Vector", "addElement",
                 "(Ljava/lang/Object;)V", a, NULL);
    vm->nroots = roots;
    return vm->exception ? NJ_ERR : st;
}

int nj_midp_serially_pending(nj_vm *vm)
{
    nj_ref q;
    nj_s4 count;
    if (!vm || vm->paint_active || vm->in_paint || vm->in_callback ||
        vm->exception || !vm->display) {
        return 0;
    }
    q = rget(vm, vm->display, NJ_C_DISPLAY, "dpQueue", D_VECTOR);
    if (!q) {
        return 0;
    }
    /* dpQueue is our private Vector, so querying its length needs no Java
     * callback, allocation or scheduler turn at the pre-paint boundary. */
    count = fget(vm, q, "java/util/Vector", "elementCount", D_INT);
    return count > 64 ? 64 : count > 0 ? (int)count : 0;
}

void nj_midp_dispatch_serially(nj_vm *vm, int pending)
{
    nj_ref q;
    nj_u4 roots;
    nj_u1 prev;
    nj_thread *prev_owner;
    int done;

    if (!vm || pending <= 0 || vm->paint_active || vm->in_paint ||
        vm->in_callback || vm->exception || !vm->display) {
        return;
    }
    q = rget(vm, vm->display, NJ_C_DISPLAY, "dpQueue", D_VECTOR);
    if (!q) {
        return;
    }
    roots = vm->nroots;
    (void)nj_root(vm, q);
    if (vm->nroots != roots + 1u) {
        return; /* Keep every queued entry for a later frame. */
    }
    prev = vm->paint_active;
    prev_owner = vm->paint_owner;
    vm->paint_owner = vm->cur;
    vm->paint_active = 1u;
    /* Nested frames may pump workers and present pixels, but must not deliver
     * another UI event while this callback is still executing. Only the prefix
     * captured BEFORE painting is eligible: paint/present/self re-queues wait
     * for the next cycle, even when this cycle had no paint at all. */
    for (done = 0; done < pending && done < 64; done++) {
        nj_ref r = nj_call_ref(vm, q, "java/util/Vector", "elementAt",
                              "(I)Ljava/lang/Object;",
                              &(nj_value){ .i = 0 });
        if (vm->exception || !r) {
            break;
        }
        (void)nj_root(vm, r);
        if (vm->nroots != roots + 2u) {
            break; /* Root before removal; a failed registration loses nothing. */
        }
        (void)nj_call(vm, q, "java/util/Vector", "removeElementAt", "(I)V",
                      &(nj_value){ .i = 0 }, NULL);
        if (!vm->exception) {
            (void)nj_call(vm, r, "java/lang/Runnable", "run", "()V", NULL, NULL);
        }
        vm->nroots = roots + 1u;
        if (vm->exception) {
            break;
        }
    }
    /* As before, an application callback failure ends this batch; the queued
     * remainder stays available on the next event-loop turn. */
    if (vm->exception) {
        nj_clear_exception(vm);
    }
    vm->paint_active = prev;
    vm->paint_owner = prev_owner;
    if (prev == 0u) {
        /* This dispatch is the only thing that held paint_active: any
         * serviceRepaints() caller parked on another thread may continue now.
         * Without this wake one such caller (都市赛车6火线追击_2230) waited for
         * ever and the scheduler declared a deadlock. */
        nj_vm_paint_done(vm);
    }
    vm->nroots = roots;
}
