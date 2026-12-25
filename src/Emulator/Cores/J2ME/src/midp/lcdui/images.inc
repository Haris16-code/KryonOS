/* ================================================================== */
/* Image natives                                                       */
/* ================================================================== */
/*
 * Image has no public constructor in MIDP: every image comes from a
 * createImage() factory, which fills the fields directly.  This exists only
 * because the compile stubs synthesise a no-arg constructor, and it says so
 * rather than failing with a link error.
 */
NJFN(no_public_constructor)
{
    (void)args;
    (void)ret;
    return nj_throw(vm, "java/lang/UnsupportedOperationException",
                    "use a factory method: Image.createImage(), "
                    "Font.getFont() or Display.getDisplay()");
}

NJFN(img_createImage_wh)
{
    nj_ref img = img_alloc(vm, NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1), 1);
    if (!img) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    ret->r = img;
    return NJ_OK;
}

static nj_status img_createImage_img(nj_vm *vm, nj_thread *th, nj_value *args,
                                     nj_value *ret);

/*
 * The compile stubs declare an all-int createImage(int,int,int,int,int,int),
 * which cannot express the source image the real MIDP 2.0 signature requires
 * (createImage(Image, int, int, int, int, int)).  It is bound so that a link
 * failure cannot happen, and it says clearly what to call instead.
 */
NJFN(img_createImage_sixints)
{
    NJ_UNUSED(args);
    NJ_UNUSED(ret);
    return nj_throw(vm, "java/lang/IllegalArgumentException",
                    "use createImage(Image source, int x, int y, int width, "
                    "int height, int transform)");
}

/* createImage(Image source): an immutable copy of the whole image. */
NJFN(img_createImage_copy)
{
    nj_value a[6];
    a[0] = args[0];
    a[1].i = 0;
    a[2].i = 0;
    a[3].i = 0;
    a[4].i = 0;
    a[5].i = 0;
    {
        int w = 0, h = 0;
        if (!img_dims(vm, NJ_ARG_REF(args, 0), &w, &h)) {
            return nj_throw(vm, "java/lang/NullPointerException", "source is null");
        }
        a[3].i = w;
        a[4].i = h;
    }
    return img_createImage_img(vm, th, a, ret);
}

NJFN(img_createImage_img)
{
    /* createImage(Image source, int x, int y, int width, int height,
     *             int transform) */
    nj_ref src = NJ_ARG_REF(args, 0);
    nj_s4 x = NJ_ARG_INT(args, 1);
    nj_s4 y = NJ_ARG_INT(args, 2);
    nj_s4 w = NJ_ARG_INT(args, 3);
    nj_s4 h = NJ_ARG_INT(args, 4);
    nj_s4 transform = NJ_ARG_INT(args, 5);
    nj_image view;
    nj_ref out;
    nj_surface dest;
    nj_gfx g;
    nj_s4 dw, dh;
    int rotated;

    if (!src) {
        return nj_throw(vm, "java/lang/NullPointerException", "source is null");
    }
    if (w <= 0 || h <= 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "image dimensions must be positive");
    }
    if (x < 0 || y < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "negative source origin");
    }
    if (!nj_midp_image_view(vm, src, &view)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "source image has no pixels");
    }
    if (w > view.width - x || h > view.height - y) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "source region outside the image");
    }
    /*
     * The quarter turns swap the dimensions: createImage(src, x, y, w, h,
     * TRANS_ROT90) produces an image h wide and w high, because every pixel of
     * the w x h source region is rotated into it.  Allocating w x h for those
     * transforms was wrong twice over - the caller got the wrong size, and the
     * copy below indexed the source with a coordinate that ran off the row
     * (tests/games/三国赤壁小乔秘史_7976.jar asked for TRANS_ROT270, and the read
     * at ux = w - 1 - j went negative on the first destination row, which is a
     * segmentation fault rather than an exception).
     */
    rotated = (transform == NJ_TRANS_ROT90 ||
               transform == NJ_TRANS_MIRROR_ROT90 ||
               transform == NJ_TRANS_ROT270 ||
               transform == NJ_TRANS_MIRROR_ROT270);
    dw = rotated ? h : w;
    dh = rotated ? w : h;
    out = img_alloc(vm, (int)dw, (int)dh, 0);
    if (!out) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    if (!nj_midp_surface(vm, out, &dest)) return NJ_ERR;
    nj_m3g_flush_why(vm, NJ_M3G_FLUSH_READBACK);
    nj_gfx_init(&g, &dest);
    /* Bitmap assets need only their original pixels. A drawn source also
     * carries its physical samples through the same sprite transformation. */
    if (nj_midp_hd_source(vm, &view)) g.mirror = nj_midp_hd_target(vm, &dest);
    nj_gfx_draw_image_rop(&g, &view, 0, 0, x, y, w, h, NJ_ROP_SET, transform);
    ret->r = out;
    return NJ_OK;
}

/*
 * Three tiny formatters.  This file has no stdio - core and midp code is
 * expected to work without libc - and the error paths that need to explain
 * themselves are not hot, so a dozen lines beat pulling in a printf.
 */
static int fmt_put(char *buf, int at, const char *s)
{
    while (*s) {
        buf[at++] = *s++;
    }
    return at;
}

/*
 * Like fmt_put, but stops before cap.  The strings this carries are the
 * provider's - a port's own decoder writes them - so the copy is bounded by
 * the buffer here rather than by the caller's promise.
 */
static int fmt_put_max(char *buf, int at, int cap, const char *s)
{
    while (*s && at < cap) {
        buf[at++] = *s++;
    }
    return at;
}

static int fmt_u4(char *buf, int at, nj_u4 v)
{
    char tmp[12];
    int n = 0;

    do {
        tmp[n++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    } while (v != 0u && n < (int)sizeof(tmp));
    while (n > 0) {
        buf[at++] = tmp[--n];
    }
    return at;
}

static int fmt_hex2(char *buf, int at, nj_u4 b)
{
    static const char hex[] = "0123456789abcdef";

    buf[at++] = hex[(b >> 4) & 0xFu];
    buf[at++] = hex[b & 0xFu];
    return at;
}

/*
 * Byte-array form: decode PNG (or JPEG) through the per-VM codec registry.
 *
 * The registry hands back a host-allocated nj_image; the pixels are copied
 * into a Java int[] (which the GC then owns) and the host block is released, so
 * nothing outside the Java heap outlives the call.
 */
/* Codec error strings describe content, not allocation status. Track actual
 * host allocation failures so malformed bytes and an exhausted device do not
 * become the same Java exception. The provider still uses VM-owned storage. */
typedef struct img_decode_alloc {
    nj_vm *vm;
    int failed;
} img_decode_alloc;

static void *img_decode_alloc_mem(void *ud, nj_size bytes)
{
    img_decode_alloc *a = (img_decode_alloc *)ud;
    void *p = nj_host_alloc(a->vm, bytes);
    if (!p) { a->failed = 1; }
    return p;
}

static void img_decode_free_mem(void *ud, void *p)
{
    img_decode_alloc *a = (img_decode_alloc *)ud;
    nj_host_free(a->vm, p);
}

static nj_status img_decode_into(nj_vm *vm, nj_ref arr, nj_s4 off, nj_s4 len,
                                 const char *format_exception, nj_ref *out)
{
    nj_image *dec;
    nj_ref img;
    const char *why;
    nj_codec_req req;
    img_decode_alloc allocation;

    if (!arr) {
        return nj_throw(vm, "java/lang/NullPointerException", "data is null");
    }
    if (off < 0 || len < 0 || (nj_u4)off > arr->length ||
        (nj_u4)len > arr->length - (nj_u4)off) {
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", NULL);
    }
    if (len == 0) {
        return nj_throw(vm, format_exception, "no image data");
    }
    why = NULL;
    allocation.vm = vm;
    allocation.failed = 0;
    memset(&req, 0, sizeof(req));
    req.data = arr->u.bytes + off;
    req.size = (nj_u4)len;
    req.vm = vm;
    req.alloc = img_decode_alloc_mem;
    req.dealloc = img_decode_free_mem;
    req.ud = &allocation;
    req.want_alpha = 1;
    req.out_format = NJ_CODEC_OUT_ANY;
    req.err = &why;
    dec = nj_image_decode(vm, &req, &why);
    if (nj_has_exception(vm)) {
        if (dec) { nj_image_release(vm, dec); }
        return NJ_ERR;
    }
    if (!dec || !dec->pixels || dec->width <= 0 || dec->height <= 0) {
        char msg[256];
        int n;
        int i;
        const nj_u1 *p = (const nj_u1 *)arr->u.bytes + off;

        if (dec) {
            nj_image_release(vm, dec);
        }
        if (allocation.failed) {
            return nj_throw_oom(vm);
        }
        /*
         * Say what was offered.  "cannot decode image" with no clue sent a
         * whole debugging round into the decoder, while the bytes turned out
         * not to be an image at all - a game that encrypts its own resources
         * hands its ciphertext to this function and expects the phone to cope.
         * The length and the first four bytes settle that question at once.
         */
        n = fmt_put(msg, 0, "cannot decode image: ");
        n = fmt_u4(msg, n, (nj_u4)len);
        n = fmt_put(msg, n, " bytes starting ");
        n = fmt_hex2(msg, n, len > 0 ? p[0] : 0u);
        for (i = 1; i < 4; i++) {
            n = fmt_put(msg, n, " ");
            n = fmt_hex2(msg, n, (nj_u4)len > (nj_u4)i ? p[i] : 0u);
        }
        msg[n] = '\0';
        /*
         * And what the decoder said, when a provider said anything.  Without
         * this the MIDlet sees "cannot decode image" for both "this build has
         * no PNG decoder" and "those bytes are not a PNG", which are the two
         * answers a port needs to tell apart.
         */
        if (why != NULL && why[0] != '\0') {
            n = fmt_put(msg, n, ": ");
            n = fmt_put_max(msg, n, (int)sizeof(msg) - 1, why);
            msg[n] = '\0';
        }
        return nj_throw(vm, format_exception, msg);
    }
    img = nj_midp_image_adopt(vm, dec->pixels, dec->width, dec->height);
    nj_image_release(vm, dec);
    if (!img) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    *out = img;
    return NJ_OK;
}

/*
 * Image.createImage(InputStream).
 *
 * Reads the stream to its end and hands the bytes to the array form, so
 * there is one decoder rather than two.  The buffer grows from 8 KiB
 * instead of being preallocated at a guess: a fixed 4 MiB buffer once hung
 * a MIDlet on a 4 MiB heap, and a sprite sheet is usually far smaller.
 *
 * The array is rooted because every read() may allocate, and img_decode_into
 * runs before the root is released for the same reason.
 */
#define NJ_IMG_STREAM_CHUNK 8192u

NJFN(img_createImage_stream)
{
    nj_ref in = NJ_ARG_REF(args, 0);
    nj_ref bytes;
    nj_ref out = NULL;
    nj_u4 cap = NJ_IMG_STREAM_CHUNK;
    nj_u4 len = 0u;
    nj_u4 mark;
    nj_status st;

    if (!in) {
        (void)nj_throw(vm, "java/lang/NullPointerException", "stream is null");
        return NJ_ERR;
    }
    bytes = nj_byte_array_new(vm, cap);
    if (!bytes) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    mark = nj_root_mark(vm);
    bytes = nj_root(vm, bytes);
    if (nj_root_mark(vm) != mark + 1u) {
        nj_root_release(vm, mark);
        return nj_throw_oom(vm);
    }
    for (;;) {
        nj_value r;
        nj_s4 b;

        st = nj_call(vm, in, "java/io/InputStream", "read", "()I", NULL, &r);
        if (st != NJ_OK) {
            nj_root_release(vm, mark);
            return st;
        }
        b = r.i;
        if (b < 0) {
            break;
        }
        if (len == cap) {
            nj_ref bigger = nj_byte_array_new(vm, cap * 2u);
            nj_u4 before = nj_root_mark(vm);

            if (!bigger) {
                nj_root_release(vm, mark);
                return vm->exception ? NJ_ERR : nj_throw_oom(vm);
            }
            memcpy(bigger->u.bytes, bytes->u.bytes, len);
            bytes = nj_root(vm, bigger);
            if (nj_root_mark(vm) != before + 1u) {
                nj_root_release(vm, mark);
                return nj_throw_oom(vm);
            }
            cap *= 2u;
        }
        ((unsigned char *)bytes->u.bytes)[len++] = (unsigned char)(nj_u4)b;
    }
    st = img_decode_into(vm, bytes, 0, (nj_s4)len, "java/io/IOException", &out);
    nj_root_release(vm, mark);
    if (st != NJ_OK) {
        return st;
    }
    ret->r = out;
    return NJ_OK;
}

NJFN(img_createImage_bytes)
{
    nj_ref out = NULL;
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 len = NJ_ARG_INT(args, 2);
    nj_status st;

    /* Preserve the legacy four-argument extension's zero-length policy.
     * Validate off before subtracting, including INT_MIN. */
    if (len == 0 && NJ_ARG_REF(args, 0) && off >= 0 &&
        (nj_u4)off <= NJ_ARG_REF(args, 0)->length) {
        len = (nj_s4)NJ_ARG_REF(args, 0)->length - off;
    }
    st = img_decode_into(vm, NJ_ARG_REF(args, 0), off, len,
                         "java/lang/IllegalArgumentException", &out);
    if (st != NJ_OK) {
        return st;
    }
    ret->r = out;
    return NJ_OK;
}

NJFN(img_createImage_bytes3)
{
    nj_ref out = NULL;
    nj_status st = img_decode_into(vm, NJ_ARG_REF(args, 0), NJ_ARG_INT(args, 1),
                                   NJ_ARG_INT(args, 2),
                                   "java/lang/IllegalArgumentException", &out);
    if (st != NJ_OK) {
        return st;
    }
    ret->r = out;
    return NJ_OK;
}

NJFN(img_createImage_name)
{
    nj_ref name = NJ_ARG_REF(args, 0);
    nj_app *app = (nj_app *)vm->loader_ud;
    char small_name[256];
    char *cname = small_name;
    int required;
    nj_u4 n = 0u;
    void *data = NULL;
    nj_image *dec = NULL;
    const char *why = NULL;
    nj_ref out;
    img_decode_alloc allocation;
    nj_codec_req req;
    nj_status st;

    if (!name) {
        return nj_throw(vm, "java/lang/NullPointerException", "name is null");
    }
    if (!app) {
        return nj_throw(vm, "java/io/IOException", "no application is loaded");
    }
    /* Converter length is an int and each UTF-16 unit uses at most 3 bytes. */
    if (nj_string_length(name) > 0x7fffffffu / 3u) {
        return nj_throw_oom(vm);
    }
    required = nj_string_to_utf8(name, small_name, (int)sizeof(small_name));
    if (required <= 0) {
        return nj_throw(vm, "java/io/IOException", "bad resource name");
    }
    if (required >= (int)sizeof(small_name)) {
        if (required == 0x7fffffff) { return nj_throw_oom(vm); }
        cname = (char *)nj_host_alloc(vm, (nj_size)required + 1u);
        if (!cname) { return nj_throw_oom(vm); }
        (void)nj_string_to_utf8(name, cname, required + 1);
    }
    data = nj_app_resource(vm, app, cname, &n);
    if (!data || n == 0u) {
        st = nj_throw(vm, "java/io/IOException", cname);
        goto done;
    }
    /* Match byte[]/stream decode: keep provider exceptions and distinguish a
     * failed allocator hook from malformed image bytes. */
    allocation.vm = vm;
    allocation.failed = 0;
    memset(&req, 0, sizeof(req));
    req.data = data;
    req.size = n;
    req.vm = vm;
    req.alloc = img_decode_alloc_mem;
    req.dealloc = img_decode_free_mem;
    req.ud = &allocation;
    req.want_alpha = 1;
    req.out_format = NJ_CODEC_OUT_ANY;
    req.err = &why;
    dec = nj_image_decode(vm, &req, &why);
    nj_host_free(vm, data);
    data = NULL;
    if (nj_has_exception(vm)) { st = NJ_ERR; goto done; }
    if (!dec || !dec->pixels || dec->width <= 0 || dec->height <= 0) {
        if (allocation.failed) { st = nj_throw_oom(vm); goto done; }
        if (why != NULL && why[0] != '\0') {
            char msg[256];
            int at = fmt_put_max(msg, 0, (int)sizeof(msg) - 1, cname);
            at = fmt_put_max(msg, at, (int)sizeof(msg) - 1, ": ");
            at = fmt_put_max(msg, at, (int)sizeof(msg) - 1, why);
            msg[at] = '\0';
            st = nj_throw(vm, "java/io/IOException", msg);
        } else {
            st = nj_throw(vm, "java/io/IOException", cname);
        }
        goto done;
    }
    out = nj_midp_image_adopt(vm, dec->pixels, dec->width, dec->height);
    if (!out) { st = vm->exception ? NJ_ERR : nj_throw_oom(vm); goto done; }
    ret->r = out;
    st = NJ_OK;

done:
    if (dec) { nj_image_release(vm, dec); }
    nj_host_free(vm, data);
    /* nj_throw copied any message before the dynamic name is freed. */
    if (cname != small_name) { nj_host_free(vm, cname); }
    return st;
}

NJFN(img_createRGBImage)
{
    nj_ref arr = NJ_ARG_REF(args, 0);
    nj_s4 w = NJ_ARG_INT(args, 1);
    nj_s4 h = NJ_ARG_INT(args, 2);
    nj_s4 process_alpha = NJ_ARG_INT(args, 3);
    nj_ref out;
    nj_u4 *dst;
    nj_s4 i, n;

    if (!arr) {
        return nj_throw(vm, "java/lang/NullPointerException", "rgb is null");
    }
    if (w <= 0 || h <= 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "image dimensions must be positive");
    }
    if (!img_pixels_fit((int)w, (int)h)) {
        return nj_throw_oom(vm);
    }
    n = w * h;
    if ((nj_u4)n > arr->length) {
        return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", NULL);
    }
    out = img_alloc(vm, (int)w, (int)h, 0);
    if (!out) {
        return vm->exception ? NJ_ERR : nj_throw_oom(vm);
    }
    dst = nj_midp_image_pixels(vm, out);
    if (!dst) {
        return nj_throw(vm, "java/lang/InternalError", "created image has no pixels");
    }
    if (arr->kind == NJ_OBJ_ARRAY && arr->aflags == NJ_ARRAY_T_INT) {
        const nj_u4 *src = (const nj_u4 *)arr->u.bytes;
        if (process_alpha) {
            memcpy(dst, src, (nj_size)n * sizeof(nj_u4));
        } else {
            for (i = 0; i + 4 <= n; i += 4) {
                dst[i]     = src[i]     | 0xFF000000u;
                dst[i + 1] = src[i + 1] | 0xFF000000u;
                dst[i + 2] = src[i + 2] | 0xFF000000u;
                dst[i + 3] = src[i + 3] | 0xFF000000u;
            }
            for (; i < n; i++) {
                dst[i] = src[i] | 0xFF000000u;
            }
        }
    } else {
        for (i = 0; i < n; i++) {
            nj_u4 p = (nj_u4)nj_array_get_int(arr, (nj_u4)i);
            nj_u4 a = process_alpha ? ((p >> 24) & 0xFFu) : 0xFFu;
            dst[i] = (a << 24) | (p & 0x00FFFFFFu);
        }
    }
    ret->r = out;
    return NJ_OK;
}

NJFN(img_getWidth)
{
    int w = 0;
    if (!img_dims(vm, NJ_THIS(args), &w, NULL)) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    ret->i = w;
    return NJ_OK;
}

NJFN(img_getHeight)
{
    int h = 0;
    if (!img_dims(vm, NJ_THIS(args), NULL, &h)) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    ret->i = h;
    return NJ_OK;
}

NJFN(img_isMutable)
{
    ret->i = fget(vm, NJ_THIS(args), NJ_C_IMAGE, F_IMG_MUT, D_BOOL) ? 1 : 0;
    return NJ_OK;
}

NJFN(img_getGraphics)
{
    nj_ref self = NJ_THIS(args);
    nj_ref g;

    if (!fget(vm, self, NJ_C_IMAGE, F_IMG_MUT, D_BOOL)) {
        return nj_throw(vm, "java/lang/IllegalStateException",
                        "image is immutable");
    }
    g = gfx_new(vm, self);
    if (!g) {
        return new_failed(vm);
    }
    ret->r = g;
    return NJ_OK;
}

/* A Graphics onto `image` without the mutable-image check: the LCDUI paint
 * path draws into backing images that are deliberately not exposed as mutable
 * Images, and the Nokia CanvasItem compositor needs the same facility. */
nj_ref nj_midp_image_graphics(nj_vm *vm, nj_ref image)
{
    if (!image) {
        return NULL;
    }
    return gfx_new(vm, image);
}

NJFN(img_getRGB)
{
    nj_ref self = NJ_THIS(args);
    nj_ref dst = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    nj_s4 scan = NJ_ARG_INT(args, 2);
    nj_s4 x = NJ_ARG_INT(args, 3);
    nj_s4 y = NJ_ARG_INT(args, 4);
    nj_s4 w = NJ_ARG_INT(args, 5);
    nj_s4 h = NJ_ARG_INT(args, 6);
    nj_u4 *px;
    int iw = 0, ih = 0;
    nj_s4 row, col;

    if (!dst) {
        return nj_throw(vm, "java/lang/NullPointerException", "rgb is null");
    }
    if (!img_dims(vm, self, &iw, &ih)) {
        return nj_throw(vm, "java/lang/NullPointerException", NULL);
    }
    if (w < 0 || h < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "negative size");
    }
    if (x < 0 || y < 0) {
        x = 0;
        y = 0;
    }
    if (x + w > iw) { w = iw - x; }
    if (y + h > ih) { h = ih - y; }
    if (w < 0) { w = 0; }
    if (h < 0) { h = 0; }
    /* Queued Graphics3D draws must land before Java observes the pixels. */
    nj_m3g_flush_why(vm, NJ_M3G_FLUSH_READBACK);
    px = nj_midp_image_pixels(vm, self);
    if (!px) {
        return nj_throw(vm, "java/lang/IllegalStateException", "image has no pixels");
    }
    if (w == 0 || h == 0) {
        return NJ_OK;
    }
    if (dst->kind == NJ_OBJ_ARRAY && dst->aflags == NJ_ARRAY_T_INT) {
        nj_s8 first = (nj_s8)off;
        nj_s8 last = (nj_s8)off + (nj_s8)(h - 1) * (nj_s8)scan;
        nj_s8 low = first < last ? first : last;
        nj_s8 high = (first > last ? first : last) + (w - 1);
        if (low >= 0 && high < (nj_s8)dst->length) {
            nj_u4 *outp = (nj_u4 *)dst->u.bytes;
            if (scan == iw && x == 0 && w == iw) {
                memcpy(outp + off, px + (nj_size)y * (nj_size)iw,
                       (nj_size)h * (nj_size)iw * sizeof(nj_u4));
            } else {
                nj_size row_bytes = (nj_size)w * sizeof(nj_u4);
                for (row = 0; row < h; row++) {
                    memcpy(outp + (nj_s8)off + (nj_s8)row * (nj_s8)scan,
                           px + (nj_size)(y + row) * (nj_size)iw + (nj_size)x,
                           row_bytes);
                }
            }
            return NJ_OK;
        }
    }
    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            nj_s4 di = off + row * scan + col;
            if (di < 0 || (nj_u4)di >= dst->length) {
                return nj_throw(vm, "java/lang/ArrayIndexOutOfBoundsException", NULL);
            }
            nj_array_set_int(dst, (nj_u4)di,
                             (nj_s4)px[(nj_size)(y + row) * (nj_size)iw +
                                       (nj_size)(x + col)]);
        }
    }
    return NJ_OK;
}
