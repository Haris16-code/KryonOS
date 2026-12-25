/*
 * nano_j2me - nj_lib_lcdui.c
 *
 * javax.microedition.lcdui - the whole user-interface toolkit.
 *
 * ============================================================================
 *  HOW THIS MODULE IS PUT TOGETHER
 * ============================================================================
 *
 * In real MIDP every widget is a Java class with fields and methods; here each
 * one is an ordinary VM object whose fields are declared in the builtin class
 * tables below.  That gives three things this port needs:
 *
 *   - the GC owns the UI.  There is no side table to free and no lifetime to
 *     get wrong: an Image *is* an int[] of ARGB pixels, a Graphics *is* a set
 *     of transform fields, a Form *is* an Item[].
 *   - STATE PLACEMENT.  Every byte of mutable state lives in a Java field or in
 *     the VM (vm->screen, vm->fonts, vm->midp_flags, ...).  The module has no
 *     file-scope variables at all, so create -> run -> destroy -> create leaves
 *     nothing behind (tools/check_no_statics.sh enforces this).
 *   - the field names are the ABI other MIDP modules (the game package, the
 *     MIDlet lifecycle, the runner) code against, exactly as fixed by
 *     src/midp/nj_midp.h.
 *
 * DRAWING.  A Java Graphics is a *serialised* nj_gfx: every call rebuilds an
 * nj_gfx on the C stack from the transform fields, points it at
 * nj_midp_surface(target), runs one nj_gfx primitive and writes the mutated
 * fields back.  Nothing is cached, so a Graphics stays valid across GC moves,
 * class reloads and a complete VM teardown.
 *
 * PAINTING.  nj_midp_paint() owns the frame: it makes sure the current
 * Displayable has a backing store, gets the application to draw into it
 * (paint() for a Canvas, a built-in widget renderer for Form/List/TextBox/
 * Alert) and blits the result into the VM framebuffer, which is then handed to
 * the port with display_present().
 */
#include "nj_midp.h"
#include <stdlib.h>
#include "nj2me/nj_gfx.h"
#include "nj2me/nj_png.h"
#include "nj2me/nj_codec.h"

#if NJ_USE_LIBC
#  include <string.h>
#endif

#define NJFN(name) NJ_NATIVE_FN(name)
#define NJ_UNUSED(x) ((void)(x))

/* ------------------------------------------------------------------ */
/* Descriptors used constantly                                         */
/* ------------------------------------------------------------------ */
#define D_INT     "I"
#define D_BOOL    "Z"
#define D_STR     "Ljava/lang/String;"
#define D_OBJ     "Ljava/lang/Object;"
#define D_IMAGE   "Ljavax/microedition/lcdui/Image;"
#define D_FONT    "Ljavax/microedition/lcdui/Font;"
#define D_GFX     "Ljavax/microedition/lcdui/Graphics;"
#define D_CMD     "Ljavax/microedition/lcdui/Command;"
#define D_TICKER  "Ljavax/microedition/lcdui/Ticker;"
#define D_ITEM    "Ljavax/microedition/lcdui/Item;"
#define D_ITEMARR "[Ljavax/microedition/lcdui/Item;"
#define D_IMGARR  "[Ljavax/microedition/lcdui/Image;"
#define D_STRARR  "[Ljava/lang/String;"
#define D_INTARR  "[I"
#define D_CHARR   "[C"
#define D_BARR    "[B"
#define D_OBJARR  "[Ljava/lang/Object;"
#define D_VECTOR  "Ljava/util/Vector;"
#define D_FORM    "Ljavax/microedition/lcdui/Form;"
#define D_DISPLAY "Ljavax/microedition/lcdui/Displayable;"
#define D_DISPLAYS "Ljavax/microedition/lcdui/Display;"
#define D_CL      "Ljavax/microedition/lcdui/CommandListener;"
#define D_ICL     "Ljavax/microedition/lcdui/ItemCommandListener;"
#define D_ISL     "Ljavax/microedition/lcdui/ItemStateListener;"
#define D_RUN     "Ljava/lang/Runnable;"

/*
 * Field names come straight from nj_midp.h, which is the ABI between MIDP
 * modules: an Image is { imgWidth, imgHeight, imgPixels, imgMutable } and the
 * game package looks the very same names up.
 */
/*
 * javax.microedition.lcdui.Choice modes, shared by ChoiceGroup and List.
 * EXCLUSIVE and MULTIPLE are deliberately in MIDP's order, not the intuitive
 * one - mixing them up silently turns radio buttons into check boxes.
 */
#define NJ_CHOICE_EXCLUSIVE 1
#define NJ_CHOICE_MULTIPLE  2
#define NJ_CHOICE_IMPLICIT  3
#define NJ_CHOICE_POPUP     4  /* MIDP 2.0 Choice.POPUP: ChoiceGroup only */

#define F_IMG_W    NJ_F_IMG_WIDTH
#define F_IMG_H    NJ_F_IMG_HEIGHT
#define F_IMG_PX   NJ_F_IMG_PIXELS
#define F_IMG_MUT  NJ_F_IMG_MUTABLE

#define F_G_TGT    NJ_F_G_TARGET
#define F_G_TX     NJ_F_G_TX
#define F_G_TY     NJ_F_G_TY
#define F_G_CX     NJ_F_G_CX
#define F_G_CY     NJ_F_G_CY
#define F_G_CW     NJ_F_G_CW
#define F_G_CH     NJ_F_G_CH
#define F_G_COLOR  NJ_F_G_COLOR
#define F_G_BLEND  NJ_F_G_BLEND
#define F_G_STROKE NJ_F_G_STROKE
#define F_G_FONT   NJ_F_G_FONT
#define F_G_XOR    NJ_F_G_XOR
#define F_G_XORC   NJ_F_G_XORCOLOR

#define F_FONT_FACE  NJ_F_FONT_FACE
#define F_FONT_STYLE NJ_F_FONT_STYLE
#define F_FONT_SIZE  NJ_F_FONT_SIZE

#define F_D_TITLE    NJ_F_D_TITLE
#define F_D_TICKER   NJ_F_D_TICKER
#define F_D_LISTENER NJ_F_D_LISTENER
#define F_D_COMMANDS NJ_F_D_COMMANDS
#define F_D_FULL     NJ_F_D_FULLSCRN
#define F_D_KEYCHAR  NJ_F_D_KEYCHAR

#define F_C_BUFFER   NJ_F_C_BUFFER
#define F_C_WIDTH    NJ_F_C_WIDTH
#define F_C_HEIGHT   NJ_F_C_HEIGHT
#define F_C_KEYS     NJ_F_C_KEYS
#define F_C_VISIBLE  NJ_F_C_VISIBLE
#define F_C_PRESSED  NJ_F_C_PRESSED
#define F_C_SIZEW    NJ_F_C_SIZEW
#define F_C_SIZEH    NJ_F_C_SIZEH

#define F_GC_SUPPRESS NJ_F_GC_SUPPRESS
#define F_GC_FULL     NJ_F_GC_FULL

#define F_DISP_CUR   NJ_F_DISP_CUR
#define F_DISP_ALERT NJ_F_DISP_ALERT

#define F_AL_TIMEOUT NJ_F_AL_TIMEOUT
#define F_AL_TYPE    NJ_F_AL_TYPE
#define F_AL_STRING  NJ_F_AL_STRING
#define F_AL_IMAGE   NJ_F_AL_IMAGE
#define F_AL_INDEF   NJ_F_AL_INDEF

/* Defined with the Display natives, used by the frame hook above them. */

/* Defined with the Alert natives, called from every frame boundary: the
 * frame-pump equivalent of the reference Alert timeout thread. */
static void alert_frame_check(nj_vm *vm);

/* ------------------------------------------------------------------ */
/* Small field helpers                                                 */
/* ------------------------------------------------------------------ */
static nj_field *fld(nj_vm *vm, const char *cls, const char *name,
                     const char *desc, int is_static)
{
    return nj_field_lookup(vm, cls, name, desc, is_static);
}

static nj_s4 fget(nj_vm *vm, nj_ref o, const char *cls, const char *name,
                  const char *desc)
{
    nj_field *f = fld(vm, cls, name, desc, 0);
    return f ? nj_field_read_int(vm, o, f) : 0;
}

/* fget() for the fields the text path reads on every line: the field pointer
 * is resolved once per VM instead of once per call. */
static inline int gfx_obj_has_slot(nj_vm *vm, nj_ref o, const nj_field *f,
                                   nj_u4 size)
{
    return o != NULL && (f->flags & NJ_ACC_STATIC) == 0 &&
           nj_heap_owns_object_fast(vm, o) && o->cls != NULL &&
           (nj_u4)f->offset + size <= o->cls->instance_size;
}

static inline nj_s4 fget_hot(nj_vm *vm, nj_ref o, int slot, const char *cls,
                             const char *name, const char *desc)
{
    nj_field *f = nj_hot_field(vm, slot, cls, name, desc);
    if (!f) {
        return 0;
    }
    if (f->ptype == NJ_PT_INT && gfx_obj_has_slot(vm, o, f, 4u)) {
        return *(const nj_s4 *)((const nj_u1 *)o + f->offset);
    }
    return nj_field_read_int(vm, o, f);
}

static inline void fput_hot(nj_vm *vm, nj_ref o, int slot, const char *cls,
                            const char *name, const char *desc, nj_s4 v)
{
    nj_field *f = nj_hot_field(vm, slot, cls, name, desc);
    if (!f) {
        return;
    }
    if (f->ptype == NJ_PT_INT && gfx_obj_has_slot(vm, o, f, 4u)) {
        *(nj_s4 *)((nj_u1 *)o + f->offset) = v;
        return;
    }
    nj_field_write_int(vm, o, f, v);
}

static void fput(nj_vm *vm, nj_ref o, const char *cls, const char *name,
                 const char *desc, nj_s4 v)
{
    nj_field *f = fld(vm, cls, name, desc, 0);
    if (f) {
        nj_field_write_int(vm, o, f, v);
    }
}

static nj_ref rget(nj_vm *vm, nj_ref o, const char *cls, const char *name,
                   const char *desc)
{
    nj_field *f = fld(vm, cls, name, desc, 0);
    return f ? nj_field_read_ref(vm, o, f) : NULL;
}

static inline nj_ref rget_hot(nj_vm *vm, nj_ref o, int slot, const char *cls,
                              const char *name, const char *desc)
{
    nj_field *f = nj_hot_field(vm, slot, cls, name, desc);
    if (!f) {
        return NULL;
    }
    if (f->ptype == NJ_PT_OBJECT &&
        gfx_obj_has_slot(vm, o, f, (nj_u4)sizeof(nj_ref))) {
        return *(const nj_ref *)((const nj_u1 *)o + f->offset);
    }
    return nj_field_read_ref(vm, o, f);
}

static void rput(nj_vm *vm, nj_ref o, const char *cls, const char *name,
                 const char *desc, nj_ref v)
{
    nj_field *f = fld(vm, cls, name, desc, 0);
    if (f) {
        nj_field_write_ref(vm, o, f, v);
    }
}

static inline void rput_hot(nj_vm *vm, nj_ref o, int slot, const char *cls,
                            const char *name, const char *desc, nj_ref v)
{
    nj_field *f = nj_hot_field(vm, slot, cls, name, desc);
    if (f) {
        nj_field_write_ref_fast(vm, o, f, v);
    }
}

static nj_ref rgets(nj_vm *vm, const char *cls, const char *name,
                    const char *desc)
{
    nj_field *f = fld(vm, cls, name, desc, 1);
    return f ? nj_field_read_ref(vm, NULL, f) : NULL;
}

static void rputs(nj_vm *vm, const char *cls, const char *name,
                  const char *desc, nj_ref v)
{
    nj_field *f = fld(vm, cls, name, desc, 1);
    if (f) {
        nj_field_write_ref(vm, NULL, f, v);
    }
}

static nj_s4 sget(nj_vm *vm, const char *cls, const char *name,
                   const char *desc)
{
    nj_field *f = fld(vm, cls, name, desc, 1);
    return f ? nj_field_read_int(vm, NULL, f) : 0;
}

static void sput(nj_vm *vm, const char *cls, const char *name,
                  const char *desc, nj_s4 v)
{
    nj_field *f = fld(vm, cls, name, desc, 1);
    if (f) {
        nj_field_write_int(vm, NULL, f, v);
    }
}

/* A NULL object from nj_object_new() already carries either
 * NoClassDefFoundError(<class>) or OutOfMemoryError.  Only add the OOM when the
 * call failed silently, so a failed MIDlet start always names the class that
 * could not be loaded rather than reporting a bare error. */
static nj_status new_failed(nj_vm *vm)
{
    return vm->exception ? NJ_ERR : nj_throw_oom(vm);
}

/* Is `o` an instance of `cls` (i.e. would `o instanceof cls` be true)? */
static int isa(nj_vm *vm, nj_ref o, const char *cls)
{
    nj_class *c;

    if (!o || !o->cls) {
        return 0;
    }
    c = nj_class_lookup(vm, cls);
    return c ? nj_class_is_subclass_of(o->cls, c) : 0;
}

/* Public wrapper used by other libraries (Nokia CanvasItem parent checks). */
int nj_midp_is_canvas(nj_vm *vm, nj_ref o)
{
    return isa(vm, o, NJ_C_CANVAS);
}

/* Private implementations share the field helpers above. Keep the tables
 * and class initializer here so ports only compile this translation unit.
 * The display hooks use both the Canvas and built-in widget renderers. */
#include "lcdui/surfaces.inc"
#include "lcdui/graphics.inc"
#include "lcdui/images.inc"
#include "lcdui/fonts.inc"
#include "lcdui/commands.inc"
#include "lcdui/canvas.inc"
#include "lcdui/widget_paint.inc"
#include "lcdui/input.inc"
#include "lcdui/display.inc"
#include "lcdui/items.inc"
#include "lcdui/editors.inc"
#include "lcdui/screens.inc"
#include "lcdui/direct_graphics.inc"

/* ================================================================== */
/* Class tables                                                        */
/* ================================================================== */

#define M(name, desc, flags) { name, desc, flags }
#define FLD(name, desc, flags) { name, desc, flags }

/* ---- Image ---- */
static const nj_builtin_field image_fields[] = {
    FLD(F_IMG_W,    D_INT,    0),
    FLD(F_IMG_H,    D_INT,    0),
    FLD(F_IMG_PX,   D_INTARR, 0),
    FLD(F_IMG_MUT,  D_BOOL,   0)
};

static const nj_builtin_method image_methods[] = {
    M("<init>", "()V", 0),
    M("createImage", "(II)L" NJ_C_IMAGE ";",                   NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("createImage", "([BII)L" NJ_C_IMAGE ";",                 NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("createImage", "([BIII)L" NJ_C_IMAGE ";",                NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("createImage", "(Ljava/lang/String;)L" NJ_C_IMAGE ";",   NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("createImage", "(L" NJ_C_IMAGE ";)L" NJ_C_IMAGE ";", NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("createImage", "(Ljava/io/InputStream;)L" NJ_C_IMAGE ";", NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("createImage", "(IIIIII)L" NJ_C_IMAGE ";", NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("createImage", "(L" NJ_C_IMAGE ";IIIII)L" NJ_C_IMAGE ";", NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("createRGBImage", "([IIIZ)L" NJ_C_IMAGE ";",             NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("getWidth",  "()I",  0),
    M("getHeight", "()I",  0),
    M("isMutable", "()Z",  0),
    M("getGraphics", "()L" NJ_C_GRAPHICS ";", 0),
    M("getRGB", "([IIIIIII)V", 0)
};

/* ---- Font ---- */
static const nj_builtin_field font_fields[] = {
    FLD("sCache",   D_OBJARR, NJ_ACC_STATIC),
    FLD("sDefault", D_FONT,   NJ_ACC_STATIC),
    FLD(F_FONT_FACE,  D_INT,  0),
    FLD(F_FONT_STYLE, D_INT,  0),
    FLD(F_FONT_SIZE,  D_INT,  0),
    /* The MIDP face/style/size constants are static finals, filled in by
     * nj_lcdui_late_init() because a builtin class has no ConstantValue. */
    FLD("FACE_SYSTEM",       D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("FACE_MONOSPACED",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("FACE_MONOSPACE",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("FACE_PROPORTIONAL", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("STYLE_PLAIN",       D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("STYLE_BOLD",        D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("STYLE_ITALIC",      D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("STYLE_UNDERLINED",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("SIZE_SMALL",        D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("SIZE_MEDIUM",       D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("SIZE_LARGE",        D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method font_methods[] = {
    M("<init>", "()V", 0),
    M("getFont",          "(I)L" NJ_C_FONT ";",         NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("getFont",          "(III)L" NJ_C_FONT ";",       NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("getDefaultFont",   "()L" NJ_C_FONT ";",          NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("getFace",          "()I", 0),
    M("getStyle",         "()I", 0),
    M("getSize",          "()I", 0),
    M("isPlain",          "()Z", 0),
    M("isBold",           "()Z", 0),
    M("isItalic",         "()Z", 0),
    M("isUnderlined",     "()Z", 0),
    M("getHeight",        "()I", 0),
    M("getBaselinePosition", "()I", 0),
    M("getAscent",        "()I", 0),
    M("getDescent",       "()I", 0),
    M("charWidth",        "(C)I", 0),
    M("charsWidth",       "([CII)I", 0),
    M("stringWidth",      "(Ljava/lang/String;)I", 0),
    M("substringWidth",   "(Ljava/lang/String;II)I", 0)
};

/* ---- Graphics ---- */
static const nj_builtin_field graphics_fields[] = {
    FLD(F_G_TGT,    D_IMAGE, 0),
    FLD(F_G_TX,     D_INT, 0),
    FLD(F_G_TY,     D_INT, 0),
    FLD(F_G_CX,     D_INT, 0),
    FLD(F_G_CY,     D_INT, 0),
    FLD(F_G_CW,     D_INT, 0),
    FLD(F_G_CH,     D_INT, 0),
    FLD(F_G_COLOR,  D_INT, 0),
    FLD(F_G_BLEND,  D_INT, 0),
    FLD(F_G_STROKE, D_INT, 0),
    FLD(F_G_FONT,   D_FONT, 0),
    FLD(F_G_XOR,    D_INT, 0),
    FLD(F_G_XORC,   D_INT, 0),
    /* MIDP 2.0 constants. */
    FLD("HCENTER",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("VCENTER",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LEFT",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("RIGHT",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TOP",      D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("BOTTOM",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("BASELINE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("SOLID",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("DOTTED",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method graphics_methods[] = {
    /*
     * Two constructors.  (Image) is the one Image.getGraphics() and the paint
     * machinery use.  ()V exists because a Graphics is a serialised nj_gfx and
     * the game package builds one field by field for a Canvas buffer; it leaves
     * gTarget null, which means "the display".
     */
    M("<init>", "(L" NJ_C_IMAGE ";)V", 0),
    M("<init>", "()V", 0),
    M("translate",      "(II)V", 0),
    M("getTranslateX",  "()I", 0),
    M("getTranslateY",  "()I", 0),
    M("setClip",        "(IIII)V", 0),
    M("clipRect",       "(IIII)V", 0),
    M("getClipX",       "()I", 0),
    M("getClipY",       "()I", 0),
    M("getClipWidth",   "()I", 0),
    M("getClipHeight",  "()I", 0),
    M("setColor",       "(I)V", 0),
    M("setColor",       "(III)V", 0),
    M("getColor",       "()I", 0),
    M("getRedComponent",   "()I", 0),
    M("getGreenComponent", "()I", 0),
    M("getBlueComponent",  "()I", 0),
    M("getAlphaComponent", "()I", 0),
    M("setAlpha",       "(I)V", 0),
    M("getAlpha",       "()I", 0),
    M("getGrayScale",   "()I", 0),
    M("setGrayScale",   "(I)V", 0),
    M("setBlendMode",   "(I)V", 0),
    M("getBlendMode",   "()I", 0),
    M("setStrokeStyle", "(I)V", 0),
    M("getStrokeStyle", "()I", 0),
    M("setFont",        "(L" NJ_C_FONT ";)V", 0),
    M("getFont",        "()L" NJ_C_FONT ";", 0),
    M("setXORMode",     "(Z)V", 0),
    M("setXORMode",     "(L" NJ_C_GRAPHICS ";)V", 0),
    M("drawLine",       "(IIII)V", 0),
    M("drawRect",       "(IIII)V", 0),
    M("fillRect",       "(IIII)V", 0),
    M("drawRoundRect",  "(IIIIII)V", 0),
    M("fillRoundRect",  "(IIIIII)V", 0),
    M("drawArc",        "(IIIIII)V", 0),
    M("fillArc",        "(IIIIII)V", 0),
    M("drawTriangle",   "(IIIIII)V", 0),
    M("fillTriangle",   "(IIIIII)V", 0),
    M("drawString",     "(Ljava/lang/String;III)V", 0),
    M("drawString",     "(Ljava/lang/String;II)V", 0),
    M("drawSubstring",  "(Ljava/lang/String;IIIII)V", 0),
    M("drawChars",      "([CIIIII)V", 0),
    M("drawChar",       "(CIII)V", 0),
    M("drawImage",      "(L" NJ_C_IMAGE ";III)V", 0),
    /* MIDP 2.0: drawRegion(Image, x_src, y_src, w, h, transform, x_dest,
     * y_dest, anchor).  The compile stubs also declare a 10-argument variant;
     * it is accepted and treated as the same operation. */
    M("drawRegion",     "(L" NJ_C_IMAGE ";IIIIIIII)V", 0),
    M("drawRegion",     "(L" NJ_C_IMAGE ";IIIIIIIII)V", 0),
    M("drawRGB",        "([IIIIIIIZ)V", 0),
    M("copyArea",       "(IIIIIII)V", 0),
    M("getDisplayColor", "(I)I", 0),

    /* com.nokia.mid.ui.DirectGraphics, reached through the interface. */
    M("setARGBColor",         "(I)V",   NJ_ACC_PUBLIC),
    M("getNativePixelFormat", "()I",    NJ_ACC_PUBLIC),
    M("drawImage",  "(L" NJ_C_IMAGE ";IIII)V", NJ_ACC_PUBLIC),
    M("fillTriangle", "(IIIIIII)V",     NJ_ACC_PUBLIC),
    M("drawTriangle", "(IIIIIII)V",     NJ_ACC_PUBLIC),
    M("drawPolygon", "([II[IIII)V",     NJ_ACC_PUBLIC),
    M("fillPolygon", "([II[IIII)V",     NJ_ACC_PUBLIC),
    M("drawPixels",  "([SZIIIIIIII)V",  NJ_ACC_PUBLIC),
    M("getPixels",   "([SIIIIIII)V",    NJ_ACC_PUBLIC),
    M("getPixels",      "([IIIIIIII)V", NJ_ACC_PUBLIC),
    M("drawPixels",        "([IZIIIIIIII)V", NJ_ACC_PUBLIC),
    M("drawPixels",        "([B[BIIIIIIII)V", NJ_ACC_PUBLIC),
    M("getPixels",         "([B[BIIIIIII)V",  NJ_ACC_PUBLIC),
    M("getAlphaComponent", "()I",              NJ_ACC_PUBLIC),
};

/* ---- Displayable / Canvas ---- */
/*
 * The paint-target storage lives on DISPLAYABLE, not on Canvas.
 *
 * The frame painter needs somewhere to compose a Form, List, TextBox or Alert
 * before blitting it to the screen, and it used to call the Canvas-scoped
 * accessor for all of them.  On anything that is not a Canvas the field lookup
 * fails, the write goes nowhere, and the painter allocates a fresh
 * screen-sized image EVERY FRAME - 307 KB per frame at 240x320x4.  The heap
 * thrashes, img_alloc eventually fails, nj_midp_paint returns an error and the
 * displayable is never presented at all: a blank screen with no exception
 * anywhere.  That is exactly how maze.jar (whose first screen is a List) failed
 * while every unit test, which renders once or twice, passed.
 */
static const nj_builtin_field displayable_fields[] = {
    FLD(F_C_BUFFER,   D_IMAGE,  0),
    FLD(F_C_WIDTH,    D_INT,    0),
    FLD(F_C_HEIGHT,   D_INT,    0),
    FLD(F_D_TITLE,    D_STR,    0),
    FLD(F_D_TICKER,   D_TICKER, 0),
    FLD(F_D_LISTENER, D_CL,     0),
    FLD(F_D_COMMANDS, D_VECTOR, 0),
    FLD(F_D_FULL,     D_BOOL,   0),
    FLD(F_D_KEYCHAR,  D_INT,    0)
};

static const nj_builtin_method displayable_methods[] = {
    M("<init>",           "()V", 0),
    M("getWidth",         "()I", 0),
    M("getHeight",        "()I", 0),
    M("getTitle",         "()Ljava/lang/String;", 0),
    M("setTitle",         "(Ljava/lang/String;)V", 0),
    M("getTicker",        "()L" NJ_C_TICKER ";", 0),
    M("setTicker",        "(L" NJ_C_TICKER ";)V", 0),
    M("addCommand",       "(L" NJ_C_COMMAND ";)V", 0),
    M("removeCommand",    "(L" NJ_C_COMMAND ";)V", 0),
    M("setCommandListener", "(L" NJ_C_COMMANDLISTENER ";)V", 0),
    M("getCommandListener", "()L" NJ_C_COMMANDLISTENER ";", 0),
    M("isShown",          "()Z", 0),
    M("sizeChanged",      "(II)V", 0),
    /*
     * Canvas declares getKeyName() static (MIDP 2.0); this instance alias is
     * kept so bytecode compiled against a profile that called it virtually
     * still resolves.  Both conventions answer the same native.
     */
    M("getKeyName",       "(I)Ljava/lang/String;", 0),
    M("getKeyChar",       "()I", 0),
    M("setFullScreenMode", "(Z)V", 0),
    M("isFullScreenMode", "()Z", 0)
};

static const nj_builtin_field canvas_fields[] = {
    FLD(F_C_KEYS,    D_INT,   0),
    FLD(NJ_F_C_HELD, D_INT,   0),
    FLD(F_C_VISIBLE, D_BOOL,  0),
    FLD(F_C_PRESSED, D_BOOL,  0),
    FLD(NJ_F_C_ITEMS, D_VECTOR, 0),
    FLD(F_C_SIZEW,   D_INT,   0),
    FLD(F_C_SIZEH,   D_INT,   0),
    FLD("KEY_NUM0",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM1",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM2",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM3",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM4",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM5",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM6",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM7",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM8",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_NUM9",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_STAR",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_POUND",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_UP",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_DOWN",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_LEFT",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_RIGHT",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_FIRE",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_SOFTKEY1", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_SOFTKEY2", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_SOFTKEY3", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("UP",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("DOWN",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LEFT",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("RIGHT", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("FIRE",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("GAME_A", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("GAME_B", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("GAME_C", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("GAME_D", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

/*
 * Canvas declares the event methods ABSTRACT, exactly as MIDP specifies.  A
 * game's subclass overrides them; a Canvas whose paint() is never overridden
 * raises AbstractMethodError instead of quietly drawing nothing.
 */
static const nj_builtin_method canvas_methods[] = {
    M("<init>",            "()V", 0),
    M("paint",             "(L" NJ_C_GRAPHICS ";)V", NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT),
    /*
     * The input callbacks are CONCRETE and empty in MIDP, not abstract.
     *
     * Only paint() is abstract on Canvas.  Declaring these abstract makes a
     * game that handles only, say, keyPressed fail with AbstractMethodError the
     * first time the user presses a key - which is what happened to the second
     * third-party game in the corpus.  A game overriding none of them is
     * perfectly legal and simply ignores input.
     */
    M("keyPressed",        "(I)V", NJ_ACC_PUBLIC),
    M("keyReleased",       "(I)V", NJ_ACC_PUBLIC),
    M("keyRepeated",       "(I)V", NJ_ACC_PUBLIC),
    M("pointerPressed",    "(II)V", NJ_ACC_PUBLIC),
    M("pointerReleased",   "(II)V", NJ_ACC_PUBLIC),
    M("pointerDragged",    "(II)V", NJ_ACC_PUBLIC),
    M("showNotify",        "()V", 0),
    M("hideNotify",        "()V", 0),
    M("drawNotify",        "()V", 0),
    M("getWidth",          "()I", 0),
    M("getHeight",         "()I", 0),
    M("isDoubleBuffered",  "()Z", 0),
    M("hasPointerEvents",  "()Z", 0),
    M("hasPointerMotionEvents", "()Z", 0),
    M("hasRepeatEvents",   "()Z", 0),
    /* MIDP instance methods: consume the receiver and skip it when passing
     * arguments to their native implementations. */
    /* MIDP 2.0 declares these three static; a game that calls
     * Canvas.getGameAction(key) with invokestatic must resolve here. */
    M("getGameAction",     "(I)I", NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("getKeyCode",        "(I)I", NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("getKeyName",        "(I)Ljava/lang/String;", NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    /* The real MIDP declarations are instance methods, and a Canvas subclass
     * that implements an interface through the inherited getGameAction()
     * (Pro Snowboard's `v implements s`) is resolved by name walking the
     * receiver's class chain - which skips statics.  Keep the static entries
     * above for the obfuscated games that emit invokevirtual and rely on the
     * linker's instance-then-static fallback, and add the instance entries
     * here so interface dispatch finds them. */
    M("getGameAction",     "(I)I", NJ_ACC_PUBLIC),
    M("getKeyCode",        "(I)I", NJ_ACC_PUBLIC),
    M("getKeyName",        "(I)Ljava/lang/String;", NJ_ACC_PUBLIC),
    M("repaint",           "()V", 0),
    M("repaint",           "(IIII)V", 0),
    M("serviceRepaints",   "()V", 0),
    M("setFullScreenMode", "(Z)V", 0)
};

/* ---- Command / Ticker ---- */
static const nj_builtin_field command_fields[] = {
    FLD("cmdType",     D_INT, 0),
    FLD("cmdLabel",    D_STR, 0),
    FLD("cmdPriority", D_INT, 0),
    FLD("cmdLongLabel", D_INT, 0),
    FLD("cmdLong",     D_STR, 0),
    FLD("cmdMnemonic", D_INT, 0),
    FLD("SCREEN", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("BACK",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("CANCEL", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("OK",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("HELP",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("STOP",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("EXIT",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("ITEM",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("PRIORITY_1", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("PRIORITY_2", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method command_methods[] = {
    M("<init>", "(Ljava/lang/String;II)V", 0),
    M("<init>", "(Ljava/lang/String;III)V", 0),
    M("<init>", "(Ljava/lang/String;Ljava/lang/String;II)V", 0),
    M("getCommandType", "()I", 0),
    M("getLabel",       "()Ljava/lang/String;", 0),
    M("getLongLabel",   "()Ljava/lang/String;", 0),
    M("getPriority",    "()I", 0),
    M("compareTo",      "(L" NJ_C_COMMAND ";)I", 0)
};

static const nj_builtin_field ticker_fields[] = {
    FLD("tkString", D_STR, 0),
    FLD("tkPhase",  D_INT, 0)
};

static const nj_builtin_method ticker_methods[] = {
    M("<init>",    "(Ljava/lang/String;)V", 0),
    M("getString", "()Ljava/lang/String;", 0),
    M("setString", "(Ljava/lang/String;)V", 0)
};

/* ---- Item and friends ---- */
static const nj_builtin_field item_fields[] = {
    FLD("itLabel",       D_STR,   0),
    FLD("itLayout",      D_INT,   0),
    FLD("itPrefW",       D_INT,   0),
    FLD("itPrefH",       D_INT,   0),
    FLD("itCmdType",     D_INT,   0),
    FLD("itDefaultCmd",  D_CMD,   0),
    FLD("itCmdListener", D_ICL,   0),
    FLD("itOwner",       D_FORM,  0),
    FLD("itImage",       D_IMAGE, 0),
    FLD("itGraphics",    D_GFX,   0),
    FLD("LAYOUT_DEFAULT",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_LEFT",       D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_RIGHT",      D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_CENTER",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_TOP",        D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_BOTTOM",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_VCENTER",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_NEWLINE_BEFORE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_NEWLINE_AFTER",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_SHRINK",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_VSHRINK",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_EXPAND",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_VEXPAND",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_2",          D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method item_methods[] = {
    M("<init>", "()V", 0),
    M("getLabel",       "()Ljava/lang/String;", 0),
    M("setLabel",       "(Ljava/lang/String;)V", 0),
    M("getLayout",      "()I", 0),
    M("setLayout",      "(I)V", 0),
    M("addCommand",     "(L" NJ_C_COMMAND ";)V", 0),
    M("removeCommand",  "(L" NJ_C_COMMAND ";)V", 0),
    M("setItemCommandListener", "(L" NJ_C_ITEMCOMMANDLISTENER ";)V", 0),
    M("getItemCommandListener", "()L" NJ_C_ITEMCOMMANDLISTENER ";", 0),
    M("setPreferredSize", "(II)V", 0),
    M("getMinimumWidth",  "()I", 0),
    M("getMinimumHeight", "()I", 0),
    M("getPreferredWidth",  "()I", 0),
    M("getPreferredHeight", "()I", 0),
    M("notifyStateChanged", "()V", 0),
    M("setDefaultCommand",  "(L" NJ_C_COMMAND ";)V", 0),
    M("getDefaultCommand",  "()L" NJ_C_COMMAND ";", 0),
    /* Rendering contract: abstract, so every Item answers. */
    M("njText",   "()Ljava/lang/String;", NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT),
    M("njHeight", "(I)I",                 NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT),
    M("njSelected", "(I)Ljava/lang/String;", 0)
};

static const nj_builtin_field stringitem_fields[] = {
    FLD("siText", D_STR, 0),
    FLD("siMode", D_INT, 0),
    FLD("siFont", D_FONT, 0),
    FLD("siCmd",  D_CMD, 0),
    FLD("PLAIN",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("HYPERLINK", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("BUTTON",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method stringitem_methods[] = {
    M("<init>", "(Ljava/lang/String;Ljava/lang/String;)V", 0),
    M("<init>", "(Ljava/lang/String;Ljava/lang/String;I)V", 0),
    M("getText", "()Ljava/lang/String;", 0),
    M("getFont", "()L" NJ_C_FONT ";", 0),
    M("setFont", "(L" NJ_C_FONT ";)V", 0),
    M("setText", "(Ljava/lang/String;)V", 0),
    M("getAppearanceMode", "()I", 0),
    M("addCommand",    "(L" NJ_C_COMMAND ";)V", 0),
    M("removeCommand", "(L" NJ_C_COMMAND ";)V", 0),
    M("setItemCommandListener", "(L" NJ_C_ITEMCOMMANDLISTENER ";)V", 0),
    M("getItemCommandListener", "()L" NJ_C_ITEMCOMMANDLISTENER ";", 0),
    M("njText",   "()Ljava/lang/String;", 0),
    M("njHeight", "(I)I", 0)
};

static const nj_builtin_field customitem_fields[] = {
    FLD("ciPrefW",    D_INT,   0),
    FLD("ciPrefH",    D_INT,   0),
    FLD("ciContentW", D_INT,   0),
    FLD("ciContentH", D_INT,   0),
    FLD("ciMods",     D_INT,   0),
    FLD("ciImage",    D_IMAGE, 0),
    FLD("ciGraphics", D_GFX,   0),
    FLD("NONE",               D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TRAVERSE_HORIZONTAL", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TRAVERSE_VERTICAL",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_PRESS",          D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_RELEASE",        D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("KEY_REPEAT",         D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("POINTER_PRESS",      D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("POINTER_RELEASE",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("POINTER_DRAG",       D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method customitem_methods[] = {
    M("<init>", "(Ljava/lang/String;)V", 0),
    M("paint", "(L" NJ_C_GRAPHICS ";II)V", 0),
    M("getPrefContentWidth",  "(I)I", 0),
    M("getPrefContentHeight", "(I)I", 0),
    M("getMinContentWidth",   "()I", 0),
    M("getMinContentHeight",  "()I", 0),
    M("getContentWidth",      "()I", 0),
    M("getContentHeight",     "()I", 0),
    M("sizeChanged", "(II)V", 0),
    M("repaint",     "()V", 0),
    M("invalidate",  "()V", 0),
    M("setPreferredSize", "(II)V", 0),
    M("getInteractionModes", "()I", 0),
    M("traverse", "(III[I)Z", 0),
    M("traverseOut", "()V", 0),
    /* Item.getGameAction() is also exposed by CustomItem in MIDP 2.0. */
    M("getGameAction", "(I)I", NJ_ACC_PUBLIC),
    M("isFocusable", "()Z", 0),
    M("keyPressed",  "(I)V", 0),
    M("keyReleased", "(I)V", 0),
    M("keyRepeated", "(I)V", 0),
    M("pointerPressed",  "(II)V", 0),
    M("pointerReleased", "(II)V", 0),
    M("pointerDragged",  "(II)V", 0),
    /* The Item rendering contract, implemented here for the default base. */
    M("njText",   "()Ljava/lang/String;", 0),
    M("njHeight", "(I)I", 0),
    M("njDraw",   "(L" NJ_C_GRAPHICS ";IIIZ)I", 0)
};

static const nj_builtin_field imageitem_fields[] = {
    FLD("iiImage",  D_IMAGE, 0),
    FLD("iiAlt",    D_STR,   0),
    FLD("iiAlt2",   D_STR,   0),
    FLD("iiLayout", D_INT,   0),
    FLD("iiAppearance", D_INT, 0),
    FLD("LAYOUT_DEFAULT", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_LEFT",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_RIGHT",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_CENTER",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_NEWLINE_BEFORE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("LAYOUT_NEWLINE_AFTER",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method imageitem_methods[] = {
    M("<init>", "(Ljava/lang/String;L" NJ_C_IMAGE ";ILjava/lang/String;)V", 0),
    M("<init>", "(Ljava/lang/String;L" NJ_C_IMAGE ";ILjava/lang/String;I)V", 0),
    M("getImage",   "()L" NJ_C_IMAGE ";", 0),
    M("setImage",   "(L" NJ_C_IMAGE ";)V", 0),
    M("getAltText", "()Ljava/lang/String;", 0),
    M("setAltText", "(Ljava/lang/String;)V", 0),
    M("setLayout",  "(I)V", 0),
    M("getAppearanceMode", "()I", 0),
    M("njText",   "()Ljava/lang/String;", 0),
    M("njHeight", "(I)I", 0)
};

static const nj_builtin_field gauge_fields[] = {
    FLD("gaLabel",       D_STR, 0),
    FLD("gaValue",       D_INT, 0),
    FLD("gaMax",         D_INT, 0),
    FLD("gaInteractive", D_BOOL, 0),
    FLD("INDEFINITE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("CONTINUOUS_IDLE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("INCREMENTAL_IDLE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("CONTINUOUS_RUNNING", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("INCREMENTAL_UPDATING", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method gauge_methods[] = {
    M("<init>", "(Ljava/lang/String;ZII)V", 0),
    M("setValue",    "(I)V", 0),
    M("getValue",    "()I", 0),
    M("setMaxValue", "(I)V", 0),
    M("getMaxValue", "()I", 0),
    M("isInteractive", "()Z", 0),
    M("njText",   "()Ljava/lang/String;", 0),
    M("njHeight", "(I)I", 0)
};

static const nj_builtin_field choicegroup_fields[] = {
    FLD("cgLabel",    D_STR,    0),
    FLD("cgType",     D_INT,    0),
    FLD("cgStrings",  D_STRARR, 0),
    FLD("cgImages",   D_IMGARR, 0),
    FLD("cgSelected", "[Z",     0),
    FLD("cgFont",     D_FONT,   0),
    FLD("cgCount",    D_INT,    0),
    FLD("cgIndex",    D_INT,    0),
    FLD("cgFit",      D_INT,    0),
    FLD("EXCLUSIVE",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("MULTIPLE",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("IMPLICIT",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("POPUP",      D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_DEFAULT", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_ON",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_OFF", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method choicegroup_methods[] = {
    M("<init>", "(Ljava/lang/String;I)V", 0),
    M("<init>", "(Ljava/lang/String;I[Ljava/lang/String;[L" NJ_C_IMAGE ";)V", 0),
    M("append", "(Ljava/lang/String;)I", 0),
    M("append", "(Ljava/lang/String;L" NJ_C_IMAGE ";)I", 0),
    M("append", "(Ljava/lang/String;L" NJ_C_IMAGE ";)V", 0),
    M("insert", "(ILjava/lang/String;)V", 0),
    M("insert", "(ILjava/lang/String;L" NJ_C_IMAGE ";)V", 0),
    M("set",    "(ILjava/lang/String;L" NJ_C_IMAGE ";)V", 0),
    M("delete",    "(I)V", 0),
    M("deleteAll", "()V", 0),
    M("size",      "()I", 0),
    M("getString", "(I)Ljava/lang/String;", 0),
    M("setString", "(ILjava/lang/String;)V", 0),
    M("getImage",  "(I)L" NJ_C_IMAGE ";", 0),
    M("setImage",  "(IL" NJ_C_IMAGE ";)V", 0),
    M("isSelected", "(I)Z", 0),
    M("setSelectedIndex",  "(I)V", 0),
    M("setSelectedIndex",  "(IZ)V", 0),
    M("getSelectedIndex",  "()I", 0),
    M("setSelectedFlags",  "([Z)V", 0),
    M("getSelectedFlags",  "([Z)I", 0),
    M("setFitPolicy", "(I)V", 0),
    M("getFitPolicy", "()I", 0),
    M("setFont", "(IL" NJ_C_FONT ";)V", 0),
    M("getFont", "(I)L" NJ_C_FONT ";", 0),
    M("njText",   "()Ljava/lang/String;", 0),
    M("njHeight", "(I)I", 0)
};

static const nj_builtin_field textfield_fields[] = {
    FLD("tfLabel",       D_STR,   0),
    FLD("tfText",        D_STR,   0),
    FLD("tfChars",       D_CHARR, 0),
    FLD("tfMax",         D_INT,   0),
    FLD("tfConstraints", D_INT,   0),
    FLD("tfCursor",      D_INT,   0),
    FLD("tfSelChar",     D_INT,   0),
    FLD("tfInputMode",   D_INT,   0),
    FLD("tfInputModeName", D_STR, 0),
    FLD("ANY",         D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("EMAILADDR",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("NUMERIC",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("PHONENUMBER", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("URL",         D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("DECIMAL",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("PASSWORD",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("UNEDITABLE",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("SENSITIVE",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("NON_PREDICTIVE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("INITIAL_CAPS_WORD", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("INITIAL_CAPS_SENTENCE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
    /* Declared TWICE here until the constant test caught it.  The lookup
     * returns the first match, so the second got its own static slot and was
     * never written - a field that reads 0 and looks fine. */
};

/*
 * javax.microedition.lcdui.Choice: an INTERFACE whose constants a MIDlet reads
 * directly (Choice.IMPLICIT), which is why it has to exist as a class even
 * though nothing implements it here - List and ChoiceGroup are separate
 * builtins with their own copies of the same numbers.
 */
static const nj_builtin_field choice_fields[] = {
    FLD("EXCLUSIVE",        D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("MULTIPLE",         D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("IMPLICIT",         D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("POPUP",            D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_DEFAULT", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_ON",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_OFF",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method textfield_methods[] = {
    M("<init>", "(Ljava/lang/String;Ljava/lang/String;II)V", 0),
    M("getString",       "()Ljava/lang/String;", 0),
    M("setString",       "(Ljava/lang/String;)V", 0),
    M("getChars",        "([C)I", 0),
    M("setChars",        "([CII)V", 0),
    M("insert",          "([CIII)V", 0),
    M("insert",          "(Ljava/lang/String;I)V", 0),
    M("delete",          "(II)V", 0),
    M("size",            "()I", 0),
    M("getMaxSize",      "()I", 0),
    M("setMaxSize",      "(I)I", 0),
    M("getConstraints",  "()I", 0),
    M("setConstraints",  "(I)V", 0),
    M("setInitialInputMode", "(Ljava/lang/String;)V", 0),
    M("getInitialInputMode", "()Ljava/lang/String;", 0),
    M("njText",   "()Ljava/lang/String;", 0),
    M("njHeight", "(I)I", 0),
    M("getCaretPosition", "()I", 0)
};

static const nj_builtin_field datefield_fields[] = {
    FLD("dfLabel",     D_STR, 0),
    FLD("dfTime",      "J",   0),
    FLD("dfZone",      "Ljava/util/TimeZone;", 0),
    FLD("dfMode",      D_INT, 0),
    FLD("dfInputMode", D_INT, 0),
    FLD("DATE",      D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TIME",      D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("DATE_TIME", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method datefield_methods[] = {
    M("<init>", "(Ljava/lang/String;I)V", 0),
    M("<init>", "(Ljava/lang/String;ILjava/util/TimeZone;)V", 0),
    M("getDate",  "()Ljava/util/Date;", 0),
    M("setDate",  "(Ljava/util/Date;)V", 0),
    M("getTimeZone", "()Ljava/util/TimeZone;", 0),
    M("setTimeZone", "(Ljava/util/TimeZone;)V", 0),
    M("setInputMode", "(I)V", 0),
    M("getInputMode", "()I", 0),
    M("njText",   "()Ljava/lang/String;", 0),
    M("njHeight", "(I)I", 0)
};

static const nj_builtin_field spacer_fields[] = {
    FLD("spW", D_INT, 0),
    FLD("spH", D_INT, 0)
};

static const nj_builtin_method spacer_methods[] = {
    M("<init>", "(II)V", 0),
    M("setMinimumSize", "(II)V", 0),
    M("njText",   "()Ljava/lang/String;", 0),
    M("njHeight", "(I)I", 0)
};

/* ---- Form / List / TextBox ---- */
static const nj_builtin_method form_methods[] = {
    M("<init>", "(Ljava/lang/String;)V", 0),
    M("<init>", "(Ljava/lang/String;[L" NJ_C_ITEM ";)V", 0),
    M("append", "(Ljava/lang/String;)I", 0),
    M("append", "(L" NJ_C_IMAGE ";)I", 0),
    M("append", "(L" NJ_C_ITEM ";)I", 0),
    M("insert", "(ILjava/lang/String;)V", 0),
    M("insert", "(IL" NJ_C_IMAGE ";)V", 0),
    M("insert", "(IL" NJ_C_ITEM ";)V", 0),
    M("delete",    "(I)V", 0),
    M("deleteAll", "()V", 0),
    M("size",      "()I", 0),
    M("get",       "(I)L" NJ_C_ITEM ";", 0),
    M("set",       "(IL" NJ_C_ITEM ";)V", 0),
    M("setItemStateListener", "(L" NJ_C_ITEMSTATELISTENER ";)V", 0)
};

static const nj_builtin_field list_fields[] = {
    FLD("lsType",    D_INT,    0),
    FLD("lsStrings", D_STRARR, 0),
    FLD("lsImages",  D_IMGARR, 0),
    FLD("lsCount",   D_INT,    0),
    FLD("lsIndex",   D_INT,    0),
    FLD("lsFit",     D_INT,    0),
    FLD("lsFont",    D_FONT,   0),
    FLD("lsSelect",  D_CMD,    0),
    FLD("SELECT_COMMAND", D_CMD, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("EXCLUSIVE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("MULTIPLE",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("IMPLICIT",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_DEFAULT", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_ON",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_WRAP_OFF", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method list_methods[] = {
    M("<init>", "(Ljava/lang/String;I)V", 0),
    M("<init>", "(Ljava/lang/String;I[Ljava/lang/String;[L" NJ_C_IMAGE ";)V", 0),
    M("getType", "()I", 0),
    M("append", "(Ljava/lang/String;)I", 0),
    M("append", "(Ljava/lang/String;L" NJ_C_IMAGE ";)I", 0),
    M("insert", "(ILjava/lang/String;)V", 0),
    M("insert", "(ILjava/lang/String;L" NJ_C_IMAGE ";)V", 0),
    M("delete",    "(I)V", 0),
    M("deleteAll", "()V", 0),
    M("size",      "()I", 0),
    M("getString", "(I)Ljava/lang/String;", 0),
    M("setString", "(ILjava/lang/String;)V", 0),
    M("getImage",  "(I)L" NJ_C_IMAGE ";", 0),
    M("setImage",  "(IL" NJ_C_IMAGE ";)V", 0),
    M("getSelectedIndex", "()I", 0),
    M("setSelectedIndex", "(I)V", 0),
    M("setSelectedIndex", "(IZ)V", 0),
    M("isSelected",       "(I)Z", 0),
    M("setSelectedFlags", "([Z)V", 0),
    M("getSelectedFlags", "([Z)I", 0),
    M("set",              "(ILjava/lang/String;L" NJ_C_IMAGE ";)V", 0),
    M("setFitPolicy", "(I)V", 0),
    M("getFitPolicy", "()I", 0),
    M("setFont", "(IL" NJ_C_FONT ";)V", 0),
    M("getFont", "(I)L" NJ_C_FONT ";", 0),
    M("setSelectCommand", "(L" NJ_C_COMMAND ";)V", 0),
    M("getSelectCommand", "()L" NJ_C_COMMAND ";", 0)
};

static const nj_builtin_field textbox_fields[] = {
    FLD("tbText",        D_STR,   0),
    FLD("tbChars",       D_CHARR, 0),
    FLD("tbMax",         D_INT,   0),
    FLD("tbConstraints", D_INT,   0),
    FLD("tbCursor",      D_INT,   0),
    FLD("tbSelChar",     D_INT,   0),
    FLD("tbInputMode",   D_INT,   0),
    FLD("tbInputModeName", D_STR, 0),
    FLD("tbBuffer",      D_IMAGE, 0),
    FLD("ANY",         D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("EMAILADDR",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("NUMERIC",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("PHONENUMBER", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("URL",         D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("DECIMAL",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("PASSWORD",    D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("UNEDITABLE",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("SENSITIVE",   D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("NON_PREDICTIVE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("INITIAL_CAPS_WORD", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("INITIAL_CAPS_SENTENCE", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method textbox_methods[] = {
    M("<init>", "(Ljava/lang/String;Ljava/lang/String;II)V", 0),
    M("getString",       "()Ljava/lang/String;", 0),
    M("setString",       "(Ljava/lang/String;)V", 0),
    M("getChars",        "([C)I", 0),
    M("setChars",        "([CII)V", 0),
    M("insert",          "([CIII)V", 0),
    M("insert",          "(Ljava/lang/String;I)V", 0),
    M("delete",          "(II)V", 0),
    M("size",            "()I", 0),
    M("getMaxSize",      "()I", 0),
    M("setMaxSize",      "(I)I", 0),
    M("getConstraints",  "()I", 0),
    M("setConstraints",  "(I)V", 0),
    M("setInitialInputMode", "(Ljava/lang/String;)V", 0),
    M("setTicker",       "(L" NJ_C_TICKER ";)V", 0),
    M("getTicker",       "()L" NJ_C_TICKER ";", 0),
    M("getCaretPosition", "()I", 0)
};

/* ---- Alert / AlertType ---- */
static const nj_builtin_field alert_fields[] = {
    FLD(F_AL_TYPE,    "L" NJ_C_ALERTTYPE ";", 0),
    FLD(F_AL_STRING,  D_STR,   0),
    FLD(F_AL_IMAGE,   D_IMAGE, 0),
    FLD(F_AL_TIMEOUT, D_INT,   0),
    FLD(F_AL_INDEF,   D_BOOL,  0),
    FLD(AL_F_DEADLINE, D_INT,  0),
    FLD("alIndicator", NJ_C_GAUGE, 0),
    FLD("alBuffer",   D_IMAGE, 0),
    FLD("sDefaultTimeout", D_INT, NJ_ACC_STATIC),
    FLD("FOREVER", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("DISMISS_COMMAND", D_CMD, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method alert_methods[] = {
    M("<init>", "(Ljava/lang/String;)V", 0),
    M("<init>", "(Ljava/lang/String;Ljava/lang/String;L" NJ_C_IMAGE ";L" NJ_C_ALERTTYPE ";)V", 0),
    M("getType",   "()L" NJ_C_ALERTTYPE ";", 0),
    M("setType",   "(L" NJ_C_ALERTTYPE ";)V", 0),
    M("getString", "()Ljava/lang/String;", 0),
    M("setString", "(Ljava/lang/String;)V", 0),
    M("getImage",  "()L" NJ_C_IMAGE ";", 0),
    M("setImage",  "(L" NJ_C_IMAGE ";)V", 0),
    M("getTimeout", "()I", 0),
    M("setTimeout", "(I)V", 0),
    M("getDefaultTimeout", "()I", NJ_ACC_STATIC),
    M("setDefaultTimeout", "(I)V", NJ_ACC_STATIC),
    M("setIndicator", "(L" NJ_C_GAUGE ";)V", 0),
    M("getIndicator", "()L" NJ_C_GAUGE ";", 0)
};

static const nj_builtin_field alerttype_fields[] = {
    FLD("atType", D_INT, 0),
    FLD("INFO",         "L" NJ_C_ALERTTYPE ";", NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("WARNING",      "L" NJ_C_ALERTTYPE ";", NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("ERROR",        "L" NJ_C_ALERTTYPE ";", NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("ALARM",        "L" NJ_C_ALERTTYPE ";", NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("CONFIRMATION", "L" NJ_C_ALERTTYPE ";", NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method alerttype_methods[] = {
    M("<init>", "()V", 0),
    M("<init>", "(I)V", 0),
    M("playSound", "(L" NJ_C_DISPLAY ";)Z", 0),
    M("getTypeName", "(L" NJ_C_ALERTTYPE ";)Ljava/lang/String;", NJ_ACC_STATIC),
    M("getTypeName", "()Ljava/lang/String;", 0)
};

/* ---- Display ---- */
static const nj_builtin_field display_fields[] = {
    FLD(F_DISP_CUR,   D_DISPLAY,  0),
    FLD(F_DISP_ALERT, D_DISPLAY,  0),
    FLD("dpQueue",    D_VECTOR,   0),
    FLD("dpImeFocus", D_ITEM, 0),
    FLD("dpImeSession", D_INT, 0),
    FLD("dpImeSequence", D_INT, 0),
    FLD("dpImeConstraints", D_INT, 0),
    FLD("dpImeMax", D_INT, 0),
    FLD("sDisplay",   D_DISPLAYS, NJ_ACC_STATIC),
    FLD("LIST_ELEMENT",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("TEXT_ELEMENT",  D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("IMAGE_ELEMENT", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    /* The six parts of the screen getColor() can be asked about. */
    FLD("COLOR_BACKGROUND",             D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("COLOR_FOREGROUND",             D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("COLOR_HIGHLIGHTED_BACKGROUND", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("COLOR_HIGHLIGHTED_FOREGROUND", D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("COLOR_BORDER",                 D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL),
    FLD("COLOR_HIGHLIGHTED_BORDER",     D_INT, NJ_ACC_STATIC | NJ_ACC_FINAL)
};

static const nj_builtin_method display_methods[] = {
    M("<init>", "()V", 0),
    M("getDisplay", "(Ljavax/microedition/midlet/MIDlet;)L" NJ_C_DISPLAY ";",
      NJ_ACC_STATIC | NJ_ACC_PUBLIC),
    M("setCurrent", "(L" NJ_C_DISPLAYABLE ";)V", 0),
    M("setCurrent", "(L" NJ_C_ALERT ";L" NJ_C_DISPLAYABLE ";)V", 0),
    M("setCurrentItem", "(L" NJ_C_ITEM ";)V", 0),
    M("getCurrent", "()L" NJ_C_DISPLAYABLE ";", 0),
    M("callSerially", "(Ljava/lang/Runnable;)V", 0),
    /* static (MIDP) and instance (the compile stubs) spellings of the same
     * device queries; the VM resolves whichever form the caller emitted. */
    M("isColor",     "()Z", NJ_ACC_STATIC),
    M("isColor",     "()Z", 0),
    M("numColors",   "()I", NJ_ACC_STATIC),
    M("numColors",   "()I", 0),
    M("numAlphaLevels", "()I", NJ_ACC_STATIC),
    M("numAlphaLevels", "()I", 0),
    M("flashBacklight", "(I)Z", NJ_ACC_STATIC),
    M("flashBacklight", "(I)V", 0),
    M("vibrate",     "(I)Z", NJ_ACC_STATIC),
    M("vibrate",     "(I)Z", 0),
    M("getBestImageWidth",  "(I)I", 0),
    M("getBestImageHeight", "(I)I", 0),
    /* MIDP 2.0 colour queries.  getColor is also declared in the boolean shape
     * some stubs emit, so the VM resolves whichever form the caller wrote. */
    M("getColor",       "(I)I", 0),
    M("getColor",       "(I)Z", 0),
    M("getBorderStyle", "(Z)I", 0)
};

/* ---- Screen: the abstract parent of the "content" Displayables ---- */
/*
 * The item storage lives on Screen rather than on Form, because Form, List and
 * TextBox all need it and List is NOT a Form in MIDP.  Declaring it here means
 * one field object, one offset, and a Form-relative lookup that finds the same
 * slot for every kind of screen.
 */
static const nj_builtin_field screen_fields[] = {
    FLD("fmItems",   D_ITEMARR, 0),
    FLD("fmCount",   D_INT,     0),
    FLD("fmIndex",   D_INT,     0),
    FLD("fmScroll",  D_INT,     0),
    FLD("fmItemListener", D_ISL, 0),
    FLD("fmBuffer",  D_IMAGE,   0)
};

static const nj_builtin_method screen_methods[] = {
    M("<init>", "()V", 0)
};

NJFN(screen_init)
{
    return d_init(vm, th, args, ret);
}

/* ---- interfaces: declared abstract, no natives ---- */
static const nj_builtin_method commandlistener_methods[] = {
    M("commandAction",
      "(L" NJ_C_COMMAND ";L" NJ_C_DISPLAYABLE ";)V",
      NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT)
};

static const nj_builtin_method itemcommandlistener_methods[] = {
    M("commandAction", "(L" NJ_C_COMMAND ";L" NJ_C_ITEM ";)V",
      NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT)
};

static const nj_builtin_method itemstatelistener_methods[] = {
    M("itemStateChanged", "(L" NJ_C_ITEM ";)V",
      NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT)
};

#define NJ_LCDUI_N(a) (nj_u2)(sizeof(a) / sizeof((a)[0]))

const nj_builtin_class nj_lib_lcdui_classes[] = {
    { "javax/microedition/lcdui/Choice", NULL,
      NJ_ACC_PUBLIC | NJ_ACC_INTERFACE | NJ_ACC_ABSTRACT,
      choice_fields,
      (nj_u2)(sizeof(choice_fields) / sizeof(choice_fields[0])),
      NULL, 0u },
    { NJ_C_DISPLAYABLE, "java/lang/Object", NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT,
      displayable_fields, NJ_LCDUI_N(displayable_fields),
      displayable_methods, NJ_LCDUI_N(displayable_methods) },
    { "javax/microedition/lcdui/Screen", NJ_C_DISPLAYABLE,
      NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT,
      screen_fields, NJ_LCDUI_N(screen_fields),
      screen_methods, NJ_LCDUI_N(screen_methods) },
    { NJ_C_CANVAS, NJ_C_DISPLAYABLE, NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT,
      canvas_fields, NJ_LCDUI_N(canvas_fields),
      canvas_methods, NJ_LCDUI_N(canvas_methods) },
    { NJ_C_GRAPHICS, "java/lang/Object", NJ_ACC_PUBLIC,
      graphics_fields, NJ_LCDUI_N(graphics_fields),
      graphics_methods, NJ_LCDUI_N(graphics_methods) },
    { NJ_C_IMAGE, "java/lang/Object", NJ_ACC_PUBLIC,
      image_fields, NJ_LCDUI_N(image_fields),
      image_methods, NJ_LCDUI_N(image_methods) },
    { NJ_C_FONT, "java/lang/Object", NJ_ACC_PUBLIC | NJ_ACC_FINAL,
      font_fields, NJ_LCDUI_N(font_fields),
      font_methods, NJ_LCDUI_N(font_methods) },
    { NJ_C_COMMAND, "java/lang/Object", NJ_ACC_PUBLIC,
      command_fields, NJ_LCDUI_N(command_fields),
      command_methods, NJ_LCDUI_N(command_methods) },
    { NJ_C_TICKER, "java/lang/Object", NJ_ACC_PUBLIC,
      ticker_fields, NJ_LCDUI_N(ticker_fields),
      ticker_methods, NJ_LCDUI_N(ticker_methods) },
    { NJ_C_ALERT, "javax/microedition/lcdui/Screen", NJ_ACC_PUBLIC,
      alert_fields, NJ_LCDUI_N(alert_fields),
      alert_methods, NJ_LCDUI_N(alert_methods) },
    { NJ_C_ALERTTYPE, "java/lang/Object", NJ_ACC_PUBLIC,
      alerttype_fields, NJ_LCDUI_N(alerttype_fields),
      alerttype_methods, NJ_LCDUI_N(alerttype_methods) },
    { NJ_C_FORM, "javax/microedition/lcdui/Screen", NJ_ACC_PUBLIC,
      NULL, 0u, form_methods, NJ_LCDUI_N(form_methods) },
    { NJ_C_LIST, "javax/microedition/lcdui/Screen", NJ_ACC_PUBLIC,
      list_fields, NJ_LCDUI_N(list_fields),
      list_methods, NJ_LCDUI_N(list_methods) },
    { NJ_C_TEXTBOX, "javax/microedition/lcdui/Screen", NJ_ACC_PUBLIC,
      textbox_fields, NJ_LCDUI_N(textbox_fields),
      textbox_methods, NJ_LCDUI_N(textbox_methods) },
    { NJ_C_ITEM, "java/lang/Object", NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT,
      item_fields, NJ_LCDUI_N(item_fields),
      item_methods, NJ_LCDUI_N(item_methods) },
    { NJ_C_CUSTOMITEM, NJ_C_ITEM, NJ_ACC_PUBLIC,
      customitem_fields, NJ_LCDUI_N(customitem_fields),
      customitem_methods, NJ_LCDUI_N(customitem_methods) },
    { NJ_C_STRINGITEM, NJ_C_ITEM, NJ_ACC_PUBLIC,
      stringitem_fields, NJ_LCDUI_N(stringitem_fields),
      stringitem_methods, NJ_LCDUI_N(stringitem_methods) },
    { NJ_C_IMAGEITEM, NJ_C_ITEM, NJ_ACC_PUBLIC,
      imageitem_fields, NJ_LCDUI_N(imageitem_fields),
      imageitem_methods, NJ_LCDUI_N(imageitem_methods) },
    { NJ_C_GAUGE, NJ_C_ITEM, NJ_ACC_PUBLIC,
      gauge_fields, NJ_LCDUI_N(gauge_fields),
      gauge_methods, NJ_LCDUI_N(gauge_methods) },
    { NJ_C_CHOICEGROUP, NJ_C_ITEM, NJ_ACC_PUBLIC,
      choicegroup_fields, NJ_LCDUI_N(choicegroup_fields),
      choicegroup_methods, NJ_LCDUI_N(choicegroup_methods) },
    { NJ_C_TEXTFIELD, NJ_C_ITEM, NJ_ACC_PUBLIC,
      textfield_fields, NJ_LCDUI_N(textfield_fields),
      textfield_methods, NJ_LCDUI_N(textfield_methods) },
    { NJ_C_DATEFIELD, NJ_C_ITEM, NJ_ACC_PUBLIC,
      datefield_fields, NJ_LCDUI_N(datefield_fields),
      datefield_methods, NJ_LCDUI_N(datefield_methods) },
    { NJ_C_SPACER, NJ_C_ITEM, NJ_ACC_PUBLIC,
      spacer_fields, NJ_LCDUI_N(spacer_fields),
      spacer_methods, NJ_LCDUI_N(spacer_methods) },
    { NJ_C_DISPLAY, "java/lang/Object", NJ_ACC_PUBLIC | NJ_ACC_FINAL,
      display_fields, NJ_LCDUI_N(display_fields),
      display_methods, NJ_LCDUI_N(display_methods) },
    { NJ_C_COMMANDLISTENER, NULL, NJ_ACC_PUBLIC | NJ_ACC_INTERFACE | NJ_ACC_ABSTRACT,
      NULL, 0u, commandlistener_methods, NJ_LCDUI_N(commandlistener_methods) },
    { NJ_C_ITEMCOMMANDLISTENER, NULL, NJ_ACC_PUBLIC | NJ_ACC_INTERFACE | NJ_ACC_ABSTRACT,
      NULL, 0u, itemcommandlistener_methods, NJ_LCDUI_N(itemcommandlistener_methods) },
    { NJ_C_ITEMSTATELISTENER, NULL, NJ_ACC_PUBLIC | NJ_ACC_INTERFACE | NJ_ACC_ABSTRACT,
      NULL, 0u, itemstatelistener_methods, NJ_LCDUI_N(itemstatelistener_methods) }
};
const int nj_lib_lcdui_class_count =
    (int)(sizeof(nj_lib_lcdui_classes) / sizeof(nj_lib_lcdui_classes[0]));

const nj_native_entry nj_lib_lcdui_table[] = {
    { "javax/microedition/lcdui/Screen", "<init>", "()V", screen_init },
    { NJ_C_IMAGE, "<init>", "()V", no_public_constructor },
    { NJ_C_IMAGE, "createImage", "(II)L" NJ_C_IMAGE ";", img_createImage_wh },
    { NJ_C_IMAGE, "createImage", "(L" NJ_C_IMAGE ";)L" NJ_C_IMAGE ";", img_createImage_copy },
    { NJ_C_IMAGE, "createImage", "(IIIIII)L" NJ_C_IMAGE ";", img_createImage_sixints },
    { NJ_C_IMAGE, "createImage", "(L" NJ_C_IMAGE ";IIIII)L" NJ_C_IMAGE ";", img_createImage_img },
    { NJ_C_IMAGE, "createImage", "([BII)L" NJ_C_IMAGE ";", img_createImage_bytes3 },
    { NJ_C_IMAGE, "createImage", "(Ljava/io/InputStream;)L" NJ_C_IMAGE ";", img_createImage_stream },
    { NJ_C_IMAGE, "createImage", "([BIII)L" NJ_C_IMAGE ";", img_createImage_bytes },
    { NJ_C_IMAGE, "createImage", "(Ljava/lang/String;)L" NJ_C_IMAGE ";", img_createImage_name },
    { NJ_C_IMAGE, "createRGBImage", "([IIIZ)L" NJ_C_IMAGE ";", img_createRGBImage },
    { NJ_C_IMAGE, "getWidth", "()I", img_getWidth },
    { NJ_C_IMAGE, "getHeight", "()I", img_getHeight },
    { NJ_C_IMAGE, "isMutable", "()Z", img_isMutable },
    { NJ_C_IMAGE, "getGraphics", "()L" NJ_C_GRAPHICS ";", img_getGraphics },
    { NJ_C_IMAGE, "getRGB", "([IIIIIII)V", img_getRGB },

    { NJ_C_FONT, "<init>", "()V", no_public_constructor },
    { NJ_C_FONT, "getFont", "(I)L" NJ_C_FONT ";", font_getFontStatic1 },
    { NJ_C_FONT, "getFont", "(III)L" NJ_C_FONT ";", font_getFontStatic3 },
    { NJ_C_FONT, "getDefaultFont", "()L" NJ_C_FONT ";", font_getDefaultFont },
    { NJ_C_FONT, "getFace", "()I", font_getFace },
    { NJ_C_FONT, "getStyle", "()I", font_getStyle },
    { NJ_C_FONT, "getSize", "()I", font_getSize },
    { NJ_C_FONT, "isPlain", "()Z", font_isPlain },
    { NJ_C_FONT, "isBold", "()Z", font_isBold },
    { NJ_C_FONT, "isItalic", "()Z", font_isItalic },
    { NJ_C_FONT, "isUnderlined", "()Z", font_isUnderlined },
    { NJ_C_FONT, "getHeight", "()I", font_getHeight },
    { NJ_C_FONT, "getBaselinePosition", "()I", font_getBaselinePosition },
    { NJ_C_FONT, "getAscent", "()I", font_getAscent },
    { NJ_C_FONT, "getDescent", "()I", font_getDescent },
    { NJ_C_FONT, "charWidth", "(C)I", font_charWidth },
    { NJ_C_FONT, "charsWidth", "([CII)I", font_charsWidth },
    { NJ_C_FONT, "stringWidth", "(Ljava/lang/String;)I", font_stringWidth },
    { NJ_C_FONT, "substringWidth", "(Ljava/lang/String;II)I", font_substringWidth },

    { NJ_C_GRAPHICS, "<init>", "(L" NJ_C_IMAGE ";)V", g_init },
    { NJ_C_GRAPHICS, "<init>", "()V", g_init_noarg },
    { NJ_C_GRAPHICS, "translate", "(II)V", g_translate },
    { NJ_C_GRAPHICS, "getTranslateX", "()I", g_getTranslateX },
    { NJ_C_GRAPHICS, "getTranslateY", "()I", g_getTranslateY },
    { NJ_C_GRAPHICS, "setClip", "(IIII)V", g_setClip },
    { NJ_C_GRAPHICS, "clipRect", "(IIII)V", g_clipRect },
    { NJ_C_GRAPHICS, "getClipX", "()I", g_getClipX },
    { NJ_C_GRAPHICS, "getClipY", "()I", g_getClipY },
    { NJ_C_GRAPHICS, "getClipWidth", "()I", g_getClipWidth },
    { NJ_C_GRAPHICS, "getClipHeight", "()I", g_getClipHeight },
    { NJ_C_GRAPHICS, "setColor", "(I)V", g_setColor },
    { NJ_C_GRAPHICS, "setColor", "(III)V", g_setColorRGB },
    { NJ_C_GRAPHICS, "getColor", "()I", g_getColor },
    { NJ_C_GRAPHICS, "getDisplayColor", "(I)I", g_getDisplayColor },
    { NJ_C_GRAPHICS, "getRedComponent", "()I", g_getRedComponent },
    { NJ_C_GRAPHICS, "getGreenComponent", "()I", g_getGreenComponent },
    { NJ_C_GRAPHICS, "getBlueComponent", "()I", g_getBlueComponent },
    { NJ_C_GRAPHICS, "getAlphaComponent", "()I", g_getAlphaComponent },
    { NJ_C_GRAPHICS, "setAlpha", "(I)V", g_setAlpha },
    { NJ_C_GRAPHICS, "getAlpha", "()I", g_getAlpha },
    { NJ_C_GRAPHICS, "getGrayScale", "()I", g_getGrayScale },
    { NJ_C_GRAPHICS, "setGrayScale", "(I)V", g_setGrayScale },
    { NJ_C_GRAPHICS, "setBlendMode", "(I)V", g_setBlendMode },
    { NJ_C_GRAPHICS, "getBlendMode", "()I", g_getBlendMode },
    { NJ_C_GRAPHICS, "setStrokeStyle", "(I)V", g_setStrokeStyle },
    { NJ_C_GRAPHICS, "getStrokeStyle", "()I", g_getStrokeStyle },
    { NJ_C_GRAPHICS, "setFont", "(L" NJ_C_FONT ";)V", g_setFont },
    { NJ_C_GRAPHICS, "getFont", "()L" NJ_C_FONT ";", g_getFont },
    { NJ_C_GRAPHICS, "setXORMode", "(Z)V", g_setXORModeFlag },
    { NJ_C_GRAPHICS, "setXORMode", "(L" NJ_C_GRAPHICS ";)V", g_setXORMode },
    { NJ_C_GRAPHICS, "drawLine", "(IIII)V", g_drawLine },
    { NJ_C_GRAPHICS, "drawRect", "(IIII)V", g_drawRect },
    { NJ_C_GRAPHICS, "fillRect", "(IIII)V", g_fillRect },
    { NJ_C_GRAPHICS, "setARGBColor",         "(I)V",   dg_setARGBColor },
    { NJ_C_GRAPHICS, "getNativePixelFormat", "()I",    dg_getNativePixelFormat },
    { NJ_C_GRAPHICS, "drawImage", "(L" NJ_C_IMAGE ";IIII)V", dg_drawImage },
    { NJ_C_GRAPHICS, "fillTriangle", "(IIIIIII)V", dg_fillTriangle },
    { NJ_C_GRAPHICS, "drawTriangle", "(IIIIIII)V", dg_drawTriangle },
    { NJ_C_GRAPHICS, "drawPolygon", "([II[IIII)V", dg_drawPolygon },
    { NJ_C_GRAPHICS, "fillPolygon", "([II[IIII)V", dg_fillPolygon },
    { NJ_C_GRAPHICS, "drawPixels",  "([SZIIIIIIII)V", dg_drawPixels },
    { NJ_C_GRAPHICS, "getPixels",   "([SIIIIIII)V",   dg_getPixels },
    { NJ_C_GRAPHICS, "getPixels",   "([IIIIIIII)V",   dg_getPixelsInt },
    { NJ_C_GRAPHICS, "drawPixels",  "([IZIIIIIIII)V", dg_drawPixelsInt },
    { NJ_C_GRAPHICS, "drawPixels",  "([B[BIIIIIIII)V", dg_drawPixelsBytes },
    { NJ_C_GRAPHICS, "getPixels",   "([B[BIIIIIII)V",  dg_getPixelsBytes },
    { NJ_C_GRAPHICS, "getAlphaComponent", "()I",       dg_getAlphaComponent },
    { NJ_C_GRAPHICS, "drawRoundRect", "(IIIIII)V", g_drawRoundRect },
    { NJ_C_GRAPHICS, "fillRoundRect", "(IIIIII)V", g_fillRoundRect },
    { NJ_C_GRAPHICS, "drawArc", "(IIIIII)V", g_drawArc },
    { NJ_C_GRAPHICS, "fillArc", "(IIIIII)V", g_fillArc },
    { NJ_C_GRAPHICS, "drawTriangle", "(IIIIII)V", g_drawTriangle },
    { NJ_C_GRAPHICS, "fillTriangle", "(IIIIII)V", g_fillTriangle },
    { NJ_C_GRAPHICS, "drawString", "(Ljava/lang/String;III)V", g_drawString },
    { NJ_C_GRAPHICS, "drawString", "(Ljava/lang/String;II)V", g_drawString3 },
    { NJ_C_GRAPHICS, "drawSubstring", "(Ljava/lang/String;IIIII)V", g_drawSubstring },
    { NJ_C_GRAPHICS, "drawChars", "([CIIIII)V", g_drawChars },
    { NJ_C_GRAPHICS, "drawChar", "(CIII)V", g_drawChar },
    { NJ_C_GRAPHICS, "drawImage", "(L" NJ_C_IMAGE ";III)V", g_drawImage },
    { NJ_C_GRAPHICS, "drawRegion", "(L" NJ_C_IMAGE ";IIIIIIII)V", g_drawRegion },
    { NJ_C_GRAPHICS, "drawRegion", "(L" NJ_C_IMAGE ";IIIIIIIII)V", g_drawRegion },
    { NJ_C_GRAPHICS, "drawRGB", "([IIIIIIIZ)V", g_drawRGB },
    { NJ_C_GRAPHICS, "copyArea", "(IIIIIII)V", g_copyArea },

    { NJ_C_DISPLAYABLE, "<init>", "()V", d_init },
    { NJ_C_DISPLAYABLE, "getWidth", "()I", d_getWidth },
    { NJ_C_DISPLAYABLE, "getHeight", "()I", d_getHeight },
    { NJ_C_DISPLAYABLE, "getTitle", "()Ljava/lang/String;", d_getTitle },
    { NJ_C_DISPLAYABLE, "setTitle", "(Ljava/lang/String;)V", d_setTitle },
    { NJ_C_DISPLAYABLE, "getTicker", "()L" NJ_C_TICKER ";", d_getTicker },
    { NJ_C_DISPLAYABLE, "setTicker", "(L" NJ_C_TICKER ";)V", d_setTicker },
    { NJ_C_DISPLAYABLE, "addCommand", "(L" NJ_C_COMMAND ";)V", d_addCommand },
    { NJ_C_DISPLAYABLE, "removeCommand", "(L" NJ_C_COMMAND ";)V", d_removeCommand },
    { NJ_C_DISPLAYABLE, "setCommandListener", "(L" NJ_C_COMMANDLISTENER ";)V", d_setCommandListener },
    { NJ_C_DISPLAYABLE, "getCommandListener", "()L" NJ_C_COMMANDLISTENER ";", d_getCommandListener },
    { NJ_C_DISPLAYABLE, "isShown", "()Z", d_isShown },
    { NJ_C_DISPLAYABLE, "sizeChanged", "(II)V", d_sizeChanged },
    { NJ_C_DISPLAYABLE, "getKeyName", "(I)Ljava/lang/String;", d_getKeyName },
    { NJ_C_DISPLAYABLE, "getKeyChar", "()I", d_getKeyChar },
    { NJ_C_DISPLAYABLE, "setFullScreenMode", "(Z)V", d_setFullScreenMode },
    { NJ_C_DISPLAYABLE, "isFullScreenMode", "()Z", d_isFullScreenMode },

    { NJ_C_CANVAS, "<init>", "()V", c_init },
    { NJ_C_CANVAS, "showNotify", "()V", c_visibility_notify },
    { NJ_C_CANVAS, "hideNotify", "()V", c_visibility_notify },
    { NJ_C_CANVAS, "drawNotify", "()V", c_visibility_notify },
    { NJ_C_CANVAS, "keyPressed",      "(I)V",  canvas_noop_i },
    { NJ_C_CANVAS, "keyReleased",     "(I)V",  canvas_noop_i },
    { NJ_C_CANVAS, "keyRepeated",     "(I)V",  canvas_noop_i },
    { NJ_C_CANVAS, "pointerPressed",  "(II)V", canvas_noop_ii },
    { NJ_C_CANVAS, "pointerReleased", "(II)V", canvas_noop_ii },
    { NJ_C_CANVAS, "pointerDragged",  "(II)V", canvas_noop_ii },
    { NJ_C_CANVAS, "getWidth", "()I", c_getWidth },
    { NJ_C_CANVAS, "getHeight", "()I", c_getHeight },
    { NJ_C_CANVAS, "isDoubleBuffered", "()Z", c_isDoubleBuffered },
    { NJ_C_CANVAS, "hasPointerEvents", "()Z", c_hasPointerEvents },
    { NJ_C_CANVAS, "hasPointerMotionEvents", "()Z", c_hasPointerMotionEvents },
    { NJ_C_CANVAS, "hasRepeatEvents", "()Z", c_hasRepeatEvents },
    { NJ_C_CANVAS, "getGameAction", "(I)I", c_getGameAction },
    { NJ_C_CANVAS, "getKeyCode", "(I)I", c_getKeyCode },
    { NJ_C_CANVAS, "getKeyName", "(I)Ljava/lang/String;", c_getKeyName },
    { NJ_C_CANVAS, "repaint", "()V", c_repaint_all },
    { NJ_C_CANVAS, "repaint", "(IIII)V", c_repaint },
    { NJ_C_CANVAS, "serviceRepaints", "()V", c_serviceRepaints },
    { NJ_C_CANVAS, "setFullScreenMode", "(Z)V", c_setFullScreenMode },

    { NJ_C_COMMAND, "<init>", "(Ljava/lang/String;II)V", cmd_init },
    { NJ_C_COMMAND, "<init>", "(Ljava/lang/String;III)V", cmd_init_long },
    { NJ_C_COMMAND, "getCommandType", "()I", cmd_getCommandType },
    { NJ_C_COMMAND, "getLabel", "()Ljava/lang/String;", cmd_getLabel },
    { NJ_C_COMMAND, "getLongLabel", "()Ljava/lang/String;", cmd_getLongLabel },
    { NJ_C_COMMAND, "getPriority", "()I", cmd_getPriority },
    { NJ_C_COMMAND, "compareTo", "(L" NJ_C_COMMAND ";)I", cmd_compareTo },
    { NJ_C_COMMAND, "<init>", "(Ljava/lang/String;Ljava/lang/String;II)V", cmd_init_labels },

    { NJ_C_TICKER, "<init>", "(Ljava/lang/String;)V", ticker_init },
    { NJ_C_TICKER, "getString", "()Ljava/lang/String;", ticker_getString },
    { NJ_C_TICKER, "setString", "(Ljava/lang/String;)V", ticker_setString },

    { NJ_C_ITEM, "<init>", "()V", item_init },
    { NJ_C_ITEM, "getLabel", "()Ljava/lang/String;", item_getLabel },
    { NJ_C_ITEM, "setLabel", "(Ljava/lang/String;)V", item_setLabel },
    { NJ_C_ITEM, "getLayout", "()I", item_getLayout },
    { NJ_C_ITEM, "setLayout", "(I)V", item_setLayout },
    { NJ_C_ITEM, "addCommand", "(L" NJ_C_COMMAND ";)V", item_addCommand },
    { NJ_C_ITEM, "removeCommand", "(L" NJ_C_COMMAND ";)V", item_removeCommand },
    { NJ_C_ITEM, "setItemCommandListener", "(L" NJ_C_ITEMCOMMANDLISTENER ";)V", item_setItemCommandListener },
    { NJ_C_ITEM, "getItemCommandListener", "()L" NJ_C_ITEMCOMMANDLISTENER ";", item_getItemCommandListener },
    { NJ_C_ITEM, "setPreferredSize", "(II)V", item_setPreferredSize },
    { NJ_C_ITEM, "getMinimumWidth", "()I", item_getMinimumWidth },
    { NJ_C_ITEM, "getMinimumHeight", "()I", item_getMinimumHeight },
    { NJ_C_ITEM, "getPreferredWidth", "()I", item_getPreferredWidth },
    { NJ_C_ITEM, "getPreferredHeight", "()I", item_getPreferredHeight },
    { NJ_C_ITEM, "notifyStateChanged", "()V", item_notifyStateChanged },
    { NJ_C_ITEM, "setDefaultCommand", "(L" NJ_C_COMMAND ";)V", item_setDefaultCommand },
    { NJ_C_ITEM, "getDefaultCommand", "()L" NJ_C_COMMAND ";", item_getDefaultCommand },
    { NJ_C_ITEM, "njText", "()Ljava/lang/String;", item_njText },
    { NJ_C_ITEM, "njHeight", "(I)I", item_njHeight },
    { NJ_C_ITEM, "njSelected", "(I)Ljava/lang/String;", item_njSelected },
    { NJ_C_CUSTOMITEM, "<init>", "(Ljava/lang/String;)V", ci_init },
    { NJ_C_CUSTOMITEM, "paint", "(L" NJ_C_GRAPHICS ";II)V", ci_paint },
    { NJ_C_CUSTOMITEM, "getPrefContentWidth",  "(I)I", ci_getPrefContentWidth },
    { NJ_C_CUSTOMITEM, "getPrefContentHeight", "(I)I", ci_getPrefContentHeight },
    { NJ_C_CUSTOMITEM, "getMinContentWidth",   "()I", ci_getMinContentWidth },
    { NJ_C_CUSTOMITEM, "getMinContentHeight",  "()I", ci_getMinContentHeight },
    { NJ_C_CUSTOMITEM, "getContentWidth",      "()I", ci_getContentWidth },
    { NJ_C_CUSTOMITEM, "getContentHeight",     "()I", ci_getContentHeight },
    { NJ_C_CUSTOMITEM, "sizeChanged", "(II)V", ci_sizeChanged },
    { NJ_C_CUSTOMITEM, "repaint",     "()V", ci_repaint },
    { NJ_C_CUSTOMITEM, "invalidate",  "()V", ci_invalidate },
    { NJ_C_CUSTOMITEM, "setPreferredSize", "(II)V", ci_setPreferredSize },
    { NJ_C_CUSTOMITEM, "getInteractionModes", "()I", ci_getInteractionModes },
    { NJ_C_CUSTOMITEM, "traverse", "(III[I)Z", ci_traverse },
    { NJ_C_CUSTOMITEM, "traverseOut", "()V", ci_traverseOut },
    { NJ_C_CUSTOMITEM, "getGameAction", "(I)I", ci_getGameAction },
    { NJ_C_CUSTOMITEM, "isFocusable", "()Z", ci_isFocusable },
    { NJ_C_CUSTOMITEM, "keyPressed",  "(I)V", ci_keyPressed },
    { NJ_C_CUSTOMITEM, "keyReleased", "(I)V", ci_keyReleased },
    { NJ_C_CUSTOMITEM, "keyRepeated", "(I)V", ci_keyRepeated },
    { NJ_C_CUSTOMITEM, "pointerPressed",  "(II)V", ci_pointerPressed },
    { NJ_C_CUSTOMITEM, "pointerReleased", "(II)V", ci_pointerReleased },
    { NJ_C_CUSTOMITEM, "pointerDragged",  "(II)V", ci_pointerDragged },
    { NJ_C_CUSTOMITEM, "njText",   "()Ljava/lang/String;", ci_njText },
    { NJ_C_CUSTOMITEM, "njHeight", "(I)I", ci_njHeight },
    { NJ_C_CUSTOMITEM, "njDraw", "(L" NJ_C_GRAPHICS ";IIIZ)I", ci_njDraw },

    { NJ_C_STRINGITEM, "<init>", "(Ljava/lang/String;Ljava/lang/String;)V", si_init },
    { NJ_C_STRINGITEM, "<init>", "(Ljava/lang/String;Ljava/lang/String;I)V", si_init_mode },
    { NJ_C_STRINGITEM, "getFont", "()L" NJ_C_FONT ";", si_getFont },
    { NJ_C_STRINGITEM, "setFont", "(L" NJ_C_FONT ";)V", si_setFont },
    { NJ_C_STRINGITEM, "getText", "()Ljava/lang/String;", si_getText },
    { NJ_C_STRINGITEM, "setText", "(Ljava/lang/String;)V", si_setText },
    { NJ_C_STRINGITEM, "getAppearanceMode", "()I", si_getAppearanceMode },
    { NJ_C_STRINGITEM, "addCommand", "(L" NJ_C_COMMAND ";)V", si_addCommand },
    { NJ_C_STRINGITEM, "removeCommand", "(L" NJ_C_COMMAND ";)V", si_removeCommand },
    { NJ_C_STRINGITEM, "setItemCommandListener", "(L" NJ_C_ITEMCOMMANDLISTENER ";)V", si_setItemCommandListener },
    { NJ_C_STRINGITEM, "getItemCommandListener", "()L" NJ_C_ITEMCOMMANDLISTENER ";", item_getItemCommandListener },
    { NJ_C_STRINGITEM, "njText", "()Ljava/lang/String;", si_njText },
    { NJ_C_STRINGITEM, "njHeight", "(I)I", si_njHeight },

    { NJ_C_IMAGEITEM, "<init>", "(Ljava/lang/String;L" NJ_C_IMAGE ";ILjava/lang/String;)V", ii_init },
    { NJ_C_IMAGEITEM, "getImage", "()L" NJ_C_IMAGE ";", ii_getImage },
    { NJ_C_IMAGEITEM, "setImage", "(L" NJ_C_IMAGE ";)V", ii_setImage },
    { NJ_C_IMAGEITEM, "getAltText", "()Ljava/lang/String;", ii_getAltText },
    { NJ_C_IMAGEITEM, "setAltText", "(Ljava/lang/String;)V", ii_setAltText },
    { NJ_C_IMAGEITEM, "setLayout", "(I)V", ii_setLayout },
    { NJ_C_IMAGEITEM, "getAppearanceMode", "()I", ii_getAppearanceMode },
    { NJ_C_IMAGEITEM, "njText", "()Ljava/lang/String;", ii_njText },
    { NJ_C_IMAGEITEM, "njHeight", "(I)I", ii_njHeight },
    { NJ_C_IMAGEITEM, "<init>", "(Ljava/lang/String;L" NJ_C_IMAGE ";ILjava/lang/String;I)V", ii_init_app },

    { NJ_C_GAUGE, "<init>", "(Ljava/lang/String;ZII)V", gauge_init },
    { NJ_C_GAUGE, "setValue", "(I)V", gauge_setValue },
    { NJ_C_GAUGE, "getValue", "()I", gauge_getValue },
    { NJ_C_GAUGE, "setMaxValue", "(I)V", gauge_setMaxValue },
    { NJ_C_GAUGE, "getMaxValue", "()I", gauge_getMaxValue },
    { NJ_C_GAUGE, "isInteractive", "()Z", gauge_isInteractive },
    { NJ_C_GAUGE, "njText", "()Ljava/lang/String;", gauge_njText },
    { NJ_C_GAUGE, "njHeight", "(I)I", gauge_njHeight },

    { NJ_C_CHOICEGROUP, "<init>", "(Ljava/lang/String;I)V", cg_init },
    { NJ_C_CHOICEGROUP, "<init>", "(Ljava/lang/String;I[Ljava/lang/String;[L" NJ_C_IMAGE ";)V", cg_init_arrays },
    { NJ_C_CHOICEGROUP, "set", "(ILjava/lang/String;L" NJ_C_IMAGE ";)V", cg_set },
    { NJ_C_CHOICEGROUP, "setSelectedIndex", "(IZ)V", cg_setSelectedIndex2 },
    { NJ_C_CHOICEGROUP, "append", "(Ljava/lang/String;)I", cg_append },
    { NJ_C_CHOICEGROUP, "append", "(Ljava/lang/String;L" NJ_C_IMAGE ";)I", cg_append_img },
    { NJ_C_CHOICEGROUP, "append", "(Ljava/lang/String;L" NJ_C_IMAGE ";)V", cg_append_img },
    { NJ_C_CHOICEGROUP, "insert", "(ILjava/lang/String;)V", cg_insert },
    { NJ_C_CHOICEGROUP, "insert", "(ILjava/lang/String;L" NJ_C_IMAGE ";)V", cg_insert_img },
    { NJ_C_CHOICEGROUP, "delete", "(I)V", cg_delete },
    { NJ_C_CHOICEGROUP, "deleteAll", "()V", cg_deleteAll },
    { NJ_C_CHOICEGROUP, "size", "()I", cg_size },
    { NJ_C_CHOICEGROUP, "getString", "(I)Ljava/lang/String;", cg_getString },
    { NJ_C_CHOICEGROUP, "setString", "(ILjava/lang/String;)V", cg_setString },
    { NJ_C_CHOICEGROUP, "getImage", "(I)L" NJ_C_IMAGE ";", cg_getImage },
    { NJ_C_CHOICEGROUP, "setImage", "(IL" NJ_C_IMAGE ";)V", cg_setImage },
    { NJ_C_CHOICEGROUP, "isSelected", "(I)Z", cg_isSelected },
    { NJ_C_CHOICEGROUP, "setSelectedIndex", "(I)V", cg_setSelectedIndex },
    { NJ_C_CHOICEGROUP, "getSelectedIndex", "()I", cg_getSelectedIndex },
    { NJ_C_CHOICEGROUP, "setSelectedFlags", "([Z)V", cg_setSelectedFlags },
    { NJ_C_CHOICEGROUP, "getSelectedFlags", "([Z)I", cg_getSelectedFlags },
    { NJ_C_CHOICEGROUP, "setFitPolicy", "(I)V", cg_setFitPolicy },
    { NJ_C_CHOICEGROUP, "getFitPolicy", "()I", cg_getFitPolicy },
    { NJ_C_CHOICEGROUP, "setFont", "(IL" NJ_C_FONT ";)V", cg_setFont },
    { NJ_C_CHOICEGROUP, "getFont", "(I)L" NJ_C_FONT ";", cg_getFont },
    { NJ_C_CHOICEGROUP, "njText", "()Ljava/lang/String;", cg_njText },
    { NJ_C_CHOICEGROUP, "njHeight", "(I)I", cg_njHeight },

    { NJ_C_TEXTFIELD, "<init>", "(Ljava/lang/String;Ljava/lang/String;II)V", tf_init },
    { NJ_C_TEXTFIELD, "getString", "()Ljava/lang/String;", tf_getString },
    { NJ_C_TEXTFIELD, "setString", "(Ljava/lang/String;)V", tf_setString },
    { NJ_C_TEXTFIELD, "getChars", "([C)I", tf_getChars },
    { NJ_C_TEXTFIELD, "insert", "(Ljava/lang/String;I)V", tf_insert_str },
    { NJ_C_TEXTFIELD, "setChars", "([CII)V", tf_setChars },
    { NJ_C_TEXTFIELD, "insert", "([CIII)V", tf_insert },
    { NJ_C_TEXTFIELD, "delete", "(II)V", tf_delete },
    { NJ_C_TEXTFIELD, "size", "()I", tf_size },
    { NJ_C_TEXTFIELD, "getMaxSize", "()I", tf_getMaxSize },
    { NJ_C_TEXTFIELD, "setMaxSize", "(I)I", tf_setMaxSize },
    { NJ_C_TEXTFIELD, "getConstraints", "()I", tf_getConstraints },
    { NJ_C_TEXTFIELD, "setConstraints", "(I)V", tf_setConstraints },
    { NJ_C_TEXTFIELD, "setInitialInputMode", "(Ljava/lang/String;)V", tf_setInitialInputMode },
    { NJ_C_TEXTFIELD, "getInitialInputMode", "()Ljava/lang/String;", tf_getInitialInputMode },
    { NJ_C_TEXTFIELD, "njText", "()Ljava/lang/String;", tf_njText },
    { NJ_C_TEXTFIELD, "njHeight", "(I)I", tf_njHeight },
    { NJ_C_TEXTFIELD, "getCaretPosition", "()I", tf_getCaretPosition },

    { NJ_C_DATEFIELD, "<init>", "(Ljava/lang/String;I)V", df_init },
    { NJ_C_DATEFIELD, "<init>", "(Ljava/lang/String;ILjava/util/TimeZone;)V", df_init_zone },
    { NJ_C_DATEFIELD, "getDate", "()Ljava/util/Date;", df_getDate },
    { NJ_C_DATEFIELD, "setDate", "(Ljava/util/Date;)V", df_setDate },
    { NJ_C_DATEFIELD, "getTimeZone", "()Ljava/util/TimeZone;", df_getTimeZone },
    { NJ_C_DATEFIELD, "setTimeZone", "(Ljava/util/TimeZone;)V", df_setTimeZone },
    { NJ_C_DATEFIELD, "setInputMode", "(I)V", df_setInputMode },
    { NJ_C_DATEFIELD, "getInputMode", "()I", df_getInputMode },
    { NJ_C_DATEFIELD, "njText", "()Ljava/lang/String;", df_njText },
    { NJ_C_DATEFIELD, "njHeight", "(I)I", df_njHeight },

    { NJ_C_SPACER, "<init>", "(II)V", spacer_init },
    { NJ_C_SPACER, "setMinimumSize", "(II)V", spacer_setMinimumSize },
    { NJ_C_SPACER, "njText", "()Ljava/lang/String;", item_njText },
    { NJ_C_SPACER, "njHeight", "(I)I", spacer_njHeight },

    { NJ_C_FORM, "<init>", "(Ljava/lang/String;)V", form_init },
    { NJ_C_FORM, "<init>", "(Ljava/lang/String;[L" NJ_C_ITEM ";)V", form_init_items },
    { NJ_C_FORM, "append", "(Ljava/lang/String;)I", form_append_str },
    { NJ_C_FORM, "append", "(L" NJ_C_IMAGE ";)I", form_append_img },
    { NJ_C_FORM, "append", "(L" NJ_C_ITEM ";)I", form_append_item },
    { NJ_C_FORM, "insert", "(ILjava/lang/String;)V", form_insert_str },
    { NJ_C_FORM, "insert", "(IL" NJ_C_IMAGE ";)V", form_insert_img },
    { NJ_C_FORM, "insert", "(IL" NJ_C_ITEM ";)V", form_insert_item },
    { NJ_C_FORM, "delete", "(I)V", form_delete },
    { NJ_C_FORM, "deleteAll", "()V", form_deleteAll },
    { NJ_C_FORM, "size", "()I", form_size },
    { NJ_C_FORM, "get", "(I)L" NJ_C_ITEM ";", form_get },
    { NJ_C_FORM, "set", "(IL" NJ_C_ITEM ";)V", form_set },
    { NJ_C_FORM, "setItemStateListener", "(L" NJ_C_ITEMSTATELISTENER ";)V", form_setItemStateListener },

    { NJ_C_LIST, "<init>", "(Ljava/lang/String;I)V", list_init },
    { NJ_C_LIST, "<init>", "(Ljava/lang/String;I[Ljava/lang/String;[L" NJ_C_IMAGE ";)V", list_init_arrays },
    { NJ_C_LIST, "getType", "()I", list_getType },
    { NJ_C_LIST, "append", "(Ljava/lang/String;)I", list_append_str },
    { NJ_C_LIST, "append", "(Ljava/lang/String;L" NJ_C_IMAGE ";)I", list_append_img },
    { NJ_C_LIST, "insert", "(ILjava/lang/String;)V", list_insert_str },
    { NJ_C_LIST, "insert", "(ILjava/lang/String;L" NJ_C_IMAGE ";)V", list_insert_img },
    { NJ_C_LIST, "delete", "(I)V", list_delete },
    { NJ_C_LIST, "deleteAll", "()V", list_deleteAll },
    { NJ_C_LIST, "size", "()I", list_size },
    { NJ_C_LIST, "getString", "(I)Ljava/lang/String;", list_getString },
    { NJ_C_LIST, "setString", "(ILjava/lang/String;)V", list_setString },
    { NJ_C_LIST, "getImage", "(I)L" NJ_C_IMAGE ";", list_getImage },
    { NJ_C_LIST, "setImage", "(IL" NJ_C_IMAGE ";)V", list_setImage },
    { NJ_C_LIST, "getSelectedIndex", "()I", list_getSelectedIndex },
    { NJ_C_LIST, "setSelectedIndex", "(I)V", list_setSelectedIndex },
    { NJ_C_LIST, "setSelectedIndex", "(IZ)V", list_setSelectedIndex2 },
    { NJ_C_LIST, "isSelected", "(I)Z", list_isSelected },
    { NJ_C_LIST, "setSelectedFlags", "([Z)V", list_setSelectedFlags },
    { NJ_C_LIST, "set", "(ILjava/lang/String;L" NJ_C_IMAGE ";)V", list_set },
    { NJ_C_LIST, "setSelectCommand", "(L" NJ_C_COMMAND ";)V", list_setSelectCommand },
    { NJ_C_LIST, "getSelectedFlags", "([Z)I", list_getSelectedFlags },
    { NJ_C_LIST, "setFitPolicy", "(I)V", list_setFitPolicy },
    { NJ_C_LIST, "getFitPolicy", "()I", list_getFitPolicy },
    { NJ_C_LIST, "setFont", "(IL" NJ_C_FONT ";)V", list_setFont },
    { NJ_C_LIST, "getFont", "(I)L" NJ_C_FONT ";", list_getFont },
    { NJ_C_LIST, "getSelectCommand", "()L" NJ_C_COMMAND ";", list_getSelectCommand },

    { NJ_C_TEXTBOX, "<init>", "(Ljava/lang/String;Ljava/lang/String;II)V", tb_init },
    { NJ_C_TEXTBOX, "getString", "()Ljava/lang/String;", tb_getString },
    { NJ_C_TEXTBOX, "setString", "(Ljava/lang/String;)V", tb_setString },
    { NJ_C_TEXTBOX, "getChars", "([C)I", tb_getChars },
    { NJ_C_TEXTBOX, "insert", "(Ljava/lang/String;I)V", tb_insert_str },
    { NJ_C_TEXTBOX, "setChars", "([CII)V", tb_setChars },
    { NJ_C_TEXTBOX, "insert", "([CIII)V", tb_insert },
    { NJ_C_TEXTBOX, "delete", "(II)V", tb_delete },
    { NJ_C_TEXTBOX, "size", "()I", tb_size },
    { NJ_C_TEXTBOX, "getMaxSize", "()I", tb_getMaxSize },
    { NJ_C_TEXTBOX, "setMaxSize", "(I)I", tb_setMaxSize },
    { NJ_C_TEXTBOX, "getConstraints", "()I", tb_getConstraints },
    { NJ_C_TEXTBOX, "setConstraints", "(I)V", tb_setConstraints },
    { NJ_C_TEXTBOX, "setInitialInputMode", "(Ljava/lang/String;)V", tb_setInitialInputMode },
    { NJ_C_TEXTBOX, "setTicker", "(L" NJ_C_TICKER ";)V", tb_setTicker },
    { NJ_C_TEXTBOX, "getTicker", "()L" NJ_C_TICKER ";", tb_getTicker },
    { NJ_C_TEXTBOX, "getCaretPosition", "()I", tb_getCaretPosition },

    { NJ_C_ALERT, "<init>", "(Ljava/lang/String;)V", alert_init1 },
    { NJ_C_ALERT, "<init>", "(Ljava/lang/String;Ljava/lang/String;L" NJ_C_IMAGE ";L" NJ_C_ALERTTYPE ";)V", alert_init4 },
    { NJ_C_ALERT, "getType", "()L" NJ_C_ALERTTYPE ";", alert_getType },
    { NJ_C_ALERT, "setType", "(L" NJ_C_ALERTTYPE ";)V", alert_setType },
    { NJ_C_ALERT, "getString", "()Ljava/lang/String;", alert_getString },
    { NJ_C_ALERT, "setString", "(Ljava/lang/String;)V", alert_setString },
    { NJ_C_ALERT, "getImage", "()L" NJ_C_IMAGE ";", alert_getImage },
    { NJ_C_ALERT, "setImage", "(L" NJ_C_IMAGE ";)V", alert_setImage },
    { NJ_C_ALERT, "getTimeout", "()I", alert_getTimeout },
    { NJ_C_ALERT, "setTimeout", "(I)V", alert_setTimeout },
    { NJ_C_ALERT, "getDefaultTimeout", "()I", alert_getDefaultTimeout },
    { NJ_C_ALERT, "setDefaultTimeout", "(I)V", alert_setDefaultTimeout },
    { NJ_C_ALERT, "addCommand", "(L" NJ_C_COMMAND ";)V", d_addCommand },
    { NJ_C_ALERT, "removeCommand", "(L" NJ_C_COMMAND ";)V", d_removeCommand },
    { NJ_C_ALERT, "setCommandListener", "(L" NJ_C_COMMANDLISTENER ";)V", d_setCommandListener },
    { NJ_C_ALERT, "setIndicator", "(L" NJ_C_GAUGE ";)V", alert_setIndicator },
    { NJ_C_ALERT, "getIndicator", "()L" NJ_C_GAUGE ";", alert_getIndicator },

    { NJ_C_ALERTTYPE, "<init>", "()V", alerttype_init0 },
    { NJ_C_ALERTTYPE, "<init>", "(I)V", alerttype_init },
    { NJ_C_ALERTTYPE, "playSound", "(L" NJ_C_DISPLAY ";)Z", alerttype_playSound },
    { NJ_C_ALERTTYPE, "getTypeName", "(L" NJ_C_ALERTTYPE ";)Ljava/lang/String;", alerttype_getTypeName },
    { NJ_C_ALERTTYPE, "getTypeName", "()Ljava/lang/String;", alerttype_getTypeName },

    { NJ_C_DISPLAY, "<init>", "()V", no_public_constructor },
    { NJ_C_DISPLAY, "getDisplay", "(Ljavax/microedition/midlet/MIDlet;)L" NJ_C_DISPLAY ";", disp_getDisplay },
    { NJ_C_DISPLAY, "setCurrent", "(L" NJ_C_DISPLAYABLE ";)V", disp_setCurrent },
    { NJ_C_DISPLAY, "setCurrent", "(L" NJ_C_ALERT ";L" NJ_C_DISPLAYABLE ";)V", disp_setCurrent_alert },
    { NJ_C_DISPLAY, "setCurrentItem", "(L" NJ_C_ITEM ";)V", disp_setCurrentItem },
    { NJ_C_DISPLAY, "getCurrent", "()L" NJ_C_DISPLAYABLE ";", disp_getCurrent },
    { NJ_C_DISPLAY, "callSerially", "(Ljava/lang/Runnable;)V", disp_callSerially },
    { NJ_C_DISPLAY, "isColor", "()Z", disp_isColor },
    { NJ_C_DISPLAY, "numColors", "()I", disp_numColors },
    { NJ_C_DISPLAY, "numAlphaLevels", "()I", disp_numAlphaLevels },
    { NJ_C_DISPLAY, "flashBacklight", "(I)Z", disp_flashBacklight },
    { NJ_C_DISPLAY, "flashBacklight", "(I)V", disp_flashBacklight },
    { NJ_C_DISPLAY, "isColor", "()Z", disp_isColor },
    { NJ_C_DISPLAY, "numColors", "()I", disp_numColors },
    { NJ_C_DISPLAY, "numAlphaLevels", "()I", disp_numAlphaLevels },
    { NJ_C_DISPLAY, "vibrate", "(I)Z", disp_vibrate },
    { NJ_C_DISPLAY, "vibrate", "(I)Z", disp_vibrate },
    { NJ_C_DISPLAY, "getBestImageWidth", "(I)I", disp_getBestImageWidth },
    { NJ_C_DISPLAY, "getBestImageHeight", "(I)I", disp_getBestImageHeight },
    { NJ_C_DISPLAY, "getColor", "(I)I", disp_getColor },
    { NJ_C_DISPLAY, "getColor", "(I)Z", disp_getColor_bool },
    { NJ_C_DISPLAY, "getBorderStyle", "(Z)I", disp_getBorderStyle }
};
const int nj_lib_lcdui_count =
    (int)(sizeof(nj_lib_lcdui_table) / sizeof(nj_lib_lcdui_table[0]));

/* ================================================================== */
/* Late static initialisation                                          */
/* ================================================================== */
/*
 * A builtin class has no bytecode and therefore no <clinit> and no
 * ConstantValue attributes, so everything that would be `static final int X = n`
 * in Java is written into the static slot here.  This runs from
 * nj_lib_late_init() once every builtin class has been created and linked, and
 * because the slots live in vm->statics nothing survives nj_vm_destroy().
 */
static void lcdui_const_int(nj_vm *vm, const char *cls, const char *name,
                            nj_s4 value)
{
    nj_field *f = nj_field_lookup(vm, cls, name, D_INT, 1);
    if (f) {
        nj_field_write_int(vm, NULL, f, value);
    }
}

/*
 * Build one AlertType singleton and store it in its static field.
 *
 * NOTE: late init runs before the VM is marked running, so nj_call() cannot be
 * used here - it would return NJ_ERR_STATE and the singleton would silently stay
 * null.  The objects are therefore filled in field by field, which is what the
 * constructor native does anyway.
 */
static void lcdui_alert_type(nj_vm *vm, const char *field, nj_s4 kind)
{
    nj_ref t = nj_object_new(vm, NJ_C_ALERTTYPE);

    if (!t) {
        nj_clear_exception(vm);
        return;
    }
    fput(vm, t, NJ_C_ALERTTYPE, "atType", D_INT, kind);
    rputs(vm, NJ_C_ALERTTYPE, field, "L" NJ_C_ALERTTYPE ";", t);
}

/* Build the List.SELECT_COMMAND singleton. */
/* Fill in a Command directly (see the note on lcdui_alert_type). */
static nj_ref lcdui_make_command(nj_vm *vm, const char *label_text, nj_s4 type,
                                 nj_s4 priority)
{
    nj_ref c = nj_object_new(vm, NJ_C_COMMAND);
    nj_ref label;

    if (!c) {
        nj_clear_exception(vm);
        return NULL;
    }
    label = nj_string_new(vm, label_text);
    if (!label) {
        nj_clear_exception(vm);
        return NULL;
    }
    fput(vm, c, NJ_C_COMMAND, "cmdType", D_INT, type);
    rput(vm, c, NJ_C_COMMAND, "cmdLabel", D_STR, label);
    fput(vm, c, NJ_C_COMMAND, "cmdPriority", D_INT, priority);
    fput(vm, c, NJ_C_COMMAND, "cmdLongLabel", D_INT, 0);
    rput(vm, c, NJ_C_COMMAND, "cmdLong", D_STR, NULL);
    fput(vm, c, NJ_C_COMMAND, "cmdMnemonic", D_INT, 0);
    return c;
}

static void lcdui_select_command(nj_vm *vm)
{
    nj_ref c = lcdui_make_command(vm, "Select", 8 /* Command.ITEM */, 0);
    if (c) {
        rputs(vm, NJ_C_LIST, "SELECT_COMMAND", D_CMD, c);
    }
}

/*
 * The LCDUI half of nj_lib_late_init().  Exported so nj_lib_system.c can call
 * it with one line; it is deliberately idempotent and safe to call before any
 * MIDlet exists.
 */
nj_status nj_lcdui_late_init(nj_vm *vm)
{
    if (!vm) {
        return NJ_ERR;
    }

    /* ---- Font ---- */
    lcdui_const_int(vm, NJ_C_FONT, "FACE_SYSTEM",       0);
    lcdui_const_int(vm, NJ_C_FONT, "FACE_MONOSPACED",   32);
    lcdui_const_int(vm, NJ_C_FONT, "FACE_MONOSPACE",    32);
    lcdui_const_int(vm, NJ_C_FONT, "FACE_PROPORTIONAL", 64);
    lcdui_const_int(vm, NJ_C_FONT, "STYLE_PLAIN",       0);
    lcdui_const_int(vm, NJ_C_FONT, "STYLE_BOLD",        1);
    lcdui_const_int(vm, NJ_C_FONT, "STYLE_ITALIC",      2);
    lcdui_const_int(vm, NJ_C_FONT, "STYLE_UNDERLINED",  4);
    lcdui_const_int(vm, NJ_C_FONT, "SIZE_SMALL",        8);
    lcdui_const_int(vm, NJ_C_FONT, "SIZE_MEDIUM",       0);
    lcdui_const_int(vm, NJ_C_FONT, "SIZE_LARGE",        16);

    /* ---- Graphics anchors and styles ---- */
    /*
     * These are the values MIDP 2.0 defines, and they are NOT free choices: a
     * MIDlet compiles Graphics.LEFT into a literal, so a runtime that calls it
     * something else answers a different question than the caller asked.
     *
     * They are also, deliberately, the same numbers as NJ_ANCHOR_* in
     * include/nj2me/nj_gfx.h, so no translation is needed for the horizontal
     * half.  The evidence is a scan of 12476 compiled classes from the 395
     * titles in tests/games/, collecting the constant that precedes every
     * drawString/drawImage/drawRegion call: 20 (TOP|LEFT) leads with 11342
     * occurrences, then 0, 17 (TOP|HCENTER), 3 (HCENTER|VCENTER), 36
     * (BOTTOM|LEFT), 33, 40 (BOTTOM|RIGHT), 24 (TOP|RIGHT), 68
     * (BASELINE|LEFT).  Every one is a legal MIDP anchor under THIS numbering
     * and several are illegal under any other -- 20 would be RIGHT|VCENTER,
     * which MIDP forbids for text.
     *
     * A commit once "corrected" these to LEFT 1 / HCENTER 2 / RIGHT 4 / TOP 8
     * with a matching translation, on the theory that the renderer's numbering
     * was private.  It made things worse: MIDlets inlined the real values while
     * the validator rejected them (HCENTER|VCENTER became LEFT|HCENTER,
     * "contradictory"), so titles threw IllegalArgumentException on every
     * frame instead of drawing.
     *
     * Whatever these numbers are, tools/midp_stubs.py must say the same thing,
     * because javac inlines the stub's value into the MIDlet.
     */
    lcdui_const_int(vm, NJ_C_GRAPHICS, "HCENTER",  1);
    lcdui_const_int(vm, NJ_C_GRAPHICS, "VCENTER",  2);
    lcdui_const_int(vm, NJ_C_GRAPHICS, "LEFT",     4);
    lcdui_const_int(vm, NJ_C_GRAPHICS, "RIGHT",    8);
    lcdui_const_int(vm, NJ_C_GRAPHICS, "TOP",      16);
    lcdui_const_int(vm, NJ_C_GRAPHICS, "BOTTOM",   32);
    lcdui_const_int(vm, NJ_C_GRAPHICS, "BASELINE", 64);
    lcdui_const_int(vm, NJ_C_GRAPHICS, "SOLID",    0);
    lcdui_const_int(vm, NJ_C_GRAPHICS, "DOTTED",   1);

    /* ---- Canvas key codes and game actions ---- */
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM0",  48);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM1",  49);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM2",  50);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM3",  51);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM4",  52);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM5",  53);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM6",  54);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM7",  55);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM8",  56);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_NUM9",  57);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_STAR",  42);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_POUND", 35);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_UP",    -1);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_DOWN",  -2);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_LEFT",  -3);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_RIGHT", -4);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_FIRE",  -5);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_SOFTKEY1", -6);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_SOFTKEY2", -7);
    lcdui_const_int(vm, NJ_C_CANVAS, "KEY_SOFTKEY3", -8);
    lcdui_const_int(vm, NJ_C_CANVAS, "UP",    1);
    lcdui_const_int(vm, NJ_C_CANVAS, "DOWN",  6);
    lcdui_const_int(vm, NJ_C_CANVAS, "LEFT",  2);
    lcdui_const_int(vm, NJ_C_CANVAS, "RIGHT", 5);
    lcdui_const_int(vm, NJ_C_CANVAS, "FIRE",  8);
    lcdui_const_int(vm, NJ_C_CANVAS, "GAME_A", 9);
    lcdui_const_int(vm, NJ_C_CANVAS, "GAME_B", 10);
    lcdui_const_int(vm, NJ_C_CANVAS, "GAME_C", 11);
    lcdui_const_int(vm, NJ_C_CANVAS, "GAME_D", 12);

    /* ---- Command ---- */
    lcdui_const_int(vm, NJ_C_COMMAND, "SCREEN", 1);
    lcdui_const_int(vm, NJ_C_COMMAND, "BACK",   2);
    lcdui_const_int(vm, NJ_C_COMMAND, "CANCEL", 3);
    lcdui_const_int(vm, NJ_C_COMMAND, "OK",     4);
    lcdui_const_int(vm, NJ_C_COMMAND, "HELP",   5);
    lcdui_const_int(vm, NJ_C_COMMAND, "STOP",   6);
    lcdui_const_int(vm, NJ_C_COMMAND, "EXIT",   7);
    lcdui_const_int(vm, NJ_C_COMMAND, "ITEM",   8);
    lcdui_const_int(vm, NJ_C_COMMAND, "PRIORITY_1", 1);
    lcdui_const_int(vm, NJ_C_COMMAND, "PRIORITY_2", 2);

    /* ---- Item layout ---- */
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_DEFAULT",         0);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_LEFT",            1);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_RIGHT",           2);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_CENTER",          3);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_TOP",             16);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_BOTTOM",          32);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_VCENTER",         48);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_NEWLINE_BEFORE",  256);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_NEWLINE_AFTER",   512);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_SHRINK",          1024);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_VSHRINK",         4096);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_EXPAND",          2048);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_VEXPAND",         8192);
    lcdui_const_int(vm, NJ_C_ITEM, "LAYOUT_2",               16384);

    /* ---- CustomItem interaction modes ---- */
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "NONE",                0);
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "TRAVERSE_HORIZONTAL", 1);
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "TRAVERSE_VERTICAL",   2);
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "KEY_PRESS",           4);
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "KEY_RELEASE",         8);
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "KEY_REPEAT",          16);
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "POINTER_PRESS",       32);
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "POINTER_RELEASE",     64);
    lcdui_const_int(vm, NJ_C_CUSTOMITEM, "POINTER_DRAG",        128);

    /* ---- StringItem / ImageItem ---- */
    lcdui_const_int(vm, NJ_C_STRINGITEM, "PLAIN",     0);
    lcdui_const_int(vm, NJ_C_STRINGITEM, "HYPERLINK", 1);
    lcdui_const_int(vm, NJ_C_STRINGITEM, "BUTTON",    2);
    lcdui_const_int(vm, NJ_C_IMAGEITEM, "LAYOUT_DEFAULT", 0);
    lcdui_const_int(vm, NJ_C_IMAGEITEM, "LAYOUT_LEFT",    1);
    lcdui_const_int(vm, NJ_C_IMAGEITEM, "LAYOUT_RIGHT",   2);
    lcdui_const_int(vm, NJ_C_IMAGEITEM, "LAYOUT_CENTER",  3);
    lcdui_const_int(vm, NJ_C_IMAGEITEM, "LAYOUT_NEWLINE_BEFORE", 256);
    lcdui_const_int(vm, NJ_C_IMAGEITEM, "LAYOUT_NEWLINE_AFTER",  512);

    /* ---- Gauge ---- */
    lcdui_const_int(vm, NJ_C_GAUGE, "INDEFINITE",             -1);
    lcdui_const_int(vm, NJ_C_GAUGE, "CONTINUOUS_IDLE",         0);
    lcdui_const_int(vm, NJ_C_GAUGE, "INCREMENTAL_IDLE",        1);
    lcdui_const_int(vm, NJ_C_GAUGE, "CONTINUOUS_RUNNING",      2);
    lcdui_const_int(vm, NJ_C_GAUGE, "INCREMENTAL_UPDATING",    3);

    /* ---- ChoiceGroup / List ---- */
    lcdui_const_int(vm, NJ_C_CHOICEGROUP, "EXCLUSIVE", NJ_CHOICE_EXCLUSIVE);
    lcdui_const_int(vm, NJ_C_CHOICEGROUP, "MULTIPLE",  NJ_CHOICE_MULTIPLE);
    lcdui_const_int(vm, NJ_C_CHOICEGROUP, "IMPLICIT",  NJ_CHOICE_IMPLICIT);
    lcdui_const_int(vm, NJ_C_CHOICEGROUP, "POPUP",     NJ_CHOICE_POPUP);
    lcdui_const_int(vm, NJ_C_CHOICEGROUP, "TEXT_WRAP_DEFAULT", 0);
    lcdui_const_int(vm, NJ_C_CHOICEGROUP, "TEXT_WRAP_ON",      1);
    lcdui_const_int(vm, NJ_C_CHOICEGROUP, "TEXT_WRAP_OFF",     2);
    lcdui_const_int(vm, "javax/microedition/lcdui/Choice", "EXCLUSIVE", 1);
    lcdui_const_int(vm, "javax/microedition/lcdui/Choice", "MULTIPLE", 2);
    lcdui_const_int(vm, "javax/microedition/lcdui/Choice", "IMPLICIT", 3);
    lcdui_const_int(vm, "javax/microedition/lcdui/Choice", "POPUP", 4);
    lcdui_const_int(vm, "javax/microedition/lcdui/Choice", "TEXT_WRAP_DEFAULT", 0);
    lcdui_const_int(vm, "javax/microedition/lcdui/Choice", "TEXT_WRAP_ON", 1);
    lcdui_const_int(vm, "javax/microedition/lcdui/Choice", "TEXT_WRAP_OFF", 2);
    lcdui_const_int(vm, NJ_C_ALERT, "FOREVER", -2);
    lcdui_const_int(vm, NJ_C_LIST, "EXCLUSIVE", NJ_CHOICE_EXCLUSIVE);
    lcdui_const_int(vm, NJ_C_LIST, "MULTIPLE",  NJ_CHOICE_MULTIPLE);
    lcdui_const_int(vm, NJ_C_LIST, "IMPLICIT",  NJ_CHOICE_IMPLICIT);

    lcdui_const_int(vm, NJ_C_LIST, "TEXT_WRAP_DEFAULT", 0);
    lcdui_const_int(vm, NJ_C_LIST, "TEXT_WRAP_ON",      1);
    lcdui_const_int(vm, NJ_C_LIST, "TEXT_WRAP_OFF",     2);

    /* ---- TextField / TextBox ---- */
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "ANY",         0);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "EMAILADDR",   1);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "NUMERIC",     2);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "PHONENUMBER", 3);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "URL",         4);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "DECIMAL",     5);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "PASSWORD",    0x10000);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "UNEDITABLE",  0x20000);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "SENSITIVE",   0x40000);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "NON_PREDICTIVE", 0x80000);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "INITIAL_CAPS_WORD", 0x100000);
    lcdui_const_int(vm, NJ_C_TEXTFIELD, "INITIAL_CAPS_SENTENCE", 0x200000);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "ANY",         0);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "EMAILADDR",   1);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "NUMERIC",     2);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "PHONENUMBER", 3);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "URL",         4);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "DECIMAL",     5);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "PASSWORD",    0x10000);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "UNEDITABLE",  0x20000);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "SENSITIVE",   0x40000);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "NON_PREDICTIVE", 0x80000);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "INITIAL_CAPS_WORD", 0x100000);
    lcdui_const_int(vm, NJ_C_TEXTBOX, "INITIAL_CAPS_SENTENCE", 0x200000);

    /* ---- DateField ---- */
    lcdui_const_int(vm, NJ_C_DATEFIELD, "DATE",      1);
    lcdui_const_int(vm, NJ_C_DATEFIELD, "TIME",      2);
    lcdui_const_int(vm, NJ_C_DATEFIELD, "DATE_TIME", 3);

    /* ---- Display ---- */
    lcdui_const_int(vm, NJ_C_DISPLAY, "LIST_ELEMENT",  0);
    lcdui_const_int(vm, NJ_C_DISPLAY, "TEXT_ELEMENT",  1);
    lcdui_const_int(vm, NJ_C_DISPLAY, "IMAGE_ELEMENT", 2);
    lcdui_const_int(vm, NJ_C_DISPLAY, "COLOR_BACKGROUND",             0);
    lcdui_const_int(vm, NJ_C_DISPLAY, "COLOR_FOREGROUND",             1);
    lcdui_const_int(vm, NJ_C_DISPLAY, "COLOR_HIGHLIGHTED_BACKGROUND", 2);
    lcdui_const_int(vm, NJ_C_DISPLAY, "COLOR_HIGHLIGHTED_FOREGROUND", 3);
    lcdui_const_int(vm, NJ_C_DISPLAY, "COLOR_BORDER",                 4);
    lcdui_const_int(vm, NJ_C_DISPLAY, "COLOR_HIGHLIGHTED_BORDER",     5);

    /* ---- the AlertType singletons and the List select command ---- */
    lcdui_alert_type(vm, "INFO",         0);
    lcdui_alert_type(vm, "WARNING",      1);
    lcdui_alert_type(vm, "ERROR",        2);
    lcdui_alert_type(vm, "ALARM",        3);
    lcdui_alert_type(vm, "CONFIRMATION", 4);
    lcdui_select_command(vm);
    sput(vm, NJ_C_ALERT, "sDefaultTimeout", D_INT, 2000);

    /* The default Alert type is INFO, and DISMISS_COMMAND is what an Alert
     * with OK/BACK semantics delivers; both are singletons. */
    {
        nj_ref dismiss = lcdui_make_command(vm, "Dismiss", 4 /* Command.OK */, 0);
        if (dismiss) {
            rputs(vm, NJ_C_ALERT, "DISMISS_COMMAND", D_CMD, dismiss);
        }
    }

    /* Make sure the font registry exists so the first paint has metrics. */
    if (!vm->fonts.initialized) {
        nj_fontset_init(&vm->fonts);
    }
    return NJ_OK;
}
