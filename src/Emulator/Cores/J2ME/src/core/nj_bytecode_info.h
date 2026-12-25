/* Read-only constant and layout queries shared by the interpreter and JIT.
 * Never link classes, allocate objects or call Java while decoding a loop. */
#ifndef NJ_BYTECODE_INFO_H
#define NJ_BYTECODE_INFO_H

#include "nj_internal.h"

/* Numeric constants are immutable raw class bytes. Object constants must go
 * through the interpreter's resolution/allocation path. Bounds are checked
 * without addition so malformed offsets cannot wrap. */
static inline int nj_bc_numeric_constant(const nj_method *m, unsigned index,
                                         nj_u4 *bits)
{
    const nj_class *c = m ? m->owner : NULL;
    nj_u4 info, off, tag;
    if (!c || !c->cp_info || !c->data || !bits || index == 0u ||
        index >= c->cp_count) return 0;
    info = c->cp_info[index];
    tag = info & 15u;
    if (tag != NJ_CP_INTEGER && tag != NJ_CP_FLOAT) return 0;
    off = info >> 4;
    if (!off || off > c->data_len || c->data_len - off < 4u) return 0;
    *bits = ((nj_u4)c->data[off] << 24) | ((nj_u4)c->data[off + 1u] << 16) |
            ((nj_u4)c->data[off + 2u] << 8) | c->data[off + 3u];
    return 1;
}

/* Read-only view of the per-VM constant-pool cache: this never resolves, never
 * bumps a counter and never enters Java, which is what the probe path needs.
 * A miss simply means the site stays interpreted until the interpreter has
 * resolved the entry itself. */
static inline const nj_cpentry *nj_bc_cp_peek(const nj_vm *vm,
                                              const nj_class *c,
                                              nj_u4 index)
{
    const nj_cpentry *e;
    nj_u4 hash, probes, mask;
    if (!vm || !c || !vm->cp_cache || vm->cp_cache_size == 0u ||
        index == 0u || index > 0xffffu) {
        return NULL;
    }
    mask = (nj_u4)vm->cp_cache_size - 1u;
    hash = nj_cp_key_hash(c, index) & mask;
    /* Match cp_cache_slot's open addressing without resolving, growing the
     * table or changing hit counters. A collision is not an unresolved field. */
    for (probes = 0u; probes <= mask; ++probes) {
        e = &vm->cp_cache[hash];
        if (!e->used) return NULL;
        if (e->cls == c && e->cp_index == index) return e;
        hash = (hash + 1u) & mask;
    }
    return NULL;
}

/* Instance field whose link and layout are already resolved.
 * The linker assigns offsets. Ignore them until the owner is linked. */
static inline const nj_field *nj_bc_instance_field(const nj_vm *vm,
                                                   const nj_class *c,
                                                   nj_u4 index)
{
    const nj_cpentry *e = nj_bc_cp_peek(vm, c, index);
    const nj_field *f;
    nj_u4 bytes;

    if (!e || e->kind != NJ_LINK_FIELD_INST || !e->target) {
        return NULL;
    }
    f = (const nj_field *)e->target;
    if ((f->flags & NJ_ACC_STATIC) != 0u || !f->owner ||
        f->owner->state < NJ_CLASS_LINKED) {
        return NULL;
    }
    switch (f->ptype) {
    case NJ_PT_BOOLEAN:
    case NJ_PT_BYTE:   bytes = 1u; break;
    case NJ_PT_CHAR:
    case NJ_PT_SHORT:  bytes = 2u; break;
    case NJ_PT_INT:
    case NJ_PT_FLOAT:  bytes = 4u; break;
    case NJ_PT_OBJECT: bytes = (nj_u4)sizeof(nj_ref); break;
    case NJ_PT_LONG:
    case NJ_PT_DOUBLE: bytes = 8u; break;
    default:           return NULL;
    }
    if ((nj_u4)f->offset < (nj_u4)sizeof(nj_object) ||
        (nj_u4)f->offset + bytes > (nj_u4)f->owner->instance_size) {
        return NULL;
    }
    return f;
}

/* Read-only resolved view of a static field for getstatic/putstatic.  A static
 * access is only legal after the owning class is initialised: before that the
 * interpreter has to run <clinit>, which can execute arbitrary Java.  A caller
 * that sees NJ_CLASS_READY may emit a plain access (READY is terminal);
 * otherwise it must emit a run-time state check that faults back to the
 * interpreter.  The slot index was validated against vm->nstatics at link
 * time, including the second slot of long/double. */
static inline const nj_field *nj_bc_static_field(const nj_vm *vm,
                                                 const nj_class *c,
                                                 nj_u4 index)
{
    const nj_cpentry *e = nj_bc_cp_peek(vm, c, index);
    const nj_field *f;
    nj_u4 slots;

    if (!e || e->kind != NJ_LINK_FIELD_STATIC || !e->target) {
        return NULL;
    }
    f = (const nj_field *)e->target;
    if ((f->flags & NJ_ACC_STATIC) == 0u || !f->owner ||
        f->owner->state < NJ_CLASS_LINKED) {
        return NULL;
    }
    switch (f->ptype) {
    case NJ_PT_BOOLEAN:
    case NJ_PT_BYTE:
    case NJ_PT_CHAR:
    case NJ_PT_SHORT:
    case NJ_PT_INT:
    case NJ_PT_FLOAT:
    case NJ_PT_OBJECT: slots = 1u; break;
    case NJ_PT_LONG:
    case NJ_PT_DOUBLE: slots = 2u; break;
    default:           return NULL;
    }
    if ((nj_u4)f->offset >= vm->nstatics ||
        (nj_u4)f->offset + slots > vm->nstatics) {
        return NULL;
    }
    return f;
}

#endif
