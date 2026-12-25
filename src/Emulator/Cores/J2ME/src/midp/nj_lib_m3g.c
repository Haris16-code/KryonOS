/*
 * nano_j2me - nj_lib_m3g.c
 *
 * JSR 184 (Mobile 3D Graphics), step one: the classes, the scene graph and
 * the transform maths.
 *
 * Why this exists
 * ---------------
 * Three collected titles - 都市摩天楼_6192, 极品飞车14之热力追踪中文版_4160 and
 * 极品飞车16：亡命狂飙_1519 - died on `NoClassDefFoundError` for m3g and were
 * the last class-level gap in the corpus.  Declaring the classes and letting
 * the calls do nothing was rejected: that moves the failure from "no such
 * class" to a wrong picture, and a wrong picture looks like it works.
 *
 * So this file does real work:
 *
 *   - `Transform` is a real 4x4 matrix with a real inverse (Gauss-Jordan on
 *     the augmented matrix, then a normalise of the rotation basis).
 *   - `Transformable` keeps its transform, translation, scale and orientation
 *     in that matrix, so `setScale`/`setTranslation`/`setOrientation` compose
 *     exactly as the specification says they do.
 *   - `Node`/`Group`/`World` are a real scene graph: parents are recorded,
 *     children are a java.util.Vector, and addChild refuses a second parent
 *     the way the JSR requires.
 *   - `Graphics3D` records the target, viewport and camera, and `render()`
 *     walks the graph and rasterises nothing yet - that is step two, and it
 *     is deliberately visible as an empty 3D view rather than as a lie.
 *   - `Loader.load()` throws `IOException`, because there is no .m3g parser
 *     yet and a MIDlet can handle an IOException; it cannot handle silence.
 *
 * Every module of state lives in a field of the object it belongs to, so
 * there is no writable static anywhere and two VMs cannot see each other.
 *
 * Compiled out with -DNJ_ENABLE_M3G=0: the tables below are then empty and
 * every class is simply absent, which is the honest answer for a build that
 * left the module out.
 */
#include "nj_internal.h"
#include "nj_midp.h"
#include "m3g/pixels.h"
#include "nj2me/nj_inflate.h"
#include "nj2me/nj_gfx_triangles.h"

#include <stdio.h>
#include <stdlib.h>

#include <math.h>
#include <string.h>
#if NJ_ENABLE_GFX_ACCEL && NJ_USE_LIBC
#include <time.h>
#endif


/*
 * ---------------------------------------------------------------------------
 * The .m3g container.
 * ---------------------------------------------------------------------------
 *
 * JSR 184 files start with a twelve byte identifier and are then a chain of
 * sections that must tile the file exactly:
 *
 *     0..11   the identifier: AB 4A "JSR184" BB 0D 0A 1A 0A
 *
 *     then, repeatedly:  id (1 byte), compressed length (u32 little endian,
 *                        the nine byte header included), uncompressed length
 *                        (u32 little endian), payload
 *
 * Everything above is checked here and nothing else.  That is deliberate: this
 * function exists to turn "the file is not a .m3g" and "the file is a .m3g
 * whose section 3 is truncated" into two different answers, because the second
 * one is our bug and the first one is the game's.  Interpreting the payloads is
 * the next step and is not pretended here.
 */
#define NJ_M3G_HEADER 12u
#define NJ_M3G_FILE_SECTION 30u

static const nj_u1 m3g_ident[12] = {
    0xabu, 0x4au, 0x53u, 0x52u, 0x31u, 0x38u,
    0x34u, 0xbbu, 0x0du, 0x0au, 0x1au, 0x0au
};

static nj_u4 le32(const nj_u1 *p)
{
    return (nj_u4)p[0] | ((nj_u4)p[1] << 8) |
           ((nj_u4)p[2] << 16) | ((nj_u4)p[3] << 24);
}

/*
 * How long the M3G file that starts here actually is.
 *
 * The file header carries totalFileSize (a little-endian u32 at offset 29),
 * and that is the authoritative length of the file, identifier included.  It
 * has to be: games embed whole M3G files inside larger containers and hand
 * Loader.load(byte[], offset) the container, with the next file's identifier
 * right after the one being loaded (3D激爆拳击_8805 keeps eight models in one
 * 27 KB buffer and calls load(data, 0), load(data, 517), ...).  Walking
 * sections until the buffer runs out then reads the following file's 0xAB
 * identifier byte as a compression scheme and rejects the model.  The
 * reference loader bounds the walk by totalFileSize for exactly this reason.
 *
 * Falls back to the whole buffer when the header carries no usable size, so
 * standalone files and malformed headers behave as they did before.
 */
static nj_u4 m3g_file_extent(const nj_u1 *p, nj_u4 n)
{
    nj_u4 hdr_len, declared;

    if (n < 33u) {
        return n;                    /* too short to carry the field */
    }
    hdr_len = le32(p + 13u);         /* the header section's own length */
    declared = le32(p + 29u);        /* totalFileSize */
    if (declared <= NJ_M3G_HEADER + hdr_len || declared > n) {
        return n;
    }
    return declared;
}

/*
 * The colours of JSR 184: a ColorRGB is three bytes and a ColorRGBA four, in
 * the order Red, Green, Blue (and Alpha).  The corpus settles the order of the
 * fourth byte - every one of the 594 Materials it holds has 0xFF there, and 54
 * of its 56 Backgrounds have it in the last byte - so it is an alpha and it
 * comes last.  This runtime stores a colour as 0xAARRGGBB.
 */
static nj_u4 m3g_rgb(const nj_u1 *p)
{
    return 0xFF000000u | ((nj_u4)p[0] << 16) | ((nj_u4)p[1] << 8) | (nj_u4)p[2];
}

static nj_u4 m3g_rgba(const nj_u1 *p)
{
    return ((nj_u4)p[3] << 24) | ((nj_u4)p[0] << 16) | ((nj_u4)p[1] << 8) |
           (nj_u4)p[2];
}

/*
 * Where a Node's own data starts.
 *
 * Every Node in the corpus - Mesh, Camera, Light, Sprite, Texture2D - is
 * laid out as the twelve byte Object3D header, a byte saying whether the
 * forty byte component transform follows, three flag bytes, the four byte
 * sentinel 0xFFFFFFFF and two more bytes; the type's own fields start after
 * that, at offset 22 without a transform and 62 with one.  The readings below
 * were each checked against the corpus by requiring them to consume the
 * object exactly, which is how the ten byte prefix was found: reading the
 * type's fields at 12 left ten bytes unaccounted for in all 152 Cameras and
 * all 110 Lights.
 */
/*
 * Where a Transformable's own data starts: the same twelve byte header and the
 * same optional forty byte component transform, but no Node prefix - a
 * Texture2D and a VertexBuffer are not Nodes and carry no flags or sentinel.
 */
static nj_u4 m3g_xform_data(const nj_u1 *data, nj_u4 len)
{
    nj_u4 base = 12u;

    if (len > 12u && (data[12] & 0x01u)) {
        base += 40u;
    }
    return base;
}

static nj_u4 m3g_node_data(const nj_u1 *data, nj_u4 len)
{
    nj_u4 base = 12u + 10u;             /* the Object3D header, then the prefix */

    if (len > 12u && (data[12] & 0x01u)) {
        base += 40u;
    }
    return base;
}

#define M3G_FAIL(...)                                                     \
    do {                                                                  \
        if (err && errcap) {                                              \
            snprintf(err, errcap, __VA_ARGS__);                           \
        }                                                                 \
        return NJ_ERR_FORMAT;                                            \
    } while (0)

/*
 * Walk a .m3g container.
 *
 * The layout below was read off 975 real files in the collected corpus, not
 * off a specification: the first attempt at this function used a version byte
 * at offset 0 and big-endian section lengths, and every real file was then
 * rejected as "not JSR 184" - which is how a whole format came to be written
 * down wrongly in these comments.  What the files actually say:
 *
 *   0..11   the identifier, AB 4A "JSR184" BB 0D 0A 1A 0A
 *
 *   then, repeatedly, a section:
 *     Byte     compression scheme   (0 stored, 1 zlib; 2..255 are reserved)
 *     UInt32   total section length (little endian, this header included)
 *     UInt32   uncompressed length  (little endian, the Objects field after
 *                                    decompression; 0 means "ignore me")
 *     Byte[]   Objects              (total length - 13 bytes)
 *     UInt32   Adler32 checksum     (little endian, over every byte above)
 *
 * The chain tiles every one of the 975 real files exactly, 811 of the sections
 * are zlib and 1344 are stored, and every one of the 2155 inflates or reads
 * back to precisely its declared uncompressed length.
 *
 * The four bytes after the Objects field are that checksum.  They were a
 * mystery for one round because this function used to treat the whole
 * post-header payload as objects: the object walk then ran into the checksum
 * and reported nonsense types.  Checking the checksum is not done here - a
 * loader is allowed to skip it - but the field has to be accounted for, or
 * every object chain is four bytes too long.
 */
#define NJ_M3G_TYPE_EXTERNAL_REF 255u
/*
 * An Object3D header has at least twelve bytes: userID, animation-track
 * count, and user-parameter count. Nonempty lists extend it; type decoders
 * use offsets relative to this minimum after m3g_object_header_size skips
 * those lists. Header objects and external references have their own layout.
 */
#define NJ_M3G_OBJECT_HEADER     12u
#define NJ_M3G_T_ANIMATION_CONTROLLER 1u
#define NJ_M3G_T_ANIMATION_TRACK  2u
#define NJ_M3G_T_KEYFRAME_SEQUENCE 19u
#define NJ_M3G_T_GROUP        9u
#define NJ_M3G_T_POLYGON_MODE     8u
#define NJ_M3G_T_IMAGE2D         10u
#define NJ_M3G_T_MESH            14u
#define NJ_M3G_T_SKINNED_MESH    16u
#define NJ_M3G_T_VERTEX_ARRAY    20u
#define NJ_M3G_T_VERTEX_BUFFER   21u
#define NJ_M3G_T_TRIANGLE_STRIP_ARRAY 11u
#define NJ_M3G_T_WORLD           22u
#define NJ_M3G_T_APPEARANCE        3u
#define NJ_M3G_T_BACKGROUND        4u
#define NJ_M3G_T_CAMERA            5u
#define NJ_M3G_T_COMPOSITING_MODE  6u
#define NJ_M3G_T_FOG               7u
#define NJ_M3G_T_LIGHT            12u
#define NJ_M3G_T_MATERIAL         13u
#define NJ_M3G_T_TEXTURE2D        17u
#define NJ_M3G_T_SPRITE           18u

/*
 * The object types that are Nodes, and therefore start with the Node header:
 * an enable byte whose bit 0 says a transform follows.  Everything else in the
 * format begins with its own fields at byte 12, and reading a transform out of
 * one of those would be reading its data.
 */
static int m3g_type_is_node(nj_u1 type)
{
    return type == 5u  || type == 9u  || type == 12u || type == 14u ||
           type == 15u || type == 16u || type == 18u || type == 22u;
}

/* The standalone container decoder also reads floats with M3G disabled. */
static float bits2f(nj_s4 i)
{
    union { float f; nj_s4 i; } u;
    u.i = i;
    return u.f;
}

#if NJ_ENABLE_M3G
static void m3g_image_dirty(nj_vm *vm, nj_ref img);
static nj_ref m3g_image_mips(nj_vm *vm, nj_ref img);
#endif

#if NJ_ENABLE_M3G
static void mat_identity(float *m);
static void mat_rotate(float *m, float deg, float ax, float ay, float az);

/*
 * A Node's transform, as the file stores it: translation (3 floats), scale
 * (3 floats) and orientation (angle in degrees followed by the axis).  The
 * three pieces are handed back separately instead of multiplied together: the
 * JSR composes a Transformable as T * R * S * M, and the runtime keeps those
 * same pieces (see xable_recompose()), so a file's transform lands in the
 * translation, rotation and scale slots and leaves the title-set matrix M at
 * the identity.  Each output is row-major with the translation in the last
 * column - the layout jr_setup() multiplies.
 */
static void m3g_node_components(const nj_u1 *d, float *t, float *r, float *s)
{
    float tx, ty, tz, sx, sy, sz, ang, ax, ay, az;
    float len, sn, cs, om;

    tx = bits2f((nj_s4)le32(d));      ty = bits2f((nj_s4)le32(d + 4u));
    tz = bits2f((nj_s4)le32(d + 8u)); sx = bits2f((nj_s4)le32(d + 12u));
    sy = bits2f((nj_s4)le32(d + 16u)); sz = bits2f((nj_s4)le32(d + 20u));
    ang = bits2f((nj_s4)le32(d + 24u));
    ax = bits2f((nj_s4)le32(d + 28u)); ay = bits2f((nj_s4)le32(d + 32u));
    az = bits2f((nj_s4)le32(d + 36u));
    len = sqrtf(ax * ax + ay * ay + az * az);
    if (!(len > 0.0f)) { ax = 0.0f; ay = 0.0f; az = 1.0f; len = 1.0f; }
    ax /= len; ay /= len; az /= len;
    /*
     * The file's angle is in degrees, the same unit postRotate() takes: the
     * meshes of the corpus carry 0, 90.00 and 90.39 there, and 90.39 radians
     * would be a 5178 degree turn.
     */
    ang *= 3.14159265358979f / 180.0f;
    sn = sinf(ang); cs = cosf(ang); om = 1.0f - cs;

    mat_identity(t);
    t[3] = tx; t[7] = ty; t[11] = tz;

    mat_identity(s);
    s[0] = sx; s[5] = sy; s[10] = sz;

    mat_identity(r);
    r[0] = om * ax * ax + cs;      r[1] = om * ax * ay - sn * az;
    r[2] = om * ax * az + sn * ay; r[4] = om * ax * ay + sn * az;
    r[5] = om * ay * ay + cs;      r[6] = om * ay * az - sn * ax;
    r[8] = om * ax * az - sn * ay; r[9] = om * ay * az + sn * ax;
    r[10] = om * az * az + cs;
}
#endif

#define NJ_M3G_SECTION 9u
#define NJ_M3G_SECTION_MIN 13u   /* nine byte header + four byte Adler32 */

nj_status nj_m3g_container_probe(const nj_u1 *p, nj_u4 n,
                                 nj_u1 *ids, nj_u4 id_count,
                                 char *err, nj_u4 errcap)
{
    nj_u4 off, nids = 0;

    if (err && errcap) { err[0] = '\0'; }
    if (!p) { M3G_FAIL("no bytes"); }
    if (n < NJ_M3G_FILE_SECTION) {
        M3G_FAIL("only %lu byte(s): the file header alone is %u",
                 (unsigned long)n, (unsigned)NJ_M3G_FILE_SECTION);
    }
    if (memcmp(p, m3g_ident, sizeof(m3g_ident)) != 0) {
        M3G_FAIL("this is not a JSR 184 file: it starts %02x %02x %02x %02x",
                 (unsigned)p[0], (unsigned)p[1], (unsigned)p[2], (unsigned)p[3]);
    }
    n = m3g_file_extent(p, n);       /* trailing bytes may be the next file */
    off = NJ_M3G_HEADER;
    while (off < n) {
        nj_u4 clen, ulen;
        if (n - off < NJ_M3G_SECTION) {
            M3G_FAIL("a section header at %lu is cut short: %lu byte(s) left",
                     (unsigned long)off, (unsigned long)(n - off));
        }
        clen = le32(p + off + 1u);
        ulen = le32(p + off + 5u);
        if (p[off] > 1u) {
            M3G_FAIL("the section at %lu uses compression scheme %u; only 0 (stored) and 1 (zlib) exist",
                     (unsigned long)off, (unsigned)p[off]);
        }
        if (clen < NJ_M3G_SECTION_MIN) {
            M3G_FAIL("the section at %lu says it is %lu byte(s); %u is the smallest possible (nine byte header plus a four byte checksum)",
                     (unsigned long)off, (unsigned long)clen,
                     (unsigned)NJ_M3G_SECTION_MIN);
        }
        if (clen > n - off) {
            M3G_FAIL("the section at %lu runs %lu byte(s) past the end of a %lu byte file",
                     (unsigned long)off, (unsigned long)(clen - (n - off)),
                     (unsigned long)n);
        }
        (void)ulen;
        if (ids && nids < id_count) { ids[nids] = p[off]; }
        nids++;
        off += clen;
    }
    if (off != n) {
        M3G_FAIL("the sections end at %lu, not at the end of the file (%lu)",
                 (unsigned long)off, (unsigned long)n);
    }
    if (ids) {
        nj_u4 i;
        for (i = nids; i < id_count; i++) { ids[i] = 0xffu; }
    }
    return NJ_OK;
}


/* ---- what is inside an object ----------------------------------------- */

/*
 * The fields of an object, decoded from the bytes that follow its header.
 *
 * Every offset here is measured, not assumed.  The measurement that makes it
 * trustworthy is that the values land in closed sets: across the 975 real .m3g
 * files, every PolygonMode holds culling 162 (CULL_NONE), shading 165
 * (SHADE_SMOOTH) and winding 168 (WINDING_CCW) - three bytes out of 1513
 * objects, all three inside the enumerations JSR 184 defines.  An offset that
 * was one byte out would not do that.
 *
 * Only the types whose layout has been pinned this way are decoded.  Anything
 * else comes back with its userID and nothing else, which is honest: the
 * caller can tell "not decoded yet" from "decoded to zero".
 */
/*
 * How many bytes one texel takes in the file, by the JSR's own format
 * numbers: 96 ALPHA, 97 LUMINANCE, 98 LUMINANCE_ALPHA, 99 RGB, 100 RGBA.
 */
static nj_u4 m3g_image_bpp(nj_u4 fmt)
{
    switch (fmt) {
    case 96u:
    case 97u:
        return 1u;
    case 98u:
        return 2u;
    case 99u:
        return 3u;
    default:
        return 4u;
    }
}

#if NJ_ENABLE_M3G
/*
 * One texel of the file, as the four bytes the rasteriser samples: red,
 * green, blue and alpha, in that order.
 */
static void m3g_image_texel(nj_u4 fmt, const nj_u1 *s, nj_u1 *out)
{
    switch (fmt) {
    case 96u:                       /* alpha only: white, and the alpha */
        out[0] = 0xFFu;
        out[1] = 0xFFu;
        out[2] = 0xFFu;
        out[3] = s[0];
        break;
    case 97u:                       /* luminance: grey */
        out[0] = s[0];
        out[1] = s[0];
        out[2] = s[0];
        out[3] = 0xFFu;
        break;
    case 98u:                       /* luminance and alpha */
        out[0] = s[0];
        out[1] = s[0];
        out[2] = s[0];
        out[3] = s[1];
        break;
    case 99u:                       /* rgb */
        out[0] = s[0];
        out[1] = s[1];
        out[2] = s[2];
        out[3] = 0xFFu;
        break;
    default:                        /* rgba */
        out[0] = s[0];
        out[1] = s[1];
        out[2] = s[2];
        out[3] = s[3];
        break;
    }
}

/*
 * Expand `n` palette indices into the RGBA bytes the sampler reads.
 *
 * The file loader and the five-argument Java constructor both have to do this,
 * and both have to answer the same two questions the format leaves open.  An
 * index past the end of the table samples the table's last colour instead of
 * reading past it: a short palette is legal (the length only has to be a whole
 * number of colours) and a title can easily address more entries than it
 * supplied.  An RGBA palette whose alpha bytes are all zero is a reserved-byte
 * artifact, not transparency - taken literally it makes the whole texture
 * invisible, which no exporter meant.  freej2me-plus applies the same rule.
 */
static void m3g_expand_palette(const nj_u1 *ix, nj_u4 n, const nj_u1 *pal,
                               nj_u4 bpp, nj_u4 entries, nj_u4 fmt, nj_u1 *out)
{
    nj_u4 k, e;
    int opaque = (fmt == 100u);

    if (opaque) {
        for (k = 3u; k < entries * bpp; k += 4u) {
            if (pal[k] != 0u) {
                opaque = 0;
                break;
            }
        }
    }
    for (k = 0u; k < n; k++) {
        e = ix[k];
        if (e >= entries) { e = entries - 1u; }
        m3g_image_texel(fmt, pal + (nj_size)e * bpp, out + (nj_size)k * 4u);
        if (opaque) { out[k * 4u + 3u] = 0xFFu; }
    }
}
#endif

/* Object3D: userID, AnimationTrack indices, then length-prefixed user
 * parameters. Subtraction bounds each count before multiplying or advancing. */
static nj_u4 m3g_object_header_size(const nj_u1 *data, nj_u4 len)
{
    nj_u4 at, count, i;
    if (len < 12u) { return 0u; }
    count = le32(data + 4u);
    if (count > (len - 12u) / 4u) { return 0u; }
    at = 8u + 4u * count;
    count = le32(data + at);
    at += 4u;
    if (count > (len - at) / 8u) { return 0u; }
    for (i = 0u; i < count; i++) {
        nj_u4 size;
        if (len - at < 8u) { return 0u; }
        size = le32(data + at + 4u);
        at += 8u;
        if (size > len - at) { return 0u; }
        at += size;
    }
    return at;
}

nj_status nj_m3g_decode_object(const nj_u1 *data, nj_u4 len, nj_u1 type,
                               nj_m3g_fields *out, char *err, nj_u4 errcap)
{
    if (err && errcap) { err[0] = '\0'; }
    if (!data || !out) { M3G_FAIL("no object bytes"); }
    memset(out, 0, sizeof(*out));
    if (type == NJ_M3G_TYPE_EXTERNAL_REF) {
        if (len == 0u || data[len - 1u] != 0u) {
            M3G_FAIL("an external reference has no terminating zero");
        }
        out->data = data;
        out->data_len = len;
        out->decoded = 1u;
        return NJ_OK;
    }
    if (len < NJ_M3G_OBJECT_HEADER) {
        M3G_FAIL("an object of type %u is %lu byte(s), too short to hold a header",
                 (unsigned)type, (unsigned long)len);
    }
    out->user_id = le32(data);
    {
        nj_u4 header = m3g_object_header_size(data, len);
        if (!header) { M3G_FAIL("truncated Object3D header"); }
        /* The type decoders address their payload relative to the minimal
         * twelve-byte header. Keep those offsets while skipping variable
         * animation/user data; no payload copy is needed. */
        data += header - NJ_M3G_OBJECT_HEADER;
        len -= header - NJ_M3G_OBJECT_HEADER;
    }
    /*
     * A Node's transform sits at byte 16 when bit 0 of the enable byte says so
     * (byte 12 is the enable byte, 13-15 the alpha/picking/rendering flags,
     * then the transform).  It is remembered as a pointer into the section
     * buffer - the same shape a VertexArray's bytes are kept in - and the
     * object builder turns it into the Java matrix.
     *
     * Measured: the transform begins at byte 13, right after the enable byte.
     * Every Mesh of fo.m3g/ny.m3g/Att.m3g that carries one reads a coherent
     * translation, unit scale and a 90 degree axis rotation there, and reads
     * 1e11-sized float noise three bytes later - so byte 13 is where the file
     * puts it and the flags are not in between.
     */
    if ((m3g_type_is_node(type) || type == NJ_M3G_T_TEXTURE2D) &&
        len >= NJ_M3G_OBJECT_HEADER + 44u &&
        (data[12] & 0x01u)) {
        out->data = data + NJ_M3G_OBJECT_HEADER + 1u;
        out->data_len = 40u;
    }

    switch (type) {
    case NJ_M3G_T_ANIMATION_CONTROLLER: {
        /*
         * f32 speed, f32 weight, s32 activationTime, s32 deactivationTime,
         * f32 referenceSequenceTime, s32 referenceWorldTime.
         *
         * The numbers a file writes here are the defaults the JSR names:
         * speed 1, weight 1, an empty interval (always active), reference
         * times zero - which is what the keyframe times are measured in.
         */
        if (len < NJ_M3G_OBJECT_HEADER + 24u) {
            M3G_FAIL("truncated AnimationController");
        }
        out->f[0] = bits2f((nj_s4)le32(data + 12u));   /* speed */
        out->f[1] = bits2f((nj_s4)le32(data + 16u));   /* weight */
        out->a = le32(data + 20u);                     /* activationTime */
        out->b = le32(data + 24u);                     /* deactivationTime */
        out->f[2] = bits2f((nj_s4)le32(data + 28u));   /* referenceSequenceTime */
        out->c = le32(data + 32u);                     /* referenceWorldTime */
        break;
    }
    case NJ_M3G_T_KEYFRAME_SEQUENCE: {
        /*
         * The sequence header, and then the keyframes in whichever of the
         * three encodings the file chose.  The keys are left in the file's
         * bytes here; the loader expands them while it allocates the Java
         * arrays, because one expansion is enough and the scan has no host
         * allocation hooks for a second copy.
         *
         * u8 interpolation | u8 repeatMode | u8 encoding |
         * s32 duration | s32 validRangeFirst | s32 validRangeLast |
         * s32 components | s32 keyframeCount, then the keyframes.
         */
        nj_u4 interp, repeat, enc, ncomp, nkeys;
        nj_u8 need;

        if (len < NJ_M3G_OBJECT_HEADER + 23u) {
            M3G_FAIL("truncated KeyframeSequence");
        }
        interp = data[12];
        repeat = data[13];
        enc = data[14];
        ncomp = le32(data + 27u);
        nkeys = le32(data + 31u);
        if (interp < 176u || interp > 180u) {
            M3G_FAIL("a KeyframeSequence holds interpolation %lu",
                     (unsigned long)interp);
        }
        if ((interp == 177u || interp == 179u) && ncomp != 4u) {
            M3G_FAIL("interpolation %lu needs four components",
                     (unsigned long)interp);
        }
        if (ncomp < 1u || ncomp > 64u || nkeys < 1u || nkeys > 65536u) {
            M3G_FAIL("a KeyframeSequence holds %lu keyframe(s) of %lu component(s)",
                     (unsigned long)nkeys, (unsigned long)ncomp);
        }
        if (enc > 2u) {
            M3G_FAIL("a KeyframeSequence is encoded in %lu", (unsigned long)enc);
        }
        need = (nj_u8)nkeys * (4u + (nj_u8)ncomp * (enc == 0u ? 4u : enc == 1u ? 1u : 2u));
        if (enc != 0u) {
            need += (nj_u8)ncomp * 8u;      /* the bias and scale vectors */
        }
        if (need == 0u ||
            need > (nj_u8)(len - (NJ_M3G_OBJECT_HEADER + 23u))) {
            M3G_FAIL("a KeyframeSequence keyframe list runs past its data");
        }
        /* repeatMode is CONSTANT (192) or LOOP (193); anything else keeps the
           default, because the sampler has no other meaning for it. */
        out->a = interp | (repeat << 8) | (enc << 16);
        out->b = nkeys;
        out->c = ncomp;
        out->d = le32(data + 15u);          /* duration */
        out->refs[0] = le32(data + 19u);    /* validRangeFirst */
        out->refs[1] = le32(data + 23u);    /* validRangeLast */
        out->data = data + NJ_M3G_OBJECT_HEADER + 23u;
        out->data_len = (nj_u4)need;
        break;
    }
    case NJ_M3G_T_ANIMATION_TRACK: /* sequence, controller, property */
        if (len < 24u) { M3G_FAIL("truncated AnimationTrack"); }
        out->refs[0] = le32(data + 12u);
        out->refs[1] = le32(data + 16u);
        out->nrefs = 2u;
        out->a = le32(data + 20u);          /* target property, 256..276 */
        break;
    case NJ_M3G_T_POLYGON_MODE:      /* three enumeration bytes */
        if (len < NJ_M3G_OBJECT_HEADER + 3u) {
            M3G_FAIL("a PolygonMode is %lu byte(s)", (unsigned long)len);
        }
        out->a = data[12]; out->b = data[13]; out->c = data[14];
        /*
         * JSR 184 1.1 file format, PolygonMode: the three enumerations are
         * followed by three booleans - two-sided lighting, local camera
         * lighting and perspective correction.  Measured, not assumed: all
         * 1513 PolygonMode objects in the 975 corpus .m3g files carry an
         * eighteen-byte payload, and bytes 15..17 are only ever 0 or 1
         * (two-sided is set on 43 of them, local camera never, perspective
         * correction cleared on 61).  A payload that stops after the
         * enumerations - our own hand-built fixtures - keeps the class
         * defaults; d says the booleans were there.
         */
        if (len >= NJ_M3G_OBJECT_HEADER + 6u) {
            out->f[0] = (float)data[15];
            out->f[1] = (float)data[16];
            out->f[2] = (float)data[17];
            out->d = 1u;
        }
        /* zero means "not set in the file"; anything else is one of the three
           enumerations the format defines, and a file that says otherwise is
           one we would be guessing at */
        if (!((out->a == 0u) || (out->a >= 160u && out->a <= 162u)) ||
            !((out->b == 0u) || (out->b >= 164u && out->b <= 165u)) ||
            !((out->c == 0u) || (out->c >= 168u && out->c <= 169u))) {
            M3G_FAIL("a PolygonMode holds culling=%lu shading=%lu winding=%lu",
                     (unsigned long)out->a, (unsigned long)out->b,
                     (unsigned long)out->c);
        }
        break;
    case NJ_M3G_T_GROUP:
        /*
         * A Group's children are the LAST thing in its data.  Node's own
         * fields sit in front of them and their length depends on which
         * transform representation the file chose, so instead of walking that
         * layout from the front - which is where the previous three wrong
         * guesses about this format came from - the tail is located by
         * requiring the count and the indices to consume the data exactly.
         *
         * Not finding one is not an error: a Group whose children cannot be
         * located draws nothing, which is better than refusing to load a file
         * whose other 51 objects are fine.
         */
        {
            nj_u4 o, k;
            for (o = NJ_M3G_OBJECT_HEADER; o + 4u <= len; o++) {
                nj_u4 n = le32(data + o);
                if (n > 4096u) { continue; }
                if (o + 4u + 4u * n != len) { continue; }
                out->ref_off = o + 4u;
                out->nrefs = (n < (nj_u4)NJ_M3G_MAX_REFS) ? n : (nj_u4)NJ_M3G_MAX_REFS;
                out->nrefs_total = n;
                for (k = 0u; k < out->nrefs; k++) {
                    out->refs[k] = le32(data + out->ref_off + 4u * k);
                }
                break;
            }
            out->a = out->nrefs;
        }
        break;
    case NJ_M3G_T_IMAGE2D: {
        /*
         * Measured over every Image2D the corpus ships (35 in the stored
         * sections, and the shape holds for each one exactly): the format is
         * one byte at 12, isMutable at 13, the width a u32 at 14, the height a
         * u32 at 18 and the size of the palette a u32 at 22.  The palette
         * starts at 26, followed by the pixel byte count and then the pixels.
         * Pixels use one
         * byte per pixel when the image is paletted, and otherwise as many
         * bytes per pixel as the format says.  The reading is accepted only
         * when it consumes the object exactly; anything else is left
         * undecoded, so an untextured surface still draws.
         */
        nj_u4 fmt, bpp, pal;

        if (len < 30u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        fmt = data[12];
        bpp = m3g_image_bpp(fmt);
        out->a = fmt;
        out->b = le32(data + 14u);
        out->c = le32(data + 18u);
        pal = le32(data + 22u);
        if (out->b == 0u || out->b > 4096u || out->c == 0u || out->c > 4096u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        if (pal == 0u) {
            if (len != 30u + out->b * out->c * bpp) {
                out->decoded = 0u;
                return NJ_OK;
            }
        } else if (pal % bpp != 0u || pal > 4u * 1024u ||
                   len != 30u + pal + out->b * out->c) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->d = pal;
        /* The pixel byte count follows the palette, not its size field. */
        out->data = data + (pal ? 26u : 30u);
        out->data_len = len - (pal ? 26u : 30u);
        break;
    }
    case NJ_M3G_T_WORLD:
        /*
         * A World is a Group, but its children do not sit at the end of its
         * data: Node's fields are in front of them and the two references the
         * World adds (its active camera and its background) are behind them.
         *
         * Unlike a Group - where the tail of the data is the anchor - the
         * layout here was measured across the corpus: of the 93 World objects
         * in the collected titles, every single one puts the child count at
         * offset 22 and has exactly eight bytes after the children, so a
         * layout is accepted only when the count, the indices and those eight
         * bytes consume the data exactly.  Without this a World came back with
         * no children, Object3D.find() could not reach the model inside it,
         * and a title that looks its mesh up by userID called addChild(null) -
         * which is 毁灭战士3_10598 failing to start.
         */
        if (len >= 26u) {
            nj_u4 n = le32(data + 22u);
            if ((n > 0u) && (n <= 4096u) &&
                (22u + 4u + 4u * n + 8u == len)) {
                nj_u4 k;
                out->ref_off = 26u;
                out->nrefs = (n < (nj_u4)NJ_M3G_MAX_REFS) ? n
                                                          : (nj_u4)NJ_M3G_MAX_REFS;
                out->nrefs_total = n;
                for (k = 0u; k < out->nrefs; k++) {
                    out->refs[k] = le32(data + out->ref_off + 4u * k);
                }
                out->a = out->nrefs;
                /* The two references the World adds behind its children: the
                   active camera and the background.  Nothing reads them yet;
                   they are kept so that getActiveCamera() and getBackground()
                   can answer instead of the title finding the camera by
                   scanning the children itself. */
                out->b = le32(data + 26u + 4u * n);
                out->c = le32(data + 30u + 4u * n);
            }
        }
        break;
    case NJ_M3G_T_MESH:
        /*
         * A Mesh is a Node followed by the vertex buffer it draws from and its
         * submeshes: for each one an IndexBuffer reference and an Appearance
         * reference.
         *
         * The Node's length is not fixed, which is what made this layout look
         * like two different ones at first.  Byte 12 is the Node's enable bits
         * and bit 0 says whether the 40 bytes of transform (translation, scale,
         * orientation) are in the file; 1,725 of the 2,906 Meshes in the 975
         * corpus files carry them and 988 do not.  Past that a Mesh holds four
         * bytes that are 0xFFFFFFFF in every file (the same eight-byte pair
         * every object's header ends with), then the vertex buffer, then the
         * submesh count and the 8 bytes per submesh.
         *
         * The layout is accepted only when it consumes the object exactly, the
         * same rule the World above is held to: a wrong reading here does not
         * draw nothing, it draws some other object's submesh list.  Measured
         * over the corpus, that rule accepts 2,608 of the 2,906 Meshes; the
         * rest keep their vertex buffer and no submeshes, which is where they
         * are today.
         */
        if (len >= 0x20u) {
            nj_u4 base = 0x10u;
            nj_u4 vb, nsub;

            if ((data[12] & 0x01u) != 0u) {
                base += 40u;
            }
            if (base + 14u <= len && le32(data + base) == 0xFFFFFFFFu) {
                vb = le32(data + base + 6u);
                nsub = le32(data + base + 10u);
                if (nsub <= (nj_u4)(NJ_M3G_MAX_REFS / 2u) &&
                    len == base + 14u + 8u * nsub) {
                    nj_u4 k;
                    int usable = 1;

                    for (k = 0u; k < nsub && usable; k++) {
                        nj_u4 ib = le32(data + base + 14u + 8u * k);
                        nj_u4 app = le32(data + base + 18u + 8u * k);

                        if (ib == 0u || app == 0u) {
                            usable = 0;
                        } else {
                            out->refs[2u * k] = ib;
                            out->refs[2u * k + 1u] = app;
                        }
                    }
                    if (usable) {
                        out->a = vb;
                        out->b = nsub;
                        out->nrefs = 2u * nsub;
                        out->decoded = 1u;
                    }
                }
            }
        }
        break;
    case NJ_M3G_T_VERTEX_BUFFER: {
        /*
         * JSR 184 file format 11.29: defaultColor, the positions reference,
         * positionBias[3], positionScale, the normals and colors references,
         * then a texture-unit count and that many (texCoords, texCoordBias[3],
         * texCoordScale) triples.
         *
         * Measured over the corpus: 1,852 of the 1,901 VertexBuffers are 68
         * bytes (one texture unit) and 49 are 48 (none), and every one of
         * them lands all four references on a VertexArray under the value-2
         * rule the Mesh layout forced.  Nothing is accepted unless the layout
         * consumes the object exactly.
         *
         * The four floats are kept as bit patterns in the reference slots
         * from NJ_M3G_MAX_REFS - 4 upwards: the slots below nrefs are what
         * the roots pass walks, so a float stored there would be mistaken for
         * a reference to some object and would quietly unroot the World.
         */
        if (len >= 48u) {
            nj_u4 texn = le32(data + 44u);
            if (texn <= 8u && len == 48u + 20u * texn) {
                out->a = le32(data + 16u);          /* positions */
                out->b = le32(data + 36u);          /* normals */
                out->c = le32(data + 40u);          /* colors */
                out->refs[0] = out->a;
                out->refs[1] = out->b;
                out->refs[2] = out->c;
                out->nrefs = 3u;
                if (texn > 0u) {
                    out->refs[3] = le32(data + 48u);
                    out->nrefs = 4u;
                    out->refs[8]  = le32(data + 52u);   /* texCoordBias bits */
                    out->refs[9]  = le32(data + 56u);
                    out->refs[10] = le32(data + 60u);
                    out->refs[11] = le32(data + 64u);   /* texCoordScale bits */
                }
                out->refs[NJ_M3G_MAX_REFS - 4u] = le32(data + 20u);  /* bias */
                out->refs[NJ_M3G_MAX_REFS - 3u] = le32(data + 24u);
                out->refs[NJ_M3G_MAX_REFS - 2u] = le32(data + 28u);
                out->refs[NJ_M3G_MAX_REFS - 1u] = le32(data + 32u);  /* scale */
                /* The colour a surface falls back to when it carries neither
                   per-vertex colours nor a Material.  The API's
                   setDefaultColor() writes this field, but a file's value was
                   dropped here, so an untextured, uncoloured, material-less
                   surface drew black instead of the colour it authored. */
                out->d = le32(data + 12u);
                out->decoded = 1u;
            }
        }
        break; }
    case NJ_M3G_T_TRIANGLE_STRIP_ARRAY: {
        /*
         * JSR 184 file format 11.27: an encoding byte (128 = 32-bit indices,
         * 129 = a byte each, 130 = 16-bit each), the index count, that many
         * indices, then a strip count and that many strip lengths which add
         * up to the index count.
         *
         * Measured: all 2,397 TriangleStripArrays in the 975 corpus files
         * consume their object exactly under this reading.  The indices stay
         * in the section buffer and are copied out when the scene graph is
         * built, the way a VertexArray's bytes already are.
         */
        {
            nj_u4 enc = data[12];
            nj_u4 isz = (enc == 128u) ? 4u : (enc == 130u) ? 2u
                     : (enc == 129u) ? 1u : 0u;
            if (enc == 0u && len >= 21u) {
                /*
                 * Encoding zero has no index table: the strip draws vertices
                 * base, base+1, ... in order.  The u32 after the encoding byte
                 * is that first vertex, then the strip count and lengths.
                 * Three of the corpus titles' 50 arrays (the ski-jump title's
                 * whole visible geometry) are written this way, and without
                 * this branch every one of them was refused, so the title had
                 * a HUD over an empty sky.
                 */
                nj_u4 first = le32(data + 13u);
                nj_u4 nstrip = le32(data + 17u);
                nj_u4 total = 0u, k;
                int fits = (nstrip >= 1u && 21u + 4u * nstrip == len);

                for (k = 0u; fits && k < nstrip; k++) {
                    nj_u4 run = le32(data + 21u + 4u * k);

                    if (run == 0u || total > 0x7FFFFFFFu - run) {
                        fits = 0;
                    } else {
                        total += run;
                    }
                }
                if (fits) {
                    out->a = 0u;              /* implicit indices */
                    out->b = total;           /* their count */
                    out->c = nstrip;
                    out->d = first;
                    out->data = data + 17u;   /* where encoding 0 keeps them */
                    out->data_len = len - 17u;
                    out->ref_off = 17u;       /* +17+4 = first strip length */
                    out->decoded = 1u;
                }
            } else if (isz != 0u && len >= 21u) {
                nj_u4 n = le32(data + 13u);
                nj_u4 at = 17u + isz * n;
                if (at + 4u <= len) {
                    nj_u4 nstrip = le32(data + at);
                    /*
                     * The exact-consumption test is the real validator: a
                     * strip count is bounded by what is left of the object.
                     * The rally title's terrain carries 242, 262 and 320
                     * strips in one array, so an earlier ceiling of 64 threw
                     * away exactly the meshes that make up the ground.
                     */
                    if (nstrip >= 1u && at + 4u + 4u * nstrip == len) {
                        out->a = enc;
                        out->b = n;
                        out->c = nstrip;
                        out->data = data + 17u;
                        out->data_len = len - 17u;
                        out->ref_off = at;   /* where the strip lengths sit */
                        out->decoded = 1u;
                    }
                }
            }
        }
        break; }
    case NJ_M3G_T_SKINNED_MESH:
        /*
         * A SkinnedMesh is a Mesh payload with one tail after the submesh
         * pairs: the skeleton Group, the number of bone transform records and
         * then one record per bone - the node that drives it, the first
         * vertex it moves, how many it moves and the integer weight it moves
         * them with.
         *
         * The records stay in the file bytes here: the decode step runs before
         * the scanner may allocate, and the ranges only matter once the scene
         * graph exists.  The scalar slots carry the links: a is the vertex
         * buffer, b the submesh count, c the skeleton reference and d the
         * number of records.  A payload with a Mesh-length body and no valid
         * tail is still accepted as a plain Mesh - a model must never become
         * invisible because its rig is malformed, so it draws in bind pose.
         */
        if (len >= 0x20u) {
            nj_u4 base = 0x10u;
            nj_u4 vb, nsub;

            if ((data[12] & 0x01u) != 0u) {
                base += 40u;
            }
            if (base + 14u <= len && le32(data + base) == 0xFFFFFFFFu &&
                len >= base + 14u) {
                vb = le32(data + base + 6u);
                nsub = le32(data + base + 10u);
                if (vb != 0u && nsub >= 1u &&
                    nsub <= (nj_u4)(NJ_M3G_MAX_REFS / 2u) &&
                    nsub <= (len - base - 14u) / 8u) {
                    nj_u4 at = base + 14u + 8u * nsub;
                    nj_u4 k;
                    int usable = 1;

                    for (k = 0u; k < nsub && usable; k++) {
                        nj_u4 ib = le32(data + base + 14u + 8u * k);
                        nj_u4 app = le32(data + base + 18u + 8u * k);

                        if (ib == 0u || app == 0u) {
                            usable = 0;
                        } else {
                            out->refs[2u * k] = ib;
                            out->refs[2u * k + 1u] = app;
                        }
                    }
                    if (usable) {
                        out->a = vb;
                        out->b = nsub;
                        out->nrefs = 2u * nsub;
                        if (len == at) {
                            out->decoded = 1u;   /* bind pose only */
                        } else if (len - at >= 8u) {
                            nj_u4 skel = le32(data + at);
                            nj_u4 ntr = le32(data + at + 4u);
                            nj_u4 bytes = len - at - 8u;

                            /* Records may name the same bone over disjoint
                             * ranges. Their count is bounded by the payload,
                             * not by the bone roster or influences per vertex.
                             * Divide before multiplying: a forged UInt32 count
                             * must not wrap into a short, apparently valid tail.
                             * Zero records still retain the skeleton edge. */
                            if (skel != 0u && bytes % 16u == 0u &&
                                ntr == bytes / 16u) {
                                out->c = skel;
                                out->d = ntr;
                                out->decoded = 1u;
                            }
                        }
                    }
                }
            }
        }
        break;
    case NJ_M3G_T_VERTEX_ARRAY:      /* componentSize, componentCount, componentType */
        if (len < NJ_M3G_OBJECT_HEADER + 3u) {
            M3G_FAIL("a VertexArray is %lu byte(s)", (unsigned long)len);
        }
        out->a = data[12]; out->b = data[13]; out->c = data[14];
        /*
         * JSR 184 file format 11.28: componentSize, componentCount, the
         * encoding, then a UInt16 vertex count, and only then the components.
         * The two bytes of the count are why the data starts at 17: a reading
         * that started at 15 put every value half a component out of step,
         * and a shape that is out of step is not a shape that is missing.
         * Measured across the corpus, all 5,210 VertexArrays consume their
         * object exactly under this reading (17 + vertexCount * size * count).
         */
        out->data = data + NJ_M3G_OBJECT_HEADER + 5u;
        out->data_len = len - (NJ_M3G_OBJECT_HEADER + 5u);
        if (!(out->a == 0u || out->a == 1u || out->a == 2u || out->a == 4u) ||
            out->b > 4u || out->c > 2u) {
            M3G_FAIL("a VertexArray holds size=%lu count=%lu type=%lu",
                     (unsigned long)out->a, (unsigned long)out->b,
                     (unsigned long)out->c);
        }
        break;
    /*
     * The types below are what turns a white silhouette into the picture the
     * title drew: an Appearance names the material, the polygon mode, the
     * compositing mode and the textures; a Material holds the colours; a
     * Background holds the colour the viewport is cleared to.  Each reading is
     * accepted only when it consumes the object exactly - the same rule the
     * World and the Mesh were read under - because a layout that merely fits
     * is a layout that draws the wrong picture rather than none.
     */
    case NJ_M3G_T_APPEARANCE:
        /*
         * layer, then compositingMode, fog, polygonMode and material, then a
         * COUNT and that many texture references - which is what
         * m3gLoadAppearance() in the reference loader reads, field for field.
         * The count is a number, not a reference: reading it as one put the
         * first texture into the second unit's slot and left unit 0 pointing
         * at whatever object the number happened to name, so a textured track
         * came out untextured (or worse, textured with the wrong image).
         */
        if (len < 33u || (len - 33u) % 4u != 0u || (len - 33u) / 4u > 2u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->a = data[12];
        out->refs[0] = le32(data + 13u);      /* compositingMode */
        out->refs[1] = le32(data + 17u);      /* fog */
        out->refs[2] = le32(data + 21u);      /* polygonMode */
        out->refs[3] = le32(data + 25u);      /* material */
        {
            nj_u4 ntex = le32(data + 29u);

            if (ntex != (len - 33u) / 4u) {
                out->decoded = 0u;
                return NJ_OK;
            }
            out->refs[4] = (ntex > 0u) ? le32(data + 33u) : 0u;
            out->refs[5] = (ntex > 1u) ? le32(data + 37u) : 0u;
            out->nrefs = 4u + (ntex > 2u ? 2u : ntex);
        }
        break;
    case NJ_M3G_T_BACKGROUND:
        /* 11.5: the colour, the image, the two image modes, the four crop
           numbers and the two clear flags.  Two corpus Backgrounds carry four
           bytes more, so the rule is "at least", and the fields read are the
           ones this runtime has somewhere to put. */
        if (len < 40u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->a = m3g_rgba(data + 12);
        out->refs[0] = le32(data + 16);          /* backgroundImage */
        out->nrefs = 1u;
        out->b = (nj_u4)data[20] | ((nj_u4)data[21] << 8) |
                 ((nj_u4)data[38] << 16) | ((nj_u4)data[39] << 17);
        break;
    case NJ_M3G_T_CAMERA: {
        nj_u4 base = m3g_node_data(data, len);

        /*
         * 11.6: a Byte projectionType and then either a 4x4 matrix (GENERIC)
         * or fovy, aspectRatio, near, far.  The reading is chosen by length,
         * not by the type byte: the corpus writes 49 and 50 there, neither of
         * which is the 0 the specification names, while all 152 of its Cameras
         * consume their object exactly under one of these two shapes.
         */
        if (len == base + 17u) {
            out->a = 1u;                         /* perspective */
            out->f[0] = bits2f((nj_s4)le32(data + base + 1u));   /* fovy */
            out->f[1] = bits2f((nj_s4)le32(data + base + 5u));   /* aspect */
            out->f[2] = bits2f((nj_s4)le32(data + base + 9u));   /* near */
            out->f[3] = bits2f((nj_s4)le32(data + base + 13u));  /* far */
        } else if (len == base + 65u) {
            out->a = 0u;                         /* a handed-over matrix */
            out->data = data + base + 1u;
            out->data_len = 64u;
        } else {
            out->decoded = 0u;      /* a shape this runtime does not read */
            return NJ_OK;
        }
        break;
    }
    case NJ_M3G_T_COMPOSITING_MODE:
        if (len != 26u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->a = (nj_u4)(data[12] ? 1u : 0u) | (nj_u4)(data[13] ? 2u : 0u) |
                 (nj_u4)(data[14] ? 4u : 0u) | (nj_u4)(data[15] ? 8u : 0u) |
                 ((nj_u4)data[16] << 8) | ((nj_u4)data[17] << 16);
        out->f[0] = bits2f((nj_s4)le32(data + 18));   /* depthOffsetFactor */
        out->f[1] = bits2f((nj_s4)le32(data + 22));   /* depthOffsetUnits */
        break;
    case NJ_M3G_T_FOG:
        if (len != 20u && len != 24u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->a = m3g_rgb(data + 12);
        out->b = data[15];                       /* mode */
        out->f[0] = bits2f((nj_s4)le32(data + 16));
        out->f[1] = (len == 24u) ? bits2f((nj_s4)le32(data + 20)) : 0.0f;
        break;
    case NJ_M3G_T_LIGHT: {
        nj_u4 base = m3g_node_data(data, len);

        if (len != base + 28u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->f[0] = bits2f((nj_s4)le32(data + base));        /* attenuation */
        out->f[1] = bits2f((nj_s4)le32(data + base + 4u));
        out->f[2] = bits2f((nj_s4)le32(data + base + 8u));
        out->a = m3g_rgb(data + base + 12u);                 /* color */
        out->b = data[base + 15u];                           /* mode */
        out->f[3] = bits2f((nj_s4)le32(data + base + 16u));  /* intensity */
        out->f[4] = bits2f((nj_s4)le32(data + base + 20u));  /* spotAngle */
        out->f[5] = bits2f((nj_s4)le32(data + base + 24u));  /* spotExponent */
        break;
    }
    case NJ_M3G_T_MATERIAL:
        if (len != 30u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->a = m3g_rgb(data + 12);             /* ambient */
        out->b = m3g_rgba(data + 15);            /* diffuse */
        out->c = m3g_rgb(data + 19);             /* emissive */
        out->d = m3g_rgb(data + 22);             /* specular */
        out->f[0] = bits2f((nj_s4)le32(data + 25));   /* shininess */
        out->f[1] = (data[29] != 0u) ? 1.0f : 0.0f;   /* vertexColorTracking */
        break;
    case NJ_M3G_T_TEXTURE2D: {
        nj_u4 xf = m3g_xform_data(data, len);    /* 12, or 52 with a component */
        nj_u4 gflag = (len > xf + 1u) ? data[xf + 1u] : 0u;
        nj_u4 base = xf + 2u;

        /* Component-transform flag + optional 40 bytes + general-transform
           flag precede the image reference.  Both flags occupy a byte even
           when false; the sampler payload itself is twelve bytes.  A
           general transform inserts a row-major 4x4 matrix (64 bytes) before
           the sampler; five map textures in the CS titles author one, and
           refusing the object left their ground and walls untextured. */
        if (gflag) {
            if (len != base + 64u + 12u) {
                out->decoded = 0u;
                return NJ_OK;
            }
            out->data = data + base;             /* the matrix, for the linker */
            out->data_len = 64u;
            base += 64u;
        } else if (len != base + 12u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->refs[0] = le32(data + base);        /* image */
        out->nrefs = 1u;
        out->a = m3g_rgb(data + base + 4u);      /* blendColor */
        out->b = (nj_u4)data[base + 7u] | ((nj_u4)data[base + 8u] << 8) |
                 ((nj_u4)data[base + 9u] << 16) | ((nj_u4)data[base + 10u] << 24);
        out->c = (nj_u4)data[base + 11u];
        break;
    }
    case NJ_M3G_T_SPRITE: {
        nj_u4 base = m3g_node_data(data, len);

        if (len != base + 25u) {
            out->decoded = 0u;
            return NJ_OK;
        }
        out->refs[0] = le32(data + base);        /* image */
        out->refs[1] = le32(data + base + 4u);   /* appearance */
        out->nrefs = 2u;
        out->a = data[base + 8u];                /* isScaled */
        break;
    }
    default:
        out->decoded = 0u;
        return NJ_OK;
    }
    out->decoded = 1u;
    return NJ_OK;
}

/* ---- the object layer ------------------------------------------------- */

/*
 * Walk the objects inside every section of a .m3g file.
 *
 * The container layer only proves that the sections tile the file.  This is
 * the layer beneath it: a section's payload is a run of objects, each a one
 * byte type, a four byte little endian data length, and that many bytes of
 * data.  A compressed section is inflated through the port's inflate hook,
 * because the runtime has no decompressor of its own and is meant to build
 * without one - a port that leaves the hook null gets "unsupported" here
 * rather than a wrong answer.
 *
 * `out` may be NULL with `out_cap` zero: the counts are reported either way,
 * so a caller can ask "how many" and "which ones" separately.
 */
#define M3G_SCAN_FAIL(...) do { nj_host_free(vm, scratch); M3G_FAIL(__VA_ARGS__); } while (0)

nj_u4 nj_m3g_ref_at(const nj_m3g_fields *f, nj_u4 k)
{
    if (k < (nj_u4)NJ_M3G_MAX_REFS) {
        return f->refs[k];
    }
    return (f->extra != NULL) ? f->extra[k - (nj_u4)NJ_M3G_MAX_REFS] : 0u;
}

#if NJ_ENABLE_M3G
/* Release the per-object overflow lists of a scan result. */
static void m3g_free_refs(nj_vm *vm, nj_m3g_object *objs, nj_u4 nobj)
{
    nj_u4 i;

    for (i = 0u; i < nobj; i++) {
        nj_host_free(vm, objs[i].fields.owned_data);
        objs[i].fields.owned_data = NULL;
        nj_host_free(vm, objs[i].fields.animation_refs);
        objs[i].fields.animation_refs = NULL;
        objs[i].fields.nanimation_refs = 0u;
        if (objs[i].fields.extra != NULL) {
            nj_host_free(vm, objs[i].fields.extra);
            objs[i].fields.extra = NULL;
        }
    }
}
#endif

static nj_status m3g_scan_objects(nj_vm *vm, const nj_u1 *p, nj_u4 n,
                              nj_m3g_object *out, nj_u4 out_cap,
                              nj_u4 *count, nj_u4 *sections,
                              char *err, nj_u4 errcap, int borrow_plain)
{
    nj_u4 off, nsec = 0, nobj = 0, scratch_cap = 0;
    nj_u1 *scratch = NULL;
    nj_status st;

    if (count)    { *count = 0; }
    if (sections) { *sections = 0; }
    st = nj_m3g_container_probe(p, n, NULL, 0, err, errcap);
    if (st != NJ_OK) { return st; }

    n = m3g_file_extent(p, n);       /* the same bound the probe just applied */
    off = NJ_M3G_HEADER;
    while (off < n) {
        nj_u4 clen = le32(p + off + 1u);
        nj_u4 ulen = le32(p + off + 5u);
        nj_u4 body_len = clen - NJ_M3G_SECTION_MIN;   /* less header and Adler32 */
        const nj_u1 *body;
        nj_u4 at;

        nsec++;
        /*
         * The first section is the file header, and its payload is a header -
         * version, flags, a few counts - not a run of objects.  Walking it as
         * objects reads its fields as lengths, which is exactly the nonsense
         * this check exists to catch.
         */
        if (off == NJ_M3G_HEADER || ulen == 0u) { off += clen; continue; }
        if (p[off] == 1u) {
            if (ulen > scratch_cap) {
                nj_host_free(vm, scratch);
                scratch = (nj_u1 *)nj_host_alloc(vm, (nj_size)ulen);
                scratch_cap = scratch ? ulen : 0u;
                if (!scratch) {
                    M3G_SCAN_FAIL("out of host memory for a %lu byte section",
                                  (unsigned long)ulen);
                }
            }
            if (vm && vm->port && vm->port->inflate) {
                st = vm->port->inflate(vm->port->ud, p + off + NJ_M3G_SECTION,
                                       body_len, scratch, ulen);
            } else {
                nj_u4 decoded_len = ulen;
                st = nj_inflate_zlib(p + off + NJ_M3G_SECTION, body_len,
                                     scratch, &decoded_len);
                if (st == NJ_OK && decoded_len != ulen) {
                    st = NJ_ERR_FORMAT;
                }
            }
            if (st != NJ_OK) {
                M3G_SCAN_FAIL("the section at %lu did not inflate to the %lu byte(s) it declares",
                              (unsigned long)off, (unsigned long)ulen);
            }
            body = scratch;
            body_len = ulen;
        } else {
            body = p + off + NJ_M3G_SECTION;
        }

        at = 0;
        while (at + 5u <= body_len) {
            nj_u1 type = body[at];
            nj_u4 olen = le32(body + at + 1u);
            if (olen > body_len - at - 5u) {
                M3G_SCAN_FAIL("an object at %lu in the section at %lu says it is %lu byte(s) but only %lu remain",
                              (unsigned long)at, (unsigned long)off,
                              (unsigned long)olen, (unsigned long)(body_len - at - 5u));
            }
            if (out && nobj < out_cap) {
                out[nobj].type = type;
                out[nobj].off  = off + NJ_M3G_SECTION + at;
                out[nobj].decoded = (nj_m3g_decode_object(body + at + 5u, olen, type,
                                                          &out[nobj].fields,
                                                          NULL, 0u) == NJ_OK);
                out[nobj].len  = olen;
                /* an external reference is a bare string, everything else
                   starts with its userID */
                out[nobj].user_id = (type == NJ_M3G_TYPE_EXTERNAL_REF || olen < 4u)
                                  ? 0u : le32(body + at + 5u);
                {
                    nj_m3g_fields *f = &out[nobj].fields;
                    nj_u4 header = type == NJ_M3G_TYPE_EXTERNAL_REF ? 0u
                        : m3g_object_header_size(body + at + 5u, olen);
                    /* Report initialized entries even on a later allocation or
                     * framing failure, so callers can release every owned list. */
                    if (count) { *count = nobj + 1u; }
                    if (header) {
                        nj_u4 k, tracks = le32(body + at + 9u);
                        if (tracks) {
                            f->animation_refs = (nj_u4 *)nj_host_alloc(
                                vm, (nj_size)tracks * sizeof(nj_u4));
                            if (!f->animation_refs) {
                                M3G_SCAN_FAIL("out of host memory for animation references");
                            }
                            f->nanimation_refs = tracks;
                            for (k = 0u; k < tracks; k++) {
                                f->animation_refs[k] = le32(body + at + 13u + 4u * k);
                            }
                        }
                        /* ref_off is relative to the decoder's adjusted data;
                         * overflow children are copied from the original bytes. */
                        if (f->nrefs_total) { f->ref_off += header - 12u; }
                    }
                    /* Loader.load(String) owns the JAR resource until linking
                     * finishes. Plain sections can point straight into it.
                     * Inflated scratch is overwritten on the next section. */
                    if (f->data && f->data_len && (!borrow_plain || body == scratch)) {
                        f->owned_data = (nj_u1 *)nj_host_alloc(vm, f->data_len);
                        if (!f->owned_data) { M3G_SCAN_FAIL("out of host memory for object data"); }
                        memcpy(f->owned_data, f->data, f->data_len);
                        f->data = f->owned_data;
                    }
                    /*
                     * A SkinnedMesh's bone records are copied out of the
                     * section for the same reason a VertexArray's components
                     * are: the bytes are released before the scene graph is
                     * linked, and the link step needs the ranges and weights.
                     * They ride the overflow list, which a mesh never uses for
                     * child references, so the two cannot collide.
                     */
                    if (type == NJ_M3G_T_SKINNED_MESH && f->decoded &&
                        f->b > 0u && f->d > 0u && f->nrefs_total == 0u) {
                        const nj_u1 *sd = body + at + 5u;
                        nj_u4 sh = m3g_object_header_size(sd, olen);
                        nj_u4 base = 0x10u, slen;

                        if (sh < NJ_M3G_OBJECT_HEADER || sh > olen) {
                            M3G_SCAN_FAIL("truncated SkinnedMesh header");
                        }
                        sd += sh - NJ_M3G_OBJECT_HEADER;
                        slen = olen - (sh - NJ_M3G_OBJECT_HEADER);
                        if (slen <= 12u) {
                            M3G_SCAN_FAIL("truncated SkinnedMesh node");
                        }
                        if ((sd[12] & 0x01u) != 0u) {
                            base += 40u;
                        }
                        if (base > slen || slen - base < 14u ||
                            f->b > (slen - base - 14u) / 8u) {
                            M3G_SCAN_FAIL("truncated SkinnedMesh submeshes");
                        }
                        {
                            nj_u4 sat = base + 14u + 8u * f->b;
                            nj_u4 ntr, bytes, k;
                            nj_u4 *rec;

                            if (slen - sat < 8u) {
                                M3G_SCAN_FAIL("truncated SkinnedMesh tail");
                            }
                            ntr = le32(sd + sat + 4u);
                            bytes = slen - sat - 8u;
                            if (ntr != f->d || bytes % 16u != 0u ||
                                ntr != bytes / 16u) {
                                M3G_SCAN_FAIL("SkinnedMesh record count changed");
                            }
                            /* bytes == 16*ntr == 4*ntr*sizeof(nj_u4), proven
                             * without a product in the 32-bit allocation size. */
                            rec = (nj_u4 *)nj_host_alloc(vm, bytes);
                            if (!rec) {
                                M3G_SCAN_FAIL("out of host memory for a skin");
                            }
                            for (k = 0u; k < ntr; k++) {
                                const nj_u1 *r2 = sd + sat + 8u + 16u * k;
                                rec[4u * k]      = le32(r2);
                                rec[4u * k + 1u] = le32(r2 + 4u);
                                rec[4u * k + 2u] = le32(r2 + 8u);
                                rec[4u * k + 3u] = le32(r2 + 12u);
                            }
                            f->extra = rec;
                        }
                    }
                    if (f->nrefs_total > (nj_u4)NJ_M3G_MAX_REFS) {
                        nj_u4 want = f->nrefs_total - (nj_u4)NJ_M3G_MAX_REFS;
                        nj_u4 *more = (nj_u4 *)nj_host_alloc(
                            vm, (nj_size)want * sizeof(nj_u4));
                        if (more == NULL) {
                            /* keep what fits rather than reading past it */
                            f->nrefs_total = (nj_u4)NJ_M3G_MAX_REFS;
                        } else {
                            nj_u4 k;
                            for (k = 0u; k < want; k++) {
                                more[k] = le32(body + at + 5u + f->ref_off +
                                               4u * ((nj_u4)NJ_M3G_MAX_REFS + k));
                            }
                            f->extra = more;
                        }
                    }
                }
            }
            nobj++;
            at += 5u + olen;
        }
        if (at != body_len) {
            M3G_SCAN_FAIL("the objects in the section at %lu end at %lu, not at %lu",
                          (unsigned long)off, (unsigned long)at, (unsigned long)body_len);
        }
        off += clen;
    }

    nj_host_free(vm, scratch);
    if (count)    { *count = nobj; }
    if (sections) { *sections = nsec; }
    return NJ_OK;
}


nj_status nj_m3g_scan_objects(nj_vm *vm, const nj_u1 *p, nj_u4 n,
                              nj_m3g_object *out, nj_u4 out_cap,
                              nj_u4 *count, nj_u4 *sections,
                              char *err, nj_u4 errcap)
{
    return m3g_scan_objects(vm, p, n, out, out_cap, count, sections, err, errcap, 0);
}

/*
 * Walk the object stream inside one inflated section.
 *
 * An object is type(1), then the length of its data (u32 little endian, NOT
 * counting the five byte header), then the data.  Getting that one field wrong
 * by five bytes per object is what turned 36859 real objects into nonsense
 * types: the walk drifts one byte further out of step with every object.  The
 * chain must tile the section exactly, for the same
 * reason the sections must tile the file: a reader that tolerates a short
 * object will read the next object's type byte out of this one's payload and
 * report a nonsense type several objects later, far from the damage.
 *
 * Nothing here interprets a payload.  That is the point: this layer answers
 * "is this stream a well formed sequence of objects", and the object decoder
 * answers "is this Mesh well formed".  Merging the two makes a truncated file
 * indistinguishable from an object type we do not implement yet.
 */
nj_status nj_m3g_objects_probe(const nj_u1 *p, nj_u4 n, nj_u4 *count,
                               nj_u1 *types, nj_u4 type_count,
                               char *err, nj_u4 errcap)
{
    nj_u4 off = 0, seen = 0;

    if (err && errcap) { err[0] = '\0'; }
    if (count) { *count = 0u; }
    if (!p && n != 0u) { M3G_FAIL("no bytes"); }
    while (off < n) {
        nj_u4 len;
        if (n - off < 5u) {
            M3G_FAIL("an object header at %lu is cut short: %lu byte(s) left",
                     (unsigned long)off, (unsigned long)(n - off));
        }
        len = le32(p + off + 1u);
        if (p[off] > 22u && p[off] != 255u) {
            M3G_FAIL("the object at %lu has type %u, and 23..254 are reserved",
                     (unsigned long)off, (unsigned)p[off]);
        }
        if (len > n - off - 5u) {
            M3G_FAIL("the object at %lu says its data is %lu byte(s), which runs past the end of a %lu byte section",
                     (unsigned long)off, (unsigned long)len, (unsigned long)n);
        }
        if (types && seen < type_count) { types[seen] = p[off]; }
        seen++;
        off += 5u + len;
    }
    if (count) { *count = seen; }
    return NJ_OK;
}


#define NJFN(name) NJ_NATIVE_FN(name)

/*
 * This module needs the libm transcendentals, and so it is only useful in a
 * build that has them: -DNJ_ENABLE_M3G=1 together with -DNJ_ENABLE_FLOAT=0
 * leaves the rotation helpers without sqrtf/cosf/sinf.  Say so at compile
 * time instead of failing to link with no explanation.
 */
#ifdef NJ_ENABLE_FLOAT
#if NJ_ENABLE_M3G && !NJ_ENABLE_FLOAT
#error "JSR 184 needs libm: build with NJ_ENABLE_FLOAT=1 or NJ_ENABLE_M3G=0"
#endif
#endif

#define NJ_C_O3D     "javax/microedition/m3g/Object3D"
#define NJ_C_XFORM   "javax/microedition/m3g/Transform"
#define NJ_C_XABLE   "javax/microedition/m3g/Transformable"
#define NJ_C_NODE    "javax/microedition/m3g/Node"
#define NJ_C_GROUP   "javax/microedition/m3g/Group"
#define NJ_C_WORLD   "javax/microedition/m3g/World"
#define NJ_C_CAMERA  "javax/microedition/m3g/Camera"
#define NJ_C_LIGHT   "javax/microedition/m3g/Light"
#define NJ_C_BG      "javax/microedition/m3g/Background"
#define NJ_C_G3D     "javax/microedition/m3g/Graphics3D"
#define NJ_C_LOADER  "javax/microedition/m3g/Loader"
#define NJ_C_IMAGE2D "javax/microedition/m3g/Image2D"
#define NJ_C_ATRACK  "javax/microedition/m3g/AnimationTrack"
#define NJ_C_APPEAR  "javax/microedition/m3g/Appearance"
#define NJ_C_MESH    "javax/microedition/m3g/Mesh"
#define NJ_C_MORPH   "javax/microedition/m3g/MorphingMesh"
#define NJ_C_SKIN    "javax/microedition/m3g/SkinnedMesh"
#define NJ_C_POLY    "javax/microedition/m3g/PolygonMode"
#define NJ_C_COMP    "javax/microedition/m3g/CompositingMode"
#define NJ_C_TEX2D   "javax/microedition/m3g/Texture2D"
#define NJ_C_MAT     "javax/microedition/m3g/Material"
#define NJ_C_VBUF    "javax/microedition/m3g/VertexBuffer"
#define NJ_C_IBUF    "javax/microedition/m3g/IndexBuffer"
#define NJ_C_SPRITE3D "javax/microedition/m3g/Sprite3D"
/* Distinct from nj_midp.h's NJ_C_SPRITE3D, which is the GAME package's
   javax/microedition/lcdui/game/Sprite: the two names clashed and whichever
   header was read last won (-Wmacro-redefined). */
#define NJ_C_M3G_SPRITE "javax/microedition/m3g/Sprite"
#define NJ_C_FOG      "javax/microedition/m3g/Fog"
#define NJ_C_RAY      "javax/microedition/m3g/RayIntersection"
#define NJ_C_ACTL     "javax/microedition/m3g/AnimationController"
#define NJ_C_KFS      "javax/microedition/m3g/KeyframeSequence"
#define NJ_C_VARR     "javax/microedition/m3g/VertexArray"
#define NJ_C_TSA      "javax/microedition/m3g/TriangleStripArray"
#define NJ_C_VECTOR  "java/util/Vector"
#define NJ_C_IMAGE   "javax/microedition/lcdui/Image"

#if NJ_ENABLE_M3G

/* ------------------------------------------------------------------ */
/* Matrices                                                            */
/* ------------------------------------------------------------------ */
/*
 * A 4x4 matrix stored as a java float[16] in row-major order, acting on
 * column vectors: v' = M * v.  The array lives in a field of the object that
 * owns it - there is no C-side matrix cache and nothing is global.
 */
#define NJ_MF 16

/*
 * Look a field up, or throw.  Declared here and defined with the rest of the
 * helpers far below, because the natives that use it are spread over the whole
 * file: the batch that added the second half of the JSR 184 surface put one
 * native above the definition, and gcc refuses to guess a signature.
 */
static nj_field *m3g_fof(nj_vm *vm, const char *cls, const char *name,
                         const char *desc);

/* Keep mutability in the existing format word, not another per-image field.
 * Pixel uploads must not change it, and every format consumer masks it out. */
#define M3G_IMAGE_MUTABLE 0x100u
#define M3G_IMAGE_FORMAT_MASK 0xffu
static nj_s4 m3g_image_format(nj_vm *vm, nj_ref image)
{
    return (nj_s4)((nj_u4)nj_iget(vm, image,
                   m3g_fof(vm, NJ_C_IMAGE2D, "_nj_fmt", "I")) &
                   M3G_IMAGE_FORMAT_MASK);
}

/*
 * Floats live in int fields as their IEEE-754 bit patterns.  The public field
 * accessors are nj_field_read_int / nj_field_write_int, the storage is four
 * bytes either way, and nothing outside this file reads these fields.
 */
static nj_s4 f2bits(float f)
{
    union { float f; nj_s4 i; } u;
    u.f = f;
    return u.i;
}

static nj_ref mat_new(nj_vm *vm);

/*
 * The matrix a scene object carries, allocated the first time anybody asks.
 *
 * A node decoded out of an .m3g file has its matrix filled in by the loader,
 * but a node built with `new Group()` has never stored one - the field is
 * null, and every Transformable method used to quietly do nothing with it.
 * That is why 毁灭战士3_10598 kept drawing nothing even after postRotate
 * existed: the call was answered, and had nowhere to write.  The identity
 * matrix is the value the JSR gives a fresh Transformable, so installing it
 * on first access is the behaviour a title already expects.
 */
static float *mat_of(nj_vm *vm, nj_ref obj, const char *cls, const char *name)
{
    nj_field *f;
    nj_ref a;

    if (!obj) {
        return NULL;
    }
    f = nj_field_lookup(vm, cls, name, "[F", 0);
    if (!f) {
        return NULL;
    }
    a = nj_rget(vm, obj, f);
    if (!a) {
        a = mat_new(vm);
        if (!a) {
            return NULL;
        }
        nj_rput(vm, obj, f, a);
    }
    return (float *)a->u.bytes;
}

static nj_ref mat_new(nj_vm *vm)
{
    nj_ref a = nj_array_new(vm, "F", NJ_MF);
    float *m;

    if (!a) {
        return 0;
    }
    m = (float *)a->u.bytes;
    memset(m, 0, sizeof(float) * NJ_MF);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    return a;
}

static void mat_mul(const float *a, const float *b, float *out)
{
    float r[NJ_MF];
    int i, j, k;

    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            float s = 0.0f;
            for (k = 0; k < 4; k++) {
                s += a[i * 4 + k] * b[k * 4 + j];
            }
            r[i * 4 + j] = s;
        }
    }
    memcpy(out, r, sizeof(r));
}

static void mat_identity(float *m)
{
    memset(m, 0, sizeof(float) * NJ_MF);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mat_translate(float *m, float x, float y, float z)
{
    float t[NJ_MF];

    mat_identity(t);
    t[3] = x;
    t[7] = y;
    t[11] = z;
    mat_mul(m, t, m);
}

static void mat_scale(float *m, float x, float y, float z)
{
    float t[NJ_MF];

    mat_identity(t);
    t[0] = x;
    t[5] = y;
    t[10] = z;
    mat_mul(m, t, m);
}

/*
 * postRotate(angle, ax, ay, az): right-hand rule about the (not necessarily
 * normalised) axis, in degrees, which is what the JSR specifies.
 */
static void mat_rotate(float *m, float deg, float ax, float ay, float az)
{
    float t[NJ_MF];
    float len = sqrtf(ax * ax + ay * ay + az * az);
    float rad, c, s, ic;

    if (len <= 0.0f) {
        return;                     /* a zero axis rotates nothing */
    }
    ax /= len; ay /= len; az /= len;
    rad = deg * 3.14159265358979f / 180.0f;
    c = cosf(rad); s = sinf(rad); ic = 1.0f - c;

    mat_identity(t);
    t[0] = ax * ax * ic + c;
    t[1] = ax * ay * ic - az * s;
    t[2] = ax * az * ic + ay * s;
    t[4] = ay * ax * ic + az * s;
    t[5] = ay * ay * ic + c;
    t[6] = ay * az * ic - ax * s;
    t[8] = az * ax * ic - ay * s;
    t[9] = az * ay * ic + ax * s;
    t[10] = az * az * ic + c;
    mat_mul(m, t, m);
}

/*
 * Invert in place.  The affine case is handled directly (transpose the
 * rotation basis and negate the translation); anything with a non-affine
 * bottom row falls back to Gauss-Jordan, and a singular matrix becomes the
 * identity, which is what the JSR says to do rather than throwing.
 */
static void mat_invert(float *m)
{
    float inv[NJ_MF], tmp[NJ_MF];
    int i, j, k;
    int affine = (m[12] == 0.0f && m[13] == 0.0f && m[14] == 0.0f &&
                  m[15] == 1.0f);

    if (affine) {
        /*
         * The upper-left 3x3 block inverse, then minus that times the
         * translation - which lives in column 3 (elements 3, 7, 11) because
         * this is a row-major matrix acting on column vectors, not in the
         * fourth row.  Transposing the block and negating the translation -
         * the shortcut for a pure rotation - is wrong the moment there is a
         * scale in the matrix, and a title that inverts its own transform
         * after scaling a node would silently get the scale twice.
         */
        float a = m[0], b = m[1], c = m[2];
        float d = m[4], e = m[5], f = m[6];
        float g = m[8], h = m[9], i2 = m[10];
        float det = a * (e * i2 - f * h) - b * (d * i2 - f * g) +
                    c * (d * h - e * g);

        if (fabsf(det) <= 1e-12f) {
            mat_identity(m);        /* singular: the JSR says identity */
            return;
        }
        inv[0] = (e * i2 - f * h) / det;
        inv[1] = (c * h - b * i2) / det;
        inv[2] = (b * f - c * e) / det;
        inv[3] = -(inv[0] * m[3] + inv[1] * m[7] + inv[2] * m[11]);
        inv[4] = (f * g - d * i2) / det;
        inv[5] = (a * i2 - c * g) / det;
        inv[6] = (c * d - a * f) / det;
        inv[7] = -(inv[4] * m[3] + inv[5] * m[7] + inv[6] * m[11]);
        inv[8] = (d * h - e * g) / det;
        inv[9] = (b * g - a * h) / det;
        inv[10] = (a * e - b * d) / det;
        inv[11] = -(inv[8] * m[3] + inv[9] * m[7] + inv[10] * m[11]);
        inv[12] = 0.0f;
        inv[13] = 0.0f;
        inv[14] = 0.0f;
        inv[15] = 1.0f;
        memcpy(m, inv, sizeof(inv));
        return;
    }

    mat_identity(tmp);
    for (i = 0; i < 4; i++) {
        int piv = i;
        float best = fabsf(m[i * 4 + i]);

        for (k = i + 1; k < 4; k++) {
            float v = fabsf(m[k * 4 + i]);
            if (v > best) { best = v; piv = k; }
        }
        if (best <= 0.0f) {
            mat_identity(m);        /* singular: the JSR says identity */
            return;
        }
        if (piv != i) {
            for (j = 0; j < 4; j++) {
                float t;
                t = m[i * 4 + j]; m[i * 4 + j] = m[piv * 4 + j]; m[piv * 4 + j] = t;
                t = tmp[i * 4 + j]; tmp[i * 4 + j] = tmp[piv * 4 + j]; tmp[piv * 4 + j] = t;
            }
        }
        {
            float d = m[i * 4 + i];
            for (j = 0; j < 4; j++) {
                m[i * 4 + j] /= d;
                tmp[i * 4 + j] /= d;
            }
        }
        for (k = 0; k < 4; k++) {
            float f;
            if (k == i) {
                continue;
            }
            f = m[k * 4 + i];
            if (f == 0.0f) {
                continue;
            }
            for (j = 0; j < 4; j++) {
                m[k * 4 + j] -= f * m[i * 4 + j];
                tmp[k * 4 + j] -= f * tmp[i * 4 + j];
            }
        }
    }
    memcpy(m, tmp, sizeof(tmp));
}

/*
 * A Transformable keeps its transform as four separate pieces, which is the
 * model the JSR describes: a translation T, a rotation R, a scale S and the
 * matrix M that setTransform() drops in.  They compose as T * R * S * M, so a
 * translation added after a rotation still moves the object along its
 * parent's axes instead of its own.
 *
 * Keeping only the product - which is what this used to do - cannot express
 * that.  毁灭战士3_10598 puts each door leaf back at eye height every frame
 * with setTranslation(x, 0, 4.8) followed by translate(0, 2.7, 0); through the
 * product the 2.7 was turned by the leaf's own -90 degree rotation, which put
 * the leaf on the floor beside its frame instead of in it.  The arrays below
 * are allocated lazily, identity by default, exactly as _nj_m was.
 */
static float *xable_part(nj_vm *vm, nj_ref obj, const char *name)
{
    return mat_of(vm, obj, NJ_C_XABLE, name);
}

/* Rebuild the composite matrix the renderer reads: T * R * S * M. */
static void xable_recompose(nj_vm *vm, nj_ref self)
{
    float *t = xable_part(vm, self, "_nj_t");
    float *r = xable_part(vm, self, "_nj_r");
    float *s = xable_part(vm, self, "_nj_s");
    float *x = xable_part(vm, self, "_nj_x");
    float *c = xable_part(vm, self, "_nj_m");
    float tmp[NJ_MF];

    if (!t || !r || !s || !x || !c) {
        return;
    }
    mat_mul(r, s, tmp);      /* R * S */
    mat_mul(tmp, x, tmp);    /* R * S * M */
    mat_mul(t, tmp, c);      /* T * R * S * M */
}

static void mat_set_translation(float *m, float x, float y, float z)
{
    mat_identity(m);
    m[3] = x; m[7] = y; m[11] = z;
}

static void mat_set_scale(float *m, float x, float y, float z)
{
    mat_identity(m);
    m[0] = x; m[5] = y; m[10] = z;
}

/*
 * Give a node the placement its file carried: the loader decodes the record's
 * translation, rotation and scale into the three components, leaves the matrix
 * slot at the identity, and composes.  This is what Loader.applyToTransformable
 * does for a component transform in the reference implementation.
 */
static void xable_set_file_xform(nj_vm *vm, nj_ref obj, const nj_u1 *data)
{
    float t[NJ_MF], r[NJ_MF], s[NJ_MF];
    float *pt = xable_part(vm, obj, "_nj_t");
    float *pr = xable_part(vm, obj, "_nj_r");
    float *ps = xable_part(vm, obj, "_nj_s");
    float *px = xable_part(vm, obj, "_nj_x");

    if (!pt || !pr || !ps || !px) {
        return;
    }
    m3g_node_components(data, t, r, s);
    memcpy(pt, t, sizeof(t));
    memcpy(pr, r, sizeof(r));
    memcpy(ps, s, sizeof(s));
    mat_identity(px);
    xable_recompose(vm, obj);
}

/* ------------------------------------------------------------------ */
/* Transform                                                           */
/* ------------------------------------------------------------------ */
NJFN(m3g_xf_init)
{
    nj_rput(vm, NJ_THIS(args), nj_field_lookup(vm, NJ_C_XFORM, "_nj_m", "[F", 0),
            mat_new(vm));
    return NJ_OK;
}

NJFN(m3g_xf_setIdentity)
{
    float *m = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    if (m) {
        mat_identity(m);
    }
    return NJ_OK;
}

NJFN(m3g_xf_set_xf)
{
    float *d = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    float *s = mat_of(vm, NJ_ARG_REF(args, 0), NJ_C_XFORM, "_nj_m");
    if (d && s) {
        memcpy(d, s, sizeof(float) * NJ_MF);
    }
    return NJ_OK;
}

NJFN(m3g_xf_set_arr)
{
    nj_ref arr = NJ_ARG_REF(args, 0);
    float *d = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");

    if (!arr || arr->length < NJ_MF) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "a Transform is set from a float[16]");
    }
    if (d) {
        memcpy(d, arr->u.bytes, sizeof(float) * NJ_MF);
    }
    return NJ_OK;
}

NJFN(m3g_xf_postMultiply)
{
    float *d = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    float *o = mat_of(vm, NJ_ARG_REF(args, 0), NJ_C_XFORM, "_nj_m");
    if (d && o) {
        mat_mul(d, o, d);
    }
    return NJ_OK;
}

NJFN(m3g_xf_postTranslate)
{
    float *d = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    if (d) {
        mat_translate(d, NJ_ARG_FLOAT(args, 0), NJ_ARG_FLOAT(args, 1),
                      NJ_ARG_FLOAT(args, 2));
    }
    return NJ_OK;
}

NJFN(m3g_xf_postScale)
{
    float *d = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    if (d) {
        mat_scale(d, NJ_ARG_FLOAT(args, 0), NJ_ARG_FLOAT(args, 1),
                  NJ_ARG_FLOAT(args, 2));
    }
    return NJ_OK;
}

NJFN(m3g_xf_postRotate)
{
    float *d = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    if (d) {
        mat_rotate(d, NJ_ARG_FLOAT(args, 0), NJ_ARG_FLOAT(args, 1),
                   NJ_ARG_FLOAT(args, 2), NJ_ARG_FLOAT(args, 3));
    }
    return NJ_OK;
}

/*
 * get(float[]) / set(float[]): the matrix in and out as a 16-element array.
 * Neither is in the first pass of this module and 生化危机3D walks straight
 * into get(), so it is here; set() is its mirror and costs nothing.
 */
NJFN(m3g_xf_get)
{
    nj_ref self = NJ_THIS(args);
    nj_ref out = NJ_ARG_REF(args, 0);
    nj_ref m = nj_rget(vm, self, nj_field_lookup(vm, NJ_C_XFORM, "_nj_m", "[F", 0));

    if (!out || out->length < 16) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "the array must hold at least sixteen elements");
    }
    if (m) {
        memcpy(nj_array_data(out), nj_array_data(m), 16u * sizeof(float));
    }
    return NJ_OK;
}

/* Transform.set(float[]) is m3g_xf_set_arr above.  A second function with the
   same job lived here and was never registered, so it compiled to nothing and
   warned (-Wunused-function); the registered one is the one with the check. */

NJFN(m3g_xf_invert)
{
    float *d = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    if (d) {
        mat_invert(d);
    }
    return NJ_OK;
}

/*
 * transform(float[]): v' = M v, the same column-vector convention as
 * Transformable, postTranslate and mat_mul use.  The JSR's wording for this
 * one method reads both ways - some implementations multiply the vector from
 * the left, which is the transpose - and with no reference device here the
 * choice is made for consistency: a title that places a point with
 * transform() gets the answer its own setTranslation/postTranslate imply.  If
 * a title ever needs the transpose it will show up as a mirrored rotation,
 * which is visible, rather than as a silent wrong number.
 */
NJFN(m3g_xf_transform)
{
    nj_ref v = NJ_ARG_REF(args, 0);
    float *m = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    float in[4], out[4];
    int i, j;

    if (!v || v->length < 4) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "transform() fills a float[4]");
    }
    if (!m) {
        return NJ_OK;
    }
    in[0] = ((float *)v->u.bytes)[0];
    in[1] = ((float *)v->u.bytes)[1];
    in[2] = ((float *)v->u.bytes)[2];
    in[3] = ((float *)v->u.bytes)[3];
    for (i = 0; i < 4; i++) {
        float sum = 0.0f;
        for (j = 0; j < 4; j++) {
            sum += m[i * 4 + j] * in[j];
        }
        out[i] = sum;
    }
    for (i = 0; i < 4; i++) {
        ((float *)v->u.bytes)[i] = out[i];
    }
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* The scene graph                                                     */
/* ------------------------------------------------------------------ */
NJFN(m3g_userID_get)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_O3D, "_nj_userID", "I", 0));
    return NJ_OK;
}

NJFN(m3g_userID_set)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_O3D, "_nj_userID", "I", 0),
            NJ_ARG_INT(args, 0));
    return NJ_OK;
}

/*
 * Object3D.find(userID) searches this object and its children, depth first,
 * which is what graphs of titles rely on to fetch a node they made earlier.
 */
static nj_ref find_by_id(nj_vm *vm, nj_ref obj, nj_s4 id, int depth)
{
    nj_field *kids_f;
    nj_ref kids;

    if (!obj || !nj_heap_owns(vm, obj) || depth > 64) {
        return 0;
    }
    if (nj_iget(vm, obj, nj_field_lookup(vm, NJ_C_O3D, "_nj_userID", "I", 0)) == id) {
        return obj;
    }
    if (!nj_class_is_subclass_of(obj->cls, nj_class_lookup(vm, NJ_C_GROUP))) {
        return 0;
    }
    kids_f = nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids", "L" NJ_C_VECTOR ";", 0);
    kids = nj_rget(vm, obj, kids_f);
    if (kids) {
        nj_value a[5];
        nj_value n;
        nj_s4 count, i;

        if (nj_call(vm, kids, NJ_C_VECTOR, "size", "()I", NULL, &n) != NJ_OK) {
            return 0;
        }
        count = n.i;
        for (i = 0; i < count; i++) {
            nj_ref child;
            nj_ref got = 0;

            a[0].i = i;
            if (nj_call(vm, kids, NJ_C_VECTOR, "elementAt",
                        "(I)Ljava/lang/Object;", a, &n) != NJ_OK) {
                return 0;
            }
            child = n.r;
            got = find_by_id(vm, child, id, depth + 1);
            if (got) {
                return got;
            }
        }
    }
    return 0;
}

/*
 * The userID lookup the title actually asked for.
 *
 * Object3D.find() is defined over an object and its descendants, and that is
 * what find_by_id() does; a World, though, stands for a whole file, and the
 * title's idea of what is in that file comes from the file itself.  When our
 * reading of the references did not link the object the title is looking for,
 * the answer that keeps the title running is the file's own table.
 */
static nj_ref find_in_table(nj_vm *vm, nj_ref world, nj_s4 id)
{
    nj_class *wc;
    nj_field *uf;
    nj_ref all;
    nj_u4 n, i;

    /* Object3D.find() is inherited by every node type, but the file-wide
     * object table lives only on World.  Reading its slot out of a Mesh or a
     * Group used to fetch whatever happened to sit at that offset, and a title
     * that calls find() on a node (rather than on the World) crashed the VM
     * inside nj_array_length(). */
    if (!vm || !world || !world->cls) {
        return 0;
    }
    wc = nj_class_lookup(vm, NJ_C_WORLD);
    if (!wc || !nj_class_is_subclass_of(world->cls, wc)) {
        return 0;
    }
    uf = nj_field_lookup(vm, NJ_C_O3D, "_nj_userID", "I", 0);
    all = nj_rget(vm, world, nj_field_lookup(vm, NJ_C_WORLD, "_nj_all",
                                             "[L" NJ_C_O3D ";", 0));
    if (!all || !uf) {
        return 0;
    }
    n = nj_array_length(all);
    for (i = 0u; i < n; i++) {
        nj_ref o = nj_array_get_ref(all, i);
        if (o && nj_iget(vm, o, uf) == id) {
            return o;
        }
    }
    return 0;
}

NJFN(m3g_find)
{
    nj_ref got = find_by_id(vm, NJ_THIS(args), NJ_ARG_INT(args, 0), 0);
    if (!got) {
        got = find_in_table(vm, NJ_THIS(args), NJ_ARG_INT(args, 0));
    }
    ret->r = got;
    return NJ_OK;
}

/*
 * The node in `dst_root` that sits at the same place in the tree as
 * `src_node` sits in `src_root`.  This is the rule JSR 184 gives for
 * SkinnedMesh.duplicate(): the copy gets its own skeleton, and every bone
 * record is remapped by walking the same child indices down the copied tree.
 * Returns 0 when the bone is not in the source skeleton (nothing to map to) or
 * when either tree does not have the expected Group at that position.
 */
static nj_ref m3g_matching_node(nj_vm *vm, nj_ref src_root, nj_ref src_node,
                                nj_ref dst_root)
{
    nj_s4 idx[64];
    int depth = 0;
    nj_ref n = src_node;
    nj_field *parent_field;
    nj_field *skel_field;

    if (src_node == src_root) {
        return dst_root;
    }
    parent_field = nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                   "L" NJ_C_NODE ";", 0);
    skel_field = nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                 "L" NJ_C_VECTOR ";", 0);
    if (!parent_field || !skel_field) {
        return 0;
    }
    while (n && n != src_root && depth < 64) {
        nj_ref parent = nj_rget(vm, n, parent_field);
        nj_ref kids;
        nj_value cnt;
        nj_s4 found = -1, i;

        if (!parent) {
            return 0;
        }
        kids = nj_rget(vm, parent, skel_field);
        if (!kids) {
            return 0;
        }
        if (nj_call(vm, kids, NJ_C_VECTOR, "size", "()I", NULL, &cnt) != NJ_OK ||
            cnt.i > 65536) {
            (void)nj_take_exception(vm);
            return 0;
        }
        for (i = 0; i < cnt.i; i++) {
            nj_value a[1], item;

            a[0].i = i;
            if (nj_call(vm, kids, NJ_C_VECTOR, "elementAt",
                        "(I)Ljava/lang/Object;", a, &item) == NJ_OK &&
                item.r == n) {
                found = i;
                break;
            }
        }
        if (found < 0) {
            return 0;
        }
        idx[depth++] = found;
        n = parent;
    }
    if (n != src_root) {
        return 0;
    }
    n = dst_root;
    while (depth > 0) {
        nj_value a[1], e;

        --depth;
        a[0].i = idx[depth];
        if (nj_call(vm, n, NJ_C_GROUP, "getChild", "(I)L" NJ_C_NODE ";",
                    a, &e) != NJ_OK || !e.r) {
            (void)nj_take_exception(vm);
            return 0;
        }
        n = e.r;
    }
    return n;
}

/* Duplicate instance state, retaining referenced M3G resources while giving
 * internal arrays and slot vectors their own storage.  Node copies are detached
 * from the source parent; a Group's descendants are duplicated below. */
static nj_ref m3g_copy_object(nj_vm *vm, nj_ref self, unsigned depth)
{
    nj_ref copy;
    nj_class *cls;
    if (!self || !self->cls || depth > 64u) { return 0; }
    copy = nj_root(vm, nj_object_new(vm, self->cls->name));
    if (!copy) { return 0; }
    memcpy((nj_u1 *)copy + sizeof(nj_object),
           (const nj_u1 *)self + sizeof(nj_object),
           self->cls->instance_size - sizeof(nj_object));
    for (cls = self->cls; cls; cls = cls->super) {
        nj_u2 i;
        for (i = 0; i < cls->field_count; i++) {
            nj_field *f = &cls->fields[i];
            nj_ref src, dst;
            if (f->flags & NJ_ACC_STATIC) { continue; }
            if (strcmp(f->name, "_nj_parent") == 0) {
                nj_rput(vm, copy, f, 0);
            } else if (f->desc[0] == '[') {
                src = nj_rget(vm, self, f);
                if (!src) { continue; }
                dst = nj_array_new(vm, f->desc + 1, nj_array_length(src));
                if (!dst) { return 0; }
                memcpy(nj_array_data(dst), nj_array_data(src),
                       src->size - (nj_size)((nj_u1 *)src->u.bytes - (nj_u1 *)src));
                nj_rput(vm, copy, f, dst);
            } else if (strcmp(f->desc, "L" NJ_C_VECTOR ";") == 0) {
                nj_value count, a[2], item;
                nj_s4 k;
                src = nj_rget(vm, self, f);
                if (!src) { continue; }
                dst = nj_root(vm, nj_object_new(vm, NJ_C_VECTOR));
                if (!dst || nj_call(vm, dst, NJ_C_VECTOR, "<init>", "()V", NULL, NULL) != NJ_OK) { return 0; }
                nj_rput(vm, copy, f, dst);
                if (nj_call(vm, src, NJ_C_VECTOR, "size", "()I", NULL, &count) != NJ_OK) { return 0; }
                for (k = 0; k < count.i; k++) {
                    a[0].i = k;
                    if (nj_call(vm, src, NJ_C_VECTOR, "elementAt", "(I)Ljava/lang/Object;", a, &item) != NJ_OK) { return 0; }
                    if (strcmp(f->name, "_nj_kids") == 0 && item.r) {
                        nj_field *parent;
                        item.r = m3g_copy_object(vm, item.r, depth + 1u);
                        if (!item.r) { return 0; }
                        parent = nj_field_lookup(vm, NJ_C_NODE, "_nj_parent", "L" NJ_C_NODE ";", 0);
                        nj_rput(vm, item.r, parent, copy);
                    }
                    a[0].r = item.r;
                    if (nj_call(vm, dst, NJ_C_VECTOR, "addElement", "(Ljava/lang/Object;)V", a, NULL) != NJ_OK) { return 0; }
                }
            }
        }
    }
    /*
     * SkinnedMesh is the one class where "references are shared" is not the
     * whole rule: JSR 184 makes duplicate() give the copy its own skeleton and
     * remap every bone record onto that copied rig, so posing the duplicate
     * does not move the original's bones (and vice versa).  Everything else
     * (vertex buffer, index buffers, appearances) stays shared, as the generic
     * copy above left it.  The at-rest transforms captured by addTransform()
     * stay as they are: they are mesh-to-bone transforms and the copied
     * skeleton has the same geometry.
     */
    if (strcmp(self->cls->name, NJ_C_SKIN) == 0) {
        nj_field *skf = nj_field_lookup(vm, NJ_C_SKIN, "_nj_skeleton",
                                        "L" NJ_C_GROUP ";", 0);
        nj_ref src_skel = skf ? nj_rget(vm, self, skf) : 0;

        /* The copy must pose itself, never inherit the source's cached pose. */
        {
            nj_field *pf = nj_field_lookup(vm, NJ_C_SKIN, "_nj_pose", "[F", 0);
            nj_field *nf = nj_field_lookup(vm, NJ_C_SKIN, "_nj_pose_nv", "I", 0);

            if (pf) { nj_rput(vm, copy, pf, 0); }
            if (nf) { nj_iput(vm, copy, nf, 0); }
        }
        if (src_skel && skf) {
            nj_ref copy_skel = m3g_copy_object(vm, src_skel, depth + 1u);
            nj_field *bf, *cf;
            nj_ref sb, cb;

            if (!copy_skel) {
                return 0;
            }
            nj_rput(vm, copy, skf, copy_skel);
            nj_rput(vm, copy_skel,
                    nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                    "L" NJ_C_NODE ";", 0), copy);
            bf = nj_field_lookup(vm, NJ_C_SKIN, "_nj_bones",
                                 "[L" NJ_C_NODE ";", 0);
            cf = nj_field_lookup(vm, NJ_C_SKIN, "_nj_skin_count", "[I", 0);
            sb = bf ? nj_rget(vm, self, bf) : 0;
            cb = bf ? nj_rget(vm, copy, bf) : 0;
            if (sb && cb && nj_array_length(sb) == nj_array_length(cb)) {
                nj_u4 i, nb = nj_array_length(sb);

                for (i = 0u; i < nb; i++) {
                    nj_ref bone = nj_array_get_ref(sb, i);
                    nj_ref mapped = bone
                        ? m3g_matching_node(vm, src_skel, bone, copy_skel) : 0;

                    nj_array_set_ref(cb, i, mapped);
                    if (!mapped && cf) {
                        /* A bone outside the skeleton cannot be mapped; drop
                           its vertex range so it contributes nothing. */
                        nj_ref cc = nj_rget(vm, copy, cf);

                        if (cc && i < nj_array_length(cc)) {
                            ((nj_s4 *)nj_array_data(cc))[i] = 0;
                        }
                    }
                }
            }
        }
    }
    return copy;
}

NJFN(m3g_duplicate)
{
    nj_u4 mark = nj_root_mark(vm);
    ret->r = m3g_copy_object(vm, NJ_THIS(args), 0u);
    nj_root_release(vm, mark);
    return ret->r ? NJ_OK : nj_throw_oom(vm);
}

/*
 * Animation tracks are stored but not interpolated: animate() reports "no
 * change" rather than a wrong pose, and the three accessors agree with each
 * other because they share one Vector field.
 */
static nj_ref track_vec(nj_vm *vm, nj_ref self, int create)
{
    nj_field *f = nj_field_lookup(vm, NJ_C_O3D, "_nj_tracks",
                                  "L" NJ_C_VECTOR ";", 0);
    nj_ref v = nj_rget(vm, self, f);

    if (!v && create) {
        v = nj_object_new(vm, NJ_C_VECTOR);
        if (!v) {
            return 0;
        }
        nj_call(vm, v, NJ_C_VECTOR, "<init>", "()V", NULL, NULL);
        nj_rput(vm, self, f, v);
    }
    return v;
}

NJFN(m3g_track_add)
{
    nj_ref v = track_vec(vm, NJ_THIS(args), 1);
    nj_value a[5], n;

    if (!v) {
        return nj_throw_oom(vm);
    }
    a[0].r = NJ_ARG_REF(args, 0);
    if (nj_call(vm, v, NJ_C_VECTOR, "addElement", "(Ljava/lang/Object;)V",
                a, &n) != NJ_OK) {
        return NJ_ERR;
    }
    return NJ_OK;
}

NJFN(m3g_track_count)
{
    nj_ref v = track_vec(vm, NJ_THIS(args), 0);
    nj_value n;

    if (!v) {
        ret->i = 0;
        return NJ_OK;
    }
    if (nj_call(vm, v, NJ_C_VECTOR, "size", "()I", NULL, &n) != NJ_OK) {
        return NJ_ERR;
    }
    ret->i = n.i;
    return NJ_OK;
}

NJFN(m3g_track_get)
{
    nj_ref v = track_vec(vm, NJ_THIS(args), 0);
    nj_value a[5], n;

    if (!v) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException", "no animation tracks");
    }
    a[0].i = NJ_ARG_INT(args, 0);
    if (nj_call(vm, v, NJ_C_VECTOR, "elementAt", "(I)Ljava/lang/Object;",
                a, &n) != NJ_OK) {
        return NJ_ERR;
    }
    ret->r = n.r;
    return NJ_OK;
}

/* ---- orientation --------------------------------------------------- */
/*
 * setOrientation(angle, ax, ay, az) replaces the rotation.  The JSR keeps the
 * rotation in a component of its own, so the translation and the scale are
 * untouched - no basis has to be rebuilt or read back out.
 */
NJFN(m3g_xable_setOrientation)
{
    nj_ref self = NJ_THIS(args);
    float *r = xable_part(vm, self, "_nj_r");

    if (!r) {
        return NJ_OK;
    }
    mat_identity(r);
    mat_rotate(r, NJ_ARG_FLOAT(args, 0), NJ_ARG_FLOAT(args, 1),
               NJ_ARG_FLOAT(args, 2), NJ_ARG_FLOAT(args, 3));
    xable_recompose(vm, self);
    return NJ_OK;
}

NJFN(m3g_xable_getOrientation)
{
    nj_ref out = NJ_ARG_REF(args, 0);
    float *r = xable_part(vm, NJ_THIS(args), "_nj_r");
    float qw, qx, qy, qz, tr;

    if (!out || out->length < 4) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "getOrientation fills a float[4]");
    }
    if (!r) {
        ((float *)out->u.bytes)[0] = 0.0f;
        ((float *)out->u.bytes)[1] = 0.0f;
        ((float *)out->u.bytes)[2] = 0.0f;
        ((float *)out->u.bytes)[3] = 1.0f;
        return NJ_OK;
    }
    {
        float b00 = r[0], b01 = r[1], b02 = r[2];
        float b10 = r[4], b11 = r[5], b12 = r[6];
        float b20 = r[8], b21 = r[9], b22 = r[10];

        tr = b00 + b11 + b22;
        if (tr > 0.0f) {
            float s2 = sqrtf(tr + 1.0f) * 2.0f;
            qw = 0.25f * s2;
            qx = (b21 - b12) / s2;
            qy = (b02 - b20) / s2;
            qz = (b10 - b01) / s2;
        } else if (b00 > b11 && b00 > b22) {
            float s2 = sqrtf(1.0f + b00 - b11 - b22) * 2.0f;
            qw = (b21 - b12) / s2;
            qx = 0.25f * s2;
            qy = (b01 + b10) / s2;
            qz = (b02 + b20) / s2;
        } else if (b11 > b22) {
            float s2 = sqrtf(1.0f + b11 - b00 - b22) * 2.0f;
            qw = (b02 - b20) / s2;
            qx = (b01 + b10) / s2;
            qy = 0.25f * s2;
            qz = (b12 + b21) / s2;
        } else {
            float s2 = sqrtf(1.0f + b22 - b00 - b11) * 2.0f;
            qw = (b10 - b01) / s2;
            qx = (b02 + b20) / s2;
            qy = (b12 + b21) / s2;
            qz = 0.25f * s2;
        }
    }
    /* The JSR writes angle first, then the axis - the opposite of the
     * constructor argument order, and a classic source of silent mirrors. */
    if (qw < 0.0f) { qw = -qw; qx = -qx; qy = -qy; qz = -qz; }
    {
        float len = sqrtf(qx * qx + qy * qy + qz * qz);
        float ang = 2.0f * atan2f(len, qw) * 180.0f / 3.14159265358979f;
        ((float *)out->u.bytes)[0] = ang;
        if (len > 0.0f) {
            ((float *)out->u.bytes)[1] = qx / len;
            ((float *)out->u.bytes)[2] = qy / len;
            ((float *)out->u.bytes)[3] = qz / len;
        } else {
            ((float *)out->u.bytes)[1] = 0.0f;
            ((float *)out->u.bytes)[2] = 1.0f;
            ((float *)out->u.bytes)[3] = 0.0f;
        }
    }
    return NJ_OK;
}

/* ---- animation ----------------------------------------------------- */
static int m3g_is_a(nj_vm *vm, nj_ref o, const char *cls);

/*
 * animate(time) is the one JSR-184 call that turns a file's animation data
 * into a pose.  The interpolation itself already lives in
 * KeyframeSequence.getSample(), which interpolates between keyframes, honours
 * the valid range and wraps a looping sequence, so the engine here only does
 * what the JSR layers above the sequence: map world time through the
 * AnimationController, weight the tracks that share a property, and write the
 * blend into the same T/R/S component transforms the setTranslation() family
 * uses.
 *
 * The rig animrig_car.m3g carries in NFS: Hot Pursuit is eleven triples of
 * (sequence, controller, track); its 27-node car models animate the
 * suspension and wheel-spin nodes, whose sequences hold translation,
 * orientation and scale keys.  Those three properties plus ALPHA, VISIBILITY
 * and COLOR are what this implements - an unanimated property keeps the value
 * the game set, which is better than a guess.  COLOR is a three-component
 * red/green/blue in 0..1 (JSR 184 AnimationTrack.COLOR) and the corpus uses
 * exactly one of them: a Background in 蓝牙真3D格斗's sadan.m3g.
 */
static nj_s4 m3g_anim_sample(nj_vm *vm, nj_ref seq, float t, nj_ref scratch)
{
    nj_value a[2], r;

    a[0].f = t;
    a[1].r = scratch;
    if (nj_call(vm, seq, NJ_C_KFS, "getSample", "(F[F)I", a, &r) != NJ_OK) {
        /* One malformed sequence must not cost the game the frame, and must
           not leave the exception pending for whatever runs next. */
        (void)nj_take_exception(vm);
        return 0x7FFFFFFF;
    }
    return r.i;
}

/*
 * World time to sequence time through one controller.  The JSR keeps the
 * mapping as a reference point (the sequence position at a reference world
 * time) plus a speed, so that setSpeed() can be called mid-animation without
 * moving the current pose; AnimationController's natives store exactly those
 * numbers.  Returns 0 when the controller is outside its active interval -
 * *validity then says how long until it opens (or never).
 */
static int m3g_anim_ctl_time(nj_vm *vm, nj_ref ctl, nj_s4 time,
                             float *seq_time, float *weight,
                             nj_s4 *validity)
{
    nj_s4 first = nj_iget(vm, ctl, m3g_fof(vm, NJ_C_ACTL, "_nj_ai0", "I"));
    nj_s4 last  = nj_iget(vm, ctl, m3g_fof(vm, NJ_C_ACTL, "_nj_ai1", "I"));
    float speed = bits2f(nj_iget(vm, ctl, m3g_fof(vm, NJ_C_ACTL, "_nj_speed", "F")));
    float pos   = bits2f(nj_iget(vm, ctl, m3g_fof(vm, NJ_C_ACTL, "_nj_pos", "F")));
    float refw  = (float)nj_iget(vm, ctl, m3g_fof(vm, NJ_C_ACTL, "_nj_refw", "I"));

    *weight = bits2f(nj_iget(vm, ctl, m3g_fof(vm, NJ_C_ACTL, "_nj_weight", "F")));
    if (!(first == last || (time >= first && time < last))) {
        *validity = (time < first) ? (first - time) : 0x7FFFFFFF;
        return 0;
    }
    *seq_time = pos + speed * ((float)time - refw);
    *validity = (first == last) ? 0x7FFFFFFF : (last - time);
    return 1;
}

/*
 * One track's contribution: the sampled values and their weight, plus the
 * shortest "next event" hint this track is willing to promise.  A controller
 * that is inactive contributes nothing - its sequence must not be sampled,
 * because the JSR says it is not running at this time.
 */
static int m3g_anim_track(nj_vm *vm, nj_ref track, nj_s4 time,
                          float *vals, float *w, nj_s4 *validity,
                          nj_ref scratch)
{
    nj_ref seq = nj_rget(vm, track, m3g_fof(vm, NJ_C_ATRACK,
                                            "_nj_kfs", "L" NJ_C_KFS ";"));
    nj_ref ctl = nj_rget(vm, track, m3g_fof(vm, NJ_C_ATRACK,
                                            "_nj_ctl", "L" NJ_C_ACTL ";"));
    float *sd = (float *)nj_array_data(scratch);
    nj_s4 ncomp, sample_validity, ctl_validity = 0x7FFFFFFF;
    float seq_t = (float)time;

    if (!seq || !sd) {
        return 0;
    }
    ncomp = nj_iget(vm, seq, m3g_fof(vm, NJ_C_KFS, "_nj_ncomp", "I"));
    if (ncomp < 1 || ncomp > 4) {
        return 0;
    }
    sd[0] = 0.0f; sd[1] = 0.0f; sd[2] = 0.0f; sd[3] = 0.0f;
    *w = 1.0f;
    if (ctl) {
        float speed;

        if (!m3g_anim_ctl_time(vm, ctl, time, &seq_t, w, &ctl_validity)) {
            if (ctl_validity < *validity) {
                *validity = ctl_validity;
            }
            return 0;
        }
        if (!(*w > 0.0f)) {
            return 0;               /* a zero weight contributes nothing */
        }
        speed = bits2f(nj_iget(vm, ctl, m3g_fof(vm, NJ_C_ACTL, "_nj_speed", "F")));
        sample_validity = m3g_anim_sample(vm, seq, seq_t, scratch);
        if (speed != 0.0f && sample_validity < 0x7FFFFFFF) {
            /* The sequence runs on sequence time; the caller's clock runs at
               `speed` times the sequence's. */
            float as = fabsf(speed);
            nj_s4 world = (nj_s4)((float)sample_validity / as + 0.5f);

            if (world < 1) {
                world = 1;
            }
            if (world < ctl_validity) {
                ctl_validity = world;
            }
        }
    } else {
        sample_validity = m3g_anim_sample(vm, seq, seq_t, scratch);
    }
    if (ctl_validity < *validity) {
        *validity = ctl_validity;
    }
    if (sample_validity > 0 && sample_validity < *validity) {
        *validity = sample_validity;
    }
    vals[0] = sd[0]; vals[1] = sd[1]; vals[2] = sd[2]; vals[3] = sd[3];
    return 1;
}

/* Apply one blended value to the node's component transform. */
static int m3g_anim_apply(nj_vm *vm, nj_ref self, nj_s4 prop, const float *v)
{
    if (prop == 275) {                                    /* TRANSLATION */
        float *t = xable_part(vm, self, "_nj_t");

        if (!t) {
            return 0;
        }
        mat_set_translation(t, v[0], v[1], v[2]);
        return 1;
    }
    if (prop == 268) {                                    /* ORIENTATION */
        float *r = xable_part(vm, self, "_nj_r");
        float x = v[0], y = v[1], z = v[2], w = v[3];
        float n;

        if (!r) {
            return 0;
        }
        n = sqrtf(x * x + y * y + z * z + w * w);
        if (!(n > 0.0f)) {
            return 0;             /* a zero quaternion rotates nothing */
        }
        x /= n; y /= n; z /= n; w /= n;
        /* The same row-major convention postRotateQuat() writes. */
        mat_identity(r);
        r[0] = 1.0f - 2.0f * (y * y + z * z);
        r[1] = 2.0f * (x * y - z * w);
        r[2] = 2.0f * (x * z + y * w);
        r[4] = 2.0f * (x * y + z * w);
        r[5] = 1.0f - 2.0f * (x * x + z * z);
        r[6] = 2.0f * (y * z - x * w);
        r[8] = 2.0f * (x * z - y * w);
        r[9] = 2.0f * (y * z + x * w);
        r[10] = 1.0f - 2.0f * (x * x + y * y);
        return 1;
    }
    if (prop == 270) {                                    /* SCALE */
        float *sc = xable_part(vm, self, "_nj_s");

        if (!sc) {
            return 0;
        }
        mat_set_scale(sc, v[0], v[1], v[2]);
        return 1;
    }
    if (prop == 256) {                                    /* ALPHA */
        /* Node alpha is a plain scalar field; the sprite path reads it one
           ancestor at a time (a mesh's alpha only shows through blending). */
        nj_field *af = m3g_fof(vm, NJ_C_NODE, "_nj_alpha", "F");

        if (!af) {
            return 0;
        }
        nj_iput(vm, self, af,
                f2bits(v[0] < 0.0f ? 0.0f : (v[0] > 1.0f ? 1.0f : v[0])));
        nj_iput(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_alphaSet", "Z"), 1);
        return 1;
    }
    if (prop == 276) {                                    /* VISIBILITY */
        int on = v[0] >= 0.5f ? 1 : 0;

        nj_iput(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_render", "Z"), on);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_hidden", "Z"),
                on ? 0 : 1);
        return 1;
    }
    if (prop == 258) {                                    /* COLOR */
        /*
         * AnimationTrack.COLOR: three components in 0..1, scaled to the eight
         * bits a colour is packed in.  Only Background, Fog and Light define
         * a colour a track may animate; the alpha byte is not part of this
         * property (a Background animates it with ALPHA) and is preserved.
         * The renderer reads the same fields the setColor() natives write:
         * Background's clear colour, Light's colour in jr_lit() and Fog's
         * (fog is decoded but no corpus object uses it).
         */
        const char *cls = m3g_is_a(vm, self, NJ_C_BG) ? NJ_C_BG
                        : m3g_is_a(vm, self, NJ_C_LIGHT) ? NJ_C_LIGHT
                        : m3g_is_a(vm, self, NJ_C_FOG) ? NJ_C_FOG : NULL;
        nj_u4 rgb;

        if (!cls) {
            return 0;
        }
        rgb = ((nj_u4)(v[0] < 0.0f ? 0 : (v[0] > 1.0f ? 255 : (nj_s4)(v[0] * 255.0f + 0.5f))) << 16) |
              ((nj_u4)(v[1] < 0.0f ? 0 : (v[1] > 1.0f ? 255 : (nj_s4)(v[1] * 255.0f + 0.5f))) << 8) |
               (nj_u4)(v[2] < 0.0f ? 0 : (v[2] > 1.0f ? 255 : (nj_s4)(v[2] * 255.0f + 0.5f)));
        {
            nj_s4 cur = nj_iget(vm, self,
                                m3g_fof(vm, cls, "_nj_color", "I"));

            nj_iput(vm, self, m3g_fof(vm, cls, "_nj_color", "I"),
                    (nj_s4)(((nj_u4)cur & 0xFF000000u) | rgb));
        }
        return 1;
    }
    return 0;
}

/*
 * Animate one object and, because the JSR animates a node's children too,
 * everything below it.  Children are animated first so that a group's own
 * track wins over its children's, which is the order the specification
 * describes and the reason a car's suspension group can override the wheel
 * motion it contains.
 */
static nj_s4 m3g_animate_object(nj_vm *vm, nj_ref self, nj_s4 time,
                                nj_ref scratch, unsigned depth)
{
    nj_s4 validity = 0x7FFFFFFF;
    nj_ref tracks;
    int composed = 0;

    /*
     * A file can name a child list that closes a loop: the loader links a
     * Group's children from raw references and, unlike Group.addChild(), has
     * no ancestor test to refuse an edge that would make the graph cyclic.
     * The render walks stop at depth 32 for exactly this reason.  animate()
     * walks the same graph and used to recurse without a bound, so a crafted
     * or damaged .m3g killed the runtime with a stack overflow the first time
     * a title animated its scene.
     */
    if (depth > 32u) {
        return validity;
    }

    if (m3g_is_a(vm, self, NJ_C_GROUP)) {
        nj_ref kids = nj_rget(vm, self, m3g_fof(vm, NJ_C_GROUP,
                                                "_nj_kids", "L" NJ_C_VECTOR ";"));
        nj_value n;

        if (kids) {
            if (nj_call(vm, kids, NJ_C_VECTOR, "size", "()I", NULL, &n) != NJ_OK) {
                (void)nj_take_exception(vm);
                n.i = 0;
            }
            for (; n.i > 0; n.i--) {
                nj_value a[5], e;

                a[0].i = n.i - 1;
                if (nj_call(vm, kids, NJ_C_VECTOR, "elementAt",
                            "(I)Ljava/lang/Object;", a, &e) == NJ_OK && e.r) {
                    nj_s4 v = m3g_animate_object(vm, e.r, time, scratch,
                                                depth + 1u);
                    if (v < validity) {
                        validity = v;
                    }
                }
            }
        }
    }

    tracks = nj_rget(vm, self, m3g_fof(vm, NJ_C_O3D, "_nj_tracks",
                                       "L" NJ_C_VECTOR ";"));
    if (tracks) {
        nj_value n;
        nj_s4 i = 0;

        if (nj_call(vm, tracks, NJ_C_VECTOR, "size", "()I", NULL, &n) != NJ_OK) {
            (void)nj_take_exception(vm);
            n.i = 0;
        }
        while (i < n.i) {
            nj_value a[5], e;
            nj_ref track;
            nj_s4 prop, j;
            float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            float wsum = 0.0f;

            a[0].i = i;
            if (nj_call(vm, tracks, NJ_C_VECTOR, "elementAt",
                        "(I)Ljava/lang/Object;", a, &e) != NJ_OK || !e.r) {
                (void)nj_take_exception(vm);
                i++;
                continue;
            }
            track = e.r;
            prop = nj_iget(vm, track, m3g_fof(vm, NJ_C_ATRACK, "_nj_prop", "I"));
            for (j = i; j < n.i; j++) {
                nj_value aj[5], ej;
                nj_ref tj;
                float vals[4], w = 0.0f;

                aj[0].i = j;
                if (nj_call(vm, tracks, NJ_C_VECTOR, "elementAt",
                            "(I)Ljava/lang/Object;", aj, &ej) != NJ_OK || !ej.r) {
                    (void)nj_take_exception(vm);
                    break;
                }
                tj = ej.r;
                if (j > i &&
                    nj_iget(vm, tj, m3g_fof(vm, NJ_C_ATRACK, "_nj_prop", "I")) != prop) {
                    break;
                }
                if (prop != 275 && prop != 268 && prop != 270 &&
                    prop != 256 && prop != 276 && prop != 258) {
                    continue;         /* a property this engine leaves alone */
                }
                if (!m3g_anim_track(vm, tj, time, vals, &w, &validity, scratch)) {
                    continue;
                }
                if (w > 0.0f) {
                    nj_u4 c;
                    for (c = 0u; c < 4u; c++) {
                        sum[c] += vals[c] * w;
                    }
                    wsum += w;
                }
            }
            if (wsum > 0.0f && (prop == 275 || prop == 268 || prop == 270 ||
                                prop == 256 || prop == 276 || prop == 258)) {
                float inv = 1.0f / wsum;
                nj_u4 c;

                for (c = 0u; c < 4u; c++) {
                    sum[c] *= inv;
                }
                if (m3g_anim_apply(vm, self, prop, sum)) {
                    /* Only the component transform needs recomposing; ALPHA,
                       VISIBILITY and COLOR write plain fields, and their
                       targets (a Background, a Light, a Fog) are not even
                       Transformables. */
                    if (prop == 275 || prop == 268 || prop == 270) {
                        composed = 1;
                    }
                }
            }
            i = (j > i) ? j : i + 1;
        }
    }
    if (composed) {
        xable_recompose(vm, self);
    }
    return validity;
}

NJFN(m3g_animate)
{
    nj_s4 time = NJ_ARG_INT(args, 0);
    nj_u4 mark = nj_root_mark(vm);
    nj_ref scratch = nj_array_new(vm, "F", 4);

    /* The JSR defines a negative time as "no animation", not as a pose. */
    if (time < 0) {
        nj_root_release(vm, mark);
        ret->i = 0;
        return NJ_OK;
    }
    if (scratch) {
        scratch = nj_root(vm, scratch);
    }
    if (!scratch) {
        nj_root_release(vm, mark);
        ret->i = 0;
        return nj_throw_oom(vm);
    }
    ret->i = m3g_animate_object(vm, NJ_THIS(args), time, scratch, 0u);
    nj_root_release(vm, mark);
    return NJ_OK;
}

/* ---- Transformable ------------------------------------------------- */
/*
 * setTransform() replaces the matrix slot M and leaves T, R and S alone: the
 * composite is T * R * S * M, so the matrix multiplies the component
 * transform from the right.  That matters to a title that sets a placement
 * once (a scale, say) and then drives the node's position with setTransform()
 * every frame - overwriting the composite would throw the scale away - and it
 * is also what makes setTransform(null) put back the placement the title
 * built with the component calls: The Run resets its track nodes this way
 * before every World render, and ignoring the null left a previous frame's
 * placement in place, so the race world stayed far outside the camera and the
 * screen showed only the background clear.
 */
NJFN(m3g_xable_setTransform)
{
    nj_ref self = NJ_THIS(args);
    nj_ref xf = NJ_ARG_REF(args, 0);
    float *x = xable_part(vm, self, "_nj_x");

    if (!x) {
        return NJ_OK;
    }
    if (!xf) {
        mat_identity(x);
    } else {
        float *s = mat_of(vm, xf, NJ_C_XFORM, "_nj_m");
        if (s) {
            memcpy(x, s, sizeof(float) * NJ_MF);
        } else {
            mat_identity(x);
        }
    }
    xable_recompose(vm, self);
    return NJ_OK;
}

NJFN(m3g_xable_getTransform)
{
    float *s = mat_of(vm, NJ_THIS(args), NJ_C_XABLE, "_nj_m");
    float *d = mat_of(vm, NJ_ARG_REF(args, 0), NJ_C_XFORM, "_nj_m");
    if (s && d) {
        memcpy(d, s, sizeof(float) * NJ_MF);
    }
    return NJ_OK;
}

/*
 * getMatrix(float[]) is the local transform as the sixteen floats the JSR
 * names, row major, the same layout Transform.get uses.  The composite is
 * reported (T * R * S * M) rather than M alone: for a node placed with the
 * component calls the two are the same matrix, and the composite is what a
 * caller restoring a saved placement wants to read back.
 */
NJFN(m3g_xable_getMatrix)
{
    nj_ref out = NJ_ARG_REF(args, 0);
    float *m = xable_part(vm, NJ_THIS(args), "_nj_m");

    if (!out || out->length < 16) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "the array must hold at least sixteen elements");
    }
    if (m) {
        memcpy(nj_array_data(out), m, 16u * sizeof(float));
    }
    return NJ_OK;
}

/*
 * setScale replaces the scale component; translation and rotation are
 * untouched, which is the JSR's reading of S in T * R * S * M.  A zero scale
 * collapses that axis, as it should.
 */
NJFN(m3g_xable_setScale)
{
    nj_ref self = NJ_THIS(args);
    float *s = xable_part(vm, self, "_nj_s");

    if (!s) {
        return NJ_OK;
    }
    mat_set_scale(s, NJ_ARG_FLOAT(args, 0), NJ_ARG_FLOAT(args, 1),
                  NJ_ARG_FLOAT(args, 2));
    xable_recompose(vm, self);
    return NJ_OK;
}

NJFN(m3g_xable_getScale)
{
    float *s = xable_part(vm, NJ_THIS(args), "_nj_s");
    nj_ref out = NJ_ARG_REF(args, 0);

    if (!out || out->length < 3) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException", "getScale fills a float[3]");
    }
    ((float *)out->u.bytes)[0] = s ? s[0] : 1.0f;
    ((float *)out->u.bytes)[1] = s ? s[5] : 1.0f;
    ((float *)out->u.bytes)[2] = s ? s[10] : 1.0f;
    return NJ_OK;
}

NJFN(m3g_xable_setTranslation)
{
    nj_ref self = NJ_THIS(args);
    float *t = xable_part(vm, self, "_nj_t");

    if (t) {
        mat_set_translation(t, NJ_ARG_FLOAT(args, 0), NJ_ARG_FLOAT(args, 1),
                            NJ_ARG_FLOAT(args, 2));
        xable_recompose(vm, self);
    }
    return NJ_OK;
}

NJFN(m3g_xable_getTranslation)
{
    float *t = xable_part(vm, NJ_THIS(args), "_nj_t");
    nj_ref out = NJ_ARG_REF(args, 0);

    if (!out || out->length < 3) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "getTranslation fills a float[3]");
    }
    ((float *)out->u.bytes)[0] = t ? t[3] : 0.0f;
    ((float *)out->u.bytes)[1] = t ? t[7] : 0.0f;
    ((float *)out->u.bytes)[2] = t ? t[11] : 0.0f;
    return NJ_OK;
}

/*
 * The moves that follow placement: translate, scale, postRotate and
 * preRotate.  Each edits the component the JSR names - T for a translation, S
 * for a scale, R for the rotations - and then recomposes T * R * S * M.
 * Multiplying the composite directly, as an earlier version did, turns a
 * world-space translation into one along the node's own axes once the node is
 * rotated: 毁灭战士3_10598 places each door leaf with setTranslation(x, 0, 4.8)
 * followed by translate(0, 2.7, 0), and the 2.7 was turned by the leaf's own
 * -90 degree rotation, leaving the leaf on the floor beside its frame.
 */
NJFN(m3g_xable_translate)
{
    nj_ref self = NJ_THIS(args);
    float *t = xable_part(vm, self, "_nj_t");

    if (t) {
        t[3] += NJ_ARG_FLOAT(args, 0);
        t[7] += NJ_ARG_FLOAT(args, 1);
        t[11] += NJ_ARG_FLOAT(args, 2);
        xable_recompose(vm, self);
    }
    return NJ_OK;
}

NJFN(m3g_xable_scale)
{
    nj_ref self = NJ_THIS(args);
    float *s = xable_part(vm, self, "_nj_s");

    if (s) {
        s[0] *= NJ_ARG_FLOAT(args, 0);
        s[5] *= NJ_ARG_FLOAT(args, 1);
        s[10] *= NJ_ARG_FLOAT(args, 2);
        xable_recompose(vm, self);
    }
    return NJ_OK;
}

NJFN(m3g_xable_postRotate)
{
    nj_ref self = NJ_THIS(args);
    float *r = xable_part(vm, self, "_nj_r");
    float r2[NJ_MF], cur[NJ_MF];

    if (r) {
        mat_identity(r2);
        mat_rotate(r2, NJ_ARG_FLOAT(args, 0), NJ_ARG_FLOAT(args, 1),
                   NJ_ARG_FLOAT(args, 2), NJ_ARG_FLOAT(args, 3));
        memcpy(cur, r, sizeof(cur));
        mat_mul(cur, r2, r);     /* R * R2 */
        xable_recompose(vm, self);
    }
    return NJ_OK;
}

/*
 * getCompositeTransform: this node's matrix with every ancestor's applied, so
 * a part can find out where it ended up.  The parent chain is walked upwards
 * and each parent multiplies from the left; the depth cap is there because a
 * parent chain that somehow became a cycle would otherwise never end, and a
 * transform that is wrong is better than a runtime that hangs.
 */
#define NJ_M3G_MAX_DEPTH 64

NJFN(m3g_xable_getCompositeTransform)
{
    float acc[NJ_MF], tmp[NJ_MF];
    nj_ref out = NJ_ARG_REF(args, 0);
    float *dst = mat_of(vm, out, NJ_C_XFORM, "_nj_m");
    nj_ref node = NJ_THIS(args);
    float *own;
    int depth = 0;

    if (!dst) {
        return NJ_OK;
    }
    own = mat_of(vm, node, NJ_C_XABLE, "_nj_m");
    if (own) {
        memcpy(acc, own, sizeof(acc));
    } else {
        mat_identity(acc);
    }
    node = nj_rget(vm, node, nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                             "L" NJ_C_NODE ";", 0));
    while (node && depth < NJ_M3G_MAX_DEPTH) {
        float *pm = mat_of(vm, node, NJ_C_XABLE, "_nj_m");
        if (pm) {
            mat_mul(pm, acc, tmp);
            memcpy(acc, tmp, sizeof(acc));
        }
        node = nj_rget(vm, node, nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                                 "L" NJ_C_NODE ";", 0));
        depth++;
    }
    memcpy(dst, acc, sizeof(float) * NJ_MF);
    return NJ_OK;
}

NJFN(m3g_node_scope_set)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_NODE, "_nj_scope", "I", 0),
            NJ_ARG_INT(args, 0));
    return NJ_OK;
}

NJFN(m3g_node_scope_get)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_NODE, "_nj_scope", "I", 0));
    return NJ_OK;
}

NJFN(m3g_node_pick_set)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_NODE, "_nj_pick", "Z", 0),
            NJ_ARG_INT(args, 0) ? 1 : 0);
    return NJ_OK;
}

NJFN(m3g_node_pick_get)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_NODE, "_nj_pick", "Z", 0));
    return NJ_OK;
}

/*
 * setAlignment(zRef, zTarget, yRef, yTarget): "point my Z axis at zRef and my
 * Y axis at yRef".  The references and the axes they stand for are kept.
 */
NJFN(m3g_node_align_set)
{
    nj_ref self = NJ_THIS(args);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_NODE, "_nj_alignZA", "I", 0),
            NJ_ARG_INT(args, 1));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_NODE, "_nj_alignYA", "I", 0),
            NJ_ARG_INT(args, 3));
    nj_rput(vm, self,
            nj_field_lookup(vm, NJ_C_NODE, "_nj_alignZ", "L" NJ_C_NODE ";", 0),
            NJ_ARG_REF(args, 0));
    nj_rput(vm, self,
            nj_field_lookup(vm, NJ_C_NODE, "_nj_alignY", "L" NJ_C_NODE ";", 0),
            NJ_ARG_REF(args, 2));
    return NJ_OK;
}

NJFN(m3g_xf_transpose)
{
    float *m = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    float t[NJ_MF];
    int r, c;

    if (!m) {
        return NJ_OK;
    }
    for (r = 0; r < 4; r++) {
        for (c = 0; c < 4; c++) {
            t[c * 4 + r] = m[r * 4 + c];
        }
    }
    memcpy(m, t, sizeof(t));
    return NJ_OK;
}

/* ---- Node ---------------------------------------------------------- */
NJFN(m3g_render_set)
{
    int on = NJ_ARG_INT(args, 0) ? 1 : 0;

    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_NODE, "_nj_render", "Z", 0), on);
    /* The scene graph walk reads this one, so that a node nobody has spoken
       about keeps rendering: see node_fields. */
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_NODE, "_nj_hidden", "Z", 0), on ? 0 : 1);
    return NJ_OK;
}

NJFN(m3g_render_get)
{
    nj_field *h = nj_field_lookup(vm, NJ_C_NODE, "_nj_hidden", "Z", 0);

    ret->i = (h && nj_iget(vm, NJ_THIS(args), h)) ? 0 : 1;
    return NJ_OK;
}

NJFN(m3g_alpha_set)
{
    /* "F", the way node_fields declares it: a lookup that asks for the wrong
     * descriptor answers NULL, and the setter then sets nothing. */
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_NODE, "_nj_alpha", "F", 0),
            f2bits(NJ_ARG_FLOAT(args, 0)));
    nj_iput(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_NODE, "_nj_alphaSet", "Z"), 1);
    return NJ_OK;
}

NJFN(m3g_parent_get)
{
    ret->r = nj_rget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_NODE, "_nj_parent", "L" NJ_C_NODE ";", 0));
    return NJ_OK;
}

/*
 * getTransformTo(other, out): the transform from this node's space into the
 * other's.  Walking both chains to the root and combining is the definition;
 * a node that is not an ancestor of the other returns false, which is what
 * the JSR says and what titles test.
 */
NJFN(m3g_getTransformTo)
{
    nj_ref target = NJ_ARG_REF(args, 0);
    float *out = mat_of(vm, NJ_ARG_REF(args, 1), NJ_C_XFORM, "_nj_m");
    nj_field *pf;
    float wa[NJ_MF], wb[NJ_MF];
    nj_ref a = NJ_THIS(args), b = target, ra = 0, rb = 0;
    int depth;

    if (!out) {
        return NJ_OK;
    }
    if (!target) {
        ret->i = 0;              /* a title that passes null gets a false */
        return NJ_OK;
    }
    pf = nj_field_lookup(vm, NJ_C_NODE, "_nj_parent", "L" NJ_C_NODE ";", 0);
    a = NJ_THIS(args);
    b = target;
    mat_identity(wa);
    for (depth = 0; a && depth < 64; depth++) {
        float *m = mat_of(vm, a, NJ_C_XABLE, "_nj_m");
        if (m) {
            float next[NJ_MF];
            /* A parent's matrix multiplies on the left: world =
               parent * ... * own, as M3G composes node transforms. */
            mat_mul(m, wa, next);
            memcpy(wa, next, sizeof(wa));
        }
        ra = a;
        a = nj_rget(vm, a, pf);
    }
    mat_identity(wb);
    for (depth = 0; b && depth < 64; depth++) {
        float *m = mat_of(vm, b, NJ_C_XABLE, "_nj_m");
        if (m) {
            float next[NJ_MF];
            mat_mul(m, wb, next);
            memcpy(wb, next, sizeof(wb));
        }
        rb = b;
        b = nj_rget(vm, b, pf);
    }
    if (!ra || ra != rb) {
        ret->i = 0;              /* separate scene graphs: no answer */
        return NJ_OK;
    }
    /*
     * This node's world matrix and the other node's world matrix give the
     * answer outright: a point goes from this node's space to the world with
     * wa, and from the world into the other node's space with the inverse of
     * wb.  Composing the two chains up to a common ancestor and inverting
     * only the target side is the same thing, and this form also covers
     * siblings and cousins, which the ancestor-only case missed - the racing
     * title asks for the transform between a wheel and the car body, and the
     * old code returned a matrix missing the body's part of the chain.
     */
    mat_invert(wb);
    mat_mul(wb, wa, out);
    ret->i = 1;
    return NJ_OK;
}

/*
 * getRootNode walks the parent links setParent keeps, so a detached node is
 * its own root and a node inside a World answers the World.
 */
NJFN(m3g_node_getRootNode)
{
    nj_field *pf = nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                   "L" NJ_C_NODE ";", 0);
    nj_ref node = NJ_THIS(args);
    nj_ref parent;
    int depth = 0;

    if (pf) {
        parent = nj_rget(vm, node, pf);
        while (parent && depth < NJ_M3G_MAX_DEPTH) {
            node = parent;
            parent = nj_rget(vm, node, pf);
            depth++;
        }
    }
    ret->r = node;
    return NJ_OK;
}

/* ---- Group --------------------------------------------------------- */
NJFN(m3g_addChild)
{
    nj_ref self = NJ_THIS(args);
    nj_ref child = NJ_ARG_REF(args, 0);
    nj_ref kids = nj_rget(vm, self, nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                                    "L" NJ_C_VECTOR ";", 0));
    nj_field *pf = nj_field_lookup(vm, NJ_C_NODE, "_nj_parent", "L" NJ_C_NODE ";", 0);
    nj_value a[5];
    nj_value n;

    if (!child) {
        NJ_THROW(vm, "java/lang/NullPointerException", "addChild(null)");
    }
    /*
     * Refuse a cycle.  Checking only "does the child already have a parent"
     * lets addChild(this) and addChild(<ancestor>) through, because both
     * nodes are still parentless when the call is made (this has no parent
     * yet; the top of an ancestor chain has none either).  A cycle makes
     * every later walk - render(World), find(), duplicate(), the light
     * collection - recurse until the stack is gone, taking the VM with it.
     * The specification asks for IllegalArgumentException here.
     */
    {
        nj_ref p = self;
        int depth = 0;

        while (p && depth++ < 4096) {
            if (p == child) {
                NJ_THROW(vm, "java/lang/IllegalArgumentException",
                         "a node cannot be its own ancestor");
            }
            p = nj_rget(vm, p, pf);
        }
    }
    if (nj_rget(vm, child, pf)) {
        NJ_THROW(vm, "java/lang/IllegalStateException",
                 "the node already has a parent");
    }
    /*
     * A child the FILE listed is already in this vector - m3g_load put it
     * there and deliberately left its parent unset - so the game calling
     * addChild() for it must adopt it and succeed, not fail and not append a
     * second copy.  A node with some other parent has already been refused
     * above, which is why this check sits after that one.
     */
    if (kids) {
        nj_value ia[5], ir;
        ia[0].r = child;
        if (nj_call(vm, kids, NJ_C_VECTOR, "indexOf", "(Ljava/lang/Object;)I",
                    ia, &ir) == NJ_OK && ir.i >= 0) {
            nj_rput(vm, child, pf, self);
            return NJ_OK;
        }
    }
    if (!kids) {
        kids = nj_object_new(vm, NJ_C_VECTOR);
        if (!kids) {
            return nj_throw_oom(vm);
        }
        nj_call(vm, kids, NJ_C_VECTOR, "<init>", "()V", NULL, NULL);
        nj_rput(vm, self, nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                          "L" NJ_C_VECTOR ";", 0), kids);
    }
    a[0].r = child;
    if (nj_call(vm, kids, NJ_C_VECTOR, "addElement",
                "(Ljava/lang/Object;)V", a, &n) != NJ_OK) {
        return NJ_ERR;
    }
    nj_rput(vm, child, pf, self);
    return NJ_OK;
}

NJFN(m3g_removeChild)
{
    nj_ref self = NJ_THIS(args);
    nj_ref child = NJ_ARG_REF(args, 0);
    nj_ref kids = nj_rget(vm, self, nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                                    "L" NJ_C_VECTOR ";", 0));
    nj_value a[5], n;

    if (!child || !kids) {
        return NJ_OK;
    }
    a[0].r = child;
    if (nj_call(vm, kids, NJ_C_VECTOR, "removeElement",
                "(Ljava/lang/Object;)Z", a, &n) != NJ_OK) {
        return NJ_ERR;
    }
    nj_rput(vm, child, nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                       "L" NJ_C_NODE ";", 0), 0);
    return NJ_OK;
}

NJFN(m3g_getChildCount)
{
    nj_ref kids = nj_rget(vm, NJ_THIS(args), nj_field_lookup(vm, NJ_C_GROUP,
                                                             "_nj_kids",
                                                             "L" NJ_C_VECTOR ";", 0));
    nj_value n;

    if (!kids) {
        ret->i = 0;
        return NJ_OK;
    }
    if (nj_call(vm, kids, NJ_C_VECTOR, "size", "()I", NULL, &n) != NJ_OK) {
        return NJ_ERR;
    }
    ret->i = n.i;
    return NJ_OK;
}

NJFN(m3g_getChild)
{
    nj_ref kids = nj_rget(vm, NJ_THIS(args), nj_field_lookup(vm, NJ_C_GROUP,
                                                             "_nj_kids",
                                                             "L" NJ_C_VECTOR ";", 0));
    nj_value a[5], n;

    if (!kids) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException", "no children");
    }
    a[0].i = NJ_ARG_INT(args, 0);
    if (nj_call(vm, kids, NJ_C_VECTOR, "elementAt",
                "(I)Ljava/lang/Object;", a, &n) != NJ_OK) {
        return NJ_ERR;
    }
    ret->r = n.r;
    return NJ_OK;
}

/* ---- World --------------------------------------------------------- */
NJFN(m3g_setActiveCamera)
{
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_WORLD, "_nj_cam", "L" NJ_C_CAMERA ";", 0),
            NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(m3g_setBackground)
{
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_WORLD, "_nj_bg", "L" NJ_C_BG ";", 0),
            NJ_ARG_REF(args, 0));
    return NJ_OK;
}

/*
 * The getters were missing, and the corpus calls them: three references to
 * World.getActiveCamera and two to World.getBackground across the collected
 * titles, all of which died with NoSuchMethodError before this - 毁灭战士3_10598
 * got as far as loading its model and then asked the World which camera it
 * should render with.
 */
NJFN(m3g_getActiveCamera)
{
    ret->r = nj_rget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_WORLD, "_nj_cam",
                                     "L" NJ_C_CAMERA ";", 0));
    return NJ_OK;
}

NJFN(m3g_getBackground)
{
    ret->r = nj_rget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_WORLD, "_nj_bg",
                                     "L" NJ_C_BG ";", 0));
    return NJ_OK;
}

/* ---- Background ---------------------------------------------------- */
NJFN(m3g_bg_setColor)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_BG, "_nj_color", "I", 0),
            NJ_ARG_INT(args, 0));
    return NJ_OK;
}

NJFN(m3g_bg_setColorClear)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_BG, "_nj_cclear", "Z", 0),
            NJ_ARG_INT(args, 0) ? 1 : 0);
    return NJ_OK;
}

NJFN(m3g_bg_setDepthClear)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_BG, "_nj_dclear", "Z", 0),
            NJ_ARG_INT(args, 0) ? 1 : 0);
    return NJ_OK;
}

NJFN(m3g_bg_isColorClear)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_BG, "_nj_cclear", "Z", 0)) ? 1 : 0;
    return NJ_OK;
}

NJFN(m3g_bg_isDepthClear)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_BG, "_nj_dclear", "Z", 0)) ? 1 : 0;
    return NJ_OK;
}

/*
 * The background is what a World draws behind the scene: a colour, and - when
 * a title wants a bitmap behind it - an image with a crop window and an image
 * mode.  毁灭战士3_10598 sets one, and the image it hands over is the sky.
 */
NJFN(m3g_bg_setImage)
{
    nj_ref self = NJ_THIS(args);
    nj_ref im = NJ_ARG_REF(args, 0);

    nj_rput(vm, self,
            nj_field_lookup(vm, NJ_C_BG, "_nj_img", "L" NJ_C_IMAGE2D ";", 0),
            im);
    /*
     * The crop rectangle is reset to the whole image (JSR 184
     * Background.setImage); it is undefined only for a null image.  Without
     * this, a title that binds an image and never calls setCrop leaves the
     * crop at 0x0 and clear(Background) skips the image entirely - Doom 3's
     * menu sky does exactly that.
     */
    if (im) {
        nj_s4 iw = (nj_s4)nj_iget(vm, im, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"));
        nj_s4 ih = (nj_s4)nj_iget(vm, im, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"));

        nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_cropX", "I"), 0);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_cropY", "I"), 0);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_cropW", "I"), iw);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_cropH", "I"), ih);
    }
    return NJ_OK;
}

NJFN(m3g_bg_getImage)
{
    ret->r = nj_rget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_BG, "_nj_img",
                                     "L" NJ_C_IMAGE2D ";", 0));
    return NJ_OK;
}

NJFN(m3g_bg_setImageMode)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_immode", "I"),
            NJ_ARG_INT(args, 0));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_immodeY", "I"),
            NJ_ARG_INT(args, 1));
    return NJ_OK;
}

NJFN(m3g_bg_getImageMode)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_BG, "_nj_immode", "I", 0));
    return NJ_OK;
}

NJFN(m3g_bg_setCrop)
{
    nj_ref self = NJ_THIS(args);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_BG, "_nj_cropX", "I", 0),
            NJ_ARG_INT(args, 0));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_BG, "_nj_cropY", "I", 0),
            NJ_ARG_INT(args, 1));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_BG, "_nj_cropW", "I", 0),
            NJ_ARG_INT(args, 2));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_BG, "_nj_cropH", "I", 0),
            NJ_ARG_INT(args, 3));
    return NJ_OK;
}

NJFN(m3g_bg_getCropX)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_BG, "_nj_cropX", "I", 0));
    return NJ_OK;
}

NJFN(m3g_bg_getCropY)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_BG, "_nj_cropY", "I", 0));
    return NJ_OK;
}

NJFN(m3g_bg_getCropW)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_BG, "_nj_cropW", "I", 0));
    return NJ_OK;
}

NJFN(m3g_bg_getCropH)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_BG, "_nj_cropH", "I", 0));
    return NJ_OK;
}

/* ---- Camera -------------------------------------------------------- */
NJFN(m3g_setPerspective)
{
    nj_ref self = NJ_THIS(args);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_persp", "Z", 0), 1);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_parallel", "Z", 0), 0);
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_generic", "[F", 0), 0);
    {
        static const char *names[4] = { "_nj_fovy", "_nj_aspect", "_nj_near", "_nj_far" };
        int i;
        for (i = 0; i < 4; i++) {
            nj_iput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, names[i], "I", 0),
                    f2bits(NJ_ARG_FLOAT(args, i)));
        }
    }
    return NJ_OK;
}

NJFN(m3g_setParallel)
{
    nj_ref self = NJ_THIS(args);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_parallel", "Z", 0), 1);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_persp", "Z", 0), 0);
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_generic", "[F", 0), 0);
    {
        static const char *names[4] = { "_nj_height", "_nj_aspect", "_nj_near", "_nj_far" };
        int i;
        for (i = 0; i < 4; i++) {
            nj_iput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, names[i], "I", 0),
                    f2bits(NJ_ARG_FLOAT(args, i)));
        }
    }
    return NJ_OK;
}

/*
 * getProjection(out) writes the projection matrix into `out` and returns 1,
 * or leaves it alone and returns 0 when the camera has neither projection -
 * the two return values the JSR defines.
 */
/*
 * setGeneric: the title hands over a projection matrix of its own.  It is kept
 * as given and used instead of the perspective or parallel formula; a camera
 * with a generic projection is neither of the other two.
 */
NJFN(m3g_cam_setGeneric)
{
    nj_ref self = NJ_THIS(args);
    float *src = mat_of(vm, NJ_ARG_REF(args, 0), NJ_C_XFORM, "_nj_m");
    nj_ref a = mat_new(vm);

    if (!src) {
        return NJ_OK;
    }
    if (!a) {
        NJ_THROW(vm, "java/lang/OutOfMemoryError", "Camera.setGeneric");
    }
    memcpy((float *)a->u.bytes, src, sizeof(float) * NJ_MF);
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_generic", "[F", 0), a);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_persp", "Z", 0), 0);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_parallel", "Z", 0), 0);
    return NJ_OK;
}

static int cam_proj_fill(nj_vm *vm, nj_ref self, float *out)
{
    float f, aspect, near, far, fov;
    int perspective = nj_iget(vm, self,
        nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_persp", "Z", 0));

    {
        nj_ref g = nj_rget(vm, self, nj_field_lookup(vm, NJ_C_CAMERA,
                                                     "_nj_generic", "[F", 0));
        if (g && g->length >= (nj_s4)NJ_MF) {
            memcpy(out, (const float *)g->u.bytes, sizeof(float) * NJ_MF);
            return 1;
        }
    }
    if (!perspective &&
        !nj_iget(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_parallel",
                                           "Z", 0))) {
        return 0;
    }
    f = bits2f(nj_iget(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_fovy",
                                                 "I", 0)));
    if (f == 0.0f) {
        f = 45.0f;
    }
    aspect = bits2f(nj_iget(vm, self, nj_field_lookup(vm, NJ_C_CAMERA,
                                                      "_nj_aspect", "I", 0)));
    if (aspect == 0.0f) {
        aspect = 1.0f;
    }
    near = bits2f(nj_iget(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_near",
                                                    "I", 0)));
    /* Only the implicit perspective camera uses zero as a default sentinel.
     * Parallel cameras permit zero and negative clipping distances. */
    if (perspective && near == 0.0f) {
        near = 1.0f;
    }
    far = bits2f(nj_iget(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_far",
                                                   "I", 0)));
    if (perspective && far == 0.0f) {
        far = 1000.0f;
    }
    mat_identity(out);
    if (nj_iget(vm, self, nj_field_lookup(vm, NJ_C_CAMERA, "_nj_is_persp",
                                          "Z", 0))) {
        fov = f * 3.14159265358979f / 180.0f;
        out[0] = 1.0f / tanf(fov * 0.5f) / aspect;
        out[5] = 1.0f / tanf(fov * 0.5f);
        out[10] = -(far + near) / (far - near);
        out[11] = -(2.0f * far * near) / (far - near);
        out[14] = -1.0f;
        out[15] = 0.0f;
    } else {
        float height = bits2f(nj_iget(vm, self,
            nj_field_lookup(vm, NJ_C_CAMERA, "_nj_height", "I", 0)));

        if (height == 0.0f) { height = 2.0f; }
        out[0] = 2.0f / (height * aspect);
        out[5] = 2.0f / height;
        out[10] = -2.0f / (far - near);
        out[11] = -(far + near) / (far - near);
    }
    return 1;
}

NJFN(m3g_getProjection)
{
    float *out = mat_of(vm, NJ_ARG_REF(args, 0), NJ_C_XFORM, "_nj_m");

    if (!out) {
        ret->i = 0;
        return NJ_OK;
    }
    ret->i = cam_proj_fill(vm, NJ_THIS(args), out);
    return NJ_OK;
}

/* ---- Graphics3D ---------------------------------------------------- */
/*
 * getInstance() returns one object per VM, kept in a static field of the
 * class itself.  Static fields live in the VM's slot array and are GC roots,
 * so this is per-VM state with nothing global behind it.
 */
NJFN(m3g_getInstance)
{
    nj_field *f = nj_field_lookup(vm, NJ_C_G3D, "_nj_instance", "L" NJ_C_G3D ";", 1);
    nj_ref inst = nj_field_read_ref(vm, NULL, f);

    if (!inst) {
        inst = nj_object_new(vm, NJ_C_G3D);
        if (!inst) {
            return nj_throw_oom(vm);
        }
        nj_call_special(vm, inst, NJ_C_G3D, "<init>", "()V", NULL, NULL);
        nj_field_write_ref(vm, NULL, f, inst);
    }
    ret->r = inst;
    return NJ_OK;
}

/*
 * The Graphics a bound target draws into, with its size.  A target may be a
 * Graphics or a mutable Image2D (which is asked for its Graphics), and a
 * title that binds one and never calls setViewport still draws over the whole
 * of it - 浴火银河2完整版_7689 calls render(World) once a frame after
 * binding and never sets a viewport, and with the viewport left at its
 * initial 0x0 the whole scene was skipped (513 renders, no triangles).
 */
static nj_ref m3g_target_graphics(nj_vm *vm, nj_ref target, int *w, int *h)
{
    const char *cn;
    nj_value got;
    nj_ref g = target;

    *w = 0;
    *h = 0;
    if (!target || !nj_heap_owns(vm, target)) {
        return 0;
    }
    cn = nj_ref_class_name(g);
    if (!cn) {
        return 0;
    }
    if (strcmp(cn, "javax/microedition/lcdui/Image") == 0) {
        got.r = 0;
        if (nj_call(vm, g, "javax/microedition/lcdui/Image", "getGraphics",
                    "()Ljavax/microedition/lcdui/Graphics;", NULL, &got) != NJ_OK
            || !got.r) {
            return 0;
        }
        g = got.r;
    } else if (strcmp(cn, "javax/microedition/lcdui/Graphics") != 0) {
        return 0;                 /* neither of the two target kinds */
    }
    /*
     * getClipWidth()/getClipHeight(), not getWidth()/getHeight(): Graphics
     * has no width or height of its own (calling getWidth on it is a
     * NoSuchMethodError, which is how this was found - the title's thread died
     * on it).  A Graphics nobody has clipped is clipped to its whole target
     * when it is made, so the clip is the surface size here.
     */
    got.i = 0;
    if (nj_call(vm, g, "javax/microedition/lcdui/Graphics", "getClipWidth",
                "()I", NULL, &got) == NJ_OK) {
        *w = (int)got.i;
    }
    got.i = 0;
    if (nj_call(vm, g, "javax/microedition/lcdui/Graphics", "getClipHeight",
                "()I", NULL, &got) == NJ_OK) {
        *h = (int)got.i;
    }
    return g;
}

/* Native target access is format/stride aware. RGB565 has implicit opaque
 * destination alpha; source alpha still participates in fragment blending. */
static inline nj_u2 m3g_pack565(nj_u4 c)
{
    return (nj_u2)(((c >> 8) & 0xf800u) | ((c >> 5) & 0x07e0u) |
                   ((c >> 3) & 0x001fu));
}

static inline nj_u4 m3g_pixel_read(const nj_u1 *p, int format)
{
    if (format == NJ_PIXFMT_RGB565) {
        nj_u2 v;
        nj_u4 r, g, b;
        memcpy(&v, p, sizeof(v));
        r = (v >> 11) & 31u; g = (v >> 5) & 63u; b = v & 31u;
        return 0xff000000u | (((r << 3) | (r >> 2)) << 16) |
               (((g << 2) | (g >> 4)) << 8) | (b << 3) | (b >> 2);
    } else if (format == NJ_PIXFMT_RGB888) {
        return 0xff000000u | ((nj_u4)p[0] << 16) | ((nj_u4)p[1] << 8) | p[2];
    } else {
        nj_u4 v;
        memcpy(&v, p, sizeof(v));
        return v;
    }
}

static inline void m3g_pixel_write(nj_u1 *p, int format, nj_u4 c)
{
    if (format == NJ_PIXFMT_RGB565) {
        nj_u2 v = m3g_pack565(c);
        memcpy(p, &v, sizeof(v));
    } else if (format == NJ_PIXFMT_RGB888) {
        p[0] = (nj_u1)(c >> 16); p[1] = (nj_u1)(c >> 8); p[2] = (nj_u1)c;
    } else {
        memcpy(p, &c, sizeof(c));
    }
}

static nj_surface *m3g_target_surface(nj_vm *vm, nj_ref target, nj_surface *scratch)
{
    const char *cn = nj_ref_class_name(target);
    nj_ref image = NULL;
    nj_surface *s;
    int bpp;
    if (!cn) return NULL;
    if (strcmp(cn, "javax/microedition/lcdui/Image") == 0) image = target;
    else if (strcmp(cn, "javax/microedition/lcdui/Graphics") == 0)
        image = nj_rget(vm, target, m3g_fof(vm, cn, "gTarget",
                                           "Ljavax/microedition/lcdui/Image;"));
    else return NULL;
    s = nj_midp_surface(vm, image, scratch);
    if (!s || !s->pixels || s->width <= 0 || s->height <= 0) return NULL;
    bpp = s->format == NJ_PIXFMT_RGB565 ? 2 :
          s->format == NJ_PIXFMT_RGB888 ? 3 :
          s->format == NJ_PIXFMT_ARGB8888 ? 4 : 0;
    if (!bpp || (nj_s8)s->stride < (nj_s8)s->width * bpp) return NULL;
    return s;
}

/* Bounds use wide intermediates: a translated clip or viewport may extend
 * outside the surface, but projection continues to use the full viewport. */
static int m3g_target_bounds(nj_vm *vm, nj_ref self, const nj_surface *s,
                             int *x0, int *y0, int *x1, int *y1)
{
    nj_s8 tx = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_btx", "I"));
    nj_s8 ty = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_bty", "I"));
    nj_s8 left = tx + nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vx", "I"));
    nj_s8 top = ty + nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vy", "I"));
    nj_s8 right = left + nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vw", "I"));
    nj_s8 bottom = top + nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vh", "I"));
    nj_s8 cx = tx + nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_bcx", "I"));
    nj_s8 cy = ty + nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_bcy", "I"));
    nj_s8 cw = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_bcw", "I"));
    nj_s8 ch = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_bch", "I"));
    if (cw <= 0 || ch <= 0) return 0;
    if (left < cx) left = cx;
    if (top < cy) top = cy;
    if (right > cx + cw) right = cx + cw;
    if (bottom > cy + ch) bottom = cy + ch;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > s->width) right = s->width;
    if (bottom > s->height) bottom = s->height;
    if (left >= right || top >= bottom) return 0;
    *x0 = (int)left; *y0 = (int)top; *x1 = (int)right; *y1 = (int)bottom;
    return 1;
}



#include "m3g/hd.inc"

#if NJ_ENABLE_FSR2
static void m3g_temporal_bind(nj_vm *, const void *, int, int, int, int, nj_u8);
static void m3g_temporal_clear(nj_vm *, const nj_surface *, int);
static void m3g_temporal_invalidate(nj_vm *);
static int m3g_temporal_release(nj_vm *, const void *, nj_surface *);
#endif

NJFN(m3g_bindTarget)
{
    nj_ref self = NJ_THIS(args);
    nj_ref target = NJ_ARG_REF(args, 0);
    int w = 0, h = 0;

    m3g_hd_depth_release(vm, self);
    nj_m3g_flush_why(vm, NJ_M3G_FLUSH_BIND);   /* queued draws belong to the old target */
    nj_rput(vm, self,
            nj_field_lookup(vm, NJ_C_G3D, "_nj_target", "Ljava/lang/Object;", 0),
            target);
    {
        nj_ref g = m3g_target_graphics(vm, target, &w, &h);
        static const char *from[] = { "gTx", "gTy", "gClipX", "gClipY", "gClipW", "gClipH" };
        static const char *to[] = { "_nj_btx", "_nj_bty", "_nj_bcx", "_nj_bcy", "_nj_bcw", "_nj_bch" };
        unsigned i;
        for (i = 0; i < 6; ++i) {
            nj_s4 v = g ? nj_iget(vm, g, m3g_fof(vm, "javax/microedition/lcdui/Graphics", from[i], "I")) : 0;
            nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, to[i], "I"), v);
        }
        nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vx", "I"),
                 g ? nj_iget(vm, g, m3g_fof(vm, "javax/microedition/lcdui/Graphics", "gClipX", "I")) : 0);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vy", "I"),
                 g ? nj_iget(vm, g, m3g_fof(vm, "javax/microedition/lcdui/Graphics", "gClipY", "I")) : 0);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vw", "I"), w);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vh", "I"), h);
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_depth", "Z"), 1);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_hints", "I"), 0);
    /* Depth is valid only within this binding. Reuse the serialized zframe
       slot as a validity marker: negative needs initialization, nonnegative
       is valid. Host presents can occur between draws on the same target. */
    nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_zframe", "I"), -1);
#if NJ_ENABLE_FSR2
    if (vm->render_quality.fsr2) {
        nj_surface scratch, *s = m3g_target_surface(vm, target, &scratch);
        nj_render_mirror *m = s ? nj_midp_hd_target(vm,s) : NULL;
        if (m) m3g_temporal_bind(vm, s->pixels, s->width, s->height, m->target->width,
                                 m->target->height, vm->frames);
        else m3g_temporal_invalidate(vm);
    }
#endif
    return NJ_OK;
}

NJFN(m3g_bindTarget3)
{
    nj_status st = m3g_bindTarget(vm, th, args, ret);

    if (st == NJ_OK) {
        nj_ref self = NJ_THIS(args);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_depth", "Z"),
                NJ_ARG_INT(args, 1) != 0);
        nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_hints", "I"),
                NJ_ARG_INT(args, 2));
    }
    return st;
}

NJFN(m3g_releaseTarget)
{
    /* Keep the GPU result resident: a following Graphics call, pixel read,
     * clear, rebind or present flushes it before anything observes the target.
     * This removes the per-section readback/seed round trip. */
    nj_m3g_pump(vm);
#if NJ_ENABLE_FSR2
    if (vm->render_quality.fsr2) {
        nj_ref self = NJ_THIS(args);
        nj_ref target = nj_rget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_target", "Ljava/lang/Object;"));
        nj_surface scratch, *s = m3g_target_surface(vm, target, &scratch);
        nj_render_mirror *m = s ? nj_midp_hd_target(vm,s) : NULL;
        if (m) (void)m3g_temporal_release(vm, s->pixels, m->target);
        else m3g_temporal_invalidate(vm);
    }
#endif
    m3g_hd_depth_release(vm, NJ_THIS(args));
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_G3D, "_nj_target", "Ljava/lang/Object;", 0), 0);
    return NJ_OK;
}

NJFN(m3g_setViewport)
{
    nj_ref self = NJ_THIS(args);
    static const char *names[4] = { "_nj_vx", "_nj_vy", "_nj_vw", "_nj_vh" };
    int i;

    nj_m3g_pump(vm);    /* queued packets already carry their own clip rect */
    if (NJ_ARG_INT(args, 2) <= 0 || NJ_ARG_INT(args, 3) <= 0 ||
        NJ_ARG_INT(args, 2) > 4096 || NJ_ARG_INT(args, 3) > 4096) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", NULL);
    }
    for (i = 0; i < 4; i++) {
        nj_iput(vm, self, nj_field_lookup(vm, NJ_C_G3D, names[i], "I", 0),
                NJ_ARG_INT(args, i));
    }
    return NJ_OK;
}

NJFN(m3g_setCamera)
{
    nj_ref self = NJ_THIS(args);
    float *m = mat_of(vm, NJ_ARG_REF(args, 1), NJ_C_XFORM, "_nj_m");

    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_G3D, "_nj_camera", "L" NJ_C_CAMERA ";", 0),
            NJ_ARG_REF(args, 0));
    if (m) {
        nj_field *af = nj_field_lookup(vm, NJ_C_G3D, "_nj_cam_m", "[F", 0);
        nj_ref arr = nj_rget(vm, self, af);
        if (!arr) {
            arr = mat_new(vm);
            nj_rput(vm, self, af, arr);
        }
        if (arr) {
            memcpy(arr->u.bytes, m, sizeof(float) * NJ_MF);
        }
    }
    return NJ_OK;
}

/* The Background image covers the viewport through its crop rectangle.
   BORDER uses the clear colour outside the image; REPEAT wraps each axis. */
static void m3g_background_image(nj_vm *vm, nj_ref self, nj_ref bg, nj_ref target,
                                  nj_s8 vx, nj_s8 vy, nj_s8 vw, nj_s8 vh,
                                  const nj_render_mirror *mirror)
{
    nj_ref image = nj_rget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_img", "L" NJ_C_IMAGE2D ";"));
    nj_ref pixels;
    nj_surface scratch, *surface;
    const char *cls = nj_ref_class_name(target);
    int iw, ih, cw, ch, cx, cy, mx, my, fmt, bpp, x, y;
    int x0, y0, x1, y1, dst_bpp;
    const nj_u1 *src;

    if (!image || !target || !cls) { return; }
    pixels = nj_rget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B"));
    iw = nj_iget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"));
    ih = nj_iget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"));
    fmt = m3g_image_format(vm, image);
    bpp = fmt == 100 ? 4 : fmt == 99 ? 3 : 0;
    if (!pixels || !bpp || iw <= 0 || ih <= 0 ||
        (nj_size)iw * ih * bpp > nj_array_length(pixels)) { return; }
    surface = m3g_target_surface(vm, target, &scratch);
    if (!surface || !m3g_target_bounds(vm, self, surface, &x0, &y0, &x1, &y1)) return;
    vx += nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_btx", "I"));
    vy += nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_bty", "I"));
    if (mirror) {
        int k = mirror->scale;
        surface = mirror->target;
        x0 *= k; y0 *= k; x1 *= k; y1 *= k;
        vx *= k; vy *= k; vw *= k; vh *= k;
    }
    dst_bpp = surface->format == NJ_PIXFMT_RGB565 ? 2 :
              surface->format == NJ_PIXFMT_RGB888 ? 3 : 4;
    cx = nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_cropX", "I"));
    cy = nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_cropY", "I"));
    cw = nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_cropW", "I"));
    ch = nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_cropH", "I"));
    mx = nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_immode", "I"));
    my = nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_immodeY", "I"));
    if (cw <= 0 || ch <= 0) { return; }
    src = (const nj_u1 *)nj_array_data(pixels);
    /* The CPU sampler below is nearest-neighbour over the viewport, which the
       resident mirror reproduces exactly with a source-to-destination quad.
       REPEAT (immode 33) wraps per pixel and has to stay on the CPU. */
    if (mirror && vm->port && vm->port->hd_mirror_image && mx != 33 && my != 33 &&
        vm->port->hd_mirror_image(vm->port->hd_mirror_image_ud, mirror->target, src, iw, ih, bpp,
                                  cx, cy, cw, ch, (int)vx, (int)vy, (int)vw, (int)vh))
        return;
    /*
     * The source column an output column samples does not depend on the row,
     * but the loop below used to recompute it (two doubles and a divide) for
     * every pixel.  Materialise the columns once; the expression is the same,
     * so the chosen texels are identical to the per-pixel arithmetic.  Large
     * views fall back to the original loop to keep the scratch bounded.
     */
    int *cols = NULL;
    int span = x1 - x0;
    if (span > 0 && span <= (1 << 20)) {
        cols = (int *)malloc((nj_size)span * sizeof(int));
    }
    if (cols) {
        int c;
        for (c = 0; c < span; c++) {
            double sxf = ((double)(x0 + c) - (double)vx + 0.5) * (double)cw / (double)vw;
            nj_s8 sx64;
            if (!(sxf > -2147483649.0 && sxf < 2147483648.0)) { cols[c] = -1; continue; }
            sx64 = (nj_s8)cx + (nj_s8)(int)sxf;
            if (mx == 33) { sx64 = ((sx64 % iw) + iw) % iw; }
            cols[c] = (sx64 < 0 || sx64 >= (nj_s8)iw) ? -1 : (int)sx64;
        }
    }
    for (y = y0; y < y1; y++) {
        /*
         * The crop rectangle and the viewport are Java ints, so their sum can
         * leave int range even when every visible pixel is inside the viewport
         * (a Background cropped to Integer.MAX_VALUE is legal API input).  Do
         * the arithmetic in 64 bits, and refuse a double that would not fit an
         * int at all (also covers vh == 0 and NaN) instead of casting it: a
         * float-to-int conversion out of range is undefined behaviour, and the
         * old int addition overflowed for crop values near Integer.MAX_VALUE.
         */
        double syf = ((double)y - (double)vy + 0.5) * (double)ch / (double)vh;
        nj_s8 sy64;
        int sy;
        nj_u1 *row;

        if (!(syf > -2147483649.0 && syf < 2147483648.0)) { continue; }
        sy64 = (nj_s8)cy + (nj_s8)(int)syf;
        if (my == 33) { sy64 = ((sy64 % ih) + ih) % ih; }
        if (sy64 < 0 || sy64 >= (nj_s8)ih) { continue; }
        sy = (int)sy64;
        row = (nj_u1 *)surface->pixels + (nj_size)y * surface->stride;
        if (cols) {
            const nj_u1 *srow = src + (nj_size)sy * ((nj_size)iw * bpp);
            int c;
            for (c = 0; c < span; c++) {
                const nj_u1 *p;
                int sx = cols[c];
                if (sx < 0) { continue; }
                p = srow + (nj_size)sx * bpp;
                m3g_pixel_write(row + (nj_size)(x0 + c) * dst_bpp, surface->format,
                    0xFF000000u | ((nj_u4)p[0] << 16) | ((nj_u4)p[1] << 8) | p[2]);
            }
        } else {
            for (x = x0; x < x1; x++) {
                double sxf = ((double)x - (double)vx + 0.5) * (double)cw / (double)vw;
                nj_s8 sx64;
                int sx;
                const nj_u1 *p;

                if (!(sxf > -2147483649.0 && sxf < 2147483648.0)) { continue; }
                sx64 = (nj_s8)cx + (nj_s8)(int)sxf;
                if (mx == 33) { sx64 = ((sx64 % iw) + iw) % iw; }
                if (sx64 < 0 || sx64 >= (nj_s8)iw) { continue; }
                sx = (int)sx64;
                p = src + ((nj_size)sy * iw + sx) * bpp;
                m3g_pixel_write(row + (nj_size)x * dst_bpp, surface->format,
                    0xFF000000u | ((nj_u4)p[0] << 16) | ((nj_u4)p[1] << 8) | p[2]);
            }
        }
    }
    free(cols);
}

NJFN(m3g_clear)
{
    nj_ref bg = NJ_ARG_REF(args, 0), self = NJ_THIS(args), target;
    nj_surface scratch, *surface;
    int x0, y0, x1, y1;
    nj_s4 vx, vy, vw, vh;
    nj_render_mirror *mirror;
    int gpu_clear = 0;
    nj_m3g_flush_why(vm, NJ_M3G_FLUSH_CLEAR);   /* queued draws must land before the clear */
    target = nj_rget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_target", "Ljava/lang/Object;"));
    if (!target) {
        NJ_THROW(vm, "java/lang/IllegalStateException", "clear requires a rendering target");
    }
    surface = m3g_target_surface(vm, target, &scratch);
    if (!surface || !m3g_target_bounds(vm, self, surface, &x0, &y0, &x1, &y1))
        return NJ_OK;
    mirror = nj_midp_hd_target(vm, surface);
    /* A resident GPU mirror takes the clear itself; its CPU colour copy is
       exported lazily before the CPU next draws on or presents it. */
    if (mirror && vm->port && vm->port->hd_mirror_clear && !vm->render_quality.fsr2 &&
        x1 > x0 && y1 > y0) {
        int dclear = !bg || nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_dclear", "Z"));
        int cclear = !bg || nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_cclear", "Z"));
        if (dclear || cclear) {
            nj_u4 colour = bg ?
                (nj_u4)nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_color", "I")) : 0;
            int k = mirror->scale;
            gpu_clear = vm->port->hd_mirror_clear(vm->port->hd_mirror_clear_ud, mirror->target,
                                                  colour | 0xff000000u, x0 * k, y0 * k,
                                                  (x1 - x0) * k, (y1 - y0) * k, cclear, dclear);
        }
    }
    /* Null means the default Background: clear both buffers to black/far. */
    if (!bg || nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_dclear", "Z"))) {
        nj_ref a = nj_rget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_zbuf", "[I"));
        int zw = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_zw", "I"));
        int zh = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_zh", "I"));
        nj_s4 valid = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_zframe", "I"));
        if (mirror) {
            int k = mirror->scale;
            m3g_hd_clear_depth(vm, self, x0*k, y0*k, x1*k, y1*k, mirror);
        }
        if (a && zw == surface->width && zh == surface->height &&
            (nj_size)zw * zh <= nj_array_length(a)) {
            nj_s4 *z = (nj_s4 *)nj_array_data(a);
            int y;
            if (valid < 0) {
                /* A newly bound target has no defined depth outside this
                   clear's viewport either. Initialize the whole allocation. */
                memset(z, 0, (size_t)zw * zh * sizeof(*z));
            } else for (y = y0; y < y1; ++y) {
                memset(z + (nj_size)y * zw + x0, 0, (size_t)(x1 - x0) * sizeof(*z));
            }
            nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_zframe", "I"), 0);
        } else {
            nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_zframe", "I"), -1);
        }
    }
    if (bg && !nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_cclear", "Z"))) {
#if NJ_ENABLE_FSR2
        if (vm->render_quality.fsr2) m3g_temporal_invalidate(vm);
#endif
        return NJ_OK;
    }
    {
        nj_u4 colour = bg ? (nj_u4)nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_color", "I")) : 0;
        int bpp = surface->format == NJ_PIXFMT_RGB565 ? 2 :
                  surface->format == NJ_PIXFMT_RGB888 ? 3 : 4;
        if (mirror && !gpu_clear) {
            nj_gfx hg;
            int k = mirror->scale;
            nj_gfx_init(&hg, mirror->target);
            nj_gfx_set_color(&hg, colour | 0xff000000u);
            nj_gfx_fill_rect(&hg, x0*k, y0*k, (x1-x0)*k, (y1-y0)*k);
        }
        if ((bpp == 2 || bpp == 4) && x1 > x0 && y1 > y0) {
            /* Opaque solid clear: offer the same packed-color row fill to the
             * port hook first, so a PPA/DMA-backed surface can clear without
             * CPU writes. Fall back to the exact row fill when declined. */
            nj_u4 packed = nj_surface_format_color(surface->format,
                                                   colour | 0xff000000u);
            int cleared = 0;
            if (vm->port && vm->port->gfx_fill_rect)
                cleared = vm->port->gfx_fill_rect(vm->port->ud, surface, x0, y0,
                                                  x1 - x0, y1 - y0, packed);
            int yy;
            for (yy = y0; !cleared && yy < y1; yy++) {
                nj_u1 *row = (nj_u1 *)surface->pixels
                           + (nj_s8)yy * surface->stride + (nj_s8)x0 * bpp;
                int n = x1 - x0;
                if (bpp == 4) {
                    nj_u4 *q = (nj_u4 *)row;
                    for (; n >= 4; n -= 4) {
                        q[0] = packed; q[1] = packed;
                        q[2] = packed; q[3] = packed;
                        q += 4;
                    }
                    for (; n > 0; n--) {
                        *q++ = packed;
                    }
                } else {
                    nj_u2 v = (nj_u2)packed;
                    nj_u2 *q = (nj_u2 *)row;
                    for (; n >= 8; n -= 8) {
                        q[0] = v; q[1] = v; q[2] = v; q[3] = v;
                        q[4] = v; q[5] = v; q[6] = v; q[7] = v;
                        q += 8;
                    }
                    for (; n > 0; n--) {
                        *q++ = v;
                    }
                }
            }
        } else {
            nj_gfx g;
            nj_gfx_init(&g, surface);
            nj_gfx_set_color(&g, colour | 0xff000000u);
            nj_gfx_fill_rect(&g, x0, y0, x1 - x0, y1 - y0);
        }
    }
    vx = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vx", "I"));
    vy = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vy", "I"));
    vw = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vw", "I"));
    vh = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_vh", "I"));
    if (bg) {
        m3g_background_image(vm, self, bg, target, vx, vy, vw, vh, NULL);
        if (mirror) m3g_background_image(vm, self, bg, target, vx, vy, vw, vh, mirror);
    }
#if NJ_ENABLE_FSR2
    if (vm->render_quality.fsr2) {
        int complete = mirror &&
            x0 == 0 && y0 == 0 && x1 == surface->width && y1 == surface->height &&
            (!bg || nj_iget(vm, bg, m3g_fof(vm, NJ_C_BG, "_nj_dclear", "Z")));
        m3g_temporal_clear(vm, surface, complete);
    }
#endif
    return NJ_OK;
}


void nj_m3g_project(const float m[16], const float v[3], int w, int h,
                    float out[2])
{
    float x = m[0] * v[0] + m[4] * v[1] + m[8]  * v[2] + m[12];
    float y = m[1] * v[0] + m[5] * v[1] + m[9]  * v[2] + m[13];
    float ww = m[3] * v[0] + m[7] * v[1] + m[11] * v[2] + m[15];

    if (ww == 0.0f) {
        /* A vertex at infinity has no pixel.  It still has to leave `out`
           DETERMINED: the caller builds a triangle from three of these, and
           returning here without writing handed the rasteriser two stack words
           GCC is right to call uninitialised (-Wmaybe-uninitialized, xy[0..5]).
           Zero puts the vertex at the viewport's own origin, so such a
           triangle is degenerate and draws nothing - which is what a vertex at
           infinity deserves. */
        out[0] = 0.0f;
        out[1] = 0.0f;
        return;
    }
    out[0] = (x / ww + 1.0f) * 0.5f * (float)w;
    out[1] = (1.0f - y / ww) * 0.5f * (float)h;
}

nj_u4 nj_m3g_raster_tri(struct nj_gfx *g, const float xy[6], nj_u4 argb)
{
    if (!g || !xy) {
        return 0u;
    }
    nj_gfx_set_color(g, argb | 0xFF000000u);
    nj_gfx_triangle(g, (int)xy[0], (int)xy[1], (int)xy[2], (int)xy[3],
                    (int)xy[4], (int)xy[5], 1);
    return 1u;
}

nj_status nj_m3g_load_geometry(nj_vm *vm, const nj_m3g_object *objs, nj_u4 nobj,
                               nj_ref arr)
{
    nj_u4 i;

    if (!vm || !objs || !arr) {
        return NJ_ERR_STATE;
    }
    for (i = 0u; i < nobj; i++) {
        nj_ref o, values;
        nj_s2 *shorts;
        nj_u4 per, nverts, n, k;
        const nj_u1 *p;

        if (objs[i].type != NJ_M3G_T_VERTEX_ARRAY || !objs[i].fields.data) {
            continue;
        }
        o = nj_array_get_ref(arr, i + 1u);
        if (!o) { continue; }
        per = (nj_u4)objs[i].fields.a * (nj_u4)objs[i].fields.b;
        if (per == 0u) { continue; }
        nverts = objs[i].fields.data_len / per;
        n = nverts * (nj_u4)objs[i].fields.b;
        if (n == 0u) { continue; }

        values = nj_array_new(vm, "S", n);
        if (!values) { continue; }
        values = nj_root(vm, values);
        p = objs[i].fields.data;
        shorts = (nj_s2 *)nj_array_data(values);
        if (!shorts) { continue; }
        for (k = 0u; k < n; k++) {
            /* componentSize 1 is one byte per component, 2 is a
               little-endian pair - the same order the container uses for
               everything else. */
            shorts[k] = (objs[i].fields.a == 2u)
                      ? (nj_s2)((nj_u2)p[k * 2u] | ((nj_u2)p[k * 2u + 1u] << 8))
                      : (nj_s2)(nj_s1)p[k];
            if (objs[i].fields.c == 1u) {
                nj_s4 prev = k < objs[i].fields.b ? 0 : shorts[k - objs[i].fields.b];
                nj_s4 sum = prev + shorts[k];
                shorts[k] = objs[i].fields.a == 1u
                          ? (nj_s2)(nj_s1)(nj_u1)sum : (nj_s2)(nj_u2)sum;
            }
        }
        nj_iput(vm, o, nj_field_lookup(vm, NJ_C_VARR, "_nj_numVerts", "I", 0),
                (nj_s4)nverts);
        nj_iput(vm, o, nj_field_lookup(vm, NJ_C_VARR, "_nj_numComp", "I", 0),
                (nj_s4)objs[i].fields.b);
        nj_iput(vm, o, nj_field_lookup(vm, NJ_C_VARR, "_nj_compSize", "I", 0),
                (nj_s4)objs[i].fields.a);
        nj_rput(vm, o, nj_field_lookup(vm, NJ_C_VARR, "_nj_data", "[S", 0),
                values);
    }
    return NJ_OK;
}


static void collect_walk(nj_vm *vm, nj_ref o, nj_ref *out, float *mats,
                         const float *parent, nj_u4 cap, nj_u4 *n, int depth,
                         int apply_own)
{
    const char *cn;
    nj_ref kids, m;
    nj_value v;
    nj_u4 len, i;
    float model[16];

    if (!o || depth > 32) {          /* a graph a file made cannot be a loop */
        return;
    }
    /*
     * A Node the title switched off takes its children with it, which is what
     * setRenderingEnable() means.  Nothing else in this runtime consults the
     * flag, so without this a mesh a title hid on purpose is still drawn -
     * the rally title hides meshes that way and its 3D view showed a patch of
     * flat tyre texture over the car because of it.
     */
    {
        nj_field *hf = nj_field_lookup(vm, NJ_C_NODE, "_nj_hidden", "Z", 0);

        if (hf && nj_iget(vm, o, hf)) {
            return;
        }
    }
    cn = nj_ref_class_name(o);
    /*
     * Every object this walk visits is a Transformable (a Mesh is a Node, a
     * Group and a World are Groups), so its own matrix may be read - and it
     * must be read only for those classes: nj_field_lookup() finds a field by
     * name in any class, so asking a Camera for "_nj_m" would read whatever
     * sits at that offset in it.
     */
    memcpy(model, parent, sizeof(model));
    m = nj_rget(vm, o, nj_field_lookup(vm, NJ_C_XABLE, "_nj_m", "[F", 0));
    if (apply_own && m && nj_array_length(m) >= 16) {
        mat_mul(parent, (const float *)nj_array_data(m), model);
    }
    /*
     * Which class the object is decides what may be read out of it.  A
     * built-in class has one super, so MorphingMesh and SkinnedMesh are
     * meshes and World is a Group, and asking by name is how this walk knows.
     *
     * nj_field_lookup() is NOT that test: it finds a field by name in any
     * class and nj_rget() then reads that offset out of the object in front
     * of it.  Reading "_nj_kids" that way out of a Camera - which has no such
     * field, and whose own fields sit at those offsets - produced 0x1 as a
     * "Vector", and the renderer then walked into it and crashed.
     */
    if (cn != NULL && (strcmp(cn, NJ_C_MESH) == 0 ||
                       strcmp(cn, NJ_C_MORPH) == 0 ||
                       strcmp(cn, NJ_C_SKIN) == 0 ||
                       strcmp(cn, NJ_C_SPRITE3D) == 0 ||
                       strcmp(cn, NJ_C_M3G_SPRITE) == 0)) {
        if (*n < cap) {
            out[*n] = o;
            if (mats) { memcpy(mats + (*n) * 16u, model, sizeof(model)); }
        }
        (*n)++;
        return;
    }
    if (cn == NULL || (strcmp(cn, NJ_C_GROUP) != 0 &&
                       strcmp(cn, NJ_C_WORLD) != 0)) {
        return;                  /* a Camera or a Light: no children */
    }
    kids = nj_rget(vm, o, nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                          "L" NJ_C_VECTOR ";", 0));
    if (!kids) { return; }
    v.i = 0;
    if (nj_call(vm, kids, NJ_C_VECTOR, "size", "()I", NULL, &v) != NJ_OK) {
        return;
    }
    len = (nj_u4)v.i;
    for (i = 0u; i < len; i++) {
        nj_value a, r;
        a.i = (nj_s4)i;
        r.r = 0;
        if (nj_call(vm, kids, NJ_C_VECTOR, "elementAt",
                    "(I)Ljava/lang/Object;", &a, &r) != NJ_OK) {
            continue;
        }
        collect_walk(vm, r.r, out, mats, model, cap, n, depth + 1, 1);
    }
}

nj_u4 nj_m3g_collect_meshes_m(nj_vm *vm, nj_ref root, nj_ref *out, float *mats,
                              nj_u4 cap);

nj_u4 nj_m3g_collect_meshes(nj_vm *vm, nj_ref root, nj_ref *out, nj_u4 cap)
{
    return nj_m3g_collect_meshes_m(vm, root, out, NULL, cap);
}

/*
 * The camera's matrix RELATIVE TO THE WORLD: the product of the chain from
 * the World down to the camera node.  A chase camera is a child of the group
 * that carries the car, so its own matrix is only local, and using it puts
 * the eye where that group sits - which drew the rally title's world from the
 * wrong side of the car.  The reference implementation does the same thing
 * (m3gGetTransformTo(world, camera)), which is why it insists the camera be a
 * child of the World being rendered.
 *
 * The composition order is mat_mul()'s: the child's own matrix applied first,
 * then its ancestors', which is "clip = P * V * M * v" read from the leaf up.
 */
static int cam_walk(nj_vm *vm, nj_ref o, nj_ref cam, float *out, int depth)
{
    const char *cn;
    nj_ref kids, m;
    nj_value v;
    nj_u4 len, i;

    if (!o || depth > 32) {
        return 0;
    }
    if (o == cam) {
        memset(out, 0, sizeof(float) * 16u);
        out[0] = out[5] = out[10] = out[15] = 1.0f;
        return 1;
    }
    cn = nj_ref_class_name(o);
    if (cn == NULL || (strcmp(cn, NJ_C_GROUP) != 0 &&
                       strcmp(cn, NJ_C_WORLD) != 0)) {
        return 0;                /* a Camera, a Light, a Sprite: no children */
    }
    kids = nj_rget(vm, o, nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                          "L" NJ_C_VECTOR ";", 0));
    if (!kids) {
        return 0;
    }
    v.i = 0;
    if (nj_call(vm, kids, NJ_C_VECTOR, "size", "()I", NULL, &v) != NJ_OK) {
        return 0;
    }
    len = (nj_u4)v.i;
    for (i = 0u; i < len; i++) {
        nj_value a, r;
        nj_ref child;
        float sub[16], own[16];

        a.i = (nj_s4)i;
        r.r = 0;
        if (nj_call(vm, kids, NJ_C_VECTOR, "elementAt",
                    "(I)Ljava/lang/Object;", &a, &r) != NJ_OK || !r.r) {
            continue;
        }
        child = r.r;
        if (!cam_walk(vm, child, cam, sub, depth + 1)) {
            continue;
        }
        memset(own, 0, sizeof(own));
        own[0] = own[5] = own[10] = own[15] = 1.0f;
        m = nj_rget(vm, child, nj_field_lookup(vm, NJ_C_XABLE, "_nj_m", "[F", 0));
        if (m && nj_array_length(m) >= 16) {
            memcpy(own, nj_array_data(m), sizeof(own));
        }
        mat_mul(own, sub, out);
        return 1;
    }
    return 0;
}

/*
 * The same walk, and for each mesh the matrix that takes its vertices to
 * world space: the product of every Group transform above it.  A renderer
 * needs that matrix, and recomputing it per mesh would mean walking the
 * graph once per mesh.
 */
nj_u4 nj_m3g_collect_meshes_m(nj_vm *vm, nj_ref root, nj_ref *out, float *mats,
                              nj_u4 cap)
{
    nj_u4 n = 0u;
    float id[16];

    if (!vm || !root) {
        return 0u;
    }
    memset(id, 0, sizeof(id));
    id[0] = id[5] = id[10] = id[15] = 1.0f;
    collect_walk(vm, root, out, mats, id, cap, &n, 0, 1);
    return n;
}

/*
 * Where the filled triangles go.  A target is either the runtime's own
 * surface or a Java Graphics, and the walk should not care which - so the
 * mesh walk hands each projected triangle to a callback.
 */
typedef nj_u4 (*nj_m3g_emit_fn)(void *ud, const float xy[6], nj_u4 argb);

typedef struct {
    nj_vm *vm;
    nj_ref g;
    int ox, oy;     /* the viewport's own origin: Graphics3D.setViewport(x,y,..) */
} m3g_java_target;

static nj_u4 emit_to_java(void *ud, const float xy[6], nj_u4 argb)
{
    m3g_java_target *t = (m3g_java_target *)ud;
    /* Its own name: check_arg_slots.py maps array names file-wide, and this
       file has plenty of five-entry `a`s that this is not. */
    nj_value emit_args[7], r;
    float ox = (float)t->ox, oy = (float)t->oy;

    emit_args[0].i = (nj_s4)(argb | 0xFF000000u);
    if (nj_call(t->vm, t->g, "javax/microedition/lcdui/Graphics", "setColor",
                "(I)V", emit_args, &r) != NJ_OK) {
        return 0u;
    }
    emit_args[0].i = (nj_s4)(xy[0] + ox); emit_args[1].i = (nj_s4)(xy[1] + oy);
    emit_args[2].i = (nj_s4)(xy[2] + ox); emit_args[3].i = (nj_s4)(xy[3] + oy);
    emit_args[4].i = (nj_s4)(xy[4] + ox); emit_args[5].i = (nj_s4)(xy[5] + oy);
    if (nj_call(t->vm, t->g, "javax/microedition/lcdui/Graphics", "fillTriangle",
                "(IIIIII)V", emit_args, &r) != NJ_OK) {
        return 0u;
    }
    return 1u;
}

static nj_u4 emit_to_gfx(void *ud, const float xy[6], nj_u4 argb)
{
    return nj_m3g_raster_tri((struct nj_gfx *)ud, xy, argb);
}

/*
 * One triangle of a Mesh, from three vertex indices.
 *
 * A vertex component is a quantised integer: the file gives a scale and a bias
 * per VertexBuffer and the vertex is component * scale + bias (JSR 184 file
 * format 11.29).  Drawing the raw components instead puts the model at the
 * origin at a size that has nothing to do with the model.
 */
static nj_u4 emit_vertex_tri(nj_m3g_emit_fn emit, void *ud, const nj_s2 *s,
                             nj_u4 comp, nj_u4 a, nj_u4 b, nj_u4 c,
                             float scale, const float *bias,
                             const float m[16], int w, int h, nj_u4 argb)
{
    const nj_u4 ii[3] = { a, b, c };
    float xy[6];
    nj_u4 k, e;

    for (k = 0u; k < 3u; k++) {
        const nj_s2 *p = s + (nj_u4)ii[k] * comp;
        float v[3];

        for (e = 0u; e < 3u; e++) {
            float raw = (e < comp) ? (float)p[e] : 0.0f;
            float off = (bias != NULL) ? bias[e] : 0.0f;

            v[e] = raw * scale + off;
        }
        nj_m3g_project(m, v, w, h, xy + k * 2u);
    }
    return emit(ud, xy, argb);
}

static nj_u4 raster_mesh_with(nj_vm *vm, nj_ref mesh, const float m[16],
                              int w, int h, nj_u4 argb,
                              nj_m3g_emit_fn emit, void *ud)
{
    nj_ref vb, va, data, ib;
    const nj_s2 *s;
    const nj_s4 *idx = NULL;
    const nj_s4 *strips = NULL;
    const float *bias = NULL;
    float scale = 1.0f;
    nj_u4 nverts, comp, nidx = 0u, nstrip = 0u, drawn = 0u, i;

    if (!vm || !mesh || !emit) {
        return 0u;
    }
    vb = nj_rget(vm, mesh, nj_field_lookup(vm, NJ_C_MESH, "_nj_vb", "L" NJ_C_VBUF ";", 0));
    if (!vb) { return 0u; }
    va = nj_rget(vm, vb, nj_field_lookup(vm, NJ_C_VBUF, "_nj_positions",
                                         "L" NJ_C_VARR ";", 0));
    data = nj_rget(vm, va, nj_field_lookup(vm, NJ_C_VARR, "_nj_data", "[S", 0));
    nverts = (nj_u4)nj_iget(vm, va, nj_field_lookup(vm, NJ_C_VARR, "_nj_numVerts", "I", 0));
    comp = (nj_u4)nj_iget(vm, va, nj_field_lookup(vm, NJ_C_VARR, "_nj_numComp", "I", 0));
    s = (const nj_s2 *)nj_array_data(data);
    if (!s || comp < 2u || nverts < 3u) {
        return 0u;
    }
    scale = bits2f(nj_iget(vm, vb, nj_field_lookup(vm, NJ_C_VBUF, "_nj_bias",
                                                   "F", 0)));
    if (!(scale > 0.0f) && !(scale < 0.0f)) {
        scale = 1.0f;      /* setPositions was never called: the JSR's default */
    }
    {
        nj_ref b = nj_rget(vm, vb, nj_field_lookup(vm, NJ_C_VBUF, "_nj_scale",
                                                   "[F", 0));
        if (b && b->length >= 3) {
            bias = (const float *)nj_array_data(b);
        }
    }
    /*
     * The index buffer, when the file gave one.  A TriangleStripArray is a
     * strip and not a list of triangles: triangle j uses indices j, j+1 and
     * j+2, and every odd triangle swaps its last two so the winding stays
     * consistent (JSR 184, TriangleStripArray).  A Mesh without one still
     * draws its vertices as consecutive triples, which is what a Mesh built
     * from a plain array of positions means.
     */
    ib = nj_rget(vm, mesh, nj_field_lookup(vm, NJ_C_MESH, "_nj_ib",
                                           "L" NJ_C_IBUF ";", 0));
    if (ib) {
        nj_ref d = nj_rget(vm, ib, nj_field_lookup(vm, NJ_C_IBUF, "_nj_ib_data",
                                                   "[I", 0));
        nj_ref l = nj_rget(vm, ib, nj_field_lookup(vm, NJ_C_TSA, "_nj_lengths",
                                                   "[I", 0));
        nj_s4 ns = nj_iget(vm, ib, nj_field_lookup(vm, NJ_C_TSA, "_nj_strips",
                                                   "I", 0));

        nidx = (nj_u4)nj_iget(vm, ib, nj_field_lookup(vm, NJ_C_IBUF,
                                                      "_nj_ib_count", "I", 0));
        if (d && nidx > 0u) {
            idx = (const nj_s4 *)nj_array_data(d);
        }
        if (l && ns > 0) {
            strips = (const nj_s4 *)nj_array_data(l);
            nstrip = (nj_u4)ns;
        }
    }
    if (idx != NULL && strips != NULL && nstrip > 0u) {
        nj_u4 at = 0u, st;

        for (st = 0u; st < nstrip && at < nidx; st++) {
            nj_u4 slen = (nj_u4)strips[st];
            nj_u4 t;

            for (t = 0u; t + 3u <= slen && at + t + 2u < nidx; t++) {
                nj_u4 a0 = (nj_u4)idx[at + t];
                nj_u4 a1 = (nj_u4)idx[at + t + 1u];
                nj_u4 a2 = (nj_u4)idx[at + t + 2u];

                if ((t & 1u) != 0u) {
                    nj_u4 sw = a1; a1 = a2; a2 = sw;
                }
                if (a0 < nverts && a1 < nverts && a2 < nverts) {
                    if (emit_vertex_tri(emit, ud, s, comp, a0, a1, a2, scale,
                                        bias, m, w, h, argb) != 0u) {
                        drawn++;
                    }
                }
            }
            at += slen;
        }
    } else {
        for (i = 0u; i + 3u <= nverts; i += 3u) {
            if (emit_vertex_tri(emit, ud, s, comp, i, i + 1u, i + 2u, scale,
                                bias, m, w, h, argb) != 0u) {
                drawn++;
            }
        }
    }
    vm->tris += (nj_u8)drawn;
    return drawn;
}
nj_u4 nj_m3g_raster_mesh(nj_vm *vm, struct nj_gfx *g, nj_ref mesh,
                         const float m[16], int w, int h, nj_u4 argb)
{
    return raster_mesh_with(vm, mesh, m, w, h, argb, emit_to_gfx, g);
}


/*
 * The World path draws through the same software pipeline the immediate
 * render(VertexBuffer, IndexBuffer, Appearance, Transform, int) uses, so it
 * lives with that pipeline further down this file and is declared here.
 */
static nj_u4 m3g_world_draw(nj_vm *vm, nj_ref self, nj_ref root,
                            nj_ref *meshes, float *mats, nj_u4 n,
                            const nj_ref *slights, const float *slmats,
                            nj_s4 snlights);
static void collect_lights_walk(nj_vm *vm, nj_ref o, nj_ref *out, float *mats,
                                const float *parent, nj_u4 cap, nj_u4 *n,
                                int depth);

/* Mesh nodes a render draws from a stack array before growing to host memory:
 * most scenes fit, and this keeps the common case allocation-free. */
#define M3G_SCENE_MESHES_STACK 64u

static nj_status m3g_render_scene(nj_vm *vm, nj_thread *th NJ_MAYBE_UNUSED,
                                  nj_value *args, nj_value *ret NJ_MAYBE_UNUSED,
                                  int node_render)
{
    nj_ref self = NJ_THIS(args);
    nj_ref root = NJ_ARG_REF(args, 0);
    nj_ref target;
    nj_ref slights[16];
    float slmats[16 * 16];
    const nj_ref *slightp = NULL;
    const float *smatp = NULL;
    nj_s4 snlight = 0;
    nj_u4 n;
    nj_s4 vw, vh;

    vm->m3g_renders++;

    target = nj_rget(vm, self, nj_field_lookup(vm, NJ_C_G3D, "_nj_target",
                                               "Ljava/lang/Object;", 0));
    if (!target || !nj_heap_owns(vm, target)) {
        return NJ_OK;               /* nothing was bound to draw into */
    }
    /*
     * The viewport is checked here rather than used: a render with no target
     * to draw into, or one whose target cannot be reached, draws nothing at
     * all, and that answer has to come before the walk.  The camera, the
     * projection and the matrices live in jr_setup(), which every mesh goes
     * through - including the World's active camera, which is the way the
     * corpus names its camera (World.setActiveCamera(), not setCamera()).
     */
    vw = nj_iget(vm, self, nj_field_lookup(vm, NJ_C_G3D, "_nj_vw", "I", 0));
    vh = nj_iget(vm, self, nj_field_lookup(vm, NJ_C_G3D, "_nj_vh", "I", 0));
    if (vw <= 0 || vh <= 0) {
        int tw = 0, th = 0;

        /* No setViewport: the whole target, which is what bindTarget resets
           the viewport to. */
        if (m3g_target_graphics(vm, target, &tw, &th) == 0 || tw <= 0 || th <= 0) {
            return NJ_OK;           /* no usable target, no pixels */
        }
    }
    /* Only render(World) clears implicitly, including a null/default
     * Background. render(Node, Transform) treats a World as an ordinary Group
     * and must preserve the color and depth from earlier immediate draws. */
    if (!node_render && nj_ref_class_name(root) &&
        strcmp(nj_ref_class_name(root), NJ_C_WORLD) == 0) {
        nj_ref bg = nj_rget(vm, root, m3g_fof(vm, NJ_C_WORLD, "_nj_bg",
                                              "L" NJ_C_BG ";"));
        nj_value ca[1];
        nj_status st;
        ca[0].r = bg;
        st = nj_call(vm, self, NJ_C_G3D, "clear", "(L" NJ_C_BG ";)V", ca, NULL);
        if (st != NJ_OK) return st;
    }

    /*
     * Each mesh draws through the same pipeline the immediate
     * render(VertexBuffer, IndexBuffer, Appearance, Transform, int) uses:
     * the model matrix from the walk, the mesh's vertex buffer, its index
     * buffer and its first submesh appearance.  That is what gives a World
     * its materials, textures, lighting, fog, culling and depth - before
     * this, a World was drawn as flat white triangles with no transform.
     */
    /*
     * render(World) is lit by the Light nodes that are part of that World.
     * It is a per-World set: two Worlds in one title do not share lights, a
     * Light the title created and added to this World counts, and a light
     * that was right for another World must not leak in.  Collect on every
     * World render - the walk is cheap next to the raster - and keep the
     * Graphics3D's own addLight list out of it.
     */
    if (nj_ref_class_name(root) &&
        strcmp(nj_ref_class_name(root), NJ_C_WORLD) == 0) {
        float ident[16];
        nj_u4 ln = 0u;

        memset(ident, 0, sizeof(ident));
        ident[0] = ident[5] = ident[10] = ident[15] = 1.0f;
        collect_lights_walk(vm, root, slights, slmats, ident, 16u, &ln, 0);
        slightp = slights;
        smatp = slmats;
        snlight = (nj_s4)ln;
    }
    /*
     * A scene whose lights are nodes in it lights itself: fill the
     * Graphics3D's light list from the graph when the title never called
     * addLight.  Not done for a World: its own set was collected above.
     */
    if (!slightp &&
        nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_nlights", "I")) == 0) {
        nj_ref lrefs[16];
        float lmat[16 * 16];
        float ident[16];
        nj_u4 ln = 0u;

        memset(ident, 0, sizeof(ident));
        ident[0] = ident[5] = ident[10] = ident[15] = 1.0f;
        collect_lights_walk(vm, root, lrefs, lmat, ident, 16u, &ln, 0);
        if (ln > 0u) {
            nj_ref arr = nj_object_array_new(vm, NJ_C_LIGHT, ln);
            nj_ref fm = nj_array_new(vm, "F", ln * 16u);
            nj_u4 li;
            /*
             * The two arrays are temporary: they only have to survive the
             * field writes below.  Rooting them without a matching release
             * pins them - and everything they reference - for the life of the
             * VM, and nj_vm_can_save() refuses to snapshot while any root is
             * held, so a title taking this path would silently lose
             * --save-state.  Same failure mode as the Image2D constructor.
             */
            nj_u4 mark = nj_root_mark(vm);

            for (li = 0u; li < ln; li++) {
                nj_array_set_ref(arr, li, lrefs[li]);
                memcpy((float *)nj_array_data(fm) + (nj_size)li * 16u,
                       lmat + (nj_size)li * 16u, sizeof(float) * 16u);
            }
            nj_root(vm, arr);
            nj_root(vm, fm);
            nj_rput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_lights",
                                      "[L" NJ_C_LIGHT ";"), arr);
            nj_rput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_lmats", "[F"), fm);
            nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_nlights", "I"),
                    (nj_s4)ln);
            nj_root_release(vm, mark);
        }
    }
    {
        /*
         * A scene graph holds as many Mesh nodes as its author put in it.  A
         * fixed array here used to stop the walk at 64 and the rest of the
         * World was never drawn - not a rare corner: Doom 3's level World
         * carries 173 Mesh nodes, so its in-game view lost every wall past the
         * 64th, which reads as pitch black because the World's Background
         * clears the frame to black.  Walk once into a small stack array, and
         * when the scene does not fit, walk again into host memory sized from
         * the count the walk returned.  The walk keeps counting past the
         * capacity on purpose, so the second pass knows what to reserve.
         */
        nj_ref stack_meshes[M3G_SCENE_MESHES_STACK];
        float stack_mats[M3G_SCENE_MESHES_STACK * 16];
        nj_ref *meshv = stack_meshes;
        float *matv = stack_mats;
        nj_u4 cap = M3G_SCENE_MESHES_STACK;
        void *heap = NULL;
        float identity[16];
        float *given = NULL;

        mat_identity(identity);
        if (node_render) {
            given = mat_of(vm, NJ_ARG_REF(args, 1), NJ_C_XFORM, "_nj_m");
        }
        for (;;) {
            if (node_render) {
                n = 0u;
                /* render(Node, Transform) replaces the root's local
                   transform; descendants retain their transforms relative to
                   that root. */
                collect_walk(vm, root, meshv, matv, given ? given : identity,
                             cap, &n, 0, 0);
            } else {
                n = nj_m3g_collect_meshes_m(vm, root, meshv, matv, cap);
            }
            if (n <= cap || heap != NULL) {
                break;
            }
            /* Refuse a size a hostile or corrupt graph could wrap. */
            if ((nj_size)n > ((nj_size)-1u) /
                             (16u * sizeof(float) + sizeof(nj_ref))) {
                break;
            }
            heap = nj_host_alloc(vm, (nj_size)n *
                                 (16u * sizeof(float) + sizeof(nj_ref)));
            if (!heap) {
                break;      /* out of memory: drawing the prefix beats nothing */
            }
            matv = (float *)heap;
            meshv = (nj_ref *)(matv + (nj_size)n * 16u);
            cap = n;
        }
        if (n > cap) {
            n = cap;        /* the walk overflowed and memory ran out */
        }
        {
            (void)m3g_world_draw(vm, self, root, meshv, matv, n,
                                slightp, smatp, snlight);
        }
        if (heap != NULL) {
            nj_host_free(vm, heap);
        }
    }
    return NJ_OK;
}

NJFN(m3g_render)
{
    return m3g_render_scene(vm, th, args, ret, 0);
}

NJFN(m3g_render_node)
{
    return m3g_render_scene(vm, th, args, ret, 1);
}

/*
 * Mesh keeps its submesh appearances in one Vector and its count in an int
 * field.  getSubmeshCount() answers from the field and setAppearance() keeps
 * it in step with the Vector, so the two can never disagree.
 */
static void set_submesh_count(nj_vm *vm, nj_ref mesh, nj_s4 n)
{
    nj_iput(vm, mesh, nj_field_lookup(vm, NJ_C_MESH, "_nj_nsub", "I", 0), n);
}

static nj_s4 get_submesh_count(nj_vm *vm, nj_ref mesh)
{
    return nj_iget(vm, mesh, nj_field_lookup(vm, NJ_C_MESH, "_nj_nsub", "I", 0));
}

/* ------------------------------------------------------------------ */
/* Appearance and the three look-up objects                            */
/* ------------------------------------------------------------------ */
/*
 * These are pure state holders: an Appearance remembers which Material,
 * PolygonMode, CompositingMode and per-layer Texture2D it was given, and the
 * three setters remember the values a title sets on them.  Nothing is
 * rendered from them yet (that is the rasteriser, step two), but nothing is
 * forgotten either - a title that sets a blending mode and reads it back gets
 * the value it set, which is the difference between a stub and a holder.
 */
#define NJ_M3G_REF_SET(fn, cls, cap, fieldname)                        \
    NJFN(fn)                                                           \
    {                                                                  \
        nj_rput(vm, NJ_THIS(args),                                     \
                nj_field_lookup(vm, cls, fieldname, cap, 0),           \
                NJ_ARG_REF(args, 0));                                  \
        return NJ_OK;                                                  \
    }

NJFN(m3g_app_setMaterial)
{
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_APPEAR, "_nj_mat", "L" NJ_C_MAT ";", 0),
            NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(m3g_app_setPolygonMode)
{
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_APPEAR, "_nj_pm", "L" NJ_C_POLY ";", 0),
            NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(m3g_app_setCompositingMode)
{
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_APPEAR, "_nj_cm", "L" NJ_C_COMP ";", 0),
            NJ_ARG_REF(args, 0));
    return NJ_OK;
}

/*
 * setTexture(unit, tex): unit 0 is the base texture, 1 the second.  m3g has
 * exactly two units, so anything else is the IllegalArgumentException the
 * specification names.
 */
NJFN(m3g_app_setTexture)
{
    nj_s4 unit = NJ_ARG_INT(args, 0);

    if (unit < 0 || unit > 1) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "a texture unit is 0 or 1");
    }
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_APPEAR,
                            unit == 0 ? "_nj_tex0" : "_nj_tex1",
                            "L" NJ_C_TEX2D ";", 0),
            NJ_ARG_REF(args, 1));
    return NJ_OK;
}

NJFN(m3g_app_getTexture)
{
    nj_s4 unit = NJ_ARG_INT(args, 0);

    if (unit < 0 || unit > 1) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "a texture unit is 0 or 1");
    }
    ret->r = nj_rget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_APPEAR,
                                     unit == 0 ? "_nj_tex0" : "_nj_tex1",
                                     "L" NJ_C_TEX2D ";", 0));
    return NJ_OK;
}

#define NJ_M3G_GET(fn, cls, cap, fieldname)                            \
    NJFN(fn)                                                           \
    {                                                                  \
        ret->r = nj_rget(vm, NJ_THIS(args),                            \
                         nj_field_lookup(vm, cls, fieldname, cap, 0)); \
        return NJ_OK;                                                  \
    }

NJ_M3G_GET(m3g_app_getCompositingMode, NJ_C_APPEAR, "L" NJ_C_COMP ";", "_nj_cm")
NJ_M3G_GET(m3g_app_getPolygonMode,     NJ_C_APPEAR, "L" NJ_C_POLY ";", "_nj_pm")

NJFN(m3g_app_setLayer)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_APPEAR, "_nj_layer", "I", 0),
            NJ_ARG_INT(args, 0));
    return NJ_OK;
}

/* ---- PolygonMode / CompositingMode / Texture2D --------------------- */
NJFN(m3g_poly_setWinding)
{
    nj_s4 w = NJ_ARG_INT(args, 0);

    /*
     * 168 and 169, as the JSR 184 class definition says.  This check used to
     * demand 16896 and 16897, which is what I wrote down from memory; the
     * corpus title that calls setWinding passes the correct value and was
     * rejected for it, so the wrong numbers were ours, not the game's.
     */
    if (w != 168 && w != 169) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "a winding is WINDING_CCW (168) or WINDING_CW (169)");
    }
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_POLY, "_nj_winding", "I", 0), w);
    return NJ_OK;
}

/*
 * Culling.  JSR 184 fixes the three values (CULL_BACK 160, CULL_FRONT 161,
 * CULL_NONE 162 - the same numbers m3g_core.h in the reference implementation
 * defines) and PolygonMode.setCulling(I)V is called by a corpus title that
 * would otherwise not start at all.  The class constants used to say NONE 160
 * and BACK 161, which is the pair swapped: a MIDlet asking for no culling got
 * back-face culling instead, and every file-loaded PolygonMode kept the
 * constructor's default because nothing wrote the file's value.
 */
NJFN(m3g_poly_setCulling)
{
    nj_s4 c = NJ_ARG_INT(args, 0);

    if (c != 160 && c != 161 && c != 162) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "culling is CULL_BACK (160), CULL_FRONT (161) or CULL_NONE (162)");
    }
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_POLY, "_nj_culling", "I", 0), c);
    return NJ_OK;
}

NJFN(m3g_poly_getCulling)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_POLY, "_nj_culling", "I", 0));
    return NJ_OK;
}

/* Both entry points store the light and a flat 16-float world transform. */
NJFN(m3g_g3d_setLight);
NJFN(m3g_g3d_addLight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 n = nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_nlights", "I"));
    nj_value set_args[4], ignored;
    nj_status st;

    memset(set_args, 0, sizeof(set_args));
    set_args[0].r = self;
    set_args[1].i = n;
    set_args[2].r = NJ_ARG_REF(args, 0);
    set_args[3].r = NJ_ARG_REF(args, 1);
    st = m3g_g3d_setLight(vm, th, set_args + 1, &ignored);
    if (st != NJ_OK) { return st; }
    ret->i = n;
    return NJ_OK;
}

NJFN(m3g_g3d_resetLights)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_G3D, "_nj_nlights", "I", 0), 0);
    return NJ_OK;
}

NJFN(m3g_poly_setPersp)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_POLY, "_nj_persp", "Z", 0),
            NJ_ARG_INT(args, 0) ? 1 : 0);
    return NJ_OK;
}

#define NJ_M3G_INT_SET(fn, cls, fieldname)                             \
    NJFN(fn)                                                           \
    {                                                                  \
        nj_iput(vm, NJ_THIS(args),                                     \
                nj_field_lookup(vm, cls, fieldname, "I", 0),           \
                NJ_ARG_INT(args, 0));                                  \
        return NJ_OK;                                                  \
    }

NJ_M3G_INT_SET(m3g_comp_setBlending, NJ_C_COMP, "_nj_blend")
NJ_M3G_INT_SET(m3g_comp_setDepthTest, NJ_C_COMP, "_nj_dtest")
NJ_M3G_INT_SET(m3g_comp_setDepthWrite, NJ_C_COMP, "_nj_dwrite")
NJ_M3G_INT_SET(m3g_tex_setBlending, NJ_C_TEX2D, "_nj_blend")

NJFN(m3g_comp_getBlending)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_COMP, "_nj_blend", "I", 0));
    return NJ_OK;
}

NJFN(m3g_comp_setAlphaThreshold)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_COMP, "_nj_athresh", "I", 0),
            f2bits(NJ_ARG_FLOAT(args, 0)));
    return NJ_OK;
}

/*
 * VertexArray, from 急速公路狂飙－新年版_84: the corpus asked for
 * VertexArray(int,int,int) and nothing else, so that is what is here, plus the
 * three accessors that read back what the constructor was told.  Guessing at
 * the rest of the class would be inventing an API instead of implementing one.
 */
NJFN(m3g_varr_init)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VARR, "_nj_numVerts", "I", 0),
            NJ_ARG_INT(args, 0));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VARR, "_nj_numComp", "I", 0),
            NJ_ARG_INT(args, 1));
    /*
     * The third argument is the component SIZE in bytes, not the type: the
     * reference implementation's signature is VertexArray(int numVertices, int
     * numComponents, int componentSize), and getComponentType() answers the
     * type that size implies - BYTE (0), SHORT (1) or FIXED (2).  Every
     * collected title passes 2, which is what a 16-bit vertex component is.
     */
    {
        nj_s4 size = NJ_ARG_INT(args, 2);
        nj_s4 type = (size <= 1) ? 0 : (size == 2) ? 1 : 2;

        nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VARR, "_nj_compSize", "I", 0),
                size);
        nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VARR, "_nj_ctype", "I", 0),
                type);
    }
    return NJ_OK;
}

#define NJ_M3G_VARR_GET(fn, field)                                            \
    NJFN(fn)                                                                  \
    {                                                                         \
        ret->i = nj_field_read_int(vm, NJ_THIS(args),                         \
                                   nj_field_lookup(vm, NJ_C_VARR, field,      \
                                                   "I", 0));                  \
        return NJ_OK;                                                         \
    }

/* Vertex data belongs to the VertexArray; callers may reuse their buffers. */
static nj_status m3g_varr_set_values(nj_vm *vm, nj_ref self, nj_ref src,
                                    nj_s4 first, nj_s4 count, int bytes)
{
    nj_s4 vertices = nj_iget(vm, self,
        nj_field_lookup(vm, NJ_C_VARR, "_nj_numVerts", "I", 0));
    nj_s4 comp = nj_iget(vm, self,
        nj_field_lookup(vm, NJ_C_VARR, "_nj_numComp", "I", 0));
    nj_field *field = nj_field_lookup(vm, NJ_C_VARR, "_nj_data", "[S", 0);
    nj_ref dst;
    nj_s4 i, total;

    if (!src) {
        NJ_THROW(vm, "java/lang/NullPointerException", "null vertex values");
    }
    if (comp < 1 || comp > 4 || first < 0 || count < 0 ||
        first > vertices || count > vertices - first ||
        (nj_u8)count * (nj_u8)comp > (nj_u8)nj_array_length(src)) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException", "invalid vertex range");
    }
    /*
     * The backing store holds numVertices * numComponents shorts.  Both are
     * ints from Java, so a 32-bit product wraps: VertexArray(0x40000000, 4, 2)
     * would ask for a zero-length array and then write past it.  Bound the
     * element count in 64 bits first, and refuse a store this runtime cannot
     * allocate instead of corrupting the heap.
     */
    if (vertices < 0 ||
        (nj_u8)(nj_u4)vertices * (nj_u8)(nj_u4)comp > (nj_u8)0x7FFFFFFFu) {
        return nj_throw_oom(vm);
    }
    dst = nj_rget(vm, self, field);
    if (!dst) {
        dst = nj_short_array_new(vm, (nj_u4)((nj_u8)(nj_u4)vertices *
                                             (nj_u8)(nj_u4)comp));
        if (!dst) { return nj_throw_oom(vm); }
        nj_rput(vm, self, field, dst);
    }
    total = count * comp;
    for (i = 0; i < total; i++) {
        ((nj_s2 *)nj_array_data(dst))[first * comp + i] = bytes
            ? (nj_s2)((const nj_s1 *)nj_array_data(src))[i]
            : ((const nj_s2 *)nj_array_data(src))[i];
    }
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VARR, "_nj_first", "I", 0), 0);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VARR, "_nj_count", "I", 0), vertices);
    return NJ_OK;
}
NJFN(m3g_varr_set_short)
{
    return m3g_varr_set_values(vm, NJ_THIS(args), NJ_ARG_REF(args, 2),
                              NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1), 0);
}

NJ_M3G_VARR_GET(m3g_varr_getVertexCount,    "_nj_numVerts")
NJ_M3G_VARR_GET(m3g_varr_getComponentCount, "_nj_numComp")
NJ_M3G_VARR_GET(m3g_varr_getComponentSize,  "_nj_compSize")

/*
 * Shading.  JSR 184 fixes the two values - SHADE_FLAT 164, SHADE_SMOOTH 165 -
 * and 剑灵－古剑魂梦 calls setShading() during start-up, so without this the
 * title never gets to its first frame.  getShading() comes along because a
 * value that can be set but not read is a value the caller cannot check.
 */
NJFN(m3g_poly_setShading)
{
    nj_s4 sh = NJ_ARG_INT(args, 0);

    if (sh != 164 && sh != 165) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "shading is SHADE_FLAT (164) or SHADE_SMOOTH (165)");
    }
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_POLY, "_nj_shading", "I", 0), sh);
    return NJ_OK;
}

NJFN(m3g_poly_getShading)
{
    ret->i = nj_field_read_int(vm, NJ_THIS(args),
                               nj_field_lookup(vm, NJ_C_POLY, "_nj_shading",
                                               "I", 0));
    return NJ_OK;
}

/* Two-sided lighting, from 急速公路狂飙－新年版_84.  A boolean with no
 * validation to get wrong: store it and read it back. */
NJFN(m3g_poly_setTwoSided)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_POLY, "_nj_twosided", "Z", 0),
            NJ_ARG_INT(args, 0) ? 1 : 0);
    return NJ_OK;
}

NJFN(m3g_poly_getTwoSided)
{
    ret->i = nj_field_read_int(vm, NJ_THIS(args),
                               nj_field_lookup(vm, NJ_C_POLY, "_nj_twosided",
                                               "Z", 0)) ? 1 : 0;
    return NJ_OK;
}

NJFN(m3g_tex_setImage)
{
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_TEX2D, "_nj_img",
                            "L" NJ_C_IMAGE2D ";", 0),
            NJ_ARG_REF(args, 0));
    return NJ_OK;
}

/* Texture2D(Image2D) is the whole of the constructor: it stores the image,
 * which is exactly what setImage() does, so share the one implementation
 * rather than writing the same field store twice. */
NJFN(m3g_tex2d_init)
{
    return m3g_tex_setImage(vm, th, args, ret);
}

/*
 * Filtering, from 急速公路狂飙－新年版_84.  Both arguments are stored as given:
 * this module does not rasterise, so nothing consumes them yet, and rejecting a
 * value here would turn "we do not use it" into "your title does not start".
 * The constants belong to a step that renders, and guessing them now would be
 * a guess with a failure mode of its own.
 */
NJFN(m3g_tex_setFiltering)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_TEX2D, "_nj_filtLevel", "I", 0),
            NJ_ARG_INT(args, 0));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_TEX2D, "_nj_filtImage", "I", 0),
            NJ_ARG_INT(args, 1));
    return NJ_OK;
}

NJFN(m3g_tex_getImage)
{
    ret->r = nj_rget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_TEX2D, "_nj_img",
                                     "L" NJ_C_IMAGE2D ";", 0));
    return NJ_OK;
}

NJFN(m3g_tex_getFiltering)
{
    ret->i = nj_field_read_int(vm, NJ_THIS(args),
                               nj_field_lookup(vm, NJ_C_TEX2D, "_nj_filtLevel",
                                               "I", 0));
    return NJ_OK;
}

NJFN(m3g_tex_setWrapping)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_TEX2D, "_nj_wrapS", "I", 0),
            NJ_ARG_INT(args, 0));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_TEX2D, "_nj_wrapT", "I", 0),
            NJ_ARG_INT(args, 1));
    return NJ_OK;
}

/* ---- Sprite3D ------------------------------------------------------ */
/*
 * A Sprite3D is an image with an appearance, anchored at its node's origin.
 * A new image resets the crop to its full extent.  The raster path uses the
 * same fields for API-created Sprite3D nodes and the loader's Sprite alias.
 */
NJFN(m3g_sprite_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref image = NJ_ARG_REF(args, 1);

    if (!image) {
        NJ_THROW(vm, "java/lang/NullPointerException", "Sprite3D image");
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropX", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropY", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropW", "I"),
            nj_iget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I")));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropH", "I"),
            nj_iget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I")));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_scaled", "Z"),
            NJ_ARG_INT(args, 0) ? 1 : 0);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_img",
                              "L" NJ_C_IMAGE2D ";"), NJ_ARG_REF(args, 1));
    nj_rput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_app",
                              "L" NJ_C_APPEAR ";"), NJ_ARG_REF(args, 2));
    return NJ_OK;
}

NJFN(m3g_sprite_setImage)
{
    nj_ref self = NJ_THIS(args), image = NJ_ARG_REF(args, 0);

    if (!image) {
        NJ_THROW(vm, "java/lang/NullPointerException", "Sprite3D image");
    }
    nj_rput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_img",
                             "L" NJ_C_IMAGE2D ";"), image);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropX", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropY", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropW", "I"),
            nj_iget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I")));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropH", "I"),
            nj_iget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I")));
    return NJ_OK;
}

NJFN(m3g_sprite_setAppearance)
{
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_SPRITE3D, "_nj_app",
                            "L" NJ_C_APPEAR ";", 0),
            NJ_ARG_REF(args, 0));
    return NJ_OK;
}

/* ---- Mesh ---------------------------------------------------------- */
NJFN(m3g_mesh_setAppearance)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 index = NJ_ARG_INT(args, 0);
    nj_ref vec = nj_rget(vm, self, nj_field_lookup(vm, NJ_C_MESH, "_nj_subs",
                                                   "L" NJ_C_VECTOR ";", 0));
    nj_value a[5];
    nj_ref ap = NJ_ARG_REF(args, 1);

    if (index < 0) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException", "negative submesh");
    }
    /*
     * A Mesh's submesh count is fixed when it is constructed (the file loader
     * fills it the same way), so an appearance can only be set for a submesh
     * that exists.  The growth paths below used to size the Vector from the
     * caller's index with no upper bound: Integer.MAX_VALUE asked for a
     * two-billion element Vector - an out-of-memory throw at best, a
     * wrap-around loop at worst - instead of the specified exception.
     */
    {
        nj_s4 count = get_submesh_count(vm, self);
        if (count > 0 ? index >= count : index != 0) {
            NJ_THROW(vm, "java/lang/IndexOutOfBoundsException",
                     "invalid submesh");
        }
    }
    if (!vec) {
        nj_s4 i;
        vec = nj_object_new(vm, NJ_C_VECTOR);
        if (!vec) {
            return nj_throw_oom(vm);
        }
        nj_call(vm, vec, NJ_C_VECTOR, "<init>", "()V", NULL, NULL);
        nj_rput(vm, self, nj_field_lookup(vm, NJ_C_MESH, "_nj_subs",
                                          "L" NJ_C_VECTOR ";", 0), vec);
        set_submesh_count(vm, self, 0);
        for (i = 0; i <= index; i++) {
            a[0].r = 0;
            if (nj_call(vm, vec, NJ_C_VECTOR, "addElement",
                        "(Ljava/lang/Object;)V", a, NULL) != NJ_OK) {
                return NJ_ERR;
            }
        }
    }
    {
        nj_value n;
        if (nj_call(vm, vec, NJ_C_VECTOR, "size", "()I", NULL, &n) != NJ_OK) {
            return NJ_ERR;
        }
        while (n.i <= index) {
            a[0].r = 0;
            if (nj_call(vm, vec, NJ_C_VECTOR, "addElement",
                        "(Ljava/lang/Object;)V", a, NULL) != NJ_OK) {
                return NJ_ERR;
            }
            n.i++;
        }
    }
    /*
     * The object is argument 0 and the index argument 1, and the two must be
     * written into the slot their type belongs to: a slot is one union, so
     * writing the index into a[0].i makes the callee read a null object (or a
     * pointer made of an integer) and the appearance into a[1].r makes it read
     * an index out of the pointer's low half - which is how setAppearance()
     * came to throw ArrayIndexOutOfBoundsException on a one-element vector.
     */
    a[0].r = ap;
    a[1].i = index;
    if (nj_call(vm, vec, NJ_C_VECTOR, "setElementAt",
                "(Ljava/lang/Object;I)V", a, NULL) != NJ_OK) {
        return NJ_ERR;
    }
    {
        nj_value n;
        if (nj_call(vm, vec, NJ_C_VECTOR, "size", "()I", NULL, &n) == NJ_OK) {
            set_submesh_count(vm, self, n.i);
        }
    }
    return NJ_OK;
}

NJFN(m3g_mesh_getAppearance)
{
    nj_ref vec = nj_rget(vm, NJ_THIS(args), nj_field_lookup(vm, NJ_C_MESH,
                                                            "_nj_subs",
                                                            "L" NJ_C_VECTOR ";", 0));
    nj_value a[5], n;

    if (!vec) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException", "no submeshes");
    }
    a[0].i = NJ_ARG_INT(args, 0);
    if (nj_call(vm, vec, NJ_C_VECTOR, "elementAt", "(I)Ljava/lang/Object;",
                a, &n) != NJ_OK) {
        return NJ_ERR;
    }
    ret->r = n.r;
    return NJ_OK;
}

NJFN(m3g_mesh_getSubmeshCount)
{
    ret->i = get_submesh_count(vm, NJ_THIS(args));
    return NJ_OK;
}

NJFN(m3g_mesh_getVertexBuffer)
{
    ret->r = nj_rget(vm, NJ_THIS(args), nj_field_lookup(vm, NJ_C_MESH, "_nj_vb",
                                                        "L" NJ_C_VBUF ";", 0));
    return NJ_OK;
}

NJFN(m3g_mesh_getIndexBuffer)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 index = NJ_ARG_INT(args, 0);
    nj_ref ibs = nj_rget(vm, self, nj_field_lookup(vm, NJ_C_MESH, "_nj_ibs",
                                                "[L" NJ_C_IBUF ";", 0));
    if (index < 0 || index >= get_submesh_count(vm, self)) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException", "invalid submesh");
    }
    ret->r = ibs ? nj_array_get_ref(ibs, (nj_u4)index) :
        nj_rget(vm, self, nj_field_lookup(vm, NJ_C_MESH, "_nj_ib",
                                       "L" NJ_C_IBUF ";", 0));
    return NJ_OK;
}

NJFN(m3g_mesh_setVertexBuffer)
{
    nj_rput(vm, NJ_THIS(args), nj_field_lookup(vm, NJ_C_MESH, "_nj_vb",
                                               "L" NJ_C_VBUF ";", 0),
            NJ_ARG_REF(args, 0));
    return NJ_OK;
}

/* ---- Loader -------------------------------------------------------- */
/*
 * Loader.load(String name).
 *
 * There is no .m3g object parser yet, so this cannot hand back a scene graph.
 * What it CAN do - and did not do before - is find the resource and say what
 * it found.  "no such resource" and "found 41280 bytes and cannot parse them"
 * are different answers, and only the first one is about the MIDlet's own
 * packaging; reporting both as the same IOException sends anyone reading the
 * log looking for a missing file that is right there.
 *
 * Returning an empty array instead was rejected: the JSR's own answer for
 * "could not load" is IOException, every title already has to handle it, and
 * an empty array puts a null World in the scene graph that fails somewhere far
 * from the cause.
 */
/*
 * The M3G file identifier, all twelve bytes of it.
 *
 * From the JSR 184 reference loader, which spells it out as the byte array
 * {-85, 74, 83, 82, 49, 56, 52, -69, 13, 10, 26, 10} - that is
 * AB 4A 'J' 'S' 'R' '1' '8' '4' BB 0D 0A 1A 0A, and it is exactly what
 * 毁灭战士3_10598 ships in mars/mar.m3g:
 *
 *     $ unzip -p 毁灭战士3_10598.jar mars/mar.m3g | head -c 16 | xxd
 *     00000000: ab4a 5352 3138 34bb 0d0a 1a0a 005f 0000  .JSR184......_..
 *
 * An earlier revision checked only the first two bytes; that was a guess made
 * before this evidence existed.  Twelve is the number, and the reference
 * implementation parses the object section in native code, so the layout
 * beyond this identifier is not recoverable from its Java source either.
 */
static const unsigned char NJ_M3G_FILE_ID[12] = {
    0xABu, 0x4Au, 0x53u, 0x52u, 0x31u, 0x38u, 0x34u, 0xBBu,
    0x0Du, 0x0Au, 0x1Au, 0x0Au
};

static int m3g_has_file_id(const unsigned char *b, nj_u4 len)
{
    int i;

    if (!b || len < (nj_u4)sizeof(NJ_M3G_FILE_ID)) {
        return 0;
    }
    for (i = 0; i < (int)sizeof(NJ_M3G_FILE_ID); i++) {
        if (b[i] != NJ_M3G_FILE_ID[i]) {
            return 0;
        }
    }
    return 1;
}

/* the class an object type maps to; defined with the other tables below */
static const char *m3g_class_of(nj_u1 type);

/*
 * Give every Group the children the file names, and set their parent.
 *
 * This is a function of its own rather than a loop inside the loader so that a
 * test can reach it: the loader needs a real .m3g inside a real MIDlet suite,
 * which a unit test cannot build, while this needs only an object table and
 * the array the loader is filling.
 *
 * The parent IS set, and that is what lets Object3D.find() walk to these
 * children - without the link a game looking a node up by userID gets null and
 * then calls addChild(null).  It is only safe because m3g_addChild()
 * recognises a node that is already in the vector, so the game's own
 * addChild() for the same node adopts it and returns.
 */
/*
 * Resolving a child reference.
 *
 * A reference in a Group or a World can be read two ways, and both are in the
 * corpus: as an index into the object table, or as the userID the file gave
 * the object.  The index reading is the one the format defines and the one
 * that fits 92% of the 4326 references in the collected titles, so it is tried
 * first - but a list that resolves to the group ITSELF is not being read the
 * way its file meant it (a node cannot be its own child), and for those the
 * file's own userIDs are the reading that makes sense.  毁灭战士3_10598 is one:
 * its World names 13, 14 and 15, which are the userIDs of its camera, its
 * light and its mesh, and reading them as indices would name the light, the
 * mesh and the World itself.
 */
/*
 * How one file numbers its references.
 *
 * All three are in the corpus.  Most files index the object table the way the
 * format defines it, where the first object is 1 (0 is null).  Some index it
 * from 0 instead, and some name objects by the userID the file gave them -
 * 毁灭战士3_10598 does: its World says 13, 14, 15, which are the userIDs of its
 * camera, light and mesh, while reading them as indices names the light, the
 * mesh and the World itself.  A file that says a group is its own child is not
 * being read the way it meant, so a reading is only used when every reference
 * in the list lands on a node and never on the group itself.
 */
#define M3G_REF_ONE   0
#define M3G_REF_ZERO  1
#define M3G_REF_UID   2
/*
 * The reading every file in the corpus actually uses.
 *
 * A Group or a Mesh names another object by a number that is TWO ahead of the
 * object's place in the file: the VertexBuffer, TriangleStripArray and
 * Appearance a Mesh names are at value - 2, and a World's children are its
 * group, its light and its mesh the same way.  Checked over the 2,606 Meshes
 * in the 975 .m3g files the corpus ships: reading them as value - 2 puts all
 * 2,606 vertex buffers on a VertexBuffer, all 2,606 index buffers on a
 * TriangleStripArray and all 2,606 appearances on an Appearance, while the
 * format's own one-based reading fits 629 and a zero-based one 528.  The same
 * offset is what makes a World's child list name nodes.
 */
#define M3G_REF_TWO   3

static int m3g_is_a(nj_vm *vm, nj_ref o, const char *cls)
{
    nj_class *want = nj_class_lookup(vm, cls);
    return (o != 0 && want != NULL && nj_class_is_subclass_of(o->cls, want));
}

static int m3g_is_node(nj_vm *vm, nj_ref o)
{
    return m3g_is_a(vm, o, NJ_C_NODE);
}

static nj_ref m3g_by_user_id(nj_vm *vm, nj_ref arr, nj_u4 nobj, nj_u4 id)
{
    nj_field *uf = nj_field_lookup(vm, NJ_C_O3D, "_nj_userID", "I", 0);
    nj_u4 k;

    if (!uf) {
        return 0;
    }
    for (k = 1u; k <= nobj; k++) {
        nj_ref o = nj_array_get_ref(arr, k);
        if (o && nj_iget(vm, o, uf) == (nj_s4)id) {
            return o;
        }
    }
    return 0;
}

static nj_ref m3g_resolve_ref(nj_vm *vm, nj_ref arr, nj_u4 nobj, nj_ref self,
                              nj_u4 r, int mode)
{
    nj_ref ch;

    if (r == 0u) {
        return 0;
    }
    if (mode == M3G_REF_UID) {
        ch = m3g_by_user_id(vm, arr, nobj, r);
    } else if (mode == M3G_REF_ZERO) {
        ch = (r + 1u <= nobj) ? nj_array_get_ref(arr, r + 1u) : 0;
    } else if (mode == M3G_REF_TWO) {
        /* object r - 2 of the file, which is table slot r - 1 (slot 0 is
           unused, slot i + 1 holds object i) */
        ch = (r >= 1u && r - 1u <= nobj) ? nj_array_get_ref(arr, r - 1u) : 0;
    } else {
        ch = (r <= nobj) ? nj_array_get_ref(arr, r) : 0;
    }
    if (!ch || ch == self) {
        return 0;
    }
    return ch;
}

static int m3g_list_resolves(nj_vm *vm, nj_ref arr, nj_u4 nobj, nj_ref self,
                             const nj_m3g_object *ob, int mode)
{
    nj_u4 k;

    for (k = 0u; k < ob->fields.nrefs; k++) {
        nj_u4 r = ob->fields.refs[k];
        nj_ref ch;

        if (r == 0u) {
            continue;
        }
        ch = m3g_resolve_ref(vm, arr, nobj, self, r, mode);
        if (!m3g_is_node(vm, ch)) {
            return 0;
        }
    }
    return 1;
}

/*
 * Which way this file numbers its object references.
 *
 * One file numbers its references one way, so the reading is chosen for the
 * file and not for each list: a list of one child that happens to land on a
 * node under the wrong reading is still the wrong child, and a scene graph
 * built from the wrong children draws the wrong thing instead of nothing.  A
 * reading is used only when every list in the file resolves under it.
 *
 * The loader asks this twice: once to link the children, and once to work out
 * which objects the file's references name at all (the roots).  It was a block
 * inside nj_m3g_link_groups until the roots needed the same answer, and two
 * copies of a rule about an undocumented byte layout is one copy too many.
 */
static int m3g_ref_mode_of(nj_vm *vm, const nj_m3g_object *objs, nj_u4 nobj,
                           nj_ref arr)
{
    int m;

    for (m = M3G_REF_TWO; m >= M3G_REF_ONE; m--) {
        nj_u4 j;
        int all = 1;
        for (j = 0u; j < nobj && all; j++) {
            nj_ref gj;
            if (objs[j].type != NJ_M3G_T_GROUP &&
                objs[j].type != NJ_M3G_T_WORLD) {
                continue;
            }
            if (objs[j].fields.nrefs_total == 0u) {
                continue;
            }
            gj = nj_array_get_ref(arr, j + 1u);
            if (gj && !m3g_list_resolves(vm, arr, nobj, gj, &objs[j], m)) {
                all = 0;
            }
        }
        if (all) {
            return m;
        }
    }
    return -1;
}

/*
 * Remember that some object's reference names the object a reference value
 * stands for, under the reading this file uses.
 *
 * The mark is by the file's own object number, which is what the table handed
 * to the loader is indexed by (slot i + 1 holds object i).  A value that names
 * nothing - the format's 0, or a number past the last object - marks nothing,
 * which is the honest answer for a reference the file itself cannot resolve.
 *
 * Two values are deliberately not marks:
 *
 *  - A reference from an object to itself.  Reachability is what decides
 *    whether an object is a root, and a self-loop would make any object with
 *    one unrooted.  Two corpus files do exactly this: their World's trailing
 *    pair reads back as camera 0 and background = the World's own number,
 *    which is not a background any renderer could draw.
 *  - A reference to a World.  A World is the top of a scene graph: nothing in
 *    the format can hold it, Loader.load() is how a title gets hold of it, and
 *    a title that finds it missing can only fail.  Reading a file's World out
 *    of its own speculative trailing fields is a risk with no upside.
 */
static void m3g_mark_ref(nj_u1 *is_ref, const nj_m3g_object *objs, nj_u4 nobj,
                         int mode, nj_u4 r, nj_u4 self)
{
    nj_u4 index;

    if (r == 0u) {
        return;
    }
    if (mode == M3G_REF_UID) {
        nj_u4 j;
        for (j = 0u; j < nobj; j++) {
            if (objs[j].fields.user_id == r && j + 1u != self &&
                objs[j].type != NJ_M3G_T_WORLD) {
                is_ref[j + 1u] = 1u;
            }
        }
        return;
    }
    if (mode == M3G_REF_TWO) {
        if (r < 1u) {
            return;
        }
        index = r - 1u;
    } else {
        index = (mode == M3G_REF_ZERO) ? r + 1u : r;
    }
    if (index >= 1u && index <= nobj && index != self &&
        objs[index - 1u].type != NJ_M3G_T_WORLD) {
        is_ref[index] = 1u;
    }
}

nj_status nj_m3g_link_groups(nj_vm *vm, const nj_m3g_object *objs, nj_u4 nobj,
                             nj_ref arr)
{
    nj_u4 i;
    int file_mode;

    if (!vm || !objs || !arr) {
        return NJ_ERR_STATE;
    }
    file_mode = m3g_ref_mode_of(vm, objs, nobj, arr);
    for (i = 0u; i < nobj; i++) {
        nj_ref g, kids;
        nj_u4 k, total;
        int mode;

        if (objs[i].type != NJ_M3G_T_GROUP &&
            objs[i].type != NJ_M3G_T_WORLD) {
            continue;
        }
        if (objs[i].type == NJ_M3G_T_GROUP && objs[i].fields.nrefs == 0u) {
            continue;
        }
        g = nj_array_get_ref(arr, i + 1u);
        if (!g) { continue; }
        kids = nj_rget(vm, g, nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                              "L" NJ_C_VECTOR ";", 0));
        if (!kids) {
            nj_value vn;
            kids = nj_object_new(vm, NJ_C_VECTOR);
            if (!kids) { continue; }
            kids = nj_root(vm, kids);
            nj_call(vm, kids, NJ_C_VECTOR, "<init>", "()V", NULL, &vn);
            nj_rput(vm, g, nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                           "L" NJ_C_VECTOR ";", 0), kids);
        }
        /*
         * The file's own reading, or - for a file whose lists disagree with
         * each other - the reading that describes THIS list, preferring the
         * format's own index reading.
         */
        mode = (file_mode >= 0) ? file_mode : M3G_REF_ONE;
        if (!m3g_list_resolves(vm, arr, nobj, g, &objs[i], mode)) {
            if (m3g_list_resolves(vm, arr, nobj, g, &objs[i], M3G_REF_ZERO)) {
                mode = M3G_REF_ZERO;
            } else if (m3g_list_resolves(vm, arr, nobj, g, &objs[i],
                                         M3G_REF_UID)) {
                mode = M3G_REF_UID;
            }
        }
        /*
         * nrefs_total is how many the file named and nrefs is how many fitted;
         * a caller that predates the overflow array sets only nrefs, and a list
         * that is silently not walked is a group with no children rather than
         * an error, which is the worse of the two failures.
         */
        total = (objs[i].fields.nrefs_total != 0u) ? objs[i].fields.nrefs_total
                                                   : objs[i].fields.nrefs;
        for (k = 0u; k < total; k++) {
            nj_u4 idx = nj_m3g_ref_at(&objs[i].fields, k);
            nj_value va[5], vr;
            nj_ref ch = m3g_resolve_ref(vm, arr, nobj, g, idx, mode);

            if (idx == 0u || !ch || !m3g_is_node(vm, ch)) { continue; }
            nj_rput(vm, ch, nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                            "L" NJ_C_NODE ";", 0), g);
            va[0].r = ch;
            (void)nj_call(vm, kids, NJ_C_VECTOR, "addElement",
                          "(Ljava/lang/Object;)V", va, &vr);
        }
        if (objs[i].type == NJ_M3G_T_WORLD) {
            /*
             * The World's own two references - its active camera and its
             * background - are read with the same reading the children were,
             * and only stored when they really are a Camera and a Background:
             * a title that asks for a camera and is handed a mesh draws
             * nothing and cannot tell why.
             */
            nj_ref cam = m3g_resolve_ref(vm, arr, nobj, g, objs[i].fields.b,
                                         mode);
            nj_ref bg = m3g_resolve_ref(vm, arr, nobj, g, objs[i].fields.c,
                                        mode);

            if (m3g_is_a(vm, cam, NJ_C_CAMERA)) {
                nj_rput(vm, g, nj_field_lookup(vm, NJ_C_WORLD, "_nj_cam",
                                               "L" NJ_C_CAMERA ";", 0), cam);
            }
            if (m3g_is_a(vm, bg, NJ_C_BG)) {
                nj_rput(vm, g, nj_field_lookup(vm, NJ_C_WORLD, "_nj_bg",
                                               "L" NJ_C_BG ";", 0), bg);
            }
        }
    }
    return NJ_OK;
}

/*
 * Give a Mesh the vertex buffer, index buffers and appearances the file names
 * for it.
 *
 * A Mesh in the file is a Node followed by the same three things the Java
 * constructor takes - a VertexBuffer, one IndexBuffer per submesh and one
 * Appearance per submesh - so this is the file's route to what mesh_set_base()
 * builds from code.  Without it a title that loads a model gets a Mesh with a
 * vertex buffer and no submeshes, and the first getAppearance(0) throws
 * IndexOutOfBoundsException: "no submeshes".  3D拉力赛-进化汉化版_6366 stops
 * exactly there, on its way into a race.
 *
 * The references are file indices like every other reference here, so they are
 * resolved with the reading this file uses; a reference that names nothing
 * leaves the submesh out rather than inventing one.
 */
/*
 * This is the mesh half of the linking above, exported for the same reason:
 * a unit test can build an object table and check what a Mesh ends up holding,
 * while the loader it normally runs under needs a real .m3g inside a MIDlet.
 */
nj_status nj_m3g_link_meshes(nj_vm *vm, const nj_m3g_object *objs,
                             nj_u4 nobj, nj_ref arr)
{
    int mode = m3g_ref_mode_of(vm, objs, nobj, arr);
    nj_u4 i;

    if (mode < 0) {
        mode = M3G_REF_TWO;
    }
    for (i = 0u; i < nobj; i++) {
        nj_ref mesh, subs, ibs;
        nj_u4 k, nsub;

        if ((objs[i].type != NJ_M3G_T_MESH &&
             objs[i].type != NJ_M3G_T_SKINNED_MESH) ||
            objs[i].fields.decoded == 0u) {
            continue;
        }
        nsub = objs[i].fields.b;
        mesh = nj_array_get_ref(arr, i + 1u);
        if (!mesh) {
            continue;
        }
        nj_rput(vm, mesh, m3g_fof(vm, NJ_C_MESH, "_nj_vb",
                                  "L" NJ_C_VBUF ";"),
                m3g_resolve_ref(vm, arr, nobj, mesh, objs[i].fields.a, mode));
        ibs = nj_object_array_new(vm, NJ_C_IBUF, nsub);
        if (!ibs) {
            return nj_throw_oom(vm);
        }
        nj_rput(vm, mesh, m3g_fof(vm, NJ_C_MESH, "_nj_ibs",
                                 "[L" NJ_C_IBUF ";"), ibs);
        subs = nj_object_new(vm, NJ_C_VECTOR);
        if (!subs) {
            continue;
        }
        nj_root(vm, subs);
        nj_call(vm, subs, NJ_C_VECTOR, "<init>", "()V", NULL, NULL);
        for (k = 0u; k < nsub; k++) {
            nj_ref ib = m3g_resolve_ref(vm, arr, nobj, mesh,
                                        objs[i].fields.refs[2u * k], mode);
            nj_ref app = m3g_resolve_ref(vm, arr, nobj, mesh,
                                         objs[i].fields.refs[2u * k + 1u], mode);
            nj_value av[1];

            if (k == 0u) {
                nj_rput(vm, mesh, m3g_fof(vm, NJ_C_MESH, "_nj_ib",
                                          "L" NJ_C_IBUF ";"), ib);
            }
            nj_array_set_ref(ibs, k, ib);
            av[0].r = app;
            nj_call(vm, subs, NJ_C_VECTOR, "addElement",
                    "(Ljava/lang/Object;)V", av, NULL);
        }
        nj_rput(vm, mesh, m3g_fof(vm, NJ_C_MESH, "_nj_subs",
                                  "L" NJ_C_VECTOR ";"), subs);
        nj_iput(vm, mesh, m3g_fof(vm, NJ_C_MESH, "_nj_nsub", "I"),
                (nj_s4)nsub);
        if (objs[i].type == NJ_M3G_T_SKINNED_MESH) {
            const nj_m3g_fields *f = &objs[i].fields;
            nj_ref skel = f->c ? m3g_resolve_ref(vm, arr, nobj, mesh,
                                                 f->c, mode) : 0;

            /*
             * The skeleton belongs to the mesh, not to whatever group the
             * file's child lists happen to have put it in: JSR 184 makes the
             * mesh its parent, which is also what makes the bone chains share
             * the mesh's root and lets the renderer compute bone -> mesh
             * transforms.  A skeleton that already has a parent is left
             * where the file put it.
             */
            if (skel && m3g_is_a(vm, skel, NJ_C_GROUP)) {
                nj_field *pf = nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                               "L" NJ_C_NODE ";", 0);

                nj_rput(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_skeleton",
                                          "L" NJ_C_GROUP ";"), skel);
                if (pf && !nj_rget(vm, skel, pf)) {
                    nj_rput(vm, skel, pf, mesh);
                }
            }
            if (f->extra) {
                nj_u4 b, ntr = f->d;

                for (b = 0u; b < ntr; b++) {
                    const nj_u4 *rec = f->extra + (nj_size)b * 4u;
                    nj_ref bone = m3g_resolve_ref(vm, arr, nobj, mesh,
                                                  rec[0], mode);
                    nj_value av[4];

                    if (!bone || !m3g_is_a(vm, bone, NJ_C_NODE)) {
                        continue;   /* a dangling bone keeps the bind pose */
                    }
                    av[0].r = bone;
                    av[1].i = (nj_s4)rec[3];   /* weight */
                    av[2].i = (nj_s4)rec[1];   /* firstVertex */
                    av[3].i = (nj_s4)rec[2];   /* vertexCount */
                    if (nj_call(vm, mesh, NJ_C_SKIN, "addTransform",
                                "(L" NJ_C_NODE ";III)V", av, NULL) != NJ_OK) {
                        (void)nj_take_exception(vm);
                    }
                }
            }
        }
    }
    return NJ_OK;
}


/*
 * The geometry half of the linking: what a Mesh's vertex buffer points at, and
 * what a strip array holds.
 *
 * A VertexBuffer names its VertexArrays (positions, normals, colors, texture
 * coordinates) and carries the scale and bias the components were quantised
 * with; a TriangleStripArray holds indices and strip lengths.  Without this a
 * Mesh has a vertex buffer with nothing in it, and a rasteriser asked to draw
 * it draws nothing at all - which is exactly what the 3D area of a title did
 * before this existed.
 *
 * The indices are copied out of the section buffer here, for the same reason
 * the VertexArray components are: by the time anything draws, those bytes are
 * gone.  The floats travel as bit patterns in the reference slots from
 * NJ_M3G_MAX_REFS - 4 up, which the roots pass never looks at.
 */
/*
 * Move the scalars and the references a decoded object carries into the Java
 * object that stands for it.
 *
 * The loader decodes a whole file before any Java object exists, so the two
 * halves meet here.  Without this step an Appearance is an empty box: the
 * rasteriser finds no material (and paints everything white), no polygon mode
 * (and culls by its own default) and no texture.  References go through
 * m3g_resolve_ref() so they follow the file's own numbering.
 */
nj_status nj_m3g_link_misc(nj_vm *vm, const nj_m3g_object *objs, nj_u4 nobj,
                           nj_ref arr)
{
    int mode = m3g_ref_mode_of(vm, objs, nobj, arr);
    nj_u4 i;

    if (mode < 0) {
        mode = M3G_REF_TWO;
    }
    for (i = 0u; i < nobj; i++) {
        const nj_m3g_fields *f = &objs[i].fields;
        nj_ref o = nj_array_get_ref(arr, i + 1u);

        if (f->decoded == 0u || !o) {
            continue;
        }
        switch (objs[i].type) {
        case NJ_M3G_T_APPEARANCE: {
            static const char *names[6] = { "_nj_cm", "_nj_fog", "_nj_pm",
                                            "_nj_mat", "_nj_tex0", "_nj_tex1" };
            static const char *descs[6] = {
                "L" NJ_C_COMP ";", "L" NJ_C_FOG ";", "L" NJ_C_POLY ";",
                "L" NJ_C_MAT ";", "L" NJ_C_TEX2D ";", "L" NJ_C_TEX2D ";"
            };
            nj_u4 k;

            nj_iput(vm, o, m3g_fof(vm, NJ_C_APPEAR, "_nj_layer", "I"),
                    (nj_s4)f->a);
            for (k = 0u; k < f->nrefs && k < 6u; k++) {
                nj_ref r = m3g_resolve_ref(vm, arr, nobj, o, f->refs[k],
                                           mode);

                if (r) {
                    nj_rput(vm, o, m3g_fof(vm, NJ_C_APPEAR, names[k],
                                           descs[k]), r);
                }
            }
            break;
        }
        case NJ_M3G_T_IMAGE2D: {
            /*
             * The pixels are handed to the Java object as RGBA, whatever the
             * file's own format was, because that is the shape the texture
             * sampler reads.  A paletted image is expanded through its
             * palette on the way.
             */
            nj_u4 w = f->b, h = f->c, pal = f->d;
            nj_u4 bpp = m3g_image_bpp(f->a);
            /*
             * The payload is a file, so w and h come from bytes we did not
             * write.  Compute the pixel count in 64 bits first: a wrapped
             * 32-bit product would pass the 4096x4096 cap and plan an array
             * smaller than the copy that follows.
             */
            nj_u8 wnh = (nj_u8)w * (nj_u8)h;
            nj_u4 n = (wnh > 4096u * 4096u) ? 0u : (nj_u4)wnh;
            nj_u1 *dst;
            nj_ref px;
            nj_u4 k;

            if (n == 0u || f->data == NULL || f->data_len < pal) {
                break;
            }
            px = nj_array_new(vm, "B", n * 4u);
            if (!px) {
                break;
            }
            nj_root(vm, px);
            dst = (nj_u1 *)nj_array_data(px);
            if (pal > 0u) {
                m3g_expand_palette(f->data + pal + 4u, n, f->data, bpp,
                                   pal / bpp, f->a, dst);
            } else {
                for (k = 0u; k < n; k++) {
                    m3g_image_texel(f->a, f->data + (nj_size)k * bpp, dst + k * 4u);
                }
            }
            nj_iput(vm, o, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_fmt", "I"), 100);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"), (nj_s4)w);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"), (nj_s4)h);
            nj_rput(vm, o, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B"), px);
            break;
        }
        case NJ_M3G_T_MATERIAL:
            nj_iput(vm, o, m3g_fof(vm, NJ_C_MAT, "_nj_c_amb", "I"), (nj_s4)f->a);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_MAT, "_nj_c_dif", "I"), (nj_s4)f->b);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_MAT, "_nj_c_emi", "I"), (nj_s4)f->c);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_MAT, "_nj_c_spec", "I"), (nj_s4)f->d);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_MAT, "_nj_shininess", "F"),
                    (nj_s4)f2bits(f->f[0]));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_MAT, "_nj_vcolor", "Z"),
                    (f->f[1] != 0.0f) ? 1 : 0);
            break;
        case NJ_M3G_T_POLYGON_MODE:
            /*
             * The three enumerations the file carries.  Nothing used to write
             * them, so every loaded PolygonMode kept the constructor's default
             * - back-face culling - even when the file asked for CULL_NONE,
             * which is what the rally title's twelve PolygonModes all ask for
             * (culling 162, shading 165, winding 168).  A byte of zero means
             * the file did not set that field, and the default stands.
             */
            if (f->a != 0u) {
                nj_iput(vm, o, m3g_fof(vm, NJ_C_POLY, "_nj_culling", "I"),
                        (nj_s4)f->a);
            }
            if (f->b != 0u) {
                nj_iput(vm, o, m3g_fof(vm, NJ_C_POLY, "_nj_shading", "I"),
                        (nj_s4)f->b);
            }
            if (f->c != 0u) {
                nj_iput(vm, o, m3g_fof(vm, NJ_C_POLY, "_nj_winding", "I"),
                        (nj_s4)f->c);
            }
            /*
             * The three booleans that follow the enumerations.  A file object
             * never runs the class constructor, so "keep the defaults" means
             * writing the specification's values, not leaving the fields at
             * the zero an object allocation starts from - perspective
             * correction defaults to true.
             *
             * Two-sided lighting is the one the corpus exercises: 43
             * PolygonModes across six titles ask for it (the two rally
             * titles, Colin McRae, Counter-Strike, the zombie shooter and the
             * Bluetooth 3D fighter).  The renderer consumes the flag; local
             * camera lighting has no implementation and the rasteriser is
             * always perspective correct, so those two are state only.
             */
            if (f->d != 0u) {
                nj_iput(vm, o, m3g_fof(vm, NJ_C_POLY, "_nj_twosided", "Z"),
                        (f->f[0] != 0.0f) ? 1 : 0);
                nj_iput(vm, o, m3g_fof(vm, NJ_C_POLY, "_nj_localcam", "Z"),
                        (f->f[1] != 0.0f) ? 1 : 0);
                nj_iput(vm, o, m3g_fof(vm, NJ_C_POLY, "_nj_persp", "Z"),
                        (f->f[2] != 0.0f) ? 1 : 0);
            } else {
                nj_iput(vm, o, m3g_fof(vm, NJ_C_POLY, "_nj_persp", "Z"), 1);
            }
            break;
        case NJ_M3G_T_COMPOSITING_MODE:
            nj_iput(vm, o, m3g_fof(vm, NJ_C_COMP, "_nj_blend", "I"),
                    (nj_s4)((f->a >> 8) & 0xFFu));
            /*
             * The four flags are declared "I" on the class, not "Z": the
             * field lookup matches the descriptor exactly and raises an
             * InternalError when the name is there with another type, which is
             * how 都市摩天楼_6192 stopped loading the moment this link step
             * was added.  Booleans are stored as ints throughout this module.
             */
            nj_iput(vm, o, m3g_fof(vm, NJ_C_COMP, "_nj_dtest", "I"),
                    (nj_s4)(f->a & 1u));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_COMP, "_nj_dwrite", "I"),
                    (nj_s4)((f->a >> 1) & 1u));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_COMP, "_nj_cwrite", "I"),
                    (nj_s4)((f->a >> 2) & 1u));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_COMP, "_nj_awrite", "I"),
                    (nj_s4)((f->a >> 3) & 1u));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_COMP, "_nj_athresh", "I"),
                    (nj_s4)((f->a >> 16) & 0xFFu));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_COMP, "_nj_dofact", "F"),
                    (nj_s4)f2bits(f->f[0]));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_COMP, "_nj_dounits", "F"),
                    (nj_s4)f2bits(f->f[1]));
            break;
        case NJ_M3G_T_FOG:
            nj_iput(vm, o, m3g_fof(vm, NJ_C_FOG, "_nj_mode", "I"), (nj_s4)f->b);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_FOG, "_nj_color", "I"), (nj_s4)f->a);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_FOG, "_nj_density", "F"),
                    (nj_s4)f2bits(f->f[0]));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_FOG, "_nj_near", "F"),
                    (nj_s4)f2bits(f->f[0]));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_FOG, "_nj_far", "F"),
                    (nj_s4)f2bits(f->f[1]));
            break;
        case NJ_M3G_T_CAMERA:
            nj_iput(vm, o, m3g_fof(vm, NJ_C_CAMERA, "_nj_is_persp", "Z"),
                    (f->a == 1u) ? 1 : 0);
            if (f->a == 0u) {
                /* A generic projection: the file's own 4x4 matrix, sixteen
                   floats, handed over as it stands. */
                nj_ref g = nj_rget(vm, o, m3g_fof(vm, NJ_C_CAMERA, "_nj_generic",
                                                  "[F"));

                if (g && nj_array_length(g) >= 16u && f->data_len >= 64u) {
                    const float *src = (const float *)(const void *)f->data;
                    float *dst = (float *)nj_array_data(g);
                    nj_u4 k;

                    for (k = 0u; k < 16u; k++) {
                        dst[k] = bits2f((nj_s4)le32(f->data + 4u * k));
                    }
                    (void)src;
                }
            } else {
                nj_iput(vm, o, m3g_fof(vm, NJ_C_CAMERA, "_nj_fovy", "I"),
                        (nj_s4)f2bits(f->f[0]));
                nj_iput(vm, o, m3g_fof(vm, NJ_C_CAMERA, "_nj_aspect", "I"),
                        (nj_s4)f2bits(f->f[1]));
                nj_iput(vm, o, m3g_fof(vm, NJ_C_CAMERA, "_nj_near", "I"),
                        (nj_s4)f2bits(f->f[2]));
                nj_iput(vm, o, m3g_fof(vm, NJ_C_CAMERA, "_nj_far", "I"),
                        (nj_s4)f2bits(f->f[3]));
            }
            break;
        case NJ_M3G_T_LIGHT: {
            /*
             * 10.6: the record carries attenuation, spotAngle, spotExponent
             * and intensity, and a Light built here never ran Light's
             * constructor.  Dropping the angle left the object with a zero
             * spot angle - a cone of no width - so the whole mesh went black
             * under a spot light (the Doom 3 title is such a file).
             */
            float ang = f->f[4];
            nj_u4 mark = nj_root_mark(vm);
            nj_ref atten;

            if (!(ang > 0.0f) || ang > 90.0f) {
                ang = 45.0f;                     /* the JSR-184 default */
            }
            nj_iput(vm, o, m3g_fof(vm, NJ_C_LIGHT, "_nj_mode", "I"),
                    (nj_s4)f->b);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_LIGHT, "_nj_color", "I"),
                    (nj_s4)f->a);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_LIGHT, "_nj_intensity", "F"),
                    (nj_s4)f2bits(f->f[3]));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_LIGHT, "_nj_spotAngle", "F"),
                    (nj_s4)f2bits(ang));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_LIGHT, "_nj_spotExp", "F"),
                    (nj_s4)f2bits(f->f[5] > 0.0f ? f->f[5] : 0.0f));
            atten = nj_array_new(vm, "F", 3);
            if (atten) {
                float *ap;

                atten = nj_root(vm, atten);
                ap = (float *)nj_array_data(atten);
                ap[0] = f->f[0];
                ap[1] = f->f[1];
                ap[2] = f->f[2];
                if (!(ap[0] > 0.0f) && ap[1] == 0.0f && ap[2] == 0.0f) {
                    ap[0] = 1.0f;                /* the JSR-184 default */
                }
                nj_rput(vm, o, m3g_fof(vm, NJ_C_LIGHT, "_nj_atten", "[F"),
                        atten);
            }
            nj_root_release(vm, mark);
            break;
        }
        case NJ_M3G_T_BACKGROUND: {
            nj_ref img = m3g_resolve_ref(vm, arr, nobj, o, f->refs[0], mode);


            nj_iput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_color", "I"), (nj_s4)f->a);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_cclear", "Z"),
                    (nj_s4)((f->b >> 17) & 1u));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_dclear", "Z"),
                    (nj_s4)((f->b >> 16) & 1u));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_immode", "I"),
                    (nj_s4)(f->b & 0xFFu));
            if (img) {
                nj_s4 iw = (nj_s4)nj_iget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"));
                nj_s4 ih = (nj_s4)nj_iget(vm, img, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"));

                nj_rput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_img",
                                       "L" NJ_C_IMAGE2D ";"), img);
                /* The crop defaults to the whole image, as setImage() does. */
                nj_iput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_cropX", "I"), 0);
                nj_iput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_cropY", "I"), 0);
                nj_iput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_cropW", "I"), iw);
                nj_iput(vm, o, m3g_fof(vm, NJ_C_BG, "_nj_cropH", "I"), ih);
            }
            break;
        }
        case NJ_M3G_T_TEXTURE2D: {
            nj_ref img = m3g_resolve_ref(vm, arr, nobj, o, f->refs[0], mode);

            if (img) {
                nj_rput(vm, o, m3g_fof(vm, NJ_C_TEX2D, "_nj_img",
                                       "L" NJ_C_IMAGE2D ";"), img);
            }
            /*
             * The sampling settings travel with the texture, not with the
             * image: a title that authors FILTER_LINEAR in its file gets the
             * sampler asked for it, and one that leaves them out keeps the
             * JSR defaults the constructor already wrote (NEAREST, REPEAT).
             */
            nj_iput(vm, o, m3g_fof(vm, NJ_C_TEX2D, "_nj_blend", "I"),
                    (nj_s4)(f->b & 0xFFu));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_TEX2D, "_nj_wrapS", "I"),
                    (nj_s4)((f->b >> 8) & 0xFFu));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_TEX2D, "_nj_wrapT", "I"),
                    (nj_s4)((f->b >> 16) & 0xFFu));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_TEX2D, "_nj_filtLevel", "I"),
                    (nj_s4)((f->b >> 24) & 0xFFu));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_TEX2D, "_nj_filtImage", "I"),
                    (nj_s4)f->c);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_TEX2D, "_nj_blendcolor", "I"),
                    (nj_s4)f->a);
            /* The file's general transform is a row-major 4x4.  Storing it in
               the Transformable's general slot and recomposing is exactly what
               setTransform() does, and the sampler already multiplies by
               _nj_m, so no renderer change is needed. */
            if (f->data && f->data_len == 64u) {
                float *general = xable_part(vm, o, "_nj_x");

                if (general) {
                    nj_u4 g;

                    for (g = 0u; g < 16u; g++) {
                        general[g] = bits2f((nj_s4)le32(f->data + 4u * g));
                    }
                    xable_recompose(vm, o);
                }
            }
            break;
        }
        case NJ_M3G_T_SPRITE: {
            nj_ref img = m3g_resolve_ref(vm, arr, nobj, o, f->refs[0], mode);
            nj_ref app = m3g_resolve_ref(vm, arr, nobj, o, f->refs[1], mode);

            if (img) {
                nj_rput(vm, o, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_img",
                                       "L" NJ_C_IMAGE2D ";"), img);
            }
            if (app) {
                nj_rput(vm, o, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_app",
                                       "L" NJ_C_APPEAR ";"), app);
            }
            break;
        }
        case NJ_M3G_T_KEYFRAME_SEQUENCE: {
            /*
             * Expand the file's key tables into the two Java arrays the
             * sampler reads.  The bytes are still exactly where the decoder
             * left them; encodings 1 and 2 store quantized offsets around a
             * per-component bias and scale, which is cheap to undo here and
             * keeps the sampler's fast path.
             */
            nj_u4 ncomp = f->c, nkeys = f->b;
            nj_u4 interp = f->a & 0xFFu;
            nj_u4 repeat = (f->a >> 8) & 0xFFu;
            nj_u4 enc = (f->a >> 16) & 0xFFu;
            const nj_u1 *p = f->data;
            nj_u4 mark = nj_root_mark(vm);
            nj_ref times, keys;
            nj_s4 *tp;
            float *kp;
            nj_u4 k, j;

            if (!p || ncomp == 0u || ncomp > 64u || nkeys == 0u) {
                nj_root_release(vm, mark);
                break;
            }
            times = nj_array_new(vm, "I", nkeys);
            if (!times) {
                nj_root_release(vm, mark);
                break;
            }
            times = nj_root(vm, times);
            keys = nj_array_new(vm, "F", nkeys * ncomp);
            if (!keys) {
                nj_root_release(vm, mark);
                break;
            }
            keys = nj_root(vm, keys);
            tp = (nj_s4 *)nj_array_data(times);
            kp = (float *)nj_array_data(keys);
            if (!tp || !kp) {
                nj_root_release(vm, mark);
                break;
            }
            if (enc == 0u) {
                for (k = 0u; k < nkeys; k++) {
                    tp[k] = (nj_s4)le32(p);
                    p += 4u;
                    for (j = 0u; j < ncomp; j++) {
                        kp[k * ncomp + j] = bits2f((nj_s4)le32(p));
                        p += 4u;
                    }
                }
            } else {
                float bias[4], scale[4];
                float div = (enc == 1u) ? 255.0f : 65535.0f;

                for (j = 0u; j < ncomp && j < 4u; j++) {
                    bias[j] = bits2f((nj_s4)le32(p));
                    p += 4u;
                }
                for (j = 0u; j < ncomp && j < 4u; j++) {
                    scale[j] = bits2f((nj_s4)le32(p));
                    p += 4u;
                }
                for (k = 0u; k < nkeys; k++) {
                    tp[k] = (nj_s4)le32(p);
                    p += 4u;
                    for (j = 0u; j < ncomp; j++) {
                        float v;

                        if (enc == 1u) {
                            v = (float)(nj_s1)p[0];
                            p += 1u;
                        } else {
                            v = (float)(nj_s2)((nj_u4)p[0] | ((nj_u4)p[1] << 8));
                            p += 2u;
                        }
                        kp[k * ncomp + j] = (j < 4u)
                            ? bias[j] + scale[j] * v / div : 0.0f;
                    }
                }
            }
            nj_iput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_ncomp", "I"), (nj_s4)ncomp);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_nkeys", "I"), (nj_s4)nkeys);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_interp", "I"), (nj_s4)interp);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_dur", "I"), (nj_s4)f->d);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_repeat", "I"),
                    (repeat == 193u) ? 193 : 192);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_vfirst", "I"),
                    (nj_s4)f->refs[0]);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_vlast", "I"),
                    (nj_s4)f->refs[1]);
            nj_rput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_times", "[I"), times);
            nj_rput(vm, o, m3g_fof(vm, NJ_C_KFS, "_nj_keys", "[F"), keys);
            nj_root_release(vm, mark);
            break;
        }
        case NJ_M3G_T_ANIMATION_TRACK: {
            nj_ref seq = m3g_resolve_ref(vm, arr, nobj, o, f->refs[0], mode);
            nj_ref ctl = m3g_resolve_ref(vm, arr, nobj, o, f->refs[1], mode);

            if (seq && m3g_is_a(vm, seq, NJ_C_KFS)) {
                nj_rput(vm, o, m3g_fof(vm, NJ_C_ATRACK, "_nj_kfs",
                                       "L" NJ_C_KFS ";"), seq);
            }
            if (ctl && m3g_is_a(vm, ctl, NJ_C_ACTL)) {
                nj_rput(vm, o, m3g_fof(vm, NJ_C_ATRACK, "_nj_ctl",
                                       "L" NJ_C_ACTL ";"), ctl);
            }
            nj_iput(vm, o, m3g_fof(vm, NJ_C_ATRACK, "_nj_prop", "I"),
                    (nj_s4)f->a);
            break;
        }
        case NJ_M3G_T_ANIMATION_CONTROLLER:
            nj_iput(vm, o, m3g_fof(vm, NJ_C_ACTL, "_nj_speed", "F"),
                    (nj_s4)f2bits(f->f[0]));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_ACTL, "_nj_weight", "F"),
                    (nj_s4)f2bits(f->f[1]));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_ACTL, "_nj_ai0", "I"), (nj_s4)f->a);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_ACTL, "_nj_ai1", "I"), (nj_s4)f->b);
            nj_iput(vm, o, m3g_fof(vm, NJ_C_ACTL, "_nj_pos", "F"),
                    (nj_s4)f2bits(f->f[2]));
            nj_iput(vm, o, m3g_fof(vm, NJ_C_ACTL, "_nj_refw", "I"), (nj_s4)f->c);
            break;
        default:
            break;
        }
        /*
         * The Object3D header names the animation tracks this object owns.
         * Appending them to the object's track vector is what makes animate()
         * see them, and it is the same vector addAnimationTrack() fills when a
         * title copies tracks between nodes.
         */
        if (f->nanimation_refs > 0u) {
            nj_u4 k;

            for (k = 0u; k < f->nanimation_refs; k++) {
                nj_ref tr = m3g_resolve_ref(vm, arr, nobj, o,
                                            f->animation_refs[k], mode);
                nj_ref vec;

                if (!tr || !m3g_is_a(vm, tr, NJ_C_ATRACK)) {
                    continue;
                }
                vec = track_vec(vm, o, 1);
                if (vec) {
                    nj_value ta[5], tn;

                    ta[0].r = tr;
                    (void)nj_call(vm, vec, NJ_C_VECTOR, "addElement",
                                  "(Ljava/lang/Object;)V", ta, &tn);
                }
            }
        }
    }
    return NJ_OK;
}

static nj_status m3g_link_geometry(nj_vm *vm, const nj_m3g_object *objs,
                                   nj_u4 nobj, nj_ref arr)
{
    int mode = m3g_ref_mode_of(vm, objs, nobj, arr);
    nj_u4 i;

    if (mode < 0) {
        mode = M3G_REF_TWO;
    }
    for (i = 0u; i < nobj; i++) {
        const nj_m3g_object *ob = &objs[i];
        nj_ref o;

        if (ob->fields.decoded == 0u) {
            continue;
        }
        o = nj_array_get_ref(arr, i + 1u);
        if (!o) {
            continue;
        }
        if (ob->type == NJ_M3G_T_VERTEX_BUFFER) {
            static const char *names[3] = { "_nj_positions", "_nj_normals",
                                            "_nj_colors" };
            nj_ref bias3;
            float *bp;
            nj_u4 k;

            for (k = 0u; k < 3u; k++) {
                nj_ref a = (ob->fields.refs[k] != 0u)
                         ? m3g_resolve_ref(vm, arr, nobj, o, ob->fields.refs[k], mode)
                         : 0;
                if (a) {
                    nj_rput(vm, o, m3g_fof(vm, NJ_C_VBUF, names[k],
                                           "L" NJ_C_VARR ";"), a);
                }
            }
            if (ob->fields.nrefs > 3u) {
                nj_ref t = m3g_resolve_ref(vm, arr, nobj, o, ob->fields.refs[3], mode);
                if (t) {
                    nj_rput(vm, o, m3g_fof(vm, NJ_C_VBUF, "_nj_tex0",
                                           "L" NJ_C_VARR ";"), t);
                }
            }
            nj_iput(vm, o, m3g_fof(vm, NJ_C_VBUF, "_nj_defColor", "I"),
                    (nj_s4)ob->fields.d);
            /* The API's setPositions(positions, scale, bias[]) keeps the
               scalar in _nj_bias and the three floats in _nj_scale; the file
               calls the same two things positionScale and positionBias. */
            nj_iput(vm, o, m3g_fof(vm, NJ_C_VBUF, "_nj_bias", "F"),
                    (nj_s4)ob->fields.refs[NJ_M3G_MAX_REFS - 1u]);
            bias3 = nj_array_new(vm, "F", 3u);
            bp = bias3 ? (float *)nj_array_data(bias3) : NULL;
            if (bp) {
                bp[0] = bits2f((nj_s4)ob->fields.refs[NJ_M3G_MAX_REFS - 4u]);
                bp[1] = bits2f((nj_s4)ob->fields.refs[NJ_M3G_MAX_REFS - 3u]);
                bp[2] = bits2f((nj_s4)ob->fields.refs[NJ_M3G_MAX_REFS - 2u]);
                nj_rput(vm, o, m3g_fof(vm, NJ_C_VBUF, "_nj_scale", "[F"),
                        nj_root(vm, bias3));
            }
            /* The same pair for the texture unit: the file stores a scale and
               a three-float bias per unit, and a sampler that ignores them
               draws a correctly shaped car with the wrong part of its skin.
               This runtime keeps unit 0 only, which is the unit the titles in
               the corpus use. */
            nj_iput(vm, o, m3g_fof(vm, NJ_C_VBUF, "_nj_texScale", "F"),
                    (nj_s4)ob->fields.refs[11]);
            bias3 = nj_array_new(vm, "F", 3u);
            bp = bias3 ? (float *)nj_array_data(bias3) : NULL;
            if (bp) {
                bp[0] = bits2f((nj_s4)ob->fields.refs[8]);
                bp[1] = bits2f((nj_s4)ob->fields.refs[9]);
                bp[2] = bits2f((nj_s4)ob->fields.refs[10]);
                nj_rput(vm, o, m3g_fof(vm, NJ_C_VBUF, "_nj_texBias", "[F"),
                        nj_root(vm, bias3));
            }
        } else if (ob->type == NJ_M3G_T_TRIANGLE_STRIP_ARRAY && ob->fields.data) {
            nj_u4 isz = (ob->fields.a == 128u) ? 4u : (ob->fields.a == 130u) ? 2u
                      : (ob->fields.a == 129u) ? 1u : 0u;
            nj_u4 n = ob->fields.b, k;
            nj_ref ia = nj_array_new(vm, "I", n);
            nj_s4 *ip = ia ? (nj_s4 *)nj_array_data(ia) : NULL;

            if (ip) {
                for (k = 0u; k < n; k++) {
                    if (isz == 0u) {
                        /* Encoding zero: the indices are base, base+1, ... */
                        ip[k] = (nj_s4)(ob->fields.d + k);
                        continue;
                    }
                    {
                        const nj_u1 *q = ob->fields.data + k * isz;

                        ip[k] = (isz == 4u) ? (nj_s4)le32(q)
                              : (isz == 2u)
                              ? (nj_s4)((nj_u2)q[0] | ((nj_u2)q[1] << 8))
                              : (nj_s4)(nj_u1)q[0];
                    }
                }
                nj_rput(vm, o, m3g_fof(vm, NJ_C_IBUF, "_nj_ib_data", "[I"),
                        nj_root(vm, ia));
                nj_iput(vm, o, m3g_fof(vm, NJ_C_IBUF, "_nj_ib_count", "I"),
                        (nj_s4)n);
            }
            {
                nj_u4 ns = ob->fields.c;
                nj_ref la = nj_array_new(vm, "I", ns);
                nj_s4 *lp = la ? (nj_s4 *)nj_array_data(la) : NULL;

                if (lp) {
                    for (k = 0u; k < ns; k++) {
                        lp[k] = (nj_s4)le32(ob->fields.data + (ob->fields.ref_off - 17u)
                                            + 4u + 4u * k);
                    }
                    nj_rput(vm, o, m3g_fof(vm, NJ_C_TSA, "_nj_lengths", "[I"),
                            nj_root(vm, la));
                    nj_iput(vm, o, m3g_fof(vm, NJ_C_TSA, "_nj_strips", "I"),
                            (nj_s4)ns);
                }
            }
        }
    }
    return NJ_OK;
}

/*
 * Build the Java objects a container holds, from its bytes.  Both
 * Loader.load() overloads end up here: they differ only in where the bytes
 * come from - a resource name, or a byte[] the title read itself, which is
 * how 浴火银河2 and the other 3D titles hand over a .m3g they unpacked.  The
 * byte[] overload used to stop at the file identifier with "this runtime has
 * no object parser yet" while the String overload parsed the file, so a title
 * that loaded from its own stream got an IOException and an empty scene.
 *
 * The buffer stays owned by the caller; nothing here frees it.
 */
/*
 * Build the object table for a container and hand back the Object3D array.
 * `data` is BORROWED: one caller owns a host buffer it frees itself, the other
 * points straight into a Java byte[], so this function must never free it (it
 * used to, which meant a file load freed its buffer twice and a byte[] load
 * handed an interior pointer of a Java array to the host allocator - harmless
 * only because nj_host_free checks its own header magic and gives up).
 */
static nj_status m3g_external_image(nj_vm *vm, const char *base,
                                    const char *name, nj_ref *result)
{
    char path[512];
    const char *slash = base ? strrchr(base, '/') : NULL;
    nj_u4 mark = nj_root_mark(vm);
    nj_value a[2], got;
    nj_ref image, image2d, str;
    nj_status st;
    size_t prefix = (name[0] != '/' && slash) ? (size_t)(slash - base + 1) : 0u;

    if (prefix + strlen(name) >= sizeof(path)) {
        return nj_throw(vm, "java/io/IOException", "external image path too long");
    }
    if (prefix) { memcpy(path, base, prefix); }
    strcpy(path + prefix, name);
    str = nj_root(vm, nj_string_new(vm, path));
    a[0].r = str;
    /* An external URI may name another M3G container, not just a PNG.
     * Stranded 2 keeps its shared texture objects in all_3d_texture.m3g. */
    {
        nj_app *app = (nj_app *)vm->loader_ud;
        nj_u4 size = 0u;
        void *bytes = app ? nj_app_resource(vm, app, path, &size) : NULL;
        int container = bytes && size >= 12u &&
            memcmp(bytes, "\xabJSR184\xbb\r\n\x1a\n", 12u) == 0;
        if (bytes) { nj_host_free(vm, bytes); }
        if (container) {
            nj_ref loaded = nj_call_ref(vm, NULL, NJ_C_LOADER, "load",
                "(Ljava/lang/String;)[L" NJ_C_O3D ";", a);
            if (!loaded || nj_array_length(loaded) == 0u) {
                nj_root_release(vm, mark);
                return vm->exception ? NJ_ERR :
                    nj_throw(vm, "java/io/IOException", "empty external M3G");
            }
            *result = nj_array_get_ref(loaded, 0u);
            nj_root_release(vm, mark);
            return NJ_OK;
        }
    }
    image = nj_call_ref(vm, NULL, "javax/microedition/lcdui/Image", "createImage",
                       "(Ljava/lang/String;)Ljavax/microedition/lcdui/Image;", a);
    if (!image) {
        nj_root_release(vm, mark);
        return NJ_ERR;
    }
    nj_root(vm, image);
    image2d = nj_root(vm, nj_object_new(vm, NJ_C_IMAGE2D));
    if (!image2d) { nj_root_release(vm, mark); return nj_throw_oom(vm); }
    a[0].i = 100; a[1].r = image;
    st = nj_call_special(vm, image2d, NJ_C_IMAGE2D, "<init>",
                         "(ILjava/lang/Object;)V", a, &got);
    *result = image2d;
    nj_root_release(vm, mark);
    return st;
}

/*
 * A file's Node or Texture2D record may carry a 40-byte component transform,
 * which the decoder keeps as raw bytes.  Length alone cannot identify it: a
 * VertexArray record whose components fill exactly 40 bytes has the same
 * data_len (the stranded2 containers carry two), and writing the transform
 * through Transformable's field offsets onto such an array put references in
 * its numVerts/numComp/compSize/data/first slots.  The loader repaired the
 * first four, the stale `first' reference survived into the renderer and sent
 * the texcoord fetch to a wild address.  The record must be a type that can
 * carry a transform, and the object must actually be a Transformable: Camera
 * and Light are nodes in the file's type table but not Transformables, so
 * they have no such fields to write.
 */
static int m3g_obj_is_transformable(nj_vm *vm, nj_ref o)
{
    nj_class *c;

    if (!o || !o->cls) {
        return 0;
    }
    c = nj_class_resolve(vm, NJ_C_XABLE);
    return nj_class_is_subclass_of(o->cls, c);
}

static nj_status m3g_build_objects(nj_vm *vm, const nj_u1 *data, nj_u4 len,
                                   const char *base, nj_value *ret)
{
    /*
     * It is a container, so build the objects it holds.  One Java object
     * per file object, of the class the file's type byte names, carrying
     * the userID the file gave it - which is what Object3D.find() looks
     * for.  The type numbers are the ones in the format specification's
     * ObjectType table, and this mapping was checked against it rather
     * than remembered: an earlier version of the table in the corpus tool
     * had 11 as IndexBuffer when the specification says TriangleStripArray.
     *
     * Keep every object in the one-based reference table, including external
     * images, then link scene members in a second pass. Only unreferenced
     * roots are returned to the caller.
     */
    nj_m3g_object *objs;
    nj_u4 nobj = 0u, nsec = 0u, i;
    nj_u4 cap;
    char err[192];
    nj_ref arr;      /* the file's own table: index 0 unused, object i at i + 1 */
    nj_ref roots;    /* what the caller gets: the table's root objects only */
    nj_u1 *is_ref = NULL;
    nj_u4 mark;

    /* Count before decoding. A fixed 4096-entry table consumed hundreds of
     * kilobytes even for a single texture, and nested external loads kept
     * several such tables alive. The count-only scan owns only section
     * scratch. The second pass borrows only stable, host-owned input. */
    if (nj_m3g_scan_objects(vm, data, len, NULL, 0u,
                            &nobj, &nsec, err, sizeof(err)) != NJ_OK) {
        return nj_throw(vm, "java/io/IOException", err);
    }
    if (nobj == 0u || nobj > 4096u) {
        return nj_throw(vm, "java/io/IOException", nobj ?
                        "too many M3G objects" : "the container holds no objects");
    }
    cap = nobj;
    objs = (nj_m3g_object *)nj_host_alloc(vm, (nj_size)(sizeof(nj_m3g_object) * cap));
    if (!objs) {
        return nj_throw(vm, "java/lang/OutOfMemoryError", "the object table");
    }
    if (m3g_scan_objects(vm, data, len, objs, cap, &nobj, &nsec, err, sizeof(err),
                         base != NULL) != NJ_OK) {
        m3g_free_refs(vm, objs, nobj);
        nj_host_free(vm, objs);
        return nj_throw(vm, "java/io/IOException", err);
    }
    if (nobj > cap) {
        m3g_free_refs(vm, objs, cap);
        nj_host_free(vm, objs);
        return nj_throw(vm, "java/io/IOException", "too many M3G objects");
    }
    if (nobj == 0u) {
        m3g_free_refs(vm, objs, nobj);
        nj_host_free(vm, objs);
        return nj_throw(vm, "java/io/IOException",
                        "the container holds no objects");
    }
    arr = nj_object_array_new(vm, "javax/microedition/m3g/Object3D", nobj + 1u);
    if (!arr) {
        m3g_free_refs(vm, objs, nobj);
        nj_host_free(vm, objs);
        return NJ_ERR_NOMEM;
    }
    mark = nj_root_mark(vm);
    arr = nj_root(vm, arr);
    for (i = 0u; i < nobj; i++) {
        const char *cls = m3g_class_of(objs[i].type);
        nj_u4 inner;
        nj_ref o = 0;

        if (objs[i].type == NJ_M3G_TYPE_EXTERNAL_REF && objs[i].fields.data) {
            nj_status st = m3g_external_image(vm, base,
                (const char *)objs[i].fields.data, &o);
            if (st != NJ_OK) {
                nj_root_release(vm, mark);
                m3g_free_refs(vm, objs, nobj);
                nj_host_free(vm, objs);
                return st;
            }
            nj_array_set_ref(arr, i + 1u, o);
            continue;
        }
        if (!cls) { continue; }   /* a reserved type: the slot stays empty */
        inner = nj_root_mark(vm);
        o = nj_object_new(vm, cls);
        if (o) {
            o = nj_root(vm, o);
            nj_iput(vm, o, nj_field_lookup(vm, NJ_C_O3D, "_nj_userID", "I", 0),
                    (nj_s4)objs[i].fields.user_id);
            if (objs[i].fields.data_len == 40u && objs[i].fields.data &&
                (m3g_type_is_node(objs[i].type) ||
                 objs[i].type == NJ_M3G_T_TEXTURE2D) &&
                m3g_obj_is_transformable(vm, o)) {
                /*
                 * The transform the file gives this Node.  Without it every
                 * object of a loaded scene sits at the origin, which is what a
                 * World drawn with no model matrices looks like - the camera
                 * and the track end up in the same place.
                 *
                 * The record carries the component transform (translation,
                 * scale, angle and axis), so it is split into the T/R/S
                 * components that compose as T * R * S * M; the transform
                 * arrays are allocated here because no Java constructor runs
                 * for an object that came out of a file, and the field is
                 * declared on Transformable whose <init> allocates it for a
                 * title-built node.
                 */
                xable_set_file_xform(vm, o, objs[i].fields.data);
            }
            if (objs[i].type == NJ_M3G_T_WORLD) {
                nj_rput(vm, o, nj_field_lookup(vm, NJ_C_WORLD, "_nj_all",
                                               "[L" NJ_C_O3D ";", 0), arr);
            }
            nj_array_set_ref(arr, i + 1u, o);
        }
        nj_root_release(vm, inner);
    }
    if (nj_m3g_load_geometry(vm, objs, nobj, arr) != NJ_OK) {
        m3g_free_refs(vm, objs, nobj);
        nj_host_free(vm, objs);
        return NJ_ERR;
    }
    if (m3g_link_geometry(vm, objs, nobj, arr) != NJ_OK) {
        m3g_free_refs(vm, objs, nobj);
        nj_host_free(vm, objs);
        return NJ_ERR;
    }
    if (nj_m3g_link_misc(vm, objs, nobj, arr) != NJ_OK) {
        m3g_free_refs(vm, (nj_m3g_object *)objs, nobj);
        nj_host_free(vm, (void *)objs);
        return NJ_ERR_NOMEM;
    }
    if (nj_m3g_link_groups(vm, objs, nobj, arr) != NJ_OK) {
        m3g_free_refs(vm, objs, nobj);
        nj_host_free(vm, objs);
        return NJ_ERR_STATE;
    }
    /*
     * A Mesh's submeshes are the next thing a title touches after the World -
     * getAppearance(), getIndexBuffer(), getSubmeshCount() - and they are
     * references in the same table, so they are linked here, beside the
     * children rather than inside the object builder.
     */
    if (nj_m3g_link_meshes(vm, objs, nobj, arr) != NJ_OK) {
        m3g_free_refs(vm, objs, nobj);
        nj_host_free(vm, objs);
        return NJ_ERR;
    }
    /*
     * What is still not linked is the rest of the graph, and that is a
     * measured decision rather than an unfinished one.
     *
     * The first version called Group.addChild() for every child the file
     * names.  Need for Speed Most Wanted had been reaching 20 frames with
     * 69 drawing calls; with the linking in place it dies on
     * "the node already has a parent", because the game adds the same
     * nodes itself and JSR 184 gives a Node exactly one parent.  The
     * file's graph and the game's graph are the same graph, and building
     * half of it here means the game cannot build the other half.
     *
     * What the game actually needs is for getChildCount()/getChild() to
     * answer from the file's list, which means storing it on the object
     * rather than mutating the graph behind the game's back.  The indices
     * are decoded and carried (see nj_m3g_fields.refs) so that is a
     * change to the Group class, not to the file parser.
     */
    /*
     * Hand back the file's ROOT objects, not the file's whole table.
     *
     * JSR 184 requires this of the method: load() "returns an array of
     * Object3Ds.  These are the root level objects in the file; in other
     * words, those objects that are not referenced by any other objects.
     * The array is guaranteed not to contain any null objects, but the order
     * of the objects in the array is undefined."
     *
     * The table above is indexed the way the file numbers its objects - from
     * one, with slot 0 unused - so handing it back meant two things the API
     * forbids: null slots, and non-root objects mixed in with the roots.  A
     * title doing the ordinary thing,
     *
     *     World w = (World) Loader.load("/res/arc.m3g")[0];
     *
     * read a null there and died of a NullPointerException inside its own
     * constructor, far from the cause.  3D拉力赛-进化汉化版 is one of them:
     * the race canvas loads its car that way, the constructor aborts, and
     * the half-built canvas then throws on every paint.  The array the API
     * describes has no nulls to trip over.
     *
     * Roots are computed from the references the parser already decoded: an
     * object is a root when no other object names it.  Both index conventions
     * are marked (the value and the value plus one) because which one a file
     * uses is auto-detected later by the linking pass; over-marking drops a
     * root, which costs an object in the answer, while under-marking would
     * hand back something the API says is not there.
     *
     * The World goes first when the file has one.  The order is undefined in
     * the API and the titles in the corpus read [0], so the undefined order
     * is spent on the object they are all looking for.
     */
    is_ref = (nj_u1 *)nj_host_alloc(vm, (nj_size)(nobj + 1u));
    if (!is_ref) {
        m3g_free_refs(vm, objs, nobj);
        nj_host_free(vm, objs);
        return NJ_ERR_NOMEM;
    }
    for (i = 0u; i <= nobj; i++) {
        is_ref[i] = 0u;
    }
    {
        int mode = m3g_ref_mode_of(vm, objs, nobj, arr);
        if (mode < 0) {
            mode = M3G_REF_TWO;
        }
        for (i = 0u; i < nobj; i++) {
            nj_u4 k;
            const nj_m3g_fields *f = &objs[i].fields;
            nj_u4 total = f->nrefs_total ? f->nrefs_total : f->nrefs;
            for (k = 0u; k < total; k++) {
                m3g_mark_ref(is_ref, objs, nobj, mode, nj_m3g_ref_at(f, k), i + 1u);
            }
            for (k = 0u; k < f->nanimation_refs; k++) {
                m3g_mark_ref(is_ref, objs, nobj, mode, f->animation_refs[k], i + 1u);
            }
            if (objs[i].type == NJ_M3G_T_MESH ||
                objs[i].type == NJ_M3G_T_SKINNED_MESH) {
                m3g_mark_ref(is_ref, objs, nobj, mode, f->a, i + 1u);
            }
            if (objs[i].type == NJ_M3G_T_SKINNED_MESH) {
                /* Skinning adds a skeleton and bone-node links to Mesh's
                 * vertex buffer and submesh links. They are graph edges too:
                 * returning the skeleton or vertex buffer as a root breaks
                 * callers that expect the authored World/Node roots. */
                m3g_mark_ref(is_ref, objs, nobj, mode, f->c, i + 1u);
                if (f->extra) {
                    for (k = 0u; k < f->d; k++) {
                        m3g_mark_ref(is_ref, objs, nobj, mode,
                                     f->extra[4u * k], i + 1u);
                    }
                }
            }
            if (objs[i].type == NJ_M3G_T_WORLD) {
                /* the World's own two references are read the same way */
                m3g_mark_ref(is_ref, objs, nobj, mode, objs[i].fields.b, i + 1u);
                m3g_mark_ref(is_ref, objs, nobj, mode, objs[i].fields.c, i + 1u);
            }
        }
    }
    {
        nj_u4 count = 0u, world = 0u, at = 0u;
        nj_u4 fallback = 0u;
        nj_u4 rootmark;

        for (i = 0u; i < nobj; i++) {
            nj_ref o = nj_array_get_ref(arr, i + 1u);
            if (!o || is_ref[i + 1u]) {
                continue;
            }
            count++;
            if (objs[i].type == NJ_M3G_T_WORLD && !world) {
                world = i + 1u;
            }
        }
        if (count == 0u) {
            /* every object is named by another one: answer with what exists,
             * or the title gets an empty scene for a file full of geometry */
            fallback = 1u;
            for (i = 0u; i < nobj; i++) {
                if (nj_array_get_ref(arr, i + 1u)) {
                    count++;
                    if (objs[i].type == NJ_M3G_T_WORLD && !world) {
                        world = i + 1u;
                    }
                }
            }
        }
        rootmark = nj_root_mark(vm);
        roots = nj_object_array_new(vm, "javax/microedition/m3g/Object3D", count);
        if (!roots) {
            nj_root_release(vm, rootmark);
            nj_host_free(vm, is_ref);
            m3g_free_refs(vm, objs, nobj);
            nj_host_free(vm, objs);
            return NJ_ERR_NOMEM;
        }
        roots = nj_root(vm, roots);
        if (world) {
            nj_array_set_ref(roots, at++, nj_array_get_ref(arr, world));
        }
        for (i = 0u; i < nobj && at < count; i++) {
            nj_ref o = nj_array_get_ref(arr, i + 1u);
            /* In the fallback the is_ref marks are exactly what made count
               fall back, so they must not filter the fill as well: the array
               JSR 184 hands back is "guaranteed not to contain any null
               objects", and skipping every marked object filled it with the
               declared number of nulls. */
            if (!o || i + 1u == world || (!fallback && is_ref[i + 1u])) {
                continue;
            }
            nj_array_set_ref(roots, at++, o);
        }
        nj_root_release(vm, rootmark);
    }
    nj_host_free(vm, is_ref);
    nj_root_release(vm, mark);
    m3g_free_refs(vm, objs, nobj);
    nj_host_free(vm, objs);
    ret->r = roots;
    return NJ_OK;
}

NJFN(m3g_load)
{
    nj_ref name = NJ_ARG_REF(args, 0);
    nj_app *app = (nj_app *)vm->loader_ud;
    char cname[256];
    void *data;
    nj_u4 len = 0u;

    if (!name) {
        return nj_throw(vm, "java/lang/NullPointerException", "name is null");
    }
    if (!app) {
        return nj_throw(vm, "java/io/IOException", "no application is loaded");
    }
    if (nj_string_to_utf8(name, cname, (int)sizeof(cname)) <= 0) {
        return nj_throw(vm, "java/io/IOException", "bad resource name");
    }
    data = nj_app_resource(vm, app, cname, &len);
    if (!data || len == 0u) {
        if (data) {
            nj_host_free(vm, data);
        }
        return nj_throw(vm, "java/io/IOException", cname);
    }
    /*
     * The container signature.  I first wrote the four-byte 0xAB4A4A4A that I
     * remembered from the specification, and a real title then reported
     * "wrong magic" for a file that is one:
     *
     *     $ unzip -p 毁灭战士3_10598.jar mars/mar.m3g | head -c 8 | xxd
     *     00000000: ab4a 5352 3138 34bb 0d0a 1a0a 005f 0000  .JSR184......_..
     *
     * So the fixed part is the two bytes 0xAB 0x4A, followed by the ASCII tag
     * "JSR184".  Only the two bytes are checked here; anything more specific
     * would be a guess, and a wrong guess rejects valid files - which is the
     * same defect this comment is about.
     */
    {
        nj_status st = m3g_build_objects(vm, (const nj_u1 *)data, len, cname, ret);

        nj_host_free(vm, data);
        return st;
    }
}

/*
 * The class a file object of this type becomes, from the ObjectType table in
 * the format specification.  Zero means the type is reserved (23 to 254), and
 * the caller leaves that slot of the array empty rather than inventing one.
 */
static const char *m3g_class_of(nj_u1 type)
{
    switch (type) {
    case 1u:   return "javax/microedition/m3g/AnimationController";
    case 2u:   return "javax/microedition/m3g/AnimationTrack";
    case 3u:   return "javax/microedition/m3g/Appearance";
    case 4u:   return "javax/microedition/m3g/Background";
    case 5u:   return "javax/microedition/m3g/Camera";
    case 6u:   return "javax/microedition/m3g/CompositingMode";
    case 7u:   return "javax/microedition/m3g/Fog";
    case 8u:   return "javax/microedition/m3g/PolygonMode";
    case 9u:   return "javax/microedition/m3g/Group";
    case 10u:  return "javax/microedition/m3g/Image2D";
    case 11u:  return "javax/microedition/m3g/TriangleStripArray";
    case 12u:  return "javax/microedition/m3g/Light";
    case 13u:  return "javax/microedition/m3g/Material";
    case 14u:  return "javax/microedition/m3g/Mesh";
    case 15u:  return "javax/microedition/m3g/MorphingMesh";
    case 16u:  return "javax/microedition/m3g/SkinnedMesh";
    case 17u:  return "javax/microedition/m3g/Texture2D";
    case 18u:  return "javax/microedition/m3g/Sprite";
    case 19u:  return "javax/microedition/m3g/KeyframeSequence";
    case 20u:  return "javax/microedition/m3g/VertexArray";
    case 21u:  return "javax/microedition/m3g/VertexBuffer";
    case 22u:  return "javax/microedition/m3g/World";
    default:   return NULL;   /* 0 is the header, 255 an external reference */
    }
}

/* ---- Image2D ------------------------------------------------------- */
/* The standard three-int constructor creates a mutable image. Its storage
 * is allocated lazily on the first upload; subsequent uploads reuse it. */
NJFN(m3g_img2d_init3)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 fmt = NJ_ARG_INT(args, 0);
    nj_s4 w = NJ_ARG_INT(args, 1), h = NJ_ARG_INT(args, 2);

    if (fmt < 96 || fmt > 100 || w <= 0 || h <= 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image format or size");
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_fmt", "I"),
            (nj_s4)((nj_u4)fmt | M3G_IMAGE_MUTABLE));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"), w);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"), h);
    return NJ_OK;
}

NJFN(m3g_img2d_init_bytes)
{
    nj_ref self = NJ_THIS(args);

    if (NJ_ARG_INT(args, 0) < 96 || NJ_ARG_INT(args, 0) > 100) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image format");
    }
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_fmt", "I", 0),
            NJ_ARG_INT(args, 0));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_w", "I", 0),
            NJ_ARG_INT(args, 1));
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B", 0),
            NJ_ARG_REF(args, 2));
    m3g_image_dirty(vm, self);
    return NJ_OK;
}
/*
 * getFormat/getWidth/getHeight each read the field their constructor wrote.
 * Three natives rather than one shared by name: nj_native_entry carries no
 * per-entry cookie and the VM exposes no "which method am I" call, so the
 * cheap answer is the obvious one.
 */
/*
 * Image2D(int format, Object image).
 *
 * Which of the two shapes the object has decides where it is kept: an Image
 * goes into _nj_image with its size copied out, a byte[] into _nj_pixels.
 * Anything else is ignored rather than rejected -- a title that passes
 * something this runtime does not know how to hold is better off running with
 * an empty texture than dying in a constructor.
 */
NJFN(m3g_img2d_init_obj)
{
    nj_ref self = NJ_THIS(args);
    nj_ref o = NJ_ARG_REF(args, 1);
    const nj_field *f;

    if (NJ_ARG_INT(args, 0) < 96 || NJ_ARG_INT(args, 0) > 100) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image format");
    }
    f = nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_fmt", "I", 0);
    if (f) {
        nj_field_write_int(vm, self, f, NJ_ARG_INT(args, 0));
    }
    if (!o) {
        return NJ_OK;
    }
    f = nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_image",
                        "Ljavax/microedition/lcdui/Image;", 0);
    if (f && nj_class_is_subclass_of(o->cls, nj_class_lookup(vm, "javax/microedition/lcdui/Image"))) {
        nj_value r;
        nj_s4 w = 0, h = 0;

        nj_field_write_ref(vm, self, f, o);
        if (nj_call(vm, o, "javax/microedition/lcdui/Image", "getWidth", "()I", NULL, &r) == NJ_OK) {
            w = r.i;
        }
        if (nj_call(vm, o, "javax/microedition/lcdui/Image", "getHeight", "()I", NULL, &r) == NJ_OK) {
            h = r.i;
        }
        f = nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_w", "I", 0);
        if (f) {
            nj_field_write_int(vm, self, f, w);
        }
        f = nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_h", "I", 0);
        if (f) {
            nj_field_write_int(vm, self, f, h);
        }
        /*
         * The LCDUI image keeps its pixels as ARGB ints in "imgPixels", and
         * the sampler reads bytes in RGBA order: convert once, here, rather
         * than at every sample.  This is the path a title takes when it wraps
         * a PNG it loaded itself - the rally title builds its textures this
         * way, which is why decoding the file's own Image2D payload was not
         * enough to put a picture on the track.
         */
        if (w > 0 && h > 0 && (nj_size)w * (nj_size)h <= 4096u * 4096u) {
            nj_field *pxf = nj_field_lookup(vm, "javax/microedition/lcdui/Image",
                                            "imgPixels", "[I", 0);
            nj_ref src = pxf ? nj_field_read_ref(vm, o, pxf) : 0;
            nj_u4 n = (nj_u4)w * (nj_u4)h;

            if (src && nj_array_length(src) >= n) {
                const nj_s4 *sp = (const nj_s4 *)nj_array_data(src);
                nj_ref dst = nj_array_new(vm, "B", n * 4u);

                if (dst) {
                    nj_u4 mark = nj_root_mark(vm);
                    nj_u1 *dp;
                    nj_u4 i;

                    nj_root(vm, dst);
                    dp = (nj_u1 *)nj_array_data(dst);
                    for (i = 0u; i < n; i++) {
                        nj_u4 c = (nj_u4)sp[i];

                        dp[i * 4u] = (nj_u1)((c >> 16) & 0xFFu);
                        dp[i * 4u + 1u] = (nj_u1)((c >> 8) & 0xFFu);
                        dp[i * 4u + 2u] = (nj_u1)(c & 0xFFu);
                        dp[i * 4u + 3u] = (nj_u1)((c >> 24) & 0xFFu);
                    }
                    f = nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_fmt", "I", 0);
                    if (f) {
                        nj_field_write_int(vm, self, f, 100);
                    }
                    f = nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B", 0);
                    if (f) {
                        nj_field_write_ref(vm, self, f, dst);
                    }
                    nj_root_release(vm, mark);
                }
            }
        }
        return NJ_OK;
    }
    f = nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B", 0);
    if (f) {
        nj_field_write_ref(vm, self, f, o);
    }
    return NJ_OK;
}

NJFN(m3g_img2d_getFormat)
{
    ret->i = m3g_image_format(vm, NJ_THIS(args));
    return NJ_OK;
}

NJFN(m3g_img2d_getWidth)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_w", "I", 0));
    return NJ_OK;
}

NJFN(m3g_img2d_getHeight)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     nj_field_lookup(vm, NJ_C_IMAGE2D, "_nj_h", "I", 0));
    return NJ_OK;
}

/* Image2D.set(x, y, width, height, pixels): copy a tightly packed rectangle,
 * preserving format, dimensions, mutability and pixels outside the region. */
NJFN(m3g_img2d_set)
{
    nj_ref self = NJ_THIS(args), src = NJ_ARG_REF(args, 4), px;
    nj_s4 x = NJ_ARG_INT(args, 0), y = NJ_ARG_INT(args, 1);
    nj_s4 w = NJ_ARG_INT(args, 2), h = NJ_ARG_INT(args, 3), iw, ih;
    nj_u4 flags, fmt, bpp, mark, row;
    nj_u8 required, total;
    nj_size row_bytes;
    nj_u1 *dst;
    const nj_u1 *sp;
    nj_field *pixels_field;

    if (!src) {
        return nj_throw(vm, "java/lang/NullPointerException", "image pixels");
    }
    flags = (nj_u4)nj_iget(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_fmt", "I"));
    if (!(flags & M3G_IMAGE_MUTABLE)) {
        return nj_throw(vm, "java/lang/IllegalStateException", "immutable Image2D");
    }
    fmt = flags & M3G_IMAGE_FORMAT_MASK;
    iw = nj_iget(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"));
    ih = nj_iget(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"));
    /* Subtraction after bounds checks avoids overflowing x+w and y+h. */
    if (fmt < 96u || fmt > 100u || x < 0 || y < 0 || x > iw || y > ih ||
        w <= 0 || h <= 0 || w > iw - x || h > ih - y) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image region");
    }
    bpp = m3g_image_bpp(fmt);
    required = (nj_u8)(nj_u4)w * (nj_u4)h * bpp;
    if (required > nj_array_length(src)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image pixels too short");
    }
    total = (nj_u8)(nj_u4)iw * (nj_u4)ih * bpp;
    if (total > 0x7fffffffu) {
        return nj_throw_oom(vm);
    }
    pixels_field = m3g_fof(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B");
    px = nj_rget(vm, self, pixels_field);
    if (px && nj_array_length(px) < total) {
        return nj_throw(vm, "java/lang/IllegalStateException", "invalid image storage");
    }
    /* Native callers can hold their arguments only in C locals. Root both
     * before allocating; acquire byte pointers after that allocation. */
    mark = nj_root_mark(vm);
    self = nj_root(vm, self);
    src = nj_root(vm, src);
    if (!px) {
        px = nj_array_new(vm, "B", (nj_u4)total);
        if (!px) {
            nj_root_release(vm, mark);
            return nj_throw_oom(vm);
        }
        nj_rput(vm, self, pixels_field, px);
    }
    dst = (nj_u1 *)nj_array_data(px);
    sp = (const nj_u1 *)nj_array_data(src);
    row_bytes = (nj_size)w * bpp;
    for (row = 0u; row < (nj_u4)h; row++) {
        nj_size offset = (((nj_size)y + row) * (nj_size)iw + (nj_size)x) * bpp;
        memmove(dst + offset, sp + (nj_size)row * row_bytes, row_bytes);
    }
    m3g_image_dirty(vm, self);
    nj_root_release(vm, mark);
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* Tables                                                              */
/* ------------------------------------------------------------------ */
/*
 * Loader.load(byte[] data, int offset).
 *
 * The same verdict as load(String), from a buffer the caller owns - which is
 * also the only one of the two a unit test can reach, because load(String)
 * needs an application loaded to have a JAR to read from.  `offset` is where
 * the container starts, per the reference loader.
 */
NJFN(m3g_load_bytes)
{
    nj_ref data = NJ_ARG_REF(args, 0);
    nj_s4 off = NJ_ARG_INT(args, 1);
    const unsigned char *b;
    nj_u4 n;

    if (!data) {
        return nj_throw(vm, "java/lang/NullPointerException", "data is null");
    }
    if (off < 0 || (nj_u4)off >= data->length) {
        return nj_throw(vm, "java/lang/IndexOutOfBoundsException", "offset");
    }
    b = (const unsigned char *)data->u.bytes + off;
    n = data->length - (nj_u4)off;
    if (!m3g_has_file_id(b, n)) {
        return nj_throw(vm, "java/io/IOException",
                        "the data is not a .m3g container "
                        "(wrong file identifier)");
    }
    return m3g_build_objects(vm, (const nj_u1 *)b, n, NULL, ret);
}

#define M(name, desc, flags) { name, desc, flags }

/* ------------------------------------------------------------------ */
/* Light                                                               */
/* ------------------------------------------------------------------ */
/*
 * A Light is a Node with a mode and a colour.  It is here because
 * 生化危机3D(CAPCOM经典) asks for the class and stops without it; the values
 * it is given are remembered and handed back, and nothing is lit, because
 * there is no rasteriser yet to light anything with.
 */
static const nj_builtin_field light_fields[] = {
    { "_nj_mode",       "I",  0 },
    { "_nj_color",      "I",  0 },
    { "_nj_intensity",  "F",  0 },
    { "_nj_spotAngle",  "F",  0 },
    { "_nj_spotExp",    "F",  0 },
    { "_nj_atten",      "[F", 0 },
    /* The mode constants, static and final: the values a title inlined when
     * it was compiled against the real API, so they have to match. */
    { "AMBIENT",        "I",  NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "DIRECTIONAL",    "I",  NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "OMNI",           "I",  NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "SPOT",           "I",  NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL }
};

static const nj_builtin_method light_methods[] = {
    M("<init>",           "()V",    NJ_ACC_PUBLIC),
    M("setMode",          "(I)V",   NJ_ACC_PUBLIC),
    M("getMode",          "()I",    NJ_ACC_PUBLIC),
    M("setColor",         "(I)V",   NJ_ACC_PUBLIC),
    M("getColor",         "()I",    NJ_ACC_PUBLIC),
    M("setIntensity",     "(F)V",   NJ_ACC_PUBLIC),
    M("getIntensity",     "()F",    NJ_ACC_PUBLIC),
    M("setSpotAngle",     "(F)V",   NJ_ACC_PUBLIC),
    M("getSpotAngle",     "()F",    NJ_ACC_PUBLIC),
    M("setSpotExponent",  "(F)V",   NJ_ACC_PUBLIC),
    M("getSpotExponent",  "()F",    NJ_ACC_PUBLIC),
    M("setAttenuation",   "(FFF)V", NJ_ACC_PUBLIC),
    M("getAttenuation",   "([F)V",  NJ_ACC_PUBLIC),
    M("getConstantAttenuation", "()F", NJ_ACC_PUBLIC),
    M("getLinearAttenuation", "()F", NJ_ACC_PUBLIC),
    M("getQuadraticAttenuation", "()F", NJ_ACC_PUBLIC),
};

/*
 * A Light whose storage cannot be found is a broken build, not a broken
 * MIDlet, so say so and throw rather than dereference NULL: a missing field
 * here would otherwise show up as a segfault inside a native, which tells the
 * next person nothing.
 */
static nj_field *light_f(nj_vm *vm, const char *name, const char *desc)
{
    nj_field *f = nj_field_lookup(vm, NJ_C_LIGHT, name, desc, 0);

    if (!f) {
        /* Name the field: "a field this native needs" is true and useless, and
         * it is what made 浴火银河2's InternalError take a rebuild to place. */
        char msg[128];

        snprintf(msg, sizeof(msg),
                 "Light has no field %s of type %s", name, desc);
        nj_throw(vm, "java/lang/InternalError", msg);
    }
    return f;
}

NJFN(m3g_light_init)
{
    nj_ref self = NJ_THIS(args);
    nj_u4 mark = nj_root_mark(vm);
    nj_ref atten;

    /*
     * The receiver is rooted as well as the array.  A native's arguments are a
     * plain C array, so the collector cannot see the object it was called on;
     * nj_array_new() below can collect, and the field writes that follow then
     * land in reused memory.  (The array is rooted for the same reason: it is
     * held only by a C local while the lookups run.)
     */
    self = nj_root(vm, self);
    atten = nj_array_new(vm, "F", 3);
    if (!atten) {
        nj_root_release(vm, mark);
        return nj_throw_oom(vm);
    }
    atten = nj_root(vm, atten);
    nj_iput(vm, self, light_f(vm, "_nj_mode", "I"), 129);      /* DIRECTIONAL */
    nj_iput(vm, self, light_f(vm, "_nj_color", "I"), 0x00FFFFFF);
    nj_iput(vm, self, light_f(vm, "_nj_intensity", "F"), f2bits(1.0f));
    nj_iput(vm, self, light_f(vm, "_nj_spotAngle", "F"), f2bits(45.0f));
    nj_iput(vm, self, light_f(vm, "_nj_spotExp", "F"), f2bits(0.0f));
    nj_rput(vm, self, light_f(vm, "_nj_atten", "[F"), atten);
    nj_root_release(vm, mark);
    return NJ_OK;
}

NJFN(m3g_light_setMode)
{
    int mode = NJ_ARG_INT(args, 0);

    /* Light.AMBIENT(128) .. Light.SPOT(131); anything else is invalid. */
    if (mode < 128 || mode > 131) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException", "invalid light mode");
        return NJ_OK;
    }
    nj_iput(vm, NJ_THIS(args), light_f(vm, "_nj_mode", "I"), mode);
    return NJ_OK;
}

NJFN(m3g_light_getMode)
{
    ret->i = nj_iget(vm, NJ_THIS(args), light_f(vm, "_nj_mode", "I"));
    return NJ_OK;
}

NJFN(m3g_light_setColor)
{
    nj_iput(vm, NJ_THIS(args), light_f(vm, "_nj_color", "I"), NJ_ARG_INT(args, 0));
    return NJ_OK;
}

NJFN(m3g_light_getColor)
{
    ret->i = nj_iget(vm, NJ_THIS(args), light_f(vm, "_nj_color", "I"));
    return NJ_OK;
}

NJFN(m3g_light_setIntensity)
{
    nj_iput(vm, NJ_THIS(args), light_f(vm, "_nj_intensity", "F"),
            f2bits(NJ_ARG_FLOAT(args, 0)));
    return NJ_OK;
}

NJFN(m3g_light_getIntensity)
{
    ret->f = bits2f(nj_iget(vm, NJ_THIS(args), light_f(vm, "_nj_intensity", "F")));
    return NJ_OK;
}

NJFN(m3g_light_setSpotAngle)
{
    float ang = NJ_ARG_FLOAT(args, 0);

    /* [0, 90] degrees; the reference implementation accepts both ends. */
    if (ang < 0.0f || ang > 90.0f) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "spot angle outside [0, 90]");
        return NJ_OK;
    }
    nj_iput(vm, NJ_THIS(args), light_f(vm, "_nj_spotAngle", "F"), f2bits(ang));
    return NJ_OK;
}

NJFN(m3g_light_getSpotAngle)
{
    ret->f = bits2f(nj_iget(vm, NJ_THIS(args), light_f(vm, "_nj_spotAngle", "F")));
    return NJ_OK;
}

NJFN(m3g_light_setSpotExponent)
{
    float exp = NJ_ARG_FLOAT(args, 0);

    /* [0, 128]; anything outside is rejected and the value stays put. */
    if (exp < 0.0f || exp > 128.0f) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "spot exponent outside [0, 128]");
        return NJ_OK;
    }
    nj_iput(vm, NJ_THIS(args), light_f(vm, "_nj_spotExp", "F"), f2bits(exp));
    return NJ_OK;
}

NJFN(m3g_light_getSpotExponent)
{
    ret->f = bits2f(nj_iget(vm, NJ_THIS(args), light_f(vm, "_nj_spotExp", "F")));
    return NJ_OK;
}

NJFN(m3g_light_setAttenuation)
{
    nj_ref a = nj_rget(vm, NJ_THIS(args), light_f(vm, "_nj_atten", "[F"));
    float *d = a ? (float *)nj_array_data(a) : NULL;
    float c = NJ_ARG_FLOAT(args, 0);
    float l = NJ_ARG_FLOAT(args, 1);
    float q = NJ_ARG_FLOAT(args, 2);

    if (!d || a->length < 3) {
        return nj_throw_oom(vm);
    }
    /*
     * JSR 184, Light.setAttenuation: negative coefficients and an all-zero
     * triple are rejected, and the object keeps what it had.  The reference
     * implementation (FreeJ2ME-Plus, Light.java) throws the same way.
     */
    if (c < 0.0f || l < 0.0f || q < 0.0f ||
        (c == 0.0f && l == 0.0f && q == 0.0f)) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "invalid attenuation coefficients");
        return NJ_OK;
    }
    d[0] = c;
    d[1] = l;
    d[2] = q;
    return NJ_OK;
}

NJFN(m3g_light_getAttenuation)
{
    nj_ref a = nj_rget(vm, NJ_THIS(args), light_f(vm, "_nj_atten", "[F"));
    nj_ref out = NJ_ARG_REF(args, 0);
    float *d = a ? (float *)nj_array_data(a) : NULL;
    float *o = out ? (float *)nj_array_data(out) : NULL;

    if (!o || out->length < 3) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "the array must hold at least three elements");
    }
    if (d) {
        o[0] = d[0];
        o[1] = d[1];
        o[2] = d[2];
    }
    return NJ_OK;
}

/*
 * The mode constants are seeded at run time because a MIDlet compiled against
 * the real API has them inlined at its call sites: a Light built with
 * Light.DIRECTIONAL carries 129 whatever this runtime believes.  Leaving the
 * static fields at zero would make getMode() disagree with the value the
 * title passed to setMode() while both sides looked self-consistent - the
 * same trap List.IMPLICIT and RecordComparator.FOLLOWS fell into.
 */
nj_status nj_m3g_late_init(nj_vm *vm)
{
    /*
     * JSR 184 fixes every one of these numbers, and a MIDlet carries the
     * values javac inlined from whatever it compiled against - so a constant
     * this runtime does not seed reads 0 and the game hands 0 back to us.
     * The values are from the JSR 184 class definitions, not from a guess.
     */
    static const struct { const char *cls; const char *name; nj_s4 value; } k[] = {
        { NJ_C_LIGHT, "AMBIENT", 128 }, { NJ_C_LIGHT, "DIRECTIONAL", 129 },
        { NJ_C_LIGHT, "OMNI", 130 },    { NJ_C_LIGHT, "SPOT", 131 },
        { NJ_C_POLY, "CULL_BACK", 160 },  { NJ_C_POLY, "CULL_FRONT", 161 },
        { NJ_C_POLY, "CULL_NONE", 162 },
        { NJ_C_POLY, "SHADE_FLAT", 164 }, { NJ_C_POLY, "SHADE_SMOOTH", 165 },
        { NJ_C_POLY, "WINDING_CCW", 168 }, { NJ_C_POLY, "WINDING_CW", 169 },
        { NJ_C_COMP, "ALPHA", 64 },      { NJ_C_COMP, "ALPHA_ADD", 65 },
        { NJ_C_COMP, "MODULATE", 66 },   { NJ_C_COMP, "MODULATE_X2", 67 },
        { NJ_C_COMP, "REPLACE", 68 },
        { NJ_C_TEX2D, "FILTER_BASE_LEVEL", 208 },
        { NJ_C_TEX2D, "FILTER_LINEAR", 209 },
        { NJ_C_TEX2D, "FILTER_NEAREST", 210 },
        { NJ_C_TEX2D, "FUNC_ADD", 224 }, { NJ_C_TEX2D, "FUNC_BLEND", 225 },
        { NJ_C_TEX2D, "FUNC_DECAL", 226 }, { NJ_C_TEX2D, "FUNC_MODULATE", 227 },
        { NJ_C_TEX2D, "FUNC_REPLACE", 228 },
        { NJ_C_TEX2D, "WRAP_CLAMP", 240 }, { NJ_C_TEX2D, "WRAP_REPEAT", 241 },
        /*
         * The PolygonMode, CompositingMode and Texture2D rows above have no
         * matching builtin field yet: those classes declare none of their JSR
         * constants today, so nj_field_lookup() returns NULL and the entries
         * are skipped.  They are deliberately kept as the forward half of the
         * fix for the remaining constant gap (see
         * docs/notes/2026-11-02-m3g-api-gaps.md): adding the missing field
         * declarations is a class-shape change and needs the append-only ABI
         * migration first, so it is a separate task.  Removing these rows
         * would only mean re-adding them then; with no field to write they
         * are ABI-neutral and harmless.
         *
         * The remaining declared-but-unseeded constants (Material, Fog,
         * KeyframeSequence, AnimationTrack) do have fields in their builtin
         * class tables, so seeding them is ABI-free and is done here.  Values
         * are the JSR 184 1.1 javadoc constant-values page; Material's four
         * are bit flags (1024/2048/4096/8192), not sequential enums.
         */
        { NJ_C_MAT, "AMBIENT", 1024 },    { NJ_C_MAT, "DIFFUSE", 2048 },
        { NJ_C_MAT, "EMISSIVE", 4096 },   { NJ_C_MAT, "SPECULAR", 8192 },
        { NJ_C_FOG, "EXPONENTIAL", 80 },  { NJ_C_FOG, "LINEAR", 81 },
        { NJ_C_KFS, "LINEAR", 176 },      { NJ_C_KFS, "SLERP", 177 },
        { NJ_C_KFS, "SPLINE", 178 },      { NJ_C_KFS, "SQUAD", 179 },
        { NJ_C_KFS, "STEP", 180 },        { NJ_C_KFS, "CONSTANT", 192 },
        { NJ_C_KFS, "LOOP", 193 },
        { NJ_C_ATRACK, "ALPHA", 256 },    { NJ_C_ATRACK, "AMBIENT_COLOR", 257 },
        { NJ_C_ATRACK, "COLOR", 258 },    { NJ_C_ATRACK, "CROP", 259 },
        { NJ_C_ATRACK, "DENSITY", 260 },  { NJ_C_ATRACK, "DIFFUSE_COLOR", 261 },
        { NJ_C_ATRACK, "EMISSIVE_COLOR", 262 },
        { NJ_C_ATRACK, "FAR_DISTANCE", 263 },
        { NJ_C_ATRACK, "FIELD_OF_VIEW", 264 },
        { NJ_C_ATRACK, "INTENSITY", 265 }, { NJ_C_ATRACK, "MORPH_WEIGHTS", 266 },
        { NJ_C_ATRACK, "NEAR_DISTANCE", 267 },
        { NJ_C_ATRACK, "ORIENTATION", 268 }, { NJ_C_ATRACK, "PICKABILITY", 269 },
        { NJ_C_ATRACK, "SCALE", 270 },    { NJ_C_ATRACK, "SHININESS", 271 },
        { NJ_C_ATRACK, "SPECULAR_COLOR", 272 },
        { NJ_C_ATRACK, "SPOT_ANGLE", 273 }, { NJ_C_ATRACK, "SPOT_EXPONENT", 274 },
        { NJ_C_ATRACK, "TRANSLATION", 275 }, { NJ_C_ATRACK, "VISIBILITY", 276 }
    };
    size_t i;

    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        nj_field *f = nj_field_lookup(vm, k[i].cls, k[i].name, "I", 1);
        if (f) {
            nj_field_write_int(vm, NULL, f, k[i].value);
        }
    }
    return NJ_OK;
}

static const nj_builtin_field o3d_fields[] = {
    { "_nj_userID", "I", NJ_ACC_PUBLIC },
    { "_nj_tracks", "L" NJ_C_VECTOR ";", NJ_ACC_PUBLIC },
    { "_nj_user", "Ljava/lang/Object;", NJ_ACC_PUBLIC },
};
static const nj_builtin_field xable_fields[] = {
    /*
     * The composite the renderer reads, and the four pieces the JSR keeps
     * apart (see xable_recompose()): translation, rotation, scale and the
     * matrix setTransform() stores.  All five are lazily allocated.
     */
    { "_nj_m", "[F", NJ_ACC_PUBLIC },
    { "_nj_t", "[F", NJ_ACC_PUBLIC },
    { "_nj_r", "[F", NJ_ACC_PUBLIC },
    { "_nj_s", "[F", NJ_ACC_PUBLIC },
    { "_nj_x", "[F", NJ_ACC_PUBLIC }
};
static const nj_builtin_field xform_fields[] = {
    { "_nj_m", "[F", NJ_ACC_PUBLIC }
};
static const nj_builtin_field node_fields[] = {
    { "_nj_render", "Z", NJ_ACC_PUBLIC },
    /*
     * The rendering enable flag with the default the spec gives it.  A Java
     * boolean field starts out false, and JSR 184 says a Node renders until
     * setRenderingEnable(false) says otherwise - so the flag the walk asks
     * about is this one, which is set only when a title speaks.  _nj_render
     * stays for isRenderingEnabled() and for anything that reads the field.
     */
    { "_nj_hidden", "Z", NJ_ACC_PUBLIC },
    { "_nj_alpha",  "F", NJ_ACC_PUBLIC },
    { "_nj_alphaSet", "Z", NJ_ACC_PUBLIC },
    { "_nj_parent", "L" NJ_C_NODE ";", NJ_ACC_PUBLIC },
    { "_nj_scope",  "I", NJ_ACC_PUBLIC },
    { "_nj_pick",   "Z", NJ_ACC_PUBLIC },
    { "_nj_alignZ",  "L" NJ_C_NODE ";", NJ_ACC_PUBLIC },
    { "_nj_alignZA", "I", NJ_ACC_PUBLIC },
    { "_nj_alignY",  "L" NJ_C_NODE ";", NJ_ACC_PUBLIC },
    { "_nj_alignYA", "I", NJ_ACC_PUBLIC },
};
static const nj_builtin_field group_fields[] = {
    { "_nj_kids", "L" NJ_C_VECTOR ";", NJ_ACC_PUBLIC }
};
static const nj_builtin_field world_fields[] = {
    { "_nj_cam", "L" NJ_C_CAMERA ";", NJ_ACC_PUBLIC },
    { "_nj_bg",  "L" NJ_C_BG ";", NJ_ACC_PUBLIC },
    /*
     * Every object the World's file declared, in table order.
     *
     * A file numbers its references one of three ways and a title that reads
     * its model out of the world by userID is entitled to get it; when the
     * reading chosen for the file is not the one its author used, the object is
     * in the file but not in the linked tree, the lookup answers null, and the
     * title calls addChild(null) - 毁灭战士3_10598 does exactly that.  Keeping
     * the table lets find() answer what the title asked for instead of what our
     * reading of the file produced.
     */
    { "_nj_all", "[L" NJ_C_O3D ";", NJ_ACC_PUBLIC }
};
static const nj_builtin_field camera_fields[] = {
    { "_nj_is_persp",    "Z", NJ_ACC_PUBLIC },
    { "_nj_is_parallel", "Z", NJ_ACC_PUBLIC },
    { "_nj_fovy",   "I", NJ_ACC_PUBLIC },
    { "_nj_height", "I", NJ_ACC_PUBLIC },
    { "_nj_aspect", "I", NJ_ACC_PUBLIC },
    { "_nj_near",   "I", NJ_ACC_PUBLIC },
    { "_nj_far",    "I", NJ_ACC_PUBLIC },
    /* A projection handed over as a matrix, used when set. */
    { "_nj_generic", "[F", NJ_ACC_PUBLIC },
};
static const nj_builtin_field bg_fields[] = {
    { "_nj_color",  "I", NJ_ACC_PUBLIC },
    { "_nj_cclear", "Z", NJ_ACC_PUBLIC },
    { "_nj_dclear", "Z", NJ_ACC_PUBLIC },
    /* An image behind the scene, with the window it is drawn through. */
    { "_nj_img",    "L" NJ_C_IMAGE2D ";", NJ_ACC_PUBLIC },
    { "_nj_immode", "I", NJ_ACC_PUBLIC },
    { "_nj_cropX",  "I", NJ_ACC_PUBLIC },
    { "_nj_cropY",  "I", NJ_ACC_PUBLIC },
    { "_nj_cropW",  "I", NJ_ACC_PUBLIC },
    { "_nj_cropH",  "I", NJ_ACC_PUBLIC },
    { "_nj_immodeY", "I", NJ_ACC_PUBLIC },
};
static const nj_builtin_field g3d_fields[] = {
    { "_nj_nlights", "I", NJ_ACC_PUBLIC },
    { "_nj_target", "Ljava/lang/Object;", NJ_ACC_PUBLIC },
    { "_nj_camera", "L" NJ_C_CAMERA ";", NJ_ACC_PUBLIC },
    { "_nj_cam_m",  "[F", NJ_ACC_PUBLIC },
    { "_nj_vx", "I", NJ_ACC_PUBLIC },
    { "_nj_vy", "I", NJ_ACC_PUBLIC },
    { "_nj_vw", "I", NJ_ACC_PUBLIC },
    { "_nj_vh", "I", NJ_ACC_PUBLIC },
    /* Graphics translation and clip captured at bindTarget. */
    { "_nj_btx", "I", NJ_ACC_PUBLIC },
    { "_nj_bty", "I", NJ_ACC_PUBLIC },
    { "_nj_bcx", "I", NJ_ACC_PUBLIC },
    { "_nj_bcy", "I", NJ_ACC_PUBLIC },
    { "_nj_bcw", "I", NJ_ACC_PUBLIC },
    { "_nj_bch", "I", NJ_ACC_PUBLIC },
    { "_nj_instance", "L" NJ_C_G3D ";", NJ_ACC_PUBLIC | NJ_ACC_STATIC },
    { "_nj_hints", "I", NJ_ACC_PUBLIC },
    { "_nj_depth", "Z", NJ_ACC_PUBLIC },
    { "_nj_drnear", "F", NJ_ACC_PUBLIC },
    { "_nj_drfar", "F", NJ_ACC_PUBLIC },
    { "_nj_lights", "[L" NJ_C_LIGHT ";", NJ_ACC_PUBLIC },
    { "_nj_lmats", "[F", NJ_ACC_PUBLIC },
    /* The software rasteriser's own state: 1/w per pixel (larger is
       nearer), the target dimensions, and the frame it was last
       cleared in - a title that never calls clear() still renders. */
    { "_nj_zbuf", "[I", NJ_ACC_PUBLIC },
    { "_nj_zw", "I", NJ_ACC_PUBLIC },
    { "_nj_zh", "I", NJ_ACC_PUBLIC },
    { "_nj_zframe", "I", NJ_ACC_PUBLIC },
};
static const nj_builtin_field appear_fields[] = {
    { "_nj_mat",  "L" NJ_C_MAT ";",   NJ_ACC_PUBLIC },
    { "_nj_pm",   "L" NJ_C_POLY ";",  NJ_ACC_PUBLIC },
    { "_nj_cm",   "L" NJ_C_COMP ";",  NJ_ACC_PUBLIC },
    { "_nj_tex0", "L" NJ_C_TEX2D ";", NJ_ACC_PUBLIC },
    { "_nj_tex1", "L" NJ_C_TEX2D ";", NJ_ACC_PUBLIC },
    { "_nj_layer", "I",               NJ_ACC_PUBLIC },
    { "_nj_fog", "L" NJ_C_FOG ";", NJ_ACC_PUBLIC },
};
static const nj_builtin_field varr_fields[] = {
    { "_nj_numVerts", "I", NJ_ACC_PUBLIC },
    { "_nj_numComp",  "I", NJ_ACC_PUBLIC },
    { "_nj_compSize", "I", NJ_ACC_PUBLIC },
    /* Where set() put its data.  Nothing reads these yet - this module does
     * not rasterise - but storing the reference is what lets step two find it
     * instead of the caller's data having been dropped on the floor. */
    { "_nj_data",     "[S", NJ_ACC_PUBLIC },
    { "_nj_first",    "I",  NJ_ACC_PUBLIC },
    { "_nj_count",    "I",  NJ_ACC_PUBLIC },
    { "_nj_ctype", "I", NJ_ACC_PUBLIC },
};
static const nj_builtin_field poly_fields[] = {
    { "_nj_winding", "I", NJ_ACC_PUBLIC },
    { "_nj_persp",   "Z", NJ_ACC_PUBLIC },
    { "_nj_culling", "I", NJ_ACC_PUBLIC },
    { "_nj_shading", "I", NJ_ACC_PUBLIC },
    { "_nj_twosided", "Z", NJ_ACC_PUBLIC },
    { "_nj_localcam", "Z", NJ_ACC_PUBLIC },
};
static const nj_builtin_field comp_fields[] = {
    { "_nj_blend",    "I", NJ_ACC_PUBLIC },
    { "_nj_dtest",    "I", NJ_ACC_PUBLIC },
    { "_nj_dwrite",   "I", NJ_ACC_PUBLIC },
    { "_nj_athresh",  "I", NJ_ACC_PUBLIC },
    { "_nj_awrite", "I", NJ_ACC_PUBLIC },
    { "_nj_cwrite", "I", NJ_ACC_PUBLIC },
    { "_nj_dofact", "F", NJ_ACC_PUBLIC },
    { "_nj_dounits", "F", NJ_ACC_PUBLIC },
};
static const nj_builtin_field tex2d_fields[] = {
    { "_nj_img",   "L" NJ_C_IMAGE2D ";", NJ_ACC_PUBLIC },
    { "_nj_blend", "I",                  NJ_ACC_PUBLIC },
    { "_nj_wrapS", "I",                  NJ_ACC_PUBLIC },
    { "_nj_wrapT", "I",                  NJ_ACC_PUBLIC },
    { "_nj_filtLevel", "I",              NJ_ACC_PUBLIC },
    { "_nj_filtImage", "I",              NJ_ACC_PUBLIC },
    { "_nj_blendcolor", "I", NJ_ACC_PUBLIC },
};
static const nj_builtin_field sprite_fields[] = {
    { "_nj_img", "L" NJ_C_IMAGE2D ";", NJ_ACC_PUBLIC },
    { "_nj_app", "L" NJ_C_APPEAR ";",  NJ_ACC_PUBLIC },
    { "_nj_scaled", "Z", NJ_ACC_PUBLIC },
    { "_nj_cropX", "I", NJ_ACC_PUBLIC },
    { "_nj_cropY", "I", NJ_ACC_PUBLIC },
    { "_nj_cropW", "I", NJ_ACC_PUBLIC },
    { "_nj_cropH", "I", NJ_ACC_PUBLIC },
};
static const nj_builtin_field mesh_fields[] = {
    { "_nj_vb",   "L" NJ_C_VBUF ";", NJ_ACC_PUBLIC },
    { "_nj_ib",   "L" NJ_C_IBUF ";", NJ_ACC_PUBLIC },
    { "_nj_ibs",  "[L" NJ_C_IBUF ";", NJ_ACC_PUBLIC },
    { "_nj_subs", "L" NJ_C_VECTOR ";", NJ_ACC_PUBLIC },
    { "_nj_nsub", "I",                NJ_ACC_PUBLIC }
};
/*
 * javax.microedition.m3g.TriangleStripArray
 *
 * Geometry a title assembles by hand.  Measured over the whole collected
 * corpus, the only members any title actually uses are the two constructors
 * (TriangleStripArray([I[I) and TriangleStripArray(I[I)); the getters below
 * are here because they read back what those constructors stored, and a test
 * cannot check storage without them.
 *
 * The strip lengths are KEPT.  The rasteriser does not exist yet, and
 * accepting a strip and forgetting it is how a "supported" class becomes a
 * wrong picture later.
 */
static const nj_builtin_field tsa_fields[] = {
    { "_nj_lengths", "[I", 0 },
    { "_nj_strips",  "I",  0 },
    { "_nj_first",   "I",  0 }
};

/*
 * Validate a strip table before it can reach the rasteriser.  jr_primitives()
 * trusts idx[first + i] and walks exactly the length the table names, so a
 * length that runs past the index array is a heap read overrun; a length
 * below three is an invalid strip, and a NULL table is a NullPointerException.
 * The specification makes all of these constructor-time exceptions, which also
 * means the renderer can keep its fast path free of per-triangle checks.
 *
 * explicit_indices distinguishes the two constructors:
 *   TriangleStripArray(int[] indices, int[] stripLengths) - the lengths must
 *   add up to at most indices.length;
 *   TriangleStripArray(int firstIndex, int[] stripLengths) - the indices are
 *   implicit (firstIndex, firstIndex + 1, ...), so only the addressable int
 *   range has to be respected; jr_vertex() already rejects vertex indices
 *   past the vertex buffer.
 */
static nj_status m3g_tsa_check_lengths(nj_vm *vm, nj_ref lens, nj_s4 limit,
                                       int explicit_indices)
{
    nj_s4 i, n;
    nj_u8 total = 0;
    const nj_s4 *p;

    if (!lens) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "strip lengths array cannot be null.");
    }
    n = (nj_s4)nj_array_length(lens);
    p = n > 0 ? (const nj_s4 *)nj_array_data(lens) : NULL;
    for (i = 0; i < n; i++) {
        if (!p) {
            return nj_throw(vm, "java/lang/IllegalArgumentException",
                            "strip lengths have no storage");
        }
        if (p[i] < 3) {
            return nj_throw(vm, "java/lang/IllegalArgumentException",
                            "a triangle strip has at least three vertices");
        }
        total += (nj_u8)p[i];
    }
    if (explicit_indices) {
        if (total > (nj_u8)limit) {
            return nj_throw(vm, "java/lang/IllegalArgumentException",
                            "strip lengths run past the index array");
        }
    } else if ((nj_u8)limit + total > (nj_u8)0x7FFFFFFFu) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "the strip array's index range overflows an int");
    }
    return NJ_OK;
}

NJFN(m3g_tsa_init_lengths)
{
    nj_ref self = NJ_THIS(args);
    nj_ref idx = NJ_ARG_REF(args, 0);
    nj_ref lens = NJ_ARG_REF(args, 1);
    nj_status st;

    if (!idx) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "index array cannot be null.");
    }
    st = m3g_tsa_check_lengths(vm, lens, (nj_s4)nj_array_length(idx), 1);
    if (st != NJ_OK) {
        return st;
    }

    /*
     * TriangleStripArray(int[] indices, int[] stripLengths): the first array
     * is the indices, the second the lengths.  Storing the first as the
     * lengths - which is what this did - made every vertex index a strip
     * length, so a strip drew the wrong triangles or none at all.
     */
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_IBUF, "_nj_ib_data", "[I", 0),
            idx);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_IBUF, "_nj_ib_count", "I", 0),
            (nj_s4)idx->length);
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_TSA, "_nj_lengths", "[I", 0),
            lens);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_TSA, "_nj_strips", "I", 0),
            (nj_s4)(lens ? lens->length : 0));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_TSA, "_nj_first", "I", 0), 0);
    return NJ_OK;
}

NJFN(m3g_tsa_init_first)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 first = NJ_ARG_INT(args, 0);
    nj_ref lens = NJ_ARG_REF(args, 1);
    nj_status st;

    if (first < 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "firstIndex cannot be negative");
    }
    st = m3g_tsa_check_lengths(vm, lens, first, 0);
    if (st != NJ_OK) {
        return st;
    }
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_TSA, "_nj_lengths", "[I", 0),
            lens);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_TSA, "_nj_strips", "I", 0),
            (nj_s4)(lens ? lens->length : 0));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_TSA, "_nj_first", "I", 0),
            first);
    return NJ_OK;
}

NJFN(m3g_tsa_getStripCount)
{
    ret->i = nj_field_read_int(vm, NJ_THIS(args),
                               nj_field_lookup(vm, NJ_C_TSA, "_nj_strips",
                                               "I", 0));
    return NJ_OK;
}

NJFN(m3g_tsa_getIndexCount)
{
    nj_ref lens = nj_rget(vm, NJ_THIS(args),
                          nj_field_lookup(vm, NJ_C_TSA, "_nj_lengths", "[I",
                                          0));
    nj_s4 i, total = 0;

    if (lens) {
        for (i = 0; i < (nj_s4)lens->length; i++) {
            total += ((nj_s4 *)lens->u.bytes)[i];
        }
    }
    ret->i = total;
    return NJ_OK;
}

NJFN(m3g_tsa_getStripLengths)
{
    nj_ref self = NJ_THIS(args);
    nj_ref lens = nj_rget(vm, self,
                          nj_field_lookup(vm, NJ_C_TSA, "_nj_lengths", "[I",
                                          0));
    nj_ref dst = NJ_ARG_REF(args, 0);
    nj_s4 i;

    if (!dst || !lens) {
        return NJ_OK;
    }
    if ((nj_s4)lens->length > (nj_s4)dst->length) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "the array is too short for the strip lengths");
        return NJ_OK;
    }
    for (i = 0; i < (nj_s4)lens->length; i++) {
        ((nj_s4 *)dst->u.bytes)[i] = ((nj_s4 *)lens->u.bytes)[i];
    }
    return NJ_OK;
}

static const nj_builtin_method tsa_methods[] = {
    M("<init>",          "([I[I)V", NJ_ACC_PUBLIC),
    M("<init>",          "(I[I)V",  NJ_ACC_PUBLIC),
    M("getStripCount",   "()I",     NJ_ACC_PUBLIC),
    M("getIndexCount",   "()I",     NJ_ACC_PUBLIC),
    M("getStripLengths", "([I)V",   NJ_ACC_PUBLIC)
};

static const nj_builtin_field img2d_fields[] = {
    { "_nj_fmt",    "I",   NJ_ACC_PUBLIC },
    { "_nj_w",      "I",   NJ_ACC_PUBLIC },
    { "_nj_h",      "I",   NJ_ACC_PUBLIC },
    { "_nj_pixels", "[B",  NJ_ACC_PUBLIC },
    { "_nj_image",  "Ljavax/microedition/lcdui/Image;", NJ_ACC_PUBLIC },
    { "_nj_palette", "[B", NJ_ACC_PUBLIC },
    { "_nj_mips",   "[B",  NJ_ACC_PUBLIC },
};

static const nj_builtin_method o3d_methods[] = {
    M("setUserID",             "(I)V",                     NJ_ACC_PUBLIC),
    M("getUserID",             "()I",                      NJ_ACC_PUBLIC),
    M("addAnimationTrack",     "(L" NJ_C_ATRACK ";)V",     NJ_ACC_PUBLIC),
    M("animate",               "(I)I",                     NJ_ACC_PUBLIC),
    M("duplicate",             "()L" NJ_C_O3D ";",         NJ_ACC_PUBLIC),
    M("find",                  "(I)L" NJ_C_O3D ";",        NJ_ACC_PUBLIC),
    M("getAnimationTrack",     "(I)L" NJ_C_ATRACK ";",     NJ_ACC_PUBLIC),
    M("getAnimationTrackCount","()I",                      NJ_ACC_PUBLIC),
    M("getReferences", "([Ljavax/microedition/m3g/Object3D;)I", NJ_ACC_PUBLIC),
    M("setUserObject", "(Ljava/lang/Object;)V", NJ_ACC_PUBLIC),
    M("getUserObject", "()Ljava/lang/Object;", NJ_ACC_PUBLIC),
    M("removeAnimationTrack", "(Ljavax/microedition/m3g/AnimationTrack;)V", NJ_ACC_PUBLIC),
};
static const nj_builtin_method transform_methods[] = {
    M("<init>",        "()V",                       NJ_ACC_PUBLIC),
    M("setIdentity",   "()V",                       NJ_ACC_PUBLIC),
    M("get",           "([F)V",                     NJ_ACC_PUBLIC),
    M("set",           "([F)V",                     NJ_ACC_PUBLIC),
    M("set",           "(L" NJ_C_XFORM ";)V",       NJ_ACC_PUBLIC),
    M("postMultiply",  "(L" NJ_C_XFORM ";)V",       NJ_ACC_PUBLIC),
    M("postTranslate", "(FFF)V",                    NJ_ACC_PUBLIC),
    M("postScale",     "(FFF)V",                    NJ_ACC_PUBLIC),
    M("postRotate",    "(FFFF)V",                   NJ_ACC_PUBLIC),
    M("invert",        "()V",                       NJ_ACC_PUBLIC),
    M("transform",     "([F)V",                     NJ_ACC_PUBLIC),
    M("transpose",     "()V",                      NJ_ACC_PUBLIC),
    M("<init>", "(Ljavax/microedition/m3g/Transform;)V", NJ_ACC_PUBLIC),
    M("postRotateQuat", "(FFFF)V", NJ_ACC_PUBLIC),
    M("transform", "(Ljavax/microedition/m3g/VertexArray;[FZ)V", NJ_ACC_PUBLIC),
};
static const nj_builtin_method xable_methods[] = {
    M("setTransform",     "(L" NJ_C_XFORM ";)V", NJ_ACC_PUBLIC),
    M("getTransform",     "(L" NJ_C_XFORM ";)V", NJ_ACC_PUBLIC),
    M("getMatrix",        "([F)V",               NJ_ACC_PUBLIC),
    M("setScale",         "(FFF)V",              NJ_ACC_PUBLIC),
    M("getScale",         "([F)V",               NJ_ACC_PUBLIC),
    M("setOrientation",   "(FFFF)V",             NJ_ACC_PUBLIC),
    M("getOrientation",   "([F)V",               NJ_ACC_PUBLIC),
    M("setTranslation",   "(FFF)V",              NJ_ACC_PUBLIC),
    M("getTranslation",   "([F)V",               NJ_ACC_PUBLIC),
    M("translate",            "(FFF)V",              NJ_ACC_PUBLIC),
    M("scale",                "(FFF)V",              NJ_ACC_PUBLIC),
    M("postRotate",           "(FFFF)V",             NJ_ACC_PUBLIC),
    M("getCompositeTransform","(L" NJ_C_XFORM ";)V", NJ_ACC_PUBLIC),
    M("preRotate", "(FFFF)V", NJ_ACC_PUBLIC),
};
static const nj_builtin_method node_methods[] = {
    M("setRenderingEnable", "(Z)V",                    NJ_ACC_PUBLIC),
    M("isRenderingEnabled", "()Z",                     NJ_ACC_PUBLIC),
    M("setAlphaFactor",     "(F)V",                    NJ_ACC_PUBLIC),
    M("getParent",          "()L" NJ_C_NODE ";",       NJ_ACC_PUBLIC),
    M("getRootNode",        "()L" NJ_C_NODE ";",       NJ_ACC_PUBLIC),
    M("getTransformTo",     "(L" NJ_C_NODE ";L" NJ_C_XFORM ";)Z", NJ_ACC_PUBLIC),
    M("setScope",           "(I)V",                    NJ_ACC_PUBLIC),
    M("getScope",           "()I",                     NJ_ACC_PUBLIC),
    M("setPickingEnable",   "(Z)V",                    NJ_ACC_PUBLIC),
    M("isPickingEnabled",   "()Z",                     NJ_ACC_PUBLIC),
    M("setAlignment", "(L" NJ_C_NODE ";IL" NJ_C_NODE ";I)V", NJ_ACC_PUBLIC),
    M("getAlphaFactor", "()F", NJ_ACC_PUBLIC),
    M("align", "(Ljavax/microedition/m3g/Node;)V", NJ_ACC_PUBLIC),
    M("getAlignmentTarget", "(I)I", NJ_ACC_PUBLIC),
    M("getAlignmentReference", "(I)Ljavax/microedition/m3g/Node;", NJ_ACC_PUBLIC),
};
static const nj_builtin_method group_methods[] = {
    M("addChild",       "(L" NJ_C_NODE ";)V",          NJ_ACC_PUBLIC),
    M("removeChild",    "(L" NJ_C_NODE ";)V",          NJ_ACC_PUBLIC),
    M("getChild",       "(I)L" NJ_C_NODE ";",          NJ_ACC_PUBLIC),
    M("getChildCount",  "()I",                         NJ_ACC_PUBLIC),
    M("<init>", "()V", NJ_ACC_PUBLIC),
    M("pick", "(IFFFFFFLjavax/microedition/m3g/RayIntersection;)Z", NJ_ACC_PUBLIC),
    M("pick", "(IFFLjavax/microedition/m3g/Camera;Ljavax/microedition/m3g/RayIntersection;)Z", NJ_ACC_PUBLIC),
};
static const nj_builtin_method world_methods[] = {
    M("setActiveCamera", "(L" NJ_C_CAMERA ";)V",   NJ_ACC_PUBLIC),
    M("getActiveCamera", "()L" NJ_C_CAMERA ";",    NJ_ACC_PUBLIC),
    M("setBackground",   "(L" NJ_C_BG ";)V",       NJ_ACC_PUBLIC),
    M("getBackground",   "()L" NJ_C_BG ";",        NJ_ACC_PUBLIC),
    M("<init>", "()V", NJ_ACC_PUBLIC),
};
static const nj_builtin_method camera_methods[] = {
    M("setPerspective", "(FFFF)V",                NJ_ACC_PUBLIC),
    M("setParallel",    "(FFFF)V",                NJ_ACC_PUBLIC),
    M("getProjection",  "(L" NJ_C_XFORM ";)I",    NJ_ACC_PUBLIC),
    M("setGeneric",     "(L" NJ_C_XFORM ";)V",  NJ_ACC_PUBLIC),
    M("<init>", "()V", NJ_ACC_PUBLIC),
    M("getProjection", "([F)I", NJ_ACC_PUBLIC),
};
static const nj_builtin_method bg_methods[] = {
    M("setColor",            "(I)V", NJ_ACC_PUBLIC),
    M("setColorClearEnable", "(Z)V", NJ_ACC_PUBLIC),
    M("setDepthClearEnable", "(Z)V", NJ_ACC_PUBLIC),
    M("isColorClearEnabled", "()Z", NJ_ACC_PUBLIC),
    M("isDepthClearEnabled", "()Z", NJ_ACC_PUBLIC),
    M("setImage",            "(L" NJ_C_IMAGE2D ";)V", NJ_ACC_PUBLIC),
    M("getImage",            "()L" NJ_C_IMAGE2D ";", NJ_ACC_PUBLIC),
    M("setImageMode",        "(II)V", NJ_ACC_PUBLIC),
    M("getImageMode",        "()I",  NJ_ACC_PUBLIC),
    M("setCrop",             "(IIII)V", NJ_ACC_PUBLIC),
    M("getCropX",            "()I", NJ_ACC_PUBLIC),
    M("getCropY",            "()I", NJ_ACC_PUBLIC),
    M("getCropWidth",        "()I", NJ_ACC_PUBLIC),
    M("getCropHeight",       "()I", NJ_ACC_PUBLIC),
    M("<init>", "()V", NJ_ACC_PUBLIC),
    M("getColor", "()I", NJ_ACC_PUBLIC),
    M("getImageModeX", "()I", NJ_ACC_PUBLIC),
    M("getImageModeY", "()I", NJ_ACC_PUBLIC),
};
static const nj_builtin_method g3d_methods[] = {
    M("<init>",        "()V",                        NJ_ACC_PUBLIC),
    M("getInstance",   "()L" NJ_C_G3D ";",           NJ_ACC_PUBLIC | NJ_ACC_STATIC),
    M("bindTarget",    "(Ljava/lang/Object;)V",      NJ_ACC_PUBLIC),
    M("bindTarget",    "(Ljava/lang/Object;ZI)V",    NJ_ACC_PUBLIC),
    M("releaseTarget", "()V",                        NJ_ACC_PUBLIC),
    M("setViewport",   "(IIII)V",                    NJ_ACC_PUBLIC),
    M("setCamera",     "(L" NJ_C_CAMERA ";L" NJ_C_XFORM ";)V", NJ_ACC_PUBLIC),
    M("clear",         "(L" NJ_C_BG ";)V",           NJ_ACC_PUBLIC),
    M("render",        "(L" NJ_C_WORLD ";)V",        NJ_ACC_PUBLIC),
    M("render",        "(L" NJ_C_NODE ";L" NJ_C_XFORM ";)V", NJ_ACC_PUBLIC),
    M("resetLights",   "()V",                        NJ_ACC_PUBLIC),
    M("addLight",      "(L" NJ_C_LIGHT ";L" NJ_C_XFORM ";)I", NJ_ACC_PUBLIC),
    M("getTarget", "()Ljava/lang/Object;", NJ_ACC_PUBLIC),
    M("getHints", "()I", NJ_ACC_PUBLIC),
    M("isDepthBufferEnabled", "()Z", NJ_ACC_PUBLIC),
    M("getViewportX", "()I", NJ_ACC_PUBLIC),
    M("getViewportY", "()I", NJ_ACC_PUBLIC),
    M("getViewportWidth", "()I", NJ_ACC_PUBLIC),
    M("getViewportHeight", "()I", NJ_ACC_PUBLIC),
    M("setDepthRange", "(FF)V", NJ_ACC_PUBLIC),
    M("getDepthRangeNear", "()F", NJ_ACC_PUBLIC),
    M("getDepthRangeFar", "()F", NJ_ACC_PUBLIC),
    M("render", "(Ljavax/microedition/m3g/VertexBuffer;Ljavax/microedition/m3g/IndexBuffer;Ljavax/microedition/m3g/Appearance;Ljavax/microedition/m3g/Transform;I)V", NJ_ACC_PUBLIC),
    M("render", "(Ljavax/microedition/m3g/VertexBuffer;Ljavax/microedition/m3g/IndexBuffer;Ljavax/microedition/m3g/Appearance;Ljavax/microedition/m3g/Transform;)V", NJ_ACC_PUBLIC),
    M("getCamera", "(Ljavax/microedition/m3g/Transform;)Ljavax/microedition/m3g/Camera;", NJ_ACC_PUBLIC),
    M("setLight", "(ILjavax/microedition/m3g/Light;Ljavax/microedition/m3g/Transform;)V", NJ_ACC_PUBLIC),
    M("getLightCount", "()I", NJ_ACC_PUBLIC),
    M("getLight", "(ILjavax/microedition/m3g/Transform;)Ljavax/microedition/m3g/Light;", NJ_ACC_PUBLIC),
    /* Static: it describes the implementation, not an instance. */
    M("getProperties", "()Ljava/util/Hashtable;", NJ_ACC_PUBLIC | NJ_ACC_STATIC),
};
static const nj_builtin_method loader_methods[] = {
    M("load", "(Ljava/lang/String;)[L" NJ_C_O3D ";", NJ_ACC_PUBLIC | NJ_ACC_STATIC),
    M("load", "([BI)[L" NJ_C_O3D ";", NJ_ACC_PUBLIC | NJ_ACC_STATIC)
};
static const nj_builtin_method appear_methods[] = {
    M("setMaterial",        "(L" NJ_C_MAT ";)" "V",     NJ_ACC_PUBLIC),
    M("setPolygonMode",     "(L" NJ_C_POLY ";)V",       NJ_ACC_PUBLIC),
    M("getPolygonMode",     "()L" NJ_C_POLY ";",        NJ_ACC_PUBLIC),
    M("setCompositingMode", "(L" NJ_C_COMP ";)V",       NJ_ACC_PUBLIC),
    M("getCompositingMode", "()L" NJ_C_COMP ";",        NJ_ACC_PUBLIC),
    M("setTexture",         "(IL" NJ_C_TEX2D ";)V",     NJ_ACC_PUBLIC),
    M("getTexture",         "(I)L" NJ_C_TEX2D ";",      NJ_ACC_PUBLIC),
    M("setLayer",           "(I)V",                     NJ_ACC_PUBLIC),
    M("<init>", "()V", NJ_ACC_PUBLIC),
    M("getLayer", "()I", NJ_ACC_PUBLIC),
    M("setFog", "(Ljavax/microedition/m3g/Fog;)V", NJ_ACC_PUBLIC),
    M("getFog", "()Ljavax/microedition/m3g/Fog;", NJ_ACC_PUBLIC),
    M("getMaterial", "()Ljavax/microedition/m3g/Material;", NJ_ACC_PUBLIC),
};
/*
 * VertexBuffer's default colour, from 急速公路狂飙－新年版_84.  VertexBuffer had
 * no fields and no methods of its own, so both are new; a colour with no getter
 * is a colour the caller cannot check, and both directions are here.
 */
NJFN(m3g_vbuf_setDefaultColor)
{
    nj_iput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_VBUF, "_nj_defColor", "I", 0),
            NJ_ARG_INT(args, 0));
    return NJ_OK;
}

NJFN(m3g_vbuf_getDefaultColor)
{
    ret->i = nj_field_read_int(vm, NJ_THIS(args),
                               nj_field_lookup(vm, NJ_C_VBUF, "_nj_defColor",
                                               "I", 0));
    return NJ_OK;
}

NJFN(m3g_vbuf_setPositions)
{
    nj_ref self = NJ_THIS(args), positions = NJ_ARG_REF(args, 0);
    nj_ref bias = NJ_ARG_REF(args, 2), copy = NULL;
    nj_u4 mark;

    if (positions && bias && bias->length < 3u) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "position bias needs three floats");
    }
    /* The JSR copies the bias values. Minecraft builds terrain parts using
     * one scratch array; retaining it moves every older part on each update. */
    mark = nj_root_mark(vm);
    nj_root(vm, self);
    nj_root(vm, positions);
    nj_root(vm, bias);
    if (positions && bias) {
        copy = nj_array_new(vm, "F", 3u);
        if (!copy) {
            nj_root_release(vm, mark);
            return nj_throw_oom(vm);
        }
        memcpy(nj_array_data(copy), nj_array_data(bias), 3u * sizeof(float));
    }
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_positions",
                                      "L" NJ_C_VARR ";", 0), positions);
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_bias", "F", 0),
            f2bits(positions ? NJ_ARG_FLOAT(args, 1) : 1.0f));
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_scale", "[F", 0), copy);
    nj_root_release(vm, mark);
    return NJ_OK;
}

NJFN(m3g_vbuf_setColors)
{
    nj_rput(vm, NJ_THIS(args),
            nj_field_lookup(vm, NJ_C_VBUF, "_nj_colors",
                            "L" NJ_C_VARR ";", 0), NJ_ARG_REF(args, 0));
    return NJ_OK;
}

/* The float[]+float[] form of the same call, which is the one
 * 急速公路狂飙－新年版_84 actually uses.  Same three things are kept. */
NJFN(m3g_vbuf_setTexCoords_ff)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_texUnit", "I", 0),
            NJ_ARG_INT(args, 0));
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_tex0",
                                      "L" NJ_C_VARR ";", 0), NJ_ARG_REF(args, 1));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_texScale", "F", 0),
            f2bits(NJ_ARG_FLOAT(args, 2)));
    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_texBias", "[F", 0),
            NJ_ARG_REF(args, 3));
    return NJ_OK;
}

NJFN(m3g_vbuf_setTexCoords)
{
    nj_ref self = NJ_THIS(args);

    nj_rput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_tex0",
                                      "L" NJ_C_VARR ";", 0), NJ_ARG_REF(args, 1));
    nj_iput(vm, self, nj_field_lookup(vm, NJ_C_VBUF, "_nj_texOff", "I", 0),
            NJ_ARG_INT(args, 2));
    return NJ_OK;
}

static const nj_builtin_field vbuf_fields[] = {
    { "_nj_defColor",  "I",              NJ_ACC_PUBLIC },
    /* The four arrays a Mesh is built from, kept together with the offsets
     * they were given.  Stored, not consumed: this module still does not
     * rasterise, and dropping them would mean step two has nothing to read. */
    { "_nj_positions", "L" NJ_C_VARR ";", NJ_ACC_PUBLIC },
    { "_nj_bias",      "F",              NJ_ACC_PUBLIC },
    { "_nj_scale",     "[F",             NJ_ACC_PUBLIC },
    { "_nj_colors",    "L" NJ_C_VARR ";", NJ_ACC_PUBLIC },
    { "_nj_tex0",      "L" NJ_C_VARR ";", NJ_ACC_PUBLIC },
    { "_nj_texBias",   "[F",             NJ_ACC_PUBLIC },
    { "_nj_texScale",  "F",              NJ_ACC_PUBLIC },
    { "_nj_texOff",    "I",              NJ_ACC_PUBLIC },
    { "_nj_texUnit",   "I",              NJ_ACC_PUBLIC },
    { "_nj_normals", "L" NJ_C_VARR ";", NJ_ACC_PUBLIC },
};
static const nj_builtin_method vbuf_methods[] = {
    M("setDefaultColor", "(I)V", NJ_ACC_PUBLIC),
    M("getDefaultColor", "()I",  NJ_ACC_PUBLIC),
    M("setPositions",    "(L" NJ_C_VARR ";F[F)V", NJ_ACC_PUBLIC),
    M("setColors",       "(L" NJ_C_VARR ";)V",    NJ_ACC_PUBLIC),
    M("setTexCoords",    "(IL" NJ_C_VARR ";I)V",  NJ_ACC_PUBLIC),
    M("setTexCoords",    "(IL" NJ_C_VARR ";F[F)V", NJ_ACC_PUBLIC),
    M("<init>", "()V", NJ_ACC_PUBLIC),
    M("getVertexCount", "()I", NJ_ACC_PUBLIC),
    M("setNormals", "(Ljavax/microedition/m3g/VertexArray;)V", NJ_ACC_PUBLIC),
    M("getPositions", "([F)Ljavax/microedition/m3g/VertexArray;", NJ_ACC_PUBLIC),
    M("getTexCoords", "(I[F)Ljavax/microedition/m3g/VertexArray;", NJ_ACC_PUBLIC),
    M("getNormals", "()Ljavax/microedition/m3g/VertexArray;", NJ_ACC_PUBLIC),
    M("getColors", "()Ljavax/microedition/m3g/VertexArray;", NJ_ACC_PUBLIC),
};

static const nj_builtin_method varr_methods[] = {
    M("<init>",             "(III)V", NJ_ACC_PUBLIC),
    M("getVertexCount",     "()I",    NJ_ACC_PUBLIC),
    M("getComponentCount",  "()I",    NJ_ACC_PUBLIC),
    M("getComponentSize",   "()I",    NJ_ACC_PUBLIC),
    M("set",                "(II[S)V", NJ_ACC_PUBLIC),
    M("set", "(II[B)V", NJ_ACC_PUBLIC),
    M("getComponentType", "()I", NJ_ACC_PUBLIC),
    M("get", "(II[S)V", NJ_ACC_PUBLIC),
    M("get", "(II[B)V", NJ_ACC_PUBLIC),
};
static const nj_builtin_method poly_methods[] = {
    M("setWinding",                   "(I)V", NJ_ACC_PUBLIC),
    M("setPerspectiveCorrectionEnable", "(Z)V", NJ_ACC_PUBLIC),
    M("setCulling",                   "(I)V", NJ_ACC_PUBLIC),
    M("getCulling",                   "()I",  NJ_ACC_PUBLIC),
    M("setShading",                   "(I)V", NJ_ACC_PUBLIC),
    M("getShading",                   "()I",  NJ_ACC_PUBLIC),
    M("setTwoSidedLightingEnable",    "(Z)V", NJ_ACC_PUBLIC),
    M("isTwoSidedLightingEnabled",    "()Z",  NJ_ACC_PUBLIC),
    M("<init>", "()V", NJ_ACC_PUBLIC),
    M("getWinding", "()I", NJ_ACC_PUBLIC),
    M("setLocalCameraLightingEnable", "(Z)V", NJ_ACC_PUBLIC),
    M("isLocalCameraLightingEnabled", "()Z", NJ_ACC_PUBLIC),
    M("isPerspectiveCorrectionEnabled", "()Z", NJ_ACC_PUBLIC),
};
static const nj_builtin_method comp_methods[] = {
    M("setBlending",        "(I)V", NJ_ACC_PUBLIC),
    M("getBlending",        "()I",  NJ_ACC_PUBLIC),
    M("setAlphaThreshold",  "(F)V", NJ_ACC_PUBLIC),
    M("setDepthTestEnable", "(Z)V", NJ_ACC_PUBLIC),
    M("setDepthWriteEnable","(Z)V", NJ_ACC_PUBLIC),
    M("<init>", "()V", NJ_ACC_PUBLIC),
    M("getAlphaThreshold", "()F", NJ_ACC_PUBLIC),
    M("setAlphaWriteEnable", "(Z)V", NJ_ACC_PUBLIC),
    M("isAlphaWriteEnabled", "()Z", NJ_ACC_PUBLIC),
    M("setColorWriteEnable", "(Z)V", NJ_ACC_PUBLIC),
    M("isColorWriteEnabled", "()Z", NJ_ACC_PUBLIC),
    M("isDepthWriteEnabled", "()Z", NJ_ACC_PUBLIC),
    M("isDepthTestEnabled", "()Z", NJ_ACC_PUBLIC),
    M("setDepthOffset", "(FF)V", NJ_ACC_PUBLIC),
    M("getDepthOffsetFactor", "()F", NJ_ACC_PUBLIC),
    M("getDepthOffsetUnits", "()F", NJ_ACC_PUBLIC),
};
static const nj_builtin_method tex2d_methods[] = {
    M("<init>",      "(L" NJ_C_IMAGE2D ";)V", NJ_ACC_PUBLIC),
    M("setImage",    "(L" NJ_C_IMAGE2D ";)V", NJ_ACC_PUBLIC),
    M("setBlending", "(I)V",                  NJ_ACC_PUBLIC),
    M("setWrapping", "(II)V",                 NJ_ACC_PUBLIC),
    M("setFiltering", "(II)V",                NJ_ACC_PUBLIC),
    M("getFiltering", "()I",                  NJ_ACC_PUBLIC),
    M("getImage",     "()L" NJ_C_IMAGE2D ";",  NJ_ACC_PUBLIC),
    M("getLevelFilter", "()I", NJ_ACC_PUBLIC),
    M("getImageFilter", "()I", NJ_ACC_PUBLIC),
    M("getWrappingS", "()I", NJ_ACC_PUBLIC),
    M("getWrappingT", "()I", NJ_ACC_PUBLIC),
    M("getBlending", "()I", NJ_ACC_PUBLIC),
    M("setBlendColor", "(I)V", NJ_ACC_PUBLIC),
    M("getBlendColor", "()I", NJ_ACC_PUBLIC),
};
static const nj_builtin_method sprite_methods[] = {
    M("<init>",        "(ZL" NJ_C_IMAGE2D ";L" NJ_C_APPEAR ";)V", NJ_ACC_PUBLIC),
    M("setImage",      "(L" NJ_C_IMAGE2D ";)V", NJ_ACC_PUBLIC),
    M("setAppearance", "(L" NJ_C_APPEAR ";)V",  NJ_ACC_PUBLIC),
    M("isScaled", "()Z", NJ_ACC_PUBLIC),
    M("getAppearance", "()Ljavax/microedition/m3g/Appearance;", NJ_ACC_PUBLIC),
    M("getImage", "()Ljavax/microedition/m3g/Image2D;", NJ_ACC_PUBLIC),
    M("setCrop", "(IIII)V", NJ_ACC_PUBLIC),
    M("getCropX", "()I", NJ_ACC_PUBLIC),
    M("getCropY", "()I", NJ_ACC_PUBLIC),
    M("getCropWidth", "()I", NJ_ACC_PUBLIC),
    M("getCropHeight", "()I", NJ_ACC_PUBLIC),
};
static const nj_builtin_method mesh_methods[] = {
    M("<init>",           "(L" NJ_C_VBUF ";L" NJ_C_IBUF ";L" NJ_C_APPEAR ";)V",
                          NJ_ACC_PUBLIC),
    M("<init>",           "(L" NJ_C_VBUF ";[L" NJ_C_IBUF ";[L" NJ_C_APPEAR ";)V",
                          NJ_ACC_PUBLIC),
    M("getVertexBuffer",  "()L" NJ_C_VBUF ";",        NJ_ACC_PUBLIC),
    M("setVertexBuffer",  "(L" NJ_C_VBUF ";)V",       NJ_ACC_PUBLIC),
    M("getIndexBuffer",   "(I)L" NJ_C_IBUF ";",       NJ_ACC_PUBLIC),
    M("getSubmeshCount",  "()I",                      NJ_ACC_PUBLIC),
    M("setAppearance",    "(IL" NJ_C_APPEAR ";)V",    NJ_ACC_PUBLIC),
    M("getAppearance",    "(I)L" NJ_C_APPEAR ";",     NJ_ACC_PUBLIC)
};
static const nj_builtin_method img2d_methods[] = {
    M("<init>", "(III)V",     NJ_ACC_PUBLIC),
    M("<init>", "(II[B)V",    NJ_ACC_PUBLIC),
    /*
     * JSR 184's other form: the image is an object that may be either a
     * javax.microedition.lcdui.Image or a byte[].  3D激爆拳击 builds its
     * textures this way and could not start without it.
     */
    M("<init>", "(ILjava/lang/Object;)V", NJ_ACC_PUBLIC),
    M("set",    "(IIII[B)V",  NJ_ACC_PUBLIC),
    M("getFormat",   "()I",   NJ_ACC_PUBLIC),
    M("getWidth",    "()I",   NJ_ACC_PUBLIC),
    M("getHeight",   "()I",   NJ_ACC_PUBLIC),
    M("<init>", "(III[B)V", NJ_ACC_PUBLIC),
    M("<init>", "(III[B[B)V", NJ_ACC_PUBLIC),
    M("isMutable", "()Z", NJ_ACC_PUBLIC),
};

#define M3G_N(arr) ((nj_u2)(sizeof(arr) / sizeof((arr)[0])))

/*
 * ------------------------------------------------------------------
 * The rest of the package: the holders a title builds by hand
 * ------------------------------------------------------------------
 *
 * A note above the class table used to say that none of the collected titles
 * calls a method on Material, Fog, KeyframeSequence and the rest, which was
 * true when it was written and stopped being true as soon as a title built
 * one by hand: a MIDlet that writes `new Material()` got NoSuchMethodError
 * out of its constructor.  The classes below are the ones a title can
 * construct or animate with; each stores what it is given and hands it back.
 *
 * The storage rule is the file's own: a float lives in a field typed "F" and
 * moves through nj_iget/nj_iput, which carry its four bytes; a reference
 * lives in a field of its own type.  Nothing here rasterises.
 */
static nj_field *m3g_fof(nj_vm *vm, const char *cls, const char *name,
                         const char *desc)
{
    nj_field *f = nj_field_lookup(vm, cls, name, desc, 0);

    if (!f) {
        /* Name it: "a field this native needs" is true and useless, and it
         * is what made 浴火银河2's InternalError take a rebuild to place. */
        char msg[176];

        snprintf(msg, sizeof msg, "m3g: %s has no field %s of type %s",
                 cls, name, desc);
        nj_throw(vm, "java/lang/InternalError", msg);
    }
    return f;
}

#define M3G_I_GET(fn, cls, fld)                                          \
    NJFN(fn)                                                             \
    {                                                                    \
        nj_field *f = m3g_fof(vm, cls, fld, "I");                        \
        ret->i = f ? nj_iget(vm, NJ_THIS(args), f) : 0;                  \
        return NJ_OK;                                                    \
    }
#define M3G_I_SET(fn, cls, fld)                                          \
    NJFN(fn)                                                             \
    {                                                                    \
        nj_field *f = m3g_fof(vm, cls, fld, "I");                        \
        if (f) {                                                         \
            nj_iput(vm, NJ_THIS(args), f, NJ_ARG_INT(args, 0));          \
        }                                                                \
        return NJ_OK;                                                    \
    }
#define M3G_Z_GET(fn, cls, fld)                                          \
    NJFN(fn)                                                             \
    {                                                                    \
        nj_field *f = m3g_fof(vm, cls, fld, "Z");                        \
        ret->i = f ? (nj_iget(vm, NJ_THIS(args), f) ? 1 : 0) : 0;        \
        return NJ_OK;                                                    \
    }
#define M3G_Z_SET(fn, cls, fld)                                          \
    NJFN(fn)                                                             \
    {                                                                    \
        nj_field *f = m3g_fof(vm, cls, fld, "Z");                        \
        if (f) {                                                         \
            nj_iput(vm, NJ_THIS(args), f, NJ_ARG_INT(args, 0) ? 1 : 0);  \
        }                                                                \
        return NJ_OK;                                                    \
    }
#define M3G_F_GET(fn, cls, fld)                                          \
    NJFN(fn)                                                             \
    {                                                                    \
        nj_field *f = m3g_fof(vm, cls, fld, "F");                        \
        ret->f = f ? bits2f(nj_iget(vm, NJ_THIS(args), f)) : 0.0f;       \
        return NJ_OK;                                                    \
    }
#define M3G_F_SET(fn, cls, fld)                                          \
    NJFN(fn)                                                             \
    {                                                                    \
        nj_field *f = m3g_fof(vm, cls, fld, "F");                        \
        if (f) {                                                         \
            nj_iput(vm, NJ_THIS(args), f, f2bits(NJ_ARG_FLOAT(args, 0)));\
        }                                                                \
        return NJ_OK;                                                    \
    }
#define M3G_R_GET(fn, cls, fld, desc)                                    \
    NJFN(fn)                                                             \
    {                                                                    \
        nj_field *f = m3g_fof(vm, cls, fld, desc);                       \
        ret->r = f ? nj_rget(vm, NJ_THIS(args), f) : 0;                  \
        return NJ_OK;                                                    \
    }
#define M3G_R_SET(fn, cls, fld, desc)                                    \
    NJFN(fn)                                                             \
    {                                                                    \
        nj_field *f = m3g_fof(vm, cls, fld, desc);                       \
        if (f) {                                                         \
            nj_rput(vm, NJ_THIS(args), f, NJ_ARG_REF(args, 0));          \
        }                                                                \
        return NJ_OK;                                                    \
    }

/* Copy a java float[] into another, as short as the shorter one. */
static nj_u4 m3g_copy_floats(nj_ref dst, nj_ref src)
{
    float *d, *s;
    nj_u4 n, i;

    if (!dst || !src) {
        return 0u;
    }
    n = (nj_u4)nj_array_length(src);
    if (n > (nj_u4)nj_array_length(dst)) {
        n = (nj_u4)nj_array_length(dst);
    }
    d = (float *)nj_array_data(dst);
    s = (float *)nj_array_data(src);
    if (!d || !s) {
        return 0u;
    }
    for (i = 0u; i < n; i++) {
        d[i] = s[i];
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Material                                                            */
/* ------------------------------------------------------------------ */
static const nj_builtin_field mat_fields[] = {
    { "_nj_c_amb",     "I", 0 },
    { "_nj_c_dif",     "I", 0 },
    { "_nj_c_emi",     "I", 0 },
    { "_nj_c_spec",    "I", 0 },
    { "_nj_shininess", "F", 0 },
    { "_nj_vcolor",    "Z", 0 },
    { "AMBIENT",  "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "DIFFUSE",  "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "EMISSIVE", "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "SPECULAR", "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL }
};

static const nj_builtin_method mat_methods[] = {
    M("<init>",                       "()V", NJ_ACC_PUBLIC),
    M("setColor",                     "(II)V", NJ_ACC_PUBLIC),
    M("getColor",                     "(I)I", NJ_ACC_PUBLIC),
    M("setShininess",                 "(F)V", NJ_ACC_PUBLIC),
    M("getShininess",                 "()F", NJ_ACC_PUBLIC),
    M("setVertexColorTrackingEnable", "(Z)V", NJ_ACC_PUBLIC),
    M("isVertexColorTrackingEnabled", "()Z", NJ_ACC_PUBLIC)
};

/*
 * The four colour targets are the JSR's own numbers: 1024 AMBIENT, 2048
 * DIFFUSE, 4096 EMISSIVE, 8192 SPECULAR.  A title that passes anything else
 * gets an exception naming them, not a silent write into the wrong slot.
 */
static const char *mat_colour_field(nj_vm *vm, nj_s4 target)
{
    switch (target) {
    case 1024: return "_nj_c_amb";
    case 2048: return "_nj_c_dif";
    case 4096: return "_nj_c_emi";
    case 8192: return "_nj_c_spec";
    default:
        /* nj_throw, not NJ_THROW: this helper answers a field name, so the
           macro's `return` would hand back an nj_status as a pointer. */
        (void)nj_throw(vm, "java/lang/IllegalArgumentException",
                       "colour target is AMBIENT (1024), DIFFUSE (2048), "
                       "EMISSIVE (4096) or SPECULAR (8192)");
        return NULL;
    }
}

NJFN(m3g_mat_init)
{
    nj_ref self = NJ_THIS(args);

    /*
     * 11.3: a fresh Material is (0x00333333 ambient, 0xFFCCCCCC diffuse).
     * The ambient field used to be written as 0x3F800000, the bit pattern of
     * the float 1.0 - so a title that only set DIFFUSE got a green ambient
     * wash (R 0x3F, G 0x80, B 0) instead of the specification's grey.
     */
    nj_iput(vm, self, m3g_fof(vm, NJ_C_MAT, "_nj_c_amb", "I"), (nj_s4)0x00333333);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_MAT, "_nj_c_dif", "I"), (nj_s4)0xFFCCCCCC);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_MAT, "_nj_c_emi", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_MAT, "_nj_c_spec", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_MAT, "_nj_shininess", "F"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_MAT, "_nj_vcolor", "Z"), 0);
    return NJ_OK;
}

NJFN(m3g_mat_setColor)
{
    const char *fld = mat_colour_field(vm, NJ_ARG_INT(args, 0));

    if (!fld) {
        return NJ_ERR;
    }
    nj_iput(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_MAT, fld, "I"),
            NJ_ARG_INT(args, 1));
    return NJ_OK;
}

NJFN(m3g_mat_getColor)
{
    const char *fld = mat_colour_field(vm, NJ_ARG_INT(args, 0));

    if (!fld) {
        return NJ_ERR;
    }
    ret->i = nj_iget(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_MAT, fld, "I"));
    return NJ_OK;
}

M3G_F_SET(m3g_mat_setShininess, NJ_C_MAT, "_nj_shininess")
M3G_F_GET(m3g_mat_getShininess, NJ_C_MAT, "_nj_shininess")
M3G_Z_SET(m3g_mat_setTrackColor, NJ_C_MAT, "_nj_vcolor")
M3G_Z_GET(m3g_mat_isTrackColor, NJ_C_MAT, "_nj_vcolor")

/* ------------------------------------------------------------------ */
/* Fog                                                                 */
/* ------------------------------------------------------------------ */
static const nj_builtin_field fog_fields[] = {
    { "_nj_mode",    "I", 0 },
    { "_nj_color",   "I", 0 },
    { "_nj_density", "F", 0 },
    { "_nj_near",    "F", 0 },
    { "_nj_far",     "F", 0 },
    { "EXPONENTIAL", "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "LINEAR",      "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL }
};

static const nj_builtin_method fog_methods[] = {
    M("<init>",          "()V",  NJ_ACC_PUBLIC),
    M("setMode",         "(I)V", NJ_ACC_PUBLIC),
    M("getMode",         "()I",  NJ_ACC_PUBLIC),
    M("setColor",        "(I)V", NJ_ACC_PUBLIC),
    M("getColor",        "()I",  NJ_ACC_PUBLIC),
    M("setDensity",      "(F)V", NJ_ACC_PUBLIC),
    M("getDensity",      "()F",  NJ_ACC_PUBLIC),
    M("setLinear",       "(FF)V", NJ_ACC_PUBLIC),
    M("getNearDistance", "()F",  NJ_ACC_PUBLIC),
    M("getFarDistance",  "()F",  NJ_ACC_PUBLIC)
};

NJFN(m3g_fog_init)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_FOG, "_nj_mode", "I"), 80);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_FOG, "_nj_color", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_FOG, "_nj_density", "F"), f2bits(1.0f));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_FOG, "_nj_near", "F"), f2bits(0.0f));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_FOG, "_nj_far", "F"), f2bits(1.0f));
    return NJ_OK;
}

NJFN(m3g_fog_setMode)
{
    nj_s4 mode = NJ_ARG_INT(args, 0);

    if (mode != 80 && mode != 81) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "fog mode is EXPONENTIAL (80) or LINEAR (81)");
        return NJ_ERR;
    }
    nj_iput(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_FOG, "_nj_mode", "I"), mode);
    return NJ_OK;
}

NJFN(m3g_fog_setLinear)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_FOG, "_nj_near", "F"),
            f2bits(NJ_ARG_FLOAT(args, 0)));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_FOG, "_nj_far", "F"),
            f2bits(NJ_ARG_FLOAT(args, 1)));
    return NJ_OK;
}

M3G_I_GET(m3g_fog_getMode,    NJ_C_FOG, "_nj_mode")
M3G_I_SET(m3g_fog_setColor,   NJ_C_FOG, "_nj_color")
M3G_I_GET(m3g_fog_getColor,   NJ_C_FOG, "_nj_color")
M3G_F_SET(m3g_fog_setDensity, NJ_C_FOG, "_nj_density")
M3G_F_GET(m3g_fog_getDensity, NJ_C_FOG, "_nj_density")
M3G_F_GET(m3g_fog_getNear,    NJ_C_FOG, "_nj_near")
M3G_F_GET(m3g_fog_getFar,     NJ_C_FOG, "_nj_far")

/* ------------------------------------------------------------------ */
/* IndexBuffer                                                         */
/* ------------------------------------------------------------------ */
/*
 * An IndexBuffer is abstract in the API: the class that is really built is
 * TriangleStripArray, which keeps its strip lengths and fills these two
 * fields.  They live here because getIndexCount() and getIndices() are
 * declared here and a subclass inherits both the method and the storage.
 */
static const nj_builtin_field ibuf_fields[] = {
    { "_nj_ib_count", "I",  0 },
    { "_nj_ib_data",  "[I", 0 }
};

static const nj_builtin_method ibuf_methods[] = {
    M("getIndexCount", "()I",  NJ_ACC_PUBLIC),
    M("getIndices",    "([I)V", NJ_ACC_PUBLIC)
};

NJFN(m3g_ibuf_getIndexCount)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     m3g_fof(vm, NJ_C_IBUF, "_nj_ib_count", "I"));
    return NJ_OK;
}

NJFN(m3g_ibuf_getIndices)
{
    nj_ref dst = NJ_ARG_REF(args, 0);
    nj_ref data = nj_rget(vm, NJ_THIS(args),
                          m3g_fof(vm, NJ_C_IBUF, "_nj_ib_data", "[I"));
    nj_u4 n;

    if (!dst || !data) {
        return NJ_OK;
    }
    n = (nj_u4)nj_array_length(data);
    if (n > (nj_u4)nj_array_length(dst)) {
        n = (nj_u4)nj_array_length(dst);
    }
    {
        nj_u4 i;

        for (i = 0u; i < n; i++) {
            nj_array_set_int(dst, i, nj_array_get_int(data, i));
        }
    }
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* KeyframeSequence                                                    */
/* ------------------------------------------------------------------ */
static const nj_builtin_field kfs_fields[] = {
    { "_nj_ncomp",  "I",  0 },
    { "_nj_nkeys",  "I",  0 },
    { "_nj_interp", "I",  0 },
    { "_nj_dur",    "I",  0 },
    { "_nj_repeat", "I",  0 },
    { "_nj_vfirst", "I",  0 },
    { "_nj_vlast",  "I",  0 },
    { "_nj_times",  "[I", 0 },
    { "_nj_keys",   "[F", 0 },
    { "STEP",     "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "LINEAR",   "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "SPLINE",   "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "SQUAD",    "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "SLERP",    "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "CONSTANT", "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL },
    { "LOOP",     "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL }
};

static const nj_builtin_method kfs_methods[] = {
    M("<init>",               "(III)V",  NJ_ACC_PUBLIC),
    M("getComponentCount",    "()I",     NJ_ACC_PUBLIC),
    M("getKeyframeCount",     "()I",     NJ_ACC_PUBLIC),
    M("getInterpolationType", "()I",     NJ_ACC_PUBLIC),
    M("setKeyframe",          "(II[F)V", NJ_ACC_PUBLIC),
    M("getKeyframe",          "(I[F)I",  NJ_ACC_PUBLIC),
    M("getSample",            "(F[F)I",  NJ_ACC_PUBLIC),
    M("setValidRange",        "(II)V",   NJ_ACC_PUBLIC),
    M("getValidRangeFirst",   "()I",     NJ_ACC_PUBLIC),
    M("getValidRangeLast",    "()I",     NJ_ACC_PUBLIC),
    M("setDuration",          "(I)V",    NJ_ACC_PUBLIC),
    M("getDuration",          "()I",     NJ_ACC_PUBLIC),
    M("setRepeatMode",        "(I)V",    NJ_ACC_PUBLIC),
    M("getRepeatMode",        "()I",     NJ_ACC_PUBLIC)
};

NJFN(m3g_kfs_init)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 ncomp = NJ_ARG_INT(args, 0);
    nj_s4 nkeys = NJ_ARG_INT(args, 1);
    nj_s4 interp = NJ_ARG_INT(args, 2);
    nj_ref times, keys;

    if ((interp == 177 || interp == 179) && ncomp != 4) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "SLERP and SQUAD keyframes hold four components");
        return NJ_ERR;
    }
    if (ncomp < 1 || ncomp > 4 || nkeys < 1 ||
        (interp != 176 && interp != 177 && interp != 178 &&
         interp != 179 && interp != 180)) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "a sequence is 1..4 components, 1.. keyframes, and one of "
                 "LINEAR (176), SLERP (177), SPLINE (178), SQUAD (179), "
                 "STEP (180)");
        return NJ_ERR;
    }
    times = nj_int_array_new(vm, (nj_u4)nkeys);
    keys = nj_array_new(vm, "F", (nj_u4)(ncomp * nkeys));
    if (!times || !keys) {
        return nj_throw_oom(vm);
    }
    nj_rput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_times", "[I"), times);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_keys", "[F"), keys);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_ncomp", "I"), ncomp);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_nkeys", "I"), nkeys);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_interp", "I"), interp);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_repeat", "I"), 192);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_vlast", "I"), nkeys - 1);
    return NJ_OK;
}

NJFN(m3g_kfs_setKeyframe)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 idx = NJ_ARG_INT(args, 0);
    nj_s4 time = NJ_ARG_INT(args, 1);
    nj_ref src = NJ_ARG_REF(args, 2);
    nj_ref keys, times;
    nj_s4 nkeys, ncomp;
    float *k, *s;
    nj_u4 n, i;

    nkeys = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_nkeys", "I"));
    ncomp = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_ncomp", "I"));
    if (idx < 0 || idx >= nkeys) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException",
                 "no such keyframe");
        return NJ_ERR;
    }
    if (time < 0) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "keyframe time must not be negative");
        return NJ_ERR;
    }
    keys = nj_rget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_keys", "[F"));
    times = nj_rget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_times", "[I"));
    if (!keys || !times) {
        return NJ_OK;
    }
    nj_array_set_int(times, (nj_u4)idx, time);
    if (!src) {
        return NJ_OK;
    }
    k = (float *)nj_array_data(keys);
    s = (float *)nj_array_data(src);
    if (!k || !s) {
        return NJ_OK;
    }
    n = (nj_u4)ncomp;
    if (n > (nj_u4)nj_array_length(src)) {
        n = (nj_u4)nj_array_length(src);
    }
    for (i = 0u; i < n; i++) {
        k[(nj_u4)idx * (nj_u4)ncomp + i] = s[i];
    }
    return NJ_OK;
}

NJFN(m3g_kfs_getKeyframe)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 idx = NJ_ARG_INT(args, 0);
    nj_ref dst = NJ_ARG_REF(args, 1);
    nj_ref keys, times;
    nj_s4 nkeys, ncomp;
    float *k, *d;
    nj_u4 n, i;

    nkeys = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_nkeys", "I"));
    ncomp = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_ncomp", "I"));
    if (idx < 0 || idx >= nkeys) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException",
                 "no such keyframe");
        return NJ_ERR;
    }
    keys = nj_rget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_keys", "[F"));
    times = nj_rget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_times", "[I"));
    ret->i = times ? nj_array_get_int(times, (nj_u4)idx) : 0;
    if (!keys || !dst) {
        return NJ_OK;
    }
    k = (float *)nj_array_data(keys);
    d = (float *)nj_array_data(dst);
    if (!k || !d) {
        return NJ_OK;
    }
    n = (nj_u4)ncomp;
    if (n > (nj_u4)nj_array_length(dst)) {
        n = (nj_u4)nj_array_length(dst);
    }
    for (i = 0u; i < n; i++) {
        d[i] = k[(nj_u4)idx * (nj_u4)ncomp + i];
    }
    return NJ_OK;
}

NJFN(m3g_kfs_setValidRange)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 first = NJ_ARG_INT(args, 0);
    nj_s4 last = NJ_ARG_INT(args, 1);
    nj_s4 nkeys = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_nkeys", "I"));

    if (first < 0 || last >= nkeys || first > last) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "the valid range must be inside the keyframes, first <= last");
        return NJ_ERR;
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_vfirst", "I"), first);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_vlast", "I"), last);
    return NJ_OK;
}

NJFN(m3g_kfs_setDuration)
{
    nj_s4 d = NJ_ARG_INT(args, 0);

    if (d <= 0) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "the duration must be positive");
        return NJ_ERR;
    }
    nj_iput(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_KFS, "_nj_dur", "I"), d);
    return NJ_OK;
}

NJFN(m3g_kfs_setRepeatMode)
{
    nj_s4 mode = NJ_ARG_INT(args, 0);

    if (mode != 192 && mode != 193) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "repeat mode is CONSTANT (192) or LOOP (193)");
        return NJ_ERR;
    }
    nj_iput(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_KFS, "_nj_repeat", "I"), mode);
    return NJ_OK;
}

/* ------------------------------------------------------------------ */
/* KeyframeSequence.getSample()                                        */
/* ------------------------------------------------------------------ */

/* The sampler rounds a float time to whole milliseconds the way the J2ME
 * runtimes do it, i.e. towards the future; the value is only a hint for the
 * caller's next animation event. */
static nj_s4 m3g_round_positive(float v)
{
    return (nj_s4)(v + 0.5f);
}

/* Spherical interpolation along the short arc between two unit quaternions.
 * Used by SLERP keyframes and by the SQUAD control points. */
static void m3g_slerp_quat(float *dst, float s, const float *q0, const float *q1)
{
    float cos_theta = q0[0] * q1[0] + q0[1] * q1[1] + q0[2] * q1[2] + q0[3] * q1[3];
    float x1 = q1[0], y1 = q1[1], z1 = q1[2], w1 = q1[3];
    float om = 1.0f - s;
    float s0, s1;

    if (cos_theta < 0.0f) {
        cos_theta = -cos_theta;
        x1 = -x1;
        y1 = -y1;
        z1 = -z1;
        w1 = -w1;
    }
    if (cos_theta < 0.9995f) {
        float theta = acosf(cos_theta);
        float inv_sin = 1.0f / sinf(theta);
        s0 = sinf(om * theta) * inv_sin;
        s1 = sinf(s * theta) * inv_sin;
    } else {
        s0 = om;
        s1 = s;
    }
    dst[0] = s0 * q0[0] + s1 * x1;
    dst[1] = s0 * q0[1] + s1 * y1;
    dst[2] = s0 * q0[2] + s1 * z1;
    dst[3] = s0 * q0[3] + s1 * w1;
}

/* Store componentCount floats of keyframe `idx` into the caller's array. */
static void m3g_kfs_copy_key(float *out, const float *keys, nj_s4 idx, nj_s4 ncomp)
{
    nj_s4 i;
    for (i = 0; i < ncomp; i++) {
        out[i] = keys[idx * ncomp + i];
    }
}

NJFN(m3g_kfs_getSample)
{
    nj_ref self = NJ_THIS(args);
    float time = NJ_ARG_FLOAT(args, 0);
    nj_ref dst = NJ_ARG_REF(args, 1);
    nj_s4 ncomp, nkeys, interp, dur, repeat, first, last, start, end, dt;
    nj_ref times_r, keys_r;
    const nj_s4 *times;
    const float *keys;
    float *out;

    ncomp = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_ncomp", "I"));
    nkeys = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_nkeys", "I"));
    interp = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_interp", "I"));
    dur = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_dur", "I"));
    repeat = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_repeat", "I"));
    first = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_vfirst", "I"));
    last = nj_iget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_vlast", "I"));

    if (!dst || ncomp < 1 || (nj_s4)nj_array_length(dst) < ncomp) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "the sample array is null or shorter than the component count");
        return NJ_ERR;
    }
    out = (float *)nj_array_data(dst);
    times_r = nj_rget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_times", "[I"));
    keys_r = nj_rget(vm, self, m3g_fof(vm, NJ_C_KFS, "_nj_keys", "[F"));
    if (!out || !times_r || !keys_r) {
        return NJ_OK;
    }
    times = (const nj_s4 *)nj_array_data(times_r);
    keys = (const float *)nj_array_data(keys_r);
    if (!times || !keys || nkeys < 1) {
        return NJ_OK;
    }

    /* LOOP mode wraps the time into [0, duration); CONSTANT leaves it. */
    if (repeat == 193 && dur > 0) {
        time = fmodf(time, (float)dur);
        if (time < 0.0f) {
            time += (float)dur;
        }
    }
    if (first < 0) {
        first = 0;
    }
    if (last >= nkeys) {
        last = nkeys - 1;
    }
    if (first > last) {
        first = 0;
        last = nkeys - 1;
    }

    /* Outside the valid range the sampler holds the edge keyframes. */
    if (time < (float)times[first]) {
        m3g_kfs_copy_key(out, keys, first, ncomp);
        ret->i = m3g_round_positive((float)times[first] - time);
        return NJ_OK;
    }
    if (time >= (float)times[last]) {
        m3g_kfs_copy_key(out, keys, last, ncomp);
        ret->i = 0x7fffffff;
        return NJ_OK;
    }

    /* Find the pair of keyframes that bracket the time. */
    start = first;
    while (start + 1 < last && (float)times[start + 1] <= time) {
        start++;
    }
    end = start + 1;
    dt = times[end] - times[start];
    if (dt == 0 || time == (float)times[start] || interp == 180) {
        m3g_kfs_copy_key(out, keys, start, ncomp);
        ret->i = (interp == 180) ? m3g_round_positive((float)times[end] - time) : 1;
        return NJ_OK;
    }
    {
        float s = (time - (float)times[start]) / (float)dt;

        if (interp == 176) {            /* LINEAR */
            nj_s4 i;
            for (i = 0; i < ncomp; i++) {
                float a = keys[start * ncomp + i];
                float b = keys[end * ncomp + i];
                out[i] = a + (b - a) * s;
            }
        } else if (interp == 177) {     /* SLERP */
            m3g_slerp_quat(out, s, keys + start * ncomp, keys + end * ncomp);
        } else if (interp == 178) {     /* SPLINE */
            /* The engine computes Catmull-Rom style tangents from the
             * neighbouring keyframes, since the format stores none. */
            float span = (float)(times[end] - times[start]);
            nj_s4 prev = (start > first) ? start - 1 : start;
            nj_s4 next = (end < last) ? end + 1 : end;
            float t_prev = (float)(times[end] - times[prev]);
            float t_next = (float)(times[next] - times[start]);
            float s2 = s * s, s3 = s2 * s;
            float h00 = 2.0f * s3 - 3.0f * s2 + 1.0f;
            float h10 = s3 - 2.0f * s2 + s;
            float h01 = -2.0f * s3 + 3.0f * s2;
            float h11 = s3 - s2;
            nj_s4 i;
            for (i = 0; i < ncomp; i++) {
                float p0 = keys[start * ncomp + i];
                float p1 = keys[end * ncomp + i];
                float pprev = keys[prev * ncomp + i];
                float pnext = keys[next * ncomp + i];
                float m0 = (t_prev > 0.0f) ? (p1 - pprev) * span / t_prev : 0.0f;
                float m1 = (t_next > 0.0f) ? (pnext - p0) * span / t_next : 0.0f;
                out[i] = h00 * p0 + h10 * m0 + h01 * p1 + h11 * m1;
            }
        } else {                        /* SQUAD */
            /* Squad needs the same neighbour information as SPLINE; the
             * control points are the slerp of the outer keyframes, which
             * reduces to a smooth quaternion blend between the two keys. */
            nj_s4 prev = (start > first) ? start - 1 : start;
            nj_s4 next = (end < last) ? end + 1 : end;
            float q0[4], q1[4], mid[4];
            m3g_slerp_quat(q0, s, keys + start * ncomp, keys + end * ncomp);
            m3g_slerp_quat(q1, s, keys + prev * ncomp, keys + next * ncomp);
            m3g_slerp_quat(mid, 2.0f * s * (1.0f - s), q0, q1);
            out[0] = mid[0];
            out[1] = mid[1];
            out[2] = mid[2];
            out[3] = mid[3];
        }
    }
    ret->i = 1;
    return NJ_OK;
}

M3G_I_GET(m3g_kfs_getComponentCount,    NJ_C_KFS, "_nj_ncomp")
M3G_I_GET(m3g_kfs_getKeyframeCount,     NJ_C_KFS, "_nj_nkeys")
M3G_I_GET(m3g_kfs_getInterpolationType, NJ_C_KFS, "_nj_interp")
M3G_I_GET(m3g_kfs_getValidRangeFirst,   NJ_C_KFS, "_nj_vfirst")
M3G_I_GET(m3g_kfs_getValidRangeLast,    NJ_C_KFS, "_nj_vlast")
M3G_I_GET(m3g_kfs_getDuration,          NJ_C_KFS, "_nj_dur")
M3G_I_GET(m3g_kfs_getRepeatMode,        NJ_C_KFS, "_nj_repeat")

/* ------------------------------------------------------------------ */
/* AnimationController                                                 */
/* ------------------------------------------------------------------ */
static const nj_builtin_field actl_fields[] = {
    { "_nj_ai0",    "I", 0 },
    { "_nj_ai1",    "I", 0 },
    { "_nj_speed",  "F", 0 },
    { "_nj_pos",    "F", 0 },
    { "_nj_refw",   "I", 0 },
    { "_nj_weight", "F", 0 }
};

static const nj_builtin_method actl_methods[] = {
    M("<init>",                "()V",  NJ_ACC_PUBLIC),
    M("setActiveInterval",     "(II)V", NJ_ACC_PUBLIC),
    M("getActiveIntervalStart", "()I", NJ_ACC_PUBLIC),
    M("getActiveIntervalEnd",  "()I",  NJ_ACC_PUBLIC),
    M("setSpeed",              "(FI)V", NJ_ACC_PUBLIC),
    M("getSpeed",              "()F",  NJ_ACC_PUBLIC),
    M("setPosition",           "(FI)V", NJ_ACC_PUBLIC),
    M("getPosition",           "(I)F", NJ_ACC_PUBLIC),
    M("getRefWorldTime",       "()I",  NJ_ACC_PUBLIC),
    M("setWeight",             "(F)V", NJ_ACC_PUBLIC),
    M("getWeight",             "()F",  NJ_ACC_PUBLIC),
    M("isActive",              "(I)Z", NJ_ACC_PUBLIC),
    M("timeToActivation",      "(I)I", NJ_ACC_PUBLIC),
    M("timeToDeactivation",    "(I)I", NJ_ACC_PUBLIC)
};

NJFN(m3g_actl_init)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_ai0", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_ai1", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_speed", "F"), f2bits(1.0f));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_pos", "F"), f2bits(0.0f));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_refw", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_weight", "F"), f2bits(1.0f));
    return NJ_OK;
}

NJFN(m3g_actl_setActiveInterval)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 first = NJ_ARG_INT(args, 0);
    nj_s4 last = NJ_ARG_INT(args, 1);
    nj_s4 t;

    /* The JSR says the two are swapped when they arrive the wrong way
       round, rather than refused. */
    if (first > last) {
        t = first;
        first = last;
        last = t;
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_ai0", "I"), first);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_ai1", "I"), last);
    return NJ_OK;
}

/*
 * The world time the position and speed are relative to.  A file-built
 * controller starts at zero, so the sequence time of a world time t is
 * simply t * speed until a title re-bases it; AnimationController.setSpeed()
 * and setPosition() re-base it without moving the current pose, which is why
 * the reference point is a number here and not "now".
 */
NJFN(m3g_actl_getRefWorldTime)
{
    ret->i = nj_iget(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_ACTL, "_nj_refw", "I"));
    return NJ_OK;
}

NJFN(m3g_actl_setSpeed)
{
    nj_ref self = NJ_THIS(args);
    float speed = NJ_ARG_FLOAT(args, 0);
    nj_s4 wt = NJ_ARG_INT(args, 1);
    nj_s4 refw = nj_iget(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_refw", "I"));
    float pos = bits2f(nj_iget(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_pos", "F")));
    float old = bits2f(nj_iget(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_speed", "F")));

    /* Re-base first: the pose at `wt` must not move when the speed does. */
    pos += old * (float)(wt - refw);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_pos", "F"), (nj_s4)f2bits(pos));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_refw", "I"), wt);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_speed", "F"),
            (nj_s4)f2bits(speed));
    return NJ_OK;
}

NJFN(m3g_actl_setPosition)
{
    nj_ref self = NJ_THIS(args);
    float seq = NJ_ARG_FLOAT(args, 0);
    nj_s4 wt = NJ_ARG_INT(args, 1);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_pos", "F"), (nj_s4)f2bits(seq));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_refw", "I"), wt);
    return NJ_OK;
}

NJFN(m3g_actl_getPosition)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 wt = NJ_ARG_INT(args, 0);
    nj_s4 refw = nj_iget(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_refw", "I"));
    float pos = bits2f(nj_iget(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_pos", "F")));
    float speed = bits2f(nj_iget(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_speed", "F")));

    ret->f = pos + speed * (float)(wt - refw);
    return NJ_OK;
}

/*
 * The active interval is [start, end).  An empty interval - start equal to end
 * - leaves the controller active at every world time, which is how the JSR
 * describes a controller that was never scheduled.  setActiveInterval above
 * keeps start <= end, so "empty" is the only way the two can be equal.
 */
static void actl_interval(nj_vm *vm, nj_ref self, nj_s4 *first, nj_s4 *last)
{
    *first = nj_iget(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_ai0", "I"));
    *last  = nj_iget(vm, self, m3g_fof(vm, NJ_C_ACTL, "_nj_ai1", "I"));
}

NJFN(m3g_actl_isActive)
{
    nj_s4 first, last, t = NJ_ARG_INT(args, 0);

    actl_interval(vm, NJ_THIS(args), &first, &last);
    ret->i = (first == last || (t >= first && t < last)) ? 1 : 0;
    return NJ_OK;
}

NJFN(m3g_actl_timeToActivation)
{
    nj_s4 first, last, t = NJ_ARG_INT(args, 0);

    actl_interval(vm, NJ_THIS(args), &first, &last);
    if (first == last || (t >= first && t < last)) {
        ret->i = 0;              /* active now, nothing to wait for */
    } else if (t < first) {
        ret->i = first - t;
    } else {
        ret->i = 0x7FFFFFFF;     /* the interval has passed and never repeats */
    }
    return NJ_OK;
}

NJFN(m3g_actl_timeToDeactivation)
{
    nj_s4 first, last, t = NJ_ARG_INT(args, 0);

    actl_interval(vm, NJ_THIS(args), &first, &last);
    if (first == last) {
        ret->i = 0x7FFFFFFF;     /* always active, so it never deactivates */
    } else if (t < last) {
        ret->i = last - t;       /* milliseconds left until the interval ends */
    } else {
        ret->i = 0;              /* already deactivated */
    }
    return NJ_OK;
}

M3G_I_GET(m3g_actl_getActiveIntervalStart, NJ_C_ACTL, "_nj_ai0")
M3G_I_GET(m3g_actl_getActiveIntervalEnd,   NJ_C_ACTL, "_nj_ai1")
M3G_F_GET(m3g_actl_getSpeed,    NJ_C_ACTL, "_nj_speed")
M3G_F_SET(m3g_actl_setWeight,   NJ_C_ACTL, "_nj_weight")
M3G_F_GET(m3g_actl_getWeight,   NJ_C_ACTL, "_nj_weight")

/* ------------------------------------------------------------------ */
/* AnimationTrack                                                      */
/* ------------------------------------------------------------------ */
#define M3G_PROP(name, value) { name, "I", NJ_ACC_PUBLIC | NJ_ACC_STATIC | NJ_ACC_FINAL }

static const nj_builtin_field atrack_fields[] = {
    { "_nj_kfs",  "L" NJ_C_KFS ";",  0 },
    { "_nj_ctl",  "L" NJ_C_ACTL ";", 0 },
    { "_nj_prop", "I", 0 },
    M3G_PROP("ALPHA",          256),
    M3G_PROP("AMBIENT_COLOR",  257),
    M3G_PROP("COLOR",          258),
    M3G_PROP("CROP",           259),
    M3G_PROP("DENSITY",        260),
    M3G_PROP("DIFFUSE_COLOR",  261),
    M3G_PROP("EMISSIVE_COLOR", 262),
    M3G_PROP("FAR_DISTANCE",   263),
    M3G_PROP("FIELD_OF_VIEW",  264),
    M3G_PROP("INTENSITY",      265),
    M3G_PROP("MORPH_WEIGHTS",  266),
    M3G_PROP("NEAR_DISTANCE",  267),
    M3G_PROP("ORIENTATION",    268),
    M3G_PROP("PICKABILITY",    269),
    M3G_PROP("SCALE",          270),
    M3G_PROP("SHININESS",      271),
    M3G_PROP("SPECULAR_COLOR", 272),
    M3G_PROP("SPOT_ANGLE",     273),
    M3G_PROP("SPOT_EXPONENT",  274),
    M3G_PROP("TRANSLATION",    275),
    M3G_PROP("VISIBILITY",     276)
};

static const nj_builtin_method atrack_methods[] = {
    M("<init>",             "(L" NJ_C_KFS ";I)V", NJ_ACC_PUBLIC),
    M("setController",      "(L" NJ_C_ACTL ";)V", NJ_ACC_PUBLIC),
    M("getController",      "()L" NJ_C_ACTL ";",  NJ_ACC_PUBLIC),
    M("getKeyframeSequence", "()L" NJ_C_KFS ";",  NJ_ACC_PUBLIC),
    M("getTargetProperty",  "()I",                NJ_ACC_PUBLIC)
};

NJFN(m3g_atrack_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref seq = NJ_ARG_REF(args, 0);
    nj_s4 prop = NJ_ARG_INT(args, 1);

    if (!seq) {
        NJ_THROW(vm, "java/lang/NullPointerException",
                 "an AnimationTrack needs a KeyframeSequence");
        return NJ_ERR;
    }
    if (prop < 256 || prop > 276) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "the target property is one of 256..276");
        return NJ_ERR;
    }
    nj_rput(vm, self, m3g_fof(vm, NJ_C_ATRACK, "_nj_kfs", "L" NJ_C_KFS ";"), seq);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_ATRACK, "_nj_prop", "I"), prop);
    return NJ_OK;
}

M3G_R_SET(m3g_atrack_setController, NJ_C_ATRACK, "_nj_ctl",
          "L" NJ_C_ACTL ";")
M3G_R_GET(m3g_atrack_getController, NJ_C_ATRACK, "_nj_ctl",
          "L" NJ_C_ACTL ";")
M3G_R_GET(m3g_atrack_getSequence, NJ_C_ATRACK, "_nj_kfs",
          "L" NJ_C_KFS ";")
M3G_I_GET(m3g_atrack_getProperty, NJ_C_ATRACK, "_nj_prop")

/* ------------------------------------------------------------------ */
/* RayIntersection                                                     */
/* ------------------------------------------------------------------ */
static const nj_builtin_field ray_fields[] = {
    { "_nj_xnode",   "L" NJ_C_NODE ";", 0 },
    { "_nj_ray",     "[F", 0 },
    { "_nj_dist",    "F",  0 },
    { "_nj_submesh", "I",  0 },
    { "_nj_tex",     "[F", 0 },
    { "_nj_norm",    "[F", 0 }
};

static const nj_builtin_method ray_methods[] = {
    M("<init>",         "()V",                NJ_ACC_PUBLIC),
    M("getIntersected", "()L" NJ_C_NODE ";",  NJ_ACC_PUBLIC),
    M("getRay",         "([F)V",              NJ_ACC_PUBLIC),
    M("getDistance",    "()F",                NJ_ACC_PUBLIC),
    M("getSubmeshIndex", "()I",               NJ_ACC_PUBLIC),
    M("getTextureS",    "(I)F",               NJ_ACC_PUBLIC),
    M("getTextureT",    "(I)F",               NJ_ACC_PUBLIC),
    M("getNormalX",     "()F",                NJ_ACC_PUBLIC),
    M("getNormalY",     "()F",                NJ_ACC_PUBLIC),
    M("getNormalZ",     "()F",                NJ_ACC_PUBLIC)
};

NJFN(m3g_ray_init)
{
    nj_ref self = NJ_THIS(args);
    nj_ref ray = nj_array_new(vm, "F", 6u);
    nj_ref tex = nj_array_new(vm, "F", 4u);
    nj_ref nrm = nj_array_new(vm, "F", 3u);

    if (!ray || !tex || !nrm) {
        return nj_throw_oom(vm);
    }
    nj_rput(vm, self, m3g_fof(vm, NJ_C_RAY, "_nj_ray", "[F"), ray);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_RAY, "_nj_tex", "[F"), tex);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_RAY, "_nj_norm", "[F"), nrm);
    return NJ_OK;
}

NJFN(m3g_ray_getRay)
{
    nj_ref dst = NJ_ARG_REF(args, 0);
    nj_ref ray = nj_rget(vm, NJ_THIS(args),
                         m3g_fof(vm, NJ_C_RAY, "_nj_ray", "[F"));

    (void)m3g_copy_floats(dst, ray);
    return NJ_OK;
}

/* One of the two texture coordinates of texture unit `index`, or of the
   normal, read out of the small float arrays the intersection carries. */
static nj_s4 m3g_ray_component(nj_vm *vm, nj_value *args, const char *fld, int k)
{
    nj_ref a = nj_rget(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_RAY, fld, "[F"));
    float *p;

    if (!a || k >= (nj_s4)nj_array_length(a)) {
        return 0;
    }
    p = (float *)nj_array_data(a);
    return p ? f2bits(p[k]) : 0;
}

NJFN(m3g_ray_getTextureS)
{
    nj_s4 idx = NJ_ARG_INT(args, 0);

    ret->i = m3g_ray_component(vm, args, "_nj_tex", (int)(idx * 2));
    if ((idx * 2) < 0 || (idx * 2) >= 4) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException",
                 "texture unit 0 or 1");
        return NJ_ERR;
    }
    return NJ_OK;
}

NJFN(m3g_ray_getTextureT)
{
    nj_s4 idx = NJ_ARG_INT(args, 0);

    ret->i = m3g_ray_component(vm, args, "_nj_tex", (int)(idx * 2 + 1));
    if ((idx * 2 + 1) < 0 || (idx * 2 + 1) >= 4) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException",
                 "texture unit 0 or 1");
        return NJ_ERR;
    }
    return NJ_OK;
}

NJFN(m3g_ray_getNormalX)
{
    ret->i = m3g_ray_component(vm, args, "_nj_norm", 0);
    return NJ_OK;
}

NJFN(m3g_ray_getNormalY)
{
    ret->i = m3g_ray_component(vm, args, "_nj_norm", 1);
    return NJ_OK;
}

NJFN(m3g_ray_getNormalZ)
{
    ret->i = m3g_ray_component(vm, args, "_nj_norm", 2);
    return NJ_OK;
}

M3G_R_GET(m3g_ray_getIntersected, NJ_C_RAY, "_nj_xnode", "L" NJ_C_NODE ";")
M3G_F_GET(m3g_ray_getDistance,    NJ_C_RAY, "_nj_dist")
M3G_I_GET(m3g_ray_getSubmeshIndex, NJ_C_RAY, "_nj_submesh")

/* ------------------------------------------------------------------ */
/* The mesh family: the base a Mesh ctor stores                        */
/* ------------------------------------------------------------------ */
/*
 * Vertex buffer, index buffer and one appearance per submesh.  The loader
 * fills the same three things from the file, and getSubmeshCount() answers
 * from the int field, so both routes end up with the two in step.
 */
static void mesh_set_base(nj_vm *vm, nj_ref self, nj_ref vb, nj_ref ib,
                          nj_ref app)
{
    nj_ref subs;

    nj_rput(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_ibs", "[L" NJ_C_IBUF ";"), 0);
    subs = nj_object_new(vm, NJ_C_VECTOR);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_vb", "L" NJ_C_VBUF ";"), vb);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_ib", "L" NJ_C_IBUF ";"), ib);
    if (!subs) {
        return;
    }
    nj_call(vm, subs, NJ_C_VECTOR, "<init>", "()V", NULL, NULL);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_subs", "L" NJ_C_VECTOR ";"),
            subs);
    if (ib) {
        nj_value a[1];

        a[0].r = app;
        nj_call(vm, subs, NJ_C_VECTOR, "addElement", "(Ljava/lang/Object;)V",
                a, NULL);
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_nsub", "I"), ib ? 1 : 0);
}

NJFN(m3g_mesh_init)
{
    mesh_set_base(vm, NJ_THIS(args), NJ_ARG_REF(args, 0), NJ_ARG_REF(args, 1),
                  NJ_ARG_REF(args, 2));
    return NJ_OK;
}

/* Copy each submesh slot; null appearances retain their positions. */
static nj_status mesh_set_arrays(nj_vm *vm, nj_ref self, nj_ref vb,
                                  nj_ref ibs, nj_ref apps)
{
    nj_u4 k, nsub = ibs ? nj_array_length(ibs) : 0u;
    nj_ref copy, subs;
    mesh_set_base(vm, self, vb, nsub ? nj_array_get_ref(ibs, 0u) : 0,
                  apps && nj_array_length(apps) ? nj_array_get_ref(apps, 0u) : 0);
    copy = nj_object_array_new(vm, NJ_C_IBUF, nsub);
    if (!copy) return nj_throw_oom(vm);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_ibs", "[L" NJ_C_IBUF ";"), copy);
    subs = nj_rget(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_subs", "L" NJ_C_VECTOR ";"));
    if (!subs) return nj_throw_oom(vm);
    if (nj_call(vm, subs, NJ_C_VECTOR, "removeAllElements", "()V", NULL, NULL) != NJ_OK)
        return NJ_ERR;
    for (k = 0u; k < nsub; k++) {
        nj_value a;
        nj_array_set_ref(copy, k, nj_array_get_ref(ibs, k));
        a.r = apps && k < nj_array_length(apps) ? nj_array_get_ref(apps, k) : 0;
        if (nj_call(vm, subs, NJ_C_VECTOR, "addElement", "(Ljava/lang/Object;)V", &a, NULL) != NJ_OK)
            return NJ_ERR;
    }
    set_submesh_count(vm, self, (nj_s4)nsub);
    return NJ_OK;
}

NJFN(m3g_mesh_init_arrays)
{
    return mesh_set_arrays(vm, NJ_THIS(args), NJ_ARG_REF(args, 0),
                           NJ_ARG_REF(args, 1), NJ_ARG_REF(args, 2));
}

/* ------------------------------------------------------------------ */
/* MorphingMesh                                                        */
/* ------------------------------------------------------------------ */
static const nj_builtin_field morph_fields[] = {
    { "_nj_morphs",  "[L" NJ_C_VBUF ";", 0 },
    { "_nj_nmorph",  "I", 0 },
    { "_nj_weights", "[F", 0 }
};

static const nj_builtin_method morph_methods[] = {
    M("<init>", "(L" NJ_C_VBUF ";[L" NJ_C_VBUF ";L" NJ_C_IBUF ";"
                "L" NJ_C_APPEAR ";)V", NJ_ACC_PUBLIC),
    M("<init>", "(L" NJ_C_VBUF ";[L" NJ_C_VBUF ";[L" NJ_C_IBUF ";"
                "[L" NJ_C_APPEAR ";)V", NJ_ACC_PUBLIC),
    M("getMorphTarget",      "(I)L" NJ_C_VBUF ";", NJ_ACC_PUBLIC),
    M("getMorphTargetCount", "()I",                NJ_ACC_PUBLIC),
    M("setWeights",          "([F)V",              NJ_ACC_PUBLIC),
    M("getWeights",          "([F)V",              NJ_ACC_PUBLIC),
    M("updateProperty",      "(I[F)V",             NJ_ACC_PUBLIC)
};

/* Store the morph targets and give every one of them a weight: the first is
   the whole shape until a title says otherwise, which is the default the JSR
   describes. */
static void morph_set_targets(nj_vm *vm, nj_ref self, nj_ref vb, nj_ref targets,
                              nj_ref ib, nj_ref app)
{
    nj_u4 n = targets ? (nj_u4)nj_array_length(targets) : 0u;
    nj_ref copy = 0, weights = 0;
    nj_u4 i;

    mesh_set_base(vm, self, vb, ib, app);
    if (n > 0u) {
        copy = nj_object_array_new(vm, "javax/microedition/m3g/VertexBuffer", n);
        weights = nj_array_new(vm, "F", n);
        if (!copy || !weights) {
            return;
        }
        for (i = 0u; i < n; i++) {
            nj_array_set_ref(copy, i, nj_array_get_ref(targets, i));
        }
        {
            float *w = (float *)nj_array_data(weights);

            if (w) {
                for (i = 0u; i < n; i++) {
                    w[i] = (i == 0u) ? 1.0f : 0.0f;
                }
            }
        }
    }
    nj_rput(vm, self, m3g_fof(vm, NJ_C_MORPH, "_nj_morphs",
                              "[L" NJ_C_VBUF ";"), copy);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_MORPH, "_nj_weights", "[F"), weights);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_MORPH, "_nj_nmorph", "I"), (nj_s4)n);
}

NJFN(m3g_morph_init)
{
    morph_set_targets(vm, NJ_THIS(args), NJ_ARG_REF(args, 0), NJ_ARG_REF(args, 1),
                      NJ_ARG_REF(args, 2), NJ_ARG_REF(args, 3));
    return NJ_OK;
}

NJFN(m3g_morph_init_arrays)
{
    nj_ref self = NJ_THIS(args);
    nj_ref ibs = NJ_ARG_REF(args, 2);
    nj_ref apps = NJ_ARG_REF(args, 3);
    nj_ref ib = 0, app = 0;

    if (ibs && nj_array_length(ibs) > 0) {
        ib = nj_array_get_ref(ibs, 0u);
    }
    if (apps && nj_array_length(apps) > 0) {
        app = nj_array_get_ref(apps, 0u);
    }
    morph_set_targets(vm, self, NJ_ARG_REF(args, 0), NJ_ARG_REF(args, 1),
                      ib, app);
    return mesh_set_arrays(vm, self, NJ_ARG_REF(args, 0), ibs, apps);
}

/*
 * updateProperty is the entry an AnimationTrack uses to push a morph weight
 * array; AnimationTrack.MORPH_WEIGHTS (266) is the only property a morphing
 * mesh owns.  The weights array is as long as the target list, so a shorter
 * value array leaves the remaining targets at zero, and a longer one is
 * truncated.
 */
NJFN(m3g_morph_updateProperty)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 prop = NJ_ARG_INT(args, 0);
    nj_ref value = NJ_ARG_REF(args, 1);
    nj_ref w;
    const float *src;
    float *dst;
    nj_u4 n, i, len;

    if (prop != 266 || !value) {
        return NJ_OK;            /* no other property is defined here */
    }
    w = nj_rget(vm, self, m3g_fof(vm, NJ_C_MORPH, "_nj_weights", "[F"));
    if (!w) {
        return NJ_OK;
    }
    n = (nj_u4)nj_array_length(w);
    src = (const float *)nj_array_data(value);
    dst = (float *)nj_array_data(w);
    if (!dst) {
        return NJ_OK;
    }
    len = (nj_u4)nj_array_length(value);
    if (!src) {
        len = 0u;                /* a null payload is treated as no values */
    }
    if (len > n) {
        len = n;
    }
    for (i = 0u; i < len; i++) {
        dst[i] = src[i];
    }
    for (i = len; i < n; i++) {
        dst[i] = 0.0f;
    }
    return NJ_OK;
}

NJFN(m3g_morph_getTarget)
{
    nj_ref targets = nj_rget(vm, NJ_THIS(args),
                             m3g_fof(vm, NJ_C_MORPH, "_nj_morphs",
                                     "[L" NJ_C_VBUF ";"));
    nj_s4 idx = NJ_ARG_INT(args, 0);

    if (!targets || idx < 0 || idx >= (nj_s4)nj_array_length(targets)) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException",
                 "no such morph target");
        return NJ_ERR;
    }
    ret->r = nj_array_get_ref(targets, (nj_u4)idx);
    return NJ_OK;
}

NJFN(m3g_morph_setWeights)
{
    nj_ref w = nj_rget(vm, NJ_THIS(args),
                       m3g_fof(vm, NJ_C_MORPH, "_nj_weights", "[F"));

    (void)m3g_copy_floats(w, NJ_ARG_REF(args, 0));
    return NJ_OK;
}

NJFN(m3g_morph_getWeights)
{
    nj_ref w = nj_rget(vm, NJ_THIS(args),
                       m3g_fof(vm, NJ_C_MORPH, "_nj_weights", "[F"));

    (void)m3g_copy_floats(NJ_ARG_REF(args, 0), w);
    return NJ_OK;
}

M3G_I_GET(m3g_morph_getTargetCount, NJ_C_MORPH, "_nj_nmorph")

/* ------------------------------------------------------------------ */
/* SkinnedMesh                                                         */
/* ------------------------------------------------------------------ */

static const nj_builtin_field skin_fields[] = {
    { "_nj_skeleton", "L" NJ_C_GROUP ";",  0 },
    { "_nj_bones",    "[L" NJ_C_NODE ";",  0 },
    { "_nj_nbones",   "I",                 0 },
    /*
     * The per-bone vertex ranges, weights and at-rest transforms, in the same
     * order as _nj_bones.  They are arrays rather than one record per bone so
     * that the roster's growth step stays the only place that has to resize
     * anything.  _nj_skin_bind holds sixteen floats per bone: the transform
     * from the mesh to the bone captured by addTransform(), which the
     * renderer needs to turn a live bone matrix into a skinning matrix.
     */
    { "_nj_skin_first",  "[I",             0 },
    { "_nj_skin_count",  "[I",             0 },
    { "_nj_skin_w",      "[I",             0 },
    { "_nj_skin_bind",   "[F",             0 },
    { "_nj_skin_n",      "I",              0 },
    /*
     * The pose the rasteriser reads, cached so that posing is not an
     * allocation per frame: seven floats per vertex - position xyz, normal
     * xyz, then the accumulated bone weight.  _nj_pose_nv is how many
     * vertices the array was sized for, so a replacement VertexBuffer with
     * more vertices grows it once instead of every frame.
     */
    { "_nj_pose",        "[F",             0 },
    { "_nj_pose_nv",     "I",              0 }
};

static const nj_builtin_method skin_methods[] = {
    M("<init>", "(L" NJ_C_VBUF ";L" NJ_C_IBUF ";L" NJ_C_APPEAR ";"
                "L" NJ_C_GROUP ";)V", NJ_ACC_PUBLIC),
    M("<init>", "(L" NJ_C_VBUF ";[L" NJ_C_IBUF ";[L" NJ_C_APPEAR ";"
                "L" NJ_C_GROUP ";)V", NJ_ACC_PUBLIC),
    M("getSkeleton",     "()L" NJ_C_GROUP ";", NJ_ACC_PUBLIC),
    M("addTransform",    "(L" NJ_C_NODE ";III)V", NJ_ACC_PUBLIC),
    M("getBoneTransform", "(L" NJ_C_NODE ";L" NJ_C_XFORM ";)V", NJ_ACC_PUBLIC),
    M("getBoneVertices", "(L" NJ_C_NODE ";[I[F)I", NJ_ACC_PUBLIC)
};

NJFN(m3g_skin_init)
{
    nj_ref self = NJ_THIS(args);

    mesh_set_base(vm, self, NJ_ARG_REF(args, 0), NJ_ARG_REF(args, 1),
                  NJ_ARG_REF(args, 2));
    nj_rput(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_skeleton",
                              "L" NJ_C_GROUP ";"), NJ_ARG_REF(args, 3));
    return NJ_OK;
}

NJFN(m3g_skin_init_arrays)
{
    nj_ref self = NJ_THIS(args);
    nj_ref ibs = NJ_ARG_REF(args, 1);
    nj_ref apps = NJ_ARG_REF(args, 2);

    if (mesh_set_arrays(vm, self, NJ_ARG_REF(args, 0), ibs, apps) != NJ_OK)
        return NJ_ERR;
    nj_rput(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_skeleton",
                              "L" NJ_C_GROUP ";"), NJ_ARG_REF(args, 3));
    return NJ_OK;
}

/*
 * addTransform records which node drives which bone.  Nothing skins a vertex
 * yet, so the table is what the getters answer from: getBoneTransform hands
 * back the node's own transform and getBoneVertices answers zero, which says
 * "this runtime does not skin" instead of inventing vertices.
 *
 * The roster is a growable per-SkinnedMesh Java Object[], not a fixed table:
 * the M3G API puts no 64-bone bound on a rig, and a real title
 * (3D激爆拳击_8805) used to hang on its loading screen because the mesh it
 * builds needs more than 64 links.  The capacity is the Java array length,
 * so no C-side VM state is added; the first addTransform allocates
 * NJ_M3G_BONES_INIT entries exactly as before (one allocation, never touched
 * again for rigs that fit) and a larger rig doubles it from there.  A failed
 * allocation leaves the mesh's roster and count unchanged.
 */
#define NJ_M3G_BONES_INIT 64

/*
 * The transform that takes a point from `from`'s space into `to`'s: both node
 * chains up to their common root, one root-relative matrix inverted, then
 * combined.  This is getTransformTo()'s arithmetic, repeated here because the
 * skin needs it from C: at addTransform() time to capture the at-rest
 * transform (mesh -> bone), and every frame to build the skinning matrices
 * (bone -> mesh).  Returns 0 when the two nodes do not share a root, which
 * leaves the caller with the bind pose.
 */
static int m3g_path_xform(nj_vm *vm, nj_ref from, nj_ref to, float *out)
{
    nj_field *pf = nj_field_lookup(vm, NJ_C_NODE, "_nj_parent",
                                   "L" NJ_C_NODE ";", 0);
    float wa[NJ_MF], wb[NJ_MF];
    nj_ref a = from, b = to, ra = 0, rb = 0;
    int depth;

    if (!from || !to || !out) {
        return 0;
    }
    mat_identity(wa);
    for (depth = 0; a && depth < 64; depth++) {
        float *m = mat_of(vm, a, NJ_C_XABLE, "_nj_m");

        if (m) {
            float next[NJ_MF];

            mat_mul(m, wa, next);
            memcpy(wa, next, sizeof(wa));
        }
        ra = a;
        a = nj_rget(vm, a, pf);
    }
    mat_identity(wb);
    for (depth = 0; b && depth < 64; depth++) {
        float *m = mat_of(vm, b, NJ_C_XABLE, "_nj_m");

        if (m) {
            float next[NJ_MF];

            mat_mul(m, wb, next);
            memcpy(wb, next, sizeof(wb));
        }
        rb = b;
        b = nj_rget(vm, b, pf);
    }
    if (!ra || ra != rb) {
        return 0;
    }
    mat_invert(wb);
    mat_mul(wb, wa, out);
    return 1;
}

/* Index of `node` in the mesh's bone roster, or -1 when it is not a bone. */
static nj_s4 m3g_skin_bone_index(nj_vm *vm, nj_ref self, nj_ref node)
{
    nj_ref bones = nj_rget(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_bones",
                                             "[L" NJ_C_NODE ";"));
    nj_s4 n = nj_iget(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_nbones", "I"));
    nj_s4 b;

    if (!node || !bones) {
        return -1;
    }
    for (b = 0; b < n && (nj_u4)b < nj_array_length(bones); b++) {
        if (nj_array_get_ref(bones, (nj_u4)b) == node) {
            return b;
        }
    }
    return -1;
}

static int m3g_skin_has_bone(nj_vm *vm, nj_ref self, nj_ref node)
{
    return m3g_skin_bone_index(vm, self, node) >= 0;
}

/*
 * One of a SkinnedMesh's parallel per-bone arrays, grown to `want` entries.
 * The array lives in a Java field, so storing it is what keeps it alive; the
 * copy is there because growing must preserve the bones already recorded.
 */
static nj_ref m3g_skin_arr(nj_vm *vm, nj_ref self, const char *name,
                           const char *desc, nj_u4 want)
{
    nj_ref old = nj_rget(vm, self, m3g_fof(vm, NJ_C_SKIN, name, desc));
    nj_u4 have = old ? (nj_u4)nj_array_length(old) : 0u;

    if (have >= want) {
        return old;
    }
    {
        nj_ref arr = nj_array_new(vm, desc + 1, want);

        if (!arr) {
            return 0;
        }
        if (old) {
            if (desc[1] == 'I') {
                const nj_s4 *src = (const nj_s4 *)nj_array_data(old);
                nj_s4 *dst = (nj_s4 *)nj_array_data(arr);

                if (src && dst) {
                    memcpy(dst, src, sizeof(nj_s4) * (nj_size)have);
                }
            } else {
                const float *src = (const float *)nj_array_data(old);
                float *dst = (float *)nj_array_data(arr);

                if (src && dst) {
                    memcpy(dst, src, sizeof(float) * (nj_size)have);
                }
            }
        }
        nj_rput(vm, self, m3g_fof(vm, NJ_C_SKIN, name, desc), arr);
        return arr;
    }
}

NJFN(m3g_skin_addTransform)
{
    nj_ref self = NJ_THIS(args);
    nj_ref node = NJ_ARG_REF(args, 0);
    nj_ref bones = nj_rget(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_bones",
                                             "[L" NJ_C_NODE ";"));
    nj_s4 n = nj_iget(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_nbones", "I"));
    nj_u4 cap;

    if (!node) {
        NJ_THROW(vm, "java/lang/NullPointerException", "addTransform(null)");
        return NJ_ERR;
    }
    if (n < 0) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException",
                 "negative bone count");
        return NJ_ERR;
    }
    /* Validate the skinning record before it mutates anything: a rejected
       call must leave the roster and the per-bone arrays untouched. */
    if (NJ_ARG_INT(args, 1) <= 0 || NJ_ARG_INT(args, 3) <= 0) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "addTransform needs a positive weight and vertex count");
        return NJ_ERR;
    }
    if (NJ_ARG_INT(args, 2) < 0 || NJ_ARG_INT(args, 2) > 65535 ||
        NJ_ARG_INT(args, 3) > 65535 - NJ_ARG_INT(args, 2)) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException",
                 "bone vertex range exceeds 65535");
        return NJ_ERR;
    }
    if (!bones) {
        bones = nj_object_array_new(vm, "javax/microedition/m3g/Node",
                                    (nj_u4)NJ_M3G_BONES_INIT);
        if (!bones) {
            return nj_throw_oom(vm);
        }
        nj_rput(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_bones",
                                  "[L" NJ_C_NODE ";"), bones);
    }
    cap = nj_array_length(bones);
    if ((nj_u4)n >= cap) {
        /* Grow before publishing: on OOM the old roster stays reachable and
           _nj_nbones keeps pointing at the same valid prefix. */
        nj_u4 want = cap < (nj_u4)NJ_M3G_BONES_INIT
                         ? (nj_u4)NJ_M3G_BONES_INIT
                         : cap * 2u;
        nj_ref grown;
        nj_u4 i;

        if (want <= cap || want > 0x7fffffffu / 16u) {
            /* The bind array needs sixteen floats per record; its Java
             * length and the pose path's signed n*16 must remain valid. */
            return nj_throw_oom(vm);
        }
        grown = nj_object_array_new(vm, "javax/microedition/m3g/Node", want);
        if (!grown) {
            return nj_throw_oom(vm);
        }
        for (i = 0; i < cap && i < (nj_u4)n; i++) {
            nj_array_set_ref(grown, i, nj_array_get_ref(bones, i));
        }
        nj_rput(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_bones",
                                  "[L" NJ_C_NODE ";"), grown);
        bones = grown;
    }
    nj_array_set_ref(bones, (nj_u4)n, node);
    cap = (nj_u4)nj_array_length(bones);
    {
        nj_ref firsts = m3g_skin_arr(vm, self, "_nj_skin_first", "[I", cap);
        nj_ref counts = m3g_skin_arr(vm, self, "_nj_skin_count", "[I", cap);
        nj_ref ws     = m3g_skin_arr(vm, self, "_nj_skin_w",     "[I", cap);
        nj_ref binds  = m3g_skin_arr(vm, self, "_nj_skin_bind",  "[F",
                                     cap * 16u);
        float bind[NJ_MF];
        nj_s4 *dst;

        if (!firsts || !counts || !ws || !binds) {
            return nj_throw_oom(vm);
        }
        if (!m3g_path_xform(vm, self, node, bind)) {
            mat_identity(bind);   /* no common root: at rest in the mesh */
        }
        dst = (nj_s4 *)nj_array_data(firsts);
        if (dst) { dst[n] = NJ_ARG_INT(args, 2); }
        dst = (nj_s4 *)nj_array_data(counts);
        if (dst) { dst[n] = NJ_ARG_INT(args, 3); }
        dst = (nj_s4 *)nj_array_data(ws);
        if (dst) { dst[n] = NJ_ARG_INT(args, 1); }
        {
            float *bf = (float *)nj_array_data(binds);

            if (bf) {
                memcpy(bf + (nj_size)n * 16u, bind, sizeof(bind));
            }
        }
        nj_iput(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_skin_n", "I"), n + 1);
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_nbones", "I"), n + 1);
    return NJ_OK;
}

NJFN(m3g_skin_getBoneTransform)
{
    nj_ref self = NJ_THIS(args);
    nj_ref node = NJ_ARG_REF(args, 0);
    nj_ref dst = NJ_ARG_REF(args, 1);
    float *m = mat_of(vm, dst, NJ_C_XFORM, "_nj_m");

    if (!m) {
        return NJ_OK;
    }
    if (!m3g_skin_has_bone(vm, self, node)) {
        /* A node the mesh does not use has no defined transform; identity is
           what the reference implementation answers, and is harmless. */
        mat_identity(m);
        return NJ_OK;
    }
    {
        /* The at-rest transform, mesh -> bone, captured by addTransform().
           That is what JSR 184 calls the bone transform, and what a title
           hands to a picking or tooling path. */
        nj_ref binds = nj_rget(vm, self, m3g_fof(vm, NJ_C_SKIN,
                                                 "_nj_skin_bind", "[F"));
        nj_s4 b = m3g_skin_bone_index(vm, self, node);
        const float *bf = binds ? (const float *)nj_array_data(binds) : NULL;

        if (bf && b >= 0 && (nj_size)(b + 1) * 16u <=
            (nj_size)nj_array_length(binds)) {
            memcpy(m, bf + (nj_size)b * 16u, sizeof(float) * NJ_MF);
        } else {
            mat_identity(m);
        }
    }
    return NJ_OK;
}

NJFN(m3g_skin_getBoneVertices)
{
    nj_ref self = NJ_THIS(args);
    nj_ref node = NJ_ARG_REF(args, 0);
    nj_ref idx = NJ_ARG_REF(args, 1);
    nj_ref wts = NJ_ARG_REF(args, 2);
    nj_ref bones = nj_rget(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_bones",
                                             "[L" NJ_C_NODE ";"));
    nj_ref firsts = nj_rget(vm, self, m3g_fof(vm, NJ_C_SKIN,
                                              "_nj_skin_first", "[I"));
    nj_ref counts = nj_rget(vm, self, m3g_fof(vm, NJ_C_SKIN,
                                              "_nj_skin_count", "[I"));
    nj_ref ws = nj_rget(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_skin_w", "[I"));
    nj_s4 n = nj_iget(vm, self, m3g_fof(vm, NJ_C_SKIN, "_nj_skin_n", "I"));
    const nj_s4 *fi, *co, *wt;
    nj_s4 b, out = 0;

    ret->i = 0;
    if (!node || !bones || !firsts || !counts || !ws || n <= 0) {
        return NJ_OK;
    }
    fi = (const nj_s4 *)nj_array_data(firsts);
    co = (const nj_s4 *)nj_array_data(counts);
    wt = (const nj_s4 *)nj_array_data(ws);
    if (!fi || !co || !wt) {
        return NJ_OK;
    }
    for (b = 0; b < n; b++) {
        if (nj_array_get_ref(bones, (nj_u4)b) != node) {
            continue;
        }
        {
            nj_s4 first = fi[b], count = co[b], w = wt[b], i2;
            float total = 0.0f;

            if (count <= 0) {
                continue;
            }
            /* A long roster can repeat ranges. Do not let the accumulated
             * output length wrap before checking the destination arrays. */
            if (out > 0x7fffffff - count) {
                return nj_throw_oom(vm);
            }
            /* The JSR normalizes: weights are relative to every bone that
               owns the same vertex, so the sum over one vertex is one. */
            for (i2 = 0; i2 < n; i2++) {
                if (i2 == b) {
                    continue;
                }
                if (fi[i2] < first + count && first < fi[i2] + co[i2] &&
                    wt[i2] > 0) {
                    total += (float)wt[i2];
                }
            }
            total += (float)w;
            if (total <= 0.0f) {
                continue;
            }
            if (idx && (nj_s4)nj_array_length(idx) >= out + count) {
                nj_s4 *dst = (nj_s4 *)nj_array_data(idx);

                if (dst) {
                    for (i2 = 0; i2 < count; i2++) {
                        dst[out + i2] = first + i2;
                    }
                }
            }
            if (wts && (nj_s4)nj_array_length(wts) >= out + count) {
                float *dst = (float *)nj_array_data(wts);

                if (dst) {
                    for (i2 = 0; i2 < count; i2++) {
                        dst[out + i2] = (float)w / total;
                    }
                }
            }
            out += count;
        }
    }
    ret->i = out;
    return NJ_OK;
}

M3G_R_GET(m3g_skin_getSkeleton, NJ_C_SKIN, "_nj_skeleton",
          "L" NJ_C_GROUP ";")


/* ==================================================================== *
 * Tranche two: the rest of the member surface.  Same rule as tranche one
 * - store what a title hands over, answer what it asks for - and the same
 * limit, stated where it bites: this module does not rasterise, so
 * Graphics3D.render() returns the number of triangles it did NOT draw.
 *
 * The audit that produced this list is tools/m3g_api_audit.py: it reads
 * this file's tables the way the compiler would and compares them with
 * the API the collected titles were compiled against.
 * ==================================================================== */

#define M3G_REF_GET(fn, cls, fld, desc)                                   \
    NJFN(fn)                                                              \
    {                                                                     \
        nj_field *f = m3g_fof(vm, cls, fld, desc);                        \
        ret->r = f ? nj_rget(vm, NJ_THIS(args), f) : NULL;                \
        return NJ_OK;                                                     \
    }
#define M3G_REF_SET(fn, cls, fld, desc)                                   \
    NJFN(fn)                                                              \
    {                                                                     \
        nj_field *f = m3g_fof(vm, cls, fld, desc);                        \
        if (f) {                                                          \
            /* nj_rput, not nj_iput: a reference does not fit an nj_s4. */\
            nj_rput(vm, NJ_THIS(args), f, NJ_ARG_REF(args, 0));           \
        }                                                                 \
        return NJ_OK;                                                     \
    }
/* A boolean that is stored in an "I" field, because that is how this file
 * has kept them since PolygonMode.setTwoSided. */
#define M3G_BOOL_GET(fn, cls, fld)                                        \
    NJFN(fn)                                                              \
    {                                                                     \
        nj_field *f = m3g_fof(vm, cls, fld, "I");                         \
        ret->i = f ? (nj_iget(vm, NJ_THIS(args), f) ? 1 : 0) : 0;         \
        return NJ_OK;                                                     \
    }
#define M3G_BOOL_SET(fn, cls, fld)                                        \
    NJFN(fn)                                                              \
    {                                                                     \
        nj_field *f = m3g_fof(vm, cls, fld, "I");                         \
        if (f) {                                                          \
            nj_iput(vm, NJ_THIS(args), f, NJ_ARG_INT(args, 0) ? 1 : 0);   \
        }                                                                 \
        return NJ_OK;                                                     \
    }

/* ---- Appearance ---------------------------------------------------- */
NJFN(m3g_appear_init)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_APPEAR, "_nj_layer", "I"), 0);
    return NJ_OK;
}
M3G_I_GET(m3g_appear_getLayer, NJ_C_APPEAR, "_nj_layer")
M3G_REF_SET(m3g_appear_setFog, NJ_C_APPEAR, "_nj_fog", "L" NJ_C_FOG ";")
M3G_REF_GET(m3g_appear_getFog, NJ_C_APPEAR, "_nj_fog", "L" NJ_C_FOG ";")
M3G_REF_GET(m3g_appear_getMaterial, NJ_C_APPEAR, "_nj_mat", "L" NJ_C_MAT ";")

/* ---- Background ---------------------------------------------------- */
NJFN(m3g_bg_init)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_color", "I"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_cclear", "Z"), 1);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_BG, "_nj_dclear", "Z"), 1);
    return NJ_OK;
}
M3G_I_GET(m3g_bg_getColor, NJ_C_BG, "_nj_color")
M3G_I_GET(m3g_bg_getImageModeX, NJ_C_BG, "_nj_immode")
M3G_I_GET(m3g_bg_getImageModeY, NJ_C_BG, "_nj_immodeY")

/* ---- Camera -------------------------------------------------------- */
/*
 * JSR 184's no-argument Camera has a perspective projection, 45 degrees of
 * vertical field of view, aspect 1, near 1 and far 1000.  The field values
 * are left at zero on purpose: cam_proj_fill() applies exactly those
 * defaults when it finds a zero, so the object answers the same matrix
 * without a second copy of the numbers.
 */
NJFN(m3g_cam_init)
{
    nj_iput(vm, NJ_THIS(args),
            m3g_fof(vm, NJ_C_CAMERA, "_nj_is_persp", "Z"), 1);
    return NJ_OK;
}

NJFN(m3g_cam_getProjection_arr)
{
    nj_ref arr = NJ_ARG_REF(args, 0);
    float m[NJ_MF];

    if (!arr || arr->length < (nj_s4)NJ_MF) {
        ret->i = 0;
        return NJ_OK;
    }
    if (!cam_proj_fill(vm, NJ_THIS(args), m)) {
        ret->i = 0;
        return NJ_OK;
    }
    memcpy((float *)arr->u.bytes, m, sizeof m);
    ret->i = 1;
    return NJ_OK;
}

/* ---- CompositingMode ----------------------------------------------- */
NJFN(m3g_comp_init)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_COMP, "_nj_blend", "I"), 64);  /* ALPHA */
    nj_iput(vm, self, m3g_fof(vm, NJ_C_COMP, "_nj_dtest", "I"), 1);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_COMP, "_nj_dwrite", "I"), 1);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_COMP, "_nj_awrite", "I"), 1);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_COMP, "_nj_cwrite", "I"), 1);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_COMP, "_nj_athresh", "I"), 0);
    return NJ_OK;
}
NJFN(m3g_comp_getAlphaThreshold)
{
    nj_field *f = m3g_fof(vm, NJ_C_COMP, "_nj_athresh", "I");

    /* The setter stores the float's bits, so the getter has to read bits. */
    ret->f = f ? bits2f(nj_iget(vm, NJ_THIS(args), f)) : 0.0f;
    return NJ_OK;
}
M3G_BOOL_SET(m3g_comp_setAlphaWrite, NJ_C_COMP, "_nj_awrite")
M3G_BOOL_GET(m3g_comp_isAlphaWrite, NJ_C_COMP, "_nj_awrite")
M3G_BOOL_SET(m3g_comp_setColorWrite, NJ_C_COMP, "_nj_cwrite")
M3G_BOOL_GET(m3g_comp_isColorWrite, NJ_C_COMP, "_nj_cwrite")
M3G_BOOL_GET(m3g_comp_isDepthWrite, NJ_C_COMP, "_nj_dwrite")
M3G_BOOL_GET(m3g_comp_isDepthTest, NJ_C_COMP, "_nj_dtest")
NJFN(m3g_comp_setDepthOffset)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_COMP, "_nj_dofact", "F"),
            f2bits(NJ_ARG_FLOAT(args, 0)));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_COMP, "_nj_dounits", "F"),
            f2bits(NJ_ARG_FLOAT(args, 1)));
    return NJ_OK;
}
M3G_F_GET(m3g_comp_getDepthOffsetFactor, NJ_C_COMP, "_nj_dofact")
M3G_F_GET(m3g_comp_getDepthOffsetUnits, NJ_C_COMP, "_nj_dounits")

/* ---- Light attenuation --------------------------------------------- */
/*
 * The three coefficients live in one float[3].  A Light that never had
 * setAttenuation() has no array at all, and the JSR's default is the
 * constant 1 with no distance terms, which is what the zero index answers.
 */
static float m3g_atten_of(nj_vm *vm, nj_ref self, int index)
{
    nj_ref a = nj_rget(vm, self, m3g_fof(vm, NJ_C_LIGHT, "_nj_atten", "[F"));

    if (!a || (nj_s4)a->length <= (nj_s4)index) {
        return index == 0 ? 1.0f : 0.0f;
    }
    return ((const float *)a->u.bytes)[index];
}
NJFN(m3g_light_getConstantAtten)
{
    ret->f = m3g_atten_of(vm, NJ_THIS(args), 0);
    return NJ_OK;
}
NJFN(m3g_light_getLinearAtten)
{
    ret->f = m3g_atten_of(vm, NJ_THIS(args), 1);
    return NJ_OK;
}
NJFN(m3g_light_getQuadraticAtten)
{
    ret->f = m3g_atten_of(vm, NJ_THIS(args), 2);
    return NJ_OK;
}

/* ---- Node ---------------------------------------------------------- */
M3G_F_GET(m3g_node_getAlphaFactor, NJ_C_NODE, "_nj_alpha")
NJFN(m3g_node_align)
{
    nj_ref self = NJ_THIS(args);

    nj_rput(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_alignZ",
                              "L" NJ_C_NODE ";"), NJ_ARG_REF(args, 0));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_alignZA", "I"), 148);
    return NJ_OK;
}
NJFN(m3g_node_getAlignmentTarget)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 axis = NJ_ARG_INT(args, 0);
    nj_s4 got;

    /*
     * align(reference) aligns the Z axis, and NONE asks "whichever axis you
     * are aligned on" - so a node aligned on Z has to answer Z for NONE as
     * well, and answer NONE only when it is aligned on nothing.
     */
    if (axis == 148 || axis == 144) {
        got = nj_iget(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_alignZA", "I"));
        if (axis == 148) {
            ret->i = got;
            return NJ_OK;
        }
        ret->i = (got != 0) ? 148 : 144;
        return NJ_OK;
    }
    if (axis == 147) {
        ret->i = nj_iget(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_alignYA", "I"));
        return NJ_OK;
    }
    ret->i = 144;
    return NJ_OK;
}
NJFN(m3g_node_getAlignmentReference)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 axis = NJ_ARG_INT(args, 0);
    nj_ref ref;

    if (axis == 147) {
        ret->r = nj_rget(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_alignY",
                                           "L" NJ_C_NODE ";"));
        return NJ_OK;
    }
    /* Z, and NONE which means "the axis you are aligned on". */
    ref = nj_rget(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_alignZ",
                                    "L" NJ_C_NODE ";"));
    if (!ref && axis == 144) {
        ref = nj_rget(vm, self, m3g_fof(vm, NJ_C_NODE, "_nj_alignY",
                                        "L" NJ_C_NODE ";"));
    }
    ret->r = ref;
    return NJ_OK;
}

/* ---- Object3D ------------------------------------------------------ */
/* Enumerate direct Object3D references, including vector-backed members.
 * Count before filling so short arrays fail without partial writes. Walking
 * twice avoids a fixed-size temporary buffer and supports arbitrarily many
 * children, animation tracks or mesh appearances without extra heap storage. */
NJFN(m3g_o3d_getReferences)
{
    nj_ref self = NJ_THIS(args);
    nj_ref arr = NJ_ARG_REF(args, 0);
    nj_s4 n = 0, pass;
    nj_s4 i;
    nj_class *grp = nj_class_lookup(vm, NJ_C_GROUP);
    nj_class *mesh = nj_class_lookup(vm, NJ_C_MESH);
    int is_mesh = mesh && nj_class_is_subclass_of(self->cls, mesh);
    static const struct {
        const char *cls;
        const char *fld;
        const char *desc;
    } table[] = {
        { NJ_C_WORLD,    "_nj_cam",       "L" NJ_C_CAMERA ";" },
        { NJ_C_WORLD,    "_nj_bg",        "L" NJ_C_BG ";" },
        { NJ_C_SPRITE3D, "_nj_img",       "L" NJ_C_IMAGE2D ";" },
        { NJ_C_SPRITE3D, "_nj_app",       "L" NJ_C_APPEAR ";" },
        { NJ_C_MESH,     "_nj_vb",        "L" NJ_C_VBUF ";" },
        { NJ_C_APPEAR,   "_nj_mat",       "L" NJ_C_MAT ";" },
        { NJ_C_APPEAR,   "_nj_pm",        "L" NJ_C_POLY ";" },
        { NJ_C_APPEAR,   "_nj_cm",        "L" NJ_C_COMP ";" },
        { NJ_C_APPEAR,   "_nj_tex0",      "L" NJ_C_TEX2D ";" },
        { NJ_C_APPEAR,   "_nj_tex1",      "L" NJ_C_TEX2D ";" },
        { NJ_C_TEX2D,    "_nj_img",       "L" NJ_C_IMAGE2D ";" },
        { NJ_C_BG,       "_nj_img",       "L" NJ_C_IMAGE2D ";" },
        { NJ_C_ATRACK,   "_nj_kfs",       "L" NJ_C_KFS ";" },
        { NJ_C_ATRACK,   "_nj_ctl",       "L" NJ_C_ACTL ";" },
        { NJ_C_VBUF,     "_nj_positions", "L" NJ_C_VARR ";" },
        { NJ_C_VBUF,     "_nj_normals",   "L" NJ_C_VARR ";" },
        { NJ_C_VBUF,     "_nj_colors",    "L" NJ_C_VARR ";" },
        { NJ_C_VBUF,     "_nj_tex0",      "L" NJ_C_VARR ";" }
    };

    /* JSR-184 explicitly retains duplicate references in distinct slots. */
#define M3G_REF_PUSH(expr)                                                   \
    do {                                                                    \
        nj_ref ref_ = (expr);                                                \
        if (ref_) {                                                         \
            if (pass) nj_array_set_ref(arr, (nj_u4)n, ref_);                  \
            n++;                                                            \
        }                                                                   \
    } while (0)

    for (pass = 0; pass < (arr ? 2 : 1); pass++) {
        n = 0;
        for (i = 0; i < 3; i++) {
            nj_ref v = NULL;

            if (i == 0) {
                v = nj_rget(vm, self, m3g_fof(vm, NJ_C_O3D, "_nj_tracks",
                                              "L" NJ_C_VECTOR ";"));
            } else if (i == 1 && grp && nj_class_is_subclass_of(self->cls, grp)) {
                v = nj_rget(vm, self, m3g_fof(vm, NJ_C_GROUP, "_nj_kids",
                                              "L" NJ_C_VECTOR ";"));
            } else if (i == 2 && is_mesh) {
                v = nj_rget(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_subs",
                                              "L" NJ_C_VECTOR ";"));
            }
            if (v) {
                nj_value sz;
                nj_s4 k;
                nj_status st = nj_call(vm, v, NJ_C_VECTOR, "size", "()I", NULL, &sz);
                if (st != NJ_OK) return st;
                for (k = 0; k < sz.i; k++) {
                    nj_value a, e;
                    a.i = k;
                    st = nj_call(vm, v, NJ_C_VECTOR, "elementAt",
                                  "(I)Ljava/lang/Object;", &a, &e);
                    if (st != NJ_OK) return st;
                    M3G_REF_PUSH(e.r);
                }
            }
        }
        if (is_mesh) {
            nj_ref ibs = nj_rget(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_ibs",
                                                 "[L" NJ_C_IBUF ";"));
            if (ibs) {
                nj_u4 k;
                for (k = 0; k < nj_array_length(ibs); k++) {
                    M3G_REF_PUSH(nj_array_get_ref(ibs, k));
                }
            } else {
                /* Single-submesh constructors store only this one slot. */
                M3G_REF_PUSH(nj_rget(vm, self, m3g_fof(vm, NJ_C_MESH, "_nj_ib",
                                                       "L" NJ_C_IBUF ";")));
            }
        }
        for (i = 0; i < (nj_s4)(sizeof(table) / sizeof(table[0])); i++) {
            nj_class *c = nj_class_lookup(vm, table[i].cls);
            nj_field *f;

            if (!c || !nj_class_is_subclass_of(self->cls, c)) continue;
            f = nj_field_lookup(vm, table[i].cls, table[i].fld, table[i].desc, 0);
            if (f) M3G_REF_PUSH(nj_rget(vm, self, f));
        }
        if (!pass && arr && arr->length < (nj_u4)n) {
            NJ_THROW(vm, "java/lang/IllegalArgumentException",
                     "references array is too small");
        }
    }
#undef M3G_REF_PUSH
    ret->i = n;
    return NJ_OK;
}
M3G_REF_SET(m3g_o3d_setUserObject, NJ_C_O3D, "_nj_user", "Ljava/lang/Object;")
M3G_REF_GET(m3g_o3d_getUserObject, NJ_C_O3D, "_nj_user", "Ljava/lang/Object;")
NJFN(m3g_o3d_removeAnimationTrack)
{
    nj_ref self = NJ_THIS(args);
    nj_ref tracks = nj_rget(vm, self,
                            m3g_fof(vm, NJ_C_O3D, "_nj_tracks",
                                    "L" NJ_C_VECTOR ";"));
    nj_value a[1];

    if (tracks) {
        a[0].r = NJ_ARG_REF(args, 0);
        (void)nj_call(vm, tracks, NJ_C_VECTOR, "removeElement",
                      "(Ljava/lang/Object;)Z", a, NULL);
    }
    return NJ_OK;
}

/* ---- PolygonMode --------------------------------------------------- */
NJFN(m3g_poly_init)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_POLY, "_nj_winding", "I"), 168); /* CCW */
    nj_iput(vm, self, m3g_fof(vm, NJ_C_POLY, "_nj_culling", "I"), 160); /* BACK */
    nj_iput(vm, self, m3g_fof(vm, NJ_C_POLY, "_nj_shading", "I"), 164); /* FLAT */
    nj_iput(vm, self, m3g_fof(vm, NJ_C_POLY, "_nj_persp", "Z"), 1);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_POLY, "_nj_twosided", "Z"), 0);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_POLY, "_nj_localcam", "Z"), 0);
    return NJ_OK;
}
M3G_I_GET(m3g_poly_getWinding, NJ_C_POLY, "_nj_winding")
M3G_Z_SET(m3g_poly_setLocalCam, NJ_C_POLY, "_nj_localcam")
M3G_Z_GET(m3g_poly_isLocalCam, NJ_C_POLY, "_nj_localcam")
M3G_Z_GET(m3g_poly_isPersp, NJ_C_POLY, "_nj_persp")

/* ---- Sprite3D ------------------------------------------------------ */
M3G_Z_GET(m3g_sprite_isScaled, NJ_C_SPRITE3D, "_nj_scaled")
M3G_REF_GET(m3g_sprite_getAppearance, NJ_C_SPRITE3D, "_nj_app",
            "L" NJ_C_APPEAR ";")
M3G_REF_GET(m3g_sprite_getImage, NJ_C_SPRITE3D, "_nj_img",
            "L" NJ_C_IMAGE2D ";")
NJFN(m3g_sprite_setCrop)
{
    nj_ref self = NJ_THIS(args);
    static const char *names[4] = { "_nj_cropX", "_nj_cropY",
                                    "_nj_cropW", "_nj_cropH" };
    int i;

    for (i = 0; i < 4; i++) {
        nj_iput(vm, self, m3g_fof(vm, NJ_C_SPRITE3D, names[i], "I"),
                NJ_ARG_INT(args, i));
    }
    return NJ_OK;
}
M3G_I_GET(m3g_sprite_getCropX, NJ_C_SPRITE3D, "_nj_cropX")
M3G_I_GET(m3g_sprite_getCropY, NJ_C_SPRITE3D, "_nj_cropY")
M3G_I_GET(m3g_sprite_getCropW, NJ_C_SPRITE3D, "_nj_cropW")
M3G_I_GET(m3g_sprite_getCropH, NJ_C_SPRITE3D, "_nj_cropH")

/* ---- Texture2D ----------------------------------------------------- */
M3G_I_GET(m3g_tex_getLevelFilter, NJ_C_TEX2D, "_nj_filtLevel")
M3G_I_GET(m3g_tex_getImageFilter, NJ_C_TEX2D, "_nj_filtImage")
M3G_I_GET(m3g_tex_getWrappingS, NJ_C_TEX2D, "_nj_wrapS")
M3G_I_GET(m3g_tex_getWrappingT, NJ_C_TEX2D, "_nj_wrapT")
M3G_I_GET(m3g_tex_getBlending, NJ_C_TEX2D, "_nj_blend")
M3G_I_SET(m3g_tex_setBlendColor, NJ_C_TEX2D, "_nj_blendcolor")
M3G_I_GET(m3g_tex_getBlendColor, NJ_C_TEX2D, "_nj_blendcolor")

/* ---- Transformable.preRotate --------------------------------------- */
NJFN(m3g_xable_preRotate)
{
    nj_ref self = NJ_THIS(args);
    float *r = xable_part(vm, self, "_nj_r");
    float r2[NJ_MF];
    float cur[NJ_MF];

    if (!r) {
        return NJ_OK;
    }
    mat_identity(r2);
    mat_rotate(r2, NJ_ARG_FLOAT(args, 0), NJ_ARG_FLOAT(args, 1),
               NJ_ARG_FLOAT(args, 2), NJ_ARG_FLOAT(args, 3));
    memcpy(cur, r, sizeof cur);
    mat_mul(r2, cur, r);         /* R2 * R */
    xable_recompose(vm, self);
    return NJ_OK;
}

/* ---- Transform ----------------------------------------------------- */
NJFN(m3g_xf_init_copy)
{
    float *src = mat_of(vm, NJ_ARG_REF(args, 0), NJ_C_XFORM, "_nj_m");
    float *dst = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");

    if (src && dst) {
        memcpy(dst, src, sizeof(float) * NJ_MF);
    }
    return NJ_OK;
}
/*
 * postRotateQuat(x, y, z, w): a unit quaternion, converted with the same
 * row-major layout mat_rotate() writes, then post-multiplied.
 */
NJFN(m3g_xf_postRotateQuat)
{
    float x = NJ_ARG_FLOAT(args, 0), y = NJ_ARG_FLOAT(args, 1);
    float z = NJ_ARG_FLOAT(args, 2), w = NJ_ARG_FLOAT(args, 3);
    float n = sqrtf(x * x + y * y + z * z + w * w);
    float *m = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    float r[NJ_MF];
    float cur[NJ_MF];

    if (!m || n <= 0.0f) {
        return NJ_OK;                    /* a zero quaternion rotates nothing */
    }
    x /= n; y /= n; z /= n; w /= n;
    mat_identity(r);
    r[0] = 1.0f - 2.0f * (y * y + z * z);
    r[1] = 2.0f * (x * y - z * w);
    r[2] = 2.0f * (x * z + y * w);
    r[4] = 2.0f * (x * y + z * w);
    r[5] = 1.0f - 2.0f * (x * x + z * z);
    r[6] = 2.0f * (y * z - x * w);
    r[8] = 2.0f * (x * z - y * w);
    r[9] = 2.0f * (y * z + x * w);
    r[10] = 1.0f - 2.0f * (x * x + y * y);
    memcpy(cur, m, sizeof cur);
    mat_mul(cur, r, m);
    return NJ_OK;
}

/* ---- VertexArray --------------------------------------------------- */
/*
 * The file keeps its data as shorts, which is what the container format
 * uses; the byte form widens on the way in and narrows on the way out.
 */
static nj_ref m3g_varr_data(nj_vm *vm, nj_ref self)
{
    return nj_rget(vm, self, m3g_fof(vm, NJ_C_VARR, "_nj_data", "[S"));
}
NJFN(m3g_varr_set_bytes)
{
    return m3g_varr_set_values(vm, NJ_THIS(args), NJ_ARG_REF(args, 2),
                              NJ_ARG_INT(args, 0), NJ_ARG_INT(args, 1), 1);
}
M3G_I_GET(m3g_varr_getComponentType, NJ_C_VARR, "_nj_ctype")

/*
 * Shared validation for VertexArray.get().  A title hands in the first vertex
 * and the count; the old code read from first * comp with no lower bound, so a
 * negative firstVertex indexed before the array (a heap read underrun), and a
 * huge count could overflow the byte count.  The specification makes a bad
 * range or a too-small destination IllegalArgumentException/IndexOutOf-
 * BoundsException, not a memory error.
 */
static nj_status m3g_varr_get_begin(nj_vm *vm, nj_ref self, nj_ref out,
                                    nj_s4 first, nj_s4 count, nj_s4 *comp,
                                    nj_s4 *total)
{
    nj_s4 vertices = nj_iget(vm, self,
        nj_field_lookup(vm, NJ_C_VARR, "_nj_numVerts", "I", 0));

    *comp = nj_iget(vm, self,
        nj_field_lookup(vm, NJ_C_VARR, "_nj_numComp", "I", 0));
    *total = 0;
    if (!out) {
        NJ_THROW(vm, "java/lang/NullPointerException", "values array is null");
    }
    if (*comp < 1 || *comp > 4 || vertices < 0 || first < 0 || count < 0 ||
        first > vertices || count > vertices - first) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "invalid vertex range");
    }
    if ((nj_u8)(nj_u4)count * (nj_u8)(nj_u4)(*comp) >
        (nj_u8)nj_array_length(out)) {
        NJ_THROW(vm, "java/lang/IllegalArgumentException",
                 "the values array is too small");
    }
    *total = count * *comp;
    return NJ_OK;
}

NJFN(m3g_varr_get_short)
{
    nj_ref self = NJ_THIS(args);
    nj_ref src = m3g_varr_data(vm, self);
    nj_ref out = NJ_ARG_REF(args, 2);
    nj_s4 comp, total;
    nj_s4 first = NJ_ARG_INT(args, 0);
    nj_status st;

    st = m3g_varr_get_begin(vm, self, out, first, NJ_ARG_INT(args, 1),
                            &comp, &total);
    if (st != NJ_OK) {
        return st;
    }
    if (src && total > 0) {
        const nj_s2 *sp = (const nj_s2 *)nj_array_data(src);
        nj_s2 *dp = (nj_s2 *)nj_array_data(out);
        nj_s4 base = first * comp;
        nj_s4 i;

        if (sp && dp) {
            for (i = 0; i < total && base + i < (nj_s4)src->length; i++) {
                dp[i] = sp[base + i];
            }
        }
    }
    return NJ_OK;
}
NJFN(m3g_varr_get_bytes)
{
    nj_ref self = NJ_THIS(args);
    nj_ref src = m3g_varr_data(vm, self);
    nj_ref out = NJ_ARG_REF(args, 2);
    nj_s4 comp, total;
    nj_s4 first = NJ_ARG_INT(args, 0);
    nj_status st;

    st = m3g_varr_get_begin(vm, self, out, first, NJ_ARG_INT(args, 1),
                            &comp, &total);
    if (st != NJ_OK) {
        return st;
    }
    if (src && total > 0) {
        const nj_s2 *sp = (const nj_s2 *)nj_array_data(src);
        nj_u1 *dp = out->u.bytes;
        nj_s4 base = first * comp;
        nj_s4 i;

        if (sp && dp) {
            for (i = 0; i < total && base + i < (nj_s4)src->length; i++) {
                nj_s2 v = sp[base + i];

                dp[i] = (nj_u1)(nj_s1)(v > 127 ? 127 : (v < -128 ? -128 : v));
            }
        }
    }
    return NJ_OK;
}

/* ---- VertexBuffer -------------------------------------------------- */
NJFN(m3g_vbuf_init)
{
    nj_ref self = NJ_THIS(args);

    nj_iput(vm, self, m3g_fof(vm, NJ_C_VBUF, "_nj_defColor", "I"),
            (nj_s4)0xFFFFFFFF);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_VBUF, "_nj_bias", "F"), 0);
    return NJ_OK;
}
NJFN(m3g_vbuf_getVertexCount)
{
    nj_ref pos = nj_rget(vm, NJ_THIS(args),
                         m3g_fof(vm, NJ_C_VBUF, "_nj_positions",
                                 "L" NJ_C_VARR ";"));

    ret->i = pos ? nj_iget(vm, pos,
                           m3g_fof(vm, NJ_C_VARR, "_nj_numVerts", "I")) : 0;
    return NJ_OK;
}
M3G_REF_SET(m3g_vbuf_setNormals, NJ_C_VBUF, "_nj_normals", "L" NJ_C_VARR ";")
M3G_REF_GET(m3g_vbuf_getNormals, NJ_C_VBUF, "_nj_normals", "L" NJ_C_VARR ";")
M3G_REF_GET(m3g_vbuf_getColors, NJ_C_VBUF, "_nj_colors", "L" NJ_C_VARR ";")

/*
 * The float[] getters answer the values a title handed in, with the bias
 * and scale the JSR says to apply.  A vertex with no scale array is scaled
 * by 1, which is what a VertexBuffer that never called setScale() means.
 */
static float m3g_vbuf_scale(nj_vm *vm, nj_ref self, nj_s4 comp)
{
    nj_ref s = nj_rget(vm, self, m3g_fof(vm, NJ_C_VBUF, "_nj_scale", "[F"));

    if (!s || (nj_s4)s->length <= comp) {
        return 1.0f;
    }
    return ((const float *)s->u.bytes)[comp];
}
static void m3g_vbuf_read(nj_vm *vm, nj_ref va, nj_ref out, nj_s4 per_vertex,
                          nj_ref self)
{
    nj_ref data;
    nj_s4 nverts, comp, i, c;
    float bias;

    if (!va || !out) {
        return;
    }
    data = nj_rget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_data", "[S"));
    nverts = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_numVerts", "I"));
    /* The stride of the stored array is the component COUNT; the component
       size is only how wide one component is. */
    comp = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_numComp", "I"));
    bias = bits2f(nj_iget(vm, self, m3g_fof(vm, NJ_C_VBUF, "_nj_bias", "F")));
    for (i = 0; i < nverts; i++) {
        for (c = 0; c < per_vertex; c++) {
            float v = 0.0f;

            if (data && c < comp && i * comp + c < (nj_s4)data->length) {
                v = (float)((const nj_s2 *)data->u.bytes)[i * comp + c];
            } else if (c == 3) {
                v = 1.0f;               /* the W a position implies */
            }
            if (i * per_vertex + c < (nj_s4)out->length) {
                ((float *)out->u.bytes)[i * per_vertex + c] =
                    v * m3g_vbuf_scale(vm, self, c) + bias;
            }
        }
    }
}
NJFN(m3g_vbuf_getPositions)
{
    nj_ref self = NJ_THIS(args);
    nj_ref pos = nj_rget(vm, self,
                         m3g_fof(vm, NJ_C_VBUF, "_nj_positions",
                                 "L" NJ_C_VARR ";"));

    m3g_vbuf_read(vm, pos, NJ_ARG_REF(args, 0), 4, self);
    ret->r = pos;
    return NJ_OK;
}
NJFN(m3g_vbuf_getTexCoords)
{
    nj_ref self = NJ_THIS(args);
    nj_ref tex = nj_rget(vm, self,
                         m3g_fof(vm, NJ_C_VBUF, "_nj_tex0",
                                 "L" NJ_C_VARR ";"));

    m3g_vbuf_read(vm, tex, NJ_ARG_REF(args, 1), 2, self);
    ret->r = tex;
    return NJ_OK;
}

/* ---- World --------------------------------------------------------- */
NJFN(m3g_world_init)
{
    return NJ_OK;          /* a fresh World has no camera and no background */
}

/* ---- Graphics3D ---------------------------------------------------- */
NJFN(m3g_g3d_init)
{
    nj_iput(vm, NJ_THIS(args), m3g_fof(vm, NJ_C_G3D, "_nj_drfar", "F"),
            f2bits(1.0f));
    return NJ_OK;
}
M3G_REF_GET(m3g_g3d_getTarget, NJ_C_G3D, "_nj_target", "Ljava/lang/Object;")
M3G_I_GET(m3g_g3d_getHints, NJ_C_G3D, "_nj_hints")
M3G_Z_GET(m3g_g3d_isDepthBuffer, NJ_C_G3D, "_nj_depth")
M3G_I_GET(m3g_g3d_getViewportX, NJ_C_G3D, "_nj_vx")
M3G_I_GET(m3g_g3d_getViewportY, NJ_C_G3D, "_nj_vy")
M3G_I_GET(m3g_g3d_getViewportW, NJ_C_G3D, "_nj_vw")
M3G_I_GET(m3g_g3d_getViewportH, NJ_C_G3D, "_nj_vh")
NJFN(m3g_g3d_setDepthRange)
{
    nj_ref self = NJ_THIS(args);
    float near = NJ_ARG_FLOAT(args, 0), far = NJ_ARG_FLOAT(args, 1);

    if (near < 0.0f || near > 1.0f || far < 0.0f || far > 1.0f) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", NULL);
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_drnear", "F"),
            f2bits(NJ_ARG_FLOAT(args, 0)));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_drfar", "F"),
            f2bits(NJ_ARG_FLOAT(args, 1)));
    return NJ_OK;
}
M3G_F_GET(m3g_g3d_getDepthRangeNear, NJ_C_G3D, "_nj_drnear")
M3G_F_GET(m3g_g3d_getDepthRangeFar, NJ_C_G3D, "_nj_drfar")

/* The software pipeline shares private VM and M3G types with this unit. */
#include "m3g/raster.inc"

/* Per-draw state is mutable. Cache only the resolved field metadata
 * in this VM, and read the Java value again for each draw. A failed
 * lookup still raises the same InternalError and is retried next time. */
static nj_field *m3g_resolve_field(nj_vm *vm, int slot)
{
    static const struct { const char *cls, *name, *desc; } fields[] = {
#define NJ_RENDER_FIELD(id, cls, name, desc) [NJ_HF_M3G_##id] = { cls, name, desc },
#include "nj_render_fields.def"
#undef NJ_RENDER_FIELD
    };
    nj_field *f = m3g_fof(vm, fields[slot].cls, fields[slot].name, fields[slot].desc);
#if NJ_ENABLE_HOT_FIELDS
    vm->hot_field[slot] = f;
#endif
    return f;
}

static inline nj_field *m3g_field(nj_vm *vm, int slot)
{
#if NJ_ENABLE_HOT_FIELDS
    nj_field *f = vm->hot_field[slot];
    if (f) return f;
#endif
    return m3g_resolve_field(vm, slot);
}

static inline nj_ref m3g_ref(nj_vm *vm, nj_ref obj, int slot)
{
    const nj_field *f = m3g_field(vm, slot);
    return f ? nj_field_read_ref_fast(vm, obj, f) : NULL;
}

static inline nj_s4 m3g_int(nj_vm *vm, nj_ref obj, int slot)
{
    const nj_field *f = m3g_field(vm, slot);
    if (!f) return 0;
    /* Match nj_iget: float values are exchanged as raw Java bits. */
    if (f->ptype == NJ_PT_FLOAT) return (nj_s4)nj_field_read_bits32_fast(vm, obj, f);
    return nj_field_read_int_fast(vm, obj, f);
}

/* Vertex arrays -> clipping and projection -> accelerator or software draw.
 * All stages share one translation unit and borrow data for one draw.
 * Keep native method registration in this file for the API audit. */
#include "m3g/geometry.inc"
#include "m3g/accelerator.inc"
#include "m3g/draw.inc"

static nj_u4 m3g_render_jr(nj_vm *vm, nj_ref self, nj_ref vb, nj_ref ib,
                           nj_ref app, nj_ref xf)
{
    m3g_jr r;
    float model[16];
    nj_ref d;

    if (!vm || !self || !vb) {
        return 0u;
    }
    memset(model, 0, sizeof(model));
    model[0] = model[5] = model[10] = model[15] = 1.0f;
    if (xf) {
        d = nj_rget(vm, xf, m3g_fof(vm, NJ_C_XFORM, "_nj_m", "[F"));
        if (d && nj_array_length(d) >= 16) {
            memcpy(model, nj_array_data(d), sizeof(float) * 16u);
        }
    }
    if (!jr_setup(vm, self, vb, ib, app, 0, NULL, NULL, 0, model, NULL, &r)) {
        return 0u;
    }
    return jr_draw(&r);
}

/*
 * The lights that live in the scene graph.  A file-authored scene carries its
 * Light as a child of a Group or of the World, and the reference
 * implementation lights a World from exactly those nodes; the JSR's own list
 * (Graphics3D.addLight) is the other way a title can do it.  Without this the
 * rally title - whose every .m3g file holds one Light - was drawn with no
 * light at all, which left its track the material's emissive colour.
 */
static void collect_lights_walk(nj_vm *vm, nj_ref o, nj_ref *out, float *mats,
                                const float *parent, nj_u4 cap, nj_u4 *n,
                                int depth)
{
    const char *cn;
    nj_ref kids, m;
    nj_value v;
    nj_u4 len, i;
    float model[16];

    if (!o || depth > 32) {
        return;
    }
    {
        nj_field *hf = nj_field_lookup(vm, NJ_C_NODE, "_nj_hidden", "Z", 0);

        if (hf && nj_iget(vm, o, hf)) {
            return;              /* a light under a hidden node lights nothing */
        }
    }
    cn = nj_ref_class_name(o);
    memcpy(model, parent, sizeof(model));
    m = nj_rget(vm, o, nj_field_lookup(vm, NJ_C_XABLE, "_nj_m", "[F", 0));
    if (m && nj_array_length(m) >= 16) {
        mat_mul(parent, (const float *)nj_array_data(m), model);
    }
    if (cn != NULL && strcmp(cn, NJ_C_LIGHT) == 0) {
        if (*n < cap) {
            out[*n] = o;
            if (mats) { memcpy(mats + (*n) * 16u, model, sizeof(model)); }
        }
        (*n)++;
        return;
    }
    if (cn == NULL || (strcmp(cn, NJ_C_GROUP) != 0 &&
                       strcmp(cn, NJ_C_WORLD) != 0)) {
        return;                  /* a Camera, a Mesh, a Sprite: no children */
    }
    kids = nj_rget(vm, o, nj_field_lookup(vm, NJ_C_GROUP, "_nj_kids",
                                          "L" NJ_C_VECTOR ";", 0));
    if (!kids) { return; }
    v.i = 0;
    if (nj_call(vm, kids, NJ_C_VECTOR, "size", "()I", NULL, &v) != NJ_OK) {
        return;
    }
    len = (nj_u4)v.i;
    for (i = 0u; i < len; i++) {
        nj_value a, r;
        a.i = (nj_s4)i;
        r.r = 0;
        if (nj_call(vm, kids, NJ_C_VECTOR, "elementAt",
                    "(I)Ljava/lang/Object;", &a, &r) == NJ_OK) {
            collect_lights_walk(vm, r.r, out, mats, model, cap, n, depth + 1);
        }
    }
}


/*
 * Draw every mesh the walk collected, each with its own matrix, vertex buffer,
 * index buffer and first submesh appearance.  That is what gives a World its
 * materials, textures, lighting, fog, culling and depth: before this, a World
 * was drawn as flat white triangles with no transform at all.
 */
/* Sprite geometry is made on the C stack.  NULL vb selects only the common
 * camera, surface, compositing and fog state, never mesh appearance textures. */
static nj_u4 jr_sprite(nj_vm *vm, nj_ref self, nj_ref sprite, nj_ref world,
                        const float *model, m3g_frame *fc)
{
    nj_ref image = nj_rget(vm, sprite, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_img",
                                              "L" NJ_C_IMAGE2D ";"));
    nj_ref app = nj_rget(vm, sprite, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_app",
                                            "L" NJ_C_APPEAR ";"));
    nj_ref pixels, ancestor;
    nj_s4 iw, ih, fmt, cx, cy, cw, ch;
    nj_s8 aw, ah, left, top, right, bottom;
    m3g_jr r;
    jr_vtx v[4];
    float origin[3], center[2], inv, ndc_z, alpha = 1.0f;
    double halfw, halfh, x0, x1, y0, y1, sx0, sx1, sy0, sy1;
    double u0, u1, t0, t1;
    int k, scaled, flipx, flipy;

#if NJ_ENABLE_FSR2
    if (vm->render_quality.fsr2) m3g_temporal_invalidate(vm);
#endif
    if (!image || !app) { return 0u; }
    iw = nj_iget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"));
    ih = nj_iget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"));
    fmt = m3g_image_format(vm, image);
    pixels = nj_rget(vm, image, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B"));
    if (iw <= 0 || ih <= 0 || (fmt != 99 && fmt != 100) || !pixels) { return 0u; }
    /* Divide before multiplying: dimensions and array bounds are untrusted. */
    if ((nj_size)iw > (nj_size)nj_array_length(pixels) / (fmt == 100 ? 4u : 3u) /
                      (nj_size)ih) { return 0u; }
    cx = nj_iget(vm, sprite, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropX", "I"));
    cy = nj_iget(vm, sprite, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropY", "I"));
    cw = nj_iget(vm, sprite, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropW", "I"));
    ch = nj_iget(vm, sprite, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_cropH", "I"));
    flipx = cw < 0; flipy = ch < 0;
    aw = flipx ? -(nj_s8)cw : (nj_s8)cw;
    ah = flipy ? -(nj_s8)ch : (nj_s8)ch;
    if (!aw || !ah) { return 0u; }
    left = cx > 0 ? cx : 0; top = cy > 0 ? cy : 0;
    right = (nj_s8)cx + aw; bottom = (nj_s8)cy + ah;
    if (right > iw) { right = iw; }
    if (bottom > ih) { bottom = ih; }
    if (right <= left || bottom <= top) { return 0u; }
    if (!jr_setup(vm, self, 0, 0, app, world, NULL, NULL, 0, model, fc, &r) ||
        !r.sw.surf) {
        return 0u;
    }
    origin[0] = r.mv[3]; origin[1] = r.mv[7]; origin[2] = r.mv[11];
    jr_project(r.proj, origin, 0.5f * (float)r.vw, 0.5f * (float)r.vh, center, &inv, &ndc_z);
    if (!isfinite(inv) || inv <= 0.0f || !isfinite(center[0]) ||
        !isfinite(center[1]) || !isfinite(origin[2])) { return 0u; }
    scaled = nj_iget(vm, sprite, m3g_fof(vm, NJ_C_SPRITE3D, "_nj_scaled", "Z"));
    if (scaled) {
        float extent[3], projected[2], wi;
        double hx = 0.5 * sqrt((double)r.mv[0]*r.mv[0] +
                              (double)r.mv[4]*r.mv[4] + (double)r.mv[8]*r.mv[8]);
        double hy = 0.5 * sqrt((double)r.mv[1]*r.mv[1] +
                              (double)r.mv[5]*r.mv[5] + (double)r.mv[9]*r.mv[9]);
        memcpy(extent, origin, sizeof(extent));
        extent[0] += (float)hx;
        jr_project(r.proj, extent, 0.5f * (float)r.vw, 0.5f * (float)r.vh, projected, &wi, NULL);
        if (!(wi > 0.0f)) { return 0u; }
        halfw = fabs((double)projected[0] - center[0]);
        memcpy(extent, origin, sizeof(extent));
        extent[1] += (float)hy;
        jr_project(r.proj, extent, 0.5f * (float)r.vw, 0.5f * (float)r.vh, projected, &wi, NULL);
        if (!(wi > 0.0f)) { return 0u; }
        halfh = fabs((double)projected[1] - center[1]);
    } else {
        halfw = 0.5 * (double)aw;
        halfh = 0.5 * (double)ah;
    }
    /* The full crop, including portions outside the image, defines size.
     * Flips reverse sampling; the crop intersection retains its placement. */
    x0 = center[0] + halfw * (2.0 * ((double)left - cx) / aw - 1.0);
    x1 = center[0] + halfw * (2.0 * ((double)right - cx) / aw - 1.0);
    y0 = center[1] + halfh * (2.0 * ((double)top - cy) / ah - 1.0);
    y1 = center[1] + halfh * (2.0 * ((double)bottom - cy) / ah - 1.0);
    if (!isfinite(x0) || !isfinite(x1) || !isfinite(y0) || !isfinite(y1) ||
        x1 <= x0 || y1 <= y0) { return 0u; }
    /* Clip the rectangle before float-to-int raster bounds conversions, and
     * interpolate its UVs so huge off-screen crops cannot overflow them. */
    sx0 = fmax(x0, fmax(0.0, -(double)r.vx));
    sx1 = fmin(x1, fmin((double)r.vw, (double)r.sw.surf->width - r.vx));
    sy0 = fmax(y0, fmax(0.0, -(double)r.vy));
    sy1 = fmin(y1, fmin((double)r.vh, (double)r.sw.surf->height - r.vy));
    if (sx1 <= sx0 || sy1 <= sy0) { return 0u; }
    u0 = flipx ? (double)right / iw : (double)left / iw;
    u1 = flipx ? (double)left / iw : (double)right / iw;
    t0 = flipy ? (double)bottom / ih : (double)top / ih;
    t1 = flipy ? (double)top / ih : (double)bottom / ih;
    r.sw.sprite = 1;
    r.sw.tex = (const nj_u1 *)nj_array_data(pixels);
    r.sw.tex_w = iw; r.sw.tex_h = ih; r.sw.tex_bpp = fmt == 100 ? 4 : 3;
    r.sw.sprite_l = (int)left; r.sw.sprite_t = (int)top;
    r.sw.sprite_r = (int)right; r.sw.sprite_b = (int)bottom;
    r.sw.wrap_s = r.sw.wrap_t = 240; r.sw.filt_image = 210;
    r.sw.filt_level = 208;
    r.sw.texfunc = 228; r.sw.cull = 162; r.sw.sprite_fog = 1.0f;
    r.sw.sprite_fog_colour = r.fog_colour;
    if (r.fog) {
        float depth = fabsf(origin[2]);
        float span = r.fog_far - r.fog_near;
        float f = r.fog_mode == 81 ? (span > 0.0f ? (r.fog_far-depth)/span : 1.0f)
                                   : expf(-r.fog_density * depth);
        r.sw.sprite_fog = isfinite(f) ? fminf(1.0f, fmaxf(0.0f, f)) : 1.0f;
    }
    ancestor = sprite;
    for (k = 0; ancestor && k <= 32; k++) {
        if (nj_iget(vm, ancestor, m3g_fof(vm, NJ_C_NODE, "_nj_alphaSet", "Z"))) {
            float a = bits2f(nj_iget(vm, ancestor, m3g_fof(vm, NJ_C_NODE, "_nj_alpha", "F")));
            alpha *= isfinite(a) ? fminf(1.0f, fmaxf(0.0f, a)) : 1.0f;
        }
        if (ancestor == world) { break; }
        ancestor = nj_rget(vm, ancestor, m3g_fof(vm, NJ_C_NODE, "_nj_parent", "L" NJ_C_NODE ";"));
    }
    r.sw.sprite_alpha = (int)(alpha * 255.0f + 0.5f);
    memset(v, 0, sizeof(v));
    for (k = 0; k < 4; k++) {
        double x = (k == 1 || k == 2) ? sx1 : sx0;
        double y = k >= 2 ? sy1 : sy0;
        v[k].xy[0] = (float)(x + r.vx); v[k].xy[1] = (float)(y + r.vy);
        v[k].inv = inv;
        v[k].ndc_z = ndc_z;
        v[k].st[0] = (float)(u0 + (u1-u0) * ((x-x0)/(x1-x0)));
        v[k].st[1] = (float)(t0 + (t1-t0) * ((y-y0)/(y1-y0)));
        memcpy(v[k].pe, origin, sizeof(origin));
        jr_clip_distances(r.proj, &v[k]);
        v[k].rgb = 0xFFFFFFFFu;
    }
    if (vm->render_quality.scale > 1 || vm->render_quality.ssaa > 1 || vm->render_quality.fsr2) {
        m3g_jr hd;
        if (jr_hd_target(&r, &hd)) {
            /* A resident backend owns the HD target between CPU accesses.  The
             * software order is geometry first, the sprite on top, so commit
             * the queued GPU batches and export their result into the pixels
             * before the CPU rasteriser writes them: the sprite then lands on
             * top of the GPU frame, and the next GPU batch imports it back
             * instead of overwriting it. */
            jr_hd_flush_queued(&r);
            jr_hd_sync(&r);
            jr_triangle_v(&hd, &v[0], &v[1], &v[2]);
            jr_triangle_v(&hd, &v[0], &v[2], &v[3]);
            /* The sprite now owns the pixels on top of the exported GPU
               frame; the presenter must show this copy, not the GPU one. */
            {
                nj_render_mirror *mirror = nj_midp_hd_target(vm, r.sw.surf);
                if (mirror) mirror->cpu_final = 1;
            }
        }
    }
    jr_triangle_v(&r, &v[0], &v[1], &v[2]);
    jr_triangle_v(&r, &v[0], &v[2], &v[3]);
    return r.drawn;
}

/*
 * Pose one SkinnedMesh: blend every bone over the vertices it owns and store
 * the result as three floats per vertex in the mesh's own space (positions,
 * and normals when the buffer carries them).
 *
 * The maths is JSR 184's, and the order of the product is what matters: for
 * each bone
 *     S = current(bone -> mesh) * atRest(mesh -> bone)
 * maps a bind-pose vertex into the current pose.  Every vertex a bone owns is
 * accumulated as w * S * v and the accumulation is divided by the weight sum;
 * a vertex no bone claims keeps its bind-pose position.  Weights are integers
 * and need not sum to anything, so normalising by the sum is what makes a
 * weight of 255 and one of 1000 behave the same.
 *
 * Returns 0 when the rig cannot be evaluated (no buffers, a bone outside the
 * mesh's graph).  The caller then draws the bind pose through the ordinary
 * quantised path: an unresolvable rig costs a pose, never a visible model.
 */
static int m3g_skin_pose(nj_vm *vm, nj_ref mesh, float **pos_out,
                         float **nrm_out, nj_s4 *n_out)
{
    nj_ref vb, va, nva, bones, firsts, counts, ws, binds;
    const nj_s2 *src = NULL, *nsrc = NULL;
    nj_s4 n, i, nverts, pcomp, ptype, pfirst, pcount;
    nj_s4 ncomp = 0, nfirst = 0, ncount = 0, ntype = 0;
    float pfac = 1.0f, pbias[3];
    float *pp = NULL, *pn = NULL, *wsum = NULL;
    nj_u4 b;

    *pos_out = NULL;
    *nrm_out = NULL;
    *n_out = 0;
    n = nj_iget(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_skin_n", "I"));
    if (n <= 0) {
        return 0;
    }
    bones  = nj_rget(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_bones",
                                       "[L" NJ_C_NODE ";"));
    firsts = nj_rget(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_skin_first", "[I"));
    counts = nj_rget(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_skin_count", "[I"));
    ws     = nj_rget(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_skin_w", "[I"));
    binds  = nj_rget(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_skin_bind", "[F"));
    if (!bones || !firsts || !counts || !ws || !binds ||
        (nj_s4)nj_array_length(firsts) < n ||
        (nj_s4)nj_array_length(counts) < n ||
        (nj_s4)nj_array_length(ws) < n ||
        (nj_s4)nj_array_length(binds) < n * 16) {
        return 0;
    }
    vb = nj_rget(vm, mesh, nj_field_lookup(vm, NJ_C_MESH, "_nj_vb",
                                           "L" NJ_C_VBUF ";", 0));
    if (!vb) {
        return 0;
    }
    va = nj_rget(vm, vb, m3g_fof(vm, NJ_C_VBUF, "_nj_positions",
                                 "L" NJ_C_VARR ";"));
    if (!va) {
        return 0;
    }
    {
        nj_ref arr = nj_rget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_data", "[S"));

        if (!arr) {
            return 0;
        }
        src = (const nj_s2 *)nj_array_data(arr);
    }
    pcomp  = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_numComp", "I"));
    pfirst = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_first", "I"));
    ptype  = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_ctype", "I"));
    pcount = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_count", "I"));
    nverts = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_numVerts", "I"));
    if (!src || pcomp < 2 || nverts <= 0 || pfirst != 0) {
        return 0;          /* a shifted array would misindex the bone ranges */
    }
    if (pcount <= 0 || pcount > nverts) {
        pcount = nverts;
    }
    pfac = bits2f(nj_iget(vm, vb, m3g_fof(vm, NJ_C_VBUF, "_nj_bias", "F")));
    if (!(pfac > 0.0f) && !(pfac < 0.0f)) {
        pfac = 1.0f;
    }
    pbias[0] = pbias[1] = pbias[2] = 0.0f;
    {
        nj_ref sb = nj_rget(vm, vb, m3g_fof(vm, NJ_C_VBUF, "_nj_scale", "[F"));

        if (sb && nj_array_length(sb) >= 3) {
            memcpy(pbias, nj_array_data(sb), sizeof(float) * 3u);
        }
    }
    nva = nj_rget(vm, vb, m3g_fof(vm, NJ_C_VBUF, "_nj_normals",
                                  "L" NJ_C_VARR ";"));
    if (nva) {
        nj_ref arr = nj_rget(vm, nva, m3g_fof(vm, NJ_C_VARR, "_nj_data", "[S"));

        if (arr) {
            nsrc   = (const nj_s2 *)nj_array_data(arr);
            ncomp  = nj_iget(vm, nva, m3g_fof(vm, NJ_C_VARR, "_nj_numComp", "I"));
            nfirst = nj_iget(vm, nva, m3g_fof(vm, NJ_C_VARR, "_nj_first", "I"));
            ncount = nj_iget(vm, nva, m3g_fof(vm, NJ_C_VARR, "_nj_numVerts", "I"));
            ntype  = nj_iget(vm, nva, m3g_fof(vm, NJ_C_VARR, "_nj_ctype", "I"));
            if (ncomp < 3 || nfirst != 0) {
                nsrc = NULL;
            }
        }
    }
    /*
     * The pose buffers are cached on the mesh, not allocated per frame.
     *
     * A SkinnedMesh is posed on every rendered frame, and a title can have
     * dozens of them with thousands of vertices each (杀戮机器 has 38), so
     * allocating position, normal and weight arrays per frame churned
     * megabytes per second through the host allocator.  One float array of
     * seven values per vertex holds all three (xyz, xyz, weight); the mesh
     * keeps it in _nj_pose and grows it only if a later frame has more
     * vertices.  It lives as long as the mesh, so a scene's skinned memory is
     * bounded by its skeletons' vertex counts.
     */
    {
        nj_ref pose = nj_rget(vm, mesh, m3g_fof(vm, NJ_C_SKIN,
                                                 "_nj_pose", "[F"));
        nj_s4 have = nj_iget(vm, mesh, m3g_fof(vm, NJ_C_SKIN,
                                               "_nj_pose_nv", "I"));
        nj_s4 need = nverts * 7;

        if (need < 0) {
            return 0;               /* a count a hostile file could wrap */
        }
        if (!pose || have < nverts || (nj_s4)nj_array_length(pose) < need) {
            pose = nj_array_new(vm, "F", (nj_u4)need);
            if (!pose) {
                return 0;
            }
            nj_rput(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_pose", "[F"), pose);
            nj_iput(vm, mesh, m3g_fof(vm, NJ_C_SKIN, "_nj_pose_nv", "I"),
                    nverts);
        }
        pp = (float *)nj_array_data(pose);
        if (!pp) {
            return 0;
        }
        pn = nsrc ? pp + (nj_size)nverts * 3u : NULL;
        wsum = pp + (nj_size)nverts * 6u;
    }
    memset(pp, 0, (nj_size)nverts * 7u * sizeof(float));
    if (pn) { memset(pn, 0, (nj_size)nverts * 3u * sizeof(float)); }
    memset(wsum, 0, (nj_size)nverts * sizeof(float));
    {
        const nj_s4 *fi = (const nj_s4 *)nj_array_data(firsts);
        const nj_s4 *co = (const nj_s4 *)nj_array_data(counts);
        const nj_s4 *wt = (const nj_s4 *)nj_array_data(ws);
        const float *bf = (const float *)nj_array_data(binds);

        for (b = 0u; b < (nj_u4)n && fi && co && wt && bf; b++) {
            nj_ref bone = nj_array_get_ref(bones, b);
            float cur[NJ_MF], bindm[NJ_MF], sm[NJ_MF];
            nj_s4 first, count, w, v;

            if (!bone) {
                continue;
            }
            first = fi[b];
            count = co[b];
            w = wt[b];
            if (w <= 0 || count <= 0 || first < 0) {
                continue;
            }
            if (!m3g_path_xform(vm, bone, mesh, cur)) {
                continue;
            }
            memcpy(bindm, bf + (nj_size)b * 16u, sizeof(bindm));
            mat_mul(cur, bindm, sm);
            for (v = first; v < first + count && v < nverts; v++) {
                const nj_s2 *sp = src + (nj_size)v * (nj_size)pcomp;
                float fw = (float)w;
                float x = (float)sp[0], y = (float)sp[1];
                float z = (pcomp > 2) ? (float)sp[2] : 0.0f;
                float *ap = pp + (nj_size)v * 3u;

                if (ptype == 2) {
                    x /= 65536.0f; y /= 65536.0f; z /= 65536.0f;
                }
                x = x * pfac + pbias[0];
                y = y * pfac + pbias[1];
                z = z * pfac + pbias[2];
                ap[0] += (sm[0] * x + sm[1] * y + sm[2]  * z + sm[3])  * fw;
                ap[1] += (sm[4] * x + sm[5] * y + sm[6]  * z + sm[7])  * fw;
                ap[2] += (sm[8] * x + sm[9] * y + sm[10] * z + sm[11]) * fw;
                wsum[v] += fw;
                if (pn && v < ncount) {
                    const nj_s2 *np = nsrc + (nj_size)v * (nj_size)ncomp;
                    float nx = (float)np[0], ny = (float)np[1];
                    float nz = (float)np[2];
                    float *bp = pn + (nj_size)v * 3u;

                    if (ntype == 2) {
                        nx /= 65536.0f; ny /= 65536.0f; nz /= 65536.0f;
                    }
                    /* Normals take rotation and scale only, not translation. */
                    bp[0] += (sm[0] * nx + sm[1] * ny + sm[2]  * nz) * fw;
                    bp[1] += (sm[4] * nx + sm[5] * ny + sm[6]  * nz) * fw;
                    bp[2] += (sm[8] * nx + sm[9] * ny + sm[10] * nz) * fw;
                }
            }
        }
    }
    for (i = 0; i < nverts; i++) {
        float w = wsum[i];
        float *ap = pp + (nj_size)i * 3u;

        if (w > 0.0001f) {
            float inv = 1.0f / w;

            ap[0] *= inv;
            ap[1] *= inv;
            ap[2] *= inv;
            if (pn) {
                float *bp = pn + (nj_size)i * 3u;
                float len = bp[0] * bp[0] + bp[1] * bp[1] + bp[2] * bp[2];

                if (len > 1.0e-12f) {
                    len = 1.0f / sqrtf(len);
                    bp[0] *= len; bp[1] *= len; bp[2] *= len;
                }
            }
        } else {
            /* No bone claims this vertex: it keeps the bind pose. */
            const nj_s2 *sp = src + (nj_size)i * (nj_size)pcomp;
            float x = (float)sp[0], y = (float)sp[1];
            float z = (pcomp > 2) ? (float)sp[2] : 0.0f;

            if (ptype == 2) {
                x /= 65536.0f; y /= 65536.0f; z /= 65536.0f;
            }
            ap[0] = x * pfac + pbias[0];
            ap[1] = y * pfac + pbias[1];
            ap[2] = z * pfac + pbias[2];
            if (pn && i < ncount) {
                const nj_s2 *np = nsrc + (nj_size)i * (nj_size)ncomp;
                float *bp = pn + (nj_size)i * 3u;

                bp[0] = (float)np[0];
                bp[1] = (float)np[1];
                bp[2] = (float)np[2];
                if (ntype == 2) {
                    bp[0] /= 65536.0f; bp[1] /= 65536.0f; bp[2] /= 65536.0f;
                }
            }
        }
    }
    /*
     * No host frees here: the buffers now live on the SkinnedMesh object as
     * long as it exists (see the cache above), so the caller must not free
     * them either.
     */
    *pos_out = pp;
    *nrm_out = pn;
    *n_out = nverts;
    return 1;
}

static nj_u4 m3g_world_draw(nj_vm *vm, nj_ref self, nj_ref root,
                            nj_ref *meshes, float *mats, nj_u4 n,
                            const nj_ref *slights, const float *slmats,
                            nj_s4 snlights)
{
    nj_u4 i, drawn = 0u;
    m3g_frame frame;                /* the Graphics3D half, per pass */

    frame.valid = 0;

    for (i = 0u; i < n; i++) {
        nj_ref vb, ib = 0, app = 0, subs;
        m3g_jr r;

        const char *cn = nj_ref_class_name(meshes[i]);
        if (cn && (strcmp(cn, NJ_C_SPRITE3D) == 0 || strcmp(cn, NJ_C_M3G_SPRITE) == 0)) {
            drawn += jr_sprite(vm, self, meshes[i], root,
                               mats + (nj_size)i * 16u, &frame);
            continue;
        }
        vb = nj_rget(vm, meshes[i], nj_field_lookup(vm, NJ_C_MESH, "_nj_vb",
                                                    "L" NJ_C_VBUF ";", 0));
        if (!vb) {
            continue;                   /* a mesh with no vertices draws nothing */
        }
        ib = nj_rget(vm, meshes[i], nj_field_lookup(vm, NJ_C_MESH, "_nj_ib",
                                                    "L" NJ_C_IBUF ";", 0));
        subs = nj_rget(vm, meshes[i], nj_field_lookup(vm, NJ_C_MESH, "_nj_subs",
                                                      "L" NJ_C_VECTOR ";", 0));
        {
            nj_ref ibs = nj_rget(vm, meshes[i], m3g_fof(vm, NJ_C_MESH,
                                     "_nj_ibs", "[L" NJ_C_IBUF ";"));
            nj_s4 k, count = get_submesh_count(vm, meshes[i]);
            float *posed = NULL, *posed_nrm = NULL;
            nj_s4 posed_n = 0;

            /*
             * A SkinnedMesh is posed once per frame, before its submeshes, so
             * every submesh draws the same deformed vertices.  If the rig
             * cannot be evaluated the arrays stay NULL and the bind pose in
             * the vertex buffer draws exactly as any other mesh would.
             */
            if (cn && strcmp(cn, NJ_C_SKIN) == 0) {
                (void)m3g_skin_pose(vm, meshes[i], &posed, &posed_nrm,
                                    &posed_n);
            }
            for (k = 0; k < count; k++) {
                nj_value a0, rr;
                app = 0;
                if (ibs) ib = nj_array_get_ref(ibs, (nj_u4)k);
                if (subs) {
                    a0.i = k;
                    rr.r = 0;
                    if (nj_call(vm, subs, NJ_C_VECTOR, "elementAt",
                                "(I)Ljava/lang/Object;", &a0, &rr) != NJ_OK)
                        continue;
                    app = rr.r;
                }
                if (!app || !ib) continue;
                if (jr_setup(vm, self, vb, ib, app, root, slights, slmats,
                             snlights, mats + (nj_size)i * 16u, &frame, &r)) {
                    if (posed) {
                        r.posed_pos = posed;
                        r.posed_nrm = posed_nrm;
                        r.posed_n = posed_n;
                    }
#if NJ_ENABLE_FSR2
                    r.hd_node = meshes[i];
#endif
                    drawn += jr_draw(&r);
                }
            }
            /* The pose lives on the SkinnedMesh object now (cached there by
               m3g_skin_pose), so there is nothing to free here. */
        }
    }
    return drawn;
}


NJFN(m3g_g3d_render5)
{
    nj_u4 drew = m3g_render_jr(vm, NJ_THIS(args), NJ_ARG_REF(args, 0),
                               NJ_ARG_REF(args, 1), NJ_ARG_REF(args, 2),
                               NJ_ARG_REF(args, 3));
    ret->i = (nj_s4)drew;
    return NJ_OK;
}
NJFN(m3g_g3d_getCamera)
{
    nj_ref cam = nj_rget(vm, NJ_THIS(args),
                         m3g_fof(vm, NJ_C_G3D, "_nj_camera",
                                 "L" NJ_C_CAMERA ";"));
    nj_ref m = nj_rget(vm, NJ_THIS(args),
                       m3g_fof(vm, NJ_C_G3D, "_nj_cam_m", "[F"));
    float *out = mat_of(vm, NJ_ARG_REF(args, 0), NJ_C_XFORM, "_nj_m");

    if (out && m && m->length >= (nj_s4)NJ_MF) {
        memcpy(out, (const float *)m->u.bytes, sizeof(float) * NJ_MF);
    }
    ret->r = cam;
    return NJ_OK;
}
/*
 * The light list: an object array of Light plus one float[] per slot for
 * the transform each was given.  Index 0 is LIGHT_0, so a title that sets
 * slot 3 alone still reports a count of 4, which is what the JSR means by
 * "the number of lights in the array".
 */
static nj_ref m3g_g3d_slot(nj_vm *vm, nj_ref self, const char *fld,
                           const char *elem, const char *arrtype, nj_s4 index)
{
    /*
     * The field is an array of `elem` (so its descriptor is `arrtype`, which
     * for a light array is "[Ljavax/microedition/m3g/Light;" and not the
     * element descriptor).  Looking the field up with the element descriptor
     * is what made setLight() throw the moment a title called it.
     */
    nj_ref arr = nj_rget(vm, self, m3g_fof(vm, NJ_C_G3D, fld, arrtype));

    if (!arr || (nj_s4)arr->length <= index) {
        nj_ref bigger = nj_object_array_new(vm, elem, (nj_u4)index + 8u);
        nj_s4 i;

        if (!bigger) {
            return NULL;
        }
        for (i = 0; arr && i < (nj_s4)arr->length; i++) {
            nj_array_set_ref(bigger, (nj_u4)i, nj_array_get_ref(arr, (nj_u4)i));
        }
        nj_rput(vm, self, m3g_fof(vm, NJ_C_G3D, fld, arrtype), bigger);
        arr = bigger;
    }
    return arr;
}
NJFN(m3g_g3d_setLight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 index = NJ_ARG_INT(args, 0);
    nj_ref lights, mats;
    float *src;

    if (index < 0) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException", "negative light");
    }
    /*
     * The renderer and its per-draw tables are NJ_M3G_LIGHTS entries wide, so
     * an index past the last one cannot be lit no matter what gets stored.
     * Growing the Java side to the requested index instead let a crafted or
     * corrupted index (Integer.MAX_VALUE) overflow the `index + 1` below
     * before the out-of-memory check could refuse it.
     */
    if (index >= NJ_M3G_LIGHTS) {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException", "light index");
    }
    lights = m3g_g3d_slot(vm, self, "_nj_lights", "L" NJ_C_LIGHT ";",
                              "[L" NJ_C_LIGHT ";", index);
    {
        nj_ref old = nj_rget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_lmats", "[F"));
        nj_u4 count = (nj_u4)(index + 1) * NJ_MF;

        mats = old;
        if (!mats || nj_array_length(mats) < count) {
            mats = nj_array_new(vm, "F", count);
            if (!mats) { return nj_throw_oom(vm); }
            if (old) {
                memcpy(nj_array_data(mats), nj_array_data(old),
                       (nj_size)nj_array_length(old) * sizeof(float));
            }
            nj_rput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_lmats", "[F"), mats);
        }
    }
    if (!lights) {
        return nj_throw_oom(vm);
    }
    nj_array_set_ref(lights, (nj_u4)index, NJ_ARG_REF(args, 1));
    {
        float *dst = (float *)nj_array_data(mats) + (nj_size)index * NJ_MF;

        src = mat_of(vm, NJ_ARG_REF(args, 2), NJ_C_XFORM, "_nj_m");
        if (src) {
            memcpy(dst, src, sizeof(float) * NJ_MF);
        } else {
            memset(dst, 0, sizeof(float) * NJ_MF);
            dst[0] = dst[5] = dst[10] = dst[15] = 1.0f;
        }
    }
    if (nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_nlights", "I")) < index + 1) {
        nj_iput(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_nlights", "I"), index + 1);
    }
    return NJ_OK;
}
NJFN(m3g_g3d_getLightCount)
{
    ret->i = nj_iget(vm, NJ_THIS(args),
                     m3g_fof(vm, NJ_C_G3D, "_nj_nlights", "I"));
    return NJ_OK;
}
NJFN(m3g_g3d_getLight)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 index = NJ_ARG_INT(args, 0);
    nj_ref lights = nj_rget(vm, self,
                            m3g_fof(vm, NJ_C_G3D, "_nj_lights",
                                    "[L" NJ_C_LIGHT ";"));
    nj_ref mats = nj_rget(vm, self,
                          m3g_fof(vm, NJ_C_G3D, "_nj_lmats", "[F"));
    float *out = mat_of(vm, NJ_ARG_REF(args, 1), NJ_C_XFORM, "_nj_m");

    /*
     * The light array keeps its slots after resetLights() and it has slack
     * past the last light that was set, so the array length is not the light
     * count: indexing by it handed back a null or an already removed light
     * where the specification asks for IndexOutOfBoundsException.
     */
    if (lights && index >= 0 &&
        index < nj_iget(vm, self, m3g_fof(vm, NJ_C_G3D, "_nj_nlights", "I")) &&
        index < (nj_s4)lights->length) {
        ret->r = nj_array_get_ref(lights, (nj_u4)index);
    } else {
        NJ_THROW(vm, "java/lang/IndexOutOfBoundsException", "light index");
    }
    if (out && mats && (nj_s4)mats->length >= NJ_MF * (index + 1)) {
        const float *all = (const float *)nj_array_data(mats);

        memcpy(out, all + (nj_u4)index * NJ_MF, sizeof(float) * NJ_MF);
    }
    return NJ_OK;
}

/* A boxed value for getProperties().  The classes are CLDC's own. */
static nj_ref m3g_box(nj_vm *vm, const char *cls, nj_s4 v, int is_bool)
{
    nj_ref o;
    nj_value a[1];
    nj_value r;

    o = nj_object_new(vm, cls);
    if (!o) {
        return NULL;
    }
    a[0].i = v;
    if (nj_call_special(vm, o, cls, "<init>", is_bool ? "(Z)V" : "(I)V",
                        a, &r) != NJ_OK) {
        return NULL;
    }
    return o;
}
/*
 * getProperties() answers what this implementation supports.  The values
 * are the ones the rest of this file implies: no antialiasing, no dither,
 * no mipmapping, no local camera lighting, and a rasteriser that does not
 * exist yet - so the support flags that would promise a picture are false
 * rather than optimistic.
 */
NJFN(m3g_g3d_getProperties)
{
    static const struct { const char *key; nj_s4 v; int is_bool; } props[] = {
        { "supportAntialiasing",           0, 1 },
        { "supportTrueColor",              0, 1 },
        { "supportDithering",              0, 1 },
        { "supportMipmapping",             0, 1 },
        { "supportPerspectiveCorrection",  1, 1 },
        { "supportLocalCameraLighting",    0, 1 },
        { "numTextureUnits",               1, 0 },
        { "maxLights",                     8, 0 },
        { "maxViewportWidth",           4096, 0 },
        { "maxViewportHeight",          4096, 0 },
        { "maxViewportDimension",       4096, 0 },
        { "maxTextureDimension",        1024, 0 },
        { "maxSpriteCropDimension",     4096, 0 },
        { "maxTransformsPerVertex",        3, 0 }
    };
    nj_ref ht;
    nj_u4 i;

    ht = nj_object_new(vm, "java/util/Hashtable");
    if (!ht) {
        return nj_throw_oom(vm);
    }
    if (nj_call_special(vm, ht, "java/util/Hashtable", "<init>", "()V",
                        NULL, NULL) != NJ_OK) {
        nj_clear_exception(vm);
        ret->r = NULL;
        return NJ_OK;
    }
    for (i = 0; i < (nj_u4)(sizeof(props) / sizeof(props[0])); i++) {
        nj_ref key = nj_string_new(vm, props[i].key);
        nj_ref val = m3g_box(vm, props[i].is_bool ? "java/lang/Boolean"
                                                  : "java/lang/Integer",
                             props[i].v, props[i].is_bool);
        nj_value a[2];
        nj_value r;

        if (!key || !val) {
            nj_clear_exception(vm);
            continue;
        }
        a[0].r = key;
        a[1].r = val;
        if (nj_call(vm, ht, "java/util/Hashtable", "put",
                    "(Ljava/lang/Object;Ljava/lang/Object;)"
                    "Ljava/lang/Object;", a, &r) != NJ_OK) {
            nj_clear_exception(vm);
        }
    }
    ret->r = ht;
    return NJ_OK;
}

/* ---- Group, Image2D, Transform.transform --------------------------- */

/*
 * A Group is born empty: the child Vector is created by whichever call
 * needs it (addChild, or the loader when a file names children), so the
 * constructor has nothing to store.
 */
NJFN(m3g_group_init)
{
    return NJ_OK;
}

/* Image2D(int format, int width, int height, byte[] image). */
NJFN(m3g_img2d_init_pixels)
{
    nj_ref self = NJ_THIS(args);
    nj_s4 fmt = NJ_ARG_INT(args, 0);
    nj_s4 w = NJ_ARG_INT(args, 1);
    nj_s4 h = NJ_ARG_INT(args, 2);
    nj_ref px = NJ_ARG_REF(args, 3);

    if (fmt < 96 || fmt > 100) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image format");
    }
    /*
     * The image's dimensions and its pixel array have to agree: the texture
     * sampler trusts w*h*bpp bytes to be present, so a short array is a heap
     * overrun the first time the image is drawn as a texture.  Reject it at
     * the constructor, where the specification puts the exception.  The
     * product is taken in 64 bits so large dimensions cannot wrap into a
     * small "required" length.
     */
    if (w <= 0 || h <= 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image size");
    }
    if (!px) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "Image pixel array cannot be null.");
    }
    if ((nj_u8)(nj_u4)w * (nj_u8)(nj_u4)h *
            (nj_u8)m3g_image_bpp((nj_u4)fmt) > (nj_u8)nj_array_length(px)) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "image byte array too small");
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_fmt", "I"),
            fmt);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"), w);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"), h);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B"), px);
    m3g_image_dirty(vm, self);
    return NJ_OK;
}
/*
 * Expand a paletted Image2D into the RGBA bytes the sampler reads.
 *
 * JSR 184's five-argument shape is one palette index per pixel plus the
 * colour table those indices select from.  This runtime kept both arrays and
 * never read the table, so the rasteriser sampled the indices as if they were
 * R,G,B,A bytes.  Minecraft PE's cloud layer is built that way
 * (new Pix(clouds.png).image2D()) and its clouds therefore came out as a
 * field of near-black flecks instead of white blocks, while the terrain atlas
 * - which takes the (format, Object) path - was unaffected.
 *
 * The container loader has always expanded a paletted image (see
 * m3g_image_texel), so do the same thing here.  RGBA is the one layout every
 * reader understands: the texture sampler, mip generation, Background and
 * Sprite3D all accept format 99 or 100 and nothing else, and an index array
 * is not a format any of them can sample.  Paletted images are immutable, so
 * expanding once here costs nothing later.
 */
static nj_status m3g_img2d_from_palette(nj_vm *vm, nj_ref self, nj_ref idx,
                                       nj_ref pal)
{
    nj_s4 fmt = (nj_s4)((nj_u4)nj_iget(vm, self, m3g_fof(vm, NJ_C_IMAGE2D,
                                                        "_nj_fmt", "I")) &
                        M3G_IMAGE_FORMAT_MASK);
    nj_s4 w = nj_iget(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"));
    nj_s4 h = nj_iget(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"));
    nj_u4 bpp = m3g_image_bpp((nj_u4)fmt);
    nj_u4 pal_len, entries, n;
    const nj_u1 *ip;
    const nj_u1 *pp;
    nj_u1 *op;
    nj_u4 mark;
    nj_ref out;

    if (w <= 0 || h <= 0) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image size");
    }
    /* Both dimensions arrive from Java and are multiplied, so bound the
     * product in 64 bits before it can wrap into a small allocation. */
    if ((nj_u8)(nj_u4)w * (nj_u8)(nj_u4)h > (nj_u8)4096u * 4096u) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "image too large");
    }
    n = (nj_u4)w * (nj_u4)h;
    if (!idx) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "Image pixel array cannot be null.");
    }
    if (!pal) {
        return nj_throw(vm, "java/lang/NullPointerException",
                        "Image Palette array cannot be null.");
    }
    if (nj_array_length(idx) < n) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "image byte array too small");
    }
    pal_len = nj_array_length(pal);
    if (pal_len < bpp || (pal_len % bpp) != 0u) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "illegal palette length");
    }
    entries = pal_len / bpp;
    ip = (const nj_u1 *)nj_array_data(idx);
    pp = (const nj_u1 *)nj_array_data(pal);
    if (!ip || !pp) {
        return nj_throw(vm, "java/lang/IllegalArgumentException",
                        "image storage");
    }
    mark = nj_root_mark(vm);
    out = nj_root(vm, nj_array_new(vm, "B", n * 4u));
    if (!out) {
        nj_root_release(vm, mark);
        return nj_throw_oom(vm);
    }
    op = (nj_u1 *)nj_array_data(out);
    if (!op) {
        nj_root_release(vm, mark);
        return nj_throw_oom(vm);
    }
    m3g_expand_palette(ip, n, pp, bpp, entries, (nj_u4)fmt, op);
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_fmt", "I"), 100);
    nj_rput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_pixels", "[B"), out);
    nj_root_release(vm, mark);
    return NJ_OK;
}

/*
 * Image2D(int format, int width, int height, byte[] image, byte[] palette).
 * The palette form is a real JSR 184 shape - the file format carries one, and
 * titles use it from Java too - and both arrays are kept, but the pixels are
 * stored expanded because that is what the sampler can read.
 */
NJFN(m3g_img2d_init_paletted)
{
    nj_ref self = NJ_THIS(args);

    if (NJ_ARG_INT(args, 0) < 96 || NJ_ARG_INT(args, 0) > 100) {
        return nj_throw(vm, "java/lang/IllegalArgumentException", "image format");
    }
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_fmt", "I"),
            NJ_ARG_INT(args, 0));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_w", "I"),
            NJ_ARG_INT(args, 1));
    nj_iput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_h", "I"),
            NJ_ARG_INT(args, 2));
    nj_rput(vm, self, m3g_fof(vm, NJ_C_IMAGE2D, "_nj_palette", "[B"),
            NJ_ARG_REF(args, 4));
    m3g_image_dirty(vm, self);
    return m3g_img2d_from_palette(vm, self, NJ_ARG_REF(args, 3),
                                  NJ_ARG_REF(args, 4));
}
/* Mutability is a constructor property, not whether an upload has occurred. */
NJFN(m3g_img2d_isMutable)
{
    nj_u4 flags = (nj_u4)nj_iget(vm, NJ_THIS(args),
                                 m3g_fof(vm, NJ_C_IMAGE2D, "_nj_fmt", "I"));
    ret->i = (flags & M3G_IMAGE_MUTABLE) != 0u;
    return NJ_OK;
}

/*
 * Transform.transform(VertexArray src, float[] dst, boolean w): each
 * vertex of the array through this matrix.  Three floats per vertex, or
 * four when the caller asks for the W it was computed with.
 */
NJFN(m3g_xf_transform_array)
{
    float *m = mat_of(vm, NJ_THIS(args), NJ_C_XFORM, "_nj_m");
    nj_ref va = NJ_ARG_REF(args, 0);
    nj_ref out = NJ_ARG_REF(args, 1);
    nj_s4 with_w = NJ_ARG_INT(args, 2);
    nj_ref data;
    nj_s4 nverts, comp, per, i;

    if (!m || !va || !out) {
        return NJ_OK;
    }
    data = nj_rget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_data", "[S"));
    nverts = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_numVerts", "I"));
    /*
     * Components PER VERTEX, not the component size: this read _nj_compSize
     * (which is 2 for every collected title's vertex arrays, the size of a
     * short component) and so transformed two components per vertex and
     * stopped, leaving the rest of the output at zero.
     */
    comp = nj_iget(vm, va, m3g_fof(vm, NJ_C_VARR, "_nj_numComp", "I"));
    per = with_w ? 4 : 3;
    for (i = 0; i < nverts; i++) {
        float v[4];
        nj_s4 c;

        v[0] = v[1] = v[2] = 0.0f;
        v[3] = 1.0f;
        for (c = 0; c < 4 && c < comp; c++) {
            if (data && i * comp + c < (nj_s4)data->length) {
                v[c] = (float)((const nj_s2 *)data->u.bytes)[i * comp + c];
            }
        }
        for (c = 0; c < per; c++) {
            nj_s4 o = i * per + c;

            if (o >= (nj_s4)out->length) {
                break;
            }
            if (c == 3) {
                ((float *)out->u.bytes)[o] = m[12] * v[0] + m[13] * v[1]
                                           + m[14] * v[2] + m[15] * v[3];
            } else {
                ((float *)out->u.bytes)[o] = m[c * 4 + 0] * v[0]
                                           + m[c * 4 + 1] * v[1]
                                           + m[c * 4 + 2] * v[2]
                                           + m[c * 4 + 3] * v[3];
            }
        }
    }
    return NJ_OK;
}

/* ---- Group, Image2D and Transform natives listed above ------------- */
/* (registration rows live in the table below)                          */

/*
 * Group.pick(): "the ray hit nothing" is 0, and nothing here can hit
 * anything yet.  The two overloads differ in the far plane they take - a
 * distance or a Camera - and both answer the same way.
 */
NJFN(m3g_group_pick_vec)
{
    ret->i = 0;
    return NJ_OK;
}
NJFN(m3g_group_pick_cam)
{
    ret->i = 0;
    return NJ_OK;
}

const nj_builtin_class nj_lib_m3g_classes[] = {
    { NJ_C_O3D, "java/lang/Object", NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT,
      o3d_fields, M3G_N(o3d_fields), o3d_methods, M3G_N(o3d_methods) },
    { NJ_C_XFORM, "java/lang/Object", NJ_ACC_PUBLIC,
      xform_fields, M3G_N(xform_fields), transform_methods, M3G_N(transform_methods) },
    { NJ_C_XABLE, NJ_C_O3D, NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT,
      xable_fields, M3G_N(xable_fields), xable_methods, M3G_N(xable_methods) },
    { NJ_C_NODE, NJ_C_XABLE, NJ_ACC_PUBLIC | NJ_ACC_ABSTRACT,
      node_fields, M3G_N(node_fields), node_methods, M3G_N(node_methods) },
    { NJ_C_GROUP, NJ_C_NODE, NJ_ACC_PUBLIC,
      group_fields, M3G_N(group_fields), group_methods, M3G_N(group_methods) },
    { NJ_C_WORLD, NJ_C_GROUP, NJ_ACC_PUBLIC,
      world_fields, M3G_N(world_fields), world_methods, M3G_N(world_methods) },
    { NJ_C_CAMERA, NJ_C_NODE, NJ_ACC_PUBLIC,
      camera_fields, M3G_N(camera_fields), camera_methods, M3G_N(camera_methods) },
    { NJ_C_BG, NJ_C_O3D, NJ_ACC_PUBLIC,
      bg_fields, M3G_N(bg_fields), bg_methods, M3G_N(bg_methods) },
    { NJ_C_G3D, "java/lang/Object", NJ_ACC_PUBLIC,
      g3d_fields, M3G_N(g3d_fields), g3d_methods, M3G_N(g3d_methods) },
    { NJ_C_LOADER, "java/lang/Object", NJ_ACC_PUBLIC,
      NULL, 0u, loader_methods, M3G_N(loader_methods) },
    { NJ_C_MAT, NJ_C_O3D, NJ_ACC_PUBLIC,
      mat_fields, M3G_N(mat_fields), mat_methods, M3G_N(mat_methods) },
    { NJ_C_LIGHT, NJ_C_NODE, NJ_ACC_PUBLIC,
      light_fields, M3G_N(light_fields), light_methods, M3G_N(light_methods) },
    { NJ_C_VBUF, NJ_C_O3D, NJ_ACC_PUBLIC,
      vbuf_fields, M3G_N(vbuf_fields), vbuf_methods, M3G_N(vbuf_methods) },
    { NJ_C_IBUF, NJ_C_O3D, NJ_ACC_PUBLIC,
      ibuf_fields, M3G_N(ibuf_fields), ibuf_methods, M3G_N(ibuf_methods) },
    { NJ_C_APPEAR, NJ_C_O3D, NJ_ACC_PUBLIC,
      appear_fields, M3G_N(appear_fields), appear_methods, M3G_N(appear_methods) },
    { NJ_C_POLY, NJ_C_O3D, NJ_ACC_PUBLIC,
      poly_fields, M3G_N(poly_fields), poly_methods, M3G_N(poly_methods) },
    { NJ_C_COMP, NJ_C_O3D, NJ_ACC_PUBLIC,
      comp_fields, M3G_N(comp_fields), comp_methods, M3G_N(comp_methods) },
    { NJ_C_TEX2D, NJ_C_XABLE, NJ_ACC_PUBLIC,
      tex2d_fields, M3G_N(tex2d_fields), tex2d_methods, M3G_N(tex2d_methods) },
    { NJ_C_MESH, NJ_C_NODE, NJ_ACC_PUBLIC,
      mesh_fields, M3G_N(mesh_fields), mesh_methods, M3G_N(mesh_methods) },
    /* Morphing and skinned meshes are Meshes; the file format gives them
       their own types, and the loader maps those types to these names. */
    { NJ_C_MORPH, NJ_C_MESH, NJ_ACC_PUBLIC,
      morph_fields, M3G_N(morph_fields), morph_methods, M3G_N(morph_methods) },
    { NJ_C_SKIN, NJ_C_MESH, NJ_ACC_PUBLIC,
      skin_fields, M3G_N(skin_fields), skin_methods, M3G_N(skin_methods) },
    /* JSR 184 has AnimationTrack extend Object3D.  It was registered against
       java/lang/Object here once, which made inherited Object3D natives
       (duplicate()/animate()/setUserID()...) unreachable on a track.  The old
       shape could also appear in saved states; nj_save.c migrates those when
       the arena holds no instance of the class (see nj_vm_load). */
    { NJ_C_ATRACK, NJ_C_O3D, NJ_ACC_PUBLIC,
      atrack_fields, M3G_N(atrack_fields), atrack_methods, M3G_N(atrack_methods) },

    /*
     * The rest of the package exists so that a title which only names these
     * classes - as a field type, a cast, or an instanceof - loads.  None of
     * the collected titles calls a method on any of them, so none is
     * declared here: a method that is not declared is a NoSuchMethodError
     * the moment a title does call it, which is a clearer signal than an
     * empty implementation that silently returns nothing.
     */
    { NJ_C_SPRITE3D, NJ_C_NODE,     NJ_ACC_PUBLIC,
      sprite_fields, M3G_N(sprite_fields), sprite_methods, M3G_N(sprite_methods) },
    /* The file format calls type 18 "Sprite"; the titles call the class
       Sprite3D.  Both names exist so neither the loader nor a MIDlet
       trips over the other one. */
    { NJ_C_M3G_SPRITE, NJ_C_NODE,     NJ_ACC_PUBLIC,
      sprite_fields, M3G_N(sprite_fields), sprite_methods, M3G_N(sprite_methods) },
    { NJ_C_FOG, NJ_C_O3D, NJ_ACC_PUBLIC,
      fog_fields, M3G_N(fog_fields), fog_methods, M3G_N(fog_methods) },
    { NJ_C_RAY, NJ_C_O3D, NJ_ACC_PUBLIC,
      ray_fields, M3G_N(ray_fields), ray_methods, M3G_N(ray_methods) },
    { NJ_C_ACTL, NJ_C_O3D, NJ_ACC_PUBLIC,
      actl_fields, M3G_N(actl_fields), actl_methods, M3G_N(actl_methods) },
    { NJ_C_KFS, NJ_C_O3D, NJ_ACC_PUBLIC,
      kfs_fields, M3G_N(kfs_fields), kfs_methods, M3G_N(kfs_methods) },
    { NJ_C_VARR,     NJ_C_O3D,      NJ_ACC_PUBLIC,
      varr_fields, M3G_N(varr_fields), varr_methods, M3G_N(varr_methods) },
    { NJ_C_TSA,      NJ_C_IBUF,     NJ_ACC_PUBLIC,
      tsa_fields, M3G_N(tsa_fields), tsa_methods, M3G_N(tsa_methods) },
    { NJ_C_IMAGE2D, NJ_C_O3D, NJ_ACC_PUBLIC,
      img2d_fields, M3G_N(img2d_fields), img2d_methods, M3G_N(img2d_methods) },
    { NULL, NULL, 0u, NULL, 0u, NULL, 0u }
};
const int nj_lib_m3g_class_count =
    (int)(sizeof(nj_lib_m3g_classes) / sizeof(nj_lib_m3g_classes[0])) - 1;

const nj_native_entry nj_lib_m3g_table[] = {
    { NJ_C_O3D, "setUserID", "(" "I)V", m3g_userID_set },
    { NJ_C_TSA, "<init>",          "(" "[I[I)V", m3g_tsa_init_lengths },
    { NJ_C_TSA, "<init>",          "(" "I[I)V",  m3g_tsa_init_first },
    { NJ_C_TSA, "getStripCount",   "()I",        m3g_tsa_getStripCount },
    { NJ_C_TSA, "getIndexCount",   "()I",        m3g_tsa_getIndexCount },
    { NJ_C_TSA, "getStripLengths", "(" "[I)V",   m3g_tsa_getStripLengths },
    { NJ_C_O3D, "getUserID", "()I",     m3g_userID_get },
    { NJ_C_O3D, "animate",   "(I)I",    m3g_animate },
    { NJ_C_O3D, "addAnimationTrack",
      "(L" NJ_C_ATRACK ";)V", m3g_track_add },
    { NJ_C_O3D, "getAnimationTrackCount", "()I", m3g_track_count },
    { NJ_C_O3D, "getAnimationTrack",
      "(I)L" NJ_C_ATRACK ";", m3g_track_get },
    { NJ_C_O3D, "duplicate", "()L" NJ_C_O3D ";", m3g_duplicate },
    { NJ_C_O3D, "find",      "(I)L" NJ_C_O3D ";", m3g_find },
    { NJ_C_XFORM, "<init>",        "()V",                 m3g_xf_init },
    { NJ_C_XFORM, "setIdentity",   "()V",                 m3g_xf_setIdentity },
    { NJ_C_XFORM, "set",           "(L" NJ_C_XFORM ";)V", m3g_xf_set_xf },
    { NJ_C_XFORM, "set",           "([F)V",               m3g_xf_set_arr },
    { NJ_C_XFORM, "postMultiply",  "(L" NJ_C_XFORM ";)V", m3g_xf_postMultiply },
    { NJ_C_XFORM, "postTranslate", "(FFF)V",              m3g_xf_postTranslate },
    { NJ_C_XFORM, "postScale",     "(FFF)V",              m3g_xf_postScale },
    { NJ_C_XFORM, "postRotate",    "(FFFF)V",             m3g_xf_postRotate },
    { NJ_C_XFORM, "invert",        "()V",                 m3g_xf_invert },
    { NJ_C_XFORM, "get",           "([F)V",               m3g_xf_get },
    { NJ_C_XFORM, "transform",     "([F)V",               m3g_xf_transform },
    { NJ_C_XABLE, "setTransform",   "(L" NJ_C_XFORM ";)V", m3g_xable_setTransform },
    { NJ_C_XABLE, "getTransform",   "(L" NJ_C_XFORM ";)V", m3g_xable_getTransform },
    { NJ_C_XABLE, "getMatrix",      "([F)V",               m3g_xable_getMatrix },
    { NJ_C_XABLE, "setScale",       "(FFF)V",              m3g_xable_setScale },
    { NJ_C_XABLE, "getScale",       "([F)V",               m3g_xable_getScale },
    { NJ_C_XABLE, "setOrientation", "(FFFF)V",             m3g_xable_setOrientation },
    { NJ_C_XABLE, "getOrientation", "([F)V",               m3g_xable_getOrientation },
    { NJ_C_XABLE, "setTranslation", "(FFF)V",              m3g_xable_setTranslation },
    { NJ_C_XABLE, "getTranslation", "([F)V",               m3g_xable_getTranslation },
    { NJ_C_XABLE, "translate",      "(FFF)V",              m3g_xable_translate },
    { NJ_C_XABLE, "scale",          "(FFF)V",              m3g_xable_scale },
    { NJ_C_XABLE, "postRotate",     "(FFFF)V",             m3g_xable_postRotate },
    { NJ_C_XABLE, "getCompositeTransform",
      "(L" NJ_C_XFORM ";)V", m3g_xable_getCompositeTransform },
    { NJ_C_XFORM, "transpose",      "()V",                 m3g_xf_transpose },
    { NJ_C_NODE, "setScope",        "(I)V",                m3g_node_scope_set },
    { NJ_C_NODE, "getScope",        "()I",                 m3g_node_scope_get },
    { NJ_C_NODE, "setPickingEnable","(Z)V",                m3g_node_pick_set },
    { NJ_C_NODE, "isPickingEnabled","()Z",                 m3g_node_pick_get },
    { NJ_C_NODE, "setAlignment",
      "(L" NJ_C_NODE ";IL" NJ_C_NODE ";I)V", m3g_node_align_set },
    { NJ_C_NODE, "setRenderingEnable", "(Z)V",              m3g_render_set },
    { NJ_C_NODE, "isRenderingEnabled", "()Z",               m3g_render_get },
    { NJ_C_NODE, "setAlphaFactor",     "(F)V",              m3g_alpha_set },
    { NJ_C_NODE, "getParent",          "()L" NJ_C_NODE ";", m3g_parent_get },
    { NJ_C_NODE, "getRootNode",        "()L" NJ_C_NODE ";", m3g_node_getRootNode },
    { NJ_C_NODE, "getTransformTo",
      "(L" NJ_C_NODE ";L" NJ_C_XFORM ";)Z", m3g_getTransformTo },
    { NJ_C_GROUP, "addChild",      "(L" NJ_C_NODE ";)V",   m3g_addChild },
    { NJ_C_GROUP, "removeChild",   "(L" NJ_C_NODE ";)V",   m3g_removeChild },
    { NJ_C_GROUP, "getChild",      "(I)L" NJ_C_NODE ";",   m3g_getChild },
    { NJ_C_GROUP, "getChildCount", "()I",                  m3g_getChildCount },
    { NJ_C_WORLD, "setActiveCamera", "(L" NJ_C_CAMERA ";)V", m3g_setActiveCamera },
    { NJ_C_WORLD, "setBackground",   "(L" NJ_C_BG ";)V",     m3g_setBackground },
    { NJ_C_BG, "setImage",           "(L" NJ_C_IMAGE2D ";)V", m3g_bg_setImage },
    { NJ_C_BG, "getImage",           "()L" NJ_C_IMAGE2D ";",  m3g_bg_getImage },
    { NJ_C_BG, "setImageMode",       "(II)V",                 m3g_bg_setImageMode },
    { NJ_C_BG, "getImageMode",       "()I",                   m3g_bg_getImageMode },
    { NJ_C_BG, "setCrop",            "(IIII)V",               m3g_bg_setCrop },
    { NJ_C_BG, "getCropX",           "()I",                   m3g_bg_getCropX },
    { NJ_C_BG, "getCropY",           "()I",                   m3g_bg_getCropY },
    { NJ_C_BG, "getCropWidth",       "()I",                   m3g_bg_getCropW },
    { NJ_C_BG, "getCropHeight",      "()I",                   m3g_bg_getCropH },
    { NJ_C_WORLD, "getActiveCamera", "()L" NJ_C_CAMERA ";",  m3g_getActiveCamera },
    { NJ_C_WORLD, "getBackground",   "()L" NJ_C_BG ";",      m3g_getBackground },
    { NJ_C_CAMERA, "setPerspective", "(FFFF)V",              m3g_setPerspective },
    { NJ_C_CAMERA, "setParallel",    "(FFFF)V",              m3g_setParallel },
    { NJ_C_CAMERA, "getProjection",  "(L" NJ_C_XFORM ";)I",  m3g_getProjection },
    { NJ_C_CAMERA, "setGeneric",     "(L" NJ_C_XFORM ";)V",  m3g_cam_setGeneric },
    { NJ_C_BG, "setColor",            "(I)V", m3g_bg_setColor },
    { NJ_C_BG, "setColorClearEnable", "(Z)V", m3g_bg_setColorClear },
    { NJ_C_BG, "isColorClearEnabled", "()Z",  m3g_bg_isColorClear },
    { NJ_C_BG, "setDepthClearEnable", "(Z)V", m3g_bg_setDepthClear },
    { NJ_C_BG, "isDepthClearEnabled", "()Z",  m3g_bg_isDepthClear },
    { NJ_C_G3D, "<init>",        "()V",                    m3g_g3d_init },
    { NJ_C_G3D, "getInstance",   "()L" NJ_C_G3D ";",       m3g_getInstance },
    { NJ_C_G3D, "bindTarget",    "(Ljava/lang/Object;)V",  m3g_bindTarget },
    { NJ_C_G3D, "bindTarget",    "(Ljava/lang/Object;ZI)V", m3g_bindTarget3 },
    { NJ_C_G3D, "releaseTarget", "()V",                    m3g_releaseTarget },
    { NJ_C_G3D, "setViewport",   "(IIII)V",                m3g_setViewport },
    { NJ_C_G3D, "setCamera",
      "(L" NJ_C_CAMERA ";L" NJ_C_XFORM ";)V", m3g_setCamera },
    { NJ_C_G3D, "clear",         "(L" NJ_C_BG ";)V",       m3g_clear },
    { NJ_C_G3D, "render",        "(L" NJ_C_WORLD ";)V",    m3g_render },
    { NJ_C_G3D, "render",
      "(L" NJ_C_NODE ";L" NJ_C_XFORM ";)V", m3g_render_node },
    { NJ_C_G3D, "resetLights",   "()V",                    m3g_g3d_resetLights },
    { NJ_C_G3D, "addLight",      "(L" NJ_C_LIGHT ";L" NJ_C_XFORM ";)I", m3g_g3d_addLight },
    { NJ_C_LOADER, "load", "(Ljava/lang/String;)[L" NJ_C_O3D ";", m3g_load },
    { NJ_C_LOADER, "load", "([BI)[L" NJ_C_O3D ";", m3g_load_bytes },
    { NJ_C_APPEAR, "setMaterial",        "(L" NJ_C_MAT ";)" "V", m3g_app_setMaterial },
    { NJ_C_APPEAR, "setPolygonMode",     "(L" NJ_C_POLY ";)V",   m3g_app_setPolygonMode },
    { NJ_C_APPEAR, "getPolygonMode",     "()L" NJ_C_POLY ";",    m3g_app_getPolygonMode },
    { NJ_C_APPEAR, "setCompositingMode", "(L" NJ_C_COMP ";)V",   m3g_app_setCompositingMode },
    { NJ_C_APPEAR, "getCompositingMode", "()L" NJ_C_COMP ";",    m3g_app_getCompositingMode },
    { NJ_C_APPEAR, "setTexture",         "(IL" NJ_C_TEX2D ";)V", m3g_app_setTexture },
    { NJ_C_APPEAR, "getTexture",         "(I)L" NJ_C_TEX2D ";",  m3g_app_getTexture },
    { NJ_C_APPEAR, "setLayer",           "(I)V",                 m3g_app_setLayer },
    { NJ_C_POLY, "setCulling",                    "(I)V", m3g_poly_setCulling },
    { NJ_C_POLY, "setShading",                    "(I)V", m3g_poly_setShading },
    { NJ_C_POLY, "getShading",                    "()I",  m3g_poly_getShading },
    { NJ_C_POLY, "setTwoSidedLightingEnable",     "(Z)V", m3g_poly_setTwoSided },
    { NJ_C_POLY, "isTwoSidedLightingEnabled",     "()Z",  m3g_poly_getTwoSided },
    { NJ_C_POLY, "getCulling",                    "()I",  m3g_poly_getCulling },
    { NJ_C_POLY, "setWinding",                    "(I)V", m3g_poly_setWinding },
    { NJ_C_POLY, "setPerspectiveCorrectionEnable", "(Z)V", m3g_poly_setPersp },
    { NJ_C_COMP, "setBlending",         "(I)V", m3g_comp_setBlending },
    { NJ_C_COMP, "getBlending",         "()I",  m3g_comp_getBlending },
    { NJ_C_COMP, "setAlphaThreshold",   "(F)V", m3g_comp_setAlphaThreshold },
    { NJ_C_COMP, "setDepthTestEnable",  "(Z)V", m3g_comp_setDepthTest },
    { NJ_C_COMP, "setDepthWriteEnable", "(Z)V", m3g_comp_setDepthWrite },
    { NJ_C_TEX2D, "<init>",      "(L" NJ_C_IMAGE2D ";)V", m3g_tex2d_init },
    { NJ_C_VBUF, "setDefaultColor",   "(I)V", m3g_vbuf_setDefaultColor },
    { NJ_C_VBUF, "getDefaultColor",   "()I",  m3g_vbuf_getDefaultColor },
    { NJ_C_VBUF, "setPositions",      "(L" NJ_C_VARR ";F[F)V", m3g_vbuf_setPositions },
    { NJ_C_VBUF, "setColors",         "(L" NJ_C_VARR ";)V",    m3g_vbuf_setColors },
    { NJ_C_VBUF, "setTexCoords",      "(IL" NJ_C_VARR ";I)V",  m3g_vbuf_setTexCoords },
    { NJ_C_VBUF, "setTexCoords",      "(IL" NJ_C_VARR ";F[F)V", m3g_vbuf_setTexCoords_ff },
    { NJ_C_VARR, "<init>",            "(III)V", m3g_varr_init },
    { NJ_C_VARR, "set",               "(II[S)V", m3g_varr_set_short },
    { NJ_C_VARR, "getVertexCount",    "()I",    m3g_varr_getVertexCount },
    { NJ_C_VARR, "getComponentCount", "()I",    m3g_varr_getComponentCount },
    { NJ_C_VARR, "getComponentSize",  "()I",    m3g_varr_getComponentSize },
    { NJ_C_TEX2D, "setImage",    "(L" NJ_C_IMAGE2D ";)V", m3g_tex_setImage },
    { NJ_C_TEX2D, "setFiltering", "(II)V", m3g_tex_setFiltering },
    { NJ_C_TEX2D, "getFiltering", "()I",   m3g_tex_getFiltering },
    { NJ_C_TEX2D, "getImage",     "()L" NJ_C_IMAGE2D ";", m3g_tex_getImage },
    { NJ_C_TEX2D, "setBlending", "(I)V",  m3g_tex_setBlending },
    { NJ_C_TEX2D, "setWrapping", "(II)V", m3g_tex_setWrapping },
    { NJ_C_SPRITE3D, "<init>", "(ZL" NJ_C_IMAGE2D ";L" NJ_C_APPEAR ";)V",
      m3g_sprite_init },
    { NJ_C_SPRITE3D, "setImage",      "(L" NJ_C_IMAGE2D ";)V", m3g_sprite_setImage },
    { NJ_C_SPRITE3D, "setAppearance", "(L" NJ_C_APPEAR ";)V",  m3g_sprite_setAppearance },
    { NJ_C_MESH, "getVertexBuffer", "()L" NJ_C_VBUF ";",  m3g_mesh_getVertexBuffer },
    { NJ_C_MESH, "setVertexBuffer", "(L" NJ_C_VBUF ";)V", m3g_mesh_setVertexBuffer },
    { NJ_C_MESH, "getIndexBuffer",  "(I)L" NJ_C_IBUF ";", m3g_mesh_getIndexBuffer },
    { NJ_C_MESH, "getSubmeshCount", "()I",                m3g_mesh_getSubmeshCount },
    { NJ_C_MESH, "setAppearance",   "(IL" NJ_C_APPEAR ";)V", m3g_mesh_setAppearance },
    { NJ_C_MESH, "getAppearance",   "(I)L" NJ_C_APPEAR ";",  m3g_mesh_getAppearance },
    { NJ_C_IMAGE2D, "<init>", "(III)V",  m3g_img2d_init3 },
    { NJ_C_IMAGE2D, "<init>", "(II[B)V", m3g_img2d_init_bytes },
    { NJ_C_IMAGE2D, "<init>", "(ILjava/lang/Object;)V", m3g_img2d_init_obj },
    { NJ_C_IMAGE2D, "set", "(IIII[B)V", m3g_img2d_set },
    { NJ_C_IMAGE2D, "getFormat", "()I", m3g_img2d_getFormat },
    { NJ_C_IMAGE2D, "getWidth",  "()I", m3g_img2d_getWidth },
    { NJ_C_IMAGE2D, "getHeight", "()I", m3g_img2d_getHeight },
    { NJ_C_LIGHT, "<init>",           "()V",    m3g_light_init },
    { NJ_C_LIGHT, "setMode",          "(I)V",   m3g_light_setMode },
    { NJ_C_LIGHT, "getMode",          "()I",    m3g_light_getMode },
    { NJ_C_LIGHT, "setColor",         "(I)V",   m3g_light_setColor },
    { NJ_C_LIGHT, "getColor",         "()I",    m3g_light_getColor },
    { NJ_C_LIGHT, "setIntensity",     "(F)V",   m3g_light_setIntensity },
    { NJ_C_LIGHT, "getIntensity",     "()F",    m3g_light_getIntensity },
    { NJ_C_LIGHT, "setSpotAngle",     "(F)V",   m3g_light_setSpotAngle },
    { NJ_C_LIGHT, "getSpotAngle",     "()F",    m3g_light_getSpotAngle },
    { NJ_C_LIGHT, "setSpotExponent",  "(F)V",   m3g_light_setSpotExponent },
    { NJ_C_LIGHT, "getSpotExponent",  "()F",    m3g_light_getSpotExponent },
    { NJ_C_LIGHT, "setAttenuation",   "(FFF)V", m3g_light_setAttenuation },
    { NJ_C_LIGHT, "getAttenuation",   "([F)V",  m3g_light_getAttenuation },
    { NJ_C_MAT, "<init>", "()V", m3g_mat_init },
    { NJ_C_MAT, "setColor", "(II)V", m3g_mat_setColor },
    { NJ_C_MAT, "getColor", "(I)I", m3g_mat_getColor },
    { NJ_C_MAT, "setShininess", "(F)V", m3g_mat_setShininess },
    { NJ_C_MAT, "getShininess", "()F", m3g_mat_getShininess },
    { NJ_C_MAT, "setVertexColorTrackingEnable", "(Z)V", m3g_mat_setTrackColor },
    { NJ_C_MAT, "isVertexColorTrackingEnabled", "()Z", m3g_mat_isTrackColor },
    { NJ_C_FOG, "<init>", "()V", m3g_fog_init },
    { NJ_C_FOG, "setMode", "(I)V", m3g_fog_setMode },
    { NJ_C_FOG, "getMode", "()I", m3g_fog_getMode },
    { NJ_C_FOG, "setColor", "(I)V", m3g_fog_setColor },
    { NJ_C_FOG, "getColor", "()I", m3g_fog_getColor },
    { NJ_C_FOG, "setDensity", "(F)V", m3g_fog_setDensity },
    { NJ_C_FOG, "getDensity", "()F", m3g_fog_getDensity },
    { NJ_C_FOG, "setLinear", "(FF)V", m3g_fog_setLinear },
    { NJ_C_FOG, "getNearDistance", "()F", m3g_fog_getNear },
    { NJ_C_FOG, "getFarDistance", "()F", m3g_fog_getFar },
    { NJ_C_IBUF, "getIndexCount", "()I", m3g_ibuf_getIndexCount },
    { NJ_C_IBUF, "getIndices", "([I)V", m3g_ibuf_getIndices },
    { NJ_C_KFS, "<init>", "(III)V", m3g_kfs_init },
    { NJ_C_KFS, "getComponentCount", "()I", m3g_kfs_getComponentCount },
    { NJ_C_KFS, "getKeyframeCount", "()I", m3g_kfs_getKeyframeCount },
    { NJ_C_KFS, "getInterpolationType", "()I", m3g_kfs_getInterpolationType },
    { NJ_C_KFS, "setKeyframe", "(II[F)V", m3g_kfs_setKeyframe },
    { NJ_C_KFS, "getKeyframe", "(I[F)I", m3g_kfs_getKeyframe },
    { NJ_C_KFS, "getSample", "(F[F)I", m3g_kfs_getSample },
    { NJ_C_KFS, "setValidRange", "(II)V", m3g_kfs_setValidRange },
    { NJ_C_KFS, "getValidRangeFirst", "()I", m3g_kfs_getValidRangeFirst },
    { NJ_C_KFS, "getValidRangeLast", "()I", m3g_kfs_getValidRangeLast },
    { NJ_C_KFS, "setDuration", "(I)V", m3g_kfs_setDuration },
    { NJ_C_KFS, "getDuration", "()I", m3g_kfs_getDuration },
    { NJ_C_KFS, "setRepeatMode", "(I)V", m3g_kfs_setRepeatMode },
    { NJ_C_KFS, "getRepeatMode", "()I", m3g_kfs_getRepeatMode },
    { NJ_C_ACTL, "<init>", "()V", m3g_actl_init },
    { NJ_C_ACTL, "setActiveInterval", "(II)V", m3g_actl_setActiveInterval },
    { NJ_C_ACTL, "getActiveIntervalStart", "()I", m3g_actl_getActiveIntervalStart },
    { NJ_C_ACTL, "getActiveIntervalEnd", "()I", m3g_actl_getActiveIntervalEnd },
    { NJ_C_ACTL, "setSpeed", "(FI)V", m3g_actl_setSpeed },
    { NJ_C_ACTL, "getSpeed", "()F", m3g_actl_getSpeed },
    { NJ_C_ACTL, "setPosition", "(FI)V", m3g_actl_setPosition },
    { NJ_C_ACTL, "getPosition", "(I)F", m3g_actl_getPosition },
    { NJ_C_ACTL, "getRefWorldTime", "()I", m3g_actl_getRefWorldTime },
    { NJ_C_ACTL, "setWeight", "(F)V", m3g_actl_setWeight },
    { NJ_C_ACTL, "getWeight", "()F", m3g_actl_getWeight },
    { NJ_C_ACTL, "isActive", "(I)Z", m3g_actl_isActive },
    { NJ_C_ACTL, "timeToActivation", "(I)I", m3g_actl_timeToActivation },
    { NJ_C_ACTL, "timeToDeactivation", "(I)I", m3g_actl_timeToDeactivation },
    { NJ_C_ATRACK, "<init>", "(L" NJ_C_KFS ";I)V", m3g_atrack_init },
    { NJ_C_ATRACK, "setController", "(L" NJ_C_ACTL ";)V", m3g_atrack_setController },
    { NJ_C_ATRACK, "getController", "()L" NJ_C_ACTL ";", m3g_atrack_getController },
    { NJ_C_ATRACK, "getKeyframeSequence", "()L" NJ_C_KFS ";", m3g_atrack_getSequence },
    { NJ_C_ATRACK, "getTargetProperty", "()I", m3g_atrack_getProperty },
    { NJ_C_RAY, "<init>", "()V", m3g_ray_init },
    { NJ_C_RAY, "getIntersected", "()L" NJ_C_NODE ";", m3g_ray_getIntersected },
    { NJ_C_RAY, "getRay", "([F)V", m3g_ray_getRay },
    { NJ_C_RAY, "getDistance", "()F", m3g_ray_getDistance },
    { NJ_C_RAY, "getSubmeshIndex", "()I", m3g_ray_getSubmeshIndex },
    { NJ_C_RAY, "getTextureS", "(I)F", m3g_ray_getTextureS },
    { NJ_C_RAY, "getTextureT", "(I)F", m3g_ray_getTextureT },
    { NJ_C_RAY, "getNormalX", "()F", m3g_ray_getNormalX },
    { NJ_C_RAY, "getNormalY", "()F", m3g_ray_getNormalY },
    { NJ_C_RAY, "getNormalZ", "()F", m3g_ray_getNormalZ },
    { NJ_C_MESH, "<init>", "(L" NJ_C_VBUF ";L" NJ_C_IBUF ";L" NJ_C_APPEAR ";)V", m3g_mesh_init },
    { NJ_C_MESH, "<init>", "(L" NJ_C_VBUF ";[L" NJ_C_IBUF ";[L" NJ_C_APPEAR ";)V", m3g_mesh_init_arrays },
    { NJ_C_MORPH, "<init>", "(L" NJ_C_VBUF ";[L" NJ_C_VBUF ";L" NJ_C_IBUF ";L" NJ_C_APPEAR ";)V", m3g_morph_init },
    { NJ_C_MORPH, "<init>", "(L" NJ_C_VBUF ";[L" NJ_C_VBUF ";[L" NJ_C_IBUF ";[L" NJ_C_APPEAR ";)V", m3g_morph_init_arrays },
    { NJ_C_MORPH, "getMorphTarget", "(I)L" NJ_C_VBUF ";", m3g_morph_getTarget },
    { NJ_C_MORPH, "getMorphTargetCount", "()I", m3g_morph_getTargetCount },
    { NJ_C_MORPH, "setWeights", "([F)V", m3g_morph_setWeights },
    { NJ_C_MORPH, "getWeights", "([F)V", m3g_morph_getWeights },
    { NJ_C_MORPH, "updateProperty", "(I[F)V", m3g_morph_updateProperty },
    { NJ_C_SKIN, "<init>", "(L" NJ_C_VBUF ";L" NJ_C_IBUF ";L" NJ_C_APPEAR ";L" NJ_C_GROUP ";)V", m3g_skin_init },
    { NJ_C_SKIN, "<init>", "(L" NJ_C_VBUF ";[L" NJ_C_IBUF ";[L" NJ_C_APPEAR ";L" NJ_C_GROUP ";)V", m3g_skin_init_arrays },
    { NJ_C_SKIN, "getSkeleton", "()L" NJ_C_GROUP ";", m3g_skin_getSkeleton },
    { NJ_C_SKIN, "addTransform", "(L" NJ_C_NODE ";III)V", m3g_skin_addTransform },
    { NJ_C_SKIN, "getBoneTransform", "(L" NJ_C_NODE ";L" NJ_C_XFORM ";)V", m3g_skin_getBoneTransform },
    { NJ_C_SKIN, "getBoneVertices", "(L" NJ_C_NODE ";[I[F)I", m3g_skin_getBoneVertices },
    { NJ_C_APPEAR, "<init>", "()V", m3g_appear_init },
    { NJ_C_APPEAR, "getLayer", "()I", m3g_appear_getLayer },
    { NJ_C_APPEAR, "setFog", "(Ljavax/microedition/m3g/Fog;)V", m3g_appear_setFog },
    { NJ_C_APPEAR, "getFog", "()Ljavax/microedition/m3g/Fog;", m3g_appear_getFog },
    { NJ_C_APPEAR, "getMaterial", "()Ljavax/microedition/m3g/Material;", m3g_appear_getMaterial },
    { NJ_C_BG, "<init>", "()V", m3g_bg_init },
    { NJ_C_BG, "getColor", "()I", m3g_bg_getColor },
    { NJ_C_BG, "getImageModeX", "()I", m3g_bg_getImageModeX },
    { NJ_C_BG, "getImageModeY", "()I", m3g_bg_getImageModeY },
    { NJ_C_CAMERA, "<init>", "()V", m3g_cam_init },
    { NJ_C_CAMERA, "getProjection", "([F)I", m3g_cam_getProjection_arr },
    { NJ_C_COMP, "<init>", "()V", m3g_comp_init },
    { NJ_C_COMP, "getAlphaThreshold", "()F", m3g_comp_getAlphaThreshold },
    { NJ_C_COMP, "setAlphaWriteEnable", "(Z)V", m3g_comp_setAlphaWrite },
    { NJ_C_COMP, "isAlphaWriteEnabled", "()Z", m3g_comp_isAlphaWrite },
    { NJ_C_COMP, "setColorWriteEnable", "(Z)V", m3g_comp_setColorWrite },
    { NJ_C_COMP, "isColorWriteEnabled", "()Z", m3g_comp_isColorWrite },
    { NJ_C_COMP, "isDepthWriteEnabled", "()Z", m3g_comp_isDepthWrite },
    { NJ_C_COMP, "isDepthTestEnabled", "()Z", m3g_comp_isDepthTest },
    { NJ_C_COMP, "setDepthOffset", "(FF)V", m3g_comp_setDepthOffset },
    { NJ_C_COMP, "getDepthOffsetFactor", "()F", m3g_comp_getDepthOffsetFactor },
    { NJ_C_COMP, "getDepthOffsetUnits", "()F", m3g_comp_getDepthOffsetUnits },
    { NJ_C_G3D, "getTarget", "()Ljava/lang/Object;", m3g_g3d_getTarget },
    { NJ_C_G3D, "getHints", "()I", m3g_g3d_getHints },
    { NJ_C_G3D, "isDepthBufferEnabled", "()Z", m3g_g3d_isDepthBuffer },
    { NJ_C_G3D, "getViewportX", "()I", m3g_g3d_getViewportX },
    { NJ_C_G3D, "getViewportY", "()I", m3g_g3d_getViewportY },
    { NJ_C_G3D, "getViewportWidth", "()I", m3g_g3d_getViewportW },
    { NJ_C_G3D, "getViewportHeight", "()I", m3g_g3d_getViewportH },
    { NJ_C_G3D, "setDepthRange", "(FF)V", m3g_g3d_setDepthRange },
    { NJ_C_G3D, "getDepthRangeNear", "()F", m3g_g3d_getDepthRangeNear },
    { NJ_C_G3D, "getDepthRangeFar", "()F", m3g_g3d_getDepthRangeFar },
    { NJ_C_G3D, "render", "(Ljavax/microedition/m3g/VertexBuffer;Ljavax/microedition/m3g/IndexBuffer;Ljavax/microedition/m3g/Appearance;Ljavax/microedition/m3g/Transform;I)V", m3g_g3d_render5 },
    { NJ_C_G3D, "render", "(Ljavax/microedition/m3g/VertexBuffer;Ljavax/microedition/m3g/IndexBuffer;Ljavax/microedition/m3g/Appearance;Ljavax/microedition/m3g/Transform;)V", m3g_g3d_render5 },
    { NJ_C_G3D, "getCamera", "(Ljavax/microedition/m3g/Transform;)Ljavax/microedition/m3g/Camera;", m3g_g3d_getCamera },
    { NJ_C_G3D, "setLight", "(ILjavax/microedition/m3g/Light;Ljavax/microedition/m3g/Transform;)V", m3g_g3d_setLight },
    { NJ_C_G3D, "getLightCount", "()I", m3g_g3d_getLightCount },
    { NJ_C_G3D, "getLight", "(ILjavax/microedition/m3g/Transform;)Ljavax/microedition/m3g/Light;", m3g_g3d_getLight },
    { NJ_C_G3D, "getProperties", "()Ljava/util/Hashtable;", m3g_g3d_getProperties },
    { NJ_C_GROUP, "<init>", "()V", m3g_group_init },
    { NJ_C_GROUP, "pick", "(IFFFFFFLjavax/microedition/m3g/RayIntersection;)Z", m3g_group_pick_vec },
    { NJ_C_GROUP, "pick", "(IFFLjavax/microedition/m3g/Camera;Ljavax/microedition/m3g/RayIntersection;)Z", m3g_group_pick_cam },
    { NJ_C_IMAGE2D, "<init>", "(III[B)V", m3g_img2d_init_pixels },
    { NJ_C_IMAGE2D, "<init>", "(III[B[B)V", m3g_img2d_init_paletted },
    { NJ_C_IMAGE2D, "isMutable", "()Z", m3g_img2d_isMutable },
    { NJ_C_LIGHT, "getConstantAttenuation", "()F", m3g_light_getConstantAtten },
    { NJ_C_LIGHT, "getLinearAttenuation", "()F", m3g_light_getLinearAtten },
    { NJ_C_LIGHT, "getQuadraticAttenuation", "()F", m3g_light_getQuadraticAtten },
    { NJ_C_NODE, "getAlphaFactor", "()F", m3g_node_getAlphaFactor },
    { NJ_C_NODE, "align", "(Ljavax/microedition/m3g/Node;)V", m3g_node_align },
    { NJ_C_NODE, "getAlignmentTarget", "(I)I", m3g_node_getAlignmentTarget },
    { NJ_C_NODE, "getAlignmentReference", "(I)Ljavax/microedition/m3g/Node;", m3g_node_getAlignmentReference },
    { NJ_C_O3D, "getReferences", "([Ljavax/microedition/m3g/Object3D;)I", m3g_o3d_getReferences },
    { NJ_C_O3D, "setUserObject", "(Ljava/lang/Object;)V", m3g_o3d_setUserObject },
    { NJ_C_O3D, "getUserObject", "()Ljava/lang/Object;", m3g_o3d_getUserObject },
    { NJ_C_O3D, "removeAnimationTrack", "(Ljavax/microedition/m3g/AnimationTrack;)V", m3g_o3d_removeAnimationTrack },
    { NJ_C_POLY, "<init>", "()V", m3g_poly_init },
    { NJ_C_POLY, "getWinding", "()I", m3g_poly_getWinding },
    { NJ_C_POLY, "setLocalCameraLightingEnable", "(Z)V", m3g_poly_setLocalCam },
    { NJ_C_POLY, "isLocalCameraLightingEnabled", "()Z", m3g_poly_isLocalCam },
    { NJ_C_POLY, "isPerspectiveCorrectionEnabled", "()Z", m3g_poly_isPersp },
    { NJ_C_SPRITE3D, "isScaled", "()Z", m3g_sprite_isScaled },
    { NJ_C_SPRITE3D, "getAppearance", "()Ljavax/microedition/m3g/Appearance;", m3g_sprite_getAppearance },
    { NJ_C_SPRITE3D, "getImage", "()Ljavax/microedition/m3g/Image2D;", m3g_sprite_getImage },
    { NJ_C_SPRITE3D, "setCrop", "(IIII)V", m3g_sprite_setCrop },
    { NJ_C_SPRITE3D, "getCropX", "()I", m3g_sprite_getCropX },
    { NJ_C_SPRITE3D, "getCropY", "()I", m3g_sprite_getCropY },
    { NJ_C_SPRITE3D, "getCropWidth", "()I", m3g_sprite_getCropW },
    { NJ_C_SPRITE3D, "getCropHeight", "()I", m3g_sprite_getCropH },
    /* The loader maps file type 18 to "Sprite" and a title names "Sprite3D";
       both class names are in the table, so both need the methods bound.
       A method declared by a class with no binding is a link error the
       moment a title calls it - test_natives is what caught this. */
    { NJ_C_M3G_SPRITE, "<init>", "(ZL" NJ_C_IMAGE2D ";L" NJ_C_APPEAR ";)V", m3g_sprite_init },
    { NJ_C_M3G_SPRITE, "setImage", "(L" NJ_C_IMAGE2D ";)V", m3g_sprite_setImage },
    { NJ_C_M3G_SPRITE, "setAppearance", "(L" NJ_C_APPEAR ";)V", m3g_sprite_setAppearance },
    { NJ_C_M3G_SPRITE, "isScaled", "()Z", m3g_sprite_isScaled },
    { NJ_C_M3G_SPRITE, "getAppearance", "()Ljavax/microedition/m3g/Appearance;", m3g_sprite_getAppearance },
    { NJ_C_M3G_SPRITE, "getImage", "()Ljavax/microedition/m3g/Image2D;", m3g_sprite_getImage },
    { NJ_C_M3G_SPRITE, "setCrop", "(IIII)V", m3g_sprite_setCrop },
    { NJ_C_M3G_SPRITE, "getCropX", "()I", m3g_sprite_getCropX },
    { NJ_C_M3G_SPRITE, "getCropY", "()I", m3g_sprite_getCropY },
    { NJ_C_M3G_SPRITE, "getCropWidth", "()I", m3g_sprite_getCropW },
    { NJ_C_M3G_SPRITE, "getCropHeight", "()I", m3g_sprite_getCropH },
    { NJ_C_TEX2D, "getLevelFilter", "()I", m3g_tex_getLevelFilter },
    { NJ_C_TEX2D, "getImageFilter", "()I", m3g_tex_getImageFilter },
    { NJ_C_TEX2D, "getWrappingS", "()I", m3g_tex_getWrappingS },
    { NJ_C_TEX2D, "getWrappingT", "()I", m3g_tex_getWrappingT },
    { NJ_C_TEX2D, "getBlending", "()I", m3g_tex_getBlending },
    { NJ_C_TEX2D, "setBlendColor", "(I)V", m3g_tex_setBlendColor },
    { NJ_C_TEX2D, "getBlendColor", "()I", m3g_tex_getBlendColor },
    { NJ_C_XFORM, "<init>", "(Ljavax/microedition/m3g/Transform;)V", m3g_xf_init_copy },
    { NJ_C_XFORM, "postRotateQuat", "(FFFF)V", m3g_xf_postRotateQuat },
    { NJ_C_XFORM, "transform", "(Ljavax/microedition/m3g/VertexArray;[FZ)V", m3g_xf_transform_array },
    { NJ_C_XABLE, "preRotate", "(FFFF)V", m3g_xable_preRotate },
    { NJ_C_VARR, "set", "(II[B)V", m3g_varr_set_bytes },
    { NJ_C_VARR, "getComponentType", "()I", m3g_varr_getComponentType },
    { NJ_C_VARR, "get", "(II[S)V", m3g_varr_get_short },
    { NJ_C_VARR, "get", "(II[B)V", m3g_varr_get_bytes },
    { NJ_C_VBUF, "<init>", "()V", m3g_vbuf_init },
    { NJ_C_VBUF, "getVertexCount", "()I", m3g_vbuf_getVertexCount },
    { NJ_C_VBUF, "setNormals", "(Ljavax/microedition/m3g/VertexArray;)V", m3g_vbuf_setNormals },
    { NJ_C_VBUF, "getPositions", "([F)Ljavax/microedition/m3g/VertexArray;", m3g_vbuf_getPositions },
    { NJ_C_VBUF, "getTexCoords", "(I[F)Ljavax/microedition/m3g/VertexArray;", m3g_vbuf_getTexCoords },
    { NJ_C_VBUF, "getNormals", "()Ljavax/microedition/m3g/VertexArray;", m3g_vbuf_getNormals },
    { NJ_C_VBUF, "getColors", "()Ljavax/microedition/m3g/VertexArray;", m3g_vbuf_getColors },
    { NJ_C_WORLD, "<init>", "()V", m3g_world_init },
    { NULL, NULL, NULL, NULL }
};
const int nj_lib_m3g_count =
    (int)(sizeof(nj_lib_m3g_table) / sizeof(nj_lib_m3g_table[0])) - 1;

#else  /* !NJ_ENABLE_M3G */

void nj_m3g_hd_dispose(nj_vm *vm) { (void)vm; }
void nj_m3g_hd_collect(nj_vm *vm) { (void)vm; }

const nj_builtin_class nj_lib_m3g_classes[] = {
    { NULL, NULL, 0u, NULL, 0u, NULL, 0u }
};
const int nj_lib_m3g_class_count = 0;

const nj_native_entry nj_lib_m3g_table[] = {
    { NULL, NULL, NULL, NULL }
};
const int nj_lib_m3g_count = 0;

nj_status nj_m3g_late_init(nj_vm *vm)
{
    (void)vm;   /* nothing to seed: there are no m3g classes in this build */
    return NJ_OK;
}

#endif /* NJ_ENABLE_M3G */

/*
 * Commit any triangles deferred into the journal.  Every path that can
 * observe or replace the target must call this first: Graphics drawing,
 * present, binding/releasing a target, clearing, and viewport changes.  The
 * cost is a null check when nothing is queued.
 */
void nj_m3g_flush_why(nj_vm *vm, int why)
{
#if NJ_ENABLE_M3G && NJ_ENABLE_FSR2
    /* A 2D writer or presentation between clear and release invalidates
     * opaque-only reconstruction. After release the producer is inactive. */
    if (vm && vm->m3g_hd_state && vm->render_quality.fsr2 &&
        (why == NJ_M3G_FLUSH_GFX || why == NJ_M3G_FLUSH_PRESENT))
        m3g_temporal_invalidate(vm);
#endif
#if NJ_ENABLE_M3G && NJ_ENABLE_GFX_ACCEL
#if NJ_M3G_PROFILE
    double t0 = m3g_now();
    m3g_journal_flush(vm, why);
    ++m3g_prof.commits; m3g_prof.commit += m3g_now() - t0;
#else
    m3g_journal_flush(vm, why);
#endif
#else
    (void)vm;
    (void)why;
#endif
}

void nj_m3g_flush(nj_vm *vm)
{
    nj_m3g_flush_why(vm, NJ_M3G_FLUSH_OBSERVER);
}

/* True when a deferred triangle batch is queued for this VM.  Diagnostic
 * only (the 2D-capture study needs to know whether a 2D observer follows a
 * real 3D commit); never used to make rendering decisions. */
int nj_m3g_pending(nj_vm *vm)
{
#if NJ_ENABLE_M3G && NJ_ENABLE_GFX_ACCEL
    m3g_journal *j = (m3g_journal *)vm->m3g_journal;
    return j != NULL && j->count > 0;
#else
    (void)vm;
    return 0;
#endif
}

/* Order-only flush: queued draws are handed to the port's persistent session,
 * but the CPU colour/depth buffers stay stale until a later nj_m3g_flush().
 * Only safe at points where nothing may observe the target yet. */
void nj_m3g_pump(nj_vm *vm)
{
#if NJ_ENABLE_M3G && NJ_ENABLE_GFX_ACCEL
#if NJ_M3G_PROFILE
    double t0 = m3g_now();
    m3g_journal_pump(vm);
    ++m3g_prof.pumps; m3g_prof.pump += m3g_now() - t0;
#else
    m3g_journal_pump(vm);
#endif
#else
    (void)vm;
#endif
}
