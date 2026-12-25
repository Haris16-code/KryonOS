/* ------------------------------------------------------------------ */
/* Form (List derives from it)                                         */
/* ------------------------------------------------------------------ */
/*
 * A Form is an Item[] plus a count.  Item.s itOwner points back at the Form so
 * that notifyStateChanged() can reach the ItemStateListener.
 */
/* Forward: both Form and List append through the same code path. */
static nj_status form_add_item(nj_vm *vm, nj_ref form, nj_ref item, nj_s4 at);

NJFN(form_init)
{
    nj_ref self = NJ_THIS(args);

    d_init_on(vm, self);
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_TITLE, D_STR, NJ_ARG_REF(args, 0));
    rput(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR, NULL);
    fput(vm, self, NJ_C_FORM, "fmCount", D_INT, 0);
    fput(vm, self, NJ_C_FORM, "fmIndex", D_INT, 0);
    fput(vm, self, NJ_C_FORM, "fmScroll", D_INT, 0);
    rput(vm, self, NJ_C_FORM, "fmItemListener", D_ISL, NULL);
    rput(vm, self, NJ_C_FORM, "fmBuffer", D_IMAGE, NULL);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(form_init_items)
{
    nj_ref self = NJ_THIS(args);
    nj_ref items = NJ_ARG_REF(args, 1);
    nj_u4 i;

    if (form_init(vm, th, args, ret) != NJ_OK) {
        return NJ_ERR;
    }
    if (!items) {
        return nj_throw(vm, "java/lang/NullPointerException", "items is null");
    }
    for (i = 0u; i < items->length; i++) {
        nj_ref it = nj_array_get_ref(items, i);
        if (!it) {
            return nj_throw(vm, "java/lang/NullPointerException",
                            "item is null");
        }
        if (form_add_item(vm, self, it, (nj_s4)i) != NJ_OK) {
            return NJ_ERR;
        }
    }
    return NJ_OK;
}

static nj_status form_add_item(nj_vm *vm, nj_ref form, nj_ref item, nj_s4 at)
{
    nj_ref items = rget(vm, form, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, form, NJ_C_FORM, "fmCount", D_INT);
    nj_s4 i;

    if (!item) {
        return nj_throw(vm, "java/lang/NullPointerException", "item is null");
    }
    if (at < 0 || at > n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    if (!items || (nj_u4)n >= items->length) {
        nj_u4 cap = items ? items->length * 2u : 8u;
        nj_ref ni;
        while (cap < (nj_u4)n + 1u) {
            cap *= 2u;
        }
        ni = nj_object_array_new(vm, NJ_C_ITEM, cap);
        if (!ni) {
            return nj_throw_oom(vm);
        }
        for (i = 0; i < n && items && (nj_u4)i < items->length; i++) {
            nj_array_set_ref(ni, (nj_u4)i, nj_array_get_ref(items, (nj_u4)i));
        }
        rput(vm, form, NJ_C_FORM, "fmItems", D_ITEMARR, ni);
        items = ni;
    }
    for (i = n; i > at; i--) {
        nj_array_set_ref(items, (nj_u4)i, nj_array_get_ref(items, (nj_u4)(i - 1)));
    }
    nj_array_set_ref(items, (nj_u4)at, item);
    rput(vm, item, NJ_C_ITEM, "itOwner", D_FORM, form);
    rput(vm, item, NJ_C_ITEM, "itGraphics", D_GFX,
         rget(vm, form, NJ_C_FORM, "fmBuffer", D_IMAGE)
             ? rget(vm, form, NJ_C_FORM, "fmBuffer", D_IMAGE) : NULL);
    fput(vm, form, NJ_C_FORM, "fmCount", D_INT, n + 1);
    return NJ_OK;
}

NJFN(form_append_str)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    nj_ref item;
    nj_status st;
    nj_value a[3];

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    item = nj_object_new(vm, NJ_C_STRINGITEM);
    if (!item) {
        return new_failed(vm);
    }
    a[0].r = NULL;      /* label */
    a[1].r = s;         /* text  */
    a[2].i = 0;         /* PLAIN */
    st = nj_call_special(vm, item, NJ_C_STRINGITEM, "<init>",
                         "(Ljava/lang/String;Ljava/lang/String;I)V", a, NULL);
    if (st != NJ_OK) {
        return st;
    }
    st = form_add_item(vm, self, item, fget(vm, self, NJ_C_FORM, "fmCount", D_INT));
    if (st != NJ_OK) {
        return st;
    }
    ret->i = fget(vm, self, NJ_C_FORM, "fmCount", D_INT) - 1;
    return NJ_OK;
}

NJFN(form_append_img)
{
    nj_ref self = NJ_THIS(args);
    nj_ref img = NJ_ARG_REF(args, 0);
    nj_ref item;
    nj_status st;
    nj_value a[4];

    if (!img) {
        return nj_throw(vm, "java/lang/NullPointerException", "image is null");
    }
    item = nj_object_new(vm, NJ_C_IMAGEITEM);
    if (!item) {
        return new_failed(vm);
    }
    a[0].r = NULL;                      /* label  */
    a[1].r = img;                       /* image  */
    a[2].i = 0;                         /* layout */
    a[3].r = nj_string_new(vm, "");     /* alt    */
    st = nj_call_special(vm, item, NJ_C_IMAGEITEM, "<init>",
                         "(Ljava/lang/String;L" NJ_C_IMAGE ";ILjava/lang/String;)V",
                         a, NULL);
    if (st != NJ_OK) {
        return st;
    }
    st = form_add_item(vm, self, item, fget(vm, self, NJ_C_FORM, "fmCount", D_INT));
    if (st != NJ_OK) {
        return st;
    }
    ret->i = fget(vm, self, NJ_C_FORM, "fmCount", D_INT) - 1;
    return NJ_OK;
}

NJFN(form_append_item)
{
    nj_ref self = NJ_THIS(args);
    nj_status st = form_add_item(vm, self, NJ_ARG_REF(args, 0),
                                 fget(vm, self, NJ_C_FORM, "fmCount", D_INT));
    if (st != NJ_OK) {
        return st;
    }
    ret->i = fget(vm, self, NJ_C_FORM, "fmCount", D_INT) - 1;
    return NJ_OK;
}

NJFN(form_insert_str)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref s = NJ_ARG_REF(args, 1);
    nj_ref item;
    nj_status st;
    nj_value a[3];

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    item = nj_object_new(vm, NJ_C_STRINGITEM);
    if (!item) {
        return nj_throw_oom(vm);
    }
    a[0].r = NULL;
    a[1].r = s;
    a[2].i = 0;
    st = nj_call_special(vm, item, NJ_C_STRINGITEM, "<init>",
                         "(Ljava/lang/String;Ljava/lang/String;I)V", a, NULL);
    if (st != NJ_OK) {
        return st;
    }
    return form_add_item(vm, self, item, at);
}

NJFN(form_insert_img)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref img = NJ_ARG_REF(args, 1);
    nj_ref item;
    nj_status st;
    nj_value a[4];

    if (!img) {
        return nj_throw(vm, "java/lang/NullPointerException", "image is null");
    }
    item = nj_object_new(vm, NJ_C_IMAGEITEM);
    if (!item) {
        return new_failed(vm);
    }
    a[0].r = NULL;                      /* label  */
    a[1].r = img;                       /* image  */
    a[2].i = 0;                         /* layout */
    a[3].r = nj_string_new(vm, "");     /* alt    */
    st = nj_call_special(vm, item, NJ_C_IMAGEITEM, "<init>",
                         "(Ljava/lang/String;L" NJ_C_IMAGE ";ILjava/lang/String;)V",
                         a, NULL);
    if (st != NJ_OK) {
        return st;
    }
    return form_add_item(vm, self, item, at);
}

NJFN(form_insert_item)
{
    return form_add_item(vm, NJ_THIS(args), NJ_ARG_REF(args, 1),
                         NJ_ARG_INT(args, 0));
}

NJFN(form_delete)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref items = rget(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, self, NJ_C_FORM, "fmCount", D_INT);
    nj_s4 i;

    if (at < 0 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    if (items) {
        for (i = at; i < n - 1; i++) {
            nj_array_set_ref(items, (nj_u4)i,
                             nj_array_get_ref(items, (nj_u4)(i + 1)));
        }
        nj_array_set_ref(items, (nj_u4)(n - 1), NULL);
    }
    fput(vm, self, NJ_C_FORM, "fmCount", D_INT, n - 1);
    if (fget(vm, self, NJ_C_FORM, "fmIndex", D_INT) >= n - 1) {
        fput(vm, self, NJ_C_FORM, "fmIndex", D_INT, n - 2);
    }
    return NJ_OK;
}

NJFN(form_deleteAll)
{
    nj_ref self = NJ_THIS(args);
    nj_ref items = rget(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, self, NJ_C_FORM, "fmCount", D_INT);
    nj_s4 i;

    if (items) {
        for (i = 0; i < n && (nj_u4)i < items->length; i++) {
            nj_array_set_ref(items, (nj_u4)i, NULL);
        }
    }
    fput(vm, self, NJ_C_FORM, "fmCount", D_INT, 0);
    fput(vm, self, NJ_C_FORM, "fmIndex", D_INT, 0);
    fput(vm, self, NJ_C_FORM, "fmScroll", D_INT, 0);
    return NJ_OK;
}

NJFN(form_size)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_FORM, "fmCount", D_INT);
    return NJ_OK;
}

NJFN(form_get)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref items = rget(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, self, NJ_C_FORM, "fmCount", D_INT);

    if (at < 0 || at >= n || !items || (nj_u4)at >= items->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    ret->r = nj_array_get_ref(items, (nj_u4)at);
    return NJ_OK;
}

NJFN(form_set)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref item = NJ_ARG_REF(args, 1);
    nj_ref items = rget(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, self, NJ_C_FORM, "fmCount", D_INT);

    if (!item) {
        return nj_throw(vm, "java/lang/NullPointerException", "item is null");
    }
    if (at < 0 || at >= n || !items || (nj_u4)at >= items->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    nj_array_set_ref(items, (nj_u4)at, item);
    rput(vm, item, NJ_C_ITEM, "itOwner", D_FORM, self);
    return NJ_OK;
}

NJFN(form_setItemStateListener)
{
    rput(vm, NJ_THIS(args), NJ_C_FORM, "fmItemListener", D_ISL,
         NJ_ARG_REF(args, 0));
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* List                                                                */
/* ------------------------------------------------------------------ */
/*
 * A List keeps StringItem objects in the Item[] it inherits from Form, so the
 * inherited layout machinery works unchanged; the parallel String/Image arrays
 * are views rebuilt after every mutation.  list_wrap() builds one element.
 */
static void list_sync(nj_vm *vm, nj_ref self);

static nj_ref list_wrap(nj_vm *vm, nj_ref s, nj_ref img)
{
    nj_ref item = nj_object_new(vm, NJ_C_STRINGITEM);
    nj_value a[3];

    if (!item) {
        return NULL;   /* the pending exception names the class */
    }
    a[0].r = NULL;
    a[1].r = s;
    a[2].i = 0;
    if (nj_call_special(vm, item, NJ_C_STRINGITEM, "<init>",
                        "(Ljava/lang/String;Ljava/lang/String;I)V", a,
                        NULL) != NJ_OK) {
        return NULL;
    }
    if (img) {
        rput(vm, item, NJ_C_ITEM, "itImage", D_IMAGE, img);
    }
    return item;
}

NJFN(list_init)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 type = NJ_ARG_INT(args, 1);

    d_init_on(vm, self);
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_TITLE, D_STR, NJ_ARG_REF(args, 0));
    rput(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR, NULL);
    fput(vm, self, NJ_C_FORM, "fmCount", D_INT, 0);
    fput(vm, self, NJ_C_FORM, "fmIndex", D_INT, 0);
    fput(vm, self, NJ_C_FORM, "fmScroll", D_INT, 0);
    rput(vm, self, NJ_C_FORM, "fmItemListener", D_ISL, NULL);
    rput(vm, self, NJ_C_FORM, "fmBuffer", D_IMAGE, NULL);
    if (type < NJ_CHOICE_EXCLUSIVE || type > NJ_CHOICE_IMPLICIT) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "list type must be EXCLUSIVE, MULTIPLE or IMPLICIT");
    }
    fput(vm, self, NJ_C_LIST, "lsType", D_INT, type);
    rput(vm, self, NJ_C_LIST, "lsStrings", D_STRARR, NULL);
    rput(vm, self, NJ_C_LIST, "lsImages", D_IMGARR, NULL);
    fput(vm, self, NJ_C_LIST, "lsCount", D_INT, 0);
    fput(vm, self, NJ_C_LIST, "lsIndex", D_INT, 0);
    fput(vm, self, NJ_C_LIST, "lsFit", D_INT, 0);
    rput(vm, self, NJ_C_LIST, "lsFont", D_FONT, NULL);
    if (type == NJ_CHOICE_IMPLICIT) {
        rput(vm, self, NJ_C_LIST, "lsSelect", D_CMD,
             rgets(vm, NJ_C_LIST, "SELECT_COMMAND", D_CMD));
    }
    return NJ_OK;
}

NJFN(list_init_arrays)
{
    nj_ref self = NJ_THIS(args);
    nj_ref strs = NJ_ARG_REF(args, 2);
    nj_ref imgs = NJ_ARG_REF(args, 3);
    nj_u4 i;

    if (list_init(vm, th, args, ret) != NJ_OK) {
        return NJ_ERR;
    }
    /* imageElements may be null; only stringElements is required. */
    if (!strs) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "strings must not be null");
    }
    if (imgs && strs->length != imgs->length) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "strings and images differ in length");
    }
    for (i = 0u; i < strs->length; i++) {
        nj_ref s = nj_array_get_ref(strs, i);
        nj_ref it;
        if (!s) {
            return nj_throw(vm, "java/lang/NullPointerException",
                            "list element is null");
        }
        it = list_wrap(vm, s, imgs ? nj_array_get_ref(imgs, i) : NULL);
        if (!it) {
            return vm->exception ? NJ_ERR : nj_throw_oom(vm);
        }
        if (form_add_item(vm, self, it, (nj_s4)i) != NJ_OK) {
            return NJ_ERR;
        }
    }
    rput(vm, self, NJ_C_LIST, "lsStrings", D_STRARR, strs);
    rput(vm, self, NJ_C_LIST, "lsImages", D_IMGARR, imgs);
    fput(vm, self, NJ_C_LIST, "lsCount", D_INT, (nj_s4)strs->length);
    fput(vm, self, NJ_C_LIST, "lsIndex", D_INT, 0);
    return NJ_OK;
}

NJFN(list_getType)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_LIST, "lsType", D_INT);
    return NJ_OK;
}

/* Append or insert one element, keeping both representations in step. */
static nj_status list_add(nj_vm *vm, nj_ref self, nj_ref s, nj_ref img,
                          nj_s4 at)
{
    nj_ref item;

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    item = list_wrap(vm, s, img);
    if (!item) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    return form_add_item(vm, self, item, at);
}

/* List.append(String) returns the index of the new element (MIDP 2.0). */
NJFN(list_append_str)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);
    nj_status st = list_add(vm, self, NJ_ARG_REF(args, 0), NULL, at);
    if (st != NJ_OK) {
        return st;
    }
    list_sync(vm, self);
    ret->i = fget(vm, self, NJ_C_LIST, "lsCount", D_INT) - 1;
    return NJ_OK;
}

NJFN(list_append_img)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);
    nj_status st = list_add(vm, self, NJ_ARG_REF(args, 0), NJ_ARG_REF(args, 1),
                            at);
    if (st != NJ_OK) {
        return st;
    }
    list_sync(vm, self);
    ret->i = fget(vm, self, NJ_C_LIST, "lsCount", D_INT) - 1;
    return NJ_OK;
}

NJFN(list_insert_str)
{
    nj_ref self = NJ_THIS(args);
    nj_status st = list_add(vm, self, NJ_ARG_REF(args, 1), NULL,
                            NJ_ARG_INT(args, 0));
    if (st != NJ_OK) {
        return st;
    }
    list_sync(vm, self);
    return NJ_OK;
}

NJFN(list_insert_img)
{
    nj_ref self = NJ_THIS(args);
    nj_status st = list_add(vm, self, NJ_ARG_REF(args, 1), NJ_ARG_REF(args, 2),
                            NJ_ARG_INT(args, 0));
    if (st != NJ_OK) {
        return st;
    }
    list_sync(vm, self);
    return NJ_OK;
}

/*
 * List keeps its Item[] (inherited from Form) as the source of truth; the
 * parallel String/Image arrays are views rebuilt after every mutation so the
 * native renderer can walk either representation.
 */
static void list_sync(nj_vm *vm, nj_ref self)
{
    nj_ref items = rget(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, self, NJ_C_FORM, "fmCount", D_INT);
    nj_ref strs;
    nj_ref imgs;
    nj_s4 i;

    if (!items) {
        return;
    }
    strs = nj_object_array_new(vm, "java/lang/String", (nj_u4)n);
    imgs = nj_object_array_new(vm, NJ_C_IMAGE, (nj_u4)n);
    if (!strs || !imgs) {
        return;
    }
    for (i = 0; i < n && (nj_u4)i < items->length; i++) {
        nj_ref it = nj_array_get_ref(items, (nj_u4)i);
        nj_ref s = NULL;
        nj_ref im = NULL;
        if (it) {
            s = rget(vm, it, NJ_C_STRINGITEM, "siText", D_STR);
            im = rget(vm, it, NJ_C_ITEM, "itImage", D_IMAGE);
        }
        nj_array_set_ref(strs, (nj_u4)i, s);
        nj_array_set_ref(imgs, (nj_u4)i, im);
    }
    rput(vm, self, NJ_C_LIST, "lsStrings", D_STRARR, strs);
    rput(vm, self, NJ_C_LIST, "lsImages", D_IMGARR, imgs);
    fput(vm, self, NJ_C_LIST, "lsCount", D_INT, n);
}

NJFN(list_delete)
{
    nj_status st = form_delete(vm, th, args, ret);
    if (st != NJ_OK) {
        return st;
    }
    list_sync(vm, NJ_THIS(args));
    return NJ_OK;
}

NJFN(list_deleteAll)
{
    nj_status st = form_deleteAll(vm, th, args, ret);
    if (st != NJ_OK) {
        return st;
    }
    list_sync(vm, NJ_THIS(args));
    fput(vm, NJ_THIS(args), NJ_C_LIST, "lsIndex", D_INT, 0);
    return NJ_OK;
}

NJFN(list_size)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_LIST, "lsCount", D_INT);
    return NJ_OK;
}

/*
 * List keeps its elements as StringItems in the Screen item array, and
 * list_sync() maintains lsStrings/lsImages as views of those.  These four
 * accessors therefore work on the List's own arrays: forwarding to the
 * ChoiceGroup ones would look up ChoiceGroup's fields on a List object, which
 * is a different class with a different layout.
 */
NJFN(list_getString)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref strs = rget(vm, self, NJ_C_LIST, "lsStrings", D_STRARR);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);

    if (at < 0 || at >= n || !strs || (nj_u4)at >= strs->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    ret->r = nj_array_get_ref(strs, (nj_u4)at);
    return NJ_OK;
}

NJFN(list_setString)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref str = NJ_ARG_REF(args, 1);
    nj_ref items = rget(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);
    nj_ref it;

    if (!str) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    if (at < 0 || at >= n || !items || (nj_u4)at >= items->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    it = nj_array_get_ref(items, (nj_u4)at);
    if (it) {
        rput(vm, it, NJ_C_STRINGITEM, "siText", D_STR, str);
    }
    list_sync(vm, self);
    return NJ_OK;
}

NJFN(list_getImage)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref imgs = rget(vm, self, NJ_C_LIST, "lsImages", D_IMGARR);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);

    if (at < 0 || at >= n || !imgs || (nj_u4)at >= imgs->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    ret->r = nj_array_get_ref(imgs, (nj_u4)at);
    return NJ_OK;
}

NJFN(list_setImage)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref img = NJ_ARG_REF(args, 1);
    nj_ref items = rget(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);
    nj_ref it;

    if (at < 0 || at >= n || !items || (nj_u4)at >= items->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    it = nj_array_get_ref(items, (nj_u4)at);
    if (it) {
        rput(vm, it, NJ_C_ITEM, "itImage", D_IMAGE, img);
    }
    list_sync(vm, self);
    return NJ_OK;
}

NJFN(list_getSelectedIndex)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_LIST, "lsIndex", D_INT);
    return NJ_OK;
}

NJFN(list_setSelectedIndex)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);

    if (at < 0 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    fput(vm, self, NJ_C_LIST, "lsIndex", D_INT, at);
    return NJ_OK;
}

NJFN(list_isSelected)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);

    if (at < 0 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    /* List items carry no per-element flag of their own; the cursor is the
     * selection (MIDP keeps this consistent for all three list types). */
    ret->i = (at == fget(vm, self, NJ_C_LIST, "lsIndex", D_INT)) ? 1 : 0;
    return NJ_OK;
}

/* List.setSelectedFlags(boolean[]) is void in MIDP; a List has one cursor. */
NJFN(list_setSelectedFlags)
{
    nj_ref self = NJ_THIS(args);
    nj_ref flags = NJ_ARG_REF(args, 0);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);
    nj_s4 i;

    if (!flags) {
        return nj_throw(vm, "java/lang/NullPointerException", "flags is null");
    }
    for (i = 0; i < n && (nj_u4)i < flags->length; i++) {
        if (flags->u.bytes[i]) {
            fput(vm, self, NJ_C_LIST, "lsIndex", D_INT, i);
            return NJ_OK;
        }
    }
    return NJ_OK;
}

/* setSelectedIndex(int index, boolean selected): a List cursor cannot be
 * deselected, so `false` on the current row is a legal no-op. */
NJFN(list_setSelectedIndex2)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_s4 on = NJ_ARG_INT(args, 1);

    if (!on) {
        return NJ_OK;
    }
    if (at < 0 || at >= fget(vm, self, NJ_C_LIST, "lsCount", D_INT)) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    fput(vm, self, NJ_C_LIST, "lsIndex", D_INT, at);
    return NJ_OK;
}

/* set(int index, String text, Image image) */
NJFN(list_set)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref str = NJ_ARG_REF(args, 1);
    nj_ref img = NJ_ARG_REF(args, 2);
    nj_ref items = rget(vm, self, NJ_C_FORM, "fmItems", D_ITEMARR);
    nj_ref it;

    if (!str) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    if (at < 0 || at >= fget(vm, self, NJ_C_LIST, "lsCount", D_INT) ||
        !items || (nj_u4)at >= items->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    it = nj_array_get_ref(items, (nj_u4)at);
    if (it) {
        rput(vm, it, NJ_C_STRINGITEM, "siText", D_STR, str);
        rput(vm, it, NJ_C_ITEM, "itImage", D_IMAGE, img);
    }
    list_sync(vm, self);
    return NJ_OK;
}

/* setSelectCommand(Command): only an IMPLICIT List has a select action. */
NJFN(list_setSelectCommand)
{
    nj_ref self = NJ_THIS(args);
    nj_ref c = NJ_ARG_REF(args, 0);

    if (!c) {
        return nj_throw(vm, "java/lang/NullPointerException", "command is null");
    }
    if (fget(vm, self, NJ_C_LIST, "lsType", D_INT) != NJ_CHOICE_IMPLICIT) {
        return nj_throw(vm, "java/lang/IllegalStateException",
                        "only an IMPLICIT List has a select command");
    }
    /*
     * The type is NOT checked.  JSR 118 says the select command should be of
     * type ITEM, but a real phone accepted 贪吃蛇经典版_4515's Command of type
     * OK here, and refusing it killed the MIDlet in its constructor - three
     * frames and a dead run, which is a certain failure, against a soft key
     * that shows a slightly odd label, which is cosmetic.  When those are the
     * two outcomes, take the cosmetic one.
     */
    rput(vm, self, NJ_C_LIST, "lsSelect", D_CMD, c);
    return NJ_OK;
}

NJFN(list_getSelectedFlags)
{
    nj_ref self = NJ_THIS(args);
    nj_ref flags = NJ_ARG_REF(args, 0);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);
    nj_s4 i, count = 0;

    if (!flags) {
        return nj_throw(vm, "java/lang/NullPointerException", "flags is null");
    }
    for (i = 0; i < n && (nj_u4)i < flags->length; i++) {
        int on = (i == fget(vm, self, NJ_C_LIST, "lsIndex", D_INT)) ? 1 : 0;
        flags->u.bytes[i] = (nj_u1)on;
        count += on;
    }
    ret->i = count;
    return NJ_OK;
}

NJFN(list_setFitPolicy)
{
    fput(vm, NJ_THIS(args), NJ_C_LIST, "lsFit", D_INT,
         NJ_ARG_INT(args, 0) ? 1 : 0);
    return NJ_OK;
}

NJFN(list_getFitPolicy)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_LIST, "lsFit", D_INT);
    return NJ_OK;
}

NJFN(list_setFont)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_ref f = NJ_ARG_REF(args, 1);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);

    if (!f) {
        return nj_throw(vm, "java/lang/NullPointerException", "font is null");
    }
    if (at < -1 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    rput(vm, self, NJ_C_LIST, "lsFont", D_FONT, f);
    return NJ_OK;
}

NJFN(list_getFont)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 at = NJ_ARG_INT(args, 0);
    nj_s4 n = fget(vm, self, NJ_C_LIST, "lsCount", D_INT);

    if (at < -1 || at >= n) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", NULL);
    }
    ret->r = rget(vm, self, NJ_C_LIST, "lsFont", D_FONT);
    return NJ_OK;
}

NJFN(list_getSelectCommand)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_LIST, "lsSelect", D_CMD);
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* TextBox                                                             */
/* ------------------------------------------------------------------ */
NJFN(tb_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref title = NJ_ARG_REF(args, 0);
    nj_ref text = NJ_ARG_REF(args, 1);
    nj_s4 max = NJ_ARG_INT(args, 2);
    nj_s4 constraints = NJ_ARG_INT(args, 3);
    nj_ref chars;

    (void)d_init(vm, th, args, ret);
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
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_TITLE, D_STR, title);
    rput(vm, self, NJ_C_TEXTBOX, "tbText", D_STR, text);
    rput(vm, self, NJ_C_TEXTBOX, "tbChars", D_CHARR, chars);
    fput(vm, self, NJ_C_TEXTBOX, "tbMax", D_INT, max);
    fput(vm, self, NJ_C_TEXTBOX, "tbConstraints", D_INT, constraints);
    fput(vm, self, NJ_C_TEXTBOX, "tbCursor", D_INT, (nj_s4)nj_string_len(text));
    fput(vm, self, NJ_C_TEXTBOX, "tbSelChar", D_INT, 0);
    fput(vm, self, NJ_C_TEXTBOX, "tbInputMode", D_INT, -1);
    rput(vm, self, NJ_C_TEXTBOX, "tbInputModeName", D_STR, NULL);
    rput(vm, self, NJ_C_TEXTBOX, "tbBuffer", D_IMAGE, NULL);
    return vm->exception ? NJ_ERR : NJ_OK;
}

static nj_status tb_sync(nj_vm *vm, nj_ref self, const nj_u2 *s, int n)
{
    nj_ref chars = rget(vm, self, NJ_C_TEXTBOX, "tbChars", D_CHARR);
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
    rput(vm, self, NJ_C_TEXTBOX, "tbText", D_STR, str);
    return NJ_OK;
}

/* Resolve focus on every event: a native editor never retains a Java object. */
static nj_ref text_focus(nj_vm *vm, int *box)
{
    nj_ref d = nj_midp_current(vm);
    *box = 0;
    if (isa(vm, d, NJ_C_TEXTBOX)) { *box = 1; return d; }
    if (isa(vm, d, NJ_C_FORM)) {
        nj_ref items = rget(vm, d, NJ_C_FORM, "fmItems", D_ITEMARR);
        nj_s4 at = fget(vm, d, NJ_C_FORM, "fmIndex", D_INT);
        if (items && at >= 0 && (nj_u4)at < items->length) {
            nj_ref it = nj_array_get_ref(items, (nj_u4)at);
            if (isa(vm, it, NJ_C_TEXTFIELD)) { return it; }
        }
    }
    return NULL;
}

void nj_midp_text_input_sync(nj_vm *vm)
{
    int box;
    nj_ref it, disp, str;
    const char *cls;
    nj_text_input_state state;
    if (!vm || !vm->port || !vm->port->text_input) { return; }
    memset(&state, 0, sizeof(state));
    disp = nj_midp_display(vm);
    if (!disp) { return; }
    it = text_focus(vm, &box);
    cls = box ? NJ_C_TEXTBOX : NJ_C_TEXTFIELD;
    if (it) {
        state.constraints = (nj_u4)fget(vm, it, cls,
                                 box ? "tbConstraints" : "tfConstraints", D_INT);
        state.max_length = fget(vm, it, cls, box ? "tbMax" : "tfMax", D_INT);
        if (state.constraints & 0x20000u) { it = NULL; }
    }
    state.session = (nj_u4)fget(vm, disp, NJ_C_DISPLAY, "dpImeSession", D_INT);
    if (it != rget(vm, disp, NJ_C_DISPLAY, "dpImeFocus", D_ITEM) ||
        state.constraints != (nj_u4)fget(vm, disp, NJ_C_DISPLAY, "dpImeConstraints", D_INT) ||
        state.max_length != fget(vm, disp, NJ_C_DISPLAY, "dpImeMax", D_INT)) {
        if (++state.session == 0u) { ++state.session; }
        rput(vm, disp, NJ_C_DISPLAY, "dpImeFocus", D_ITEM, it);
        fput(vm, disp, NJ_C_DISPLAY, "dpImeSession", D_INT, (nj_s4)state.session);
        fput(vm, disp, NJ_C_DISPLAY, "dpImeSequence", D_INT, 0);
        fput(vm, disp, NJ_C_DISPLAY, "dpImeConstraints", D_INT, (nj_s4)state.constraints);
        fput(vm, disp, NJ_C_DISPLAY, "dpImeMax", D_INT, state.max_length);
    }
    state.active = it != NULL;
    state.multiline = box;
    state.sequence = (nj_u4)fget(vm, disp, NJ_C_DISPLAY, "dpImeSequence", D_INT);
    str = it ? rget(vm, it, cls, box ? "tbText" : "tfText", D_STR) : NULL;
    state.length = str ? (int)nj_string_len(str) : 0;
    state.text = str ? nj_string_chars(str) : NULL;
    state.cursor = it ? fget(vm, it, cls, box ? "tbCursor" : "tfCursor", D_INT) : 0;
    vm->port->text_input(vm->port->ud, &state);
}

static int text_high(nj_u2 c) { return c >= 0xD800u && c <= 0xDBFFu; }
static int text_low(nj_u2 c) { return c >= 0xDC00u && c <= 0xDFFFu; }

/* Strict standard UTF-8, unlike the modified UTF-8 used by Java class files.
 * Reject the entire commit if malformed; never expose a partial composition. */
static int text_decode(const char *s, nj_u2 *out)
{
    const unsigned char *p = (const unsigned char *)s;
    int n = 0, bytes = 0;
    if (!s) { return -1; }
    while (*p) {
        nj_u4 cp, min;
        int more, k;
        unsigned char c = *p++;
        if (++bytes >= NJ_TEXT_INPUT_BYTES) { return -1; }
        if (c < 0x80u) { cp = c; min = 0; more = 0; }
        else if (c >= 0xC2u && c <= 0xDFu) { cp = c & 31u; min = 0x80u; more = 1; }
        else if (c >= 0xE0u && c <= 0xEFu) { cp = c & 15u; min = 0x800u; more = 2; }
        else if (c >= 0xF0u && c <= 0xF4u) { cp = c & 7u; min = 0x10000u; more = 3; }
        else { return -1; }
        for (k = 0; k < more; k++) {
            if ((*p & 0xC0u) != 0x80u || ++bytes >= NJ_TEXT_INPUT_BYTES) { return -1; }
            cp = (cp << 6) | (*p++ & 63u);
        }
        if (cp < min || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) { return -1; }
        if (cp < 32u && cp != '\n') { return -1; }
        if (cp <= 0xFFFFu) { out[n++] = (nj_u2)cp; }
        else {
            cp -= 0x10000u;
            out[n++] = (nj_u2)(0xD800u | (cp >> 10));
            out[n++] = (nj_u2)(0xDC00u | (cp & 1023u));
        }
    }
    return n;
}

/*
 * Key-editor commands, private to this file (the port's nj_text_edit codes
 * stay 1-6).  They mirror what the reference runtime's TextBox/TextField
 * editor does when FIRE/'*' is pressed: the character under the caret is
 * replaced or removed, and a character at the end of the text is appended.
 */
#define TEXT_EDIT_REPLACE_ONE 101  /* replace the caret character, else append */
#define TEXT_EDIT_DELETE_AT   102  /* remove the caret character */

static int text_change(nj_vm *vm, const nj_u2 *insert, int count, int edit)
{
    int box, len, at, begin, end, newlen;
    nj_ref it, str;
    const char *cls, *cursor;
    nj_s4 constraints, max;
    const nj_u2 *old;
    nj_u2 *buf;
    nj_status st;
    nj_u4 mark;
    if (!vm) { return 0; }
    it = text_focus(vm, &box);
    if (!it) { return 0; }
    cls = box ? NJ_C_TEXTBOX : NJ_C_TEXTFIELD;
    cursor = box ? "tbCursor" : "tfCursor";
    constraints = fget(vm, it, cls, box ? "tbConstraints" : "tfConstraints", D_INT);
    if (constraints & 0x20000) { return 0; }
    str = rget(vm, it, cls, box ? "tbText" : "tfText", D_STR);
    len = str ? (int)nj_string_len(str) : 0;
    old = str ? nj_string_chars(str) : NULL;
    at = fget(vm, it, cls, cursor, D_INT);
    if (at < 0) { at = 0; }
    if (at > len) { at = len; }
    if (at > 0 && at < len && text_high(old[at-1]) && text_low(old[at])) { at--; }
    begin = end = at;
    switch (edit) {
    case NJ_TEXT_LEFT:
    case NJ_TEXT_BACKSPACE:
        if (begin > 0) {
            begin--;
            if (begin > 0 && text_low(old[begin]) && text_high(old[begin-1])) { begin--; }
        }
        at = begin;
        break;
    case NJ_TEXT_RIGHT:
    case NJ_TEXT_DELETE:
        if (end < len) {
            end++;
            if (end < len && text_high(old[end-1]) && text_low(old[end])) { end++; }
        }
        if (edit == NJ_TEXT_RIGHT) { at = end; }
        break;
    case NJ_TEXT_HOME: at = 0; break;
    case NJ_TEXT_END: at = len; break;
    case TEXT_EDIT_REPLACE_ONE:   /* FIRE / NUM5 / '#' */
    case TEXT_EDIT_DELETE_AT:     /* '*' */
        begin = end = at;
        if (end < len) { end++; }
        break;
    case -1: begin = 0; end = len; break; /* complete native editor replacement */
    case 0: break;
    default: return 0;
    }
    if (edit > 0 && edit != NJ_TEXT_BACKSPACE && edit != NJ_TEXT_DELETE
        && edit != TEXT_EDIT_REPLACE_ONE && edit != TEXT_EDIT_DELETE_AT) {
        fput(vm, it, cls, cursor, D_INT, at);
        nj_midp_repaint(vm);
        return 1;
    }
    max = fget(vm, it, cls, box ? "tbMax" : "tfMax", D_INT);
    if (count > max - (len - (end - begin))) { return 0; }
    newlen = len - (end - begin) + count;
    if (newlen == len && !count && begin == end) { return 1; }
    buf = (nj_u2 *)nj_host_alloc(vm, (nj_size)(newlen + 1) * sizeof(nj_u2));
    if (!buf) { (void)nj_throw_oom(vm); return 0; }
    if (begin) { memcpy(buf, old, (nj_size)begin * sizeof(nj_u2)); }
    if (count) { memcpy(buf + begin, insert, (nj_size)count * sizeof(nj_u2)); }
    if (len > end) { memcpy(buf + begin + count, old + end, (nj_size)(len-end) * sizeof(nj_u2)); }
    if (!tf_allowed(constraints, buf, newlen)) { nj_host_free(vm, buf); return 0; }
    if ((constraints & 0xFFFF) == 5) {
        int i, dots = 0;
        for (i = 0; i < newlen; i++) {
            if ((buf[i] == '-' && i != 0) || (buf[i] == '.' && ++dots > 1)) {
                nj_host_free(vm, buf); return 0;
            }
        }
    }
    mark = nj_root_mark(vm);
    nj_root(vm, it);
    st = box ? tb_sync(vm, it, buf, newlen) : tf_sync(vm, it, buf, newlen);
    nj_host_free(vm, buf);
    if (st == NJ_OK) {
        if (edit == TEXT_EDIT_DELETE_AT) {
            fput(vm, it, cls, cursor, D_INT, at > 0 ? at - 1 : 0);
        } else {
            fput(vm, it, cls, cursor, D_INT, begin + count);
        }
        if (!box) { item_state_changed(vm, it); }
        nj_midp_repaint(vm);
    }
    nj_root_release(vm, mark);
    return st == NJ_OK;
}

/*
 * The reference runtime's key-driven editor (FreeJ2ME-Plus TextBox.java
 * screenKeyPressed / TextField.java keyPressed) is the behaviour the corpus
 * was written against: UP/DOWN cycle one 8-bit character set, FIRE or NUM5
 * replaces the character under the caret (appending at the end), '*' removes
 * the character under the caret, '#' inserts a space, and LEFT/RIGHT move the
 * caret.  The selection starts at index 0, so three FIRE taps type "aaa" -
 * exactly what 三国杀2．2美化版_1347's "创建用户" TextBox needs before 确定.
 *
 * Only the default input-mode table is used: no key moves charSetIdx in the
 * reference; only setInputMode() does.
 */
static const char text_charset_default[] =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
    "!@#$%~^<.,;?/[]{}>&*()-_+'\"|`\n";

static int text_charset_len(void)
{
    return (int)(sizeof(text_charset_default) - 1u);
}

static int text_sel_char_get(nj_vm *vm, nj_ref it, int box)
{
    const char *cls = box ? NJ_C_TEXTBOX : NJ_C_TEXTFIELD;
    const char *fld = box ? "tbSelChar" : "tfSelChar";
    int n = text_charset_len();
    nj_s4 v = fget(vm, it, cls, fld, D_INT);
    if (v < 0 || v >= n) {
        v = 0;
    }
    return (int)v;
}

static void text_sel_char_put(nj_vm *vm, nj_ref it, int box, int v)
{
    fput(vm, it, box ? NJ_C_TEXTBOX : NJ_C_TEXTFIELD,
         box ? "tbSelChar" : "tfSelChar", D_INT, v);
}

/* After a caret move the reference points the selection at the character the
 * caret now sits on, when that character is in the set. */
static void text_sel_char_sync(nj_vm *vm, nj_ref it, int box,
                               const nj_u2 *s, int len, int at)
{
    int i, n = text_charset_len();
    if (!s || at < 0 || at >= len) {
        return;
    }
    for (i = 0; i < n; i++) {
        if ((nj_u2)(unsigned char)text_charset_default[i] == s[at]) {
            text_sel_char_put(vm, it, box, i);
            return;
        }
    }
}

/*
 * Try a key against the focused text editor.  Returns 1 when the editor owned
 * it; 0 lets the key reach the command/soft-key handling exactly as before.
 */
static int text_editor_key(nj_vm *vm, nj_ref d, int action)
{
    int box = 0, at, len, sel, moved = 0;
    nj_ref it, str;
    const char *cls, *cursor;
    const nj_u2 *s;
    nj_s4 constraints;
    nj_u2 ch;

    if (!vm || !d) {
        return 0;
    }
    if (!isa(vm, d, NJ_C_TEXTBOX) && !isa(vm, d, NJ_C_FORM)) {
        return 0;
    }
    it = text_focus(vm, &box);
    if (!it) {
        return 0;
    }
    cls = box ? NJ_C_TEXTBOX : NJ_C_TEXTFIELD;
    constraints = fget(vm, it, cls,
                       box ? "tbConstraints" : "tfConstraints", D_INT);
    if ((constraints & 0x20000) != 0) {
        return 0;   /* UNEDITABLE: the keys belong to the Commands */
    }
    cursor = box ? "tbCursor" : "tfCursor";
    str = rget(vm, it, cls, box ? "tbText" : "tfText", D_STR);
    len = str ? (int)nj_string_len(str) : 0;
    s = str ? nj_string_chars(str) : NULL;
    at = fget(vm, it, cls, cursor, D_INT);
    if (at < 0) { at = 0; }
    if (at > len) { at = len; }
    sel = text_sel_char_get(vm, it, box);

    switch (action) {
    case NJ_MIDP_KEY_UP:
        sel = (sel + 1) % text_charset_len();
        break;
    case NJ_MIDP_KEY_DOWN:
        sel = (sel - 1 + text_charset_len()) % text_charset_len();
        break;
    case NJ_MIDP_KEY_LEFT:
        if (at <= 0) {
            return 0;   /* reference: no movement, key falls through */
        }
        at--;
        if (at > 0 && text_low(s[at]) && text_high(s[at - 1])) {
            at--;
        }
        fput(vm, it, cls, cursor, D_INT, at);
        text_sel_char_sync(vm, it, box, s, len, at);
        moved = 1;
        break;
    case NJ_MIDP_KEY_RIGHT:
        if (at < len) {
            at++;
            if (at < len && text_high(s[at - 1]) && text_low(s[at])) {
                at++;
            }
            fput(vm, it, cls, cursor, D_INT, at);
            text_sel_char_sync(vm, it, box, s, len, at);
            moved = 1;
        } else if (!box) {
            /* TextField's keyPressed also inserts on RIGHT at the end. */
            ch = (nj_u2)(unsigned char)text_charset_default[sel];
            (void)text_change(vm, &ch, 1, TEXT_EDIT_REPLACE_ONE);
        } else {
            return 0;   /* TextBox: no movement, key falls through */
        }
        break;
    case NJ_MIDP_KEY_FIRE:
    case NJ_MIDP_KEY_NUM5:
        ch = (nj_u2)(unsigned char)text_charset_default[sel];
        (void)text_change(vm, &ch, 1, TEXT_EDIT_REPLACE_ONE);
        break;
    case NJ_MIDP_KEY_STAR:
        (void)text_change(vm, NULL, 0, TEXT_EDIT_DELETE_AT);
        break;
    case NJ_MIDP_KEY_POUND:
        /* Reference: the space is refused only for the exact union constraint
         * NUMERIC|EMAILADDR|PHONENUMBER|DECIMAL (7); every other text
         * constraint accepts one. */
        if (constraints == 7) {
            return 0;
        }
        ch = ' ';
        (void)text_change(vm, &ch, 1, 0);
        break;
    default:
        return 0;
    }
    text_sel_char_put(vm, it, box, sel);
    if (moved && !box) {
        item_state_changed(vm, it);
    }
    nj_midp_repaint(vm);
    return 1;
}

int nj_midp_text(nj_vm *vm, const char *utf8)
{
    nj_u2 chars[NJ_TEXT_INPUT_BYTES];
    int n = text_decode(utf8, chars);
    return n > 0 ? text_change(vm, chars, n, 0) : 0;
}

int nj_midp_text_edit(nj_vm *vm, int edit)
{
    return edit > 0 ? text_change(vm, NULL, 0, edit) : 0;
}

int nj_midp_text_event(nj_vm *vm, const nj_event *event)
{
    nj_ref disp, it;
    int box, i, ok;
    nj_u4 session, sequence;
    if (!vm || !event) { return 0; }
    disp = nj_midp_display(vm);
    it = text_focus(vm, &box);
    if (!disp || !it || it != rget(vm, disp, NJ_C_DISPLAY, "dpImeFocus", D_ITEM)) { return 0; }
    session = (nj_u4)fget(vm, disp, NJ_C_DISPLAY, "dpImeSession", D_INT);
    if (!event->text_session || event->text_session != session) { return 0; }
    if (event->type == NJ_EV_TEXT_INPUT) { return nj_midp_text(vm, event->text); }
    if (event->type == NJ_EV_TEXT_EDIT) { return nj_midp_text_edit(vm, event->key); }
    if (event->type != NJ_EV_TEXT_REPLACE) { return 0; }
    sequence = (nj_u4)fget(vm, disp, NJ_C_DISPLAY, "dpImeSequence", D_INT);
    if (!event->text_sequence || event->text_sequence <= sequence) { return 0; }
    /* Acknowledge rejected input as well, so Android restores the valid value. */
    fput(vm, disp, NJ_C_DISPLAY, "dpImeSequence", D_INT, (nj_s4)event->text_sequence);
    if (event->text_length < 0 || (event->text_length && !event->text_utf16) ||
        event->text_cursor < 0 || event->text_cursor > event->text_length) { return 0; }
    for (i = 0; i < event->text_length; i++) {
        nj_u2 c = event->text_utf16[i];
        if ((c < 32u && c != '\n') || text_low(c)) { return 0; }
        if (text_high(c) && (++i >= event->text_length || !text_low(event->text_utf16[i]))) { return 0; }
    }
    i = event->text_cursor;
    if (i > 0 && i < event->text_length && text_high(event->text_utf16[i-1]) &&
        text_low(event->text_utf16[i])) { return 0; }
    ok = text_change(vm, event->text_utf16, event->text_length, -1);
    /* ItemStateListener may have moved focus: never update the new widget. */
    if (ok && it == text_focus(vm, &box)) {
        fput(vm, it, box ? NJ_C_TEXTBOX : NJ_C_TEXTFIELD,
             box ? "tbCursor" : "tfCursor", D_INT, event->text_cursor);
    }
    return ok;
}

NJFN(tb_getString)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_TEXTBOX, "tbText", D_STR);
    return NJ_OK;
}

NJFN(tb_setString)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    nj_s4 max = fget(vm, self, NJ_C_TEXTBOX, "tbMax", D_INT);

    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException", "text is null");
    }
    if ((nj_s4)nj_string_len(s) > max) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text longer than maxSize");
    }
    if (!tf_allowed(fget(vm, self, NJ_C_TEXTBOX, "tbConstraints", D_INT),
                    nj_string_chars(s), (int)nj_string_len(s))) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text violates the constraints");
    }
    if (tb_sync(vm, self, nj_string_chars(s), (int)nj_string_len(s)) != NJ_OK) {
        return NJ_ERR;
    }
    fput(vm, self, NJ_C_TEXTBOX, "tbCursor", D_INT, (nj_s4)nj_string_len(s));
    return NJ_OK;
}

/* getChars(char[]) returns the number of characters copied (MIDP). */
NJFN(tb_getChars)
{
    nj_ref self = NJ_THIS(args);
    nj_ref dst = NJ_ARG_REF(args, 0);
    nj_ref src = rget(vm, self, NJ_C_TEXTBOX, "tbChars", D_CHARR);
    nj_ref text = rget(vm, self, NJ_C_TEXTBOX, "tbText", D_STR);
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

NJFN(tb_setChars)
{
    nj_ref self = NJ_THIS(args);
    nj_ref src = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);
    nj_s4 max = fget(vm, self, NJ_C_TEXTBOX, "tbMax", D_INT);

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
    if (!tf_allowed(fget(vm, self, NJ_C_TEXTBOX, "tbConstraints", D_INT),
                    (const nj_u2 *)src->u.bytes + off, (int)len)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text violates the constraints");
    }
    if (tb_sync(vm, self, (const nj_u2 *)src->u.bytes + off, (int)len) != NJ_OK) {
        return NJ_ERR;
    }
    fput(vm, self, NJ_C_TEXTBOX, "tbCursor", D_INT, len);
    return NJ_OK;
}

NJFN(tb_size)
{
    nj_ref s = rget(vm, NJ_THIS(args), NJ_C_TEXTBOX, "tbText", D_STR);
    ret->i = s ? (nj_s4)nj_string_len(s) : 0;
    return NJ_OK;
}

NJFN(tb_getMaxSize)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_TEXTBOX, "tbMax", D_INT);
    return NJ_OK;
}

NJFN(tb_setMaxSize)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 max = NJ_ARG_INT(args, 0);
    nj_ref text = rget(vm, self, NJ_C_TEXTBOX, "tbText", D_STR);
    nj_ref chars;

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
    rput(vm, self, NJ_C_TEXTBOX, "tbChars", D_CHARR, chars);
    fput(vm, self, NJ_C_TEXTBOX, "tbMax", D_INT, max);
    ret->i = max;
    return NJ_OK;
}

NJFN(tb_getConstraints)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_TEXTBOX, "tbConstraints", D_INT);
    return NJ_OK;
}

NJFN(tb_setConstraints)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 c = NJ_ARG_INT(args, 0);
    nj_ref text = rget(vm, self, NJ_C_TEXTBOX, "tbText", D_STR);

    if ((c & 0xFFFF) > 5) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "unknown constraints");
    }
    if (text && !tf_allowed(c, nj_string_chars(text),
                            (int)nj_string_len(text))) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "current text violates the new constraints");
    }
    fput(vm, self, NJ_C_TEXTBOX, "tbConstraints", D_INT, c);
    return NJ_OK;
}

NJFN(tb_setInitialInputMode)
{
    nj_ref self = NJ_THIS(args);
    nj_ref s = NJ_ARG_REF(args, 0);
    if (!s) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "input mode is null");
    }
    rput(vm, self, NJ_C_TEXTBOX, "tbInputModeName", D_STR, s);
    return NJ_OK;
}

static nj_status tb_insert_on(nj_vm *vm, nj_ref self, nj_value *args)
{
    nj_ref src = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);
    nj_s4 at = NJ_ARG_INT(args, 3);
    nj_ref text = rget(vm, self, NJ_C_TEXTBOX, "tbText", D_STR);
    const nj_u2 *srcp = (const nj_u2 *)src->u.bytes;
    nj_s4 cur = text ? (nj_s4)nj_string_len(text) : 0;
    nj_s4 max = fget(vm, self, NJ_C_TEXTBOX, "tbMax", D_INT);
    nj_u2 *buf;

    if (!src) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    if (off < 0 || len < 0 || (nj_u4)(off + len) > src->length) {
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", NULL);
    }
    if (at < 0 || at > cur) {
        return nj_throw(vm, "java/lang/StringIndexOutOfBoundsException", NULL);
    }
    if (cur + len > max) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text longer than maxSize");
    }
    if (!tf_allowed(fget(vm, self, NJ_C_TEXTBOX, "tbConstraints", D_INT),
                    (const nj_u2 *)src->u.bytes + off, (int)len)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "text violates the constraints");
    }
    buf = (nj_u2 *)nj_host_alloc(vm, ((nj_size)cur + (nj_size)len + 1u) *
                                     sizeof(nj_u2));
    if (!buf) {
        return nj_throw_oom(vm);
    }
    if (at > 0) {
        memcpy(buf, nj_string_chars(text), (nj_size)at * sizeof(nj_u2));
    }
    memcpy(buf + at, srcp + off, (nj_size)len * sizeof(nj_u2));
    if (cur > at) {
        memcpy(buf + at + len, nj_string_chars(text) + at,
               (nj_size)(cur - at) * sizeof(nj_u2));
    }
    {
        nj_status st = tb_sync(vm, self, buf, (int)(cur + len));
        nj_host_free(vm, buf);
        if (st != NJ_OK) {
            return st;
        }
    }
    fput(vm, self, NJ_C_TEXTBOX, "tbCursor", D_INT, at + len);
    return NJ_OK;
}

NJFN(tb_insert)
{
    return tb_insert_on(vm, NJ_THIS(args), args);
}

/* insert(String src, int position) - the MIDP 2.0 String overload. */
NJFN(tb_insert_str)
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
    return tb_insert_on(vm, NJ_THIS(args), a);
}

NJFN(tb_delete)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 off = NJ_ARG_INT(args, 0);
    nj_s4 len = NJ_ARG_INT(args, 1);
    nj_ref text = rget(vm, self, NJ_C_TEXTBOX, "tbText", D_STR);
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
        nj_status st = tb_sync(vm, self, buf, (int)(cur - len));
        nj_host_free(vm, buf);
        if (st != NJ_OK) {
            return st;
        }
    }
    if (fget(vm, self, NJ_C_TEXTBOX, "tbCursor", D_INT) > off) {
        fput(vm, self, NJ_C_TEXTBOX, "tbCursor", D_INT, off);
    }
    return NJ_OK;
}

NJFN(tb_setTicker)
{
    return d_setTicker(vm, th, args, ret);
}

NJFN(tb_getTicker)
{
    return d_getTicker(vm, th, args, ret);
}

/* TextBox.getCaretPosition(): the insertion point the text machinery keeps in
 * tbCursor, or 0 when the field was never written. */
NJFN(tb_getCaretPosition)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_TEXTBOX, "tbCursor", D_INT);
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* Alert and AlertType                                                 */
/* ------------------------------------------------------------------ */
static nj_status alert_init_on(nj_vm *vm, nj_ref self, nj_value *args)
{
    nj_ref title = NJ_ARG_REF(args, 0);
    nj_ref text = NJ_ARG_REF(args, 1);
    nj_ref img = NJ_ARG_REF(args, 2);
    nj_ref type = NJ_ARG_REF(args, 3);

    d_init_on(vm, self);
    rput(vm, self, NJ_C_DISPLAYABLE, F_D_TITLE, D_STR, title);
    rput(vm, self, NJ_C_ALERT, F_AL_STRING, D_STR, text);
    rput(vm, self, NJ_C_ALERT, F_AL_IMAGE, D_IMAGE, img);
    rput(vm, self, NJ_C_ALERT, F_AL_TYPE,
         "Ljavax/microedition/lcdui/AlertType;", type);
    fput(vm, self, NJ_C_ALERT, F_AL_TIMEOUT, D_INT, -2);
    fput(vm, self, NJ_C_ALERT, F_AL_INDEF, D_BOOL, 1);
    fput(vm, self, NJ_C_ALERT, AL_F_DEADLINE, D_INT, 0);
    rput(vm, self, NJ_C_ALERT, "alBuffer", D_IMAGE, NULL);
    return vm->exception ? NJ_ERR : NJ_OK;
}

NJFN(alert_init1)
{
    nj_value a[4];
    a[0].r = NJ_ARG_REF(args, 0);
    a[1].r = NULL;
    a[2].r = NULL;
    a[3].r = NULL;
    return alert_init_on(vm, NJ_THIS(args), a);
}

NJFN(alert_init4)
{
    return alert_init_on(vm, NJ_THIS(args), args);
}

NJFN(alert_getType)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_ALERT, F_AL_TYPE,
                  "Ljavax/microedition/lcdui/AlertType;");
    return NJ_OK;
}

NJFN(alert_setType)
{
    nj_ref self = NJ_THIS(args);
    nj_ref t = NJ_ARG_REF(args, 0);

    if (!t) {
        return nj_throw(vm, "java/lang/NullPointerException", "type is null");
    }
    rput(vm, self, NJ_C_ALERT, F_AL_TYPE,
         "Ljavax/microedition/lcdui/AlertType;", t);
    return NJ_OK;
}

NJFN(alert_getString)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_ALERT, F_AL_STRING, D_STR);
    return NJ_OK;
}

NJFN(alert_setString)
{
    rput(vm, NJ_THIS(args), NJ_C_ALERT, F_AL_STRING, D_STR,
         NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(alert_getImage)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_ALERT, F_AL_IMAGE, D_IMAGE);
    return NJ_OK;
}

NJFN(alert_setImage)
{
    rput(vm, NJ_THIS(args), NJ_C_ALERT, F_AL_IMAGE, D_IMAGE,
         NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(alert_getTimeout)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_ALERT, F_AL_TIMEOUT, D_INT);
    return NJ_OK;
}

NJFN(alert_setTimeout)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 t = NJ_ARG_INT(args, 0);

    /* Alert.FOREVER (-2) is the only non-positive timeout the reference
     * accepts: `if (time <= 0 && time != FOREVER) throw`. */
    if (t <= 0 && t != -2) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "timeout must be positive or Alert.FOREVER");
    }
    /* Two or more game Commands make the Alert modal: the reference's
     * setTimeout() is then a no-op - it does not even store the timeout. */
    if (cmd_count(vm, self) >= 2) {
        return NJ_OK;
    }
    fput(vm, self, NJ_C_ALERT, F_AL_TIMEOUT, D_INT, t);
    fput(vm, self, NJ_C_ALERT, F_AL_INDEF, D_BOOL, (t < 0) ? 1 : 0);
    alert_timer_arm(vm, self, t);
    return NJ_OK;
}

NJFN(alert_getDefaultTimeout)
{
    ret->i = sget(vm, NJ_C_ALERT, "sDefaultTimeout", D_INT);
    return NJ_OK;
}

NJFN(alert_setDefaultTimeout)
{
    nj_s4 t = NJ_ARG_INT(args, 0);
    /* -2 and below are reserved; -1 and 0.. are accepted, as on a device. */
    if (t < -1) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "illegal default timeout");
    }
    sput(vm, NJ_C_ALERT, "sDefaultTimeout", D_INT, t);
    return NJ_OK;
}

NJFN(alert_setIndicator)
{
    nj_ref self = NJ_THIS(args);
    nj_ref g = NJ_ARG_REF(args, 0);

    if (g) {
        if (!isa(vm, g, NJ_C_GAUGE)) {
            return nj_throw(vm, "java/lang/IllegalArgumentException",
                            "indicator must be a Gauge");
        }
        if (fget(vm, g, NJ_C_GAUGE, "gaInteractive", D_BOOL)) {
            return nj_throw(vm, "java/lang/IllegalArgumentException",
                            "indicator must be a non-interactive Gauge");
        }
    }
    rput(vm, self, NJ_C_ALERT, "alIndicator", NJ_C_GAUGE, g);
    return NJ_OK;
}

NJFN(alert_getIndicator)
{
    ret->r = rget(vm, NJ_THIS(args), NJ_C_ALERT, "alIndicator", NJ_C_GAUGE);
    return NJ_OK;
}

NJFN(alerttype_init)
{
    nj_ref self = NJ_THIS(args);
    fput(vm, self, NJ_C_ALERTTYPE, "atType", D_INT, NJ_ARG_INT(args, 0));
    return NJ_OK;
}

/* The no-argument form the compile stubs synthesise: an INFO alert type. */
NJFN(alerttype_init0)
{
    nj_ref self = NJ_THIS(args);
    fput(vm, self, NJ_C_ALERTTYPE, "atType", D_INT, 0);
    return NJ_OK;
}

NJFN(alerttype_getTypeName)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 t;

    /* The MIDP 2.0 form is static and takes the type; the instance form is
     * kept because the squash-court renderer and older MIDlets use it. */
    if (NJ_ARG_REF(args, 0)) {
        self = NJ_ARG_REF(args, 0);
    }
    t = fget(vm, self, NJ_C_ALERTTYPE, "atType", D_INT);
    {
        const char *name0;

    switch ((int)t) {
    case 1: name0 = "WARNING"; break;
    case 2: name0 = "ERROR"; break;
    case 3: name0 = "ALARM"; break;
    case 4: name0 = "CONFIRMATION"; break;
    default: name0 = "INFO"; break;
    }
    ret->r = nj_string_new(vm, name0);
    return ret->r ? NJ_OK : nj_throw_oom(vm);
    }
}

/*
 * AlertType.playSound(Display) must never fail: a device without audio simply
 * hears nothing.  When the port offers tone playback the alert gets a short
 * pattern, and a missing port is not an error.
 */
NJFN(alerttype_playSound)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 t = fget(vm, self, NJ_C_ALERTTYPE, "atType", D_INT);
    nj_audio_tone tones[3];

    NJ_UNUSED(args);
    tones[0].volume = 100u;
    tones[1].volume = 100u;
    tones[2].volume = 100u;
    if (!vm->port || !vm->port->tone_play) {
        return NJ_OK;
    }
    switch ((int)t) {
    case 1:   /* WARNING */
        tones[0].freq_hz = 440; tones[0].duration_ms = 120;
        tones[1].freq_hz = 0;   tones[1].duration_ms = 60;
        tones[2].freq_hz = 440; tones[2].duration_ms = 120;
        return (vm->port->tone_play(vm->port->ud, tones, 3) == 0) ? NJ_OK : NJ_OK;
    case 2:   /* ERROR */
        tones[0].freq_hz = 220; tones[0].duration_ms = 400;
        return (vm->port->tone_play(vm->port->ud, tones, 1) == 0) ? NJ_OK : NJ_OK;
    case 3:   /* ALARM */
        tones[0].freq_hz = 880; tones[0].duration_ms = 200;
        tones[1].freq_hz = 0;   tones[1].duration_ms = 100;
        tones[2].freq_hz = 880; tones[2].duration_ms = 200;
        return (vm->port->tone_play(vm->port->ud, tones, 3) == 0) ? NJ_OK : NJ_OK;
    case 4:   /* CONFIRMATION */
        tones[0].freq_hz = 660; tones[0].duration_ms = 80;
        tones[1].freq_hz = 990; tones[1].duration_ms = 120;
        return (vm->port->tone_play(vm->port->ud, tones, 2) == 0) ? NJ_OK : NJ_OK;
    default:  /* INFO */
        tones[0].freq_hz = 1046; tones[0].duration_ms = 100;
        return (vm->port->tone_play(vm->port->ud, tones, 1) == 0) ? NJ_OK : NJ_OK;
    }
}
