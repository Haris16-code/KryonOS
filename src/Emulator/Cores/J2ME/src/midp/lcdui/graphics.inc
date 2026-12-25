/* ================================================================== */
/* Graphics                                                            */
/* ================================================================== */
/*
 * Java owns the Graphics state. Draws read it on demand, and setters
 * write back only the fields they change. No borrowed pointer survives
 * a call, a collection or a change of thread.
 */
#define G_CLS NJ_C_GRAPHICS

#if defined(__GNUC__)
#  define GFX_NOINLINE __attribute__((noinline))
#else
#  define GFX_NOINLINE
#endif

static GFX_NOINLINE void gfx_warm_hot(nj_vm *vm)
{
    (void)nj_hot_field(vm, NJ_HF_G_TGT, G_CLS, F_G_TGT, D_IMAGE);
    (void)nj_hot_field(vm, NJ_HF_G_TX, G_CLS, F_G_TX, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_TY, G_CLS, F_G_TY, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_CX, G_CLS, F_G_CX, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_CY, G_CLS, F_G_CY, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_CW, G_CLS, F_G_CW, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_CH, G_CLS, F_G_CH, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_BLEND, G_CLS, F_G_BLEND, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_STROKE, G_CLS, F_G_STROKE, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_FONT, G_CLS, F_G_FONT, D_FONT);
    (void)nj_hot_field(vm, NJ_HF_G_XOR, G_CLS, F_G_XOR, D_INT);
    (void)nj_hot_field(vm, NJ_HF_G_XORC, G_CLS, F_G_XORC, D_INT);
}

#if NJ_ENABLE_HOT_FIELDS
#define GFX_FLD(vm, slot, cls, name, desc) ((vm)->hot_field[(slot)])
#else
#define GFX_FLD(vm, slot, cls, name, desc) nj_hot_field((vm), (slot), (cls), (name), (desc))
#endif

static inline nj_s4 gfx_hot_i(nj_ref o, nj_u4 isz, const nj_field *f)
{
    return (f && (f->flags & NJ_ACC_STATIC) == 0 && f->ptype == NJ_PT_INT &&
            (nj_u4)f->offset + 4u <= isz)
         ? *(const nj_s4 *)((const nj_u1 *)o + f->offset)
         : 0;
}

static inline nj_ref gfx_hot_r(nj_ref o, nj_u4 isz, const nj_field *f)
{
    return (f && (f->flags & NJ_ACC_STATIC) == 0 && f->ptype == NJ_PT_OBJECT &&
            (nj_u4)f->offset + (nj_u4)sizeof(nj_ref) <= isz)
         ? *(const nj_ref *)((const nj_u1 *)o + f->offset)
         : NULL;
}

/*
 * Load the Java state into `g`.  `surf_scratch` must outlive the call; it
 * receives the target Image's pixels when the Graphics is bound to one.
 */
enum gfx_load_mode { GFX_DRAW, GFX_TEXT, GFX_CLIP, GFX_REPLACE_CLIP };

static int gfx_load_state(nj_vm *vm, nj_ref g_obj, nj_gfx *g, nj_surface *surf_scratch,
                          enum gfx_load_mode mode)
{
    nj_ref target;
    nj_surface *s;
    nj_u4 isz;
    int cx, cy, cw, ch;

    if (!vm || !g_obj || !nj_heap_owns_object_fast(vm, g_obj)) {
        return 0;
    }
#if NJ_ENABLE_HOT_FIELDS
    if (!vm->hot_field[NJ_HF_G_TGT] || !vm->hot_field[NJ_HF_G_XORC]) {
        gfx_warm_hot(vm);
    }
#else
    (void)gfx_warm_hot;
#endif
    isz = g_obj->cls ? g_obj->cls->instance_size : 0u;
    /* A deferred Graphics3D batch may still be queued for this very surface;
     * any Graphics call can draw over it or read it back. */
#ifdef NJ_GFX_2D_STATS
    nj_gfx_2d_stats_start_interval(nj_m3g_pending(vm));
#endif
#if NJ_ENABLE_M3G
    nj_m3g_flush_why(vm, NJ_M3G_FLUSH_GFX);
#endif
    target = gfx_hot_r(g_obj, isz, GFX_FLD(vm, NJ_HF_G_TGT, G_CLS, F_G_TGT, D_IMAGE));
    s = nj_midp_surface(vm, target, surf_scratch);
    if (!s) {
        return 0;
    }
    vm->gfx_calls++;
    /* Clip and origin changes use the same target validation and M3G
     * ordering as draws, but only need geometry. setClip replaces the
     * previous rectangle, so it need not reconstruct it first. */
    if (mode == GFX_CLIP || mode == GFX_REPLACE_CLIP) {
        g->surf = s;
    } else {
        nj_midp_gfx_init_ex(vm, g, s, mode == GFX_TEXT);
        if (vm->port) {
            g->fill_rect = vm->port->gfx_fill_rect;
            g->fill_ud = vm->port->ud;
        }
    }

    g->translate_x = (int)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_TX, G_CLS, F_G_TX, D_INT));
    g->translate_y = (int)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_TY, G_CLS, F_G_TY, D_INT));

    if (mode == GFX_REPLACE_CLIP) return 1;

    cx = (int)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_CX, G_CLS, F_G_CX, D_INT));
    cy = (int)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_CY, G_CLS, F_G_CY, D_INT));
    cw = (int)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_CW, G_CLS, F_G_CW, D_INT));
    ch = (int)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_CH, G_CLS, F_G_CH, D_INT));
    /*
     * No fallback here on purpose.  A non-positive size is an EMPTY clip, which
     * is what setClip() asked for, and gfx_new() has already written the whole
     * target into these fields for a Graphics nobody has clipped yet - so the
     * two cases are told apart at construction instead of being guessed at on
     * every load.  Reinstating a "cw <= 0 means the whole surface" fallback
     * here reintroduces the bug that tests/test_clip.c exists for.
     */
    /*
     * The clip fields (NJ_F_G_CX/CY/CW/CH) hold USER-space coordinates, exactly
     * like Graphics.getClipX(), and nj_gfx_set_clip() applies the translate
     * itself - so the stored values are passed through unchanged.  Adding the
     * translate here would count it twice and the clip would drift by (tx,ty)
     * between setClip() and every following draw.
     */
    nj_gfx_set_clip(g, cx, cy, cw, ch);
    if (mode == GFX_CLIP) return 1;

    nj_gfx_set_color(g, (nj_u4)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT)));
    g->blend = (int)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_BLEND, G_CLS, F_G_BLEND, D_INT));
    g->stroke = (int)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_STROKE, G_CLS, F_G_STROKE, D_INT));
    if (mode == GFX_TEXT) {
        g->font = nj_midp_font_for(vm, gfx_hot_r(g_obj, isz, GFX_FLD(vm, NJ_HF_G_FONT, G_CLS, F_G_FONT, D_FONT)));
    }
    if (gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_XOR, G_CLS, F_G_XOR, D_INT)) != 0) {
        g->use_xor = 1;
        g->xor_color = (nj_u4)gfx_hot_i(g_obj, isz, GFX_FLD(vm, NJ_HF_G_XORC, G_CLS, F_G_XORC, D_INT));
    }
    return 1;
}

static int gfx_load_ex(nj_vm *vm, nj_ref obj, nj_gfx *g, nj_surface *sc, int need_font)
{
    return gfx_load_state(vm, obj, g, sc, need_font ? GFX_TEXT : GFX_DRAW);
}

static int gfx_load(nj_vm *vm, nj_ref obj, nj_gfx *g, nj_surface *sc)
{
    return gfx_load_state(vm, obj, g, sc, GFX_TEXT);
}

static void gfx_store_clip(nj_vm *vm, nj_ref obj, const nj_gfx *g)
{
    /* User coordinates are relative to the current translation. */
    fput_hot(vm, obj, NJ_HF_G_CX, G_CLS, F_G_CX, D_INT, g->clip_x - g->translate_x);
    fput_hot(vm, obj, NJ_HF_G_CY, G_CLS, F_G_CY, D_INT, g->clip_y - g->translate_y);
    fput_hot(vm, obj, NJ_HF_G_CW, G_CLS, F_G_CW, D_INT, g->clip_w);
    fput_hot(vm, obj, NJ_HF_G_CH, G_CLS, F_G_CH, D_INT, g->clip_h);
}

/*
 * See nj_midp.h.  The colour is forced opaque for the same reason
 * Graphics.setColor(int) does it: a triangle with alpha 0 would be invisible
 * and the caller would have no way to tell that from a projection that put it
 * off screen.
 */
int nj_midp_gfx_triangle(nj_vm *vm, nj_ref g_obj,
                         nj_s4 x1, nj_s4 y1, nj_s4 x2, nj_s4 y2,
                         nj_s4 x3, nj_s4 y3, nj_u4 argb)
{
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load(vm, g_obj, &g, &sc)) {
        return 0;
    }
    nj_gfx_set_color(&g, argb | 0xFF000000u);
    nj_gfx_triangle(&g, x1, y1, x2, y2, x3, y3, 1);
    fput_hot(vm, g_obj, NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT, (nj_s4)g.color);
    return 1;
}

/*
 * Read-only batch variant: fill an nj_gfx from the bound Graphics once, so a
 * bulk renderer can draw many primitives without the per-primitive field
 * traffic and without writing anything back (the caller's Graphics must keep
 * its colour/translate/clip).  See nj_midp.h.
 */
int nj_midp_gfx_load(nj_vm *vm, nj_ref g_obj, nj_gfx *g, nj_surface *scratch)
{
    if (!g || !scratch) {
        return 0;
    }
    return gfx_load(vm, g_obj, g, scratch);
}

int nj_midp_gfx_load_nofont(nj_vm *vm, nj_ref g_obj, nj_gfx *g, nj_surface *scratch)
{
    if (!g || !scratch) {
        return 0;
    }
    return gfx_load_ex(vm, g_obj, g, scratch, 0);
}


/* ---- construction ---- */
/*
 * Point `g` at `target` and put every field back to the value the constructor
 * leaves, which is what makes reusing one Graphics across paints safe: paint()
 * is allowed to change the colour, clip, blend mode or translation and expect
 * the next call to start from the defaults, exactly as a fresh object would.
 */
static nj_status gfx_reset(nj_vm *vm, nj_ref g, nj_ref target)
{
    int w = 0, h = 0;
    nj_surface *s;

    rput(vm, g, G_CLS, F_G_TGT, D_IMAGE, target);
    s = nj_midp_surface(vm, target, &(nj_surface){0});
    if (!s) {
        return NJ_ERR;
    }
    w = s->width;
    h = s->height;
    fput(vm, g, G_CLS, F_G_TX, D_INT, 0);
    fput(vm, g, G_CLS, F_G_TY, D_INT, 0);
    fput(vm, g, G_CLS, F_G_CX, D_INT, 0);
    fput(vm, g, G_CLS, F_G_CY, D_INT, 0);
    fput(vm, g, G_CLS, F_G_CW, D_INT, w);
    fput(vm, g, G_CLS, F_G_CH, D_INT, h);
    fput(vm, g, G_CLS, F_G_COLOR, D_INT, (nj_s4)0xFF000000u);
    fput(vm, g, G_CLS, F_G_BLEND, D_INT, NJ_BLEND_SRC_OVER);
    fput(vm, g, G_CLS, F_G_STROKE, D_INT, NJ_STROKE_SOLID);
    fput(vm, g, G_CLS, F_G_XOR, D_INT, 0);
    fput(vm, g, G_CLS, F_G_XORC, D_INT, 0);
    rput(vm, g, G_CLS, F_G_FONT, D_FONT, NULL);
    return NJ_OK;
}

NJFN(g_init)
{
    nj_ref self = NJ_THIS(args);
    return gfx_reset(vm, self, NJ_ARG_REF(args, 0));
}

/*
 * The no-argument constructor: a Graphics whose target is the display itself.
 * nj_gfx_load() answers with nj_midp_screen() for a null target, which is what
 * a Canvas subclass drawing outside paint() expects.
 */
NJFN(g_init_noarg)
{
    /*
     * Forward to the one-argument constructor with the receiver slot in place:
     * NJFN implementations read `this` as args[-1], so calling g_init() with a
     * one-element array made it read outside the object it was handed.  The
     * compiler only said so once the two functions were inlined together.
     */
    nj_value a[2];
    nj_value unused;
    a[0].r = NJ_THIS(args);
    a[1].r = NULL;
    unused.bits = 0u;
    return g_init(vm, th, &a[1], &unused);
}

/*
 * Build a Graphics over `target` (NULL = the display) and hand it to the
 * caller.  Used by Image.getGraphics() and by the paint machinery.
 */
/*
 * A brand new Graphics clips to its whole target.  gfx_load() reconstructs the
 * clip from the object's own fields, so those fields have to SAY so: otherwise
 * "the clip is empty" and "no clip has ever been set" are both (0,0,0,0), and
 * gfx_load() ends up guessing.  It guessed "whole target", which turned
 * setClip(x, y, 0, h) - a game clipping a strip away - into a licence to draw
 * over the entire screen.  See tests/test_clip.c.
 */
static void gfx_seed_clip(nj_vm *vm, nj_ref g, nj_ref target)
{
    nj_value args[1];
    nj_value ret;
    nj_s4 w = 0, h = 0;
    nj_field *f;

    args[0].bits = 0u;
    args[0].r = target;
    ret.bits = 0u;
    if (target && nj_call(vm, target, NJ_C_IMAGE, "getWidth", "()I", NULL, &ret)
        == NJ_OK) {
        w = ret.i;
    }
    ret.bits = 0u;
    if (target && nj_call(vm, target, NJ_C_IMAGE, "getHeight", "()I", NULL, &ret)
        == NJ_OK) {
        h = ret.i;
    }
    if (w <= 0 || h <= 0) {
        return;
    }
    f = nj_hot_field(vm, NJ_HF_G_CX, G_CLS, F_G_CX, D_INT);
    if (f) { nj_field_write_int(vm, g, f, 0); }
    f = nj_hot_field(vm, NJ_HF_G_CY, G_CLS, F_G_CY, D_INT);
    if (f) { nj_field_write_int(vm, g, f, 0); }
    f = nj_hot_field(vm, NJ_HF_G_CW, G_CLS, F_G_CW, D_INT);
    if (f) { nj_field_write_int(vm, g, f, w); }
    f = nj_hot_field(vm, NJ_HF_G_CH, G_CLS, F_G_CH, D_INT);
    if (f) { nj_field_write_int(vm, g, f, h); }
    (void)args;
}

static nj_ref gfx_new(nj_vm *vm, nj_ref target)
{
    nj_ref g;
    nj_value a1[1];

    /*
     * <init> is Java: it allocates, and the object being constructed is held
     * only by this C local, which the collector cannot see.  Without the root
     * the <init> itself could free its own receiver.  Rooting here is not
     * enough on its own - the reference has to stay rooted until paint() has
     * run, which is what canvas_call_paint_rooted() below is for.
     */
    nj_u4 mark = nj_root_mark(vm);

    g = nj_object_new(vm, G_CLS);
    if (!g) {
        nj_root_release(vm, mark);
        return NULL;
    }
    g = nj_root(vm, g);
    a1[0].r = target;
    if (nj_call_special(vm, g, G_CLS, "<init>", "(L" NJ_C_IMAGE ";)V",
                        a1, NULL) != NJ_OK) {
        nj_root_release(vm, mark);
        return NULL;
    }
    gfx_seed_clip(vm, g, target);
    nj_root_release(vm, mark);
    return g;
}

/*
 * The Graphics for one frame of Canvas.paint(), reused while it still targets
 * the same buffer.
 *
 * The frame painter used to call gfx_new() every frame, so every Canvas title
 * allocated a 160-byte javax/microedition/lcdui/Graphics per frame and threw it
 * away: a heap census on 超级马里奥_10283 showed exactly one live-but-unreachable
 * Graphics per frame (2,000 blocks after 2,000 frames, 10,000 after 10,000), and
 * the heap high-water mark grew by 160 bytes a frame on 毁灭战士3_10598,
 * 鬼泣3D中文版_3376 and 三国杀单机战功修改版_4143 too.  The reference
 * implementation hands paint() one platform graphics object instead, which is
 * also what MIDP's "the Graphics object passed to paint()" wording assumes.
 *
 * The state is reset to constructor defaults on every reuse, so a paint() that
 * moved the origin or changed the colour cannot affect the next frame.
 */
static nj_ref frame_graphics(nj_vm *vm, nj_ref buf)
{
    nj_ref g;

    if (vm->paint_graphics && vm->paint_graphics_buf == buf) {
        if (gfx_reset(vm, vm->paint_graphics, buf) != NJ_OK) {
            return NULL;
        }
        return vm->paint_graphics;
    }
    g = gfx_new(vm, buf);
    if (!g) {
        return NULL;
    }
    vm->paint_graphics = g;
    vm->paint_graphics_buf = buf;
    return g;
}

/* ---- transform ---- */
NJFN(g_translate)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_state(vm, self, &g, &sc, GFX_CLIP)) {
        return NJ_ERR;
    }
    nj_gfx_translate(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1));
    fput_hot(vm, self, NJ_HF_G_TX, G_CLS, F_G_TX, D_INT, g.translate_x);
    fput_hot(vm, self, NJ_HF_G_TY, G_CLS, F_G_TY, D_INT, g.translate_y);
    gfx_store_clip(vm, self, &g);
    return NJ_OK;
}

NJFN(g_getTranslateX)
{
    ret->i = fget_hot(vm, NJ_THIS(args), NJ_HF_G_TX, G_CLS, F_G_TX, D_INT);
    return NJ_OK;
}

NJFN(g_getTranslateY)
{
    ret->i = fget_hot(vm, NJ_THIS(args), NJ_HF_G_TY, G_CLS, F_G_TY, D_INT);
    return NJ_OK;
}

/* ---- clipping ---- */
NJFN(g_setClip)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 x = NJ_ARG_INT(args, 0);
    nj_s4 y = NJ_ARG_INT(args, 1);
    nj_s4 w = NJ_ARG_INT(args, 2);
    nj_s4 h = NJ_ARG_INT(args, 3);
    nj_gfx g;
    nj_surface sc;

    /*
     * A negative width or height is not an error: MIDlets routinely compute
     * w = width - x with x past the edge and expect an empty clip.
     * 傲世三国志－群雄争霸_5633 and 穿越火线-韩国正版_6874 did exactly that
     * once per frame (~1600 lines between them), and the throw aborted paint().
     * nj_gfx_set_clip() already turns a non-positive size into an empty clip.
     */
    if (!gfx_load_state(vm, self, &g, &sc, GFX_REPLACE_CLIP)) {
        return NJ_ERR;
    }
    /* User space in, user space stored: nj_gfx_set_clip() does the offset. */
    nj_gfx_set_clip(&g, (int)x, (int)y, (int)w, (int)h);
    gfx_store_clip(vm, self, &g);
    return NJ_OK;
}

NJFN(g_clipRect)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_state(vm, self, &g, &sc, GFX_CLIP)) {
        return NJ_ERR;
    }
    nj_gfx_clip_rect(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                     NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3));
    gfx_store_clip(vm, self, &g);
    return NJ_OK;
}

NJFN(g_getClipX) { ret->i = fget_hot(vm, NJ_THIS(args), NJ_HF_G_CX, G_CLS, F_G_CX, D_INT); return NJ_OK; }
NJFN(g_getClipY) { ret->i = fget_hot(vm, NJ_THIS(args), NJ_HF_G_CY, G_CLS, F_G_CY, D_INT); return NJ_OK; }
NJFN(g_getClipWidth)
{
    ret->i = fget_hot(vm, NJ_THIS(args), NJ_HF_G_CW, G_CLS, F_G_CW, D_INT);
    return NJ_OK;
}
NJFN(g_getClipHeight)
{
    ret->i = fget_hot(vm, NJ_THIS(args), NJ_HF_G_CH, G_CLS, F_G_CH, D_INT);
    return NJ_OK;
}

/* ---- colour ---- */
NJFN(g_setColor)
{
    fput_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT,
             (nj_s4)((nj_u4)NJ_ARG_INT(args, 0) | 0xFF000000u));
    return NJ_OK;
}

NJFN(g_setColorRGB)
{
    nj_s4 r = NJ_ARG_INT(args, 0);
    nj_s4 gg = NJ_ARG_INT(args, 1);
    nj_s4 b = NJ_ARG_INT(args, 2);

    if (r < 0 || r > 255 || gg < 0 || gg > 255 || b < 0 || b > 255) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "colour component out of range");
    }
    fput_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT,
             (nj_s4)(0xFF000000u | ((nj_u4)r << 16) | ((nj_u4)gg << 8) | (nj_u4)b));
    return NJ_OK;
}

NJFN(g_getColor)
{
    ret->i = (nj_s4)((nj_u4)fget_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT) &
                     0x00FFFFFFu);
    return NJ_OK;
}

/* Graphics.getDisplayColor(int): the nearest colour the display can show for
 * the requested one.  Every pixel format this runtime has is true colour (see
 * disp_isColor), so the argument is already displayable. */
NJFN(g_getDisplayColor)
{
    ret->i = NJ_ARG_INT(args, 0);
    return NJ_OK;
}

NJFN(g_getRedComponent)
{
    ret->i = (nj_s4)(((nj_u4)fget_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT)
                      >> 16) & 0xFFu);
    return NJ_OK;
}

NJFN(g_getGreenComponent)
{
    ret->i = (nj_s4)(((nj_u4)fget_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT)
                      >> 8) & 0xFFu);
    return NJ_OK;
}

NJFN(g_getBlueComponent)
{
    ret->i = (nj_s4)((nj_u4)fget_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT)
                     & 0xFFu);
    return NJ_OK;
}

NJFN(g_getAlphaComponent)
{
    ret->i = (nj_s4)(((nj_u4)fget_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT)
                      >> 24) & 0xFFu);
    return NJ_OK;
}

NJFN(g_setAlpha)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 a = NJ_ARG_INT(args, 0);
    nj_u4 c;

    if (a < 0 || a > 255) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "alpha out of range");
    }
    c = (nj_u4)fget_hot(vm, self, NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT);
    fput_hot(vm, self, NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT,
             (nj_s4)((c & 0x00FFFFFFu) | ((nj_u4)a << 24)));
    return NJ_OK;
}

NJFN(g_getAlpha)
{
    /* The alpha is part of the colour field, so this needs no pixel access. */
    nj_s4 c = fget_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT);
    ret->i = (c >> 24) & 0xFF;
    return NJ_OK;
}

/* getGrayScale(): the luminance of the current colour. */
NJFN(g_getGrayScale)
{
    nj_u4 c = (nj_u4)fget_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT);
    int r = (int)((c >> 16) & 0xFFu);
    int g_ = (int)((c >> 8) & 0xFFu);
    int b = (int)(c & 0xFFu);
    ret->i = (r * 77 + g_ * 151 + b * 28) >> 8;
    return NJ_OK;
}

/* setXORMode(boolean): true starts XOR drawing against white, false stops it. */
NJFN(g_setXORModeFlag)
{
    nj_ref self = NJ_THIS(args);
    if (NJ_ARG_INT(args, 0)) {
        fput_hot(vm, self, NJ_HF_G_XOR, G_CLS, F_G_XOR, D_INT, 1);
        fput_hot(vm, self, NJ_HF_G_XORC, G_CLS, F_G_XORC, D_INT, 0x00FFFFFF);
    } else {
        fput_hot(vm, self, NJ_HF_G_XOR, G_CLS, F_G_XOR, D_INT, 0);
    }
    return NJ_OK;
}

NJFN(g_setGrayScale)
{
    nj_s4 v = NJ_ARG_INT(args, 0);

    if (v < 0 || v > 255) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "grayscale value out of range");
    }
    fput_hot(vm, NJ_THIS(args), NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT,
             (nj_s4)(0xFF000000u | ((nj_u4)v << 16) | ((nj_u4)v << 8) | (nj_u4)v));
    return NJ_OK;
}

NJFN(g_setBlendMode)
{
    nj_s4 mode = NJ_ARG_INT(args, 0);

    /* MIDP 2.0: 0 = SRC_OVER, 1 = SRC. */
    if (mode != 0 && mode != 1) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown blend mode");
    }
    fput_hot(vm, NJ_THIS(args), NJ_HF_G_BLEND, G_CLS, F_G_BLEND, D_INT,
             (mode == 0) ? NJ_BLEND_SRC_OVER : NJ_BLEND_NONE);
    return NJ_OK;
}

NJFN(g_getBlendMode)
{
    nj_s4 b = fget_hot(vm, NJ_THIS(args), NJ_HF_G_BLEND, G_CLS, F_G_BLEND, D_INT);
    ret->i = (b == NJ_BLEND_NONE) ? 1 : 0;
    return NJ_OK;
}

NJFN(g_setStrokeStyle)
{
    nj_s4 s = NJ_ARG_INT(args, 0);

    if (s != 0 && s != 1) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown stroke style");
    }
    fput_hot(vm, NJ_THIS(args), NJ_HF_G_STROKE, G_CLS, F_G_STROKE, D_INT,
             (s == 0) ? NJ_STROKE_SOLID : NJ_STROKE_DOTTED);
    return NJ_OK;
}

NJFN(g_getStrokeStyle)
{
    nj_s4 s = fget_hot(vm, NJ_THIS(args), NJ_HF_G_STROKE, G_CLS, F_G_STROKE, D_INT);
    ret->i = (s == NJ_STROKE_DOTTED) ? 1 : 0;
    return NJ_OK;
}

NJFN(g_setFont)
{
    nj_ref self = NJ_THIS(args);
    nj_ref f = NJ_ARG_REF(args, 0);

    if (!f) {
        return nj_throw(vm, "java/lang/NullPointerException", "font is null");
    }
    rput_hot(vm, self, NJ_HF_G_FONT, G_CLS, F_G_FONT, D_FONT, f);
    return NJ_OK;
}

NJFN(g_getFont)
{
    nj_ref self = NJ_THIS(args);
    nj_ref f = rget_hot(vm, self, NJ_HF_G_FONT, G_CLS, F_G_FONT, D_FONT);

    if (!f) {
        f = rgets(vm, NJ_C_FONT, "sDefault", D_FONT);
        if (!f) {
            nj_value a1[3];
            a1[0].i = 0;
            a1[1].i = 0;
            a1[2].i = 0;
            f = nj_call_ref(vm, NULL, NJ_C_FONT, "getFont",
                            "(III)L" NJ_C_FONT ";", a1);
        }
        if (!f) {
            ret->r = NULL;
            return vm->exception ? NJ_ERR : NJ_OK;
        }
        rput_hot(vm, self, NJ_HF_G_FONT, G_CLS, F_G_FONT, D_FONT, f);
    }
    ret->r = f;
    return NJ_OK;
}

NJFN(g_setXORMode)
{
    nj_ref self = NJ_THIS(args);
    nj_ref c = NJ_ARG_REF(args, 0);
    nj_s4 argb = 0x00FFFFFF;

    if (c) {
        argb = fget_hot(vm, c, NJ_HF_G_COLOR, G_CLS, F_G_COLOR, D_INT);
    }
    fput_hot(vm, self, NJ_HF_G_XOR, G_CLS, F_G_XOR, D_INT, 1);
    fput_hot(vm, self, NJ_HF_G_XORC, G_CLS, F_G_XORC, D_INT, argb);
    return NJ_OK;
}

/* ---- primitives ---- */
NJFN(g_drawLine)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_line(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3));
    return NJ_OK;
}

NJFN(g_drawRect)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_rect(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3));
    return NJ_OK;
}

NJFN(g_fillRect)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_fill_rect(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                     NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3));
    return NJ_OK;
}

NJFN(g_drawRoundRect)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_round_rect(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                      NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3),
                      NJ_ARG_INT(args, 4), NJ_ARG_INT(args, 5));
    return NJ_OK;
}

NJFN(g_fillRoundRect)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_fill_round_rect(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                           NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3),
                           NJ_ARG_INT(args, 4), NJ_ARG_INT(args, 5));
    return NJ_OK;
}

NJFN(g_drawArc)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_arc(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
               NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3),
               NJ_ARG_INT(args, 4), NJ_ARG_INT(args, 5));
    return NJ_OK;
}

NJFN(g_fillArc)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_fill_arc(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                    NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3),
                    NJ_ARG_INT(args, 4), NJ_ARG_INT(args, 5));
    return NJ_OK;
}

NJFN(g_drawTriangle)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_triangle(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                    NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3),
                    NJ_ARG_INT(args, 4), NJ_ARG_INT(args, 5), 0);
    return NJ_OK;
}

NJFN(g_fillTriangle)
{
    nj_ref self = NJ_THIS(args);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_triangle(&g, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                    NJ_ARG_INT(args, 2), NJ_ARG_INT(args, 3),
                    NJ_ARG_INT(args, 4), NJ_ARG_INT(args, 5), 1);
    return NJ_OK;
}

/* ---- text ---- */
/*
 * javax.microedition.lcdui.Graphics' anchor constants.  These ARE the
 * renderer's NJ_ANCHOR_* bits -- the same numbers, deliberately -- because a
 * MIDlet's anchor travels from Graphics.LEFT through the native call straight
 * into nj_gfx.  The empirical proof is recorded in include/nj2me/nj_gfx.h:
 * 12476 compiled classes put TOP|LEFT (20) at the top of the anchor histogram,
 * and 20 is not even legal for text under any other reading.
 */
#define MIDP_ANCHOR_HCENTER   1
#define MIDP_ANCHOR_VCENTER   2
#define MIDP_ANCHOR_LEFT      4
#define MIDP_ANCHOR_RIGHT     8
#define MIDP_ANCHOR_TOP      16
#define MIDP_ANCHOR_BOTTOM   32
#define MIDP_ANCHOR_BASELINE 64

/*
 * The horizontal half is therefore a straight copy.  The vertical half is not,
 * because the renderer has one more case than MIDP does: its "no vertical bit
 * at all" already means BASELINE, a text blitter needing some default.  MIDP
 * instead defines a missing vertical component as TOP:
 *
 *   MIDP 2.0, Graphics, "Anchor Points":
 *   "Zero may also be used as the value of an anchor point.  Using zero
 *    for the anchor point value gives results identical to using TOP | LEFT."
 *
 * So BASELINE is the value that has to translate to *nothing*, and TOP has to
 * be spelled out explicitly.  Without that final `else`, every
 * drawString(s, x, y, 0) -- and the bare three-argument drawString, which is
 * the same call -- drew its line `ascent` pixels too high.  On the 仙剑奇侠传
 * dialogue that is a line of speech sitting on the top border of its own
 * dialogue frame.
 */
static int midp_anchor(nj_s4 anchor)
{
    int out = (int)anchor & (NJ_ANCHOR_LEFT | NJ_ANCHOR_HCENTER |
                             NJ_ANCHOR_RIGHT);

    if (anchor & MIDP_ANCHOR_TOP)           { out |= NJ_ANCHOR_TOP; }
    else if (anchor & MIDP_ANCHOR_BOTTOM)   { out |= NJ_ANCHOR_BOTTOM; }
    else if (anchor & MIDP_ANCHOR_BASELINE) { /* nothing: the blitter's default */ }
    else                                    { out |= NJ_ANCHOR_TOP; }

    return out;
}

/*
 * Images.  Same rule, but the vertical set differs: an image has no baseline,
 * so MIDP allows VCENTER (which text may not use) and forbids BASELINE (which
 * text may).  A missing vertical component still means TOP.
 */
static int midp_anchor_image(nj_s4 anchor)
{
    int out = (int)anchor & (NJ_ANCHOR_LEFT | NJ_ANCHOR_HCENTER |
                             NJ_ANCHOR_RIGHT);

    if (anchor & MIDP_ANCHOR_TOP)          { out |= NJ_ANCHOR_TOP; }
    else if (anchor & MIDP_ANCHOR_VCENTER) { out |= NJ_ANCHOR_VCENTER; }
    else if (anchor & MIDP_ANCHOR_BOTTOM)  { out |= NJ_ANCHOR_BOTTOM; }
    else                                   { out |= NJ_ANCHOR_TOP; }

    return out;
}

NJFN(g_drawString)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    nj_s4 x = NJ_ARG_INT(args, 1);
    nj_s4 y = NJ_ARG_INT(args, 2);
    nj_s4 anchor = NJ_ARG_INT(args, 3);
    nj_gfx g;
    nj_surface sc;

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "string is null");
    }
    if (!gfx_load(vm, self, &g, &sc)) {
        return NJ_ERR;
    }
    nj_gfx_draw_text(&g, nj_string_chars(s), (int)nj_string_len(s),
                     (int)x, (int)y, midp_anchor(anchor));
    return NJ_OK;
}

NJFN(g_drawString3)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    nj_s4 x = NJ_ARG_INT(args, 1);
    nj_s4 y = NJ_ARG_INT(args, 2);
    nj_gfx g;
    nj_surface sc;

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "string is null");
    }
    if (!gfx_load(vm, self, &g, &sc)) {
        return NJ_ERR;
    }
    nj_gfx_draw_text(&g, nj_string_chars(s), (int)nj_string_len(s),
                     (int)x, (int)y, NJ_ANCHOR_LEFT | NJ_ANCHOR_TOP);
    return NJ_OK;
}

NJFN(g_drawSubstring)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);
    nj_s4 x = NJ_ARG_INT(args, 3);
    nj_s4 y = NJ_ARG_INT(args, 4);
    nj_s4 anchor = NJ_ARG_INT(args, 5);
    nj_gfx g;
    nj_surface sc;

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "string is null");
    }
    if (off < 0 || len < 0 || (nj_u4)(off + len) > nj_string_len(s)) {
        return nj_throw(vm, "java/lang/StringIndexOutOfBoundsException", NULL);
    }
    if (!gfx_load(vm, self, &g, &sc)) {
        return NJ_ERR;
    }
    nj_gfx_draw_text(&g, nj_string_chars(s) + off, (int)len, (int)x, (int)y,
                     midp_anchor(anchor));
    return NJ_OK;
}

NJFN(g_drawChars)
{
    nj_ref self = NJ_THIS(args);
    nj_ref arr = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);
    nj_s4 x = NJ_ARG_INT(args, 3);
    nj_s4 y = NJ_ARG_INT(args, 4);
    nj_s4 anchor = NJ_ARG_INT(args, 5);
    nj_gfx g;
    nj_surface sc;

    if (!arr) {
        return nj_throw(vm, "java/lang/NullPointerException", "chars is null");
    }
    if (off < 0 || len < 0 || (nj_u4)(off + len) > arr->length) {
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", NULL);
    }
    if (!gfx_load(vm, self, &g, &sc)) {
        return NJ_ERR;
    }
    nj_gfx_draw_text(&g, (const nj_u2 *)arr->u.bytes + off, (int)len,
                     (int)x, (int)y, midp_anchor(anchor));
    return NJ_OK;
}

NJFN(g_drawChar)
{
    nj_ref self = NJ_THIS(args);
    nj_u2 ch = (nj_u2)NJ_ARG_INT(args, 0);
    nj_s4 x = NJ_ARG_INT(args, 1);
    nj_s4 y = NJ_ARG_INT(args, 2);
    nj_s4 anchor = NJ_ARG_INT(args, 3);
    nj_gfx g;
    nj_surface sc;

    if (!gfx_load(vm, self, &g, &sc)) {
        return NJ_ERR;
    }
    nj_gfx_draw_text(&g, &ch, 1, (int)x, (int)y, midp_anchor(anchor));
    return NJ_OK;
}

/* ---- images ---- */
/*
 * drawImage(Image img, int x, int y, int anchor)
 *
 * NOTE: this is NOT the same argument list as drawRegion().  drawImage blits
 * the WHOLE image with an anchor; drawRegion blits a sub-rectangle with a
 * transform and no anchor translation beyond the anchor itself.  Sharing one
 * helper between them reads past the end of the argument slots and rejects
 * perfectly ordinary calls with "negative source region".
 */
/*
 * Is this anchor illegal?  MIDP's rule is about CONFLICTS, not omissions: a
 * missing horizontal component means LEFT and a missing vertical one means
 * TOP, and 0 is a perfectly legal anchor meaning TOP|LEFT.  The old test
 * demanded a horizontal bit, so any caller that passed 0 - or Graphics.TOP on
 * its own - got "bad horizontal anchor" on every single frame and the MIDlet
 * painted nothing at all.  That is exactly how 植物大战僵尸2013完美升级版 was
 * failing: an exception per frame, no picture, and nothing in the log that
 * named the anchor value.
 *
 * Two bits set in the same group is a genuine conflict and still throws.
 */
static int anchor_is_bad(nj_s4 anchor)
{
    int h = (int)anchor & (MIDP_ANCHOR_LEFT | MIDP_ANCHOR_HCENTER |
                           MIDP_ANCHOR_RIGHT);
    int v = (int)anchor & (MIDP_ANCHOR_TOP | MIDP_ANCHOR_VCENTER |
                           MIDP_ANCHOR_BOTTOM | MIDP_ANCHOR_BASELINE);

    /* For a power-of-two group, h & (h - 1) is nonzero iff two bits are set. */
    return (h != 0 && (h & (h - 1)) != 0) || (v != 0 && (v & (v - 1)) != 0);
}


NJFN(g_drawImage)
{
    nj_ref self = NJ_THIS(args);
    nj_ref img = NJ_ARG_REF(args, 0);
    nj_s4 x = NJ_ARG_INT(args, 1);
    nj_s4 y = NJ_ARG_INT(args, 2);
    nj_s4 anchor = NJ_ARG_INT(args, 3);
    nj_image view;
    nj_gfx g;
    nj_surface sc;

    if (!img) {
        return nj_throw(vm, "java/lang/NullPointerException", "image is null");
    }
    if (anchor != -1 &&
        anchor_is_bad(anchor)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "bad horizontal anchor");
    }
    if (!nj_midp_image_view(vm, img, &view)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "image has no pixels");
    }
    if (anchor != -1) {
        int a = midp_anchor_image(anchor);

        if (a & NJ_ANCHOR_HCENTER) { x -= view.width / 2; }
        else if (a & NJ_ANCHOR_RIGHT) { x -= view.width; }
        if (a & NJ_ANCHOR_VCENTER) { y -= view.height / 2; }
        else if (a & NJ_ANCHOR_BOTTOM) { y -= view.height; }
    }
    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_draw_region(&g, &view, 0, 0, view.width, view.height,
                       NJ_TRANS_NONE, g.use_xor, g.xor_color, NULL,
                       (int)x, (int)y, NJ_ROP_PAINT);
    return NJ_OK;
}

NJFN(g_drawRegion)
{
    nj_ref self = NJ_THIS(args);
    nj_ref img = NJ_ARG_REF(args, 0);
    nj_s4 sx = NJ_ARG_INT(args, 1);
    nj_s4 sy = NJ_ARG_INT(args, 2);
    nj_s4 sw = NJ_ARG_INT(args, 3);
    nj_s4 sh = NJ_ARG_INT(args, 4);
    nj_s4 transform = NJ_ARG_INT(args, 5);
    nj_s4 x = NJ_ARG_INT(args, 6);
    nj_s4 y = NJ_ARG_INT(args, 7);
    nj_s4 anchor = NJ_ARG_INT(args, 8);
    nj_image view;
    nj_gfx g;
    nj_surface sc;
    nj_s4 dw, dh;

    if (!img) {
        return nj_throw(vm, "java/lang/NullPointerException", "image is null");
    }
    if (sw < 0 || sh < 0 || sx < 0 || sy < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "negative source region");
    }
    if (anchor != -1 &&
        anchor_is_bad(anchor)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "bad horizontal anchor");
    }
    if (!nj_midp_image_view(vm, img, &view)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "image has no pixels");
    }
    if (sx + sw > view.width || sy + sh > view.height) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "source region outside the image");
    }
    switch ((int)transform) {
    case NJ_TRANS_ROT90: case NJ_TRANS_ROT270:
    case NJ_TRANS_MIRROR_ROT90: case NJ_TRANS_MIRROR_ROT270:
        dw = sh;
        dh = sw;
        break;
    default:
        dw = sw;
        dh = sh;
        break;
    }
    if (anchor != -1) {
        int a = midp_anchor_image(anchor);

        if (a & NJ_ANCHOR_HCENTER) { x -= dw / 2; }
        else if (a & NJ_ANCHOR_RIGHT) { x -= dw; }
        if (a & NJ_ANCHOR_VCENTER) { y -= dh / 2; }
        else if (a & NJ_ANCHOR_BOTTOM) { y -= dh; }
    }
    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    nj_gfx_draw_region(&g, &view, (int)sx, (int)sy, (int)sw, (int)sh,
                       (int)transform, g.use_xor, g.xor_color, NULL,
                       (int)x, (int)y, NJ_ROP_PAINT);
    return NJ_OK;
}

typedef struct {
    const nj_u4 *src;
    nj_u1 *dst;
    int rows, width, scan, stride;
    nj_u4 parts;
} lcdui_rgb565_job;

/* Convert whole ARGB int[] rows to RGB565. Rows are disjoint so both cores
 * can run the exact original four-pixel packing loop; the source array was
 * already proven disjoint from the target surface. */
static void lcdui_rgb565_rows(void *ud, nj_u4 part)
{
    lcdui_rgb565_job *job = ud;
    int split = job->parts > 1u ?
        (int)((nj_s8)job->rows * NJ_PARALLEL_SPLIT_PERMILLE / 1000) : job->rows;
    if (split < 1) split = 1;
    if (split > job->rows) split = job->rows;
    int first = part ? split : 0;
    int last = part ? job->rows : split;
    for (int r = first; r < last; ++r) {
        const nj_u4 *s = job->src + (nj_s8)r * job->scan;
        nj_u1 *row_dst = job->dst + (nj_size)r * (nj_size)job->stride;
        nj_u2 *d2 = (nj_u2 *)row_dst;
        int n = job->width;
        if (((uintptr_t)d2 & 2u) != 0u && n > 0) {
            nj_u4 c = *s++;
            *d2++ = (nj_u2)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
            n--;
        }
        if (n >= 2) {
            nj_u4 *d4 = (nj_u4 *)d2;
            while (n >= 4) {
                nj_u4 c0 = s[0], c1 = s[1], c2 = s[2], c3 = s[3];
                nj_u4 p0 = ((c0 >> 8) & 0xF800u) | ((c0 >> 5) & 0x07E0u) | ((c0 >> 3) & 0x001Fu);
                nj_u4 p1 = ((c1 >> 8) & 0xF800u) | ((c1 >> 5) & 0x07E0u) | ((c1 >> 3) & 0x001Fu);
                nj_u4 p2 = ((c2 >> 8) & 0xF800u) | ((c2 >> 5) & 0x07E0u) | ((c2 >> 3) & 0x001Fu);
                nj_u4 p3 = ((c3 >> 8) & 0xF800u) | ((c3 >> 5) & 0x07E0u) | ((c3 >> 3) & 0x001Fu);
                d4[0] = p0 | (p1 << 16);
                d4[1] = p2 | (p3 << 16);
                s += 4; d4 += 2; n -= 4;
            }
            while (n >= 2) {
                nj_u4 c0 = s[0], c1 = s[1];
                nj_u4 p0 = ((c0 >> 8) & 0xF800u) | ((c0 >> 5) & 0x07E0u) | ((c0 >> 3) & 0x001Fu);
                nj_u4 p1 = ((c1 >> 8) & 0xF800u) | ((c1 >> 5) & 0x07E0u) | ((c1 >> 3) & 0x001Fu);
                *d4++ = p0 | (p1 << 16);
                s += 2; n -= 2;
            }
            d2 = (nj_u2 *)d4;
        }
        if (n > 0) {
            nj_u4 c = *s;
            *d2 = (nj_u2)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
        }
    }
}

NJFN(g_drawRGB)
{
    /* drawRGB(int[] rgbData, int offset, int scanlength, int x, int y,
     *         int width, int height, boolean processAlpha) */
    nj_ref self = NJ_THIS(args);
    nj_ref arr = NJ_ARG_REF(args, 0);
    nj_s8 offset = NJ_ARG_INT(args, 1);
    nj_s4 scan = NJ_ARG_INT(args, 2);
    nj_s4 x = NJ_ARG_INT(args, 3);
    nj_s4 y = NJ_ARG_INT(args, 4);
    nj_s4 w = NJ_ARG_INT(args, 5);
    nj_s4 h = NJ_ARG_INT(args, 6);
    nj_s4 alpha = NJ_ARG_INT(args, 7);
    nj_u4 *rgb;
    nj_size n;
    nj_image view;
    nj_gfx g;
    nj_surface sc;
    nj_s4 rows;
    const nj_u4 *direct;
    int disjoint = 0;

    if (!arr) {
        return nj_throw(vm, "java/lang/NullPointerException", "rgb is null");
    }
    if (w < 0 || h < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "negative size");
    }
    if (w == 0 || h == 0) {
        return NJ_OK;
    }
    {
        nj_s8 first = offset;
        nj_s8 last = first + (nj_s8)(h - 1) * scan;
        nj_s8 low = first < last ? first : last;
        nj_s8 high = (first > last ? first : last) + w;
        if (low < 0 || high > arr->length) {
            return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException",
                            "rgb data too short");
        }
    }

    nj_render_mirror raw_mirror;
    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    /* Validate the whole Java view first, then borrow or snapshot only
     * visible pixels. A zero or overlapping scan can describe billions of
     * rows with a tiny array. Keep translated coordinates wide until they
     * are bounded by the physical clip from nj_gfx_set_clip(). */
    {
        nj_s8 dx = (nj_s8)x + g.translate_x, dy = (nj_s8)y + g.translate_y;
        nj_s8 left = dx > g.clip_x ? dx : g.clip_x;
        nj_s8 top = dy > g.clip_y ? dy : g.clip_y;
        nj_s8 right = (nj_s8)g.clip_x + g.clip_w;
        nj_s8 bottom = (nj_s8)g.clip_y + g.clip_h;
        if (right > dx + w) right = dx + w;
        if (bottom > dy + h) bottom = dy + h;
        if (left >= right || top >= bottom) return NJ_OK;
        offset += (top - dy) * scan + (left - dx);
        x = (nj_s4)left;
        y = (nj_s4)top;
        w = (nj_s4)(right - left);
        h = (nj_s4)(bottom - top);
        g.translate_x = g.translate_y = 0;
    }
    /* Every drawRGB sample comes from this int[], even when it also backs a
     * mutable Image with a separate high-resolution drawing surface. */
    if (g.mirror) {
        raw_mirror = *g.mirror;
        raw_mirror.lookup = NULL;
        raw_mirror.smooth_assets = 0;
        g.mirror = &raw_mirror;
    }
    direct = arr->kind == NJ_OBJ_ARRAY && arr->aflags == NJ_ARRAY_T_INT ?
        (const nj_u4 *)arr->u.bytes : NULL;
    if (direct && g.surf->stride > 0 && g.surf->height > 0) {
        uintptr_t src = (uintptr_t)direct;
        uintptr_t dst = (uintptr_t)g.surf->pixels;
        nj_u8 src_bytes = (nj_u8)arr->length * sizeof(nj_u4);
        nj_u8 dst_bytes = (nj_u8)g.surf->stride * g.surf->height;
        /* Do not compare unrelated C pointers or add a possibly overflowing
         * end address. Image storage may itself be this Java int[]. */
        disjoint = src <= dst ? (nj_u8)(dst - src) >= src_bytes
                              : (nj_u8)(src - dst) >= dst_bytes;
    }
    if (disjoint) {
        bool accel = false;
#if NJ_ENABLE_GFX_ACCEL
        /* A port back-end may convert straight from the borrowed int[] rows
         * (and on this S31 board distribute them between both cores). */
        accel = g.accel && g.accel->blit;
#endif
        if (!alpha && !g.use_xor && !g.mirror && !accel &&
            g.surf->format == NJ_PIXFMT_RGB565 &&
            ((uintptr_t)g.surf->pixels & 1u) == 0u &&
            ((nj_u4)g.surf->stride & 1u) == 0u) {
            nj_u1 *dst = (nj_u1 *)g.surf->pixels + (nj_size)y * g.surf->stride + (nj_size)x * 2u;
            lcdui_rgb565_job job = {direct + offset, dst, h, w, scan, g.surf->stride, 1u};
            if (vm->port && vm->port->parallel_for && (nj_s8)w * h >= 16384) {
                job.parts = 2u;
                vm->port->parallel_for(vm->port->ud, lcdui_rgb565_rows, &job, 2u);
            } else lcdui_rgb565_rows(&job, 0u);
            return NJ_OK;
        }
        int rop = alpha ? NJ_ROP_PAINT : NJ_ROP_OPAQUE;
        nj_s4 base;
        /* Borrow the Java pixels for this synchronous blit. OPAQUE forces
         * alpha during drawing, including on ARGB targets, without staging.
         * No allocation or GC may occur in the blit. */
        rows = scan >= w ? h : 1;
        view.width = scan >= w ? (int)scan : (int)w;
        view.height = (int)rows;
        view.format = NJ_PIXFMT_ARGB8888;
        view.has_alpha = alpha != 0;
        for (base = 0; base < h; base += rows) {
            nj_s8 at = offset + (nj_s8)base * scan;
            view.pixels = (nj_u4 *)(direct + at);
            /* width describes the pitch: only the validated w pixels of each
             * row are read, including the unpadded last row of the array. */
            nj_gfx_draw_region(&g, &view, 0, 0, (int)w, (int)rows,
                               NJ_TRANS_NONE, 0, 0, NULL,
                               x, y + base, rop);
        }
        return NJ_OK;
    }

    /* Retain ARGB: dropping alpha here turns transparent sprite backgrounds
     * (for example Asphalt 6's 0x00FF00FF colour key) into solid magenta. */
    if ((nj_size)w > (nj_size)-1 / sizeof(nj_u4) / (nj_size)h) return nj_throw_oom(vm);
    n = (nj_size)w * (nj_size)h * sizeof(nj_u4);
    rgb = (nj_u4 *)nj_host_alloc(vm, n);
    rows = h;
    if (!rgb && h > 1 && (!direct || disjoint)) {
        /* Audio samples can fragment a small device's host heap. A single
         * scanline suffices unless the source aliases the destination: that
         * case needs a full snapshot before any destination row is written. */
        rows = 1;
        rgb = (nj_u4 *)nj_host_alloc(vm, (nj_size)w * sizeof(nj_u4));
    }
    if (!rgb) {
        return nj_throw_oom(vm);
    }
    view.width = (int)w;
    view.height = (int)rows;
    view.format = NJ_PIXFMT_ARGB8888;
    view.pixels = rgb;
    view.has_alpha = alpha != 0;
    {
        nj_s4 base, row, col;
        for (base = 0; base < h; base += rows) {
            for (row = 0; row < rows; row++) {
                for (col = 0; col < w; col++) {
                    nj_u4 at = (nj_u4)(offset + ((nj_s8)base + row) * scan + col);
                    nj_u4 p = direct ? direct[at] : (nj_u4)nj_array_get_int(arr, at);
                    rgb[(nj_size)row * (nj_size)w + (nj_size)col] =
                        alpha ? p : (p | 0xFF000000u);
                }
            }
            nj_gfx_draw_region(&g, &view, 0, 0, (int)w, (int)rows,
                               NJ_TRANS_NONE, 0, 0, NULL,
                               x, y + base, NJ_ROP_PAINT);
        }
    }
    nj_host_free(vm, rgb);
    return NJ_OK;
}

/* The source has been validated and the destination clip is surface-bounded.
 * Move packed pixels in place: horizontal overlap is handled by memmove,
 * vertical overlap by visiting rows in the direction that preserves the source. */
static void copy_area_rows(const nj_gfx *g, nj_s8 sx, nj_s8 sy,
                           nj_s8 w, nj_s8 h, nj_s8 dx, nj_s8 dy)
{
    const nj_surface *s = g->surf;
    nj_s8 left = dx, top = dy, right = dx + w, bottom = dy + h;
    nj_s8 clip_right = (nj_s8)g->clip_x + g->clip_w;
    nj_s8 clip_bottom = (nj_s8)g->clip_y + g->clip_h;
    nj_u1 *pixels = s->pixels;
    nj_size bytes;
    int step = dy > sy ? -1 : 1;

    if (left < g->clip_x) left = g->clip_x;
    if (top < g->clip_y) top = g->clip_y;
    if (right > clip_right) right = clip_right;
    if (bottom > clip_bottom) bottom = clip_bottom;
    if (left >= right || top >= bottom || (sx == dx && sy == dy)) return;
    sx += left - dx;
    bytes = (nj_size)(right - left) * s->bpp;
    for (int y = (int)(step < 0 ? bottom - 1 : top); y >= top && y < bottom; y += step) {
        nj_u1 *dst = pixels + (nj_size)y * s->stride + (nj_size)left * s->bpp;
        const nj_u1 *src = pixels + (nj_size)(sy + y - dy) * s->stride + (nj_size)sx * s->bpp;
        memmove(dst, src, bytes);
    }
}

NJFN(g_copyArea)
{
    /* copyArea(int x_src, int y_src, int width, int height, int x_dest,
     *          int y_dest, int anchor) */
    nj_ref self = NJ_THIS(args);
    nj_s8 xs = NJ_ARG_INT(args, 0), ys = NJ_ARG_INT(args, 1);
    nj_s4 w = NJ_ARG_INT(args, 2), h = NJ_ARG_INT(args, 3);
    nj_s8 xd = NJ_ARG_INT(args, 4), yd = NJ_ARG_INT(args, 5);
    nj_s4 anchor = NJ_ARG_INT(args, 6);
    nj_gfx g, physical;
    nj_surface sc;
    int scale;

    if (w < 0 || h < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "negative size");
    }
    if (anchor != -1 &&
        anchor_is_bad(anchor)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "bad horizontal anchor");
    }
    if (!gfx_load_ex(vm, self, &g, &sc, 0)) {
        return NJ_ERR;
    }
    xs += g.translate_x; ys += g.translate_y;
    if (xs < 0 || ys < 0 || xs + w > g.surf->width || ys + h > g.surf->height) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "source region outside the image");
    }
    if (w == 0 || h == 0) {
        return NJ_OK;
    }
    if (anchor != -1) {
        int a = midp_anchor_image(anchor);

        if (a & NJ_ANCHOR_HCENTER) { xd -= w / 2; }
        else if (a & NJ_ANCHOR_RIGHT) { xd -= w; }
        if (a & NJ_ANCHOR_VCENTER) { yd -= h / 2; }
        else if (a & NJ_ANCHOR_BOTTOM) { yd -= h; }
    }
    xd += g.translate_x; yd += g.translate_y;
    copy_area_rows(&g, xs, ys, w, h, xd, yd);
    scale = nj_gfx_mirror_context(&g, &physical);
    if (scale) {
        copy_area_rows(&physical, xs * scale, ys * scale, (nj_s8)w * scale,
                       (nj_s8)h * scale, xd * scale, yd * scale);
    }
    return NJ_OK;
}
