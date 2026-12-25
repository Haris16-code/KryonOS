/*
 * nano_j2me - nj_app.h
 *
 * A loaded application: one JAR (or an in-memory equivalent) plus its
 * manifest.  The app also acts as the VM's class source, so the core never
 * knows whether classes come from a JAR, a flash partition or a test fixture.
 */
#ifndef NJ_APP_H
#define NJ_APP_H

#include "nj_types.h"
#include "nj_vm.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NJ_APP_NAME_MAX   64
#define NJ_APP_CLASS_MAX 160
#define NJ_APP_ICON_MAX  160

typedef struct nj_app {
    const void *data;
    nj_u4       size;

    void       *zip;          /* opaque nj_zip* */

    char midlet_name[NJ_APP_NAME_MAX];
    char midlet_class[NJ_APP_CLASS_MAX];
    char midlet_icon[NJ_APP_ICON_MAX];
    char midlet_extra[4][NJ_APP_CLASS_MAX];  /* MIDlet-2..MIDlet-5 */

    char jar_name[NJ_APP_NAME_MAX];
    char jar_vendor[NJ_APP_NAME_MAX];
    char jar_version[32];
    char profile[64];
    char configuration[64];

    int  midlet_count;

    /* The raw manifest text is kept so MIDlet.getAppProperty() can answer for
     * any attribute, not just the handful parsed above. */
    char *manifest;
    nj_u4 manifest_len;
} nj_app;

/*
 * Open an application.  `data` must stay valid for the app's lifetime; the
 * reader never copies the archive.  Returns NULL and raises a Java exception
 * when the JAR is unreadable or has no usable MIDlet-1 entry.
 */
nj_app *nj_app_open(nj_vm *vm, const void *data, nj_u4 size);

/* As above, with a normalized JAD attribute block (no blank lines or BOM,
 * at most 65535 bytes). Its values take precedence. The block is copied. */
nj_app *nj_app_open_with_jad(nj_vm *vm, const void *data, nj_u4 size,
                             const char *jad, nj_u4 jad_len);

/* Release the app.  Also clears vm->source if it points at this app. */
void nj_app_close(nj_vm *vm, nj_app *app);

/* Extract a named resource ("/res/logo.png" or "res/logo.png").
 * Returns a host allocation the caller frees with nj_host_free(). */
void *nj_app_resource(nj_vm *vm, nj_app *app, const char *name, nj_u4 *out_len);

/* Does the archive contain this entry? */
int nj_app_has_resource(nj_app *app, const char *name);

/*
 * Look up one manifest attribute in the MAIN section (case-insensitive name,
 * continuation lines honoured).  Writes a NUL-terminated value into `out`.
 * Returns NJ_OK, or NJ_ERR when the attribute is absent.
 */
nj_status nj_app_get_property(nj_app *app, const char *attr,
                              char *out, nj_u4 out_size);

/* The number of MIDlet-N entries found in the manifest. */
int nj_app_midlet_count(const nj_app *app);

/* The class name of MIDlet `index` (0-based), or NULL. */
const char *nj_app_midlet_class(const nj_app *app, int index);

#ifdef __cplusplus
}
#endif

#endif /* NJ_APP_H */
