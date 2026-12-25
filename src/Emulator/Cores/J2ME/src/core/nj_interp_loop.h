/*
 * Decode a small loop once per scheduling slice. This is an
 * interpreter, even on ports without executable memory. It emits no machine
 * code, does not rewrite the class, and keeps no pointers across VM calls.
 * Local loads name the source slot directly. Intermediate results use
 * the existing operand stack as scratch registers. Only empty-stack
 * boundaries are legal branch targets and recovery points.
 */
#include "nj_bytecode_info.h"

typedef struct {
    nj_u1 op, dst, a, b;
    nj_u4 value;
} nj_loop_op;

enum {
    LOOP_LIMIT = 64, LOOP_BYTES = 112,
    LOOP_DUP = 0, LOOP_ASTORE, LOOP_LENGTH,
    LOOP_CONST, LOOP_LOAD, LOOP_REF, LOOP_STORE, LOOP_INC,
    LOOP_ADD, LOOP_SUB, LOOP_MUL, LOOP_AND, LOOP_OR, LOOP_XOR,
    LOOP_DIV, LOOP_REM, LOOP_NEG, LOOP_SHL, LOOP_SHR, LOOP_USHR,
    LOOP_BYTE, LOOP_CHAR, LOOP_SHORT,
    LOOP_GET, LOOP_PUT, LOOP_STATIC, LOOP_STATIC_REF, LOOP_SET_STATIC,
    LOOP_IALOAD, LOOP_BALOAD, LOOP_AALOAD, LOOP_CALOAD, LOOP_SALOAD,
    LOOP_IASTORE, LOOP_BASTORE, LOOP_CASTORE, LOOP_SASTORE,
    LOOP_EQ, LOOP_NE, LOOP_LT, LOOP_GE, LOOP_GT, LOOP_LE,
    LOOP_EQZ, LOOP_NEZ, LOOP_LTZ, LOOP_GEZ, LOOP_GTZ, LOOP_LEZ, LOOP_JUMP,
    LOOP_ADD_K, LOOP_MUL_K, LOOP_AND_K, LOOP_SHL_K, LOOP_USHR_K,
    LOOP_FIXED_GET, LOOP_FIXED_PUT
};

typedef struct {
    nj_u1 at, insns;
} nj_loop_origin;

typedef struct {
    nj_loop_op ops[LOOP_LIMIT];
    nj_loop_origin origin[LOOP_LIMIT];
    unsigned count;
} nj_loop_plan;

/* Return the bytecode count before the back edge, or zero on rejection.
 * The compact operands index the contiguous locals and stack of this frame. */
static unsigned nj_loop_decode(nj_vm *vm, const nj_method *m, nj_u4 first,
                               nj_u4 end, const nj_value *locals, nj_loop_plan *plan)
{
    const nj_u1 *code = m->code;
    nj_u4 changed[8] = {0};
    nj_u1 slots[LOOP_LIMIT], targets[LOOP_BYTES];
    nj_loop_origin start = {0, 0};
    unsigned n = 0, count = 0, depth = 0;
    nj_u4 pc = first;
    int conditional = code[end] != 0xa7;
    if (m->max_locals + m->max_stack > 256u) return 0;
    memset(targets, 0xff, sizeof(targets));
    while (pc < end || (conditional && pc == end)) {
        unsigned byte, pop = 0, push = 0, index, local = 0;
        nj_loop_op x = {0};
        if (n == LOOP_LIMIT || (pc == end && !depth)) return 0;
        if (!depth) {
            start.at = (nj_u1)(pc - first);
            start.insns = (nj_u1)n;
            targets[start.at] = (nj_u1)count;
        }
        ++n;
        byte = code[pc++];
        if (byte >= 0x02 && byte <= 0x08) {
            x.op = LOOP_CONST;
            x.value = byte - 3u;
            push = 1;
        } else if (byte == 0x10 || byte == 0x11) {
            if (end - pc < byte - 0x0fu) return 0;
            x.op = LOOP_CONST;
            x.value = (nj_u4)(nj_s4)(nj_s1)code[pc++];
            if (byte == 0x11) x.value = (x.value << 8) | code[pc++];
            push = 1;
        } else if (byte == 0x12 || byte == 0x13) {
            if (end - pc < byte - 0x11u) return 0;
            index = code[pc++];
            if (byte == 0x13) index = (index << 8) | code[pc++];
            if (!nj_bc_numeric_constant(m, index, &x.value)) return 0;
            x.op = LOOP_CONST;
            push = 1;
        } else if (byte == 0x15 || byte == 0x19 || byte == 0x36 ||
                   (byte >= 0x1a && byte <= 0x1d) || (byte >= 0x2a && byte <= 0x2d) ||
                   (byte >= 0x3b && byte <= 0x3e)) {
            if (byte == 0x15 || byte == 0x19 || byte == 0x36) {
                if (pc == end) return 0;
                index = code[pc++];
            } else index = byte - (byte < 0x2a ? 0x1au : byte < 0x3b ? 0x2au : 0x3bu);
            if (index >= m->max_locals) return 0;
            local = (nj_u1)index;
            if (byte >= 0x36) {
                x.op = LOOP_STORE;
                pop = 1;
            } else {
                x.op = byte == 0x19 || byte >= 0x2a ? LOOP_REF : LOOP_LOAD;
                push = 1;
            }
        } else if (byte == 0x3a || (byte >= 0x4b && byte <= 0x4e)) {
            if (byte == 0x3a && pc == end) return 0;
            index = byte == 0x3a ? code[pc++] : byte - 0x4bu;
            if (index >= m->max_locals) return 0;
            x.op = LOOP_ASTORE;
            local = (nj_u1)index;
            pop = 1;
        } else if (byte == 0x84) {
            if (end - pc < 2u || code[pc] >= m->max_locals) return 0;
            x.op = LOOP_INC;
            local = code[pc++];
            x.value = (nj_u4)(nj_s4)(nj_s1)code[pc++];
        } else if (byte >= 0xb2 && byte <= 0xb5) {
            const nj_field *f;
            if (end - pc < 2u) return 0;
            index = ((unsigned)code[pc] << 8) | code[pc + 1u];
            pc += 2u;
            if (byte >= 0xb4) {
                f = nj_bc_instance_field(vm, m->owner, index);
                if (!f || f->ptype != NJ_PT_INT) return 0;
                x.op = byte == 0xb4 ? LOOP_GET : LOOP_PUT;
                pop = byte == 0xb4 ? 1 : 2;
                push = byte == 0xb4;
            } else {
                f = nj_bc_static_field(vm, m->owner, index);
                if (!f || f->owner->state != NJ_CLASS_READY) return 0;
                if (f->ptype == NJ_PT_OBJECT && byte == 0xb2) x.op = LOOP_STATIC_REF;
                else if (f->ptype == NJ_PT_INT)
                    x.op = byte == 0xb2 ? LOOP_STATIC : LOOP_SET_STATIC;
                else return 0;
                pop = byte == 0xb3;
                push = byte == 0xb2;
            }
            x.value = f->offset;
        } else if ((byte >= 0x99 && byte <= 0xa4) || byte == 0xa7) {
            nj_s2 rel;
            if (pc - 1u == end) {
                /* The caller already took this backward conditional. Decode
                 * its inverse as a forward exit, and count the back edge
                 * once just like goto. The JVM test pairs are eq/ne, lt/ge,
                 * gt/le, starting at 0x99. */
                if (byte > 0xa4) return 0;
                byte = 0x99u + ((byte - 0x99u) ^ 1u);
                rel = 3;
            } else {
                if (end - pc < 2u) return 0;
                rel = (nj_s2)(((unsigned)code[pc] << 8) | code[pc + 1u]);
                if (rel <= 0) return 0;
            }
            x.op = byte == 0xa7 ? LOOP_JUMP : byte < 0x9f ?
                    (nj_u1)(LOOP_EQZ + byte - 0x99u) : (nj_u1)(LOOP_EQ + byte - 0x9fu);
            x.value = pc - 1u - first + (unsigned)rel;
            pc += 2u;
            pop = byte == 0xa7 ? 0 : byte < 0x9f ? 1 : 2;
            if (depth != pop) return 0;
        } else {
            pop = 2;
            push = 1;
            switch (byte) {
            case 0x59: x.op = LOOP_DUP; pop = 1; push = 2; break;
            case 0xbe: x.op = LOOP_LENGTH; pop = 1; break;
            case 0x60: x.op = LOOP_ADD; break;
            case 0x64: x.op = LOOP_SUB; break;
            case 0x68: x.op = LOOP_MUL; break;
            case 0x6c: x.op = LOOP_DIV; break;
            case 0x70: x.op = LOOP_REM; break;
            case 0x74: x.op = LOOP_NEG; pop = 1; break;
            case 0x78: x.op = LOOP_SHL; break;
            case 0x7a: x.op = LOOP_SHR; break;
            case 0x7c: x.op = LOOP_USHR; break;
            case 0x7e: x.op = LOOP_AND; break;
            case 0x80: x.op = LOOP_OR; break;
            case 0x82: x.op = LOOP_XOR; break;
            case 0x91: x.op = LOOP_BYTE; pop = 1; break;
            case 0x92: x.op = LOOP_CHAR; pop = 1; break;
            case 0x93: x.op = LOOP_SHORT; pop = 1; break;
            case 0x2e: x.op = LOOP_IALOAD; x.value = NJ_ARRAY_T_INT; break;
            case 0x32: x.op = LOOP_AALOAD; x.value = NJ_ARRAY_T_REF; break;
            case 0x33: x.op = LOOP_BALOAD; x.value = NJ_ARRAY_T_BYTE; break;
            case 0x34: x.op = LOOP_CALOAD; x.value = NJ_ARRAY_T_CHAR; break;
            case 0x35: x.op = LOOP_SALOAD; x.value = NJ_ARRAY_T_SHORT; break;
            case 0x4f: x.op = LOOP_IASTORE; x.value = NJ_ARRAY_T_INT; pop = 3; push = 0; break;
            case 0x54: x.op = LOOP_BASTORE; x.value = NJ_ARRAY_T_BYTE; pop = 3; push = 0; break;
            case 0x55: x.op = LOOP_CASTORE; x.value = NJ_ARRAY_T_CHAR; pop = 3; push = 0; break;
            case 0x56: x.op = LOOP_SASTORE; x.value = NJ_ARRAY_T_SHORT; pop = 3; push = 0; break;
            default: return 0;
            }
        }
        if (depth < pop || depth - pop + push > m->max_stack) return 0;
        depth -= pop;
        /* Stores must finish a statement. This keeps replay of the current
         * expression side-effect free, and local aliases valid until use. */
        if (!push && depth) return 0;
        if (pop) x.a = slots[depth];
        if (pop >= 2) x.b = slots[depth + 1u];
        if (x.op == LOOP_LOAD || x.op == LOOP_REF) {
            slots[depth++] = (nj_u1)local;
            continue;
        }
        if (x.op == LOOP_DUP) {
            ++depth;
            if (x.a < m->max_locals) {
                slots[depth++] = x.a;
                continue;
            }
        }
        if (push) {
            x.dst = (nj_u1)(m->max_locals + depth);
            slots[depth++] = x.dst;
        } else if (pop == 3) {
            x.dst = slots[depth + 2u]; /* value for an array store */
        } else if (x.op == LOOP_INC || x.op == LOOP_STORE || x.op == LOOP_ASTORE) {
            changed[local >> 5] |= 1u << (local & 31u);
            x.dst = (nj_u1)local;
            /* Send a computed value straight to the destination local.
             * Direct local-to-local assignments still need a move. */
            if (pop && x.a >= m->max_locals && count &&
                plan->ops[count - 1u].dst == x.a) {
                nj_loop_op *prev = &plan->ops[count - 1u];
                int ref = prev->op == LOOP_STATIC_REF || prev->op == LOOP_AALOAD;
                if (ref != (x.op == LOOP_ASTORE)) return 0;
                prev->dst = x.dst;
                continue;
            }
        } else if (x.op >= LOOP_EQ && x.op <= LOOP_JUMP) {
            x.dst = (nj_u1)n; /* replaced by the target after decoding */
        }
        if (pop == 2 && push && count && x.b >= m->max_locals &&
            plan->ops[count - 1u].op == LOOP_CONST && plan->ops[count - 1u].dst == x.b) {
            switch (x.op) {
            case LOOP_ADD: x.op = LOOP_ADD_K; break;
            case LOOP_MUL: x.op = LOOP_MUL_K; break;
            case LOOP_AND: x.op = LOOP_AND_K; break;
            case LOOP_SHL: x.op = LOOP_SHL_K; break;
            case LOOP_USHR: x.op = LOOP_USHR_K; break;
            default: break;
            }
            if (x.op >= LOOP_ADD_K && x.op <= LOOP_USHR_K) x.value = plan->ops[--count].value;
        }
        plan->origin[count] = start;
        plan->ops[count++] = x;
    }
    if (depth || !count) return 0;
    for (unsigned i = 0; i < count; ++i) {
        nj_loop_op *u = &plan->ops[i];
        /* An unmodified local has the same receiver throughout this slice.
         * There are no safepoints in the loop. Check the object once, but
         * keep the index check on every array access. A bad speculative
         * operand just disables this plan, even on an untaken path. */
        if ((u->op == LOOP_GET || u->op == LOOP_PUT ||
             (u->op >= LOOP_IALOAD && u->op <= LOOP_SASTORE)) &&
            u->a < m->max_locals && !(changed[u->a >> 5] & (1u << (u->a & 31u)))) {
            nj_ref obj = locals[u->a].r;
            if (!obj || !nj_heap_owns_object_fast(vm, obj)) return 0;
            if (u->op == LOOP_GET || u->op == LOOP_PUT) {
                if (obj->size < u->value + sizeof(nj_s4)) return 0;
                u->op = u->op == LOOP_GET ? LOOP_FIXED_GET : LOOP_FIXED_PUT;
            } else {
                if (obj->kind != NJ_OBJ_ARRAY || obj->aflags != u->value) return 0;
                u->value = 0; /* no dynamic kind guard required */
            }
        }
        if (u->op < LOOP_EQ || u->op > LOOP_JUMP) continue;
        if (u->value >= end - first) {
            u->dst = 0; /* a taken exit resumes at the expression start */
        } else {
            unsigned j = targets[u->value];
            if (j <= i || j >= count || plan->ops[j].op == LOOP_JUMP) return 0;
            u->value = plan->origin[j].insns - u->dst;
            u->dst = (nj_u1)j;
        }
    }
    plan->count = count;
    return n - (unsigned)conditional;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static nj_u4 nj_run_loop(nj_vm *vm, const nj_frame *fr, nj_u4 end, nj_u4 *pc,
                         nj_u4 budget)
{
    nj_loop_plan plan;
    nj_u4 first = *pc, done = 0, skipped = 0;
    nj_value *r = fr->locals;
    unsigned n;
    const nj_loop_op *u, *limit;
    if (fr->stack != r + fr->m->max_locals) return 0;
    n = nj_loop_decode(vm, fr->m, first, end, r, &plan);
    if (!n) return 0;
    limit = plan.ops + plan.count;
    /* Reserve a whole iteration including its back edge. The caller still
     * charges the goto that brought us here. No calls or GC inside a slice. */
    while (budget - done > n) {
        skipped = 0;
        for (u = plan.ops; u < limit; ++u) {
            switch (u->op) {
            case LOOP_DUP: r[u->dst] = r[u->a]; break;
            case LOOP_ASTORE: r[u->dst].r = r[u->a].r; break;
            case LOOP_LENGTH: {
                nj_ref a = r[u->a].r;
                if (!a || !nj_heap_owns_object_fast(vm, a) || a->kind != NJ_OBJ_ARRAY)
                    goto resume;
                r[u->dst].bits = a->length;
                break;
            }
            case LOOP_ADD_K: r[u->dst].bits = r[u->a].bits + u->value; break;
            case LOOP_MUL_K: r[u->dst].bits = r[u->a].bits * u->value; break;
            case LOOP_AND_K: r[u->dst].bits = r[u->a].bits & u->value; break;
            case LOOP_SHL_K: r[u->dst].bits = r[u->a].bits << (u->value & 31u); break;
            case LOOP_USHR_K: r[u->dst].bits = r[u->a].bits >> (u->value & 31u); break;
            case LOOP_CONST: r[u->dst].bits = u->value; break;
            case LOOP_STORE: r[u->dst].bits = r[u->a].bits; break;
            case LOOP_INC: r[u->dst].bits += u->value; break;
            case LOOP_ADD: r[u->dst].bits = r[u->a].bits + r[u->b].bits; break;
            case LOOP_SUB: r[u->dst].bits = r[u->a].bits - r[u->b].bits; break;
            case LOOP_MUL: r[u->dst].bits = r[u->a].bits * r[u->b].bits; break;
            case LOOP_AND: r[u->dst].bits = r[u->a].bits & r[u->b].bits; break;
            case LOOP_OR: r[u->dst].bits = r[u->a].bits | r[u->b].bits; break;
            case LOOP_XOR: r[u->dst].bits = r[u->a].bits ^ r[u->b].bits; break;
            case LOOP_SHL: r[u->dst].bits = r[u->a].bits << (r[u->b].bits & 31u); break;
            case LOOP_SHR: r[u->dst].i = r[u->a].i >> (r[u->b].bits & 31u); break;
            case LOOP_USHR: r[u->dst].bits = r[u->a].bits >> (r[u->b].bits & 31u); break;
            case LOOP_BYTE: r[u->dst].i = (nj_s1)r[u->a].i; break;
            case LOOP_CHAR: r[u->dst].bits = (nj_u2)r[u->a].bits; break;
            case LOOP_SHORT: r[u->dst].i = (nj_s2)r[u->a].i; break;
            case LOOP_NEG: r[u->dst].bits = 0u - r[u->a].bits; break;
            case LOOP_DIV: case LOOP_REM: {
                nj_s4 a = r[u->a].i, b = r[u->b].i;
                if (!b) goto resume;
                /* Java wraps MIN_VALUE / -1. Avoid signed C overflow. */
                if (b == -1) r[u->dst].bits = u->op == LOOP_DIV ? 0u - (nj_u4)a : 0u;
                else r[u->dst].i = u->op == LOOP_DIV ? a / b : a % b;
                break;
            }
            case LOOP_EQ: if (r[u->a].i == r[u->b].i) goto jump; break;
            case LOOP_NE: if (r[u->a].i != r[u->b].i) goto jump; break;
            case LOOP_LT: if (r[u->a].i <  r[u->b].i) goto jump; break;
            case LOOP_GE: if (r[u->a].i >= r[u->b].i) goto jump; break;
            case LOOP_GT: if (r[u->a].i >  r[u->b].i) goto jump; break;
            case LOOP_LE: if (r[u->a].i <= r[u->b].i) goto jump; break;
            case LOOP_EQZ: if (r[u->a].i == 0) goto jump; break;
            case LOOP_NEZ: if (r[u->a].i != 0) goto jump; break;
            case LOOP_LTZ: if (r[u->a].i <  0) goto jump; break;
            case LOOP_GEZ: if (r[u->a].i >= 0) goto jump; break;
            case LOOP_GTZ: if (r[u->a].i >  0) goto jump; break;
            case LOOP_LEZ: if (r[u->a].i <= 0) goto jump; break;
            case LOOP_JUMP:
jump:
                if (!u->dst) goto resume;
                skipped += u->value;
                u = plan.ops + u->dst - 1u;
                break;
            case LOOP_STATIC: r[u->dst].bits = vm->statics[u->value].bits; break;
            case LOOP_STATIC_REF: r[u->dst].r = vm->statics[u->value].r; break;
            case LOOP_SET_STATIC: vm->statics[u->value].bits = r[u->a].bits; break;
            case LOOP_FIXED_GET:
                r[u->dst].i = *(nj_s4 *)((nj_u1 *)r[u->a].r + u->value);
                break;
            case LOOP_FIXED_PUT:
                *(nj_s4 *)((nj_u1 *)r[u->a].r + u->value) = r[u->b].i;
                break;
            case LOOP_GET: case LOOP_PUT: {
                nj_ref obj = r[u->a].r;
                nj_s4 *field;
                if (!obj || !nj_heap_owns_object_fast(vm, obj) ||
                    obj->size < u->value + sizeof(nj_s4)) goto resume;
                field = (nj_s4 *)((nj_u1 *)obj + u->value);
                if (u->op == LOOP_GET) r[u->dst].i = *field;
                else *field = r[u->b].i;
                break;
            }
            case LOOP_IALOAD: case LOOP_BALOAD: case LOOP_AALOAD:
            case LOOP_CALOAD: case LOOP_SALOAD: case LOOP_IASTORE:
            case LOOP_BASTORE: case LOOP_CASTORE: case LOOP_SASTORE: {
                nj_ref array = r[u->a].r;
                nj_u4 i = r[u->b].bits;
                if (u->value && (!array || !nj_heap_owns_object_fast(vm, array) ||
                    array->kind != NJ_OBJ_ARRAY || array->aflags != u->value)) goto resume;
                if (i >= array->length) goto resume;
                switch (u->op) {
                case LOOP_IALOAD: r[u->dst].i = ((nj_s4 *)array->u.bytes)[i]; break;
                case LOOP_BALOAD: r[u->dst].i = ((nj_s1 *)array->u.bytes)[i]; break;
                case LOOP_AALOAD: r[u->dst].r = array->u.refs[i]; break;
                case LOOP_CALOAD: r[u->dst].i = ((nj_u2 *)array->u.bytes)[i]; break;
                case LOOP_SALOAD: r[u->dst].i = ((nj_s2 *)array->u.bytes)[i]; break;
                case LOOP_IASTORE: ((nj_s4 *)array->u.bytes)[i] = r[u->dst].i; break;
                case LOOP_BASTORE: ((nj_s1 *)array->u.bytes)[i] = (nj_s1)r[u->dst].i; break;
                case LOOP_CASTORE: ((nj_u2 *)array->u.bytes)[i] = (nj_u2)r[u->dst].bits; break;
                case LOOP_SASTORE: ((nj_s2 *)array->u.bytes)[i] = (nj_s2)r[u->dst].i; break;
                }
                break;
            }
            }
        }
        done += n + 1u - skipped;
    }
    return done;
resume: {
        nj_loop_origin origin = plan.origin[u - plan.ops];
        *pc = first + origin.at;
        return done + origin.insns - skipped;
    }
}
