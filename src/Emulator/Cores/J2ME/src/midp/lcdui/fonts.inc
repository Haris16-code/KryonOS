/* ================================================================== */
/* Text helpers                                                        */
/* ================================================================== */
/*
 * Drawing text means taking a Java char[] callback.  These helpers centralise
 * the awkward parts: measuring, anchoring, and the UTF-16 array conversion the
 * Font/Gauge widgets need.
 */
static int text_width(nj_vm *vm, nj_ref font_obj, nj_ref str)
{
    const nj_font *f;

    if (!str) {
        return 0;
    }
    f = nj_midp_font_for(vm, font_obj);
    if (!f) {
        return 0;
    }
    return nj_font_string_width(f, nj_string_chars(str), (int)nj_string_len(str));
}

/* Draw a whole String, positioned by the renderer's own NJ_ANCHOR_* bits.
 * Every caller here is internal and already speaks that encoding; a value that
 * came from a MIDlet must go through midp_anchor() first. */
static void text_draw(nj_gfx *g, nj_ref str, int x, int y, int anchor)
{
    if (!str) {
        return;
    }
    nj_gfx_draw_text(g, nj_string_chars(str), (int)nj_string_len(str), x, y,
                     anchor);
}



/* ================================================================== */
/* Font                                                                */
/* ================================================================== */
/*
 * Font objects are interned: NFont.getFont() must return the *same* object for
 * equal parameters, because games compare Fonts with == and use them as
 * hashtable keys.  The registry is a Java Object[] in a static field of Font,
 * so it belongs to the VM and dies with it.
 *
 * The index encodes the request:  (faceGroup * 8 + style) * 3 + sizeGroup,
 * stored at array slot index+1 (slot 0 stays null).
 */
#define FONT_FACES 3
#define FONT_STYLES 8
#define FONT_SIZES 3

static int font_size_group(nj_s4 size)
{
    switch ((int)size) {
    case 8:  return 0;   /* SIZE_SMALL  */
    case 16: return 2;   /* SIZE_LARGE  */
    default: return 1;   /* SIZE_MEDIUM */
    }
}

static int font_face_group(nj_s4 face)
{
    switch ((int)face) {
    case 32: return 1;   /* FACE_MONOSPACED   */
    case 64: return 2;   /* FACE_PROPORTIONAL */
    default: return 0;   /* FACE_SYSTEM       */
    }
}

/* Look up (and if necessary build) the interned Font for these parameters. */
static nj_ref font_intern(nj_vm *vm, nj_s4 face, nj_s4 style, nj_s4 size)
{
    int idx;
    nj_ref cache;
    nj_ref f;

    if ((style & ~7) != 0) {
        (void)nj_throw(vm, "java/lang/IllegalArgumentException",
                       "illegal font style");
        return NULL;
    }
    idx = (font_face_group(face) * FONT_STYLES + (int)(style & 7)) * FONT_SIZES +
          font_size_group(size);
    cache = rgets(vm, NJ_C_FONT, "sCache", D_OBJARR);
    if (!cache || (nj_s4)cache->length <= idx + 1) {
        nj_ref nc = nj_object_array_new(vm, "java/lang/Object",
                                        (nj_u4)(idx + 1 + 8));
        nj_u4 i;
        if (!nc) {
            return NULL;
        }
        if (cache) {
            for (i = 0u; i < cache->length; i++) {
                nj_array_set_ref(nc, i, nj_array_get_ref(cache, i));
            }
        }
        rputs(vm, NJ_C_FONT, "sCache", D_OBJARR, nc);
        cache = nc;
    }
    f = nj_array_get_ref(cache, (nj_u4)(idx + 1));
    if (f) {
        return f;
    }
    f = nj_object_new(vm, NJ_C_FONT);
    if (!f) {
        return NULL;
    }
    fput(vm, f, NJ_C_FONT, F_FONT_FACE, D_INT, face);
    fput(vm, f, NJ_C_FONT, F_FONT_STYLE, D_INT, style);
    fput(vm, f, NJ_C_FONT, F_FONT_SIZE, D_INT, size);
    nj_array_set_ref(cache, (nj_u4)(idx + 1), f);
    return f;
}

NJFN(font_getFontStatic1)
{
    /* getFont(int style) - the face and size default to SYSTEM / MEDIUM. */
    nj_ref f = font_intern(vm, 0, NJ_ARG_INT(args, 0), 0);
    if (!f) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    rputs(vm, NJ_C_FONT, "sDefault", D_FONT, f);
    ret->r = f;
    return NJ_OK;
}

NJFN(font_getDefaultFont)
{
    nj_ref f = rgets(vm, NJ_C_FONT, "sDefault", D_FONT);
    if (!f) {
        f = font_intern(vm, 0, 0, 0);
        if (!f) {
            return vm->exception ? NJ_ERR : nj_throw_oom(vm);
        }
        rputs(vm, NJ_C_FONT, "sDefault", D_FONT, f);
    }
    ret->r = f;
    return NJ_OK;
}

NJFN(font_getFontStatic3)
{
    nj_ref f = font_intern(vm, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1),
                           NJ_ARG_INT(args, 2));
    if (!f) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    ret->r = f;
    return NJ_OK;
}

NJFN(font_getFace)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_FONT, F_FONT_FACE, D_INT);
    return NJ_OK;
}

NJFN(font_getStyle)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_FONT, F_FONT_STYLE, D_INT);
    return NJ_OK;
}

NJFN(font_getSize)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_FONT, F_FONT_SIZE, D_INT);
    return NJ_OK;
}

NJFN(font_isPlain)
{
    ret->i = (fget(vm, NJ_THIS(args), NJ_C_FONT, F_FONT_STYLE, D_INT) == 0) ? 1 : 0;
    return NJ_OK;
}

NJFN(font_isBold)
{
    ret->i = (fget(vm, NJ_THIS(args), NJ_C_FONT, F_FONT_STYLE, D_INT) & 1) ? 1 : 0;
    return NJ_OK;
}

NJFN(font_isItalic)
{
    ret->i = (fget(vm, NJ_THIS(args), NJ_C_FONT, F_FONT_STYLE, D_INT) & 2) ? 1 : 0;
    return NJ_OK;
}

NJFN(font_isUnderlined)
{
    ret->i = (fget(vm, NJ_THIS(args), NJ_C_FONT, F_FONT_STYLE, D_INT) & 4) ? 1 : 0;
    return NJ_OK;
}

NJFN(font_getHeight)
{
    const nj_font *f = nj_midp_font_for(vm, NJ_THIS(args));
    ret->i = f ? f->height : 0;
    return NJ_OK;
}

NJFN(font_getBaselinePosition)
{
    const nj_font *f = nj_midp_font_for(vm, NJ_THIS(args));
    ret->i = f ? f->ascent : 0;
    return NJ_OK;
}

NJFN(font_getAscent)
{
    const nj_font *f = nj_midp_font_for(vm, NJ_THIS(args));
    ret->i = f ? f->ascent : 0;
    return NJ_OK;
}

NJFN(font_getDescent)
{
    const nj_font *f = nj_midp_font_for(vm, NJ_THIS(args));
    ret->i = f ? f->descent : 0;
    return NJ_OK;
}

NJFN(font_charWidth)
{
    const nj_font *f = nj_midp_font_for(vm, NJ_THIS(args));
    ret->i = f ? nj_font_char_width(f, (nj_u2)NJ_ARG_INT(args, 0)) : 0;
    return NJ_OK;
}

NJFN(font_charsWidth)
{
    const nj_font *f = nj_midp_font_for(vm, NJ_THIS(args));
    nj_ref arr = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);

    if (!arr) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    if (off < 0 || len < 0 || (nj_u4)(off + len) > arr->length) {
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", NULL);
    }
    ret->i = f ? nj_font_string_width(f, (const nj_u2 *)arr->u.bytes + off,
                                      (int)len) : 0;
    return NJ_OK;
}

NJFN(font_stringWidth)
{
    const nj_font *f = nj_midp_font_for(vm, NJ_THIS(args));
    nj_ref s = NJ_ARG_REF(args, 0);

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    ret->i = f ? nj_font_string_width(f, nj_string_chars(s),
                                      (int)nj_string_len(s)) : 0;
    return NJ_OK;
}

NJFN(font_substringWidth)
{
    const nj_font *f = nj_midp_font_for(vm, NJ_THIS(args));
    nj_ref s = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    if (off < 0 || len < 0 || (nj_u4)(off + len) > nj_string_len(s)) {
        return nj_throw(vm, "java/lang/StringIndexOutOfBoundsException", NULL);
    }
    ret->i = f ? nj_font_string_width(f, nj_string_chars(s) + off, (int)len) : 0;
    return NJ_OK;
}
