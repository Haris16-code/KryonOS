/* ================================================================== */
/* Item and the widgets                                                */
/* ================================================================== */

static void item_init_on(nj_vm *vm, nj_ref self)
{
    rput(vm, self, NJ_C_ITEM, "itLabel", D_STR, NULL);
    fput(vm, self, NJ_C_ITEM, "itLayout", D_INT, 0);
    fput(vm, self, NJ_C_ITEM, "itPrefW", D_INT, -1);
    fput(vm, self, NJ_C_ITEM, "itPrefH", D_INT, -1);
    fput(vm, self, NJ_C_ITEM, "itCmdType", D_INT, -1);
    rput(vm, self, NJ_C_ITEM, "itDefaultCmd", D_CMD, NULL);
    rput(vm, self, NJ_C_ITEM, "itCmdListener", D_ICL, NULL);
    rput(vm, self, NJ_C_ITEM, "itOwner", NULL, NULL);
    rput(vm, self, NJ_C_ITEM, "itImage", D_IMAGE, NULL);
}

NJFN(item_init)
{
    item_init_on(vm, NJ_THIS(args));
    return NJ_OK;
}

NJFN(item_getLabel)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_ITEM, "itLabel", D_STR);
    return NJ_OK;
}

NJFN(item_setLabel)
{
    rput(vm, NJ_THIS(args), NJ_C_ITEM, "itLabel", D_STR, NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(item_getLayout)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_ITEM, "itLayout", D_INT);
    return NJ_OK;
}

/* Item alignment occupies bits 0..1 and 4..5; MIDP 2.0 directives occupy
 * bits 8..14. In particular CENTER | NEWLINE_AFTER is the legal 0x203
 * used by JBenchmark 2's ChoiceGroup, ImageItem and Gauge. */
static int item_layout_valid(nj_s4 layout)
{
    return (layout & ~(nj_s4)0x7F33) == 0;
}

NJFN(item_setLayout)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 l = NJ_ARG_INT(args, 0);

    if (!item_layout_valid(l)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown layout directives");
    }
    fput(vm, self, NJ_C_ITEM, "itLayout", D_INT, l);
    if (l != -1) {
        fput(vm, self, NJ_C_ITEM, "itPrefW", D_INT, -1);
        fput(vm, self, NJ_C_ITEM, "itPrefH", D_INT, -1);
    }
    return NJ_OK;
}

NJFN(item_addCommand)
{
    nj_ref self = NJ_THIS(args);
    nj_ref c = NJ_ARG_REF(args, 0);
    nj_s4 t;

    if (!c) {
        return nj_throw(vm, "java/lang/NullPointerException", "command is null");
    }
    t = fget(vm, c, NJ_C_COMMAND, "cmdType", D_INT);
    /* MIDP recommends ITEM commands, but permits other command types. */
    fput(vm, self, NJ_C_ITEM, "itCmdType", D_INT, t);
    return NJ_OK;
}

NJFN(item_removeCommand)
{
    NJ_UNUSED(args);
    return NJ_OK;
}

NJFN(item_setItemCommandListener)
{
    rput(vm, NJ_THIS(args), NJ_C_ITEM, "itCmdListener", D_ICL,
         NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(item_getItemCommandListener)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_ITEM, "itCmdListener", D_ICL);
    return NJ_OK;
}

NJFN(item_setDefaultCommand)
{
    nj_ref self = NJ_THIS(args);
    nj_ref c = NJ_ARG_REF(args, 0);

    rput(vm, self, NJ_C_ITEM, "itDefaultCmd", D_CMD, c);
    return NJ_OK;
}

NJFN(item_getDefaultCommand)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_ITEM, "itDefaultCmd", D_CMD);
    return NJ_OK;
}

NJFN(item_setPreferredSize)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 w = NJ_ARG_INT(args, 0);
    nj_s4 h = NJ_ARG_INT(args, 1);

    if (w < -1 || h < -1) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "preferred size must be -1 or positive");
    }
    fput(vm, self, NJ_C_ITEM, "itPrefW", D_INT, w);
    fput(vm, self, NJ_C_ITEM, "itPrefH", D_INT, h);
    return NJ_OK;
}

NJFN(item_getMinimumWidth)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 w = fget(vm, self, NJ_C_ITEM, "itPrefW", D_INT);
    ret->i = (w < 0) ? 0 : w;
    return NJ_OK;
}

NJFN(item_getMinimumHeight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 h = fget(vm, self, NJ_C_ITEM, "itPrefH", D_INT);
    ret->i = (h < 0) ? 0 : h;
    return NJ_OK;
}

NJFN(item_getPreferredWidth)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 w = fget(vm, self, NJ_C_ITEM, "itPrefW", D_INT);
    if (w < 0) {
        w = 0;
    }
    if (w == 0) {
        w = 64;   /* the native UI's natural width for an unsized Item */
    }
    ret->i = w;
    return NJ_OK;
}

NJFN(item_getPreferredHeight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 h = fget(vm, self, NJ_C_ITEM, "itPrefH", D_INT);
    if (h < 0) {
        h = UI_ITEM_H;
    }
    ret->i = h;
    return NJ_OK;
}

NJFN(item_notifyStateChanged)
{
    item_state_changed(vm, NJ_THIS(args));
    return NJ_OK;
}

/* The default Item renderer asks the item for its text and height. */
NJFN(item_njText)
{
    ret->r = NULL;
    return NJ_OK;
}

NJFN(item_njHeight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 w = NJ_ARG_INT(args, 0);
    nj_s4 h = fget(vm, self, NJ_C_ITEM, "itPrefH", D_INT);
    NJ_UNUSED(w);
    ret->i = (h > 0) ? h : UI_ITEM_H;
    return NJ_OK;
}

NJFN(item_njSelected)
{
    NJ_UNUSED(args);
    ret->r = NULL;
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* CustomItem                                                          */
/* ------------------------------------------------------------------ */
/*
 * A CustomItem is an Item the game paints itself.  The C renderer cannot call
 * an abstract paint() through njDraw without a Graphics, and the Form path
 * does not expose its buffer to the item code, so each CustomItem owns a
 * private offscreen Image of its content rectangle.  paint() gets a Graphics
 * over that Image, in content coordinates, with a clip of exactly the content
 * rectangle; the result is blitted into the Form at the item's position.  One
 * Image and one Graphics live on the item, not one per frame.
 *
 * Everything the game can override is a normal virtual method: item_draw()
 * reaches customitem_render(), which calls getPrefContentWidth/Height and
 * paint() through nj_call(), so a Java subclass's overrides run.  The natives
 * below are only the MIDP default implementations.
 */
#define CI_MAX_W 1024
#define CI_MAX_H 2048

/* Query the content size and tell the item once when it changes. */
static void customitem_measure(nj_vm *vm, nj_ref self, int avail,
                               int *cw, int *ch)
{
    nj_value a[2];
    nj_s4 w, h, oldw, oldh;

    /*
     * MIDP gives the two calls different hints: getPrefContentHeight(width)
     * sees the available width, and getPrefContentWidth(height) sees the
     * height that was just chosen.
     */
    a[0].i = avail;
    h = nj_call_int(vm, self, NJ_C_CUSTOMITEM, "getPrefContentHeight", "(I)I",
                    a);
    if (vm->exception) {
        /* A broken sizing override must not leave the whole Form unpainted;
         * item_measure() takes the same view of njHeight(). */
        nj_clear_exception(vm);
        h = 0;
    }
    a[0].i = h;
    w = nj_call_int(vm, self, NJ_C_CUSTOMITEM, "getPrefContentWidth", "(I)I",
                    a);
    if (vm->exception) {
        nj_clear_exception(vm);
        w = 0;
    }
    if (w < 0) {
        w = 0;
    }
    if (h < 0) {
        h = 0;
    }
    if (avail > 0 && w > avail) {
        w = avail;
    }
    if (w > CI_MAX_W) {
        w = CI_MAX_W;
    }
    if (h > CI_MAX_H) {
        h = CI_MAX_H;
    }
    oldw = fget(vm, self, NJ_C_CUSTOMITEM, "ciContentW", D_INT);
    oldh = fget(vm, self, NJ_C_CUSTOMITEM, "ciContentH", D_INT);
    if (w != oldw || h != oldh) {
        fput(vm, self, NJ_C_CUSTOMITEM, "ciContentW", D_INT, w);
        fput(vm, self, NJ_C_CUSTOMITEM, "ciContentH", D_INT, h);
        a[0].i = w;
        a[1].i = h;
        (void)nj_call(vm, self, NJ_C_CUSTOMITEM, "sizeChanged", "(II)V", a,
                      NULL);
    }
    *cw = (int)w;
    *ch = (int)h;
}

/*
 * Make the offscreen Image and its Graphics match cw x ch and put the
 * Graphics back to the state a fresh one has: identity translate, the whole
 * Image as clip, black opaque ink.  The clip is the item rectangle by
 * construction, and because the Graphics is private to this item there is no
 * outer clip to save or restore.
 */
static nj_ref customitem_prepare(nj_vm *vm, nj_ref self, int cw, int ch)
{
    nj_ref img;
    nj_ref gfx;
    int iw = 0, ih = 0;

    if (cw <= 0 || ch <= 0) {
        return NULL;
    }
    img = rget(vm, self, NJ_C_CUSTOMITEM, "ciImage", D_IMAGE);
    if (img) {
        (void)img_dims(vm, img, &iw, &ih);
    }
    if (!img || iw != cw || ih != ch) {
        img = nj_midp_image_new(vm, cw, ch, 1);
        if (!img) {
            return NULL;
        }
        rput(vm, self, NJ_C_CUSTOMITEM, "ciImage", D_IMAGE, img);
        gfx = NULL;
    } else {
        gfx = rget(vm, self, NJ_C_CUSTOMITEM, "ciGraphics", D_GFX);
    }
    if (!gfx) {
        gfx = gfx_new(vm, img);
        if (!gfx) {
            return NULL;
        }
        rput(vm, self, NJ_C_CUSTOMITEM, "ciGraphics", D_GFX, gfx);
    } else if (gfx_reset(vm, gfx, img) != NJ_OK) {
        return NULL;
    }
    /* gfx_new() can collect: re-read the Image from the (rooted) item. */
    return rget(vm, self, NJ_C_CUSTOMITEM, "ciImage", D_IMAGE);
}

/*
 * Paint one CustomItem into the Form.  The label follows Item's convention
 * (small type above the content); the content height comes from njHeight(),
 * which is why form_line_height() and this renderer agree.
 */
static int customitem_render(nj_vm *vm, nj_gfx *g, nj_ref item,
                             const ui_frame *uf, int x, int y, int w,
                             int selected)
{
    nj_ref label = rget(vm, item, NJ_C_ITEM, "itLabel", D_STR);
    nj_ref img;
    nj_ref gfx;
    nj_image view;
    nj_value a[5];
    int cw = 0, ch = 0, labelh = 0, h;

    customitem_measure(vm, item, w, &cw, &ch);
    if (label && nj_string_len(label) > 0u) {
        nj_gfx_set_color(g, selected ? UI_SEL_FG : UI_DIM);
        labelh = ui_text(vm, g, uf->small, label, x, y, w);
        if (labelh < uf->small_h) labelh = uf->small_h;
    }
    img = customitem_prepare(vm, item, cw, ch);
    gfx = rget(vm, item, NJ_C_CUSTOMITEM, "ciGraphics", D_GFX);
    if (img && gfx && !vm->exception) {
        a[0].r = gfx;
        a[1].i = x;
        a[2].i = y + labelh;
        a[3].i = w;
        a[4].i = selected ? 1 : 0;
        (void)nj_call(vm, item, NJ_C_CUSTOMITEM, "njDraw",
                      "(L" NJ_C_GRAPHICS ";IIIZ)I", a, NULL);
        if (!vm->exception && nj_midp_image_view(vm, img, &view)) {
            nj_gfx_draw_image(g, &view, x, y + labelh, 0, 0, view.width,
                              view.height);
        }
    }
    h = labelh + ch;
    return (h > 0) ? h : UI_ITEM_H;
}

/* CustomItem(String label) */
NJFN(ci_init)
{
    nj_ref self = NJ_THIS(args);

    item_init_on(vm, self);
    rput(vm, self, NJ_C_ITEM, "itLabel", D_STR, NJ_ARG_REF(args, 0));
    fput(vm, self, NJ_C_CUSTOMITEM, "ciPrefW", D_INT, -1);
    fput(vm, self, NJ_C_CUSTOMITEM, "ciPrefH", D_INT, -1);
    fput(vm, self, NJ_C_CUSTOMITEM, "ciContentW", D_INT, -1);
    fput(vm, self, NJ_C_CUSTOMITEM, "ciContentH", D_INT, -1);
    fput(vm, self, NJ_C_CUSTOMITEM, "ciMods", D_INT, -1);
    rput(vm, self, NJ_C_CUSTOMITEM, "ciImage", D_IMAGE, NULL);
    rput(vm, self, NJ_C_CUSTOMITEM, "ciGraphics", D_GFX, NULL);
    return NJ_OK;
}

/* The default paint() does nothing; a Java subclass overrides it. */
NJFN(ci_paint)
{
    NJ_UNUSED(args);
    return NJ_OK;
}

/* setPreferredSize(int w, int h): -1 means "no preference". */
NJFN(ci_setPreferredSize)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 w = NJ_ARG_INT(args, 0);
    nj_s4 h = NJ_ARG_INT(args, 1);

    if (w < -1 || h < -1) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "preferred size must be -1 or positive");
    }
    fput(vm, self, NJ_C_CUSTOMITEM, "ciPrefW", D_INT, w);
    fput(vm, self, NJ_C_CUSTOMITEM, "ciPrefH", D_INT, h);
    return NJ_OK;
}

/*
 * MIDP's defaults: the preferred size is the minimum size unless
 * setPreferredSize() supplied one.  getMinContentWidth/Height answer 0, which
 * is the smallest legal content rectangle.
 */
NJFN(ci_getPrefContentWidth)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 w = fget(vm, self, NJ_C_CUSTOMITEM, "ciPrefW", D_INT);

    if (w < 0) {
        w = nj_call_int(vm, self, NJ_C_CUSTOMITEM, "getMinContentWidth", "()I",
                        NULL);
    }
    ret->i = (w > 0) ? w : 0;
    return NJ_OK;
}

NJFN(ci_getPrefContentHeight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 h = fget(vm, self, NJ_C_CUSTOMITEM, "ciPrefH", D_INT);

    if (h < 0) {
        h = nj_call_int(vm, self, NJ_C_CUSTOMITEM, "getMinContentHeight", "()I",
                        NULL);
    }
    ret->i = (h > 0) ? h : 0;
    return NJ_OK;
}

NJFN(ci_getMinContentWidth)
{
    NJ_UNUSED(args);
    ret->i = 0;
    return NJ_OK;
}

NJFN(ci_getMinContentHeight)
{
    NJ_UNUSED(args);
    ret->i = 0;
    return NJ_OK;
}

NJFN(ci_getContentWidth)
{
    nj_s4 w = fget(vm, NJ_THIS(args), NJ_C_CUSTOMITEM, "ciContentW", D_INT);
    ret->i = (w > 0) ? w : 0;
    return NJ_OK;
}

NJFN(ci_getContentHeight)
{
    nj_s4 h = fget(vm, NJ_THIS(args), NJ_C_CUSTOMITEM, "ciContentH", D_INT);
    ret->i = (h > 0) ? h : 0;
    return NJ_OK;
}

/* The default notification is empty; the size is already recorded. */
NJFN(ci_sizeChanged)
{
    NJ_UNUSED(args);
    return NJ_OK;
}

NJFN(ci_repaint)
{
    nj_midp_repaint(vm);
    c_paint_now(vm);
    return NJ_OK;
}

/* CustomItem.invalidate(): mark the item dirty and let the next Form paint
 * pick the change up.  repaint() draws immediately; invalidate() must not. */
NJFN(ci_invalidate)
{
    nj_midp_repaint(vm);
    return NJ_OK;
}

/*
 * The modes the Form dispatcher actually delivers to a focused CustomItem:
 * key press, release and repeat.  Pointer events go to a Canvas only, and
 * traversal is not implemented, so neither is advertised.
 */
#define CI_MODES (4 | 8 | 16)   /* KEY_PRESS | KEY_RELEASE | KEY_REPEAT */

NJFN(ci_getInteractionModes)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 m = fget(vm, self, NJ_C_CUSTOMITEM, "ciMods", D_INT);

    if (m < 0) {
        m = CI_MODES;
        fput(vm, self, NJ_C_CUSTOMITEM, "ciMods", D_INT, m);
    }
    ret->i = m;
    return NJ_OK;
}

NJFN(ci_traverse)
{
    NJ_UNUSED(args);
    ret->i = 0;   /* boolean false: this runtime does not traverse items */
    return NJ_OK;
}

/* The same keycode -> game-action table Canvas uses. */
NJFN(ci_getGameAction)
{
    nj_s4 code = NJ_ARG_INT(args, 0);
    ret->i = midp_game_action(code);
    return NJ_OK;
}

NJFN(ci_traverseOut)
{
    NJ_UNUSED(args);
    return NJ_OK;
}

NJFN(ci_isFocusable)
{
    NJ_UNUSED(args);
    ret->i = 1;
    return NJ_OK;
}

#define CI_KEY_STUB(fn)           \
    NJFN(fn)                      \
    {                             \
        NJ_UNUSED(args);          \
        return NJ_OK;             \
    }

CI_KEY_STUB(ci_keyPressed)
CI_KEY_STUB(ci_keyReleased)
CI_KEY_STUB(ci_keyRepeated)
CI_KEY_STUB(ci_pointerPressed)
CI_KEY_STUB(ci_pointerReleased)
CI_KEY_STUB(ci_pointerDragged)

#undef CI_KEY_STUB

NJFN(ci_njText)
{
    ret->r = NULL;
    return NJ_OK;
}

NJFN(ci_njHeight)
{
    int cw = 0, ch = 0;

    customitem_measure(vm, NJ_THIS(args), NJ_ARG_INT(args, 0), &cw, &ch);
    ret->i = ch;
    return NJ_OK;
}

/*
 * Called by customitem_render() with the item's private Graphics.  paint()
 * runs in content coordinates; the caller blits the result into the Form.
 */
NJFN(ci_njDraw)
{
    nj_ref self = NJ_THIS(args);
    nj_ref gfx = NJ_ARG_REF(args, 0);
    nj_value a[3];
    nj_gfx g;
    nj_surface sc;
    nj_s4 cw = fget(vm, self, NJ_C_CUSTOMITEM, "ciContentW", D_INT);
    nj_s4 ch = fget(vm, self, NJ_C_CUSTOMITEM, "ciContentH", D_INT);

    if (!gfx || cw <= 0 || ch <= 0) {
        ret->i = (ch > 0) ? ch : 0;
        return NJ_OK;
    }
    /*
     * The Graphics belongs to this item alone, so the item rectangle is the
     * only clip there is to install and there is no outer clip to restore.
     * paint() sees content coordinates starting at (0, 0).
     */
    if (gfx_load(vm, gfx, &g, &sc)) {
        nj_gfx_set_clip(&g, 0, 0, (int)cw, (int)ch);
        gfx_store_clip(vm, gfx, &g);
    }
    a[0].r = gfx;
    a[1].i = cw;
    a[2].i = ch;
    (void)nj_call(vm, self, NJ_C_CUSTOMITEM, "paint",
                  "(L" NJ_C_GRAPHICS ";II)V", a, NULL);
    ret->i = ch;
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* StringItem / Spacer                                                 */
/* ------------------------------------------------------------------ */
/* PLAIN / HYPERLINK / BUTTON, mirroring StringItem's appearance modes. */
static const char *string_item_appearance(nj_s4 mode)
{
    switch ((int)mode) {
    case 1: return "> ";
    case 2: return "[ ";
    default: return "";
    }
}

/* StringItem(String label, String text[, int appearanceMode]) */
static nj_status si_init_common(nj_vm *vm, nj_ref self, nj_value *args,
                                nj_s4 mode)
{
    item_init_on(vm, self);
    if (mode < 0 || mode > 2) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown appearance mode");
    }
    rput(vm, self, NJ_C_ITEM, "itLabel", D_STR, NJ_ARG_REF(args, 0));
    rput(vm, self, NJ_C_STRINGITEM, "siText", D_STR, NJ_ARG_REF(args, 1));
    fput(vm, self, NJ_C_STRINGITEM, "siMode", D_INT, mode);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(si_init)
{
    return si_init_common(vm, NJ_THIS(args), args, 0);
}

NJFN(si_init_mode)
{
    return si_init_common(vm, NJ_THIS(args), args, NJ_ARG_INT(args, 2));
}

NJFN(si_getFont)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_STRINGITEM, "siFont", D_FONT);
    return NJ_OK;
}

NJFN(si_setFont)
{
    nj_ref self = NJ_THIS(args);
    nj_ref f = NJ_ARG_REF(args, 0);
    if (!f) {
        return nj_throw(vm, "java/lang/NullPointerException", "font is null");
    }
    rput(vm, self, NJ_C_STRINGITEM, "siFont", D_FONT, f);
    return NJ_OK;
}

NJFN(si_getText)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_STRINGITEM, "siText", D_STR);
    return NJ_OK;
}

NJFN(si_setText)
{
    rput(vm, NJ_THIS(args), NJ_C_STRINGITEM, "siText", D_STR,
         NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(si_getAppearanceMode)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_STRINGITEM, "siMode", D_INT);
    return NJ_OK;
}

NJFN(si_addCommand)
{
    nj_ref self = NJ_THIS(args);
    nj_ref c = NJ_ARG_REF(args, 0);

    if (!c) {
        return nj_throw(vm, "java/lang/NullPointerException", "command is null");
    }
    rput(vm, self, NJ_C_STRINGITEM, "siCmd", D_CMD, c);
    return NJ_OK;
}

NJFN(si_removeCommand)
{
    nj_ref self = NJ_THIS(args);
    nj_ref c = NJ_ARG_REF(args, 0);
    if (c && c == rget(vm, self, NJ_C_STRINGITEM, "siCmd", D_CMD)) {
        rput(vm, self, NJ_C_STRINGITEM, "siCmd", D_CMD, NULL);
    }
    return NJ_OK;
}

NJFN(si_setItemCommandListener)
{
    /* The dispatcher (item_command_dispatch) reads Item's itCmdListener for
     * every Item, StringItem included.  Writing a StringItem-only copy here
     * meant a listener set on a StringItem was never called. */
    rput(vm, NJ_THIS(args), NJ_C_ITEM, "itCmdListener", D_ICL,
         NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(si_njText)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = rget(vm, self, NJ_C_STRINGITEM, "siText", D_STR);
    nj_ref cmd = rget(vm, self, NJ_C_STRINGITEM, "siCmd", D_CMD);
    nj_s4 mode = fget(vm, self, NJ_C_STRINGITEM, "siMode", D_INT);
    const char *prefix = string_item_appearance(mode);

    if (cmd && mode != 0) {
        nj_ref label = rget(vm, cmd, NJ_C_COMMAND, "cmdLabel", D_STR);
        nj_ref out;
        nj_u2 buf[128];
        int n = 0;
        const char *p = prefix;
        while (*p && n < 120) { buf[n++] = (nj_u2)(nj_u1)*p++; }
        if (s) {
            int i;
            nj_u4 sn = nj_string_len(s);
            for (i = 0; (nj_u4)i < sn && n < 120; i++) {
                buf[n++] = nj_string_chars(s)[i];
            }
        }
        if (label) {
            int i;
            nj_u4 ln = nj_string_len(label);
            buf[n++] = ' ';
            for (i = 0; (nj_u4)i < ln && n < 126; i++) {
                buf[n++] = nj_string_chars(label)[i];
            }
        }
        out = nj_new_string_utf16(vm, buf, n);
        if (!out) {
            return NJ_ERR;
        }
        ret->r = out;
        return NJ_OK;
    }
    ret->r = s;
    return NJ_OK;
}

NJFN(si_njHeight)
{
    const nj_font *f = nj_midp_font_for(vm, NULL);
    NJ_UNUSED(args);
    ret->i = (f ? f->height : 11) + 2;
    return NJ_OK;
}

NJFN(spacer_init)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 minw = NJ_ARG_INT(args, 0);
    nj_s4 minh = NJ_ARG_INT(args, 1);

    (void)item_init(vm, th, args, ret);
    if (minw < 0 || minh < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "negative spacer size");
    }
    fput(vm, self, NJ_C_SPACER, "spW", D_INT, minw);
    fput(vm, self, NJ_C_SPACER, "spH", D_INT, minh);
    fput(vm, self, NJ_C_ITEM, "itPrefW", D_INT, minw);
    fput(vm, self, NJ_C_ITEM, "itPrefH", D_INT, minh);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(spacer_setMinimumSize)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 w = NJ_ARG_INT(args, 0);
    nj_s4 h = NJ_ARG_INT(args, 1);

    if (w < 0 || h < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "negative spacer size");
    }
    fput(vm, self, NJ_C_SPACER, "spW", D_INT, w);
    fput(vm, self, NJ_C_SPACER, "spH", D_INT, h);
    fput(vm, self, NJ_C_ITEM, "itPrefW", D_INT, w);
    fput(vm, self, NJ_C_ITEM, "itPrefH", D_INT, h);
    return NJ_OK;
}

NJFN(spacer_njHeight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 h = fget(vm, self, NJ_C_SPACER, "spH", D_INT);
    ret->i = h;
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* ImageItem                                                           */
/* ------------------------------------------------------------------ */
/* ImageItem(String label, Image img, int layout, String altText) */
NJFN(ii_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref label = NJ_ARG_REF(args, 0);
    nj_ref img = NJ_ARG_REF(args, 1);
    nj_s4 layout = NJ_ARG_INT(args, 2);
    nj_ref alt = NJ_ARG_REF(args, 3);

    (void)item_init(vm, th, args, ret);
    if (!item_layout_valid(layout)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "unknown layout directives");
    }
    rput(vm, self, NJ_C_ITEM, "itLabel", D_STR, label);
    rput(vm, self, NJ_C_IMAGEITEM, "iiImage", D_IMAGE, img);
    rput(vm, self, NJ_C_IMAGEITEM, "iiAlt", D_STR, alt);
    fput(vm, self, NJ_C_IMAGEITEM, "iiLayout", D_INT, layout);
    fput(vm, self, NJ_C_ITEM, "itLayout", D_INT, layout);
    rput(vm, self, NJ_C_IMAGEITEM, "iiAlt2", D_STR, NULL);
    /* -1: no explicit appearance mode, so getAppearanceMode() derives it from
     * the layout directives the way it always has. */
    fput(vm, self, NJ_C_IMAGEITEM, "iiAppearance", D_INT, -1);
    rput(vm, self, NJ_C_ITEM, "itImage", D_IMAGE, img);
    return vm->exception ? NJ_ERR : NJ_OK;
}

/*
 * ImageItem(String label, Image img, int layout, String altText,
 *           int appearanceMode)
 *   args: [0] label, [1] img, [2] layout, [3] altText, [4] appearanceMode
 * PLAIN / HYPERLINK / BUTTON (= 0 / 1 / 2, the values StringItem declares).
 */
NJFN(ii_init_app)
{
    nj_ref self = NJ_THIS(args);
    nj_ref label = NJ_ARG_REF(args, 0);
    nj_ref img = NJ_ARG_REF(args, 1);
    nj_s4 layout = NJ_ARG_INT(args, 2);
    nj_ref alt = NJ_ARG_REF(args, 3);
    nj_s4 mode = NJ_ARG_INT(args, 4);

    (void)item_init(vm, th, args, ret);
    if (!item_layout_valid(layout)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "unknown layout directives");
    }
    if (mode < 0 || mode > 2) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown appearance mode");
    }
    rput(vm, self, NJ_C_ITEM, "itLabel", D_STR, label);
    rput(vm, self, NJ_C_IMAGEITEM, "iiImage", D_IMAGE, img);
    rput(vm, self, NJ_C_IMAGEITEM, "iiAlt", D_STR, alt);
    fput(vm, self, NJ_C_IMAGEITEM, "iiLayout", D_INT, layout);
    fput(vm, self, NJ_C_ITEM, "itLayout", D_INT, layout);
    rput(vm, self, NJ_C_IMAGEITEM, "iiAlt2", D_STR, NULL);
    fput(vm, self, NJ_C_IMAGEITEM, "iiAppearance", D_INT, mode);
    rput(vm, self, NJ_C_ITEM, "itImage", D_IMAGE, img);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(ii_getImage)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_IMAGEITEM, "iiImage", D_IMAGE);
    return NJ_OK;
}

NJFN(ii_setImage)
{
    nj_ref self = NJ_THIS(args);
    nj_ref img = NJ_ARG_REF(args, 0);
    rput(vm, self, NJ_C_IMAGEITEM, "iiImage", D_IMAGE, img);
    rput(vm, self, NJ_C_ITEM, "itImage", D_IMAGE, img);
    return NJ_OK;
}

NJFN(ii_getAltText)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_IMAGEITEM, "iiAlt", D_STR);
    return NJ_OK;
}

NJFN(ii_setAltText)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    rput(vm, self, NJ_C_IMAGEITEM, "iiAlt", D_STR, s);
    return NJ_OK;
}

NJFN(ii_setLayout)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 l = NJ_ARG_INT(args, 0);
    if (!item_layout_valid(l)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown layout directives");
    }
    fput(vm, self, NJ_C_IMAGEITEM, "iiLayout", D_INT, l);
    fput(vm, self, NJ_C_ITEM, "itLayout", D_INT, l);
    return NJ_OK;
}

NJFN(ii_getAppearanceMode)
{
    nj_s4 a = fget(vm, NJ_THIS(args), NJ_C_IMAGEITEM, "iiAppearance", D_INT);

    if (a >= 0) {
        ret->i = a;
        return NJ_OK;
    }
    /* Built through the four-argument constructor: the appearance follows the
     * layout directives, which is what this method has always answered. */
    a = fget(vm, NJ_THIS(args), NJ_C_IMAGEITEM, "iiLayout", D_INT);
    ret->i = (a == 1) ? 1 : ((a == 2) ? 2 : 0);
    return NJ_OK;
}

NJFN(ii_njText)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_IMAGEITEM, "iiAlt", D_STR);
    return NJ_OK;
}

NJFN(ii_njHeight)
{
    nj_ref self = NJ_THIS(args);
    nj_ref img = rget(vm, self, NJ_C_IMAGEITEM, "iiImage", D_IMAGE);
    int h = 0;
    const nj_font *f = nj_midp_font_for(vm, NULL);

    if (img) {
        (void)img_dims(vm, img, NULL, &h);
    }
    if (h <= 0) {
        h = f ? f->height + 2 : UI_ITEM_H;
    }
    ret->i = h;
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* Gauge                                                               */
/* ------------------------------------------------------------------ */
NJFN(gauge_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref label = NJ_ARG_REF(args, 0);
    nj_s4 interactive = NJ_ARG_INT(args, 1);
    nj_s4 max = NJ_ARG_INT(args, 2);
    nj_s4 initial = NJ_ARG_INT(args, 3);

    (void)item_init(vm, th, args, ret);
    if (max <= 0 && (interactive || max != -1)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "invalid maximum value");
    }
    if (max == -1 && (initial < 0 || initial > 3)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "invalid indefinite gauge state");
    }
    if (max > 0) {
        if (initial < 0) initial = 0;
        if (initial > max) initial = max;
    }
    rput(vm, self, NJ_C_GAUGE, "gaLabel", D_STR, label);
    fput(vm, self, NJ_C_GAUGE, "gaInteractive", D_BOOL, interactive ? 1 : 0);
    fput(vm, self, NJ_C_GAUGE, "gaMax", D_INT, max);
    fput(vm, self, NJ_C_GAUGE, "gaValue", D_INT, initial);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(gauge_setValue)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 v = NJ_ARG_INT(args, 0);

    nj_s4 max = fget(vm, self, NJ_C_GAUGE, "gaMax", D_INT);

    /* Interaction controls user input, not application updates. Definite
     * gauges clamp to their range; indefinite gauges accept states 0..3. */
    if (max == -1) {
        if (v < 0 || v > 3) {
            return nj_throw(vm, "java/lang/IllegalArgumentException",
                            "invalid indefinite gauge state");
        }
    } else {
        if (v < 0) v = 0;
        if (v > max) v = max;
    }
    fput(vm, self, NJ_C_GAUGE, "gaValue", D_INT, v);
    nj_midp_repaint(vm);
    return NJ_OK;
}

NJFN(gauge_getValue)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_GAUGE, "gaValue", D_INT);
    return NJ_OK;
}

NJFN(gauge_setMaxValue)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 max = NJ_ARG_INT(args, 0);

    nj_s4 oldmax = fget(vm, self, NJ_C_GAUGE, "gaMax", D_INT);
    nj_s4 v = fget(vm, self, NJ_C_GAUGE, "gaValue", D_INT);
    if (max <= 0 && (max != -1 ||
        fget(vm, self, NJ_C_GAUGE, "gaInteractive", D_BOOL))) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "invalid maximum value");
    }
    if ((oldmax == -1) != (max == -1)) v = 0;
    else if (max > 0 && v > max) v = max;
    fput(vm, self, NJ_C_GAUGE, "gaMax", D_INT, max);
    fput(vm, self, NJ_C_GAUGE, "gaValue", D_INT, v);
    nj_midp_repaint(vm);
    return NJ_OK;
}

NJFN(gauge_getMaxValue)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_GAUGE, "gaMax", D_INT);
    return NJ_OK;
}

NJFN(gauge_isInteractive)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_GAUGE, "gaInteractive", D_BOOL) ? 1 : 0;
    return NJ_OK;
}

NJFN(gauge_njText)
{
    nj_ref self = NJ_THIS(args);
    nj_ref label = rget(vm, self, NJ_C_GAUGE, "gaLabel", D_STR);
    nj_s4 v = fget(vm, self, NJ_C_GAUGE, "gaValue", D_INT);
    nj_s4 max = fget(vm, self, NJ_C_GAUGE, "gaMax", D_INT);
    char buf[48];
    int n = 0;
    if (label && nj_string_len(label) == 0u) {
        label = NULL;
    }
    if (label) {
        int i;
        nj_u4 ln = nj_string_len(label);
        for (i = 0; (nj_u4)i < ln && n < 30; i++) {
            buf[n++] = (char)(nj_string_chars(label)[i] & 0x7F);
        }
        buf[n++] = ' ';
    }
    buf[n++] = '[';
    {
        nj_s4 i;
        int cells = 10;
        nj_s4 filled = (max > 0) ? (v * cells / max) : 0;
        for (i = 0; i < cells && n < 44; i++) {
            buf[n++] = (i < filled) ? '#' : '-';
        }
    }
    buf[n++] = ']';
    buf[n] = '\0';
    ret->r = nj_string_new_n(vm, buf, n);
    return ret->r ? NJ_OK : nj_throw_oom(vm);
}

NJFN(gauge_njHeight)
{
    const nj_font *f = nj_midp_font_for(vm, NULL);
    NJ_UNUSED(args);
    ret->i = (f ? f->height : 11) + 2;
    return NJ_OK;
}
