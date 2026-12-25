/* ================================================================== */
/* Input dispatch into the built-in widget screens                     */
/* ================================================================== */
/*
 * Every branch below returns 1 when it consumed the event.  These drive the
 * built-in UI only: a Canvas sees its events through its own methods, and the
 * built-in screens are the fallback the runner (and a test) uses to poke a
 * Form, List, TextBox or Alert.
 */
static int ui_is_up(int action)
{
    return (action == NJ_MIDP_KEY_UP || action == NJ_GAME_UP) ? 1 : 0;
}

static int ui_is_down(int action)
{
    return (action == NJ_MIDP_KEY_DOWN || action == NJ_GAME_DOWN) ? 1 : 0;
}

static int ui_is_fire(int action)
{
    return (action == NJ_MIDP_KEY_FIRE || action == NJ_GAME_FIRE) ? 1 : 0;
}

static int form_move(nj_vm *vm, nj_ref form, int delta)
{
    nj_surface *surface = nj_midp_screen(vm);
    nj_gfx g;
    ui_frame uf;
    form_metrics m;
    nj_s4 n = fget(vm, form, NJ_C_FORM, "fmCount", D_INT);
    int next, step, previous;
    if (!surface || n <= 0) return 0;
    nj_midp_gfx_init(vm, &g, surface);
    ui_setup(vm, &g, form, &uf);
    m = form_layout(vm, form, &uf, 1);
    step = uf.content_h/2;
    if (step < uf.row_h) step = uf.row_h;
    if (uf.content_h > 0 && delta > 0 && m.bottom > uf.scroll+uf.content_h) {
        int limit = m.bottom-uf.content_h;
        uf.scroll = (nj_s8)uf.scroll+step > limit ? limit : uf.scroll+step;
    } else if (uf.content_h > 0 && delta < 0 && m.top < uf.scroll) {
        uf.scroll = uf.scroll-step < m.top ? m.top : uf.scroll-step;
    } else {
        previous = m.focus;
        next = m.focus+delta;
        if (next < 0) next = 0;
        if (next >= n) next = n-1;
        fput(vm, form, NJ_C_FORM, "fmIndex", D_INT, next);
        m = form_layout(vm, form, &uf, 1);
        if (m.focus != previous && m.bottom-m.top > uf.content_h)
            uf.scroll = delta > 0 ? m.top : m.bottom-uf.content_h;
    }
    fput(vm, form, NJ_C_FORM, "fmScroll", D_INT, uf.scroll);
    nj_midp_repaint(vm);
    return 1;
}

static int screen_move(nj_vm *vm, nj_ref d, int delta)
{
    if (isa(vm, d, NJ_C_LIST)) {
        nj_s4 n = fget(vm, d, NJ_C_LIST, "lsCount", D_INT);
        nj_s4 i = fget(vm, d, NJ_C_LIST, "lsIndex", D_INT);
        if (n <= 0) {
            return 0;
        }
        i += delta;
        if (i < 0) { i = 0; }
        if (i >= n) { i = n - 1; }
        fput(vm, d, NJ_C_LIST, "lsIndex", D_INT, i);
        nj_midp_repaint(vm);
        return 1;
    }
    if (isa(vm, d, NJ_C_FORM)) return form_move(vm, d, delta);
    return 0;
}

/* Move the value of the item that currently has the Form's focus. */
static int form_item_key(nj_vm *vm, nj_ref form, int delta)
{
    nj_ref items = rget(vm, form, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 idx = fget(vm, form, NJ_C_FORM, "fmIndex", D_INT);
    nj_ref it;

    if (!items || idx < 0 || (nj_u4)idx >= items->length) {
        return 0;
    }
    it = nj_array_get_ref(items, (nj_u4)idx);
    if (!it) {
        return 0;
    }
    if (isa(vm, it, NJ_C_CHOICEGROUP)) {
        nj_s4 n = fget(vm, it, NJ_C_CHOICEGROUP, "cgCount", D_INT);
        nj_s4 sel = fget(vm, it, NJ_C_CHOICEGROUP, "cgIndex", D_INT);
        if (n <= 0) {
            return 0;
        }
        sel += delta;
        if (sel < 0) { sel = 0; }
        if (sel >= n) { sel = n - 1; }
        fput(vm, it, NJ_C_CHOICEGROUP, "cgIndex", D_INT, sel);
        nj_midp_repaint(vm);
        return 1;
    }
    if (isa(vm, it, NJ_C_GAUGE)) {
        if (!fget(vm, it, NJ_C_GAUGE, "gaInteractive", D_BOOL)) return 0;
        nj_s4 v = fget(vm, it, NJ_C_GAUGE, "gaValue", D_INT);
        nj_s4 max = fget(vm, it, NJ_C_GAUGE, "gaMax", D_INT);
        v += delta * 5;
        if (v < 0) { v = 0; }
        if (v > max) { v = max; }
        fput(vm, it, NJ_C_GAUGE, "gaValue", D_INT, v);
        item_state_changed(vm, it);
        nj_midp_repaint(vm);
        return 1;
    }
    if (isa(vm, it, NJ_C_TEXTFIELD)) {
        /* Up/down traverses Form items. Native editor left/right owns the
         * caret; trapping traversal here made a focused field inescapable. */
        return 0;
    }
    if (isa(vm, it, NJ_C_DATEFIELD)) {
        nj_s8 t = df_millis(vm, it);
        nj_s4 mode = fget(vm, it, NJ_C_DATEFIELD, "dfMode", D_INT);
        nj_s8 step = (mode == 2) ? 60000 : (nj_s8)86400000;   /* TIME vs DATE */
        t += (nj_s8)delta * step;
        df_set_millis(vm, it, t);
        item_state_changed(vm, it);
        nj_midp_repaint(vm);
        return 1;
    }
    return 0;
}

/* Activate the item that currently has the Form's focus. */
static int form_item_activate(nj_vm *vm, nj_ref form)
{
    nj_ref items = rget(vm, form, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 idx = fget(vm, form, NJ_C_FORM, "fmIndex", D_INT);
    nj_ref it;

    if (!items || idx < 0 || (nj_u4)idx >= items->length) {
        return 0;
    }
    it = nj_array_get_ref(items, (nj_u4)idx);
    if (!it) {
        return 0;
    }
    if (isa(vm, it, NJ_C_CHOICEGROUP)) {
        nj_s4 sel = fget(vm, it, NJ_C_CHOICEGROUP, "cgIndex", D_INT);
        nj_s4 mode = fget(vm, it, NJ_C_CHOICEGROUP, "cgType", D_INT);
        (void)mode;
        if (sel >= 0) {
            /* Toggle the element under the cursor (MULTIPLE) or select it
             * exclusively (EXCLUSIVE / IMPLICIT). */
            nj_field *fa = fld(vm, NJ_C_CHOICEGROUP, "cgSelected", "[Z", 0);
            nj_ref arr = fa ? nj_field_read_ref(vm, it, fa) : NULL;
            nj_s4 mode2 = fget(vm, it, NJ_C_CHOICEGROUP, "cgType", D_INT);
            if (arr && (nj_u4)sel < arr->length) {
                if (mode2 == 1 || mode2 == NJ_CHOICE_POPUP) {
                    nj_u4 k;
                    for (k = 0u; k < arr->length; k++) {
                        arr->u.bytes[k] = 0;
                    }
                    arr->u.bytes[sel] = 1;
                } else {
                    arr->u.bytes[sel] = (nj_u1)(arr->u.bytes[sel] ? 0 : 1);
                }
            }
            item_state_changed(vm, it);
            nj_midp_repaint(vm);
            return 1;
        }
    }
    if (isa(vm, it, NJ_C_GAUGE)) {
        /* An interactive gauge ignores a plain activation. */
        return 0;
    }
    /* Anything else may carry its own default command. */
    {
        nj_ref c = rget(vm, it, NJ_C_ITEM, "itDefaultCmd", D_CMD);
        if (c) {
            return item_command_dispatch(vm, it, c);
        }
    }
    return 0;
}

/*
 * The Item that currently owns the Form's focus.  CustomItem is the only Item
 * with a keyboard contract, so key dispatch asks for this before the built-in
 * navigation consumes the event.
 */
static nj_ref form_focused_item(nj_vm *vm, nj_ref form)
{
    nj_ref items = rget(vm, form, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 idx = fget(vm, form, NJ_C_FORM, "fmIndex", D_INT);

    if (!items || idx < 0 || (nj_u4)idx >= items->length) {
        return NULL;
    }
    return nj_array_get_ref(items, (nj_u4)idx);
}

/* Call keyPressed/keyReleased/keyRepeated on the focused CustomItem. */
static int form_customitem_key(nj_vm *vm, nj_ref form, const char *method,
                               int code)
{
    nj_ref it = form_focused_item(vm, form);
    nj_value a[1];

    if (!it || !isa(vm, it, NJ_C_CUSTOMITEM)) {
        return 0;
    }
    a[0].i = code;
    (void)nj_call(vm, it, NJ_C_CUSTOMITEM, method, "(I)V", a, NULL);
    return 1;
}

static int screen_activate(nj_vm *vm, nj_ref d)
{
    if (isa(vm, d, NJ_C_LIST)) {
        /* For an IMPLICIT List the select action is the List's own command. */
        nj_ref sel = rgets(vm, NJ_C_LIST, "SELECT_COMMAND", D_CMD);
        nj_ref listener = rget(vm, d, NJ_C_DISPLAYABLE, F_D_LISTENER, D_CL);
        if (sel && listener) {
            return command_dispatch(vm, d, sel);
        }
        return 0;
    }
    if (isa(vm, d, NJ_C_FORM)) {
        if (form_item_activate(vm, d)) {
            return 1;
        }
    }
    if (isa(vm, d, NJ_C_ALERT)) {
        /* Dismissing an Alert returns to the screen that raised it. */
        nj_ref sel = rgets(vm, NJ_C_ALERT, "DISMISS_COMMAND", D_CMD);
        nj_ref listener = rget(vm, d, NJ_C_DISPLAYABLE, F_D_LISTENER, D_CL);
        if (sel && listener) {
            return command_dispatch(vm, d, sel);
        }
        return 0;
    }
    return screen_command_activate(vm, d, 0);
}

/*
 * Deliver a key to the current non-Canvas Displayable.  Returns 1 when the
 * screen consumed it.
 */
static int text_editor_key(nj_vm *vm, nj_ref d, int action);

static int displayable_key(nj_vm *vm, nj_ref d, int action, int down)
{
    if (!d) {
        return 0;
    }
    /*
     * A focused CustomItem owns the keyboard for the keys the built-in Form
     * does not need itself: FIRE and the other non-navigation keys.  UP/DOWN
     * still move the Form's focus and the soft keys still reach the screen
     * Commands, so a game item can never lock the user out of a form.
     */
    if (!down) {
        if (!ui_is_up(action) && !ui_is_down(action) &&
            action != NJ_MIDP_KEY_SOFT1 && action != NJ_MIDP_KEY_SOFT2 &&
            isa(vm, d, NJ_C_FORM) &&
            form_customitem_key(vm, d, "keyReleased", action)) {
            return 1;
        }
        return 0;   /* the built-in widgets act on key-down */
    }
    /* A focused TextBox/TextField owns the editing keys, as on the reference
     * runtime.  Keys the editor does not take (soft keys and the rest) still
     * reach the Commands below. */
    if (text_editor_key(vm, d, action)) {
        return 1;
    }
    if (!ui_is_up(action) && !ui_is_down(action) &&
        action != NJ_MIDP_KEY_SOFT1 && action != NJ_MIDP_KEY_SOFT2 &&
        isa(vm, d, NJ_C_FORM) &&
        form_customitem_key(vm, d, "keyPressed", action)) {
        return 1;
    }
    if (ui_is_up(action)) {
        if (isa(vm, d, NJ_C_FORM)) {
            if (form_item_key(vm, d, -1)) {
                return 1;
            }
        }
        return screen_move(vm, d, -1);
    }
    if (ui_is_down(action)) {
        if (isa(vm, d, NJ_C_FORM)) {
            if (form_item_key(vm, d, 1)) {
                return 1;
            }
        }
        return screen_move(vm, d, 1);
    }
    if (ui_is_fire(action)) {
        return screen_activate(vm, d);
    }
    if (action == NJ_MIDP_KEY_SOFT1 || action == NJ_MIDP_KEY_SOFT2) {
        if (screen_command_activate(vm, d, action == NJ_MIDP_KEY_SOFT2)) {
            return 1;
        }
        /* Preserve selection/dismissal for implicit Lists and Alerts that
         * have no explicit command assigned to this key. */
        return screen_activate(vm, d);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Canvas event delivery                                               */
/* ------------------------------------------------------------------ */
/*
 * The Canvas event methods are ABSTRACT on Canvas, exactly as MIDP requires:
 * a subclass that forgets to override paint() must fail loudly instead of
 * leaving a blank screen.
 *
 * nj_call() runs the resolved method directly, so an abstract method with no
 * implementation would surface as UnsatisfiedLinkError (there is no native to
 * bind).  The receiver's own vtable is therefore checked first: if the method
 * that would run is still abstract, that is an AbstractMethodError, which is
 * what a device reports and what the MIDlet can actually catch.
 */
static int canvas_call_abstract(nj_vm *vm, nj_ref canvas, const char *name,
                                const char *desc, nj_value *a, int *why)
{
    nj_method *m;
    nj_status st;

    if (why) {
        *why = 0;
    }
    if (!canvas || !canvas->cls) {
        if (why) { *why = 1; }
        return 0;
    }
    m = nj_method_lookup(canvas->cls, name, desc);
    if (m && !m->code && (m->flags & NJ_ACC_ABSTRACT) != 0u) {
        (void)nj_throw(vm, "java/lang/AbstractMethodError", name);
        if (why) { *why = 2; }
        return 0;
    }
    st = nj_call(vm, canvas, NJ_C_CANVAS, name, desc, a, NULL);
    if (why) {
        *why = (st == NJ_OK) ? 0 : (int)st;
    }
    return st == NJ_OK;
}

static int canvas_call(nj_vm *vm, nj_ref canvas, const char *name, int argc,
                       nj_value *a)
{
    const char *desc;

    switch (argc) {
    case 1:  desc = "(I)V"; break;
    case 2:  desc = "(II)V"; break;
    case 0:  desc = "()V"; break;
    default: return 0;
    }
    return canvas_call_abstract(vm, canvas, name, desc, a, NULL);
}

/* paint() takes a Graphics, so it needs its own descriptor. */
static int canvas_call_paint(nj_vm *vm, nj_ref canvas, nj_ref g, int *why)
{
    nj_value a[1];
    a[0].r = g;
    int local = 0;
    int ok = canvas_call_abstract(vm, canvas, "paint",
                                  "(L" NJ_C_GRAPHICS ";)V", a, &local);
    if (why) {
        *why = local;
    }
    return ok;
}

/*
 * Run the MIDlet's paint() with its Graphics rooted.
 *
 * paint() is Java: it allocates, so a collection can happen inside it.  The
 * only reference to this Graphics is a C local in the caller, which the
 * collector cannot see, so without a root it frees the object - and the
 * title's own `aload_1; invokevirtual drawImage` then dispatches on the freed
 * block.  That was a SIGSEGV inside nj_method_lookup on a receiver reported as
 * "idx=-1 super=(nil) mcount=1 flags=0": not one of this VM's classes.
 *
 * src/core/nj_internal.h states the rule this call site was breaking.
 */
static int canvas_visible(nj_vm *vm, nj_ref canvas);

/*
 * Paint the canvas with its Graphics rooted - and with showNotify()/
 * sizeChanged() inside the root too.
 *
 * Both halves are Java and both allocate, and the Graphics exists only in the
 * caller's C local.  Rooting around paint() alone was not enough and did not
 * fix anything: showNotify() runs first and the collection it triggers freed
 * the Graphics before paint() was reached, so a title's own
 * `aload_1; invokevirtual drawImage` dispatched on the freed block - SIGSEGV
 * inside nj_method_lookup on a receiver that was not one of this VM's classes
 * (idx=-1, super=nil).  It looked like a bad class table; it was a live
 * reference nobody was holding.
 */
static int canvas_call_paint_rooted(nj_vm *vm, nj_ref canvas, nj_ref g,
                                    int *why)
{
    nj_u4 mark = nj_root_mark(vm);
    int ok;

    g = nj_root(vm, g);
    (void)canvas_visible(vm, canvas);
    ok = canvas_call_paint(vm, canvas, g, why);
    nj_root_release(vm, mark);
    return ok;
}

/* Deliver sizeChanged(w, h) once for a given screen size.
 *
 * The first delivery historically happened lazily from canvas_visible() on the
 * first paint, i.e. after startApp() had returned and after any game thread it
 * started was running.  NeonRunner stores its boot renderer into `a` on the
 * game thread and its sizeChanged(240, 320) restores `a` from a not-yet-set
 * backup: delivering the size after that store destroyed the renderer and the
 * title painted a null-pointer exception forever.  A real handset shows the
 * Canvas (and runs sizeChanged) while the MIDlet thread is still inside
 * startApp()/setCurrent(), before the game thread's run() body gets going, so
 * deliver the first size from nj_midp_set_current() and remember which size
 * was delivered.  Resizes still go through canvas_visible() on the frame that
 * paints at the new size.
 */
static int canvas_deliver_size(nj_vm *vm, nj_ref canvas)
{
    nj_surface *scr = nj_midp_screen(vm);
    int w, h;

    if (!scr) {
        return 1;
    }
    w = fget(vm, canvas, NJ_C_CANVAS, F_C_SIZEW, D_INT);
    h = fget(vm, canvas, NJ_C_CANVAS, F_C_SIZEH, D_INT);
    if (w == scr->width && h == scr->height) {
        return 1;
    }
    {
        nj_value a[2];
        a[0].i = scr->width;
        a[1].i = scr->height;
        (void)canvas_call(vm, canvas, "sizeChanged", 2, a);
        if (vm->exception) {
            return 0;
        }
    }
    fput(vm, canvas, NJ_C_CANVAS, F_C_SIZEW, D_INT, scr->width);
    fput(vm, canvas, NJ_C_CANVAS, F_C_SIZEH, D_INT, scr->height);
    return 1;
}

static int canvas_visible(nj_vm *vm, nj_ref canvas)
{
    /*
     * sizeChanged(w, h) first, then showNotify() - the order MIDP specifies.
     *
     * This was never called at all, and a game that computes its layout there
     * drew nothing: Game15MIDlet's paint() uses offsetX/offsetY/cellSize, all
     * set in sizeChanged(), so every grid line was drawn at (0,0) and the whole
     * puzzle came out as one black dot in the corner.
     *
     * The first sizeChanged() is normally delivered from nj_midp_set_current()
     * (see canvas_deliver_size()); this call covers the case where the screen
     * changed size while the canvas was showing, and the fallback when the
     * synchronous delivery was interrupted by a title exception.
     */
    if (isa(vm, canvas, NJ_C_CANVAS) && !canvas_deliver_size(vm, canvas)) {
        return 0;
    }
    if (!fget(vm, canvas, NJ_C_CANVAS, F_C_VISIBLE, D_BOOL)) {
        (void)canvas_call(vm, canvas, "showNotify", 0, NULL);
        fput(vm, canvas, NJ_C_CANVAS, F_C_VISIBLE, D_BOOL, 1);
        if (vm->exception) {
            return 0;
        }
    }
    if (!fget(vm, canvas, NJ_C_CANVAS, F_C_PRESSED, D_BOOL)) {
        (void)canvas_call(vm, canvas, "drawNotify", 0, NULL);
        fput(vm, canvas, NJ_C_CANVAS, F_C_PRESSED, D_BOOL, 1);
    }
    return 1;
}

void nj_midp_deliver_show(nj_vm *vm)
{
    nj_ref d;

    if (!vm || !vm->show_pending) {
        return;
    }
    d = nj_midp_current(vm);
    vm->show_pending = 0u;
    vm->show_ref = 0;
    if (!d) {
        return;
    }
    /*
     * Deliver the event now, from whatever yield point noticed it.  A handset
     * event thread does this between two bytecode quanta of the MIDlet: the
     * loader loop sees isShown() false for its first iterations and true once
     * it yields through repaint()/serviceRepaints().  A Canvas gets the full
     * showNotify()/drawNotify() pair (canvas_visible() also delivers a pending
     * sizeChanged()); other Displayables have no show callbacks in MIDP and
     * only their shown state changes, so nothing else is needed.
     */
    if (isa(vm, d, NJ_C_CANVAS)) {
        if (!canvas_visible(vm, d) && vm->exception) {
            nj_clear_exception(vm);
        }
    }
}

/*
 * Keep the sticky key bitmap in step: GameCanvas.getKeyStates() reads it.
 *
 * Keep two bitmaps: current holds and presses latched since the last poll.
 * A release clears only the held bitmap; getKeyStates() consumes only the
 * latch. A quick tap remains visible once, and a hold survives every poll. */

static void canvas_keys_update(nj_vm *vm, nj_ref canvas, int code, int down)
{
    int mask;

    nj_s4 held;

    if (!canvas) {
        return;
    }
    mask = midp_key_state_bit(code);
    if (mask == 0) {
        return;
    }
    held = fget(vm, canvas, NJ_C_CANVAS, NJ_F_C_HELD, D_INT);
    fput(vm, canvas, NJ_C_CANVAS, NJ_F_C_HELD, D_INT,
         down ? held | mask : held & ~mask);
    if (down) {
        nj_s4 keys = fget(vm, canvas, NJ_C_CANVAS, F_C_KEYS, D_INT);
        fput(vm, canvas, NJ_C_CANVAS, F_C_KEYS, D_INT, keys | mask);
    }
}

/*
 * The character a key code stands for.
 *
 * MIDP's keypad is twelve keys, so the characters it can produce are the ten
 * digits, '*' and '#'; every other key has none.  A port that knows what the
 * user actually typed passes that in instead (see nj_midp_key_char).
 */
static int midp_key_char(int code)
{
    if (code >= 48 && code <= 57) {
        return code;               /* '0' .. '9' */
    }
    if (code == 42) {
        return '*';
    }
    if (code == 35) {
        return '#';
    }
    return 0;
}

/*
 * Displayable.getKeyChar(): the character of the key that was pressed.
 *
 * The runtime had no getKeyChar() at all, so a title that asked for it - which
 * is what a Canvas that draws its own editor does - got a NoSuchMethodError on
 * the first key press and the input was lost.
 */
NJFN(d_getKeyChar)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_DISPLAYABLE, NJ_F_D_KEYCHAR, D_INT);
    return NJ_OK;
}

static int nj_midp_key_char_inner(nj_vm *vm, int key, int down, nj_u4 ch);
static int nj_midp_pointer_inner(nj_vm *vm, int x, int y, int kind);

int nj_midp_key_char(nj_vm *vm, int key, int down, nj_u4 ch)
{
    int r;

    if (vm) {
        vm->in_callback++;
    }
    r = nj_midp_key_char_inner(vm, key, down, ch);
    if (vm) {
        vm->in_callback--;
    }
    return r;
}

int nj_midp_pointer(nj_vm *vm, int x, int y, int kind)
{
    int r;

    if (vm) {
        vm->in_callback++;
        /* The single-pointer entry points (tests, desktop mouse) feed the
         * Nokia listener as finger 0 so a touchscreen title still sees them. */
        nj_nokia_mpt_pointer(vm, 0, x, y, kind);
    }
    r = nj_midp_pointer_inner(vm, x, y, kind);
    if (vm) {
        vm->in_callback--;
    }
    return r;
}

/*
 * Multi-touch entry point.
 *
 * Every finger updates the Nokia MultipointTouch listener, because that API
 * reports the whole hand.  The Canvas pointer callbacks stay single-pointer:
 * the first finger down owns them, extra fingers neither press nor drag them,
 * and the owner is released only when that finger lifts.  That matches what a
 * handset with the Nokia API did (its touch UI drove the listener and the
 * Canvas callbacks were not called for every finger).
 */
int nj_midp_pointer_multi(nj_vm *vm, int id, int x, int y, int kind)
{
    nj_ref d;
    int owner;
    int cx = x, cy = y;
    int primary;
    int r;

    if (!vm) {
        return 0;
    }
    owner = (int)vm->ptr_owner_plus1 - 1;
    d = nj_midp_current(vm);
    if (!d) {
        return 0;
    }
    if (isa(vm, d, NJ_C_CANVAS)) {
        int cw = fget(vm, d, NJ_C_CANVAS, F_C_WIDTH, D_INT);
        int ch = fget(vm, d, NJ_C_CANVAS, F_C_HEIGHT, D_INT);
        nj_surface *s = nj_midp_screen(vm);

        if (s && cw > 0 && ch > 0 && (cw != s->width || ch != s->height)) {
            cx = x * cw / s->width;
            cy = y * ch / s->height;
        }
    }
    if (id >= 0) {
        nj_nokia_mpt_pointer(vm, id, cx, cy, kind);
    }
    if (kind == NJ_POINTER_DOWN) {
        if (owner < 0) {
            owner = id;
        }
        primary = (owner == id);
    } else {
        /*
         * A move/lift without a recorded down still belongs to the single
         * pointer: desktop mouse ports and the scripted fixtures send bare
         * drags, and before multi-touch every pointer event reached the
         * Canvas.  Only a second finger (an id that never owned the canvas)
         * is filtered out.
         */
        if (owner < 0) {
            owner = id;
        }
        primary = (owner == id);
    }
    if (primary && id >= 0 && id < 255) {
        vm->ptr_owner_plus1 = (nj_u1)(owner + 1);
    }
    if (!primary) {
        return 1;   /* the listener consumed it; Canvas was not the owner */
    }
    vm->in_callback++;
    r = nj_midp_pointer_inner(vm, x, y, kind);
    vm->in_callback--;
    if (kind == NJ_POINTER_UP && owner == id) {
        vm->ptr_owner_plus1 = 0;
    }
    return r;
}

int nj_midp_key(nj_vm *vm, int key, int down)
{
    return nj_midp_key_char(vm, key, down, 0u);
}

static int nj_midp_key_char_inner(nj_vm *vm, int key, int down, nj_u4 ch)
{
    nj_ref d;
    int code;
    int consumed = 0;
    nj_value a[1];

    if (!vm) {
        return 0;
    }
    d = nj_midp_current(vm);
    if (!d) {
        return 0;
    }
    code = nj_key_to_midp(key);
    if (code == 0 && key != 0) {
        /* Not a key we know: pass the raw value on so a Canvas can still see
         * it through getKeyCode()/getGameAction(). */
        code = (key > 0 && key < 0x10000) ? key : 0;
    }
    if (code == 0 && ch != 0u && ch < 0x10000u) {
        /* A typed character with no key of its own: the character IS the code.
         * A Canvas that draws its own editor expects to see the key it
         * pressed, and there is no keypad key for a letter. */
        code = (int)ch;
    }
    if (down) {
        /* Remember the character for getKeyChar().  The port's character wins:
         * it is what the user actually typed. */
        fput(vm, d, NJ_C_DISPLAYABLE, NJ_F_D_KEYCHAR, D_INT,
             ch != 0u ? (int)ch : midp_key_char(code));
    }

    if (isa(vm, d, NJ_C_CANVAS)) {
        int suppressed = isa(vm, d, NJ_C_GAMECANVAS) &&
                         fget(vm, d, NJ_C_GAMECANVAS, F_GC_SUPPRESS, D_BOOL);
        canvas_keys_update(vm, d, code, down);

        /*
         * A soft key belongs to the COMMANDS when the Canvas has any.  The
         * check is on key-down only: a soft key that fired on release as well
         * would run the command twice for one press.
         */
        if (down && (key == NJ_KEY_SOFT_LEFT || key == NJ_KEY_SOFT_RIGHT)
            && cmd_count(vm, d) > 0) {
            (void)canvas_visible(vm, d);
            if (canvas_command_activate(vm, d, key)) {
                return 1;
            }
        }

        if (code != 0) {
            /* Commands and built-in widgets use the logical keys above. Only
             * the Java Canvas receives handset-specific raw soft-key codes. */
            if (vm->motorola_softkeys && key == NJ_KEY_SOFT_LEFT) {
                code = -21;
            } else if (vm->motorola_softkeys && key == NJ_KEY_SOFT_RIGHT) {
                code = -22;
            }
            a[0].i = code;
            if (!suppressed) {
                (void)canvas_visible(vm, d);
                (void)canvas_call(vm, d, down ? "keyPressed" : "keyReleased", 1,
                                  a);
            }
            consumed = 1;
        }
        /*
         * An exception raised by keyPressed()/keyReleased() - including the
         * AbstractMethodError for an unimplemented hook - is left pending so
         * the caller sees it.
         */
        if (vm->exception) {
            return consumed;
        }
    }
    if (!consumed) {
        /*
         * A built-in screen owns the keyboard entirely: a MIDlet never sees a
         * key while a Form/List/TextBox/Alert is showing, so the event counts
         * as consumed whether or not it moved the selection.  Returning 0 here
         * would invite the runner to act on a key the application is using as
         * a menu.
         */
        (void)displayable_key(vm, d, code, down);
        consumed = 1;
    }
    if (vm->exception) {
        return consumed;
    }
    /* A self-flushing GameCanvas publishes after its input-driven rendering
     * is complete. Do not turn input delivery into an implicit buffer copy;
     * a repaint explicitly queued by the callback remains pending. */
    if (consumed && !((vm->app_painted & 2u) && isa(vm, d, NJ_C_GAMECANVAS))) {
        nj_midp_repaint(vm);
    }
    return consumed;
}

int nj_midp_key_repeat(nj_vm *vm, int key)
{
    nj_ref d;
    if (!vm || !(d = nj_midp_current(vm))) {
        return 0;
    }
    if (isa(vm, d, NJ_C_CANVAS)) {
        nj_value ret;
        vm->in_callback++;
        if (nj_call(vm, d, NJ_C_CANVAS, "hasRepeatEvents", "()Z", NULL,
                    &ret) == NJ_OK && ret.i != 0) {
            int code = nj_key_to_midp(key);
            int suppressed = isa(vm, d, NJ_C_GAMECANVAS) &&
                             fget(vm, d, NJ_C_GAMECANVAS, F_GC_SUPPRESS,
                                  D_BOOL);
            if (code == 0 && key != 0) {
                code = (key > 0 && key < 0x10000) ? key : 0;
            }
            if (code != 0 && !(cmd_count(vm, d) > 0 &&
                               (key == NJ_KEY_SOFT_LEFT ||
                                key == NJ_KEY_SOFT_RIGHT))) {
                nj_value a[1];
                if (vm->motorola_softkeys && key == NJ_KEY_SOFT_LEFT) {
                    code = -21;
                } else if (vm->motorola_softkeys &&
                           key == NJ_KEY_SOFT_RIGHT) {
                    code = -22;
                }
                a[0].i = code;
                if (!suppressed) {
                    (void)canvas_visible(vm, d);
                    (void)canvas_call(vm, d, "keyRepeated", 1, a);
                }
                if (!vm->exception &&
                    !((vm->app_painted & 2u) &&
                      isa(vm, d, NJ_C_GAMECANVAS))) {
                    nj_midp_repaint(vm);
                }
            }
        }
        vm->in_callback--;
        return 1;
    }
    /* Keep host repeat for List/Form navigation. */
    /*
     * A focused CustomItem sees keyRepeated for the same keys that get
     * keyPressed; UP/DOWN keep repeating the Form's navigation instead.
     */
    {
        int code = nj_key_to_midp(key);
        if (code != 0 && !ui_is_up(code) && !ui_is_down(code) &&
            code != NJ_MIDP_KEY_SOFT1 && code != NJ_MIDP_KEY_SOFT2 &&
            isa(vm, d, NJ_C_FORM) &&
            form_customitem_key(vm, d, "keyRepeated", code)) {
            return 1;
        }
    }
    return nj_midp_key(vm, key, 1);
}

static int nj_midp_pointer_inner(nj_vm *vm, int x, int y, int kind)
{
    nj_ref d;
    int cx = x, cy = y;
    nj_value a[2];

    if (!vm) {
        return 0;
    }
    d = nj_midp_current(vm);
    if (!d) {
        return 0;
    }
    if (isa(vm, d, NJ_C_CANVAS)) {
        int cw = fget(vm, d, NJ_C_CANVAS, F_C_WIDTH, D_INT);
        int ch = fget(vm, d, NJ_C_CANVAS, F_C_HEIGHT, D_INT);
        nj_surface *s = nj_midp_screen(vm);
        const char *method;

        if (s && cw > 0 && ch > 0 && (cw != s->width || ch != s->height)) {
            cx = x * cw / s->width;
            cy = y * ch / s->height;
        }
        /*
         * A move is NOT a press.
         *
         * This used to be `down ? "pointerPressed" : "pointerReleased"`, and
         * NJ_EV_POINTER_MOVE arrives as 2 - truthy - so every drag reported
         * another press: a MIDlet following a finger got a stream of
         * pointerPressed() at the new coordinates and never one
         * pointerDragged(), while F_C_PRESSED was rewritten and the key state
         * was disturbed on every move.  pointerDragged is in the Canvas
         * contract and was simply unreachable.
         */
        if (kind == NJ_POINTER_MOVE) {
            method = "pointerDragged";
        } else {
            method = (kind == NJ_POINTER_DOWN) ? "pointerPressed" : "pointerReleased";
            canvas_keys_update(vm, d, 0, (kind == NJ_POINTER_DOWN));
        }
        a[0].i = cx;
        a[1].i = cy;
        if (!canvas_visible(vm, d)) {
            nj_clear_exception(vm);
            return 1;
        }
        /* Multi-touch titles drive their own UI from the Nokia listener;
         * that feed happens in nj_midp_pointer_multi()/nj_midp_pointer(), one
         * event per finger, before this single-pointer dispatch. */
        (void)canvas_call(vm, d, method, 2, a);
        if (vm->exception) {
            return 1;   /* the MIDlet's exception is the caller's to handle */
        }
        /* The pressed flag means "a pointer is down", which a move does not
         * change: clearing it here would make a drag look like a release to
         * every Canvas that reads isPointerPressed(). */
        if (kind != NJ_POINTER_MOVE) {
            fput(vm, d, NJ_C_CANVAS, F_C_PRESSED, D_BOOL,
                 (kind == NJ_POINTER_DOWN) ? 1 : 0);
        }
        if (!((vm->app_painted & 2u) && isa(vm, d, NJ_C_GAMECANVAS)))
            nj_midp_repaint(vm);
        return 1;
    }
    /* Built-in editors must focus the row under the finger. Treating a tap
     * as FIRE on the old focus could submit a registration Form instead of
     * opening its TextField (and never selected its password field). Use the
     * renderer's measurements, including title/ticker and row gaps. */
    if (kind == NJ_POINTER_DOWN &&
        (isa(vm, d, NJ_C_FORM) || isa(vm, d, NJ_C_TEXTBOX))) {
        nj_surface *s = nj_midp_screen(vm);
        nj_gfx g;
        ui_frame uf;
        nj_ref it = NULL;
        if (!s || x < 0 || x >= s->width || y < 0 || y >= s->height) {
            return 0;
        }
        nj_midp_gfx_init(vm, &g, s);
        ui_setup(vm, &g, d, &uf);
        if (y >= uf.content_y && y < uf.content_y + uf.content_h) {
            if (isa(vm, d, NJ_C_TEXTBOX)) {
                it = d;
            } else {
                nj_ref items = rget(vm, d, NJ_C_FORM, "fmItems", D_ITEMARR);
                nj_s4 n = fget(vm, d, NJ_C_FORM, "fmCount", D_INT);
                nj_s4 i;
                (void)form_layout(vm, d, &uf, 1);
                nj_s8 row_y = (nj_s8)uf.content_y-uf.scroll;
                for (i = 0; items && i < n && (nj_u4)i < items->length; i++) {
                    int h;
                    it = nj_array_get_ref(items, (nj_u4)i);
                    h = form_line_height(vm, it, &uf);
                    if (y >= row_y && y < row_y + h - UI_ROW_GAP) {
                        fput(vm, d, NJ_C_FORM, "fmIndex", D_INT, i);
                        break;
                    }
                    row_y += h;
                    it = NULL;
                }
            }
            if (!it) { return 0; }
            if (isa(vm, it, NJ_C_TEXTFIELD) || isa(vm, it, NJ_C_TEXTBOX)) {
                nj_ref disp = nj_midp_display(vm);
                /* A new session also reopens an IME dismissed with Android
                 * Back, even when the same editor and text remain focused. */
                if (disp) { rput(vm, disp, NJ_C_DISPLAY, "dpImeFocus", D_ITEM, NULL); }
                nj_midp_text_input_sync(vm);
                nj_midp_repaint(vm);
                return 1;
            }
            nj_midp_text_input_sync(vm);
            (void)form_item_activate(vm, d);
            nj_midp_repaint(vm);
            return 1;
        }
        /* Title/ticker taps do not activate a Form command. */
        if (y < s->height - UI_BAR_H) { return 0; }
    }
    /* A drag on a menu is not an activation. */
    if (kind == NJ_POINTER_DOWN) {
        int consumed = screen_activate(vm, d);
        nj_midp_repaint(vm);
        return consumed;
    }
    return 0;
}
