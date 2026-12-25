/*
 * nano_j2me - nj_interp.c
 *
 * The bytecode interpreter: the full CLDC 1.1 instruction set.
 *
 * ---------------------------------------------------------------------------
 * VALUE REPRESENTATION
 * One operand-stack slot is one nj_value (8 bytes).  long and double still
 * consume TWO slots, as the JVM requires, but the 8-byte payload lives in the
 * LOWER slot and the upper slot is always written as zero.  Two reasons:
 *
 *   1. dup2 / dup2_x1 / dup2_x2 / pop2 work unchanged on raw slots,
 *   2. the garbage collector walks untyped slots looking for references, so a
 *      "don't care" upper half could look like a pointer.  Zeroing it (plus
 *      the arena range check in nj_heap.c) makes that impossible.
 *
 * ---------------------------------------------------------------------------
 * EXCEPTIONS
 * Every instruction that can throw jumps to `do_unwind`, which saves the
 * current frame, searches the handler tables of the frames above the call
 * barrier, and either resumes at a handler (with the exception pushed onto a
 * cleared operand stack) or reports that the thread died.  A native signals an
 * exception by returning non-NJ_OK with vm->exception set, and blocks by
 * returning NJ_ERR_TIMEOUT.
 *
 * ---------------------------------------------------------------------------
 * NO FILE-SCOPE STATE
 * The interpreter keeps its pc/code/locals/sp in C locals; the U1/S2/S4 macros
 * below are textual and expand inside nj_exec only.  That is why the runtime
 * can host several VMs in one process.
 */
#include "nj_internal.h"
#if NJ_ENABLE_JIT
#include "nj_jit_internal.h"
#endif

/*
 * WHICH DISPATCH IS COMPILED decides whether the L_* labels exist.
 *
 * Every converted opcode carries a label (`L_0x03: case 0x03: ...`) that only
 * the threaded dispatch table can take the address of.  With
 * NJ_THREADED_DISPATCH 0 - which is what a desktop build gets, see
 * include/nj2me/nj_config.h - the table is not compiled, the labels have no
 * reference, and GCC says so about each of them.  That is not a defect to fix
 * by deleting labels the other configuration needs, so the warning is turned
 * off here, next to the reason.
 */
#if !NJ_THREADED_DISPATCH && (defined(__GNUC__) || defined(__clang__))
#pragma GCC diagnostic ignored "-Wunused-label"
#endif



#if NJ_USE_LIBC
#  include <string.h>
#  include <math.h>
#endif

typedef union { double d; nj_s8 j; } nj_dbl_bits;
static inline double nj_j2d(nj_s8 j) { nj_dbl_bits u; u.j = j; return u.d; }
static inline nj_s8  nj_d2j(double d) { nj_dbl_bits u; u.d = d; return u.j; }

/* ------------------------------------------------------------------ */
/* Exception unwinding                                                 */
/* ------------------------------------------------------------------ */
/*
 * Search for a handler, starting at the innermost frame and stopping above
 * `stop_depth` (the C-call barrier).  On success the frame is positioned at the
 * handler with the exception pushed; returns 1.  Returns 0 when the exception
 * escapes every frame in the window.
 */
static int interp_unwind(nj_vm *vm, nj_thread *th, nj_u4 throw_pc,
                         int stop_depth, nj_ref exc)
{
    while (th->nframes > stop_depth) {
        nj_frame *f = &th->frames[th->nframes - 1];
        nj_method *mm = f->m;

        if (mm->code && mm->handlers && mm->handler_count > 0u) {
            nj_u2 i;
            for (i = 0u; i < mm->handler_count; i++) {
                const nj_handler *h = &mm->handlers[i];
                int match = 0;

                if (throw_pc < h->start_pc || throw_pc >= h->end_pc) {
                    continue;
                }
                if (h->catch_cp == 0u) {
                    match = 1;                     /* finally / catch-all */
                } else {
                    const char *cn = nj_cp_class_name(mm->owner, h->catch_cp);
                    if (cn) {
                        nj_class *hc = nj_class_resolve(vm, cn);
                        if (hc && exc && exc->cls &&
                            nj_class_is_assignable(exc->cls, hc)) {
                            match = 1;
                        }
                    }
                }
                if (match) {
                    /*
                     * Defense in depth: the loader now rejects an entry whose
                     * range or handler_pc does not fit the Code array (see
                     * nj_class.c), but this loop is the only place that turns
                     * an entry into a resume pc, and a mis-validated handler
                     * here is a LIVELOCK, not a bad value: resuming at a pc
                     * the fetch refuses throws VerifyError, whose throw_pc can
                     * match this same entry again.  Skipping the entry keeps
                     * the invariant this loop relies on - every iteration
                     * either resumes at a real instruction or drops a frame -
                     * so a damaged table can only cost a catch, never a spin.
                     */
                    if (h->start_pc >= h->end_pc ||
                        (nj_u4)h->end_pc > mm->code_len ||
                        (nj_u4)h->handler_pc >= mm->code_len) {
                        continue;
                    }
                    f->pc = h->handler_pc;
                    f->stack[0].r = exc;
                    f->sp = f->stack + 1;
                    f->is_native = 0u;
                    th->nframes = (int)((f - th->frames) + 1);
                    th->top = f->stack + mm->max_stack;
                    /*
                     * The exception is now handled: clear the VM's pending
                     * slot, or the next failure would be masked by this one
                     * (nj_throw keeps the first exception it sees).
                     */
                    vm->exception = NULL;
                    vm->exception_method = NULL;
                    vm->exception_pc = 0u;
                    return 1;
                }
            }
        }
        /* No handler in this frame: drop it and look in the caller.  A
         * synchronized method's monitor goes with the frame - without this a
         * thrown exception would keep the lock for ever. */
        if (f->monitor) {
            (void)nj_vm_monitor_exit(vm, th, f->monitor);
            f->monitor = NULL;
        }
        th->nframes--;
        th->top = f->locals;
        throw_pc = (th->nframes > stop_depth &&
                    th->frames[th->nframes - 1].pc > 0u)
                       ? th->frames[th->nframes - 1].pc - 1u
                       : 0u;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Native invocation                                                   */
/* ------------------------------------------------------------------ */
/*
 * Run a native method.  Shared by the interpreter's invoke opcodes and by the
 * C-to-Java bridge, so a native reached from either side behaves identically:
 * one frame is pushed (which is what makes the argument window and unwinding
 * uniform), the C function runs, and the frame is popped again.
 *
 * On return, `ret[0]` (and `ret[1]` for a wide return) holds the result.
 * NJ_ERR_TIMEOUT means the native blocked and already set the thread state.
 */
static inline nj_status interp_frame_push_native(nj_vm *vm, nj_thread *th,
                                                 nj_method *m, nj_value *argbase,
                                                 nj_u2 total_slots)
{
    nj_frame *f;
    nj_value *stk;
    nj_u2 i;

    if (th->nframes >= NJ_MAX_FRAMES) {
        return nj_throw(vm, "java/lang/StackOverflowError", m->name);
    }
    stk = argbase + m->max_locals;
    if (stk + m->max_stack + 4 > th->stack_end) {
        return nj_throw(vm, "java/lang/StackOverflowError", m->name);
    }
    f = &th->frames[th->nframes++];
    f->m = m;
    f->pc = 0u;
    f->locals = argbase;
    f->stack = stk;
    f->sp = stk;
    f->stack_limit = stk + m->max_stack;
    f->argbase = argbase;
    f->total_slots = total_slots;
    f->monitor = NULL;
    f->is_native = 1u;
    for (i = total_slots; i < m->max_locals; i++) {
        argbase[i].j = 0;
    }
    th->top = stk + m->max_stack;
    return NJ_OK;
}

nj_status nj_invoke_native(nj_vm *vm, nj_thread *th, nj_method *target,
                           nj_value *argbase, nj_u2 total, nj_value *ret)
{
    nj_native_fn fn;
    nj_value *args;
    nj_status st;

    vm->native_calls++;

    /*
     * Clear return slots only as needed; wait: clear ret[0] for all non-void
     * natives (and ret[1] for 64-bit returns) so uninitialized native returns
     * cannot leak wild pointers.
     */
    if (target->ret_ptype != NJ_PT_VOID) {
        ret[0].j = 0;
        if (target->ret_ptype == NJ_PT_LONG || target->ret_ptype == NJ_PT_DOUBLE) {
            ret[1].j = 0;
        }
    }

    st = interp_frame_push_native(vm, th, target, argbase, total);
    if (st != NJ_OK) {
        return st;
    }
    fn = target->native;
    if (!fn) {
        fn = nj_native_find(vm, target->owner->name, target->name,
                            target->desc);
        if (fn) {
            target->native = fn;   /* bind once */
        }
    }
    if (!fn) {
        nj_frame_pop_fast(th);
        (void)nj_throw(vm, "java/lang/UnsatisfiedLinkError", target->name);
        return NJ_ERR;
    }

    args = argbase + ((target->flags & NJ_ACC_STATIC) ? 0u : 1u);
    vm->native_depth++;
    st = fn(vm, th, args, ret);
    vm->native_depth--;
    nj_frame_pop_fast(th);

    if (st != NJ_OK && st != NJ_ERR_TIMEOUT && !vm->exception) {
        (void)nj_throw(vm, "java/lang/RuntimeException", target->name);
    }
    return st;
}

/* ------------------------------------------------------------------ */
/* Invocation                                                          */
/* ------------------------------------------------------------------ */
/*
 * The monitor a synchronized method acquires before its first bytecode runs:
 * the receiver for an instance method, and the java.lang.Class mirror for a
 * static one.  The class is already initialized when this is called, so the
 * mirror is only ever a lazy allocation here, not a class-initialization
 * cycle.  NULL means an exception is pending.
 */
static nj_ref interp_sync_monitor(nj_vm *vm, nj_method *target,
                                  nj_value *argbase)
{
    if (target->flags & NJ_ACC_STATIC) {
        nj_ref mirror = nj_class_object(vm, target->owner->name);
        if (!mirror) {
            (void)nj_throw_oom(vm);
        }
        return mirror;
    }
    if (!argbase || !argbase->r) {
        (void)nj_throw(vm, "java/lang/NullPointerException", target->name);
        return NULL;
    }
    return argbase->r;
}

/*
 * Push a frame for `target` whose arguments start at sp-total, then either run
 * it (native) or leave it as the current frame (Java).
 *
 *   *pushed_java == 1 -> a new Java frame is current; the caller must reload
 *   *pushed_java == 0 -> the call completed; *sp_io is the new operand top
 *   NJ_ERR_TIMEOUT    -> the callee blocked; the thread state is already set
 */
static nj_status interp_invoke(nj_vm *vm, nj_thread *th, nj_method *target,
                               nj_u2 total, nj_value **sp_io, int *pushed_java)
{
    nj_value *argbase;
    nj_status st;

    *pushed_java = 0;
    argbase = *sp_io - total;

    if (target->code != NULL) {
        nj_ref mon = NULL;

        /*
         * A synchronized method owns its monitor before its first bytecode
         * runs; the frame remembers which monitor that is, so DO_RETURN and
         * the unwind path can release it however the frame ends.
         */
        if (target->flags & NJ_ACC_SYNCHRONIZED) {
            mon = interp_sync_monitor(vm, target, argbase);
            if (!mon) {
                return NJ_ERR;   /* exception already raised */
            }
        }
        /* Java callee: push its frame and let the interpreter run it. */
        st = nj_frame_push(vm, th, target, argbase, total);
        if (st != NJ_OK) {
            return st;   /* exception already raised */
        }
        if (mon) {
            int rc = nj_vm_monitor_enter(vm, th, mon);

            if (rc == 1) {
                /*
                 * Contended.  The callee frame has not run a byte yet: take it
                 * back and let the caller rewind the pc to the invoke
                 * instruction, so the call is retried once the owner leaves
                 * the monitor.  The arguments are still on the caller's
                 * operand stack.
                 */
                nj_frame_pop_fast(th);
                return NJ_ERR_TIMEOUT;
            }
            if (rc == 2) {
                nj_frame_pop_fast(th);
                (void)nj_throw(vm, "java/lang/IllegalStateException",
                               "too many monitors");
                return NJ_ERR;
            }
            th->frames[th->nframes - 1].monitor = mon;
        }
        *pushed_java = 1;
        return NJ_OK;
    }

    /*
     * Native callee: nj_invoke_native() pushes and pops the frame itself, so
     * nothing may be pushed here - doing both would leak a frame per native
     * call and shift every subsequent frame slot.
     */
    {
        nj_value ret[2];
        int wide = (target->ret_ptype == NJ_PT_LONG ||
                    target->ret_ptype == NJ_PT_DOUBLE);

        st = nj_invoke_native(vm, th, target, argbase, total, ret);
        *sp_io = argbase;

        if (st == NJ_ERR_TIMEOUT) {
            /* Blocking native: deliver the result and suspend the thread. */
            if (target->ret_ptype != NJ_PT_VOID) {
                *(*sp_io) = ret[0];
                (*sp_io)++;
                if (wide) {
                    (*sp_io)->bits = 0u;
                    (*sp_io)++;
                }
            }
            return NJ_ERR_TIMEOUT;
        }
        if (st != NJ_OK) {
            return NJ_ERR;
        }

        switch (target->ret_ptype) {
        case NJ_PT_VOID:
            break;
        case NJ_PT_LONG:
        case NJ_PT_DOUBLE:
            *(*sp_io) = ret[0];
            (*sp_io)++;
            (*sp_io)->bits = 0u;
            (*sp_io)++;
            break;
        default:
            *(*sp_io) = ret[0];
            (*sp_io)++;
            break;
        }
        return NJ_OK;
    }
}

/* ------------------------------------------------------------------ */
/* multianewarray                                                      */
/* ------------------------------------------------------------------ */
#if defined(__GNUC__)
#define NJ_NOINLINE __attribute__((noinline))
#else
#define NJ_NOINLINE
#endif

static NJ_NOINLINE nj_ref interp_multianew(nj_vm *vm, nj_class *arr_cls,
                                           const nj_s4 *lens, int dims, int level)
{
    nj_u4 mark;
    nj_ref a;
    nj_u4 i;

    if (level >= dims || !arr_cls) {
        return NULL;
    }
    a = nj_new_array(vm, arr_cls, (nj_u4)lens[level],
                     arr_cls->array_elem ? (int)arr_cls->array_elem
                                         : NJ_ARRAY_T_REF);
    if (!a) {
        (void)nj_throw_oom(vm);
        return NULL;
    }
    if (level + 1 < dims && arr_cls->component_cls) {
        mark = nj_root_mark(vm);
        nj_root(vm, a);
        for (i = 0u; i < a->length; i++) {
            nj_ref child = interp_multianew(vm, arr_cls->component_cls,
                                            lens, dims, level + 1);
            if (!child) {
                nj_root_release(vm, mark);
                return NULL;
            }
            a->u.refs[i] = child;
        }
        nj_root_release(vm, mark);
    }
    return a;
}

static NJ_NOINLINE nj_status interp_op_newarray(nj_vm *vm, nj_u1 atype, nj_s4 len,
                                               nj_ref *out)
{
    const char *d = NULL;
    nj_ref a;
    if (len < 0) {
        (void)nj_throw(vm, "java/lang/NegativeArraySizeException", NULL);
        return NJ_ERR;
    }
    switch (atype) {
    case 4:  d = "Z"; break;
    case 5:  d = "C"; break;
    case 6:  d = "F"; break;
    case 7:  d = "D"; break;
    case 8:  d = "B"; break;
    case 9:  d = "S"; break;
    case 10: d = "I"; break;
    case 11: d = "J"; break;
    default:
        (void)nj_throw(vm, "java/lang/VerifyError", "bad newarray type");
        return NJ_ERR;
    }
    a = nj_array_new_of(vm, d, (nj_u4)len);
    if (!a) return NJ_ERR;
    *out = a;
    return NJ_OK;
}

static NJ_NOINLINE nj_status interp_op_anewarray(nj_vm *vm, nj_method *m,
                                                nj_u2 idx, nj_s4 len, nj_ref *out)
{
    const char *cn = nj_cp_class_name(m->owner, idx);
    char buf[288];
    nj_u4 n = 0u;
    nj_ref a;
    if (len < 0) {
        (void)nj_throw(vm, "java/lang/NegativeArraySizeException", NULL);
        return NJ_ERR;
    }
    if (!cn) {
        (void)nj_throw(vm, "java/lang/NoClassDefFoundError", NULL);
        return NJ_ERR;
    }
    buf[n++] = '[';
    if (cn[0] == '[') {
        while (*cn && n + 1u < (nj_u4)sizeof(buf)) { buf[n++] = *cn++; }
    } else {
        buf[n++] = 'L';
        while (*cn && n + 2u < (nj_u4)sizeof(buf)) { buf[n++] = *cn++; }
        buf[n++] = ';';
    }
    buf[n] = '\0';
    a = nj_array_new_of(vm, buf, (nj_u4)len);
    if (!a) return NJ_ERR;
    *out = a;
    return NJ_OK;
}

static NJ_NOINLINE nj_status interp_op_typecheck(nj_vm *vm, nj_method *m,
                                                 nj_u2 idx, nj_ref o,
                                                 int is_cast, nj_s4 *res_out)
{
    const char *cn;
    nj_class *c;
    if (!nj_heap_owns_object_fast(vm, o)) {
        (void)nj_throw(vm, "java/lang/VerifyError",
                       is_cast ? "checkcast operand is not an object reference"
                               : "instanceof operand is not an object reference");
        return NJ_ERR;
    }
    cn = nj_cp_class_name(m->owner, idx);
    c = cn ? nj_class_resolve(vm, cn) : NULL;
    if (!c) {
        (void)nj_throw(vm, "java/lang/NoClassDefFoundError", cn);
        return NJ_ERR;
    }
    if (is_cast) {
        if (!nj_class_is_assignable(o->cls, c)) {
            (void)nj_throw(vm, "java/lang/ClassCastException", cn);
            return NJ_ERR;
        }
        return NJ_OK;
    }
    *res_out = nj_class_is_assignable(o->cls, c) ? 1 : 0;
    return NJ_OK;
}

static inline nj_s4 interp_read_s4(const nj_u1 *code, nj_u4 p)
{
    return (nj_s4)(((nj_u4)code[p] << 24) | ((nj_u4)code[p + 1u] << 16) |
                   ((nj_u4)code[p + 2u] << 8) | (nj_u4)code[p + 3u]);
}

static NJ_NOINLINE nj_u4 interp_tableswitch(const nj_u1 *code, nj_u4 pc,
                                            nj_u4 base, nj_s4 idx)
{
    nj_s4 def, lo, hi;
    while ((pc & 3u) != 0u) {
        pc++;
    }
    def = interp_read_s4(code, pc);
    lo = interp_read_s4(code, pc + 4u);
    hi = interp_read_s4(code, pc + 8u);
    if (idx < lo || idx > hi) {
        return base + (nj_u4)def;
    }
    return base + (nj_u4)interp_read_s4(code, pc + 12u + 4u * (nj_u4)(idx - lo));
}

static NJ_NOINLINE nj_u4 interp_lookupswitch(const nj_u1 *code, nj_u4 pc,
                                             nj_u4 base, nj_s4 idx)
{
    nj_s4 def, npairs, i;
    nj_u4 table;
    while ((pc & 3u) != 0u) {
        pc++;
    }
    def = interp_read_s4(code, pc);
    npairs = interp_read_s4(code, pc + 4u);
    table = pc + 8u;
    for (i = 0; i < npairs; i++) {
        nj_u4 at = table + 8u * (nj_u4)i;
        if (interp_read_s4(code, at) == idx) {
            return base + (nj_u4)interp_read_s4(code, at + 4u);
        }
    }
    return base + (nj_u4)def;
}

static const char *nj_recv_type_name(const nj_object *o, char *buf, nj_u4 buflen);

static NJ_NOINLINE void interp_throw_missing_method(nj_vm *vm, nj_method *m,
                                                    nj_u4 op_pc, nj_ref recv,
                                                    nj_method *target,
                                                    const char *mid_txt,
                                                    const char *err_cls)
{
    if (!vm->exception) {
        char mbuf[256];
        char cbuf[8];
        nj_u4 mn = 0u;
        const char *q = nj_recv_type_name(recv, cbuf, (nj_u4)sizeof(cbuf));
        while (q && *q && mn + 1u < sizeof(mbuf)) {
            mbuf[mn++] = *q++;
        }
        q = mid_txt;
        while (*q && mn + 1u < sizeof(mbuf)) {
            mbuf[mn++] = *q++;
        }
        q = target->owner ? target->owner->name : "?";
        while (q && *q && mn + 1u < sizeof(mbuf)) {
            mbuf[mn++] = *q++;
        }
        if (mn + 1u < sizeof(mbuf)) {
            mbuf[mn++] = '.';
        }
        q = target->name;
        while (q && *q && mn + 1u < sizeof(mbuf)) {
            mbuf[mn++] = *q++;
        }
        mbuf[mn] = '\0';
        vm->exception_method = m;
        vm->exception_pc = op_pc;
        (void)nj_throw(vm, err_cls, mbuf);
    }
}

/* ------------------------------------------------------------------ */
/* The main loop                                                       */
/* ------------------------------------------------------------------ */

/*
 * The portable interpreter loop.  nj_exec() (nj_engine.c) is the entry point
 * everyone else calls; it forwards here unless an execution engine is
 * installed (see NJ_ENABLE_ENGINE and docs/JIT.md).
 */
#if NJ_ENABLE_SUPERINSTR
/*
 * FUSED `const-push; int-arith`, the generalisation of the old
 * `bipush/sipush + iand` special case.
 *
 * A const-push opcode that is immediately followed by one of the int
 * arithmetic opcodes listed in NJ_CONST_ARITH_BITS runs both in one dispatch:
 * the constant is never pushed, the value it would have been the second
 * operand of is already on top of the stack at sp[-1], and the result is
 * written back there.  The consumer's opcode byte is consumed, so a throw
 * raised here reports the same pc the standalone consumer would have.
 *
 * Stack order matters for the non-commutative cases: the stack holds
 * `value1` below and the constant would have been on top, so this computes
 * `value1 OP const` (and `value1 << const` for the shifts, with the JVM's
 * five-bit shift-count mask).
 *
 * Returns 0 when the operation was folded in and 1 when a fused idiv/irem
 * divides by zero.  The throw itself is left to the caller because THROW
 * jumps to do_unwind, which only exists inside the interpreter loop.
 */
#ifdef __GNUC__
static inline __attribute__((always_inline)) int nj_interp_const_arith(nj_value *sp, nj_u1 op, nj_s4 v)
#else
static int nj_interp_const_arith(nj_value *sp, nj_u1 op, nj_s4 v)
#endif
{
    switch (op) {
    case 0x60: sp[-1].i = (nj_s4)((nj_u4)sp[-1].i + (nj_u4)v); break; /* iadd */
    case 0x64: sp[-1].i = (nj_s4)((nj_u4)sp[-1].i - (nj_u4)v); break; /* isub */
    case 0x68: sp[-1].i = (nj_s4)((nj_u4)sp[-1].i * (nj_u4)v); break; /* imul */
    case 0x6c:                                                        /* idiv */
        if (v == 0) {
            return 1;
        }
        sp[-1].i = (sp[-1].i == (nj_s4)0x80000000 && v == -1) ? sp[-1].i
                                                            : (sp[-1].i / v);
        break;
    case 0x70:                                                        /* irem */
        if (v == 0) {
            return 1;
        }
        sp[-1].i = (v == -1) ? 0 : (sp[-1].i % v);
        break;
    case 0x78: sp[-1].i = (nj_s4)((nj_u4)sp[-1].i << ((nj_u4)v & 31u)); break;
    case 0x7a: sp[-1].i = sp[-1].i >> ((nj_u4)v & 31u); break;
    case 0x7c: sp[-1].i = (nj_s4)((nj_u4)sp[-1].i >> ((nj_u4)v & 31u)); break;
    case 0x7e: sp[-1].i = sp[-1].i & v; break;                        /* iand */
    case 0x80: sp[-1].i = sp[-1].i | v; break;                        /* ior */
    case 0x82: sp[-1].i = sp[-1].i ^ v; break;                        /* ixor */
    default: break;
    }
    return 0;
}

/*
 * The float counterpart of nj_interp_const_arith(): one float operation by
 * opcode, used by the fused float chains.  A separate function (rather than a
 * macro) because the caller always has the opcode in a variable, and evaluating
 * a ternary chain on it three times per instruction is exactly the sort of
 * expansion that hurts the I-cache on the phone build.  JVM float division by
 * zero is IEEE (inf/NaN), not an exception, so there is nothing to report.
 */
#ifdef __GNUC__
static inline __attribute__((always_inline)) float nj_interp_farith(nj_u1 op, float a, float b)
#else
static float nj_interp_farith(nj_u1 op, float a, float b)
#endif
{
    switch (op) {
    case 0x62: return a + b;                                       /* fadd */
    case 0x66: return a - b;                                       /* fsub */
    case 0x6a: return a * b;                                       /* fmul */
    default:   return a / b;                                       /* fdiv */
    }
}
#endif

#if NJ_ENABLE_SUPERINSTR
/*
 * The built-in JIT counts each bytecode in a native block, while a fused
 * handler completes more than one bytecode per dispatch. Bypass fusions
 * while that JIT is installed so native and interpreted parts agree on the
 * instruction and scheduling-quantum accounting. Uninstalling the JIT or
 * installing an external engine restores the usual fusions. nj_jit's first
 * member is its nj_engine base, so their addresses are equal.
 */
#if NJ_ENABLE_JIT && NJ_JIT_HOST_SUPPORTED
#define NJ_FUSION_ALLOWED                                                \
    (!vm->jit || (const void *)vm->engine != (const void *)vm->jit)
#else
#define NJ_FUSION_ALLOWED 1
#endif

/*
 * Bit d of this mask is set for the int-arith opcode 0x60 + d that the fused
 * const-push helper above handles.  Testing it costs a subtract, a compare
 * and a shift on the hot path of every const-push opcode, which is why it is
 * a mask rather than a 256-byte table.
 */
#define NJ_CONST_ARITH_BITS                                               \
    ((1ULL << (0x60 - 0x60)) |  /* iadd */                                 \
     (1ULL << (0x64 - 0x60)) |  /* isub */                                 \
     (1ULL << (0x68 - 0x60)) |  /* imul */                                 \
     (1ULL << (0x6c - 0x60)) |  /* idiv */                                 \
     (1ULL << (0x70 - 0x60)) |  /* irem */                                 \
     (1ULL << (0x78 - 0x60)) |  /* ishl */                                 \
     (1ULL << (0x7a - 0x60)) |  /* ishr */                                 \
     (1ULL << (0x7c - 0x60)) |  /* iushr */                                \
     (1ULL << (0x7e - 0x60)) |  /* iand */                                 \
     (1ULL << (0x80 - 0x60)) |  /* ior */                                  \
     (1ULL << (0x82 - 0x60)))   /* ixor */
/*
 * Deliberately an if block and not a do/while: DISPATCH() is `continue` in the
 * portable build, and inside a do/while that `continue` would resume after the
 * macro - pushing the constant that was just folded away - instead of jumping
 * to the top of the interpreter loop.
 */
#define NJ_CONST_ARITH_FUSE(CONST)                                        \
    if (NJ_FUSION_ALLOWED) {                                               \
        nj_u4 d_ = (pc < code_len) ? ((nj_u4)code[pc] - 0x60u) : 64u;     \
        if (d_ < 35u && ((NJ_CONST_ARITH_BITS >> d_) & 1u) != 0u) {       \
            nj_u1 nx_ = code[pc];                                         \
            pc++;                                                         \
            if (nj_interp_const_arith(sp, nx_, (CONST)) != 0) {           \
                THROW("java/lang/ArithmeticException", "/ by zero");      \
            }                                                             \
            if (pc < code_len && code[pc] == 0xacu) {                    \
                pc++;                                                     \
                goto do_fused_ireturn;                                     \
            }                                                             \
            DISPATCH();                                                   \
        }                                                                 \
    }

/*
 * `iload*; if<cond>` - the loaded value is consumed by the branch, so the
 * push/pop round trip and one dispatch disappear.  Branch offsets are relative
 * to the BRANCH opcode, not to the load, so its address is captured first.
 * Like the fold above this has no enclosing loop: DISPATCH() is `continue` in
 * the portable build and must not be captured by a do/while.
 */
#define NJ_INT_BRANCH_TAKEN(BOP, V)                                       \
    ((BOP) == 0x99u ? ((V) == 0) :                                        \
     (BOP) == 0x9au ? ((V) != 0) :                                        \
     (BOP) == 0x9bu ? ((V) < 0) :                                         \
     (BOP) == 0x9cu ? ((V) >= 0) :                                        \
     (BOP) == 0x9du ? ((V) > 0) : ((V) <= 0))

/* Names are prefixed because the caller's value is often called v_/r_ too:
 * `nj_s4 v_ = (V)` with V == v_ would initialise the new v_ from ITSELF (its
 * scope starts at its declarator), not from the caller's value.
 *
 * The BODY macros assume the peeked opcode and its operands have already been
 * range-checked; the FUSE macros do one peek and dispatch to them, so a hot
 * handler pays for one load of code[pc] instead of one per candidate. */
#define NJ_BRANCH_INT_BODY(V)                                             \
    {                                                                     \
        nj_u4 njlb_pc_ = pc;                                              \
        nj_s4 njlb_v_ = (V);                                              \
        nj_u1 njlb_op_ = code[pc++];                                      \
        nj_s2 njlb_off_ = S2();                                           \
        if (NJ_INT_BRANCH_TAKEN(njlb_op_, njlb_v_)) {                     \
            pc = (nj_u4)(nj_s4)((nj_s4)njlb_pc_ + njlb_off_);             \
            JUMP_THREAD();                                                \
        }                                                                 \
        DISPATCH();                                                       \
    }

#define NJ_ILOAD_FUSE(V)                                                  \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc < code_len) {                                              \
            nj_u1 njlf_nx_ = code[pc];                                    \
            if ((nj_u1)(njlf_nx_ - 0x99u) <= 5u &&                        \
                pc + 3u <= code_len) {                                    \
                NJ_BRANCH_INT_BODY(V);                                    \
            } else if ((nj_u1)(njlf_nx_ - 0x2eu) <= 7u) {                 \
                NJ_ARRAY_LOAD_BODY(V);                                    \
            } else if (njlf_nx_ == 0x15u && pc + 5u <= code_len &&        \
                       (nj_u1)(code[pc + 2u] - 0x9fu) <= 5u) {            \
                NJ_ILOAD_ILOAD_ICMP_BODY(V,                               \
                                         locals[(nj_u2)code[pc + 1u]].i,  \
                                         pc + 2u);                        \
            } else if ((nj_u1)(njlf_nx_ - 0x1au) <= 3u &&                 \
                       pc + 4u <= code_len &&                             \
                       (nj_u1)(code[pc + 1u] - 0x9fu) <= 5u) {            \
                NJ_ILOAD_ILOAD_ICMP_BODY(V, locals[njlf_nx_ - 0x1au].i,   \
                                         pc + 1u);                        \
            }                                                             \
        }                                                                 \
    }

/* `aload*; ifnull/ifnonnull` - same shape, on a reference. */
#define NJ_BRANCH_REF_BODY(V)                                             \
    {                                                                     \
        nj_u4 njlb_pc_ = pc;                                              \
        nj_ref njlb_r_ = (V);                                             \
        nj_u1 njlb_op_ = code[pc++];                                      \
        nj_s2 njlb_off_ = S2();                                           \
        if ((njlb_op_ == 0xc6u) ? (njlb_r_ == NULL)                       \
                                : (njlb_r_ != NULL)) {                    \
            pc = (nj_u4)(nj_s4)((nj_s4)njlb_pc_ + njlb_off_);             \
            JUMP_THREAD();                                                \
        }                                                                 \
        DISPATCH();                                                       \
    }

#define NJ_ALOAD_FUSE(R)                                                  \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc < code_len) {                                              \
            nj_u1 njlf_nx_ = code[pc];                                    \
            if ((njlf_nx_ == 0xc6u || njlf_nx_ == 0xc7u) &&               \
                pc + 3u <= code_len) {                                    \
                NJ_BRANCH_REF_BODY(R);                                    \
            } else if (njlf_nx_ == 0xb4u && op == 0x2au) {                \
                NJ_ALOAD0_GETFIELD_BODY(R);                               \
            }                                                             \
        }                                                                 \
    }

/*
 * `istore_k; iload_k` - the value is stored into the local and immediately
 * loaded again, so the local write still happens but the pop/push pair and the
 * second dispatch do not.  Only the SAME slot is fused: `istore_3; iload_1`
 * would need two locals live at once and is not worth the branch.
 */
#define NJ_STORE_LOAD_FUSE(K)                                             \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc + 1u <= code_len &&                                        \
            code[pc] == (nj_u1)(0x1au + (nj_u1)(K))) {                    \
            locals[K].bits = sp[-1].bits;                                 \
            pc++;                                                         \
            DISPATCH();                                                   \
        }                                                                 \
    }

/*
 * ROUND 2 fusions.
 *
 * Every one of these keeps the exact semantics of the two (or four)
 * instructions it replaces: the operand stack after the fused sequence is the
 * same, the same exceptions are thrown at the same pc, and the local writes
 * still happen (native code and debuggers can read a frame's locals at any
 * safepoint).  Only the dispatch in the middle disappears.
 *
 * None has an enclosing loop, for the same reason as the round 1 folds:
 * DISPATCH() is `continue` in the portable build, and a do/while would
 * capture it.  Macro-internal names are prefixed because an initialiser that
 * shadows the caller's variable silently reads itself.
 */

/* `iload*; <array load>` - the index is consumed by the array load, so it is
 * never pushed.  ARRAY_HEAD's checks are repeated here in njla_ form rather
 * than reused, because that macro names its temporaries idx_/arr_ and would
 * collide with the caller's value if the caller ever used those names. */
#define NJ_ARRAY_LOAD_BODY(V)                                             \
    {                                                                     \
        {                                                                 \
            nj_u1 njla_op_ = code[pc++];                                  \
            nj_s4 njla_idx_ = (V);                                        \
            nj_ref njla_arr_ = (--sp)->r;                                 \
            if (!njla_arr_) {                                             \
                THROW("java/lang/NullPointerException", NULL);            \
            }                                                             \
            if (!nj_heap_owns_object_fast(vm, njla_arr_)) {               \
                THROW("java/lang/VerifyError",                            \
                      "array reference is not an object reference");      \
            }                                                             \
            if (njla_arr_->kind != NJ_OBJ_ARRAY ||                        \
                (nj_u4)njla_idx_ >= njla_arr_->length) {                  \
                THROW("java/lang/ArrayIndexOutOfBoundsException", NULL);  \
            }                                                             \
            switch (njla_op_) {                                           \
            case 0x2e:                                                    \
                sp->i = nj_array_get_int(njla_arr_, (nj_u4)njla_idx_);    \
                sp++;                                                     \
                break;                                                    \
            case 0x2f:                                                    \
                PUSH_W(((nj_s8 *)njla_arr_->u.bytes)[njla_idx_]);         \
                break;                                                    \
            case 0x30:                                                    \
                sp->f = ((float *)njla_arr_->u.bytes)[njla_idx_];         \
                sp++;                                                     \
                break;                                                    \
            case 0x31:                                                    \
                PUSH_W(((const nj_s8 *)njla_arr_->u.bytes)[njla_idx_]);   \
                break;                                                    \
            case 0x32:                                                    \
                sp->r = (njla_arr_->aflags == NJ_ARRAY_T_REF)             \
                            ? njla_arr_->u.refs[njla_idx_] : NULL;        \
                sp++;                                                     \
                break;                                                    \
            case 0x33:                                                    \
                sp->i = (njla_arr_->aflags == NJ_ARRAY_T_BOOLEAN)         \
                            ? (((nj_u1 *)njla_arr_->u.bytes)[njla_idx_]   \
                                   ? 1 : 0)                               \
                            : (nj_s4)(((nj_s1 *)njla_arr_->u.bytes)       \
                                          [njla_idx_]);                   \
                sp++;                                                     \
                break;                                                    \
            case 0x34:                                                    \
                sp->i = (nj_s4)((nj_u2 *)njla_arr_->u.bytes)[njla_idx_];  \
                sp++;                                                     \
                break;                                                    \
            default:                                                      \
                sp->i = (nj_s4)((nj_s2 *)njla_arr_->u.bytes)[njla_idx_];  \
                sp++;                                                     \
                break;                                                    \
            }                                                             \
            DISPATCH();                                                   \
        }                                                                 \
    }

/* Keep the unary-branch fold when iinc consumes the following iload. */
#define NJ_IINC_LOAD_BODY(V)                                             \
    {                                                                     \
        nj_s4 njil_v_ = (V);                                              \
        if (sp < stack_limit && pc + 3u <= code_len &&                   \
            (nj_u1)(code[pc] - 0x99u) <= 5u) {                            \
            NJ_BRANCH_INT_BODY(njil_v_);                                  \
        }                                                                 \
        sp->i = njil_v_; sp++;                                            \
        DISPATCH();                                                       \
    }

/* `iinc i, c; iload j[; if<cond>]` (also iload_0..3), and `iinc; goto`.
 * Read j after the increment, including when j is the incremented slot. */
#define NJ_IINC_FUSE(I)                                                   \
    if (NJ_FUSION_ALLOWED) {                                               \
        nj_u2 njil_i_ = (I);                                              \
        (void)njil_i_;                                                    \
        if (pc < code_len) {                                              \
            nj_u1 njil_nx_ = code[pc];                                    \
            if (njil_nx_ == 0x15u && pc + 2u <= code_len) {               \
                nj_u2 njil_slot_ = code[pc + 1u];                         \
                pc += 2u;                                                 \
                NJ_IINC_LOAD_BODY(locals[njil_slot_].i);                   \
            } else if ((nj_u1)(njil_nx_ - 0x1au) <= 3u) {                 \
                pc++;                                                     \
                NJ_IINC_LOAD_BODY(locals[njil_nx_ - 0x1au].i);             \
            } else if (njil_nx_ == 0xa7u && pc + 3u <= code_len) {        \
                nj_u4 njig_at_ = pc;                                      \
                nj_s2 njig_off_;                                          \
                pc++;                                                     \
                njig_off_ = S2();                                         \
                pc = (nj_u4)(nj_s4)((nj_s4)njig_at_ + njig_off_);         \
                JUMP_THREAD();                                            \
                DISPATCH();                                               \
            }                                                             \
        }                                                                 \
    }

/* `iadd; istore_k` - both operands are already popped, so the sum goes
 * straight into the local and nothing is pushed back. */
#define NJ_IADD_ISTORE_FUSE(R)                                            \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc < code_len && (nj_u1)(code[pc] - 0x3bu) <= 3u) {           \
            nj_u1 njis_k_ = (nj_u1)(code[pc] - 0x3bu);                    \
            nj_s4 njis_v_ = (R);                                          \
            locals[njis_k_].i = njis_v_;                                  \
            pc++;                                                         \
            if (pc < code_len && code[pc] == (nj_u1)(0x1au + njis_k_)) {  \
                sp->i = njis_v_; sp++;                                    \
                pc++;                                                     \
            }                                                             \
            DISPATCH();                                                   \
        }                                                                 \
    }

/* if_icmp<cond> condition, shared by the standalone handler's semantics and
 * the load+load+branch fold.  A is the deeper operand, B the top one. */
#define NJ_ICMP_TAKEN(OP, A, B)                                           \
    ((OP) == 0x9fu ? ((A) == (B)) :                                       \
     (OP) == 0xa0u ? ((A) != (B)) :                                       \
     (OP) == 0xa1u ? ((A) <  (B)) :                                       \
     (OP) == 0xa2u ? ((A) >= (B)) :                                       \
     (OP) == 0xa3u ? ((A) >  (B)) : ((A) <= (B)))

/*
 * ROUND 3 fusions (r2-gen): the sequences the Minecraft terrain generator,
 * its save serialiser and its chunk rebuilders spend most of their dispatches
 * on (see docs/notes/2026-11-01-minecraft-interp-fusions.md).
 *
 * Same contract as the round 1/2 folds: this only PEEKS at the following
 * bytecodes at run time; nothing is rewritten, so a branch into the middle of
 * a fused sequence still executes it one instruction at a time, and the
 * operand stack, the exception pc and the local writes are exactly what the
 * unfused instructions would have produced.  Every loop below finishes before
 * the single DISPATCH() at the end: DISPATCH() is `continue` in the portable
 * build, so a loop around it would resume the loop instead of the interpreter.
 */

/* `iconst|bipush|sipush; if_icmp<cond>` - the constant is the branch's top
 * operand and never reaches the operand stack; sp[-1] is the deeper one.
 * Branches have no exception path, so the fused site can neither throw nor
 * change the exception pc. */
#define NJ_CONST_BRANCH_FUSE(CONST)                                       \
    if (NJ_FUSION_ALLOWED) {                                              \
        if (pc + 3u <= code_len && (nj_u1)(code[pc] - 0x9fu) <= 5u) {     \
            nj_u4 njcb_at_ = pc;                                          \
            nj_u1 njcb_op_ = code[pc++];                                  \
            nj_s2 njcb_off_ = S2();                                       \
            nj_s4 njcb_a_ = sp[-1].i;                                     \
            if (NJ_ICMP_TAKEN(njcb_op_, njcb_a_, (CONST))) {              \
                pc = (nj_u4)(nj_s4)((nj_s4)njcb_at_ + njcb_off_);         \
                JUMP_THREAD();                                            \
            }                                                             \
            /* The constant is never pushed, so only the deeper operand   \
             * that was already on the stack is popped here. */           \
            sp--;                                                         \
            DISPATCH();                                                   \
        }                                                                 \
    }

/* `iload*; iconst|bipush|sipush; int-arith` - the loaded value is pushed (so a
 * fused idiv/irem by zero still throws with the same operand stack the unfused
 * pair would have had) and the const+arith half goes through the same helper
 * as the round 1 const fold.  Two dispatches become one; the count in the
 * profile was 7.5% of the whole generation stream. */
#define NJ_ILOAD_CONST_ARITH_FUSE(V)                                      \
    if (NJ_FUSION_ALLOWED) {                                              \
        if (pc < code_len) {                                              \
            nj_u1 njic_nx_ = code[pc];                                    \
            nj_s4 njic_c_ = 0;                                            \
            nj_u4 njic_at_ = 0u;                                          \
            int njic_ok_ = 0;                                             \
            if ((nj_u1)(njic_nx_ - 0x02u) <= 6u) {                        \
                njic_c_ = (njic_nx_ == 0x02u) ? -1 : (nj_s4)njic_nx_ - 3; \
                njic_at_ = pc + 1u;                                       \
                njic_ok_ = (njic_at_ < code_len) ? 1 : 0;                 \
            } else if (njic_nx_ == 0x10u && pc + 3u <= code_len) {        \
                njic_c_ = (nj_s4)(nj_s1)code[pc + 1u];                    \
                njic_at_ = pc + 2u;                                       \
                njic_ok_ = 1;                                             \
            } else if (njic_nx_ == 0x11u && pc + 4u <= code_len) {        \
                njic_c_ = (nj_s4)(nj_s2)(((nj_u2)code[pc + 1u] << 8) |    \
                                         (nj_u2)code[pc + 2u]);           \
                njic_at_ = pc + 3u;                                       \
                njic_ok_ = 1;                                             \
            }                                                             \
            if (njic_ok_) {                                               \
                nj_u4 njic_d_ = (nj_u4)code[njic_at_] - 0x60u;            \
                if (njic_d_ < 35u &&                                      \
                    ((NJ_CONST_ARITH_BITS >> njic_d_) & 1u) != 0u) {      \
                    nj_u1 njic_op_ = code[njic_at_];                      \
                    nj_s4 njic_v_ = (V);                                  \
                    pc = njic_at_ + 1u;                                   \
                    sp->i = njic_v_; sp++;                                \
                    if (nj_interp_const_arith(sp, njic_op_, njic_c_) != 0) {\
                        THROW("java/lang/ArithmeticException", "/ by zero");\
                    }                                                     \
                    if (pc < code_len && code[pc] == 0xacu) {             \
                        pc++;                                             \
                        goto do_fused_ireturn;                            \
                    }                                                     \
                    DISPATCH();                                           \
                }                                                         \
            }                                                             \
        }                                                                 \
    }

/* The JVM's float arithmetic opcodes are 0x62 + 4*k (fadd fsub fmul fdiv). */
#define NJ_IS_FARITH(OP)                                                  \
    ((nj_u1)((OP) - 0x62u) <= 12u && (((nj_u1)((OP) - 0x62u)) & 3u) == 0u)

/*
 * Tail of a fused float expression.  R is the value the first fused operation
 * produced and is NOT on the operand stack yet.  It chains further
 * `fadd|fsub|fmul|fdiv` whose second operand is already on the stack (one pop
 * each) - this is `a*b + c` and the Perlin interpolation, which would otherwise
 * be three dispatches each - then either stores the result with `fstore*`,
 * returns it with `freturn`, or pushes it.  The loop is allowed to contain no
 * DISPATCH(), and it does not.
 */
#define NJ_FARITH_TAIL(R)                                                 \
    if (NJ_FUSION_ALLOWED) {                                              \
        float njft_r_ = (R);                                              \
        while (pc < code_len && NJ_IS_FARITH(code[pc])) {                 \
            nj_u1 njft_op_ = code[pc++];                                  \
            /* The previous result is the chain op's top operand (b), the \
             * stack value is the deeper one (a), and the new result      \
             * lands one slot down. */                                    \
            float njft_b_ = njft_r_;                                      \
            sp--;                                                         \
            njft_r_ = nj_interp_farith(njft_op_, sp[0].f, njft_b_);       \
        }                                                                 \
        if (pc + 2u <= code_len && code[pc] == 0x38u) {                   \
            nj_value njft_v_;                                             \
            njft_v_.f = njft_r_;                                          \
            locals[(nj_u2)code[pc + 1u]].bits = njft_v_.bits;             \
            pc += 2u;                                                     \
            DISPATCH();                                                   \
        }                                                                 \
        if (pc < code_len && (nj_u1)(code[pc] - 0x43u) <= 3u) {           \
            nj_value njft_v_;                                             \
            njft_v_.f = njft_r_;                                          \
            locals[code[pc] - 0x43u].bits = njft_v_.bits;                 \
            pc++;                                                         \
            DISPATCH();                                                   \
        }                                                                 \
        if (pc < code_len && code[pc] == 0xaeu) {                         \
            sp->f = njft_r_; sp++;                                        \
            pc++;                                                         \
            goto do_fused_ireturn;                                        \
        }                                                                 \
        sp->f = njft_r_; sp++;                                            \
        DISPATCH();                                                       \
    }

/*
 * `fload*; ...` - the loaded float is consumed by the instruction(s) that
 * follow, so it never reaches the operand stack.  Handles the shapes the
 * Minecraft Perlin code is made of: fload;fload;farith (saves two dispatches),
 * fload;fconst_0/1/2;farith (the interpolation constant, saves two) and
 * fload;farith, where the loaded value is the top operand (saves one).
 */
#define NJ_FLOAD_FUSE(V)                                                  \
    if (NJ_FUSION_ALLOWED) {                                              \
        if (pc < code_len) {                                              \
            nj_u1 njff_nx_ = code[pc];                                    \
            if (njff_nx_ == 0x17u && pc + 3u <= code_len &&               \
                NJ_IS_FARITH(code[pc + 2u])) {                            \
                float njff_v2_ = locals[(nj_u2)code[pc + 1u]].f;          \
                nj_u1 njff_op_ = code[pc + 2u];                           \
                pc += 3u;                                                 \
                NJ_FARITH_TAIL(                                           \
                    nj_interp_farith(njff_op_, (V), njff_v2_));           \
            } else if ((nj_u1)(njff_nx_ - 0x22u) <= 3u &&                 \
                       pc + 2u <= code_len &&                             \
                       NJ_IS_FARITH(code[pc + 1u])) {                     \
                float njff_v2_ = locals[njff_nx_ - 0x22u].f;              \
                nj_u1 njff_op_ = code[pc + 1u];                           \
                pc += 2u;                                                 \
                NJ_FARITH_TAIL(                                           \
                    nj_interp_farith(njff_op_, (V), njff_v2_));           \
            } else if ((njff_nx_ == 0x0bu || njff_nx_ == 0x0cu ||         \
                        njff_nx_ == 0x0du) && pc + 2u <= code_len &&      \
                       NJ_IS_FARITH(code[pc + 1u])) {                     \
                float njff_c_ = (njff_nx_ == 0x0bu) ? 0.0f                \
                                    : (njff_nx_ == 0x0cu) ? 1.0f : 2.0f;  \
                nj_u1 njff_op_ = code[pc + 1u];                           \
                pc += 2u;                                                 \
                NJ_FARITH_TAIL(                                           \
                    nj_interp_farith(njff_op_, (V), njff_c_));            \
            } else if (NJ_IS_FARITH(njff_nx_)) {                          \
                nj_u1 njff_op_ = code[pc++];                              \
                float njff_r_ =                                           \
                    nj_interp_farith(njff_op_, sp[-1].f, (V));            \
                sp--;                                                     \
                NJ_FARITH_TAIL(njff_r_);                                  \
            }                                                             \
        }                                                                 \
    }

/* `iload*; iload*; if_icmp<cond>` - both operands are known, so the branch
 * is decided without ever materialising them on the operand stack. */
#define NJ_ILOAD_ILOAD_ICMP_BODY(A, B, AT)                                \
    {                                                                     \
        nj_u4 njib_at_ = (AT);                                            \
        nj_u1 njib_op_ = code[njib_at_];                                  \
        nj_s4 njib_a_ = (A);                                              \
        nj_s4 njib_b_ = (B);                                              \
        nj_s2 njib_off_;                                                  \
        pc = njib_at_ + 1u;                                               \
        njib_off_ = S2();                                                 \
        if (NJ_ICMP_TAKEN(njib_op_, njib_a_, njib_b_)) {                  \
            pc = (nj_u4)(nj_s4)((nj_s4)njib_at_ + njib_off_);             \
            JUMP_THREAD();                                                \
        }                                                                 \
        DISPATCH();                                                       \
    }

/* `ldc2_w; ladd|lmul` - the constant has just been pushed, so the arithmetic
 * runs straight on it. */
#define NJ_LDC2_LONG_FUSE()                                               \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc < code_len && (nj_u1)(code[pc] - 0x61u) <= 8u &&           \
            (((nj_u1)(code[pc] - 0x61u)) & 3u) == 0u) {                   \
            nj_u1 njl2_op_ = code[pc++];                                  \
            nj_s8 njl2_b_;                                                \
            sp -= 2; njl2_b_ = sp[0].j; sp -= 2;                          \
            if (njl2_op_ == 0x69u) {                                      \
                sp[0].j = (nj_s8)((nj_u8)sp[0].j * (nj_u8)njl2_b_);       \
            } else if (njl2_op_ == 0x65u) {                               \
                sp[0].j = (nj_s8)((nj_u8)sp[0].j - (nj_u8)njl2_b_);       \
            } else {                                                      \
                sp[0].j = (nj_s8)((nj_u8)sp[0].j + (nj_u8)njl2_b_);       \
            }                                                             \
            sp[1].bits = 0u; sp += 2;                                     \
            DISPATCH();                                                   \
        }                                                                 \
    }

/* `lload*; ladd|lsub|lmul` - the loaded long feeds the arithmetic directly. */
#define NJ_LLOAD_LONG_FUSE(VAL)                                           \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc < code_len &&                                              \
            (nj_u1)(code[pc] - 0x61u) <= 8u &&                            \
            (((nj_u1)(code[pc] - 0x61u)) & 3u) == 0u) {                   \
            nj_u1 njll_op_ = code[pc++];                                  \
            nj_s8 njll_b_;                                                \
            sp[0] = (VAL); sp[1].bits = 0u; sp += 2;                      \
            sp -= 2; njll_b_ = sp[0].j; sp -= 2;                          \
            if (njll_op_ == 0x61u) {                                      \
                sp[0].j = (nj_s8)((nj_u8)sp[0].j + (nj_u8)njll_b_);       \
            } else if (njll_op_ == 0x65u) {                               \
                sp[0].j = (nj_s8)((nj_u8)sp[0].j - (nj_u8)njll_b_);       \
            } else {                                                      \
                sp[0].j = (nj_s8)((nj_u8)sp[0].j * (nj_u8)njll_b_);       \
            }                                                             \
            sp[1].bits = 0u; sp += 2;                                     \
            DISPATCH();                                                   \
        }                                                                 \
    }

/* `lconst_0/1; lcmp[; if<cond>]`: retain the existing lcmp/branch
 * fold after consuming lcmp, without materialising the constant's two slots. */
#define NJ_LCONST_CMP_FUSE(V)                                             \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc < code_len && code[pc] == 0x94u &&                         \
            stack_limit - sp >= 2) {                                      \
            nj_s8 njlc_a_ = sp[-2].j;                                     \
            nj_s8 njlc_b_ = (V);                                         \
            pc++;                                                         \
            sp -= 2;                                                      \
            sp->i = njlc_a_ > njlc_b_ ? 1 : (njlc_a_ == njlc_b_ ? 0 : -1);\
            NJ_LCMP_BRANCH_FUSE();                                        \
            sp++;                                                         \
            DISPATCH();                                                   \
        }                                                                 \
    }

/* `lcmp; if<cond>` - the comparison result is consumed by the branch. */
#define NJ_LCMP_BRANCH_FUSE()                                             \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc + 3u <= code_len && code[pc] >= 0x99u &&                   \
            code[pc] <= 0x9eu) {                                          \
            nj_u4 njcb_at_ = pc;                                          \
            nj_s4 njcb_v_ = sp->i;                                        \
            nj_u1 njcb_op_ = code[pc++];                                  \
            nj_s2 njcb_off_ = S2();                                       \
            if (NJ_INT_BRANCH_TAKEN(njcb_op_, njcb_v_)) {                 \
                pc = (nj_u4)(nj_s4)((nj_s4)njcb_at_ + njcb_off_);         \
                JUMP_THREAD();                                            \
            }                                                             \
            DISPATCH();                                                   \
        }                                                                 \
    }

/*
 * `getfield <int>; i2l; lcmp; if<cond>` - the shape a `long` field read in a
 * loop compiles to, and the hottest sequence in the dark title (about 30% of
 * its stream).  The int field is sign-extended to the long that lcmp pops as
 * `b`, so the long below it on the stack is `a`.
 */
#define NJ_GETFIELD_CHAIN_INT()                                           \
    if (NJ_FUSION_ALLOWED) {                                               \
        if (pc + 5u <= code_len && code[pc] == 0x85u &&                   \
            code[pc + 1u] == 0x94u && code[pc + 2u] >= 0x99u &&           \
            code[pc + 2u] <= 0x9eu) {                                     \
            nj_u4 njgc_at_ = pc + 2u;                                     \
            nj_s8 njgc_b_ = (nj_s8)(sp - 1)->i;                           \
            nj_s8 njgc_a_;                                                \
            nj_s4 njgc_c_;                                                \
            nj_u1 njgc_op_;                                               \
            nj_s2 njgc_off_;                                              \
            sp--;                                                         \
            sp -= 2;                                                      \
            njgc_a_ = sp[0].j;                                            \
            /* sp is left where lcmp would have left its result and the    \
             * branch consumes it: exactly TWO slots down, not four.  One  \
             * decrement too many let the operand stack walk below its     \
             * buffer; the digest still matched because the method returned \
             * immediately, and the dark title segfaulted minutes later. */\
            njgc_c_ = (njgc_a_ > njgc_b_)                                 \
                          ? 1 : ((njgc_a_ == njgc_b_) ? 0 : -1);          \
            njgc_op_ = code[njgc_at_];                                    \
            pc = njgc_at_ + 1u;                                           \
            njgc_off_ = S2();                                             \
            if (NJ_INT_BRANCH_TAKEN(njgc_op_, njgc_c_)) {                 \
                pc = (nj_u4)(nj_s4)((nj_s4)njgc_at_ + njgc_off_);         \
                JUMP_THREAD();                                            \
            }                                                             \
            DISPATCH();                                                   \
        }                                                                 \
    }

/* `aload_0; getfield` - the receiver is loaded and immediately consumed, so
 * the push/pop pair and one dispatch disappear.  Only slot 0 is folded: the
 * profile says aload_0 is an order of magnitude hotter than the others and
 * inlining this body four times would cost more in I-cache than it saves. */
#define NJ_ALOAD0_GETFIELD_BODY(R)                                        \
    {                                                                     \
        pc++;                                                             \
        sp->r = (R); sp++;                                                \
        NJ_GETFIELD_BODY(U2(), 0);                                        \
        DISPATCH();                                                       \
    }
#endif

/*
 * `getfield <int>; i2l; lcmp; if<cond>` is the one chain fold that has to
 * live OUTSIDE the NJ_ENABLE_SUPERINSTR block: NJ_GETFIELD_BODY is shared by
 * the plain handler, so it must exist even when the folds are switched off.
 * This indirection keeps the fold itself optional.
 */
#if NJ_ENABLE_SUPERINSTR
#define NJ_GETFIELD_CHAIN_MAYBE() NJ_GETFIELD_CHAIN_INT()
#else
#define NJ_GETFIELD_CHAIN_MAYBE() ((void)0)
#endif

/* A compact switch build has no generic superinstructions. Cache the
 * offset of resolved instance ints for this interpreter activation only.
 * CP tables move during growth, so retain neither a CP entry nor an object.
 * Class + CP index identify the field across calls, zero offset is invalid
 * because instance payloads follow the object header. */
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
typedef struct {
    nj_class *owner;
    nj_u2 index, offset;
} interp_int_field;
#endif

/*
 * The body of `getstatic`/`getfield`, shared by the standalone handler and by
 * the `aload_0; getfield` fold so the two cannot drift apart.  IDX is the
 * constant pool index (already read), IS_STATIC says which of the two opcodes
 * this is.  Ends with the value pushed and without dispatching.
 */
#define NJ_GETFIELD_BODY(IDX, IS_STATIC)                                  \
    {                                                                     \
        /* The index is read ONCE: the call site passes U2(), which        \
         * advances pc, so a second evaluation would resolve a different   \
         * (and in the fold's case, arbitrary) constant pool entry. */     \
        nj_u2 njgf_idx_ = (IDX);                                          \
        nj_cpentry *njgf_e_ = NULL;                                       \
        nj_ref njgf_o_ = NULL;                                            \
        nj_field *njgf_f_;                                                \
        if (!(IS_STATIC)) {                                               \
            njgf_o_ = (--sp)->r;                                          \
            if (!njgf_o_) {                                               \
                THROW("java/lang/NullPointerException", NULL);            \
            }                                                             \
            /*                                                            \
             * The slot that held the receiver is an untyped 8-byte word:  \
             * a malformed Code attribute can leave an int or a float bit  \
             * pattern there and the fetch below has no verifier to stop  \
             * it.  `!obj` is not enough - the fuzzer put 0x56e4 there and  \
             * nj_field_addr_fast() added the field offset to it: a wild   \
             * read, rc 139, no exception, no clue in the log.  The same  \
             * test the invoke path already does turns it into a named     \
             * exception at the instruction that caused it.                \
             */                                                            \
            if (!nj_heap_owns_object_fast(vm, njgf_o_)) {                 \
                THROW("java/lang/VerifyError",                            \
                      "getfield receiver is not an object reference");    \
            }                                                             \
        }                                                                 \
        njgf_e_ = nj_cp_hit(vm, m->owner, njgf_idx_);                     \
        if ((!njgf_e_ &&                                                  \
             (nj_cp_resolve(vm, m->owner, njgf_idx_, &njgf_e_) != NJ_OK ||\
              !njgf_e_)) ||                                               \
            !njgf_e_->target) {                                           \
            if (!vm->exception) {                                         \
                (void)nj_resolve_error(vm);                               \
            }                                                             \
            goto do_unwind;                                               \
        }                                                                 \
        njgf_f_ = (nj_field *)njgf_e_->target;                            \
        if ((IS_STATIC) != (njgf_e_->kind == NJ_LINK_FIELD_STATIC)) {     \
            THROW("java/lang/IncompatibleClassChangeError",               \
                  (IS_STATIC) ? "getstatic names an instance field"       \
                              : "getfield names a static field");         \
        }                                                                 \
        if (njgf_e_->kind == NJ_LINK_FIELD_STATIC) {                      \
            if (!(njgf_f_->owner && njgf_f_->owner->state == NJ_CLASS_READY)) { \
                SAVE();                                                   \
                if (nj_class_init_lazy(vm, njgf_f_->owner) != NJ_OK) {    \
                    if (!vm->exception) {                                 \
                        (void)nj_throw(vm, "java/lang/NoClassDefFoundError", \
                                       njgf_f_->owner->name);             \
                    }                                                     \
                    goto do_unwind;                                       \
                }                                                         \
            }                                                             \
        }                                                                 \
        switch (njgf_f_->ptype) {                                         \
        case NJ_PT_LONG:                                                  \
            sp[0].j = nj_field_read_long_fast(vm, njgf_o_, njgf_f_);      \
            sp[1].bits = 0u; sp += 2;                                     \
            break;                                                        \
        case NJ_PT_DOUBLE:                                                \
            sp[0].j =                                                     \
                (nj_s8)nj_field_read_bits64_fast(vm, njgf_o_, njgf_f_);   \
            sp[1].bits = 0u; sp += 2;                                     \
            break;                                                        \
        case NJ_PT_FLOAT:                                                 \
            sp->i =                                                       \
                (nj_s4)nj_field_read_bits32_fast(vm, njgf_o_, njgf_f_);   \
            sp++;                                                         \
            break;                                                        \
        case NJ_PT_OBJECT:                                                \
            sp->r = nj_field_read_ref_fast(vm, njgf_o_, njgf_f_);         \
            sp++;                                                         \
            break;                                                        \
        default:                                                          \
            sp->i = nj_field_read_int_fast(vm, njgf_o_, njgf_f_);         \
            sp++;                                                         \
            NJ_GETFIELD_CHAIN_MAYBE();                                    \
            break;                                                        \
        }                                                                 \
    }

/*
 * The type name to print for a receiver whose class is unknown.
 *
 * An array that a NATIVE created has no class at all: nj_new_array() is called
 * with a NULL class by String.getBytes(), by StringBuilder's buffer and by
 * the on-screen keypad's flag array, and only the interpreter's own `newarray`
 * gives an array a class.  Dispatching an instance method on such an array
 * therefore has to end in a named exception, not in a null dereference: the
 * error path builds "X does not implement Y" from the receiver's class, and
 * with no class that message cannot be built.
 *
 * The UC browser title is what found this.  It calls String.length() on an
 * int[] - the emulator answers "NoSuchMethodError: [I does not implement
 * java/lang/String.length", which is right - and then on a byte[] that
 * String.getBytes() had just made, where the same code path dereferenced a
 * NULL class and killed the emulator with SIGSEGV.  A phone answers both
 * calls the same way, so the second one must not be fatal either.
 *
 * The array's element kind is enough to name it ("[B", "[Z", ...), and it is
 * the same name the interpreter's `newarray` would have produced.
 */
static const char *nj_recv_type_name(const nj_object *o, char *buf, nj_u4 buflen)
{
    static const char prims[] = "ZBCSIJFD";   /* const: .rodata, no RAM */
    nj_u4 k;

    if (o && o->cls && o->cls->name) {
        return o->cls->name;
    }
    if (o && o->kind == NJ_OBJ_ARRAY && buflen >= 3u) {
        k = o->aflags;
        buf[0] = '[';
        buf[1] = (k >= 1u && k <= 8u) ? prims[k - 1u] : '?';
        buf[2] = '\0';
        return buf;
    }
    if (buflen >= 2u) {
        buf[0] = '?';
        buf[1] = '\0';
    }
    return "?";
}

#if NJ_ENABLE_JIT && NJ_JIT_HOST_SUPPORTED
/* Out-of-line JIT probe/execute loop so replicated DISPATCH() paths and
 * nj_interp_run register allocation stay compact on embedded I-caches. */
static inline int interp_try_jit(
    nj_vm *vm, nj_frame *fr, const nj_method *m,
    nj_u4 *pc_p, nj_value **sp_p, nj_u4 *quantum_p,
    nj_u4 *insns_p, nj_u4 *probe_mask_p)
{
    const nj_u1 *code = m->code;
    nj_u4 code_len = m->code_len;
    nj_u4 pc = *pc_p;
    nj_value *sp = *sp_p;
    nj_u4 quantum = *quantum_p;
    nj_jit_ticket ticket;

    while (pc < code_len && nj_jit_opcode_candidate(code[pc]) &&
           nj_jit_probe(vm, fr, pc, sp, quantum, &ticket)) {
        nj_u4 n;
        fr->pc = pc;
        fr->sp = sp;
        if (*insns_p) {
            vm->insns += (nj_u8)*insns_p;
            *insns_p = 0u;
        }
        n = nj_jit_execute(vm, fr, &pc, &sp, quantum, &ticket);
        if (!n) {
            *probe_mask_p = nj_jit_method_probe_mask(vm, m);
            break;
        }
        *insns_p += n;
        quantum -= n;
        if (quantum == 0u) {
            fr->pc = pc;
            fr->sp = sp;
            vm->insns += (nj_u8)*insns_p;
            *insns_p = 0u;
            *pc_p = pc;
            *sp_p = sp;
            *quantum_p = 0u;
            return 1;
        }
    }
    *pc_p = pc;
    *sp_p = sp;
    *quantum_p = quantum;
    return 0;
}
#endif

#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
#include "nj_interp_loop.h"
#endif

nj_status nj_interp_run(nj_vm *vm, nj_thread *th, int stop_depth)
{
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
    const nj_method *loop_method = NULL;
    nj_u4 loop_pc = 0, visits = 0;
#endif
    nj_frame *fr;
    nj_method *m;
    const nj_u1 *code;
    nj_u4 code_len;
    nj_value *locals;
    nj_value *stack;
    nj_value *sp;
    nj_u4 pc;
    nj_u4 quantum = (nj_u4)NJ_SCHED_QUANTUM;
    const char *throw_cls = NULL, *throw_msg = NULL;
    nj_value *stack_limit;   /* cached fr->stack_limit; refreshed by RELOAD() */
    nj_u4 insns_ = 0u;       /* bytecodes dispatched by this activation */
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
    interp_int_field int_fields[8] = {{0}};
    /* Only cache 32-bit numeric constants. Strings and classes require the
     * resolver and GC ownership. A switch of caller cannot reuse its index. */
    struct { nj_class *owner; nj_u4 bits; nj_u2 index; } numbers[4] = {{0}};
#endif

    if (!vm || !th) {
        return NJ_ERR;
    }
    if (th->nframes <= stop_depth) {
        return NJ_OK;
    }

    fr = &th->frames[th->nframes - 1];
    m = fr->m;
    code = m->code;
    code_len = m->code_len;
    locals = fr->locals;
    stack = fr->stack;
    sp = fr->sp;
    pc = fr->pc;
    stack_limit = fr->stack_limit;

    if (!code) {
        return NJ_ERR_HALT;   /* a native frame never enters the interpreter */
    }

/* ---- operand decoding (textual: these expand inside nj_exec only) ---- */
#define U1()  (code[pc++])
#define S1()  ((nj_s1)code[pc++])
#define U2()  (pc += 2u, (nj_u2)(((nj_u2)code[pc - 2u] << 8) | \
                                 (nj_u2)code[pc - 1u]))
#define S2()  ((nj_s2)U2())
#define S4()  (pc += 4u, (nj_s4)(((nj_u4)code[pc - 4u] << 24) |   \
                                 ((nj_u4)code[pc - 3u] << 16) |   \
                                 ((nj_u4)code[pc - 2u] << 8)  |   \
                                 (nj_u4)code[pc - 1u]))
/*
 * Branch offsets in a class file are relative to the address of the BRANCH
 * OPCODE, not to the pc after its operands.  All relative jumps therefore go
 * through op_pc, which the dispatch loop records before fetching the opcode.
 *
 * JUMP THREADING
 *
 * J2ME obfuscators and javac both leave long chains of `goto` between the
 * branch that decided something and the code that does it: `ifeq L1` where L1
 * is itself `goto L2` is a dispatch, a fetch, a quantum tick and an indirect
 * branch spent on moving pc.  When a jump lands on an unconditional goto, the
 * jump is followed here instead - up to NJ_JT_HOPS per dispatch - so a chain
 * costs one dispatch instead of one per link.  The chain is never rewritten
 * and no bytecode is patched, so a branch into the middle of a chain still
 * behaves exactly as before.
 *
 * The hop limit bounds the time spent between quantum checks: `goto` to itself
 * is an infinite loop, and without the limit it would spin here forever
 * instead of yielding the thread.  With NJ_ENABLE_JUMP_THREADING 0 the macro
 * is a no-op and this is exactly the interpreter that was measured before.
 *
 * pc is always in its "next instruction" state between dispatches, and the
 * next fetch re-records op_pc, so following a chain cannot leave op_pc stale
 * for the instruction that is finally dispatched.
 */
#if NJ_ENABLE_JUMP_THREADING
#define NJ_JT_HOPS 8
#define JUMP_THREAD() do {                                             \
        int _jt;                                                       \
        for (_jt = 0; _jt < NJ_JT_HOPS && pc < code_len; _jt++) {      \
            nj_u4 _at = pc;                                            \
            nj_u1 _jop = code[_at];                                    \
            nj_s4 _rel;                                                \
            if (_jop == 0xa7) {                                        \
                if (_at + 3u > code_len) break;                        \
                _rel = (nj_s2)(((nj_u2)code[_at + 1u] << 8) |          \
                               (nj_u2)code[_at + 2u]);                 \
            } else if (_jop == 0xc8) {                                 \
                if (_at + 5u > code_len) break;                        \
                _rel = (nj_s4)(((nj_u4)code[_at + 1u] << 24) |         \
                               ((nj_u4)code[_at + 2u] << 16) |         \
                               ((nj_u4)code[_at + 3u] << 8)  |         \
                               (nj_u4)code[_at + 4u]);                 \
            } else {                                                   \
                break;                                                 \
            }                                                          \
            pc = (nj_u4)((nj_s4)_at + _rel);                           \
        }                                                              \
    } while (0)
#else
#define JUMP_THREAD() ((void)0)
#endif

#define JMP(o)      do {                                               \
        pc = (nj_u4)(nj_s4)((nj_s4)op_pc + (nj_s2)(o));                \
        JUMP_THREAD();                                                 \
    } while (0)
#define JUMP_ABS(a) do { pc = (nj_u4)(a); JUMP_THREAD(); } while (0)

/*
 * vm->insns counts every dispatched bytecode and is read by nj_vm_stats().
 * Bumping it once per instruction is a load/add/store on the hottest path in
 * the runtime; the count is accumulated in a local instead and folded back
 * whenever the frame is saved, which every exit from the dispatch loop does.
 * A caller that can observe vm->insns (stats are read between nj_exec calls,
 * never from inside the loop) therefore always sees the exact count.
 */
#define INSN_FLUSH() do { vm->insns += (nj_u8)insns_; insns_ = 0u; } while (0)
#define SAVE() do { fr->pc = pc; fr->sp = sp; INSN_FLUSH(); } while (0)
#define RELOAD() do {                                                  \
        fr = &th->frames[th->nframes - 1];                             \
        m = fr->m;                                                     \
        code = m->code;                                                \
        code_len = m->code_len;                                        \
        locals = fr->locals;                                           \
        stack = fr->stack;                                             \
        stack_limit = fr->stack_limit;                                 \
        sp = fr->sp;                                                   \
        pc = fr->pc;                                                   \
        NJ_JIT_REFRESH();                                              \
    } while (0)

/*
 * pc lives in a local and is written back to the frame only by SAVE(), which
 * is called around calls.  A throw therefore used to leave fr->pc holding the
 * last SAVED value - 0 for a frame that had just been entered - so anything
 * asking "which instruction threw?" was answered with the method's first
 * byte.  Sync it here, where the true pc is still in scope.
 */
#define THROW(cls, msg) do {                                           \
        throw_cls = (cls);                                             \
        throw_msg = (msg);                                             \
        goto do_throw_err;                                             \
    } while (0)

#define PUSH_W(w) do { sp->j = (w); (sp + 1)->bits = 0u; sp += 2; } while (0)

#define CHECK_QUANTUM() do {                                           \
        if (--quantum == 0u) {                                         \
            goto yield_quantum;                                        \
        }                                                              \
    } while (0)

    /*
     * REPLICATED DISPATCH, converted one opcode at a time.
     *
     * A converted handler ends with DISPATCH(), which fetches the next opcode
     * and branches through nj_dispatch[] itself, so the indirect branch is
     * PREDICTED PER HANDLER rather than at one shared site.  That is the whole
     * point of the technique; a shared `goto` after the switch would be one
     * branch however many times the source repeats it.
     *
     * A handler that has NOT been converted has no L_ label, its entry in the
     * table points at L_haveop, and it runs through the switch exactly as
     * before - with the opcode ALREADY FETCHED by the previous handler's
     * DISPATCH().
     * The two kinds coexist, which is what makes this incremental; today 198 of
     * the 256 table slots are converted.  The eight left are the ones that do
     * not end in a dispatchable `break`: `athrow` always unwinds, and
     * `breakpoint`, `impdep1`, `impdep2` and the unused encodings 0xcb-0xfd
     * only ever reach the switch's `default:`, which throws VerifyError.
     * After every conversion the benchmark must still print
     *
     *     BENCH sum=-136042548 s=5
     *
     * which is the only cheap instrument that can tell a correct conversion
     * from a subtle one.  The bytecode total is NOT such an instrument: a
     * fused pair runs two instructions and counts one, so the number moves
     * with every fusion - 105,717,067 with just the old const+iand case,
     * 89,716,784 with the four families below (raw stream: 112,117,067).  For
     * the same reason a wrong fused branch can leave `BENCH sum` intact; the
     * oracle for the fused paths is tools/check_superinstr_digest.sh, which
     * compares per-category hashes with the same code on a desktop JVM.
     *
     * The invoke family (0xb6-0xb9) sits behind one label because it always
     * shared one case body - which is exactly why it was the last thing
     * converted.  Interleaved A/B against the unconverted build measured it
     * NEUTRAL, not faster: 40 samples on the synthetic benchmark gave
     * min 0.179 vs 0.180 s and identical medians and means, and 300 frames of
     * vnes gave 0.112 vs 0.112 s.  It is kept because it completes the
     * conversion without costing anything, NOT because a speedup was
     * demonstrated - there is none to show on either instrument.
     */
#if NJ_ENABLE_JIT && NJ_JIT_HOST_SUPPORTED
    /* Refresh the conservative PC mask when execution changes frames. */
    nj_u4 jit_probe_mask = nj_jit_method_probe_mask(vm, m);
#endif

    for (;;) {
        nj_u1 op;
        nj_u4 op_pc;

    /*
     * NJ_FETCH_OP is shared by the loop entry, threaded handlers and the
     * probe path. Opcodes without a label reach the switch through L_haveop
     * with their opcode already fetched. A second fetch there would skip
     * the opcode and dispatch its first operand instead.
     */
    /*
     * Computed goto is a GCC/Clang extension, and this project builds for
     * ESP32 (xtensa and riscv), Cortex-M and three Android ABIs as well as the
     * host.  So the threaded dispatch is OPT-IN per compiler and the portable
     * switch remains the fallback: with NJ_THREADED_DISPATCH 0, DISPATCH() is
     * just `continue`, the table is not referenced, and the interpreter is
     * exactly what it was.  A port to a compiler without the extension loses
     * speed, not correctness.
     *
     * static const, so the table is placed in .data.rel.ro and read-only after
     * relocation - the same rule every other table here follows.
     */
#if NJ_THREADED_DISPATCH
    __extension__ static const void *const nj_dispatch[256] = {
        &&L_0x00,
        &&L_0x01,
        &&L_0x02,
        &&L_0x03,
        &&L_0x03,
        &&L_0x03,
        &&L_0x03,
        &&L_0x03,
        &&L_0x03,
        &&L_0x09,
        &&L_0x0a,
        &&L_0x0b,
        &&L_0x0c,
        &&L_0x0d,
        &&L_0x0e,
        &&L_0x0f,
        &&L_0x10,
        &&L_0x11,
        &&L_0x12,
        &&L_0x12,
        &&L_0x14,
        &&L_0x15,
        &&L_0x16,
        &&L_0x17,
        &&L_0x18,
        &&L_0x19,
        &&L_0x1a,
        &&L_0x1a,
        &&L_0x1a,
        &&L_0x1a,
        &&L_0x1e,
        &&L_0x1e,
        &&L_0x1e,
        &&L_0x1e,
        &&L_0x22,
        &&L_0x22,
        &&L_0x22,
        &&L_0x22,
        &&L_0x26,
        &&L_0x26,
        &&L_0x26,
        &&L_0x26,
        &&L_0x2a,
        &&L_0x2a,
        &&L_0x2a,
        &&L_0x2a,
        &&L_0x2e,
        &&L_0x2f,
        &&L_0x30,
        &&L_0x31,
        &&L_0x32,
        &&L_0x33,
        &&L_0x34,
        &&L_0x35,
        &&L_0x36,
        &&L_0x37,
        &&L_0x38,
        &&L_0x39,
        &&L_0x3a,
        &&L_0x3b,
        &&L_0x3b,
        &&L_0x3b,
        &&L_0x3b,
        &&L_0x3f,
        &&L_0x3f,
        &&L_0x3f,
        &&L_0x3f,
        &&L_0x43,
        &&L_0x43,
        &&L_0x43,
        &&L_0x43,
        &&L_0x47,
        &&L_0x47,
        &&L_0x47,
        &&L_0x47,
        &&L_0x4b,
        &&L_0x4b,
        &&L_0x4b,
        &&L_0x4b,
        &&L_0x4f,
        &&L_0x50,
        &&L_0x4f,
        &&L_0x52,
        &&L_0x53,
        &&L_0x4f,
        &&L_0x4f,
        &&L_0x4f,
        &&L_0x57,
        &&L_0x58,
        &&L_0x59,
        &&L_0x5a,
        &&L_0x5b,
        &&L_0x5c,
        &&L_0x5d,
        &&L_0x5e,
        &&L_0x5f,
        &&L_0x60,
        &&L_0x61,
        &&L_0x62,
        &&L_0x63,
        &&L_0x64,
        &&L_0x65,
        &&L_0x66,
        &&L_0x67,
        &&L_0x68,
        &&L_0x69,
        &&L_0x6a,
        &&L_0x6b,
        &&L_0x6c,
        &&L_0x6d,
        &&L_0x6e,
        &&L_0x6f,
        &&L_0x70,
        &&L_0x71,
        &&L_0x72,
        &&L_0x73,
        &&L_0x74,
        &&L_0x75,
        &&L_0x76,
        &&L_0x77,
        &&L_0x78,
        &&L_0x79,
        &&L_0x7a,
        &&L_0x7b,
        &&L_0x7c,
        &&L_0x7d,
        &&L_0x7e,
        &&L_0x7f,
        &&L_0x80,
        &&L_0x81,
        &&L_0x82,
        &&L_0x83,
        &&L_0x84,
        &&L_0x85,
        &&L_0x86,
        &&L_0x87,
        &&L_0x88,
        &&L_0x89,
        &&L_0x8a,
        &&L_0x8b,
        &&L_0x8c,
        &&L_0x8d,
        &&L_0x8e,
        &&L_0x8f,
        &&L_0x90,
        &&L_0x91,
        &&L_0x92,
        &&L_0x93,
        &&L_0x94,
        &&L_0x95,
        &&L_0x95,
        &&L_0x97,
        &&L_0x97,
        &&L_0x99,
        &&L_0x9a,
        &&L_0x9b,
        &&L_0x9c,
        &&L_0x9d,
        &&L_0x9e,
        &&L_0x9f,
        &&L_0x9f,
        &&L_0x9f,
        &&L_0x9f,
        &&L_0x9f,
        &&L_0x9f,
        &&L_0xa5,
        &&L_0xa6,
        &&L_0xa7,
        &&L_0xa8,
        &&L_0xa9,
        &&L_0xaa,
        &&L_0xab,
        &&L_0xac,
        &&L_0xad,
        &&L_0xac,
        &&L_0xad,
        &&L_0xb0,
        &&L_0xb1,
        &&L_0xb2,
        &&L_haveop,
        &&L_0xb2,
        &&L_haveop,
        &&L_invoke,
        &&L_invoke,
        &&L_invoke,
        &&L_invoke,
        &&L_haveop,
        &&L_0xbb,
        &&L_0xbc,
        &&L_0xbd,
        &&L_0xbe,
        &&L_haveop,
        &&L_0xc0,
        &&L_0xc1,
        &&L_0xc2,
        &&L_0xc3,
        &&L_0xc4,
        &&L_0xc5,
        &&L_0xc6,
        &&L_0xc7,
        &&L_0xc8,
        &&L_0xc9,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
        &&L_haveop,
    };
    (void)nj_dispatch;      /* referenced once any opcode is converted */
#endif

/* Probe is metadata-only: cold/refused sites do not publish the frame. SAVE
 * remains mandatory before compilation/port callbacks and native execution.
 * Leaf blocks cannot allocate/call/throw, so an unsuccessful following probe
 * can continue interpreting with pc/sp in registers until the next safepoint. */
#if NJ_ENABLE_JIT && NJ_JIT_HOST_SUPPORTED
#define NJ_TRY_JIT() do {                                              \
        if (vm->jit && interp_try_jit(vm, fr, m, &pc, &sp, &quantum,   \
                                      &insns_, &jit_probe_mask)) {     \
            return NJ_ERR_YIELD;                                       \
        }                                                              \
    } while (0)
/* Probe frame entries and potential block boundaries. During allocation
 * backoff the mask admits only PCs that may have surviving native code.
 * Native exits probe inside NJ_TRY_JIT, including capacity-split continuations. */
#define NJ_JIT_REFRESH() do {                                           \
        if (vm->jit_probe_full &&                                        \
            ((m)->jit_flags & NJ_METHOD_JIT_ADMITTED) != 0u) {           \
            jit_probe_mask = 0xffffffffu;                               \
        } else if (!vm->jit ||                                          \
                   (m)->code_len < (nj_u4)NJ_JIT_MIN_METHOD_BYTECODES) { \
            jit_probe_mask = 0u;                                        \
        } else {                                                        \
            jit_probe_mask = nj_jit_method_probe_mask(vm, m);           \
        }                                                               \
    } while (0)
/* op still names the handler we are leaving. Test it before fetching the
 * successor, so normal dispatch carries no per-opcode probe state. Include
 * method entry for branches folded into a load/compare handler. */
#define NJ_JIT_AT_BOUNDARY()                                            \
    (jit_probe_mask && (pc == 0u || nj_jit_probe_boundary(op)))
#define NJ_PROBE_PC() do {                                              \
        if ((jit_probe_mask & ((nj_u4)1u << (pc & 31u))) && vm->jit &&  \
            pc < code_len && nj_jit_opcode_candidate(code[pc])) {       \
            NJ_TRY_JIT();                                               \
        }                                                               \
    } while (0)
#else
#define NJ_JIT_REFRESH() ((void)0)
#define NJ_JIT_AT_BOUNDARY() 0
#define NJ_PROBE_PC() ((void)0)
#endif
#if defined(__clang__) || (defined(__GNUC__) && (__GNUC__ > 4 || (__GNUC__ == 4 && __GNUC_MINOR__ >= 6)))
#define NJ_PEDANTIC_PUSH _Pragma("GCC diagnostic push") _Pragma("GCC diagnostic ignored \"-Wpedantic\"")
#define NJ_PEDANTIC_POP  _Pragma("GCC diagnostic pop")
#else
#define NJ_PEDANTIC_PUSH
#define NJ_PEDANTIC_POP
#endif

#define NJ_FETCH_OP() do {                                             \
        if (pc >= code_len) {                                          \
            goto invalid_pc;                                           \
        }                                                              \
        /*
         * The operand stack is bounded by THIS FRAME's max_stack, not just by
         * the end of the thread stack.  A method that pushes past its own
         * max_stack used to walk into the next frame's slots: bounded only by
         * stack_end, a frame in the middle of the thread stack could overwrite
         * its neighbour, and with a corrupted class file that is a pointer read
         * out of class bytes and dereferenced - the fuzzer produced
         * obj=0x4e4a484800010000, which is the ASCII "NJHH".
         *
         * The check sits next to the pc bound that was already here, so it is
         * one more compare on a path that already had one.  Without a verifier
         * this is what stands between a malformed JAR and memory corruption,
         * and a loud VerifyError is the outcome this project wants.
         */                                                             \
        if (sp > stack_limit) {                                        \
            goto stack_overflow;                                       \
        }                                                              \
        NJ_PEDANTIC_PUSH                                               \
        op_pc = pc;                                                    \
        op = code[pc++];                                               \
        NJ_PEDANTIC_POP                                                \
        (void)op_pc;                                                   \
        insns_++;                                                      \
    } while (0)

    /*
     * A converted handler's exit.  It does everything the loop top did - the
     * quantum check, the bounds check, the counter - and then branches through
     * the table from ITS OWN site, which is the point of the exercise.
     */
#if NJ_THREADED_DISPATCH
#define NJ_GOTO_HANDLER() do {                                         \
        NJ_PEDANTIC_PUSH                                               \
        goto *nj_dispatch[op];                                         \
        NJ_PEDANTIC_POP                                                \
    } while (0)
#define DISPATCH() do {                                                \
        CHECK_QUANTUM();                                               \
        if (NJ_JIT_AT_BOUNDARY()) goto L_probe;                        \
        NJ_FETCH_OP();                                                 \
        NJ_GOTO_HANDLER();                                             \
    } while (0)
#else
/* The portable loop can share the fetch, including its trace hook. */
#define DISPATCH() { CHECK_QUANTUM();                                  \
        if (!NJ_JIT_AT_BOUNDARY()) goto L_fetch;                        \
        continue; }
#endif
        /* Frame entry, exception recovery and switch fall-through. */
        NJ_PROBE_PC();
#if !NJ_THREADED_DISPATCH
    L_fetch:
#endif
        NJ_FETCH_OP();
#if NJ_ENABLE_DEBUG
        if (vm->trace) {
            nj_trace_step(vm, m, pc, (nj_u4)(sp - stack), locals, stack, sp);
        }
#endif
#if NJ_THREADED_DISPATCH
        goto L_haveop;
    L_probe:
        NJ_PROBE_PC();
        NJ_FETCH_OP();
        NJ_GOTO_HANDLER();
    L_haveop:
#endif
        switch (op) {

        /* ================= constants ================= */
        L_0x00: case 0x00: DISPATCH();                                  /* nop */
        L_0x01: case 0x01: sp->r = NULL; sp++; DISPATCH();              /* aconst_null */
        L_0x02: case 0x02:                               /* iconst_m1 */
#if NJ_ENABLE_SUPERINSTR
            NJ_CONST_BRANCH_FUSE(-1);
            NJ_CONST_ARITH_FUSE(-1);
#endif
            sp->i = -1; sp++; DISPATCH();
        L_0x03: case 0x03: case 0x04: case 0x05:
        case 0x06: case 0x07: case 0x08:                   /* iconst_0..5 */
#if NJ_ENABLE_SUPERINSTR
            NJ_CONST_BRANCH_FUSE((nj_s4)op - 3);
            NJ_CONST_ARITH_FUSE((nj_s4)op - 3);
#endif
            sp->i = (nj_s4)op - 3; sp++; DISPATCH();
        L_0x09: case 0x09:                                            /* lconst_0 */
#if NJ_ENABLE_SUPERINSTR
            NJ_LCONST_CMP_FUSE(0);
#endif
            PUSH_W(0); DISPATCH();
        L_0x0a: case 0x0a:                                            /* lconst_1 */
#if NJ_ENABLE_SUPERINSTR
            NJ_LCONST_CMP_FUSE(1);
#endif
            PUSH_W(1); DISPATCH();
        L_0x0b: case 0x0b: sp->f = 0.0f; sp++; DISPATCH();
        L_0x0c: case 0x0c: sp->f = 1.0f; sp++; DISPATCH();
        L_0x0d: case 0x0d: sp->f = 2.0f; sp++; DISPATCH();
        L_0x0e: case 0x0e: PUSH_W(0); DISPATCH();                       /* dconst_0 */
        L_0x0f: case 0x0f: sp[0].d = 1.0; sp[1].bits = 0u;
                   sp += 2; DISPATCH();                       /* dconst_1 */
        /* SUPERINSTRUCTION: push-constant followed by iand.  The benchmark's
         * inner loop does it four times per iteration (sipush 255, sipush 511,
         * bipush 127, ldc 65535 - every one followed by iand), and it is what a
         * mask does in any game: clamp to a power of two minus one.
         *
         * FUSED AT DISPATCH TIME, NOT BY REWRITING THE BYTECODE.  Rewriting
         * needs every branch target checked, because a jump landing on the
         * second half of a pair would run it without the first - a small
         * verifier's worth of work and a real hazard.  Peeking here has neither
         * problem: pc advances normally, a branch onto either instruction still
         * does the right thing, and the fused path's peak stack depth is the
         * same as the unfused one, so stack_limit stays valid. */
        L_0x10: case 0x10: {                     /* bipush [+ int-arith] */
            nj_s4 v = S1();
#if NJ_ENABLE_SUPERINSTR
            NJ_CONST_BRANCH_FUSE(v);
            NJ_CONST_ARITH_FUSE(v);
#endif
            sp->i = v; sp++; DISPATCH(); }
        L_0x11: case 0x11: {                     /* sipush [+ int-arith] */
            nj_s4 v = S2();
#if NJ_ENABLE_SUPERINSTR
            NJ_CONST_BRANCH_FUSE(v);
            NJ_CONST_ARITH_FUSE(v);
#endif
            sp->i = v; sp++; DISPATCH(); }
        L_0x12: case 0x12: case 0x13: {                            /* ldc / ldc_w */
            nj_u2 idx = (op == 0x12) ? (nj_u2)U1() : U2();
            nj_value cst[2];
            nj_ref sr = NULL;
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
            unsigned slot = idx & 3u;
            if (numbers[slot].owner == m->owner && numbers[slot].index == idx && idx) {
                sp->bits = numbers[slot].bits;
                sp++;
                DISPATCH();
            }
#endif
            int k = nj_cp_const(vm, m->owner, idx, 1, cst, &sr);
            if (k < 0) {
                THROW("java/lang/VerifyError", "bad ldc operand");
            }
#if NJ_ENABLE_SUPERINSTR
            /*
             * Only an INTEGER constant may be folded: a float constant has the
             * same shape in cst[0], and treating its bits as an int would turn
             * `ldc 1.0f; iadd` into integer arithmetic.  nj_cp_const does not
             * report the tag, so read the raw cp_info word here: its low nibble
             * is the tag (the private NJ_CP_TAG in nj_class.c, which is why the
             * mask is written out rather than named).
             */
            if (k == 0 && (nj_u1)(m->owner->cp_info[idx] & 0xFu) == NJ_CP_INTEGER) {
                NJ_CONST_ARITH_FUSE(cst[0].i);
            }
#endif
            if (k == 1) {
                sp->r = sr;
            } else {
                sp->bits = cst[0].bits;   /* int or float: one slot */
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
                numbers[slot].owner = m->owner;
                numbers[slot].index = idx;
                numbers[slot].bits = cst[0].bits;
#endif
            }
            sp++;
            DISPATCH();
        }
        L_0x14: case 0x14: {                                       /* ldc2_w */
            nj_u2 idx = U2();
            nj_value cst[2];
            nj_ref sr = NULL;
            if (nj_cp_const(vm, m->owner, idx, 0, cst, &sr) < 0) {
                THROW("java/lang/VerifyError", "bad ldc2_w operand");
            }
            sp[0] = cst[0];
            sp[1].bits = 0u;
            sp += 2;
#if NJ_ENABLE_SUPERINSTR
            NJ_LDC2_LONG_FUSE();
#endif
            DISPATCH();
        }

        /* ================= loads ================= */
        L_0x15: case 0x15: { nj_u2 i = (nj_u2)U1();
            nj_s4 v_ = locals[i].i;
#if NJ_ENABLE_SUPERINSTR
            NJ_ILOAD_CONST_ARITH_FUSE(v_);
            NJ_ILOAD_FUSE(v_);
#endif
            sp->i = v_; sp++; DISPATCH(); }
        L_0x16: case 0x16: { nj_u2 i = (nj_u2)U1();
#if NJ_ENABLE_SUPERINSTR
            NJ_LLOAD_LONG_FUSE(locals[i]);
#endif
            sp[0] = locals[i]; sp[1].bits=0u; sp+=2; DISPATCH(); }
        L_0x17: case 0x17: { nj_u2 i = (nj_u2)U1();
#if NJ_ENABLE_SUPERINSTR
            NJ_FLOAD_FUSE(locals[i].f);
#endif
            sp->bits = locals[i].bits; sp++; DISPATCH(); }
        L_0x18: case 0x18: { nj_u2 i = (nj_u2)U1(); sp[0] = locals[i]; sp[1].bits=0u; sp+=2; DISPATCH(); }
        L_0x19: case 0x19: { nj_u2 i = (nj_u2)U1();
            nj_ref r_ = locals[i].r;
#if NJ_ENABLE_SUPERINSTR
            NJ_ALOAD_FUSE(r_);
#endif
            sp->r = r_; sp++; DISPATCH(); }
        L_0x1a: case 0x1a: case 0x1b: case 0x1c: case 0x1d:  /* iload_0..3 */
            {
                nj_s4 v_ = locals[op - 0x1a].i;
#if NJ_ENABLE_SUPERINSTR
                NJ_ILOAD_CONST_ARITH_FUSE(v_);
                NJ_ILOAD_FUSE(v_);
#endif
                sp->i = v_; sp++; DISPATCH();
            }
        L_0x1e: case 0x1e: case 0x1f: case 0x20: case 0x21:  /* lload_0..3 */
#if NJ_ENABLE_SUPERINSTR
            NJ_LLOAD_LONG_FUSE(locals[op - 0x1eu]);
#endif
            sp[0] = locals[op - 0x1e]; sp[1].bits = 0u; sp += 2; DISPATCH();
        L_0x22: case 0x22: case 0x23: case 0x24: case 0x25:        /* fload_0..3 */
#if NJ_ENABLE_SUPERINSTR
            NJ_FLOAD_FUSE(locals[op - 0x22].f);
#endif
            sp->bits = locals[op - 0x22].bits; sp++; DISPATCH();
        L_0x26: case 0x26: case 0x27: case 0x28: case 0x29:        /* dload_0..3 */
            sp[0] = locals[op - 0x26]; sp[1].bits = 0u; sp += 2; DISPATCH();
        L_0x2a: case 0x2a: case 0x2b: case 0x2c: case 0x2d:        /* aload_0..3 */
            {
                nj_ref r_ = locals[op - 0x2a].r;
#if NJ_ENABLE_SUPERINSTR
                NJ_ALOAD_FUSE(r_);
#endif
                sp->r = r_; sp++;
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
                /* Direct dispatch without rewriting the class. Keep the
                 * second exception PC, stack check and scheduler tick. */
                if (pc < code_len && code[pc] == 0xb4u
#if NJ_ENABLE_DEBUG
                    && !vm->trace
#endif
                ) {
                    CHECK_QUANTUM();
                    NJ_FETCH_OP();
                    goto L_0xb2;
                }
#endif
                DISPATCH();
            }

        /* ================= array loads ================= */
#define ARRAY_HEAD()                                                   \
        nj_s4 idx_ = (--sp)->i;                                        \
        nj_ref arr_ = (--sp)->r;                                       \
        if (!arr_) { THROW("java/lang/NullPointerException", NULL); }  \
        if (!nj_heap_owns_object_fast(vm, arr_)) {                      \
            THROW("java/lang/VerifyError",                             \
                  "array reference is not an object reference");       \
        }                                                              \
        if (arr_->kind != NJ_OBJ_ARRAY || (nj_u4)idx_ >= arr_->length) \
            THROW("java/lang/ArrayIndexOutOfBoundsException", NULL)

        L_0x2e: case 0x2e: { ARRAY_HEAD();                        /* iaload */
            sp->i = nj_array_get_int(arr_, (nj_u4)idx_); sp++; DISPATCH(); }
        L_0x2f: case 0x2f: { ARRAY_HEAD();                        /* laload */
            PUSH_W(((nj_s8 *)arr_->u.bytes)[idx_]); DISPATCH(); }
        L_0x30: case 0x30: { ARRAY_HEAD();                        /* faload */
            sp->f = ((float *)arr_->u.bytes)[idx_]; sp++; DISPATCH(); }
        L_0x31: case 0x31: { ARRAY_HEAD();                        /* daload */
            PUSH_W(((const nj_s8 *)arr_->u.bytes)[idx_]); DISPATCH(); }
        L_0x32: case 0x32: { ARRAY_HEAD();                        /* aaload */
            sp->r = (arr_->aflags == NJ_ARRAY_T_REF) ? arr_->u.refs[idx_] : NULL;
            sp++; DISPATCH(); }
        L_0x33: case 0x33: { ARRAY_HEAD();                        /* baload */
            sp->i = (arr_->aflags == NJ_ARRAY_T_BOOLEAN)
                        ? (((nj_u1 *)arr_->u.bytes)[idx_] ? 1 : 0)
                        : (nj_s4)(((nj_s1 *)arr_->u.bytes)[idx_]);
            sp++; DISPATCH(); }
        L_0x34: case 0x34: { ARRAY_HEAD();                        /* caload */
            sp->i = (nj_s4)((nj_u2 *)arr_->u.bytes)[idx_]; sp++; DISPATCH(); }
        L_0x35: case 0x35: { ARRAY_HEAD();                        /* saload */
            sp->i = (nj_s4)((nj_s2 *)arr_->u.bytes)[idx_]; sp++; DISPATCH(); }

        /* ================= stores ================= */
        L_0x36: case 0x36: { nj_u2 i = (nj_u2)U1();
#if NJ_ENABLE_SUPERINSTR
            if (NJ_FUSION_ALLOWED && i < 256u && pc + 2u <= code_len &&
                code[pc] == 0x15u && code[pc + 1u] == (nj_u1)i) {
                locals[i].bits = sp[-1].bits;
                pc += 2u;
                DISPATCH();
            }
#endif
            locals[i].bits = (--sp)->bits; DISPATCH(); }
        L_0x37: case 0x37: { nj_u2 i = (nj_u2)U1(); sp -= 2; locals[i] = sp[0];
                     locals[i + 1u].bits = 0u; DISPATCH(); }
        L_0x38: case 0x38: { nj_u2 i = (nj_u2)U1(); locals[i].bits = (--sp)->bits; DISPATCH(); }
        L_0x39: case 0x39: { nj_u2 i = (nj_u2)U1(); sp -= 2; locals[i] = sp[0];
                     locals[i + 1u].bits = 0u; DISPATCH(); }
        L_0x3a: case 0x3a: { nj_u2 i = (nj_u2)U1(); locals[i].r = (--sp)->r; DISPATCH(); }
        L_0x3b: case 0x3b: case 0x3c: case 0x3d: case 0x3e:  /* istore_0..3 */
#if NJ_ENABLE_SUPERINSTR
            NJ_STORE_LOAD_FUSE(op - 0x3b);
#endif
            locals[op - 0x3b].bits = (--sp)->bits; DISPATCH();
        L_0x3f: case 0x3f: case 0x40: case 0x41: case 0x42: {      /* lstore_0..3 */
            nj_u2 i = (nj_u2)(op - 0x3f);
            sp -= 2; locals[i] = sp[0]; locals[i + 1u].bits = 0u; DISPATCH(); }
        L_0x43: case 0x43: case 0x44: case 0x45: case 0x46:        /* fstore_0..3 */
            locals[op - 0x43].bits = (--sp)->bits; DISPATCH();
        L_0x47: case 0x47: case 0x48: case 0x49: case 0x4a: {      /* dstore_0..3 */
            nj_u2 i = (nj_u2)(op - 0x47);
            sp -= 2; locals[i] = sp[0]; locals[i + 1u].bits = 0u; DISPATCH(); }
        L_0x4b: case 0x4b: case 0x4c: case 0x4d: case 0x4e:        /* astore_0..3 */
            locals[op - 0x4b].r = (--sp)->r; DISPATCH();

        /* ================= array stores ================= */
        L_0x4f: case 0x4f: case 0x51: case 0x54: case 0x55: case 0x56: {
            nj_s4 v_ = (--sp)->i;
            nj_s4 i_ = (--sp)->i;
            nj_ref a_ = (--sp)->r;
            if (!a_ || !nj_heap_owns_object_fast(vm, a_)) THROW("java/lang/NullPointerException", NULL);
            if (a_->kind != NJ_OBJ_ARRAY || (nj_u4)i_ >= a_->length)
                THROW("java/lang/ArrayIndexOutOfBoundsException", NULL);
            switch (op) {
            case 0x4f: nj_array_set_int(a_, (nj_u4)i_, v_); break;
            /*
             * fastore moves the BITS, not the value: v_ was read from the
             * operand stack's .i, so it already holds the float's bit pattern
             * and `(float)v_` would reinterpret 1.0f as 1.06535e9 - the
             * integer 1065353216 read as a float.  tests/m3gdemo found it the
             * moment a fixture stored a float in an array.
             */
            case 0x51: ((nj_s4 *)a_->u.bytes)[i_] = v_; break;
            case 0x54: ((nj_s1 *)a_->u.bytes)[i_] = (nj_s1)v_; break;
            case 0x55: ((nj_u2 *)a_->u.bytes)[i_] = (nj_u2)(v_ & 0xFFFF); break;
            default:   ((nj_s2 *)a_->u.bytes)[i_] = (nj_s2)v_; break;
            }
            DISPATCH(); }
        L_0x50: case 0x50: {                                       /* lastore */
            nj_s8 v_;
            sp -= 2; v_ = sp[0].j;
            { nj_s4 i_ = (--sp)->i;
              nj_ref a_ = (--sp)->r;
              if (!a_ || !nj_heap_owns_object_fast(vm, a_)) THROW("java/lang/NullPointerException", NULL);
              if (a_->kind != NJ_OBJ_ARRAY || (nj_u4)i_ >= a_->length)
                  THROW("java/lang/ArrayIndexOutOfBoundsException", NULL);
              ((nj_s8 *)a_->u.bytes)[i_] = v_; }
            DISPATCH(); }
        L_0x52: case 0x52: {                                       /* dastore */
            nj_s8 v_;
            sp -= 2; v_ = sp[0].j;
            { nj_s4 i_ = (--sp)->i;
              nj_ref a_ = (--sp)->r;
              if (!a_ || !nj_heap_owns_object_fast(vm, a_)) THROW("java/lang/NullPointerException", NULL);
              if (a_->kind != NJ_OBJ_ARRAY || (nj_u4)i_ >= a_->length)
                  THROW("java/lang/ArrayIndexOutOfBoundsException", NULL);
              ((nj_s8 *)a_->u.bytes)[i_] = v_; }
            DISPATCH(); }
        L_0x53: case 0x53: {                                       /* aastore */
            nj_ref v_ = (--sp)->r;
            nj_s4 i_ = (--sp)->i;
            nj_ref a_ = (--sp)->r;
            if (!a_ || !nj_heap_owns_object_fast(vm, a_)) THROW("java/lang/NullPointerException", NULL);
            if (a_->kind != NJ_OBJ_ARRAY || a_->aflags != NJ_ARRAY_T_REF ||
                (nj_u4)i_ >= a_->length)
                THROW("java/lang/ArrayIndexOutOfBoundsException", NULL);
            /*
             * The type check has to be able to TRUST v_, and it cannot: the
             * operand stack is untyped and there is no verifier, so a slot that
             * was proved to be a reference at class-load time can hold any int
             * by the time aastore reads it.  Dereferencing it unguarded is a
             * wild read - which is exactly what one of the corpus titles did,
             * with an address of 0x7bdb00000018.
             *
             * A value that is not in the arena cannot be stored into a
             * reference array, so ArrayStoreException is both the safe answer
             * and the correct one.
             */
            if (v_ && !nj_heap_owns_object_fast(vm, v_)) {
                THROW("java/lang/ArrayStoreException", NULL);
            }
            if (v_ && v_->cls && a_->cls && a_->cls->component_cls &&
                !nj_class_is_assignable(v_->cls, a_->cls->component_cls)) {
                THROW("java/lang/ArrayStoreException", NULL);
            }
            a_->u.refs[i_] = v_;
            DISPATCH(); }

        /* ================= stack manipulation ================= */
        L_0x57: case 0x57: sp--; DISPATCH();                            /* pop */
        L_0x58: case 0x58: sp -= 2; DISPATCH();                         /* pop2 */
        L_0x59: case 0x59: sp[0] = sp[-1]; sp++; DISPATCH();            /* dup */
        L_0x5a: case 0x5a: {                                       /* dup_x1 */
            nj_value v2 = sp[-2], v1 = sp[-1];
            sp[-2] = v1; sp[-1] = v2; sp[0] = v1; sp++;
            DISPATCH(); }
        L_0x5b: case 0x5b: {                                       /* dup_x2 */
            nj_value v3 = sp[-3], v2 = sp[-2], v1 = sp[-1];
            sp[-3] = v1; sp[-2] = v3; sp[-1] = v2; sp[0] = v1; sp++;
            DISPATCH(); }
        L_0x5c: case 0x5c: sp[0] = sp[-2]; sp[1] = sp[-1]; sp += 2; DISPATCH(); /* dup2 */
        L_0x5d: case 0x5d: {                                       /* dup2_x1 */
            nj_value v3 = sp[-3], v2 = sp[-2], v1 = sp[-1];
            sp[-3] = v2; sp[-2] = v1; sp[-1] = v3;
            sp[0] = v2; sp[1] = v1; sp += 2;
            DISPATCH(); }
        L_0x5e: case 0x5e: {                                       /* dup2_x2 */
            nj_value v4 = sp[-4], v3 = sp[-3], v2 = sp[-2], v1 = sp[-1];
            sp[-4] = v2; sp[-3] = v1; sp[-2] = v4; sp[-1] = v3;
            sp[0] = v2; sp[1] = v1; sp += 2;
            DISPATCH(); }
        L_0x5f: case 0x5f: { nj_value t = sp[-1]; sp[-1] = sp[-2]; sp[-2] = t; DISPATCH(); }

        /* ================= arithmetic ================= */
        L_0x60: case 0x60: { nj_s4 b = (--sp)->i, a = (--sp)->i;
                     nj_s4 r_ = (nj_s4)((nj_u4)a + (nj_u4)b);
#if NJ_ENABLE_SUPERINSTR
                     NJ_IADD_ISTORE_FUSE(r_);
#endif
                     sp->i = r_; sp++; DISPATCH(); }
        L_0x61: case 0x61: { nj_s8 b; sp -= 2; b = sp[0].j; sp -= 2;
                     sp[0].j = (nj_s8)((nj_u8)sp[0].j + (nj_u8)b);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x62: case 0x62: { float b = (--sp)->f, a = (--sp)->f;
                     float r_ = a + b;
#if NJ_ENABLE_SUPERINSTR
                     NJ_FARITH_TAIL(r_);
#endif
                     sp->f = r_; sp++; DISPATCH(); }
        L_0x63: case 0x63: { double a, b; sp -= 2;
                     b = nj_j2d(sp[0].j); sp -= 2;
                     a = nj_j2d(sp[0].j);
                     sp[0].j = nj_d2j(a + b);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x64: case 0x64: { nj_s4 b = (--sp)->i, a = (--sp)->i;
                     sp->i = (nj_s4)((nj_u4)a - (nj_u4)b); sp++; DISPATCH(); }
        L_0x65: case 0x65: { nj_s8 b; sp -= 2; b = sp[0].j; sp -= 2;
                     sp[0].j = (nj_s8)((nj_u8)sp[0].j - (nj_u8)b);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x66: case 0x66: { float b = (--sp)->f, a = (--sp)->f;
                     float r_ = a - b;
#if NJ_ENABLE_SUPERINSTR
                     NJ_FARITH_TAIL(r_);
#endif
                     sp->f = r_; sp++; DISPATCH(); }
        L_0x67: case 0x67: { double a, b; sp -= 2;
                     b = nj_j2d(sp[0].j); sp -= 2;
                     a = nj_j2d(sp[0].j);
                     sp[0].j = nj_d2j(a - b);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x68: case 0x68: { nj_s4 b = (--sp)->i, a = (--sp)->i;
                     sp->i = (nj_s4)((nj_u4)a * (nj_u4)b); sp++; DISPATCH(); }
        L_0x69: case 0x69: { nj_s8 b; sp -= 2; b = sp[0].j; sp -= 2;
                     sp[0].j = (nj_s8)((nj_u8)sp[0].j * (nj_u8)b);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x6a: case 0x6a: { float b = (--sp)->f, a = (--sp)->f;
                     float r_ = a * b;
#if NJ_ENABLE_SUPERINSTR
                     NJ_FARITH_TAIL(r_);
#endif
                     sp->f = r_; sp++; DISPATCH(); }
        L_0x6b: case 0x6b: { double a, b; sp -= 2;
                     b = nj_j2d(sp[0].j); sp -= 2;
                     a = nj_j2d(sp[0].j);
                     sp[0].j = nj_d2j(a * b);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x6c: case 0x6c: { nj_s4 b = (--sp)->i, a = (--sp)->i;
                     if (b == 0) THROW("java/lang/ArithmeticException", "/ by zero");
                     sp->i = (a == (nj_s4)0x80000000 && b == -1) ? a : (a / b);
                     sp++; DISPATCH(); }
        L_0x6d: case 0x6d: { nj_s8 b, a; sp -= 2; b = sp[0].j; sp -= 2; a = sp[0].j;
                     if (b == 0) THROW("java/lang/ArithmeticException", "/ by zero");
                     if (a == (nj_s8)0x8000000000000000LL && b == -1) {
                         sp[0].j = a;
                     } else {
                         sp[0].j = a / b;
                     }
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x6e: case 0x6e: { float b = (--sp)->f, a = (--sp)->f;
                     float r_ = a / b;
#if NJ_ENABLE_SUPERINSTR
                     NJ_FARITH_TAIL(r_);
#endif
                     sp->f = r_; sp++; DISPATCH(); }
        L_0x6f: case 0x6f: { double a, b; sp -= 2;
                     b = nj_j2d(sp[0].j); sp -= 2;
                     a = nj_j2d(sp[0].j);
                     sp[0].j = nj_d2j(a / b);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x70: case 0x70: { nj_s4 b = (--sp)->i, a = (--sp)->i;
                     if (b == 0) THROW("java/lang/ArithmeticException", "/ by zero");
                     sp->i = (b == -1) ? 0 : (a % b); sp++; DISPATCH(); }
        L_0x71: case 0x71: { nj_s8 b, a; sp -= 2; b = sp[0].j; sp -= 2; a = sp[0].j;
                     if (b == 0) THROW("java/lang/ArithmeticException", "/ by zero");
                     sp[0].j = (b == -1) ? 0 : (a % b);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x72: case 0x72: { float b = (--sp)->f, a = (--sp)->f;
                     sp->f = (float)fmod((double)a, (double)b); sp++; DISPATCH(); }
        L_0x73: case 0x73: { double a, b; sp -= 2;
                     b = nj_j2d(sp[0].j); sp -= 2;
                     a = nj_j2d(sp[0].j);
                     sp[0].j = nj_d2j(fmod(a, b));
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x74: case 0x74: sp[-1].i = -sp[-1].i; DISPATCH();            /* ineg */
        L_0x75: case 0x75: sp[-2].j = -sp[-2].j; DISPATCH();            /* lneg */
        L_0x76: case 0x76: sp[-1].f = -sp[-1].f; DISPATCH();            /* fneg */
        L_0x77: case 0x77: { sp[-2].j = nj_d2j(-nj_j2d(sp[-2].j)); DISPATCH(); }

        L_0x78: case 0x78: { nj_s4 n = (--sp)->i, v = (--sp)->i;
                     sp->i = (nj_s4)((nj_u4)v << ((nj_u4)n & 31u)); sp++; DISPATCH(); }
        L_0x79: case 0x79: { nj_s4 n = (--sp)->i; sp -= 2;
                     sp[0].j = (nj_s8)((nj_u8)sp[0].j << ((nj_u4)n & 63u));
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x7a: case 0x7a: { nj_s4 n = (--sp)->i, v = (--sp)->i;
                     sp->i = v >> ((nj_u4)n & 31u); sp++; DISPATCH(); }
        L_0x7b: case 0x7b: { nj_s4 n = (--sp)->i; sp -= 2;
                     sp[0].j = sp[0].j >> ((nj_u4)n & 63u);
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x7c: case 0x7c: { nj_s4 n = (--sp)->i; nj_u4 v = (nj_u4)(--sp)->i;
                     sp->i = (nj_s4)(v >> ((nj_u4)n & 31u)); sp++; DISPATCH(); }
        L_0x7d: case 0x7d: { nj_s4 n = (--sp)->i; sp -= 2;
                     sp[0].j = (nj_s8)((nj_u8)sp[0].j >> ((nj_u4)n & 63u));
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x7e: case 0x7e: { nj_s4 b = (--sp)->i, a = (--sp)->i; sp->i = a & b; sp++; DISPATCH(); }
        L_0x7f: case 0x7f: { nj_s8 b; sp -= 2; b = sp[0].j; sp -= 2;
                     sp[0].j = sp[0].j & b; sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x80: case 0x80: { nj_s4 b = (--sp)->i, a = (--sp)->i; sp->i = a | b; sp++; DISPATCH(); }
        L_0x81: case 0x81: { nj_s8 b; sp -= 2; b = sp[0].j; sp -= 2;
                     sp[0].j = sp[0].j | b; sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x82: case 0x82: { nj_s4 b = (--sp)->i, a = (--sp)->i; sp->i = a ^ b; sp++; DISPATCH(); }
        L_0x83: case 0x83: { nj_s8 b; sp -= 2; b = sp[0].j; sp -= 2;
                     sp[0].j = sp[0].j ^ b; sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x84: case 0x84: {                               /* iinc */
            nj_u2 i = (nj_u2)U1();
            nj_s1 c = S1();
            locals[i].i += c;
#if NJ_ENABLE_SUPERINSTR
            NJ_IINC_FUSE(i);
#endif
            DISPATCH(); }

        /* ================= conversions ================= */
        L_0x85: case 0x85: { nj_s4 v = (--sp)->i; PUSH_W((nj_s8)v); DISPATCH(); }
        L_0x86: case 0x86: { nj_s4 v = (--sp)->i; sp->f = (float)v; sp++; DISPATCH(); }
        L_0x87: case 0x87: { nj_s4 v = (--sp)->i;
                     sp->j = nj_d2j((double)v); sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x88: case 0x88: { sp -= 2; sp->i = (nj_s4)sp[0].j; sp++; DISPATCH(); }
        L_0x89: case 0x89: { sp -= 2; sp->f = (float)sp[0].j; sp++; DISPATCH(); }
        L_0x8a: case 0x8a: { sp -= 2;
                     sp[0].j = nj_d2j((double)sp[0].j); sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x8b: case 0x8b: { float f = (--sp)->f;                  /* f2i */
                     if (f != f) sp->i = 0;
                     else if (f >= 2147483648.0f) sp->i = 0x7FFFFFFF;
                     else if (f <= -2147483904.0f) sp->i = (nj_s4)0x80000000;
                     else sp->i = (nj_s4)f;
                     sp++; DISPATCH(); }
        L_0x8c: case 0x8c: { float f = (--sp)->f;                  /* f2l */
                     nj_s8 r;
                     if (f != f) r = 0;                       /* NaN -> 0 */
                     else if (f >= 9223372036854775808.0f) r = 0x7FFFFFFFFFFFFFFFLL;
                     else if (f <= -9223372036854775808.0f) r = (-0x7FFFFFFFFFFFFFFFLL - 1);
                     else r = (nj_s8)f;
                     PUSH_W(r); DISPATCH(); }
        L_0x8d: case 0x8d: { float f = (--sp)->f;
                     sp->j = nj_d2j((double)f); sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x8e: case 0x8e: { double d; sp -= 2; d = nj_j2d(sp[0].j);
                     if (d != d) sp->i = 0;
                     else if (d >= 2147483648.0) sp->i = 0x7FFFFFFF;
                     else if (d <= -2147483649.0) sp->i = (nj_s4)0x80000000;
                     else sp->i = (nj_s4)d;
                     sp++; DISPATCH(); }
        L_0x8f: case 0x8f: { double d; sp -= 2; d = nj_j2d(sp[0].j);
                     if (d != d) sp[0].j = 0;                 /* d2l: NaN -> 0 */
                     else if (d >= 9223372036854775808.0) sp[0].j = 0x7FFFFFFFFFFFFFFFLL;
                     else if (d <= -9223372036854775808.0) sp[0].j = (-0x7FFFFFFFFFFFFFFFLL - 1);
                     else sp[0].j = (nj_s8)d;
                     sp[1].bits = 0u; sp += 2; DISPATCH(); }
        L_0x90: case 0x90: { sp -= 2;
                     sp->f = (float)nj_j2d(sp[0].j); sp++; DISPATCH(); }
        L_0x91: case 0x91: sp[-1].i = (nj_s4)(nj_s1)sp[-1].i; DISPATCH();   /* i2b */
        L_0x92: case 0x92: sp[-1].i = (nj_s4)(nj_u2)sp[-1].i; DISPATCH();   /* i2c */
        L_0x93: case 0x93: sp[-1].i = (nj_s4)(nj_s2)sp[-1].i; DISPATCH();   /* i2s */

        /* ================= comparisons ================= */
        L_0x94: case 0x94: { nj_s8 b, a; sp -= 2; b = sp[0].j; sp -= 2; a = sp[0].j;
                     sp->i = (a > b) ? 1 : ((a == b) ? 0 : -1);
#if NJ_ENABLE_SUPERINSTR
                     NJ_LCMP_BRANCH_FUSE();
#endif
                     sp++; DISPATCH(); }
        L_0x95: case 0x95: case 0x96: {                            /* fcmpl / fcmpg */
            float b = (--sp)->f, a = (--sp)->f;
            if (a > b) sp->i = 1;
            else if (a < b) sp->i = -1;
            else if (a == b) sp->i = 0;
            else sp->i = (op == 0x95) ? -1 : 1;
            sp++; DISPATCH(); }
        L_0x97: case 0x97: case 0x98: {                            /* dcmpl / dcmpg */
            double a, b;
            sp -= 2; b = nj_j2d(sp[0].j);
            sp -= 2; a = nj_j2d(sp[0].j);
            if (a > b) sp->i = 1;
            else if (a < b) sp->i = -1;
            else if (a == b) sp->i = 0;
            else sp->i = (op == 0x97) ? -1 : 1;
            sp++; DISPATCH(); }

        /* ================= branches ================= */
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
#define NJ_INT_JUMP(o) do {                                            \
        JMP(o);                                                        \
        if ((o) < 0 && pc == op_pc + (nj_u4)(nj_s4)(o)) goto L_loop_edge; \
    } while (0)
#else
#define NJ_INT_JUMP(o) JMP(o)
#endif
        L_0x99: case 0x99: { nj_s4 v = (--sp)->i; nj_s2 o = S2(); if (v == 0) NJ_INT_JUMP(o); DISPATCH(); }
        L_0x9a: case 0x9a: { nj_s4 v = (--sp)->i; nj_s2 o = S2(); if (v != 0) NJ_INT_JUMP(o); DISPATCH(); }
        L_0x9b: case 0x9b: { nj_s4 v = (--sp)->i; nj_s2 o = S2(); if (v < 0) NJ_INT_JUMP(o); DISPATCH(); }
        L_0x9c: case 0x9c: { nj_s4 v = (--sp)->i; nj_s2 o = S2(); if (v >= 0) NJ_INT_JUMP(o); DISPATCH(); }
        L_0x9d: case 0x9d: { nj_s4 v = (--sp)->i; nj_s2 o = S2(); if (v > 0) NJ_INT_JUMP(o); DISPATCH(); }
        L_0x9e: case 0x9e: { nj_s4 v = (--sp)->i; nj_s2 o = S2(); if (v <= 0) NJ_INT_JUMP(o); DISPATCH(); }
        L_0x9f: case 0x9f: case 0xa0: case 0xa1:
        case 0xa2: case 0xa3: case 0xa4: {
            nj_s4 b = (--sp)->i, a = (--sp)->i;
            nj_s2 o = S2();
            int take;
            switch (op) {
            case 0x9f: take = (a == b); break;
            case 0xa0: take = (a != b); break;
            case 0xa1: take = (a <  b); break;
            case 0xa2: take = (a >= b); break;
            case 0xa3: take = (a >  b); break;
            default:   take = (a <= b); break;
            }
            if (take) NJ_INT_JUMP(o);
            DISPATCH(); }
#undef NJ_INT_JUMP
        L_0xa5: case 0xa5: {                                       /* if_acmpeq */
            nj_ref b = (--sp)->r;
            nj_ref a = (--sp)->r;
            nj_s2 o = S2();
            if (a == b) JMP(o);
            DISPATCH(); }
        L_0xa6: case 0xa6: {                                       /* if_acmpne */
            nj_ref b = (--sp)->r;
            nj_ref a = (--sp)->r;
            nj_s2 o = S2();
            if (a != b) JMP(o);
            DISPATCH(); }
        L_0xa7: case 0xa7: {                                    /* goto */
            nj_s2 o = S2();
            JMP(o);
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
            if (pc != op_pc + (nj_u4)(nj_s4)o) DISPATCH();
L_loop_edge:
            if (sp == stack && pc < op_pc && op_pc - pc <= LOOP_BYTES &&
#if NJ_ENABLE_ENGINE
                !vm->engine &&
#endif
                quantum > LOOP_LIMIT + 1u
#if NJ_ENABLE_DEBUG
                && !vm->trace
#endif
            ) {
                if (loop_method != m || loop_pc != pc) {
                    loop_method = m;
                    loop_pc = pc;
                    visits = 0u;
                }
                if ((++visits & 63u) == 4u) {
                    nj_u4 ran = nj_run_loop(vm, fr, op_pc, &pc, quantum - 1u);
                    quantum -= ran;
                    insns_ += ran;
                }
            }
#endif
            DISPATCH(); }
        L_0xa8: case 0xa8: {                                        /* jsr */
            nj_s2 o = S2();
            sp->i = (nj_s4)pc;
            sp++;
            JMP(o);
            DISPATCH(); }
        L_0xa9: case 0xa9: {                                        /* ret */
            nj_u2 i = (nj_u2)U1();
            pc = (nj_u4)locals[i].i;
            DISPATCH(); }
        L_0xaa: case 0xaa: {                                        /* tableswitch */
            nj_u4 target_pc = interp_tableswitch(code, pc, op_pc, (--sp)->i);
            JUMP_ABS(target_pc);
            DISPATCH(); }
        L_0xab: case 0xab: {                                        /* lookupswitch */
            nj_u4 target_pc = interp_lookupswitch(code, pc, op_pc, (--sp)->i);
            JUMP_ABS(target_pc);
            DISPATCH(); }

        /* ================= returns ================= */
        /*
         * Returning to a Java caller has to do three things:
         *   1. remember where our arguments started - that is exactly where
         *      the caller's operand stack must be rewound to (fr->locals ==
         *      argbase, see nj_frame_push);
         *   2. pop our frame;
         *   3. reload the caller and push the result at that rewind point.
         * Skipping step 1 makes the caller's stack grow by one slot per call,
         * which shows up much later as a bogus value on the operand stack.
         * The current frame exists and is about to die: reuse its locals for
         * the pop, and flush counters without saving its now-dead pc/sp. No
         * allocation, scheduler call or engine handoff occurs before RELOAD
         * (or the stop_depth return), so no observer needs that frame saved.
         */
#define DO_RETURN(rv, wide) do {                                       \
            nj_value rv_ = (rv);                                           \
            nj_value *rsp_ = fr->locals;                                   \
            if (fr->monitor) {                                             \
                (void)nj_vm_monitor_exit(vm, th, fr->monitor);             \
                fr->monitor = NULL;                                        \
            }                                                              \
            INSN_FLUSH();                                                  \
            th->top = rsp_;                                                \
            th->nframes--;                                                 \
            if (th->nframes <= stop_depth) {                               \
                th->ret_value = rv_;                                       \
                return NJ_OK;                                              \
            }                                                              \
            RELOAD();                                                      \
            sp = rsp_;                                                     \
            if (wide) {                                                    \
                sp[0] = rv_;                                               \
                sp[1].bits = 0u;                                           \
                sp += 2;                                                   \
            } else {                                                       \
                *sp++ = rv_;                                               \
            }                                                              \
        } while (0)

        L_0xac: case 0xac: case 0xae:                      /* ireturn freturn */
#if NJ_ENABLE_SUPERINSTR
        do_fused_ireturn:
#endif
            DO_RETURN(*(--sp), 0);
            /* DO_RETURN either returns outright or RELOADs into the CALLER's
             * frame, in which case this is an ordinary dispatch: pc and code
             * were both reloaded, so the next instruction comes from the
             * caller.  The break was reachable, and converting it is safe -
             * it was skipped for a round on the suspicion that it was not. */
            DISPATCH();
        L_0xad: case 0xad: case 0xaf:                              /* lreturn dreturn */
            sp -= 2;
            DO_RETURN(sp[0], 1);
            DISPATCH();
        L_0xb0: case 0xb0:                                         /* areturn */
            DO_RETURN(*(--sp), 0);
            DISPATCH();
        L_0xb1: case 0xb1:                                         /* return (void) */
            /*
             * A void return must NOT push anything.  Reusing DO_RETURN with a
             * zero value looks harmless and is not: it leaves a spurious slot
             * on the caller's operand stack, so every `new X()` where X is
             * Java - i.e. every constructor call - shifts the caller's stack
             * by one.  The next instruction then reads the wrong slot, which
             * shows up as a null receiver in a putfield two instructions
             * later, nowhere near the actual cause.
             *
             * main() and every method called from C never exposed this: they
             * leave through the stop_depth path below, before the push.
             */
            {
                nj_value *rsp_ = fr->locals;
                if (fr->monitor) {
                    (void)nj_vm_monitor_exit(vm, th, fr->monitor);
                    fr->monitor = NULL;
                }
                INSN_FLUSH();
                th->top = rsp_;
                th->nframes--;
                if (th->nframes <= stop_depth) {
                    th->ret_value.bits = 0u;
                    return NJ_OK;
                }
                RELOAD();
                sp = rsp_;
            }
            DISPATCH();

        /* ================= fields ================= */
        L_0xb2: case 0xb2: case 0xb4: {                    /* getstatic / getfield */
            nj_u2 idx = U2();
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
            if (op == 0xb4u) {
                interp_int_field *site = &int_fields[idx & 7u];
                if (site->offset && site->index == idx && site->owner == m->owner) {
                    nj_ref o = sp[-1].r;
                    if (!o) THROW("java/lang/NullPointerException", NULL);
                    if (!nj_heap_owns_object_fast(vm, o))
                        THROW("java/lang/VerifyError", "getfield receiver is not an object reference");
                    sp[-1].i = *(const nj_s4 *)((const nj_u1 *)o + site->offset);
                    vm->cp_cache_hits++;
                    DISPATCH();
                }
            }
#endif
            NJ_GETFIELD_BODY(idx, (op == 0xb2u));
            DISPATCH(); }
        case 0xb3: case 0xb5: {                            /* putstatic / putfield */
            nj_u2 idx = U2();
            nj_cpentry *e = NULL;
            nj_field *f;
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
            interp_int_field *site = &int_fields[idx & 7u];
            if (op == 0xb5u && site->offset && site->index == idx && site->owner == m->owner) {
                nj_s4 v = (--sp)->i;
                nj_ref o = (--sp)->r;
                if (!o) THROW("java/lang/NullPointerException", NULL);
                if (!nj_heap_owns_object_fast(vm, o))
                    THROW("java/lang/VerifyError", "putfield receiver is not an object reference");
                *(nj_s4 *)((nj_u1 *)o + site->offset) = v;
                vm->cp_cache_hits++;
                DISPATCH();
            }
#endif
            e = nj_cp_hit(vm, m->owner, idx);
            if ((!e && (nj_cp_resolve(vm, m->owner, idx, &e) != NJ_OK || !e))
                || !e->target) {
                if (!vm->exception) {
                    (void)nj_resolve_error(vm);
                }
                goto do_unwind;
            }
            f = (nj_field *)e->target;
            /* Same guard as the read side: never write through a link whose
             * static-ness does not match the opcode. */
            if ((op == 0xb3) != (e->kind == NJ_LINK_FIELD_STATIC)) {
                THROW("java/lang/IncompatibleClassChangeError",
                      (op == 0xb3) ? "putstatic names an instance field"
                                   : "putfield names a static field");
            }
            /* Writing one is an active use too, and the value is left on the
             * operand stack across the initialiser so the GC can see it. */
            if (e->kind == NJ_LINK_FIELD_STATIC) {
                if (!(f->owner && f->owner->state == NJ_CLASS_READY)) {
                    SAVE();
                    if (nj_class_init_lazy(vm, f->owner) != NJ_OK) {
                        if (!vm->exception) {
                            (void)nj_throw(vm, "java/lang/NoClassDefFoundError",
                                           f->owner->name);
                        }
                        goto do_unwind;
                    }
                }
            }
            switch (f->ptype) {
            case NJ_PT_LONG: {
                nj_s8 v;
                nj_ref o = NULL;
                sp -= 2;
                v = sp[0].j;
                if (op == 0xb5) {
                    o = (--sp)->r;
                    if (!o) THROW("java/lang/NullPointerException", NULL);
                    if (!nj_heap_owns_object_fast(vm, o))
                        THROW("java/lang/VerifyError",
                              "putfield receiver is not an object reference");
                }
                nj_field_write_long_fast(vm, o, f, v);
                break; }
            case NJ_PT_DOUBLE: {
                /* Bytes, not a conversion: the stack slot holds the double's
                 * bit pattern, and the field has to receive exactly that. */
                nj_s8 v;
                nj_ref o = NULL;
                sp -= 2;
                v = sp[0].j;
                if (op == 0xb5) {
                    o = (--sp)->r;
                    if (!o) THROW("java/lang/NullPointerException", NULL);
                    if (!nj_heap_owns_object_fast(vm, o))
                        THROW("java/lang/VerifyError",
                              "putfield receiver is not an object reference");
                }
                nj_field_write_bits64_fast(vm, o, f, (nj_u8)v);
                break; }
            case NJ_PT_FLOAT: {
                nj_s4 v = (--sp)->i;
                nj_ref o = NULL;
                if (op == 0xb5) {
                    o = (--sp)->r;
                    if (!o) THROW("java/lang/NullPointerException", NULL);
                    if (!nj_heap_owns_object_fast(vm, o))
                        THROW("java/lang/VerifyError",
                              "putfield receiver is not an object reference");
                }
                nj_field_write_bits32_fast(vm, o, f, (nj_u4)v);
                break; }
            case NJ_PT_OBJECT: {
                nj_ref v = (--sp)->r;
                nj_ref o = NULL;
                if (op == 0xb5) {
                    o = (--sp)->r;
                    if (!o) THROW("java/lang/NullPointerException", NULL);
                    if (!nj_heap_owns_object_fast(vm, o))
                        THROW("java/lang/VerifyError",
                              "putfield receiver is not an object reference");
                }
                nj_field_write_ref_fast(vm, o, f, v);
                break; }
            default: {
                nj_s4 v = (--sp)->i;
                nj_ref o = NULL;
                if (op == 0xb5) {
                    o = (--sp)->r;
                    if (!o) THROW("java/lang/NullPointerException", NULL);
                    if (!nj_heap_owns_object_fast(vm, o))
                        THROW("java/lang/VerifyError",
                              "putfield receiver is not an object reference");
                }
#if !NJ_THREADED_DISPATCH && !NJ_ENABLE_SUPERINSTR
                /* Populate on writes: frequently updated counters benefit
                 * without evicting hot entries for read-only fields. */
                if (o && f->ptype == NJ_PT_INT && e->kind == NJ_LINK_FIELD_INST &&
                    !(f->flags & NJ_ACC_STATIC))
                    *site = (interp_int_field){ m->owner, idx, f->offset };
#endif
                nj_field_write_int_fast(vm, o, f, v);
                break; }
            }
            break; }

        /* ================= invokes ================= */
        L_invoke: case 0xb6: case 0xb7: case 0xb8: case 0xb9: {
            nj_u2 idx;
            nj_cpentry *e = NULL;
            nj_method *target;
            nj_u2 total;
            int pushed = 0;
            nj_status st;

            if (op == 0xb9) {
                idx = U2();
                pc += 2u;   /* count + reserved byte */
            } else {
                idx = U2();
            }
            e = nj_cp_hit(vm, m->owner, idx);
            if (!e && (nj_cp_resolve(vm, m->owner, idx, &e) != NJ_OK || !e)) {
                if (!vm->exception) {
                    (void)nj_resolve_error(vm);
                }
                goto do_unwind;
            }
            target = (nj_method *)e->target;
            if (!target) {
                THROW("java/lang/NoSuchMethodError", NULL);
            }

            /*
             * The OPCODE says whether an objectref is on the operand stack; the
             * CONSTANT POOL says what the method actually is - and they can
             * disagree.  Old J2ME compilers and obfuscators emit invokevirtual
             * for a static method (Canvas.getGameAction is the classic one, and
             * five of the games in tests/games/ do it), leaving an objectref
             * that the callee must never receive as `this`.
             *
             * nj_class.c already works this out when it resolves the entry: it
             * probes for an instance method and falls back to a static one,
             * recording the answer in e->kind.  Trusting the opcode instead -
             * as this dispatch used to - sent the call down the virtual path,
             * where nj_method_lookup() skips statics by design and therefore
             * never found it.  The receiver class then got blamed for a method
             * its superclass declares: "n does not implement
             * javax/microedition/lcdui/Canvas.getGameAction".
             *
             * So when the reference is static but the opcode pushed a receiver,
             * drop the artifact: shift the arguments down one slot and shrink
             * the stack.  The callee then sees exactly the operands a plain
             * invokestatic would have given it.
             */
            if (op != 0xb8 && e->kind == NJ_LINK_METHOD_STATIC) {
                nj_u2 aslots = target->arg_slots;
                nj_value *dst;

                if (sp - stack < (nj_s4)(aslots + 1u)) {
                    THROW("java/lang/VerifyError", "operand stack underflow");
                }
                dst = sp - aslots - 1u;
                {
                    nj_u2 i;
                    for (i = 0u; i < aslots; i++) {
                        dst[i] = dst[i + 1u];
                    }
                }
                sp = dst + aslots;
            } else if (op == 0xb8 && e->kind != NJ_LINK_METHOD_STATIC) {
                /*
                 * The mirror image: invokestatic naming an instance method.
                 * No receiver was pushed, so the callee would read `this` from
                 * whatever happens to sit below its arguments.  Say so instead
                 * of silently corrupting the frame.
                 */
                THROW("java/lang/IncompatibleClassChangeError",
                      "invokestatic on an instance method");
            }

            if (op == 0xb7 && e->kind != NJ_LINK_METHOD_STATIC) {
                /*
                 * invokespecial takes `this` from the operand stack like any
                 * instance call, but the virtual path below is the only one
                 * that used to check it.  A malformed Code byte made `new`
                 * into `ior`, so the receiver slot held an int; KeysDemo's
                 * constructor then called a MIDP native with
                 * this=0x7fff00000004 and the emulator died inside
                 * nj_field_write_ref() with no exception set.  Same rule as
                 * the virtual path: a slot that is not a live object is a
                 * VerifyError at the instruction, not a wild `this` in a
                 * native.
                 */
                nj_u2 aslots = target->arg_slots;
                nj_ref recv;

                if (sp - stack < (nj_s4)(aslots + 1u)) {
                    THROW("java/lang/VerifyError", "operand stack underflow");
                }
                recv = (sp - aslots - 1u)->r;
                if (!recv) {
                    THROW("java/lang/NullPointerException", NULL);
                }
                if (!nj_heap_owns_object_fast(vm, recv)) {
                    THROW("java/lang/VerifyError",
                          "receiver is not an object reference");
                }
            }

            if ((op == 0xb6 || op == 0xb9) && e->kind != NJ_LINK_METHOD_STATIC) {
                /* virtual / interface: dispatch on the receiver's class.
                 * A static target never comes here: the block above already
                 * dropped its artifact receiver, and dispatching on the
                 * receiver is exactly what must not happen for a static call. */
                nj_u2 aslots = target->arg_slots;
                nj_ref recv;

                if (sp - stack < (nj_s4)(aslots + 1u)) {
                    THROW("java/lang/VerifyError", "operand stack underflow");
                }
                recv = (sp - aslots - 1u)->r;
                if (!recv) {
                    THROW("java/lang/NullPointerException", NULL);
                }
                /*
                 * The operand stack is untyped and this runtime has no
                 * verifier, so a slot that is supposed to hold a receiver can
                 * hold anything at all.  `!recv` is not enough: a title in the
                 * corpus put 0x87fff8008 there, which is not NULL, is not an
                 * object, and crashed the emulator inside nj_method_lookup
                 * three frames later with no indication of which method or
                 * which class was at fault.
                 *
                 * Range-checking it turns an unexplainable SIGSEGV into a
                 * named exception at the instruction that caused it - and
                 * membership alone is not enough.  A reference to a block the
                 * collector has FREED is still inside the arena, and its first
                 * word is the free list's next pointer by then, so `recv->cls`
                 * read as NULL and the dispatch faulted on a null dereference:
                 * 愤怒的小鸟-高清版_2353 did exactly that with a Player that
                 * media_createPlayer_stream() had returned without rooting it
                 * (the note there has the whole story).
                 * nj_heap_owns_object() checks the block's magic as well as its
                 * address, which is what the collector checks before tracing.
                 */
                if (!nj_heap_owns_object_fast(vm, recv)) {
                    THROW("java/lang/VerifyError",
                          "receiver is not an object reference");
                }
                if (e->recv_cls != recv->cls || !e->ic_target) {
                    if (e->recv_cls2 != recv->cls || !e->ic_target2) {
                    /*
                     * A receiver with NO class at all - an array the runtime
                     * created, which nj_new_array() made with a NULL class -
                     * is still an Object, so the methods it has are the ones
                     * of java/lang/Object.  A phone answers getBytes()
                     * .toString() with "[B@1a2b3c"; answering
                     * NoSuchMethodError here would be a difference no title
                     * should have to notice.  (Before this, the lookup found
                     * nothing and the error path then dereferenced the NULL
                     * class: SIGSEGV, which is how the UC browser title took
                     * the emulator down.)
                     */
                    nj_class *rc = recv->cls ? recv->cls
                                              : nj_class_find(vm, "java/lang/Object");
                    nj_method *dm = nj_method_lookup(rc, target->name,
                                                     target->desc);
                    if (!dm) {
                    /*
                     * SAVE FIRST.  nj_class_init() can run a <clinit>, which
                     * runs Java code through the C bridge - and that bridge
                     * places the new frame at th->frames[nframes-1].sp, the
                     * SAVED stack pointer.  Without this the saved value is
                     * stale (the last invoke, or the frame's entry), so the
                     * <clinit> frame lands inside the live operand stack and
                     * overwrites it.  The symptom is not a crash near the
                     * <clinit>: it is a wrong value two instructions later in
                     * the method that triggered it, which is why this took a
                     * while to find.
                     */
                    SAVE();
                        (void)nj_class_init_lazy(vm, rc);
                        dm = nj_method_lookup(rc, target->name,
                                              target->desc);
                    }
                    if (!dm) {
                        /*
                         * Name the receiver class as well as the method.
                         * "AbstractMethodError: paint" tells you nothing: the
                         * declaration is on some superclass, the receiver is
                         * the class that failed to override it, and which is
                         * which is the whole diagnosis.
                         */
                        interp_throw_missing_method(
                            vm, m, op_pc, recv, target,
                            " does not implement ",
                            ((target->flags & NJ_ACC_ABSTRACT) != 0u)
                                ? "java/lang/AbstractMethodError"
                                : "java/lang/NoSuchMethodError");
                        goto do_unwind;
                    }
                    e->recv_cls2 = e->recv_cls;
                    e->ic_target2 = e->ic_target;
                    e->recv_cls = recv->cls;
                    e->ic_target = dm;
                    }
                    if (e->recv_cls == recv->cls && e->ic_target)
                        target = (nj_method *)e->ic_target;
                    else
                        target = (nj_method *)e->ic_target2;
                } else {
                    target = (nj_method *)e->ic_target;
                }
                /* An abstract method with no override is a genuine error; a
                 * native has code == NULL too, but interp_invoke binds and
                 * runs it (and reports UnsatisfiedLinkError if unbound). */
                if (!target->code && (target->flags & NJ_ACC_ABSTRACT) != 0u) {
                    interp_throw_missing_method(
                        vm, m, op_pc, recv, target,
                        " resolved to the abstract ",
                        "java/lang/AbstractMethodError");
                    goto do_unwind;
                }
            } else {
                /* invokespecial / invokestatic: initialise the owner first.
                 * SAVE() first for the same reason as the `new` case below:
                 * the init can run Java code, and the bridge needs a current
                 * saved sp to place its frame above the live stack. */
                if (!(target->owner && target->owner->state == NJ_CLASS_READY)) {
                    SAVE();
                    if (nj_class_init_lazy(vm, target->owner) != NJ_OK) {
                        if (!vm->exception) {
                            (void)nj_throw(vm, "java/lang/NoClassDefFoundError",
                                           target->owner->name);
                        }
                        goto do_unwind;
                    }
                }
            }

            total = (nj_u2)(target->arg_slots +
                            ((target->flags & NJ_ACC_STATIC) ? 0u : 1u));
            /*
             * Publish pc/sp into the frame BEFORE pushing the callee: if the
             * callee is Java, interp_invoke makes its frame current and the
             * only way back to our pc is through th->frames[].  Without this
             * the callee would return into whatever pc was last saved.
             */
            SAVE();
            st = interp_invoke(vm, th, target, total, &sp, &pushed);
            if (st == NJ_ERR_TIMEOUT) {
                /*
                 * A blocking native resumes after the call.  A monitor wait -
                 * a synchronized method, or a monitorenter inside the callee -
                 * never entered the callee's body, so the pc goes back to the
                 * invoke and the whole call is retried when the monitor frees
                 * up.  The arguments are untouched on the operand stack.
                 */
                if (th->state == NJ_THREAD_BLOCKED) {
                    pc = op_pc;
                }
                SAVE();
                return NJ_ERR_YIELD;
            }
            if (st != NJ_OK) {
                goto do_unwind;
            }
            if (pushed) {
                RELOAD();
            }
            DISPATCH();
        }

        /* ================= object creation ================= */
        L_0xbb: case 0xbb: {                                       /* new */
            nj_u2 idx = U2();
            const char *cn = nj_cp_class_name(m->owner, idx);
            nj_class *c;
            nj_ref o;
            if (!cn) THROW("java/lang/NoClassDefFoundError", NULL);
            c = nj_class_lookup(vm, cn);
            if (!c) THROW("java/lang/NoClassDefFoundError", cn);
            /* SAVE FIRST - see the note in the dispatch path above.  This is
             * the site that was found by a corpus title: `new DoorKey` ran
             * DoorKey.<clinit>, whose frame landed on top of the live operand
             * stack of the calling method and destroyed the array reference
             * and loop counter sitting there. */
            if (!(c->state == NJ_CLASS_READY)) {
                SAVE();
                if (nj_class_init_lazy(vm, c) != NJ_OK) goto do_unwind;
            }
            o = nj_new_instance(vm, c);
            if (!o) THROW("java/lang/OutOfMemoryError", NULL);
            sp->r = o; sp++;
            DISPATCH(); }
        L_0xbc: case 0xbc: {                                       /* newarray */
            nj_u1 atype = U1();
            nj_s4 len = (--sp)->i;
            nj_ref a = NULL;
            SAVE();
            if (interp_op_newarray(vm, atype, len, &a) != NJ_OK) goto do_unwind;
            sp->r = a; sp++;
            DISPATCH(); }
        L_0xbd: case 0xbd: {                                       /* anewarray */
            nj_u2 idx = U2();
            nj_s4 len = (--sp)->i;
            nj_ref a = NULL;
            SAVE();
            if (interp_op_anewarray(vm, m, idx, len, &a) != NJ_OK) goto do_unwind;
            sp->r = a; sp++;
            DISPATCH(); }
        L_0xbe: case 0xbe: {                                       /* arraylength */
            nj_ref a = (--sp)->r;
            if (!a) THROW("java/lang/NullPointerException", NULL);
            if (!nj_heap_owns_object_fast(vm, a)) {
                THROW("java/lang/VerifyError",
                      "arraylength operand is not an object reference");
            }
            sp->i = (nj_s4)a->length; sp++;
            DISPATCH(); }
        case 0xbf: {                                       /* athrow */
            nj_ref e = (--sp)->r;
            if (!e) THROW("java/lang/NullPointerException", NULL);
            if (!nj_heap_owns_object_fast(vm, e)) {
                THROW("java/lang/VerifyError",
                      "athrow operand is not an object reference");
            }
            if (!vm->exception) {
                vm->exception = e;
            }
            goto do_unwind; }
        L_0xc0: case 0xc0: {                                       /* checkcast */
            nj_u2 idx = U2();
            nj_ref o = sp[-1].r;
            if (o) {
                if (interp_op_typecheck(vm, m, idx, o, 1, NULL) != NJ_OK) {
                    SAVE();
                    goto do_unwind;
                }
            }
            DISPATCH(); }
        L_0xc1: case 0xc1: {                                       /* instanceof */
            nj_u2 idx = U2();
            nj_ref o = (--sp)->r;
            nj_s4 res = 0;
            if (o && interp_op_typecheck(vm, m, idx, o, 0, &res) != NJ_OK) {
                SAVE();
                goto do_unwind;
            }
            sp->i = res; sp++;
            DISPATCH(); }
        L_0xc2: case 0xc2: {                                       /* monitorenter */
            nj_ref o = (--sp)->r;
            int rc;
            if (!o) THROW("java/lang/NullPointerException", NULL);
            if (!nj_heap_owns_object_fast(vm, o)) {
                THROW("java/lang/VerifyError",
                      "monitorenter operand is not an object reference");
            }
            rc = nj_vm_monitor_enter(vm, th, o);
            if (rc == 1) {
                /* Contended: keep the reference, rewind, and retry when the
                 * scheduler makes this thread runnable again. */
                sp->r = o;
                sp++;
                pc = op_pc;
                SAVE();
                return NJ_ERR_YIELD;
            }
            if (rc == 2) {
                THROW("java/lang/IllegalStateException", "too many monitors");
            }
            DISPATCH(); }
        L_0xc3: case 0xc3: {                                       /* monitorexit */
            nj_ref o = (--sp)->r;
            if (!o) THROW("java/lang/NullPointerException", NULL);
            if (!nj_heap_owns_object_fast(vm, o)) {
                THROW("java/lang/VerifyError",
                      "monitorexit operand is not an object reference");
            }
            if (nj_vm_monitor_exit(vm, th, o) != 0) {
                THROW("java/lang/IllegalMonitorStateException",
                      "monitorexit without the monitor");
            }
            DISPATCH(); }
        L_0xc4: case 0xc4: {                                       /* wide */
            nj_u1 sub = U1();
            switch (sub) {
            case 0x15: { nj_u2 i = U2(); sp->bits = locals[i].bits; sp++; break; }
            case 0x16: { nj_u2 i = U2(); sp[0] = locals[i]; sp[1].bits=0u; sp+=2; break; }
            case 0x17: { nj_u2 i = U2(); sp->bits = locals[i].bits; sp++; break; }
            case 0x18: { nj_u2 i = U2(); sp[0] = locals[i]; sp[1].bits=0u; sp+=2; break; }
            case 0x19: { nj_u2 i = U2(); sp->r = locals[i].r; sp++; break; }
            case 0x36: { nj_u2 i = U2(); locals[i].bits = (--sp)->bits; break; }
            case 0x37: { nj_u2 i = U2(); sp -= 2; locals[i] = sp[0];
                         locals[i + 1u].bits = 0u; break; }
            case 0x38: { nj_u2 i = U2(); locals[i].bits = (--sp)->bits; break; }
            case 0x39: { nj_u2 i = U2(); sp -= 2; locals[i] = sp[0];
                         locals[i + 1u].bits = 0u; break; }
            case 0x3a: { nj_u2 i = U2(); locals[i].r = (--sp)->r; break; }
            case 0x84: { nj_u2 i = U2(); nj_s2 c = S2(); locals[i].i += c; break; }
            case 0xa9: { nj_u2 i = U2(); pc = (nj_u4)locals[i].i; break; }
            default:
                THROW("java/lang/VerifyError", "bad wide opcode");
            }
            DISPATCH(); }
        L_0xc5: case 0xc5: {                                       /* multianewarray */
            nj_u2 idx = U2();
            nj_u1 dims = U1();
            const char *cn = nj_cp_class_name(m->owner, idx);
            nj_class *c;
            nj_ref a;
            nj_s4 lens[NJ_MAX_DIMENSIONS];
            int k;

            if (!cn) THROW("java/lang/NoClassDefFoundError", NULL);
            if (dims == 0u || dims > (nj_u1)NJ_MAX_DIMENSIONS) {
                THROW("java/lang/VerifyError", "bad multianewarray dims");
            }
            /* The dimension sizes are pushed outermost-first. */
            for (k = (int)dims - 1; k >= 0; k--) {
                lens[k] = (--sp)->i;
                if (lens[k] < 0) {
                    THROW("java/lang/NegativeArraySizeException", NULL);
                }
            }
            c = nj_class_resolve(vm, cn);
            if (!c) THROW("java/lang/NoClassDefFoundError", cn);
            a = interp_multianew(vm, c, lens, (int)dims, 0);
            if (!a) {
                if (!vm->exception) {
                    (void)nj_throw_oom(vm);
                }
                goto do_unwind;
            }
            sp->r = a; sp++;
            DISPATCH(); }
        L_0xc6: case 0xc6: { nj_ref v = (--sp)->r; nj_s2 o = S2(); if (!v) JMP(o); DISPATCH(); }
        L_0xc7: case 0xc7: { nj_ref v = (--sp)->r; nj_s2 o = S2(); if (v) JMP(o); DISPATCH(); }
        L_0xc8: case 0xc8: {                                       /* goto_w */
            nj_s4 o = S4();
            JUMP_ABS((nj_u4)(nj_s4)((nj_s4)op_pc + o));
            DISPATCH(); }
        L_0xc9: case 0xc9: {                                       /* jsr_w */
            nj_s4 o = S4();
            sp->i = (nj_s4)pc;
            sp++;
            JUMP_ABS((nj_u4)(nj_s4)((nj_s4)op_pc + o));
            DISPATCH(); }

        default:
            /* Includes 0xba breakpoint, 0xca/0xfe/0xff impdep. */
            THROW("java/lang/VerifyError", "unsupported opcode");
        }

#undef ARRAY_HEAD
        CHECK_QUANTUM();
        continue;

        /* DISPATCH expands at each threaded handler. Share the cold exit
         * bodies so their frame saves and throws do not inflate the loop. */
yield_quantum:
        SAVE();
        return NJ_ERR_YIELD;
invalid_pc:
        THROW("java/lang/VerifyError", "code runs past the end of the method");
stack_overflow:
        THROW("java/lang/VerifyError", "operand stack overflow");

do_throw_err:
        fr->pc = pc;
        if (!vm->exception) { (void)nj_throw(vm, throw_cls, throw_msg); }

do_unwind:
        SAVE();
        if (!vm->exception) {
            (void)nj_throw(vm, "java/lang/InternalError", "unwind without exception");
        }
        /* Record where it happened, once, for diagnostics. */
        if (!vm->exception_method) {
            vm->exception_method = m;
            vm->exception_pc = (pc > 0u) ? (pc - 1u) : 0u;
        }
        if (interp_unwind(vm, th, (pc > 0u) ? (pc - 1u) : 0u, stop_depth,
                          vm->exception)) {
            RELOAD();
            continue;
        }
        return NJ_ERR_HALT;
    }

#undef DO_RETURN
#undef U1
#undef S1
#undef U2
#undef S2
#undef S4
#undef JMP
#undef JUMP_ABS
#undef SAVE
#undef RELOAD
#undef THROW
#undef PUSH_W
#undef CHECK_QUANTUM
}
