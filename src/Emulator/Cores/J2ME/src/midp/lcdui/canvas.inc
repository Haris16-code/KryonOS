/* ================================================================== */
/* Displayable                                                         */
/* ================================================================== */
/*
 * The core takes the receiver explicitly.  A native reads its receiver as
 * args[-1], which only exists for a call the VM made; code that builds a
 * synthetic argument array on the stack must NOT go through the native form,
 * or args[-1] reads off the end of that array.
 */
static void d_init_on(nj_vm *vm, nj_ref self)
{
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_TITLE, D_STR, NULL);
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_TICKER, D_TICKER, NULL);
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_LISTENER, D_CL, NULL);
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_COMMANDS, D_VECTOR, NULL);
    fput(vm, self, NJ_C_DISPLAYABLE, F_D_FULL, D_BOOL, 0);
}

NJFN(d_init)
{
    d_init_on(vm, NJ_THIS(args));
    return NJ_OK;
}

NJFN(d_getTitle)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_DISPLAYABLE, F_D_TITLE, D_STR);
    return NJ_OK;
}

NJFN(d_setTitle)
{
    nj_ref self = NJ_THIS(args);
    nj_ref t = NJ_ARG_REF(args, 0);
    if (!t) {
        return nj_throw(vm, "java/lang/NullPointerException", "title is null");
    }
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_TITLE, D_STR, t);
    return NJ_OK;
}

NJFN(d_getTicker)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_DISPLAYABLE, F_D_TICKER, D_TICKER);
    return NJ_OK;
}

NJFN(d_setTicker)
{
    rput(vm, NJ_THIS(args), NJ_C_DISPLAYABLE, F_D_TICKER, D_TICKER,
         NJ_ARG_REF(args, 0));
    return NJ_OK;
}

/* Lazily create the command Vector. */
static nj_ref cmd_vector_for(nj_vm *vm, nj_ref displayable)
{
    nj_ref v = cmd_vector(vm, displayable);

    if (v) {
        return v;
    }
    v = nj_object_new(vm, "java/util/Vector");
    if (!v) {
        return NULL;
    }
    if (nj_call_special(vm, v, "java/util/Vector", "<init>", "()V", NULL,
                        NULL) != NJ_OK) {
        return NULL;
    }
    rput(vm, displayable, NJ_C_DISPLAYABLE, F_D_COMMANDS, D_VECTOR, v);
    return v;
}

NJFN(d_addCommand)
{
    nj_ref self = NJ_THIS(args);
    nj_ref c = NJ_ARG_REF(args, 0);
    nj_ref v;
    nj_value a[1];

    if (!c) {
        return nj_throw(vm, "java/lang/NullPointerException", "command is null");
    }
    v = cmd_vector_for(vm, self);
    if (!v) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    a[0].r = c;
    (void)nj_call(vm, v, "java/util/Vector", "addElement",
                  "(Ljava/lang/Object;)V", a, NULL);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(d_removeCommand)
{
    nj_ref self = NJ_THIS(args);
    nj_ref c = NJ_ARG_REF(args, 0);
    nj_ref v = cmd_vector(vm, self);
    nj_value a[1];

    /* MIDP permits null and absent commands here. Games commonly clear
     * optional commands before building a new editor/displayable. */
    if (!c || !v) {
        return NJ_OK;
    }
    a[0].r = c;
    (void)nj_call(vm, v, "java/util/Vector", "removeElement",
                  "(Ljava/lang/Object;)Z", a, NULL);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(d_setCommandListener)
{
    rput(vm, NJ_THIS(args), NJ_C_DISPLAYABLE, F_D_LISTENER, D_CL,
         NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(d_getCommandListener)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_DISPLAYABLE, F_D_LISTENER, D_CL);
    return NJ_OK;
}

/*
 * Displayable.getWidth()/getHeight() report the display area.  Before the
 * displayable has been shown the per-canvas fields are still zero; report the
 * screen size instead (what FreeJ2ME and most phones do) so constructors that
 * read the size work.  One corpus title (生化危机之恶化_8448) creates
 * Image(width, height) from this value in its Canvas constructor and stayed
 * black for ever when it got 0.
 */
static int displayable_width(nj_vm *vm, nj_ref self)
{
    if (isa(vm, self, NJ_C_CANVAS)) {
        int w = fget_hot(vm, self, NJ_HF_CANVAS_W, NJ_C_CANVAS, F_C_WIDTH, D_INT);
        if (w > 0) {
            return w;
        }
    }
    {
        nj_surface *scr = nj_midp_screen(vm);
        if (scr) {
            if (isa(vm, self, NJ_C_CANVAS)) {
                fput(vm, self, NJ_C_CANVAS, F_C_WIDTH, D_INT, scr->width);
                fput(vm, self, NJ_C_CANVAS, F_C_HEIGHT, D_INT, scr->height);
            }
            return scr->width;
        }
    }
    return 0;
}

static int displayable_height(nj_vm *vm, nj_ref self)
{
    if (isa(vm, self, NJ_C_CANVAS)) {
        int h = fget_hot(vm, self, NJ_HF_CANVAS_H, NJ_C_CANVAS, F_C_HEIGHT, D_INT);
        if (h > 0) {
            return h;
        }
    }
    {
        nj_surface *scr = nj_midp_screen(vm);
        if (scr) {
            if (isa(vm, self, NJ_C_CANVAS)) {
                fput(vm, self, NJ_C_CANVAS, F_C_WIDTH, D_INT, scr->width);
                fput(vm, self, NJ_C_CANVAS, F_C_HEIGHT, D_INT, scr->height);
            }
            return scr->height;
        }
    }
    return 0;
}

NJFN(d_getWidth)
{
    ret->i = displayable_width(vm, NJ_THIS(args));
    return NJ_OK;
}

NJFN(d_getHeight)
{
    ret->i = displayable_height(vm, NJ_THIS(args));
    return NJ_OK;
}

NJFN(d_isShown)
{
    nj_ref self = NJ_THIS(args);
    nj_ref cur = nj_midp_current(vm);

    if (!cur || cur != self) {
        ret->i = 0;
        return NJ_OK;
    }
    if (vm->port != NULL && vm->port->async_show && isa(vm, self, NJ_C_CANVAS)) {
        /*
         * Handset event-thread semantics: a Canvas is shown only after the
         * show event has been delivered, not the instant setCurrent() returns.
         * Loading code commonly polls isShown() and takes a different startup
         * branch until it flips (TheMummy_K700F initialises its world from
         * there).  The queue is delivered at the title's next yield point by
         * nj_midp_deliver_show(): serviceRepaints()/repaint() inside a loader
         * loop, a frame entry, or the first paint.
         */
        ret->i = fget(vm, self, NJ_C_CANVAS, F_C_VISIBLE, D_BOOL) ? 1 : 0;
        return NJ_OK;
    }
    /* This runtime has one foreground Display and no obscuring system screen.
     * Current-screen identity therefore determines isShown(), including before
     * the first paint delivers showNotify(). F_C_VISIBLE tracks that callback
     * separately: using it here made startup wrappers resume an application a
     * second time immediately after setCurrent(), before its loader finished. */
    ret->i = 1;
    return NJ_OK;
}

NJFN(d_setFullScreenMode)
{
    nj_ref self = NJ_THIS(args);
    nj_ref cur = nj_midp_current(vm);
    nj_s4 on = NJ_ARG_INT(args, 0) ? 1 : 0;

    if (cur == self && isa(vm, self, NJ_C_CANVAS) &&
        (fget(vm, self, NJ_C_CANVAS, F_C_VISIBLE, D_BOOL) != 0) &&
        (fget(vm, self, NJ_C_DISPLAYABLE, F_D_FULL, D_BOOL) != on)) {
        /*
         * The specification allows (but does not require) an
         * IllegalStateException when a *visible* Displayable changes its
         * full-screen mode.  Titles written for real handsets switch the mode
         * from their paint()/run() loop and treat the exception as fatal for
         * that frame - The Sims 3 Winter Edition then painted pure black for
         * every frame while throwing once per paint.  Applying the change and
         * scheduling a repaint matches the phones these games were written
         * for; the showNotify-before-first-paint ordering that 开心农场 needs
         * is unaffected because the mode change from a constructor still
         * happens while F_C_VISIBLE is 0.
         */
        fput(vm, self, NJ_C_DISPLAYABLE, F_D_FULL, D_BOOL, on);
        if (isa(vm, self, NJ_C_GAMECANVAS)) {
            fput(vm, self, NJ_C_GAMECANVAS, F_GC_FULL, D_BOOL, on);
        }
        nj_midp_repaint(vm);
        return NJ_OK;
    }
    fput(vm, self, NJ_C_DISPLAYABLE, F_D_FULL, D_BOOL, on);
    if (isa(vm, self, NJ_C_GAMECANVAS)) {
        fput(vm, self, NJ_C_GAMECANVAS, F_GC_FULL, D_BOOL, on);
    }
    return NJ_OK;
}

NJFN(d_isFullScreenMode)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_DISPLAYABLE, F_D_FULL, D_BOOL) ? 1 : 0;
    return NJ_OK;
}

NJFN(d_sizeChanged)
{
    nj_ref self = NJ_THIS(args);
    nj_ref cur = nj_midp_current(vm);

    /* setCurrent already schedules the first paint. The default size
     * notification must not turn that into an application repaint. */
    if (cur == self && !(vm->fresh_paint && vm->fresh_paint_ref == self &&
                         isa(vm, self, NJ_C_GAMECANVAS))) {
        nj_midp_repaint(vm);
    }
    return NJ_OK;
}

NJFN(d_getKeyName)
{
    nj_s4 code = NJ_ARG_INT(args, 0);
    const char *name = NULL;
    char buf[8];

    switch ((int)code) {
    case -1: name = "UP"; break;
    case -2: name = "DOWN"; break;
    case -3: name = "LEFT"; break;
    case -4: name = "RIGHT"; break;
    case -5: name = "SELECT"; break;
    case -6: name = "SOFTKEY1"; break;
    case -7: name = "SOFTKEY2"; break;
    case -21: name = vm->motorola_softkeys ? "SOFTKEY1" : "SOFTKEY3"; break;
    case -22: if (vm->motorola_softkeys) { name = "SOFTKEY2"; } break;
    case 42: name = "*"; break;
    case 35: name = "#"; break;
    default:
        if (code >= 48 && code <= 57) {
            buf[0] = (char)code;
            buf[1] = '\0';
            name = buf;
        } else if (code > 0) {
            name = "KEY";
        }
        break;
    }
    if (!name) {
        /*
         * The specification says a key code the device does not define is
         * rejected with IllegalArgumentException, but real handsets answer a
         * placeholder instead and ports rely on that: 愤怒的小鸟-高清版_2353
         * and 宇宙战机_10521 ask about their own vendor key codes (-10,
         * -100..-104) when building their help screens, and 825 such calls
         * used to abort the calling method.  The reference implementation
         * returns "-" for the same question, so the placeholder is the
         * compatible answer; a code we do not know is never a crash.
         */
        name = "-";
    }
    ret->r = nj_string_new(vm, name);
    return ret->r ? NJ_OK : nj_throw_oom(vm);
}

/* ================================================================== */
/* Canvas                                                              */
/* ================================================================== */
/*
 * Map between the port's NJ_KEY_* codes (the nj_key enum in nj_port.h, which
 * is what a port puts in nj_event.key and what --keys parses) and the MIDP key
 * codes used by MIDP widgets. Canvas callbacks additionally apply the selected
 * handset's soft-key convention after command dispatch in nj_midp_key().
 */
static int nj_key_to_midp(int key)
{
    switch (key) {
    case NJ_KEY_0: case NJ_KEY_1: case NJ_KEY_2: case NJ_KEY_3:
    case NJ_KEY_4: case NJ_KEY_5: case NJ_KEY_6: case NJ_KEY_7:
    case NJ_KEY_8: case NJ_KEY_9:
        return 48 + (key - NJ_KEY_0);
    case NJ_KEY_STAR:  return NJ_MIDP_KEY_STAR;
    case NJ_KEY_POUND: return NJ_MIDP_KEY_POUND;
    case NJ_KEY_UP:    return NJ_MIDP_KEY_UP;
    case NJ_KEY_DOWN:  return NJ_MIDP_KEY_DOWN;
    case NJ_KEY_LEFT:  return NJ_MIDP_KEY_LEFT;
    case NJ_KEY_RIGHT: return NJ_MIDP_KEY_RIGHT;
    case NJ_KEY_FIRE:  return NJ_MIDP_KEY_FIRE;
    case NJ_KEY_SOFT_LEFT:  return NJ_MIDP_KEY_SOFT1;
    case NJ_KEY_SOFT_RIGHT: return NJ_MIDP_KEY_SOFT2;
    case NJ_KEY_CLEAR:      return NJ_MIDP_KEY_CLEAR;
    case NJ_KEY_GAME_A: return NJ_MIDP_KEY_GAME_A;
    case NJ_KEY_GAME_B: return NJ_MIDP_KEY_GAME_B;
    case NJ_KEY_GAME_C: return NJ_MIDP_KEY_GAME_C;
    case NJ_KEY_GAME_D: return NJ_MIDP_KEY_GAME_D;
    /*
     * Volume, for a pad key that carries one.  The MIDlet is told the code the
     * platform's own volume key would have had, which is the only sensible
     * answer for a key MIDP itself never had.
     */
    case NJ_KEY_VOLUP:   return NJ_MIDP_KEY_VOLUP;
    case NJ_KEY_VOLDOWN: return NJ_MIDP_KEY_VOLDOWN;
    default: return 0;
    }
}

/*
 * Map a MIDP key code to the *game action* constant Canvas.getGameAction()
 * returns: UP=1, LEFT=2, RIGHT=5, DOWN=6, FIRE=8, GAME_A..GAME_D=9..12.
 * These are a different namespace from the NJ_GAME_* key-state bits that
 * GameCanvas.getKeyStates() reports - confusing the two makes every game read
 * "UP" as 2, so they are kept in separate functions on purpose.
 */
static int midp_game_action(nj_s4 code)
{
    switch ((int)code) {
    case NJ_MIDP_KEY_UP:    return 1;    /* Canvas.UP     */
    case NJ_MIDP_KEY_LEFT:  return 2;    /* Canvas.LEFT   */
    case NJ_MIDP_KEY_RIGHT: return 5;    /* Canvas.RIGHT  */
    case NJ_MIDP_KEY_DOWN:  return 6;    /* Canvas.DOWN   */
    case NJ_MIDP_KEY_FIRE:  return 8;    /* Canvas.FIRE   */
    case NJ_MIDP_KEY_GAME_A: return 9;
    case NJ_MIDP_KEY_GAME_B: return 10;
    case NJ_MIDP_KEY_GAME_C: return 11;
    case NJ_MIDP_KEY_GAME_D: return 12;
    case NJ_MIDP_KEY_NUM2: return 1;    /* KEY_NUM2 -> UP    */
    case NJ_MIDP_KEY_NUM8: return 6;    /* KEY_NUM8 -> DOWN  */
    case NJ_MIDP_KEY_NUM4: return 2;    /* KEY_NUM4 -> LEFT  */
    case NJ_MIDP_KEY_NUM6: return 5;    /* KEY_NUM6 -> RIGHT */
    case NJ_MIDP_KEY_NUM5: return 8;    /* KEY_NUM5 -> FIRE  */
    default: return 0;
    }
}

/* The key-state bit (GameCanvas.getKeyStates namespace) for a MIDP key code. */
static int midp_key_state_bit(nj_s4 code)
{
    switch ((int)code) {
    case NJ_MIDP_KEY_UP:    return NJ_GAME_UP;
    case NJ_MIDP_KEY_DOWN:  return NJ_GAME_DOWN;
    case NJ_MIDP_KEY_LEFT:  return NJ_GAME_LEFT;
    case NJ_MIDP_KEY_RIGHT: return NJ_GAME_RIGHT;
    case NJ_MIDP_KEY_FIRE:  return NJ_GAME_FIRE;
    case NJ_MIDP_KEY_GAME_A: return NJ_GAME_A;
    case NJ_MIDP_KEY_GAME_B: return NJ_GAME_B;
    case NJ_MIDP_KEY_GAME_C: return NJ_GAME_C;
    case NJ_MIDP_KEY_GAME_D: return NJ_GAME_D;
    case NJ_MIDP_KEY_NUM2: return NJ_GAME_UP;
    case NJ_MIDP_KEY_NUM8: return NJ_GAME_DOWN;
    case NJ_MIDP_KEY_NUM4: return NJ_GAME_LEFT;
    case NJ_MIDP_KEY_NUM6: return NJ_GAME_RIGHT;
    case NJ_MIDP_KEY_NUM5: return NJ_GAME_FIRE;
    default: return 0;
    }
}

static int game_action_to_key(int action)
{
    switch (action) {
    case 1:  return NJ_MIDP_KEY_UP;
    case 6:  return NJ_MIDP_KEY_DOWN;
    case 2:  return NJ_MIDP_KEY_LEFT;
    case 5:  return NJ_MIDP_KEY_RIGHT;
    case 8:  return NJ_MIDP_KEY_FIRE;
    case 9:  return NJ_MIDP_KEY_GAME_A;
    case 10: return NJ_MIDP_KEY_GAME_B;
    case 11: return NJ_MIDP_KEY_GAME_C;
    case 12: return NJ_MIDP_KEY_GAME_D;
    default:            return 0;
    }
}

/* Make sure cBuffer is an Image of exactly w x h and hand it back. */
static nj_ref canvas_ensure_buffer(nj_vm *vm, nj_ref canvas, int w, int h)
{
    nj_ref buf = rget(vm, canvas, NJ_C_CANVAS, F_C_BUFFER, D_IMAGE);
    int bw = 0, bh = 0;

    fput(vm, canvas, NJ_C_CANVAS, F_C_WIDTH, D_INT, w);
    fput(vm, canvas, NJ_C_CANVAS, F_C_HEIGHT, D_INT, h);
    if (buf && img_dims(vm, buf, &bw, &bh) && bw == w && bh == h) {
        return buf;
    }
    buf = img_alloc_fmt(vm, w, h, 0,
                        (vm->screen.format == NJ_PIXFMT_RGB565 &&
                         vm->render_quality.scale <= 1 &&
                         vm->render_quality.ssaa <= 1)
                        ? NJ_PIXFMT_RGB565 : NJ_PIXFMT_ARGB8888);
    if (!buf) {
        return NULL;
    }
    rput(vm, canvas, NJ_C_CANVAS, F_C_BUFFER, D_IMAGE, buf);
    return buf;
}

NJFN(c_init)
{
    nj_ref self = NJ_THIS(args);

    (void)d_init(vm, th, args, ret);
    rput(vm, self, NJ_C_CANVAS, F_C_BUFFER, D_IMAGE, NULL);
    fput(vm, self, NJ_C_CANVAS, F_C_WIDTH, D_INT, 0);
    fput(vm, self, NJ_C_CANVAS, F_C_HEIGHT, D_INT, 0);
    fput(vm, self, NJ_C_CANVAS, F_C_KEYS, D_INT, 0);
    fput(vm, self, NJ_C_CANVAS, NJ_F_C_HELD, D_INT, 0);
    fput(vm, self, NJ_C_CANVAS, F_C_VISIBLE, D_BOOL, 0);
    fput(vm, self, NJ_C_CANVAS, F_C_PRESSED, D_BOOL, 0);
    return vm->exception ? NJ_ERR : NJ_OK;
}

/*
 * Canvas.showNotify()/hideNotify()/drawNotify() are plain hooks a subclass may
 * override; the default implementations do nothing.  They must be callable, so
 * they are bound rather than left to a missing native.
 */
NJFN(c_visibility_notify)
{
    NJ_UNUSED(args);
    NJ_UNUSED(ret);
    return NJ_OK;
}

/* The default input callbacks do nothing, which is what MIDP specifies. */
NJFN(canvas_noop_i)  { (void)args; (void)ret; return NJ_OK; }
NJFN(canvas_noop_ii) { (void)args; (void)ret; return NJ_OK; }

NJFN(c_getWidth)
{
    nj_ref self = NJ_THIS(args);
    ret->i = fget_hot(vm, self, NJ_HF_CANVAS_W, NJ_C_CANVAS, F_C_WIDTH, D_INT);
    if (ret->i <= 0) {
        nj_surface *s = nj_midp_screen(vm);
        if (s) {
            fput(vm, self, NJ_C_CANVAS, F_C_WIDTH, D_INT, s->width);
            fput(vm, self, NJ_C_CANVAS, F_C_HEIGHT, D_INT, s->height);
            ret->i = s->width;
        }
    }
    return NJ_OK;
}

NJFN(c_getHeight)
{
    nj_ref self = NJ_THIS(args);
    ret->i = fget_hot(vm, self, NJ_HF_CANVAS_H, NJ_C_CANVAS, F_C_HEIGHT, D_INT);
    if (ret->i <= 0) {
        nj_surface *s = nj_midp_screen(vm);
        if (s) {
            fput(vm, self, NJ_C_CANVAS, F_C_WIDTH, D_INT, s->width);
            fput(vm, self, NJ_C_CANVAS, F_C_HEIGHT, D_INT, s->height);
            ret->i = s->height;
        }
    }
    return NJ_OK;
}

NJFN(c_isDoubleBuffered)
{
    ret->i = 1;
    return NJ_OK;
}

NJFN(c_hasPointerEvents)
{
    ret->i = (vm->midp_flags & NJ_MIDP_HAS_POINTER) ? 1 : 0;
    return NJ_OK;
}

NJFN(c_hasPointerMotionEvents)
{
    ret->i = (vm->midp_flags & NJ_MIDP_HAS_POINTER) ? 1 : 0;
    return NJ_OK;
}

NJFN(c_hasRepeatEvents)
{
    ret->i = 1;
    return NJ_OK;
}

NJFN(c_getGameAction)
{
    ret->i = midp_game_action(NJ_ARG_INT(args, 0));
    return NJ_OK;
}

NJFN(c_getKeyCode)
{
    ret->i = game_action_to_key(NJ_ARG_INT(args, 0));
    return NJ_OK;
}

NJFN(c_getKeyName)
{
    return d_getKeyName(vm, th, args, ret);
}

/*
 * A Canvas that publishes paint state in a field, calls repaint() and then
 * spins until paint() clears the field cannot make progress here: the spin
 * runs inside the input callback and, with the frame deferred to the next loop
 * turn, the frame hook never regains control.  TombRaiderMIDlet.u(I)V does
 * exactly this:  a_.repaint();  do { } while (ar[0] != null);   with paint()
 * clearing ar[0].  Handsets that ship that title deliver the paint before the
 * callback returns, so do the same: when a repaint is requested from inside a
 * UI callback, paint before returning to the title.  in_paint keeps a paint()
 * that repaints from recursing.
 */
static void c_paint_now(nj_vm *vm)
{
    /*
     * TimerTask.run() is a UI callback for painting purposes even though it
     * now executes as ordinary Java on the timer helper thread: titles such
     * as TombRaiderMIDlet repaint() from a task and then spin until paint()
     * publishes a field, so the frame has to be delivered inline here.  The
     * per-thread flag keeps that behaviour scoped to the executing callback
     * without making every thread's repaint() paint synchronously.
     */
    int in_cb = (vm->in_callback != 0u) ||
                (vm->cur != NULL && vm->cur->in_timer_cb != 0u);
    if (!in_cb || vm->in_paint != 0u || !vm->repaint_pending) {
        return;
    }
    vm->in_paint = 1u;
    (void)nj_midp_paint(vm);
    vm->in_paint = 0u;
}
NJFN(c_repaint)
{
    nj_ref self = NJ_THIS(args);
    nj_ref cur = nj_midp_current(vm);
    nj_s4 x = NJ_ARG_INT(args, 0);
    nj_s4 y = NJ_ARG_INT(args, 1);
    nj_s4 w = NJ_ARG_INT(args, 2);
    nj_s4 h = NJ_ARG_INT(args, 3);

    /*
     * MIDP clips the requested rectangle to the Canvas and does nothing when
     * the result is empty - it does NOT reject a negative width or height.
     * Games rely on that: a sprite that has moved off the left edge produces a
     * negative x, and a computed width can go negative on the frame it leaves.
     * Throwing here fails a game that is behaving correctly, and it fails it in
     * startApp(), where the developer has no idea which call is at fault.
     *
     * x/y are unused because this runtime repaints the whole displayable every
     * frame rather than tracking damage rectangles; the clipping below is what
     * makes the semantics right, not the tracking.
     */
    NJ_UNUSED(x);
    NJ_UNUSED(y);
    if (w <= 0 || h <= 0) {
        return NJ_OK;   /* empty region: no repaint is requested */
    }
    if (cur != self) {
        /* MIDP silently ignores repaint() on a Displayable that is not shown;
         * it must NOT become visible as a side effect. */
        return NJ_OK;
    }
    nj_midp_repaint(vm);
    /*
     * With async show semantics the first paint must not run inside
     * setCurrent(): it would deliver showNotify() before the title ever got a
     * chance to observe "not shown", which is the state its loader handshake
     * is written against.  The frame pump paints from the queued request
     * instead.  Synchronous hosts keep the historical immediate paint.
     */
    if (vm->port == NULL || !vm->port->async_show) {
        c_paint_now(vm);
    }
    return NJ_OK;
}

NJFN(c_repaint_all)
{

    /*
     * Canvas.repaint() with no arguments asks for the WHOLE canvas.  It must
     * not be routed through the four-argument form: that one reads x/y/w/h out
     * of the native argument slots, and repaint() has no arguments, so it was
     * reading whatever the caller's frame happened to hold - typically zeros,
     * and a width or height of zero means "empty region, no repaint is
     * requested".  The pending request was then never set, so the matching
     * serviceRepaints() had nothing to service.
     *
     * That is not a harmless no-op.  The common MIDP idiom is to publish the
     * paint state in a field, repaint, force the paint with serviceRepaints()
     * and clear the field afterwards:
     *
     *     f = state; repaint(); serviceRepaints(); f = 0;
     *
     * With no repaint pending, serviceRepaints() returned immediately, the
     * field was cleared, and the runner's own per-frame paint then found the
     * cleared field and drew nothing: a title that rendered its map from
     * paint() stayed black for the whole run while the runtime reported a
     * paint for every frame (仙魔飞行棋_417's mobile/k.e(I)V).
     */
    nj_ref self = NJ_THIS(args);
    nj_ref cur = nj_midp_current(vm);

    NJ_UNUSED(th);
    NJ_UNUSED(ret);
    if (cur != self) {
        /* MIDP silently ignores repaint() on a Displayable that is not shown,
         * and it must NOT become visible as a side effect. */
        return NJ_OK;
    }
    nj_midp_repaint(vm);
    c_paint_now(vm);
    return NJ_OK;
}

NJFN(c_serviceRepaints)
{
    /*
     * A loader loop that yields through repaint()/serviceRepaints() is the
     * handset event-thread yield point: deliver a queued show event here, so
     * the loop observes isShown() flip without needing the frame pump.
     */
    nj_midp_deliver_show(vm);

    /*
     * MIDP: "serviceRepaints() forces any pending repaints to be serviced ...
     * it blocks until all pending repaint requests have been processed."
     *
     * This has to be synchronous, and the reason is not theoretical.  The
     * common MIDlet idiom is
     *
     *     visible = true; repaint(); serviceRepaints(); visible = false;
     *
     * with paint() starting `if (!visible) return;`.  When this was a no-op,
     * the runner's per-frame paint arrived after `visible` was already false,
     * so paint() returned at its first instruction: the runtime reported a
     * paint for every frame while the application made no Graphics call at
     * all.  One title sat at zero drawn pixels for its whole run that way.
     *
     * Painting here also presents, which is what the caller asked for.  The
     * guard keeps a callSerially() runnable drained inside the paint from
     * re-entering it.
     *
     * Only the first serviceRepaints() of a frame may paint.  A title whose
     * own loop is `repaint(); serviceRepaints();` with no sleep - 扫雷行动
     * (game-188) overrides flushGraphics() that way and spins - would
     * otherwise paint 586 times per frame (one bytecode quantum), 0.4fps,
     * corpus timeout.  The frame hook already presents exactly once per
     * frame, so a second paint before it cannot be seen; FreeJ2ME coalesces
     * the same way (repaint() stacks into needsRepaint, serviceRepaints()
     * waits for the frame-driven paint).  repaint_pending stays set for the
     * next frame's paint instead of being burned here.
     */
    /*
     * A paint is in flight on another thread.  MIDP: serviceRepaints() blocks
     * until the pending repaints have been serviced, and that blocking is
     * observable: a worker that publishes state, calls repaint() then
     * serviceRepaints() and only afterwards undoes the publication relies on
     * paint() running while the state is published.  Returning immediately
     * let the whole window fit inside the worker's bytecode quantum and the
     * frame paint never saw it - 明星制造梦工厂_11048 spins in paint()'s
     * `while (new) {}` forever.  The in-flight paint is atomic, so the worker
     * parks; nj_midp_paint() wakes it when the paint completes.
     */
    if (vm->paint_active && vm->paint_owner != th) {
        if (nj_vm_thread_wait_paint(vm, th)) {
            return NJ_ERR_TIMEOUT;
        }
    }
    if (vm->repaint_pending && !vm->in_paint) {
        if (!vm->painted_in_frame) {
            vm->in_paint = 1u;
            (void)nj_midp_paint(vm);
            vm->in_paint = 0u;
        } else {
            /* Keep the request, but do not overwrite the application's later
             * drawing at this frame's end. A queued UI event still requires
             * its repaint before presentation and callback delivery. */
            vm->repaint_pending = NJ_MIDP_REPAINT_COALESCED;
            /*
             * This thread forced a second paint inside the frame it already
             * painted in: it is a repaint-paced loop (`repaint();
             * serviceRepaints(); step();` with no sleep) rather than a title
             * that forces one publish.  Remember it and park it for the rest
             * of the frame from now on - a loop like that was written to
             * advance one step per display frame, and with the inline paint
             * alone it gets one extra step per frame, doubling its own frame
             * rate on top of the display's.  A sleep-paced title never reaches
             * this branch (one forced paint per frame at most), so it keeps
             * the sub-frame serviceRepaints() latency the midp idiom relies
             * on for `state = 1; repaint(); serviceRepaints(); state = 0;`.
             */
            th->repaint_paced = 1u;
        }
    }
    /*
     * A title whose own loop is `repaint(); serviceRepaints(); step();` with
     * no sleep relies on the handset blocking until the display has serviced
     * each frame: 魂斗罗_5652 does that from its game thread and, with an
     * immediately returning serviceRepaints(), ran ~700k redundant loop
     * iterations per display frame (1.46M native calls and 16M bytecodes per
     * frame, 12.9fps).  Once the request has been folded into the frame paint
     * (the branch above), park a scheduler-owned thread until the frame pump
     * ends the frame; the loop then runs one step per frame, which is the
     * cadence the title is written for.  The MIDlet main thread is excluded:
     * it can be inside startApp() before any frame loop exists, so parking it
     * would deadlock.  A UI callback has already had its paint delivered by
     * c_paint_now(), and a thread inside paint() must not park again.
     */
    if (vm->in_frame != 0u && th != nj_thread_main(vm) &&
        vm->in_callback == 0u && vm->in_paint == 0u &&
        (th->repaint_paced || th->in_timer_cb != 0u ||
         vm->repaint_pending != 0u) &&
        vm->npace_waiters < 4u && nj_vm_thread_wait_frame(vm, th)) {
        return NJ_ERR_TIMEOUT;
    }
    return NJ_OK;
}

NJFN(c_setFullScreenMode)
{
    return d_setFullScreenMode(vm, th, args, ret);
}
