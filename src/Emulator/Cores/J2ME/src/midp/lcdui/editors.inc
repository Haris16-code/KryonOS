/* ------------------------------------------------------------------ */
/* TextField                                                           */
/* ------------------------------------------------------------------ */
/*
 * The MIDP constraint *values* are not in the order the names are usually
 * listed: ANY=0, EMAILADDR=1, NUMERIC=2, PHONENUMBER=3, URL=4, DECIMAL=5.
 * Getting this order wrong silently swaps URL and PHONENUMBER, which rejects
 * perfectly ordinary text.
 */
static int tf_is_valid_char(nj_s4 constraints, nj_u2 ch)
{
    nj_s4 kind = constraints & 0xFFFF;
    int ascii_printable = (ch >= 0x20u && ch < 0x7Fu);

    switch ((int)kind) {
    case 1:   /* EMAILADDR */
    case 4:   /* URL */
        return ascii_printable && ch != ' ';
    case 2:   /* NUMERIC */
        return (ch >= '0' && ch <= '9');
    case 3:   /* PHONENUMBER */
        return (ch >= '0' && ch <= '9') || ch == '+' || ch == '*' ||
               ch == '#' || ch == 'p' || ch == 'w' || ch == ' ';
    case 5:   /* DECIMAL */
        return (ch >= '0' && ch <= '9') || ch == '.' || ch == '-';
    default:  /* ANY and the flag bits */
        return 1;
    }
}

static int tf_allowed(nj_s4 constraints, const nj_u2 *s, int n)
{
    int i, dots = 0;
    int kind = constraints & 0xFFFF;

    for (i = 0; i < n; i++) {
        if (!tf_is_valid_char(constraints, s[i])) { return 0; }
        if ((kind == 2 || kind == 5) && s[i] == '-' && i != 0) { return 0; }
        if (kind == 5 && s[i] == '.' && ++dots > 1) { return 0; }
    }
    return 1;
}

/* Height in pixels for `n` characters at `width` pixels per line. */
static int text_height_for(nj_vm *vm, nj_ref str, int width, const nj_font *f)
{
    int lh = f ? f->height + 2 : UI_ITEM_H;
    NJ_UNUSED(vm);
    if (!str || width <= 0) {
        return lh;
    }
    {
        int lines = 1;
        int w = 0;
        nj_u4 i;
        for (i = 0u; i < nj_string_len(str); i++) {
            int cw = nj_font_char_width(f, nj_string_chars(str)[i]);
            if (w + cw > width) {
                lines++;
                w = 0;
            }
            w += cw;
        }
        return lines * lh;
    }
}

/*
 * MIDP 2.0 documents the initial contents of both TextBox and TextField as
 * "the text content, or null if the text is empty".  三国杀2．2美化版_1347
 * builds its user-creation TextBox with a null text and used to die with
 * NullPointerException in lk.<init> before the first frame was painted.
 */
static nj_ref text_or_empty(nj_vm *vm, nj_ref text)
{
    if (text) {
        return text;
    }
    return nj_string_new_n(vm, "", 0);
}

NJFN(tf_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref label = NJ_ARG_REF(args, 0);
    nj_ref text = NJ_ARG_REF(args, 1);
    nj_s4 max = NJ_ARG_INT(args, 2);
    nj_s4 constraints = NJ_ARG_INT(args, 3);
    nj_ref chars;

    (void)item_init(vm, th, args, ret);
    text = text_or_empty(vm, text);
    if (!text) {
        return nj_throw_oom(vm);
    }
    if (max <= 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "maxSize must be positive");
    }
    if ((constraints & 0xFFFF) > 5) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown constraints");
    }
    if (nj_string_len(text) > (nj_u4)max) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "initial text longer than maxSize");
    }
    if (!tf_allowed(constraints, nj_string_chars(text),
                    (int)nj_string_len(text))) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "initial text violates the constraints");
    }
    chars = nj_char_array_new(vm, (nj_u4)max);
    if (!chars) {
        return nj_throw_oom(vm);
    }
    if (nj_string_len(text) > 0u) {
        memcpy(chars->u.bytes, nj_string_chars(text),
               (nj_size)nj_string_len(text) * sizeof(nj_u2));
    }
    rput(vm, self, NJ_C_TEXTFIELD, "tfLabel", D_STR, label);
    rput(vm, self, NJ_C_TEXTFIELD, "tfText", D_STR, text);
    rput(vm, self, NJ_C_TEXTFIELD, "tfChars", D_CHARR, chars);
    fput(vm, self, NJ_C_TEXTFIELD, "tfMax", D_INT, max);
    fput(vm, self, NJ_C_TEXTFIELD, "tfConstraints", D_INT, constraints);
    fput(vm, self, NJ_C_TEXTFIELD, "tfCursor", D_INT,
         (nj_s4)nj_string_len(text));
    fput(vm, self, NJ_C_TEXTFIELD, "tfSelChar", D_INT, 0);
    fput(vm, self, NJ_C_TEXTFIELD, "tfInputMode", D_INT, -1);
    rput(vm, self, NJ_C_TEXTFIELD, "tfInputModeName", D_STR, NULL);
    return vm->exception ? NJ_ERR : NJ_OK;
}

/* Rebuild tfText/tfChars after any edit. */
static nj_status tf_sync(nj_vm *vm, nj_ref self, const nj_u2 *s, int n)
{
    nj_ref chars = rget(vm, self, NJ_C_TEXTFIELD, "tfChars", D_CHARR);
    nj_ref str;

    if (!chars || (nj_u4)n > chars->length) {
        return NJ_OK;
    }
    if (n > 0) {
        memcpy(chars->u.bytes, s, (nj_size)n * sizeof(nj_u2));
    }
    if ((nj_u4)n < chars->length) {
        memset((nj_u2 *)chars->u.bytes + n, 0,
               (nj_size)(chars->length - (nj_u4)n) * sizeof(nj_u2));
    }
    str = nj_new_string_utf16(vm, s, n);
    if (!str) {
        return nj_throw_oom(vm);
    }
    rput(vm, self, NJ_C_TEXTFIELD, "tfText", D_STR, str);
    return NJ_OK;
}

NJFN(tf_getString)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_TEXTFIELD, "tfText", D_STR);
    return NJ_OK;
}

NJFN(tf_setString)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    nj_s4 max = fget(vm, self, NJ_C_TEXTFIELD, "tfMax", D_INT);

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    if ((nj_s4)nj_string_len(s) > max) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text longer than maxSize");
    }
    if (!tf_allowed(fget(vm, self, NJ_C_TEXTFIELD, "tfConstraints", D_INT),
                    nj_string_chars(s), (int)nj_string_len(s))) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text violates the constraints");
    }
    if (tf_sync(vm, self, nj_string_chars(s), (int)nj_string_len(s)) != NJ_OK) {
        return NJ_ERR;
    }
    fput(vm, self, NJ_C_TEXTFIELD, "tfCursor", D_INT,
         (nj_s4)nj_string_len(s));
    item_state_changed(vm, self);
    return NJ_OK;
}

/* getChars(char[]) returns the number of characters copied (MIDP). */
NJFN(tf_getChars)
{
    nj_ref self = NJ_THIS(args);
    nj_ref dst = NJ_ARG_REF(args, 0);
    nj_ref src = rget(vm, self, NJ_C_TEXTFIELD, "tfChars", D_CHARR);
    nj_ref text = rget(vm, self, NJ_C_TEXTFIELD, "tfText", D_STR);
    nj_u4 n = 0u;

    if (!dst) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    if (src && text) {
        n = nj_string_len(text);
        if (n > dst->length) {
            n = dst->length;
        }
        if (n > 0u) {
            memcpy(dst->u.bytes, src->u.bytes, (nj_size)n * sizeof(nj_u2));
        }
    }
    ret->i = (nj_s4)n;
    return NJ_OK;
}

NJFN(tf_setChars)
{
    nj_ref self = NJ_THIS(args);
    nj_ref src = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);
    nj_s4 max = fget(vm, self, NJ_C_TEXTFIELD, "tfMax", D_INT);

    if (!src) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    if (off < 0 || len < 0 || (nj_u4)(off + len) > src->length) {
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", NULL);
    }
    if (len > max) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text longer than maxSize");
    }
    if (!tf_allowed(fget(vm, self, NJ_C_TEXTFIELD, "tfConstraints", D_INT),
                    (const nj_u2 *)src->u.bytes + off, (int)len)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text violates the constraints");
    }
    if (tf_sync(vm, self, (const nj_u2 *)src->u.bytes + off, (int)len) != NJ_OK) {
        return NJ_ERR;
    }
    fput(vm, self, NJ_C_TEXTFIELD, "tfCursor", D_INT, len);
    item_state_changed(vm, self);
    return NJ_OK;
}

NJFN(tf_size)
{
    nj_ref s = rget(vm, NJ_THIS(args), NJ_C_TEXTFIELD, "tfText", D_STR);
    ret->i = s ? (nj_s4)nj_string_len(s) : 0;
    return NJ_OK;
}

NJFN(tf_getMaxSize)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_TEXTFIELD, "tfMax", D_INT);
    return NJ_OK;
}

NJFN(tf_setMaxSize)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 max = NJ_ARG_INT(args, 0);
    nj_ref chars;
    nj_ref text = rget(vm, self, NJ_C_TEXTFIELD, "tfText", D_STR);

    if (max <= 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "maxSize must be positive");
    }
    if (text && (nj_s4)nj_string_len(text) > max) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text longer than the new maxSize");
    }
    chars = nj_char_array_new(vm, (nj_u4)max);
    if (!chars) {
        return nj_throw_oom(vm);
    }
    if (text && nj_string_len(text) > 0u) {
        memcpy(chars->u.bytes, nj_string_chars(text),
               (nj_size)nj_string_len(text) * sizeof(nj_u2));
    }
    rput(vm, self, NJ_C_TEXTFIELD, "tfChars", D_CHARR, chars);
    fput(vm, self, NJ_C_TEXTFIELD, "tfMax", D_INT, max);
    ret->i = max;
    return NJ_OK;
}

NJFN(tf_getConstraints)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_TEXTFIELD, "tfConstraints", D_INT);
    return NJ_OK;
}

NJFN(tf_setConstraints)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 c = NJ_ARG_INT(args, 0);
    nj_ref text = rget(vm, self, NJ_C_TEXTFIELD, "tfText", D_STR);

    if ((c & 0xFFFF) > 5) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown constraints");
    }
    if (text && !tf_allowed(c, nj_string_chars(text),
                            (int)nj_string_len(text))) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "current text violates the new constraints");
    }
    fput(vm, self, NJ_C_TEXTFIELD, "tfConstraints", D_INT, c);
    return NJ_OK;
}

NJFN(tf_setInitialInputMode)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "input mode is null");
    }
    rput(vm, self, NJ_C_TEXTFIELD, "tfInputModeName", D_STR, s);
    return NJ_OK;
}

NJFN(tf_getInitialInputMode)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_TEXTFIELD, "tfInputModeName", D_STR);
    return NJ_OK;
}

static nj_status tf_insert_on(nj_vm *vm, nj_ref self, nj_value *args)
{
    nj_ref src = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);
    nj_s4 at = NJ_ARG_INT(args, 3);
    nj_ref text = rget(vm, self, NJ_C_TEXTFIELD, "tfText", D_STR);
    const nj_u2 *srcp = (const nj_u2 *)src->u.bytes;
    nj_s4 cur = text ? (nj_s4)nj_string_len(text) : 0;
    nj_s4 max = fget(vm, self, NJ_C_TEXTFIELD, "tfMax", D_INT);
    nj_u2 *buf;

    if (!src) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    if (src->kind == NJ_OBJ_STRING) {
        srcp = nj_string_chars(src);
        if (off < 0 || len < 0 || (nj_u4)(off + len) > nj_string_len(src)) {
            return nj_throw(vm, "java/lang/StringIndexOutOfBoundsException", NULL);
        }
    } else if (off < 0 || len < 0 || (nj_u4)(off + len) > src->length) {
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", NULL);
    }
    if (at < 0 || at > cur) {
        return nj_throw(vm, "java/lang/StringIndexOutOfBoundsException", NULL);
    }
    if (cur + len > max) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text longer than maxSize");
    }
    if (!tf_allowed(fget(vm, self, NJ_C_TEXTFIELD, "tfConstraints", D_INT),
                    srcp + off, (int)len)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text violates the constraints");
    }
    buf = (nj_u2 *)nj_host_alloc(vm, ((nj_size)cur + (nj_size)len + 1u) *
                                     sizeof(nj_u2));
    if (!buf) {
        return nj_throw_oom(vm);
    }
    if (cur > 0) {
        memcpy(buf, nj_string_chars(text), (nj_size)at * sizeof(nj_u2));
    }
    memcpy(buf + at, srcp + off, (nj_size)len * sizeof(nj_u2));
    if (cur > at) {
        memcpy(buf + at + len, nj_string_chars(text) + at,
               (nj_size)(cur - at) * sizeof(nj_u2));
    }
    {
        nj_status st = tf_sync(vm, self, buf, (int)(cur + len));
        nj_host_free(vm, buf);
        if (st != NJ_OK) {
            return st;
        }
    }
    fput(vm, self, NJ_C_TEXTFIELD, "tfCursor", D_INT, at + len);
    return NJ_OK;
}

NJFN(tf_insert)
{
    return tf_insert_on(vm, NJ_THIS(args), args);
}

/* insert(String src, int position) - the MIDP 2.0 String overload. */
NJFN(tf_insert_str)
{
    nj_ref str = NJ_ARG_REF(args, 0);
    nj_s4 at = NJ_ARG_INT(args, 1);
    nj_value a[4];

    if (!str) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    a[0].r = str;
    a[1].i = 0;
    a[2].i = (nj_s4)nj_string_len(str);
    a[3].i = at;
    return tf_insert_on(vm, NJ_THIS(args), a);
}

NJFN(tf_delete)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 off = NJ_ARG_INT(args, 0);
    nj_s4 len = NJ_ARG_INT(args, 1);
    nj_ref text = rget(vm, self, NJ_C_TEXTFIELD, "tfText", D_STR);
    nj_s4 cur = text ? (nj_s4)nj_string_len(text) : 0;
    nj_u2 *buf;

    if (off < 0 || len < 0 || off + len > cur) {
        return nj_throw(vm, "java/lang/StringIndexOutOfBoundsException", NULL);
    }
    if (len == 0) {
        return NJ_OK;
    }
    buf = (nj_u2 *)nj_host_alloc(vm, ((nj_size)cur + 1u) * sizeof(nj_u2));
    if (!buf) {
        return nj_throw_oom(vm);
    }
    if (off > 0) {
        memcpy(buf, nj_string_chars(text), (nj_size)off * sizeof(nj_u2));
    }
    if (cur > off + len) {
        memcpy(buf + off, nj_string_chars(text) + off + len,
               (nj_size)(cur - off - len) * sizeof(nj_u2));
    }
    {
        nj_status st = tf_sync(vm, self, buf, (int)(cur - len));
        nj_host_free(vm, buf);
        if (st != NJ_OK) {
            return st;
        }
    }
    if (fget(vm, self, NJ_C_TEXTFIELD, "tfCursor", D_INT) > off) {
        fput(vm, self, NJ_C_TEXTFIELD, "tfCursor", D_INT, off);
    }
    return NJ_OK;
}

NJFN(tf_njText)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_TEXTFIELD, "tfText", D_STR);
    return NJ_OK;
}

/* TextField.getCaretPosition(): the same insertion point, from tfCursor. */
NJFN(tf_getCaretPosition)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_TEXTFIELD, "tfCursor", D_INT);
    return NJ_OK;
}

NJFN(tf_njHeight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 w = NJ_ARG_INT(args, 0);
    nj_ref text = rget(vm, self, NJ_C_TEXTFIELD, "tfText", D_STR);
    nj_s4 pref = fget(vm, self, NJ_C_ITEM, "itPrefH", D_INT);
    const nj_font *f = nj_midp_font_for(vm, NULL);

    if (pref > 0) {
        ret->i = pref;
        return NJ_OK;
    }
    ret->i = text_height_for(vm, text, (int)w, f);
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* ChoiceGroup                                                         */
/* ------------------------------------------------------------------ */
/*
 * A ChoiceGroup keeps three parallel arrays (text, image, selected flag) plus
 * the element count and the cursor.  The contract of nj_midp.h says nothing
 * about them, so the names are local to this file - but they are ordinary Java
 * fields, so the GC keeps them alive and there is no side table.
 */
static nj_status cg_append_common(nj_vm *vm, nj_ref self, nj_ref str,
                                  nj_ref img);

/* ChoiceGroup(String label, int choiceType) */
static nj_status cg_init_common(nj_vm *vm, nj_ref self, nj_value *args,
                                nj_s4 type)
{
    nj_ref label = NJ_ARG_REF(args, 0);

    item_init_on(vm, self);
    /* ChoiceGroup accepts EXCLUSIVE, MULTIPLE and (MIDP 2.0) POPUP; IMPLICIT
     * is a List-only mode and a real handset rejects it here.  BT INFOx calls
     * `new ChoiceGroup(label, Choice.POPUP)` with the literal 4. */
    if (type != NJ_CHOICE_EXCLUSIVE && type != NJ_CHOICE_MULTIPLE &&
        type != NJ_CHOICE_POPUP) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "choice type must be EXCLUSIVE, MULTIPLE or POPUP");
    }
    rput(vm, self, NJ_C_ITEM, "itLabel", D_STR, label);
    fput(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT, type);
    rput(vm, self, NJ_C_CHOICEGROUP, "cgLabel", D_STR, label);
    rput(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR, NULL);
    rput(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR, NULL);
    rput(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z", NULL);
    rput(vm, self, NJ_C_CHOICEGROUP, "cgFont", D_FONT, NULL);
    fput(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT, 0);
    fput(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT, -1);
    fput(vm, self, NJ_C_CHOICEGROUP, "cgFit", D_INT, 0);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(cg_init)
{
    return cg_init_common(vm, NJ_THIS(args), args, NJ_ARG_INT(args, 1));
}

/* ChoiceGroup(String label, int type, String[] strings, Image[] images) */
NJFN(cg_init_arrays)
{
    nj_ref self = NJ_THIS(args);
    nj_ref strs = NJ_ARG_REF(args, 2);
    nj_ref imgs = NJ_ARG_REF(args, 3);
    nj_u4 i;

    if (cg_init_common(vm, self, args, NJ_ARG_INT(args, 1)) != NJ_OK) {
        return NJ_ERR;
    }
    /*
     * The image array is optional: MIDP says the constructor throws
     * NullPointerException when stringElements is null, and says nothing of the
     * kind about imageElements ("may be null" - a list without pictures).  A
     * title that passes null images used to die here before its first frame.
     */
    if (!strs) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "strings must not be null");
    }
    if (imgs && strs->length != imgs->length) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "strings and images differ in length");
    }
    for (i = 0u; i < strs->length; i++) {
        nj_ref str = nj_array_get_ref(strs, i);
        if (!str) {
            return nj_throw(vm, "java/lang/NullPointerException",
                            "element is null");
        }
        if (cg_append_common(vm, self, str,
                             imgs ? nj_array_get_ref(imgs, i) : NULL) != NJ_OK) {
            return NJ_ERR;
        }
    }
    return NJ_OK;
}

/* Grow the three parallel arrays so that `need` elements fit. */
static nj_status cg_ensure(nj_vm *vm, nj_ref self, int need)
{
    nj_ref strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    nj_ref imgs = rget(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR);
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_u4 cur = strs ? strs->length : 0u;

    if ((nj_u4)need <= cur && strs && imgs && sels) {
        return NJ_OK;
    }
    {
        nj_u4 cap = cur ? cur : 4u;
        nj_ref ns, ni, nf;
        nj_u4 i;
        while (cap < (nj_u4)need) {
            cap *= 2u;
        }
        ns = nj_object_array_new(vm, "java/lang/String", cap);
        ni = nj_object_array_new(vm, NJ_C_IMAGE, cap);
        nf = nj_new_array(vm, NULL, cap, NJ_ARRAY_T_BOOLEAN);
        if (!ns || !ni || !nf) {
            return nj_throw_oom(vm);
        }
        for (i = 0u; i < cur; i++) {
            if (strs) { nj_array_set_ref(ns, i, nj_array_get_ref(strs, i)); }
            if (imgs) { nj_array_set_ref(ni, i, nj_array_get_ref(imgs, i)); }
            if (sels) { nf->u.bytes[i] = sels->u.bytes[i]; }
        }
        rput(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR, ns);
        rput(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR, ni);
        rput(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z", nf);
    }
    return NJ_OK;
}

/* Move every element from `from` to the end one slot right (or left). */
static void cg_shift(nj_vm *vm, nj_ref self, int from, int to)
{
    nj_ref strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    nj_ref imgs = rget(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR);
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);
    int i;

    if (!strs || !imgs || !sels || from == to) {
        return;
    }
    if (to > from) {
        for (i = n - 1; i >= from; i--) {
            nj_array_set_ref(strs, (nj_u4)(i + 1), nj_array_get_ref(strs, (nj_u4)i));
            nj_array_set_ref(imgs, (nj_u4)(i + 1), nj_array_get_ref(imgs, (nj_u4)i));
            sels->u.bytes[i + 1] = sels->u.bytes[i];
        }
    } else {
        for (i = from; i < n; i++) {
            nj_array_set_ref(strs, (nj_u4)(i - 1), nj_array_get_ref(strs, (nj_u4)i));
            nj_array_set_ref(imgs, (nj_u4)(i - 1), nj_array_get_ref(imgs, (nj_u4)i));
            sels->u.bytes[i - 1] = sels->u.bytes[i];
        }
        sels->u.bytes[n - 1] = 0;
    }
}

static nj_status cg_append_common(nj_vm *vm, nj_ref self, nj_ref str,
                                  nj_ref img)
{
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);
    nj_ref strs;
    nj_ref imgs;

    if (!str) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    if (img && !fget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z")) {
        /* nothing: ensure() allocates below */
    }
    if (img && fget(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT) == 3) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "IMPLICIT ChoiceGroup cannot hold images");
    }
    if (cg_ensure(vm, self, (int)n + 1) != NJ_OK) {
        return NJ_ERR;
    }
    strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    imgs = rget(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR);
    nj_array_set_ref(strs, (nj_u4)n, str);
    nj_array_set_ref(imgs, (nj_u4)n, img);
    fput(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT, n + 1);
    if (fget(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT) < 0) {
        fput(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT, 0);
    }
    /* MIDP: in an EXCLUSIVE or IMPLICIT group the first element is selected. */
    if (n == 0 && fget(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT) !=
                  NJ_CHOICE_MULTIPLE) {
        nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
        if (sels && sels->length > 0u) {
            sels->u.bytes[0] = 1;
        }
        fput(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT, 0);
    }
    return NJ_OK;
}

static nj_status cg_append_result(nj_vm *vm, nj_ref self, nj_ref str,
                                 nj_ref img, nj_value *ret)
{
    nj_status st = cg_append_common(vm, self, str, img);
    if (st != NJ_OK) {
        return st;
    }
    ret->i = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT) - 1;
    return NJ_OK;
}

NJFN(cg_append)
{
    return cg_append_result(vm, NJ_THIS(args), NJ_ARG_REF(args, 0), NULL, ret);
}

/* append(String, Image) exists with an int result (MIDP) and a void result
 * (the compile stubs); both are declared and bound to this native. */
NJFN(cg_append_img)
{
    return cg_append_result(vm, NJ_THIS(args), NJ_ARG_REF(args, 0),
                            NJ_ARG_REF(args, 1), ret);
}

static nj_status cg_insert_common(nj_vm *vm, nj_ref self, nj_s4 at, nj_ref str,
                                  nj_ref img)
{
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);
    nj_ref strs;
    nj_ref imgs;

    if (!str) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    if (at < 0 || at > n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    if (img && fget(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT) == 3) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "IMPLICIT ChoiceGroup cannot hold images");
    }
    if (cg_ensure(vm, self, (int)n + 1) != NJ_OK) {
        return NJ_ERR;
    }
    cg_shift(vm, self, (int)at, (int)at + 1);
    strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    imgs = rget(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR);
    nj_array_set_ref(strs, (nj_u4)at, str);
    nj_array_set_ref(imgs, (nj_u4)at, img);
    fput(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT, n + 1);
    if (fget(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT) < 0) {
        fput(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT, 0);
    }
    return NJ_OK;
}

NJFN(cg_insert)
{
    return cg_insert_common(vm, NJ_THIS(args), NJ_ARG_INT(args, 0),
                            NJ_ARG_REF(args, 1), NULL);
}

NJFN(cg_insert_img)
{
    return cg_insert_common(vm, NJ_THIS(args), NJ_ARG_INT(args, 0),
                            NJ_ARG_REF(args, 1), NJ_ARG_REF(args, 2));
}

/* set(int index, String text, Image image) */
NJFN(cg_set)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref str = NJ_ARG_REF(args, 1);
    nj_ref img = NJ_ARG_REF(args, 2);
    nj_ref strs;
    nj_ref imgs;
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (!str) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    if (at < 0 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    if (img && fget(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT) ==
               NJ_CHOICE_IMPLICIT) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "IMPLICIT ChoiceGroup cannot hold images");
    }
    strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    imgs = rget(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR);
    if (!strs || !imgs || (nj_u4)at >= strs->length) {
        return NJ_OK;
    }
    nj_array_set_ref(strs, (nj_u4)at, str);
    nj_array_set_ref(imgs, (nj_u4)at, img);
    return NJ_OK;
}

NJFN(cg_delete)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (at < 0 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    cg_shift(vm, self, (int)at + 1, (int)at);
    fput(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT, n - 1);
    if (fget(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT) >= n - 1) {
        fput(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT, n - 2);
    }
    return NJ_OK;
}

NJFN(cg_deleteAll)
{
    nj_ref self = NJ_THIS(args);
    nj_ref strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    nj_ref imgs = rget(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR);
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_u4 i;

    if (strs) {
        for (i = 0u; i < strs->length; i++) {
            nj_array_set_ref(strs, i, NULL);
        }
    }
    if (imgs) {
        for (i = 0u; i < imgs->length; i++) {
            nj_array_set_ref(imgs, i, NULL);
        }
    }
    if (sels) {
        memset(sels->u.bytes, 0, sels->length);
    }
    fput(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT, 0);
    fput(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT, -1);
    return NJ_OK;
}

NJFN(cg_size)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_CHOICEGROUP, "cgCount", D_INT);
    return NJ_OK;
}

NJFN(cg_getString)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (at < 0 || at >= n || !strs || (nj_u4)at >= strs->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    ret->r = nj_array_get_ref(strs, (nj_u4)at);
    return NJ_OK;
}

NJFN(cg_setString)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref s = NJ_ARG_REF(args, 1);
    nj_ref strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    if (at < 0 || at >= n || !strs || (nj_u4)at >= strs->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    nj_array_set_ref(strs, (nj_u4)at, s);
    return NJ_OK;
}

NJFN(cg_getImage)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref imgs = rget(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR);
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (at < 0 || at >= n || !imgs || (nj_u4)at >= imgs->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    ret->r = nj_array_get_ref(imgs, (nj_u4)at);
    return NJ_OK;
}

NJFN(cg_setImage)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref img = NJ_ARG_REF(args, 1);
    nj_ref imgs = rget(vm, self, NJ_C_CHOICEGROUP, "cgImages", D_IMGARR);
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (at < 0 || at >= n || !imgs || (nj_u4)at >= imgs->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    nj_array_set_ref(imgs, (nj_u4)at, img);
    return NJ_OK;
}

NJFN(cg_isSelected)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (at < 0 || at >= n || !sels || (nj_u4)at >= sels->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    ret->i = sels->u.bytes[at] ? 1 : 0;
    return NJ_OK;
}

static nj_status cg_set_selected(nj_vm *vm, nj_ref self, nj_s4 at, int on)
{
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);
    nj_s4 type;

    if (at < 0 || at >= n || !sels || (nj_u4)at >= sels->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    type = fget(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT);
    if (type == NJ_CHOICE_EXCLUSIVE || type == NJ_CHOICE_POPUP) {
        nj_u4 i;
        for (i = 0u; i < sels->length; i++) {
            sels->u.bytes[i] = 0;
        }
        sels->u.bytes[at] = 1;
    } else if (type == NJ_CHOICE_IMPLICIT && !on) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "cannot deselect an IMPLICIT element");
    } else {
        sels->u.bytes[at] = on ? 1 : 0;
    }
    fput(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT, at);
    return NJ_OK;
}

NJFN(cg_setSelectedIndex)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_status st = cg_set_selected(vm, self, at, 1);
    if (st != NJ_OK) {
        return st;
    }
    item_state_changed(vm, self);
    return NJ_OK;
}

/* setSelectedIndex(int index, boolean selected) */
NJFN(cg_setSelectedIndex2)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_s4 on = NJ_ARG_INT(args, 1) ? 1 : 0;
    nj_status st = cg_set_selected(vm, self, at, on);
    if (st != NJ_OK) {
        return st;
    }
    item_state_changed(vm, self);
    return NJ_OK;
}

NJFN(cg_setSelectedFlags)
{
    nj_ref self = NJ_THIS(args);
    nj_ref flags = NJ_ARG_REF(args, 0);
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);
    nj_s4 type = fget(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT);
    nj_u4 i;
    int first = -1;

    if (!flags) {
        return nj_throw(vm, "java/lang/NullPointerException", "flags is null");
    }
    if (!sels) {
        return NJ_OK;
    }
    for (i = 0u; i < (nj_u4)n && i < sels->length; i++) {
        int on = (i < flags->length) ? (flags->u.bytes[i] ? 1 : 0) : 0;
        sels->u.bytes[i] = (nj_u1)on;
        if (on && first < 0) {
            first = (int)i;
        }
        if (on && (type == NJ_CHOICE_EXCLUSIVE || type == NJ_CHOICE_POPUP)) {
            nj_u4 k;
            for (k = 0u; k < sels->length; k++) {
                sels->u.bytes[k] = 0;
            }
            sels->u.bytes[i] = 1;
            first = (int)i;
            break;
        }
        if (on && type == NJ_CHOICE_IMPLICIT) {
            nj_u4 k;
            for (k = 0u; k < sels->length; k++) {
                sels->u.bytes[k] = 0;
            }
            sels->u.bytes[i] = 1;
            first = (int)i;
            break;
        }
    }
    fput(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT, first);
    return NJ_OK;
}

NJFN(cg_getSelectedFlags)
{
    nj_ref self = NJ_THIS(args);
    nj_ref flags = NJ_ARG_REF(args, 0);
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);
    nj_s4 i;
    int count = 0;

    if (!flags) {
        return nj_throw(vm, "java/lang/NullPointerException", "flags is null");
    }
    for (i = 0; i < n; i++) {
        int on = 0;
        if (sels && (nj_u4)i < sels->length) {
            on = sels->u.bytes[i] ? 1 : 0;
        }
        if ((nj_u4)i < flags->length) {
            flags->u.bytes[i] = (nj_u1)on;
        }
        count += on;
    }
    ret->i = count;
    return NJ_OK;
}

NJFN(cg_getSelectedIndex)
{
    nj_ref self = NJ_THIS(args);
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);
    nj_s4 i;

    if ((fget(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT) == NJ_CHOICE_EXCLUSIVE ||
         fget(vm, self, NJ_C_CHOICEGROUP, "cgType", D_INT) == NJ_CHOICE_POPUP) && sels) {
        int count = 0, last = -1;
        for (i = 0; i < n && (nj_u4)i < sels->length; i++) {
            if (sels->u.bytes[i]) { count++; last = (int)i; }
        }
        ret->i = (count == 1) ? last : -1;
        return NJ_OK;
    }
    ret->i = fget(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT);
    return NJ_OK;
}

NJFN(cg_getFitPolicy)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_CHOICEGROUP, "cgFit", D_INT);
    return NJ_OK;
}

NJFN(cg_setFitPolicy)
{
    fput(vm, NJ_THIS(args), NJ_C_CHOICEGROUP, "cgFit", D_INT,
         NJ_ARG_INT(args, 0) ? 1 : 0);
    return NJ_OK;
}

NJFN(cg_setFont)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref f = NJ_ARG_REF(args, 1);
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (!f) {
        return nj_throw(vm, "java/lang/NullPointerException", "font is null");
    }
    if (at < -1 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    rput(vm, self, NJ_C_CHOICEGROUP, "cgFont", D_FONT, f);
    return NJ_OK;
}

NJFN(cg_getFont)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);

    if (at < -1 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    ret->r = rget(vm, self, NJ_C_CHOICEGROUP, "cgFont", D_FONT);
    return NJ_OK;
}

NJFN(cg_njText)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 n = fget(vm, self, NJ_C_CHOICEGROUP, "cgCount", D_INT);
    nj_ref strs = rget(vm, self, NJ_C_CHOICEGROUP, "cgStrings", D_STRARR);
    nj_ref sels = rget(vm, self, NJ_C_CHOICEGROUP, "cgSelected", "[Z");
    nj_s4 idx = fget(vm, self, NJ_C_CHOICEGROUP, "cgIndex", D_INT);
    nj_ref out;
    nj_u2 buf[96];
    int k = 0;
    nj_s4 i;

    if (n <= 0 || !strs) {
        ret->r = NULL;
        return NJ_OK;
    }
    for (i = 0; i < n && k < 80; i++) {
        nj_ref s;
        int mark = 0;
        if ((nj_u4)i >= strs->length) {
            break;
        }
        if (sels && (nj_u4)i < sels->length && sels->u.bytes[i]) {
            mark = 1;
        }
        if (i == idx) {
            buf[k++] = '[';
            buf[k++] = '>';
        } else {
            buf[k++] = ' ';
        }
        buf[k++] = mark ? 'x' : 'o';
        buf[k++] = ' ';
        s = nj_array_get_ref(strs, (nj_u4)i);
        if (s) {
            nj_u4 j;
            nj_u4 sn = nj_string_len(s);
            for (j = 0u; j < sn && k < 80; j++) {
                buf[k++] = nj_string_chars(s)[j];
            }
        }
        if (i != n - 1 && k < 79) {
            buf[k++] = ' ';
            buf[k++] = '|';
            buf[k++] = ' ';
        }
    }
    out = nj_new_string_utf16(vm, buf, k);
    if (!out) {
        return nj_throw_oom(vm);
    }
    ret->r = out;
    return NJ_OK;
}

NJFN(cg_njHeight)
{
    const nj_font *f = nj_midp_font_for(vm, NULL);
    NJ_UNUSED(args);
    ret->i = (f ? f->height : 11) + 2;
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* DateField                                                           */
/* ------------------------------------------------------------------ */
/*
 * Fields of a DateField:  dfTime (J, milliseconds since the epoch),
 * dfMode (I: DATE / TIME / DATE_TIME), dfInputMode (I).
 * The textual value is produced here rather than by java.util.Calendar so that
 * the UI keeps working even when a trimmed build leaves Calendar out.
 */
static void df_format(nj_s8 t, nj_s4 mode, char *out, int cap)
{
    nj_s4 days, rem, hh, mm;
    int year = 1970, month = 0, day = 0;
    int n = 0;
    static const int mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

    if (cap < 24) {
        out[0] = '\0';
        return;
    }
    days = (nj_s4)(t / 86400000);
    rem = (nj_s4)(t % 86400000);
    if (rem < 0) {
        rem += 86400000;
        days -= 1;
    }
    hh = rem / 3600000;
    mm = (rem % 3600000) / 60000;
    while (days < 0) {
        year -= 1;
        days += 365 + ((year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ? 1 : 0);
    }
    for (;;) {
        int leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ? 1 : 0;
        int len = 365 + leap;
        if (days < len) {
            break;
        }
        days -= len;
        year++;
    }
    for (month = 0; month < 12; month++) {
        int len = mdays[month] + ((month == 1) ? ((year % 4 == 0 &&
                  (year % 100 != 0 || year % 400 == 0)) ? 1 : 0) : 0);
        if (days < len) {
            break;
        }
        days -= len;
    }
    day = days + 1;
    /* Format YYYY-MM-DD HH:MM (or the part the mode asks for). */
    {
        char tmp[8];
        int k = 0, y = year;
        if (y == 0) { tmp[k++] = '0'; }
        while (y > 0 && k < 6) { tmp[k++] = (char)('0' + y % 10); y /= 10; }
        while (k > 0 && n < cap - 1) { out[n++] = tmp[--k]; }
    }
    if (mode != 1) {
        out[n++] = '-';
        out[n++] = (char)('0' + (month + 1) / 10);
        out[n++] = (char)('0' + (month + 1) % 10);
        out[n++] = '-';
        out[n++] = (char)('0' + day / 10);
        out[n++] = (char)('0' + day % 10);
    }
    if (mode != 0) {
        out[n++] = ' ';
        out[n++] = (char)('0' + (hh / 10) % 10);
        out[n++] = (char)('0' + hh % 10);
        out[n++] = ':';
        out[n++] = (char)('0' + (mm / 10) % 10);
        out[n++] = (char)('0' + mm % 10);
    }
    out[n] = '\0';
}

/* The stored millisecond value (<init> arguments are Date / TimeZone refs). */
static nj_s8 df_millis(nj_vm *vm, nj_ref self)
{
    nj_field *f = fld(vm, NJ_C_DATEFIELD, "dfTime", "J", 0);
    return f ? nj_field_read_long(vm, self, f) : 0;
}

static void df_set_millis(nj_vm *vm, nj_ref self, nj_s8 t)
{
    nj_field *f = fld(vm, NJ_C_DATEFIELD, "dfTime", "J", 0);
    if (f) {
        nj_field_write_long(vm, self, f, t);
    }
}

/* DateField(String label, int mode[, TimeZone zone]) */
static nj_status df_init_common(nj_vm *vm, nj_ref self, nj_value *args,
                                int with_zone)
{
    nj_s4 mode = NJ_ARG_INT(args, 1);

    item_init_on(vm, self);
    if (mode < 1 || mode > 3) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown date field mode");
    }
    rput(vm, self, NJ_C_ITEM, "itLabel", D_STR, NJ_ARG_REF(args, 0));
    rput(vm, self, NJ_C_DATEFIELD, "dfLabel", D_STR, NJ_ARG_REF(args, 0));
    /* MIDP starts a DateField at "now". */
    df_set_millis(vm, self, nj_now_ms(vm));
    fput(vm, self, NJ_C_DATEFIELD, "dfMode", D_INT, mode);
    fput(vm, self, NJ_C_DATEFIELD, "dfInputMode", D_INT, -1);
    rput(vm, self, NJ_C_DATEFIELD, "dfZone", "Ljava/util/TimeZone;",
         with_zone ? NJ_ARG_REF(args, 2) : NULL);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(df_init)
{
    return df_init_common(vm, NJ_THIS(args), args, 0);
}

NJFN(df_init_zone)
{
    return df_init_common(vm, NJ_THIS(args), args, 1);
}

/* getDate()/setDate() speak java.util.Date, as MIDP specifies. */
NJFN(df_getDate)
{
    nj_ref self = NJ_THIS(args);
    nj_ref d = nj_object_new(vm, "java/util/Date");
    nj_value a[2];

    if (!d) {
        return new_failed(vm);
    }
    a[0].j = df_millis(vm, self);
    a[1].bits = 0u;
    if (nj_call_special(vm, d, "java/util/Date", "<init>", "(J)V", a,
                        NULL) != NJ_OK) {
        return NJ_ERR;
    }
    ret->r = d;
    return NJ_OK;
}

NJFN(df_setDate)
{
    nj_ref self = NJ_THIS(args);
    nj_ref d = NJ_ARG_REF(args, 0);
    nj_s8 t = 0;

    if (d) {
        nj_value r;
        r.bits = 0u;
        if (nj_call(vm, d, "java/util/Date", "getTime", "()J", NULL,
                    &r) != NJ_OK) {
            return NJ_ERR;
        }
        t = r.j;
    }
    df_set_millis(vm, self, t);
    item_state_changed(vm, self);
    return NJ_OK;
}

NJFN(df_getTimeZone)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_DATEFIELD, "dfZone",
                  "Ljava/util/TimeZone;");
    return NJ_OK;
}

NJFN(df_setTimeZone)
{
    nj_ref self = NJ_THIS(args);
    rput(vm, self, NJ_C_DATEFIELD, "dfZone", "Ljava/util/TimeZone;",
         NJ_ARG_REF(args, 0));
    item_state_changed(vm, self);
    return NJ_OK;
}

NJFN(df_setInputMode)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 t = NJ_ARG_INT(args, 0);
    if (t != -1) {
        switch (t) {
        case 0: case 1: case 2: case 3: case 4: case 5:
        case 6: case 7: case 8: case 9: case 10:
            break;
        default:
            return nj_throw(vm, "java/lang/IllegalArgumentException",
                            "unknown input mode");
        }
    }
    fput(vm, self, NJ_C_DATEFIELD, "dfInputMode", D_INT, t);
    return NJ_OK;
}

NJFN(df_getInputMode)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_DATEFIELD, "dfInputMode", D_INT);
    return NJ_OK;
}

NJFN(df_njText)
{
    nj_ref self = NJ_THIS(args);
    nj_s8 t = df_millis(vm, self);
    char buf[40];
    df_format(t, fget(vm, self, NJ_C_DATEFIELD, "dfMode", D_INT), buf,
              (int)sizeof(buf));
    ret->r = nj_string_new(vm, buf);
    return ret->r ? NJ_OK : nj_throw_oom(vm);
}

NJFN(df_njHeight)
{
    const nj_font *f = nj_midp_font_for(vm, NULL);
    NJ_UNUSED(args);
    ret->i = (f ? f->height : 11) + 2;
    return NJ_OK;
}
