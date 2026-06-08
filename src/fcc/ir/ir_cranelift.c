#include "ir_cranelift.h"
#include "cranelift.h"

#include <assert.h>
#include <string.h>

struct cranelift_module {
    union {
        struct ir_module;
        struct ir_module base;
    };

    struct arena arena;
    struct report *report;
    struct target *target;
    struct CraneliftModule *module;
};

struct cranelift_builder {
    union {
        struct ir_builder;
        struct ir_builder base;
    };

    struct ir_module *module;
    struct ir_block *bb_current;

    bool bb_exist;
    CraneliftBlock bb_entry;
    CraneliftContext fn_context;

    struct ir_function *function;
    struct CraneliftBuilder *builder;
};

struct ir_type {
    bool is_address;
    size_t size;
    size_t align;
    struct list_head lowered;
    struct list_head node;
};

struct ir_lowered_type {
    size_t offset;
    CraneliftType type;
    struct list_head node;
};

static inline void ir_type_init(struct ir_type *type, size_t size, size_t align, bool is_address)
{
    type->size = size;
    type->align = align;
    type->is_address = is_address;
    INIT_LIST_HEAD(&type->node);
    INIT_LIST_HEAD(&type->lowered);
}

static inline CraneliftType cranelift_type_from(struct ir_type *type)
{
    assert(!type->is_address);
    auto first = list_first_entry(&type->lowered, struct ir_lowered_type, node);
    return first->type;
}

static inline size_t ir_lowered_alignof(struct ir_type *type, struct ir_lowered_type *lowered)
{
    size_t align = type->align;
    if (lowered->offset != 0) {
        size_t offset_align = lowered->offset & -lowered->offset;
        align = align < offset_align ? align : offset_align;
    }

    return align;
}

static inline void ir_type_add_lowered(struct arena *arena, struct ir_type *type, CraneliftType cranelift_type,
                                       size_t offset)
{
    struct ir_lowered_type *new = arena_bump(arena, sizeof *new);
    new->type = cranelift_type;
    new->offset = offset;
    list_add_tail(&new->node, &type->lowered);
}

struct ir_block {
    CraneliftBlock block;
    struct list_head params;
};

struct ir_signature_param {
    bool is_variadic;
    struct ir_type *type;
    enum ir_param_kind kind;
    enum ir_extend_kind extend;
    struct list_head node;
};

static inline size_t count_lowered_param(struct ir_signature_param *param)
{
    if (param->kind != IR_PARAM_NONE)
        return 1;

    return list_count_nodes(&param->type->lowered);
}

struct ir_signature {
    bool is_vararg;
    struct list_head params;
    struct ir_type *result_ty;
    struct CraneliftSignature *sig;
};

static size_t count_lowered_signature(struct ir_signature *sig)
{
    size_t count = 0;
    struct ir_signature_param *it;

    list_for_each_entry (it, &sig->params, node) {
        count += count_lowered_param(it);
    }

    return count;
}

struct ir_const {
    size_t num_bytes;
    u8 *bytes;

    size_t num_globals;
    struct CraneliftGlobalRef *globals;

    size_t num_functions;
    struct CraneliftFuncRef *functions;
};

static void ir_const_init(struct ir_module *ctx, struct ir_const *value, struct ir_type *type)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    memset(value, 0, sizeof *value);
    value->num_bytes = type->size;

    value->bytes = arena_bump(&module->arena, type->size);
    memset(value->bytes, 0, type->size);
}

static struct ir_const *ir_const_new(struct ir_module *ctx, struct ir_type *type)
{
    auto module = container_of(ctx, struct cranelift_module, base);
    struct ir_const *new = arena_bump(&module->arena, sizeof *new);
    ir_const_init(ctx, new, type);
    return new;
}

struct ir_global {
    union {
        struct ir_const;
        struct ir_const base;
    };

    CraneliftGlobal global;
};

static struct ir_global *ir_global_new(struct ir_module *ctx, CraneliftGlobal global)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_global *value = arena_bump(&module->arena, sizeof *value);
    ir_const_init(ctx, &value->base, ir_type_ptr(ctx));

    value->global = global;
    value->num_globals = 1;
    value->globals = arena_bump(&module->arena, sizeof(struct CraneliftGlobalRef));

    value->globals[0] = (struct CraneliftGlobalRef){
        .offset = 0,
        .global = global,
    };

    return value;
}

struct ir_function {
    union {
        struct ir_const;
        struct ir_const base;
    };

    const char *name;
    CraneliftFunction func;
    struct ir_signature *sig;
};

static struct ir_function *ir_function_new(struct ir_module *ctx, const char *name, struct ir_signature *sig,
                                           CraneliftFunction fn_value)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_function *value = arena_bump(&module->arena, sizeof *value);
    ir_const_init(ctx, &value->base, ir_type_ptr(ctx));

    value->sig = sig;
    value->name = name;
    value->func = fn_value;

    value->num_functions = 1;
    value->functions = arena_bump(&module->arena, sizeof(struct CraneliftFuncRef));

    value->functions[0] = (struct CraneliftFuncRef){
        .offset = 0,
        .func = fn_value,
    };

    return value;
}

struct variadic_usage {
    size_t gp_used;
    size_t fp_used;
    size_t stack_bytes;
};

static inline bool cranelift_type_is_fp(CraneliftType type)
{
    return type == CRANELIFT_TYPE_F32 || type == CRANELIFT_TYPE_F64;
}

static inline void cranelift_variadic_usage_add(struct cranelift_module *module, struct variadic_usage *usage,
                                                CraneliftType type)
{
    if (cranelift_type_is_fp(type)) {
        if (usage->fp_used < module->target->num_fpregs) {
            usage->fp_used++;
        } else {
            usage->stack_bytes = aligned(usage->stack_bytes, 8);
            usage->stack_bytes += 8;
        }
    } else {
        if (usage->gp_used < module->target->num_gpregs) {
            usage->gp_used++;
        } else {
            usage->stack_bytes = aligned(usage->stack_bytes, 8);
            usage->stack_bytes += 8;
        }
    }
}

static struct variadic_usage cranelift_variadic_usage(struct cranelift_module *module, struct ir_signature *sig)
{
    struct variadic_usage usage = {
        .gp_used = 0,
        .fp_used = 0,
        .stack_bytes = 0,
    };

    struct ir_signature_param *it;
    list_for_each_entry (it, &sig->params, node) {
        if (it->is_variadic)
            break;

        if (it->kind == IR_PARAM_SRET) {
            cranelift_variadic_usage_add(module, &usage, CRANELIFT_TYPE_I64);
            continue;
        }

        if (it->kind == IR_PARAM_BYVAL) {
            usage.stack_bytes = aligned(usage.stack_bytes, 8);
            usage.stack_bytes += aligned(it->type->size, 8);
            continue;
        }

        struct ir_lowered_type *lowered;
        list_for_each_entry (lowered, &it->type->lowered, node) {
            cranelift_variadic_usage_add(module, &usage, lowered->type);
        }
    }

    return usage;
}

static void cranelift_variadic_signature_for_linux(struct cranelift_module *module, struct CraneliftSignature *sig,
                                                   struct variadic_usage usage)
{
    for (size_t i = usage.gp_used; i < module->target->num_gpregs; i++) {
        cranelift_signature_add_param(sig, CRANELIFT_TYPE_I64);
    }

    for (size_t i = usage.fp_used; i < module->target->num_fpregs; i++) {
        cranelift_signature_add_param(sig, CRANELIFT_TYPE_F64);
    }
}

static inline struct ir_value *ir_value_from(CraneliftValue value)
{
    return (struct ir_value *)((uintptr_t)value << 1 | 1);
}

static inline CraneliftValue cranelift_value_from(struct ir_value *value)
{
    return (CraneliftValue)((uintptr_t)value >> 1);
}

static inline enum CraneliftLinkage cranelift_linkage_from(enum ir_linkage linkage)
{
    switch (linkage) {
    case IR_LINKAGE_LOCAL:
    case IR_LINKAGE_INLINE:
        return CRANELIFT_LINKAGE_LOCAL;

    case IR_LINKAGE_IMPORT:
        return CRANELIFT_LINKAGE_IMPORT;

    case IR_LINKAGE_EXPORT:
        return CRANELIFT_LINKAGE_EXPORT;

    default:
        unreachable();
    }
}

static void ir_const_merge(struct ir_module *ctx, struct ir_const *dest, struct ir_const *src, size_t offset)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    if (src->num_globals > 0) {
        size_t num_globals = src->num_globals + dest->num_globals;
        struct CraneliftGlobalRef *globals = arena_bump(&module->arena, num_globals * sizeof *globals);

        if (dest->num_globals > 0) {
            memcpy(globals, dest->globals, dest->num_globals * sizeof *globals);
        }

        for (size_t i = 0; i < src->num_globals; i++) {
            globals[dest->num_globals + i] = src->globals[i];
            globals[dest->num_globals + i].offset += offset;
        }

        dest->globals = globals;
        dest->num_globals = num_globals;
    }

    if (src->num_functions > 0) {
        size_t num_functions = src->num_functions + dest->num_functions;
        struct CraneliftFuncRef *functions = arena_bump(&module->arena, num_functions * sizeof *functions);

        if (dest->num_functions > 0) {
            memcpy(functions, dest->functions, dest->num_functions * sizeof *functions);
        }

        for (size_t i = 0; i < src->num_functions; i++) {
            functions[dest->num_functions + i] = src->functions[i];
            functions[dest->num_functions + i].offset += offset;
        }

        dest->functions = functions;
        dest->num_functions = num_functions;
    }
}

struct ir_module *cranelift_module_new(struct driver *driver, enum opt_level level)
{
    static struct ir_module_vtable cranelift_module_vtable = {
        .fn_array = cranelift_module_array,
        .fn_builder_new = cranelift_builder_new,
        .fn_fconst = cranelift_module_fconst,
        .fn_finish = cranelift_module_del,
        .fn_function = cranelift_module_function,
        .fn_function_addr = cranelift_module_function_addr,
        .fn_global = cranelift_module_global,
        .fn_global_addr = cranelift_module_global_addr,
        .fn_iconst = cranelift_module_iconst,
        .fn_pconst = cranelift_module_pconst,
        .fn_signature_add_param = cranelift_ir_signature_add_param,
        .fn_signature_new = cranelift_ir_signature_new,
        .fn_signature_set_return = cranelift_ir_signature_set_return,
        .fn_string = cranelift_module_string,
        .fn_struct = cranelift_module_struct,
        .fn_type_array = cranelift_module_type_array,
        .fn_type_f128 = cranelift_module_type_f128,
        .fn_type_f32 = cranelift_module_type_f32,
        .fn_type_f64 = cranelift_module_type_f64,
        .fn_type_f80 = cranelift_module_type_f80,
        .fn_type_i1 = cranelift_module_type_i1,
        .fn_type_i128 = cranelift_module_type_i128,
        .fn_type_i16 = cranelift_module_type_i16,
        .fn_type_i32 = cranelift_module_type_i32,
        .fn_type_i64 = cranelift_module_type_i64,
        .fn_type_i8 = cranelift_module_type_i8,
        .fn_type_ptr = cranelift_module_type_ptr,
        .fn_type_struct = cranelift_module_type_struct,
        .fn_write_ir = cranelift_module_write_ir,
        .fn_write_obj = cranelift_module_write_obj,
    };

    struct cranelift_module *new = arena_bump(&driver->arena, sizeof *new);
    memset(new, 0, sizeof *new);

    arena_init(&new->arena);
    new->report = &driver->report;
    new->vtable = &cranelift_module_vtable;
    new->target = &driver->target;

    enum CraneliftOptLevel opt_level;
    if (level == OPT_LEVEL_O0) {
        opt_level = CRANELIFT_OPT_NONE;
    } else if (level == OPT_LEVEL_OS) {
        opt_level = CRANELIFT_OPT_SPEED_AND_SIZE;
    } else {
        opt_level = CRANELIFT_OPT_SPEED;
    }

#ifndef NDEBUG
    constexpr bool verify = true;
#else
    constexpr bool verify = false;
#endif

    struct target *target = &driver->target;
    new->module = cranelift_module_create(target->triple, opt_level, verify);

    return &new->base;
}

static struct ir_type *cranelift_builtin_type(struct ir_module *ctx, size_t size, size_t align, CraneliftType type)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_type *new = arena_bump(&module->arena, sizeof *new);
    ir_type_init(new, size, align, false);
    ir_type_add_lowered(&module->arena, new, type, 0);

    return new;
}

struct ir_type *cranelift_module_type_i1(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 1, 1, CRANELIFT_TYPE_I8);
}

struct ir_type *cranelift_module_type_i8(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 1, 1, CRANELIFT_TYPE_I8);
}

struct ir_type *cranelift_module_type_i16(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 2, 2, CRANELIFT_TYPE_I16);
}

struct ir_type *cranelift_module_type_i32(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 4, 4, CRANELIFT_TYPE_I32);
}

struct ir_type *cranelift_module_type_i64(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 8, 8, CRANELIFT_TYPE_I64);
}

struct ir_type *cranelift_module_type_i128(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 16, 16, CRANELIFT_TYPE_I128);
}

struct ir_type *cranelift_module_type_f32(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 4, 4, CRANELIFT_TYPE_F32);
}

struct ir_type *cranelift_module_type_f64(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 8, 8, CRANELIFT_TYPE_F64);
}

struct ir_type *cranelift_module_type_f80(struct ir_module *ctx)
{
    // todo: report_fatal_error(ctx->report, "f80 is not supported on this backend");
    return cranelift_module_type_f64(ctx);
}

struct ir_type *cranelift_module_type_f128(struct ir_module *ctx)
{
    // todo: report_fatal_error(ctx->report, "f128 is not supported on this backend");
    return cranelift_module_type_f64(ctx);
}

struct ir_type *cranelift_module_type_ptr(struct ir_module *ctx)
{
    return cranelift_builtin_type(ctx, 8, 8, CRANELIFT_TYPE_I64);
}

struct ir_type *cranelift_module_type_array(struct ir_module *ctx, size_t num_elem, struct ir_type *elem_ty)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_type *new = arena_bump(&module->arena, sizeof *new);
    ir_type_init(new, num_elem * elem_ty->size, elem_ty->align, true);

    for (size_t i = 0; i < num_elem; i++) {
        struct ir_lowered_type *it;
        list_for_each_entry (it, &elem_ty->lowered, node) {
            ir_type_add_lowered(&module->arena, new, it->type, i * elem_ty->size + it->offset);
        }
    }

    return new;
}

struct ir_type *cranelift_module_type_struct(struct ir_module *ctx, const char *name, size_t num_fields,
                                             struct ir_type *fields[])
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_type *new = arena_bump(&module->arena, sizeof *new);
    ir_type_init(new, 0, 1, true);

    size_t align = 1;
    size_t offset = 0;

    for (size_t i = 0; i < num_fields; i++) {
        struct ir_type *field = fields[i];
        offset = aligned(offset, field->align);

        struct ir_lowered_type *it;
        list_for_each_entry (it, &field->lowered, node) {
            ir_type_add_lowered(&module->arena, new, it->type, offset + it->offset);
        }

        offset += field->size;
        align = field->align > align ? field->align : align;
    }

    new->size = aligned(offset, align);
    new->align = align;
    return new;
}

struct ir_signature *cranelift_ir_signature_new(struct ir_module *ctx, bool is_vararg)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_signature *new = arena_bump(&module->arena, sizeof *new);
    memset(new, 0, sizeof *new);

    new->is_vararg = is_vararg;
    INIT_LIST_HEAD(&new->params);
    new->sig = cranelift_signature_create(module->module);

    return new;
}

void cranelift_ir_signature_set_return(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                                       enum ir_extend_kind extend)
{
    sig->result_ty = type;

    struct ir_lowered_type *it;
    list_for_each_entry (it, &type->lowered, node) {
        cranelift_signature_add_return(sig->sig, it->type);
    }
}

void cranelift_ir_signature_add_param(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                                      enum ir_param_kind kind, enum ir_extend_kind extend, bool noundef,
                                      bool is_variadic)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_signature_param *new = arena_bump(&module->arena, sizeof *new);
    *new = (struct ir_signature_param){
        .kind = kind,
        .type = type,
        .extend = extend,
        .is_variadic = is_variadic,
    };

    list_add_tail(&new->node, &sig->params);

    if (!is_variadic || !(target_is_darwin(module->target) && target_is_aarch64(module->target))) {
        if (kind == IR_PARAM_BYVAL) {
            cranelift_signature_add_param_by_val(sig->sig, CRANELIFT_TYPE_I64, new->type->size);
        } else if (kind == IR_PARAM_SRET) {
            cranelift_signature_add_param_struct_return(sig->sig, CRANELIFT_TYPE_I64);
        } else {
            struct ir_lowered_type *it;
            list_for_each_entry (it, &new->type->lowered, node) {
                cranelift_signature_add_param(sig->sig, it->type);
            }
        }
    }
}

struct ir_function *cranelift_module_function(struct ir_module *ctx, struct ir_signature *sig, const char *name,
                                              enum ir_linkage linkage, bool noreturn)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    if (target_is_linux(module->target) || target_is_x86_64(module->target)) {
        if (sig->is_vararg && linkage != IR_LINKAGE_IMPORT) {
            struct variadic_usage usage = cranelift_variadic_usage(module, sig);
            cranelift_variadic_signature_for_linux(module, sig->sig, usage);
        }
    }

    CraneliftFunction func =
        cranelift_declare_function(module->module, sig->sig, name, cranelift_linkage_from(linkage));

    if (linkage == IR_LINKAGE_IMPORT) {
        cranelift_signature_destroy(sig->sig);
    }

    return ir_function_new(ctx, name, sig, func);
}

struct ir_const *cranelift_module_function_addr(struct ir_module *ctx, struct ir_function *fn)
{
    return &fn->base;
}

struct ir_global *cranelift_module_global(struct ir_module *ctx, const char *name, struct ir_type *type,
                                          struct ir_const *init, enum ir_linkage linkage, bool is_const)
{
    auto module = container_of(ctx, struct cranelift_module, base);
    CraneliftGlobal global = cranelift_declare_global(module->module, name, cranelift_linkage_from(linkage), is_const);

    if (init != nullptr) {
        cranelift_global_init(module->module, global, init->num_bytes, init->bytes, init->num_globals, init->globals,
                              init->num_functions, init->functions);
    }

    return ir_global_new(ctx, global);
}

struct ir_const *cranelift_module_global_addr(struct ir_module *ctx, struct ir_global *global)
{
    return &global->base;
}

struct ir_const *cranelift_module_string(struct ir_module *ctx, size_t len, const char *str)
{
    struct ir_type *type = ir_type_array(ctx, len + 1, ir_type_i8(ctx));
    struct ir_const *init = ir_const_new(ctx, type);
    memcpy(init->bytes, str, len);
    init->bytes[len] = '\0';
    return init;
}

static inline void f64_memcpy(void *dest, f64 src, size_t size)
{
    switch (size) {
    case 4: {
        f32 v = src;
        memcpy(dest, &v, size);
        return;
    }

    case 8: {
        f64 v = src;
        memcpy(dest, &v, size);
        return;
    }

    default:
        unreachable();
    }
}

struct ir_const *cranelift_module_pconst(struct ir_module *ctx, u64 value)
{
    struct ir_type *ptr_ty = ir_type_ptr(ctx);
    struct ir_const *new = ir_const_new(ctx, ptr_ty);
    memcpy(new->bytes, &value, ptr_ty->size);
    return new;
}

struct ir_const *cranelift_module_iconst(struct ir_module *ctx, struct ir_type *type, struct mpi value)
{
    struct ir_const *init = ir_const_new(ctx, type);
    mpi_memcpy(init->bytes, value, type->size);
    return init;
}

struct ir_const *cranelift_module_fconst(struct ir_module *ctx, struct ir_type *type, f64 value)
{
    struct ir_const *new = ir_const_new(ctx, type);
    f64_memcpy(new->bytes, value, type->size);
    return new;
}

struct ir_const *cranelift_module_array(struct ir_module *ctx, struct ir_type *arr_ty, size_t num_elem,
                                        struct ir_const *elems[])
{
    struct ir_const *new = ir_const_new(ctx, arr_ty);

    size_t offset = 0;
    for (size_t i = 0; i < num_elem; i++) {
        size_t size = elems[i]->num_bytes;
        assert(offset + size <= arr_ty->size);

        memcpy(new->bytes + offset, elems[i]->bytes, size);
        ir_const_merge(ctx, new, elems[i], offset);
        offset += size;
    }

    return new;
}

static inline size_t ir_type_next_offset(struct ir_type *type, size_t offset)
{
    struct ir_lowered_type *it;
    list_for_each_entry (it, &type->lowered, node) {
        if (it->offset >= offset)
            return it->offset;
    }

    assert(offset == type->size);
    return offset;
}

struct ir_const *cranelift_module_struct(struct ir_module *ctx, struct ir_type *struct_ty, size_t num_fields,
                                         struct ir_const *fields[])
{
    struct ir_const *new = ir_const_new(ctx, struct_ty);

    size_t offset = 0;
    for (size_t i = 0; i < num_fields; i++) {
        size_t size = fields[i]->num_bytes;
        if (size == 0)
            continue;

        offset = ir_type_next_offset(struct_ty, offset);
        assert(offset + size <= struct_ty->size);

        memcpy(new->bytes + offset, fields[i]->bytes, size);
        ir_const_merge(ctx, new, fields[i], offset);
        offset += size;
    }

    return new;
}

bool cranelift_module_write_ir(struct ir_module *ctx, const char *path)
{
    auto module = container_of(ctx, struct cranelift_module, base);
    return cranelift_write_ir(module->module, path);
}

bool cranelift_module_write_obj(struct ir_module *ctx, const char *path)
{
    auto module = container_of(ctx, struct cranelift_module, base);
    return cranelift_write_obj(module->module, path);
}

void cranelift_module_del(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct cranelift_module, base);
    arena_free(&module->arena);
    cranelift_free(module->module);
}

struct ir_builder *cranelift_builder_new(struct ir_module *ctx, struct ir_function *fn)
{
    static struct ir_builder_vtable cranelift_builder_vtable = {
        .fn_alloca = cranelift_builder_alloca,
        .fn_array_gep = cranelift_builder_array_gep,
        .fn_band = cranelift_builder_band,
        .fn_band_imm = cranelift_builder_band_imm,
        .fn_block = cranelift_builder_block_append,
        .fn_block_current = cranelift_builder_block_current,
        .fn_block_empty = cranelift_builder_block_empty,
        .fn_block_new = cranelift_builder_block_new,
        .fn_block_param = cranelift_builder_block_param,
        .fn_block_pred = cranelift_builder_block_pred,
        .fn_block_replace = cranelift_builder_block_replace,
        .fn_block_switch = cranelift_builder_block_switch,
        .fn_bnot = cranelift_builder_bnot,
        .fn_bor = cranelift_builder_bor,
        .fn_bor_imm = cranelift_builder_bor_imm,
        .fn_br = cranelift_builder_br,
        .fn_br_table = cranelift_builder_br_table,
        .fn_brif = cranelift_builder_brif,
        .fn_bxor = cranelift_builder_bxor,
        .fn_bxor_imm = cranelift_builder_bxor_imm,
        .fn_call = cranelift_builder_call,
        .fn_call_indirect = cranelift_builder_call_indirect,
        .fn_del = cranelift_builder_del,
        .fn_fadd = cranelift_builder_fadd,
        .fn_fcmp_eq = cranelift_builder_fcmp_eq,
        .fn_fcmp_ge = cranelift_builder_fcmp_ge,
        .fn_fcmp_gt = cranelift_builder_fcmp_gt,
        .fn_fcmp_le = cranelift_builder_fcmp_le,
        .fn_fcmp_lt = cranelift_builder_fcmp_lt,
        .fn_fcmp_ne = cranelift_builder_fcmp_ne,
        .fn_fcmp_ueq = cranelift_builder_fcmp_ueq,
        .fn_fcmp_uge = cranelift_builder_fcmp_uge,
        .fn_fcmp_ugt = cranelift_builder_fcmp_ugt,
        .fn_fcmp_ule = cranelift_builder_fcmp_ule,
        .fn_fcmp_ult = cranelift_builder_fcmp_ult,
        .fn_fcmp_une = cranelift_builder_fcmp_une,
        .fn_fconst = cranelift_builder_fconst,
        .fn_fcvt_from_sint = cranelift_builder_fcvt_from_sint,
        .fn_fcvt_from_uint = cranelift_builder_fcvt_from_uint,
        .fn_fcvt_to_sint = cranelift_builder_fcvt_to_sint,
        .fn_fcvt_to_uint = cranelift_builder_fcvt_to_uint,
        .fn_fdemote = cranelift_builder_fdemote,
        .fn_fdiv = cranelift_builder_fdiv,
        .fn_fmul = cranelift_builder_fmul,
        .fn_fmuladd = cranelift_builder_fmuladd,
        .fn_fneg = cranelift_builder_fneg,
        .fn_fpromote = cranelift_builder_fpromote,
        .fn_fsub = cranelift_builder_fsub,
        .fn_function_addr = cranelift_builder_function_addr,
        .fn_gep = cranelift_builder_gep,
        .fn_global_addr = cranelift_builder_global_addr,
        .fn_iadd = cranelift_builder_iadd,
        .fn_iadd_imm = cranelift_builder_iadd_imm,
        .fn_icmp_eq = cranelift_builder_icmp_eq,
        .fn_icmp_eq_imm = cranelift_builder_icmp_eq_imm,
        .fn_icmp_ne = cranelift_builder_icmp_ne,
        .fn_icmp_ne_imm = cranelift_builder_icmp_ne_imm,
        .fn_icmp_sge = cranelift_builder_icmp_sge,
        .fn_icmp_sge_imm = cranelift_builder_icmp_sge_imm,
        .fn_icmp_sgt = cranelift_builder_icmp_sgt,
        .fn_icmp_sgt_imm = cranelift_builder_icmp_sgt_imm,
        .fn_icmp_sle = cranelift_builder_icmp_sle,
        .fn_icmp_sle_imm = cranelift_builder_icmp_sle_imm,
        .fn_icmp_slt = cranelift_builder_icmp_slt,
        .fn_icmp_slt_imm = cranelift_builder_icmp_slt_imm,
        .fn_icmp_uge = cranelift_builder_icmp_uge,
        .fn_icmp_uge_imm = cranelift_builder_icmp_uge_imm,
        .fn_icmp_ugt = cranelift_builder_icmp_ugt,
        .fn_icmp_ugt_imm = cranelift_builder_icmp_ugt_imm,
        .fn_icmp_ule = cranelift_builder_icmp_ule,
        .fn_icmp_ule_imm = cranelift_builder_icmp_ule_imm,
        .fn_icmp_ult = cranelift_builder_icmp_ult,
        .fn_icmp_ult_imm = cranelift_builder_icmp_ult_imm,
        .fn_iconst = cranelift_builder_iconst,
        .fn_imul = cranelift_builder_imul,
        .fn_imul_imm = cranelift_builder_imul_imm,
        .fn_ineg = cranelift_builder_ineg,
        .fn_int_to_ptr = cranelift_builder_int_to_ptr,
        .fn_ireduce = cranelift_builder_ireduce,
        .fn_ishl = cranelift_builder_ishl,
        .fn_ishl_imm = cranelift_builder_ishl_imm,
        .fn_isub = cranelift_builder_isub,
        .fn_isub_imm = cranelift_builder_isub_imm,
        .fn_last_inst = cranelift_builder_last_inst,
        .fn_load = cranelift_builder_load,
        .fn_memcpy = cranelift_builder_memcpy,
        .fn_memset = cranelift_builder_memset,
        .fn_ptr_to_int = cranelift_builder_ptr_to_int,
        .fn_ptradd = cranelift_builder_ptradd,
        .fn_ptrmask = cranelift_builder_ptrmask,
        .fn_reinterpret = cranelift_builder_reinterpret,
        .fn_return = cranelift_builder_return,
        .fn_sdiv = cranelift_builder_sdiv,
        .fn_sdiv_imm = cranelift_builder_sdiv_imm,
        .fn_select = cranelift_builder_select,
        .fn_sextend = cranelift_builder_sextend,
        .fn_srem = cranelift_builder_srem,
        .fn_srem_imm = cranelift_builder_srem_imm,
        .fn_sshr = cranelift_builder_sshr,
        .fn_sshr_imm = cranelift_builder_sshr_imm,
        .fn_store = cranelift_builder_store,
        .fn_store_value = cranelift_builder_store_value,
        .fn_struct_gep = cranelift_builder_struct_gep,
        .fn_udiv = cranelift_builder_udiv,
        .fn_udiv_imm = cranelift_builder_udiv_imm,
        .fn_uextend = cranelift_builder_uextend,
        .fn_unreachable = cranelift_builder_unreachable,
        .fn_urem = cranelift_builder_urem,
        .fn_urem_imm = cranelift_builder_urem_imm,
        .fn_ushr = cranelift_builder_ushr,
        .fn_ushr_imm = cranelift_builder_ushr_imm,
        .fn_va_end = cranelift_builder_va_end,
        .fn_va_start = cranelift_builder_va_start,
        .fn_value_remove = cranelift_builder_value_remove,
        .fn_value_unused = cranelift_builder_value_unused,
    };

    auto module = container_of(ctx, struct cranelift_module, base);

    struct cranelift_builder *builder = arena_bump(&module->arena, sizeof *builder);
    memset(builder, 0, sizeof *builder);

    builder->vtable = &cranelift_builder_vtable;
    builder->module = ctx;
    builder->function = fn;

    struct ir_signature *sig = fn->sig;
    builder->fn_context = cranelift_context_create(module->module, &sig->sig, fn->name);
    builder->builder = cranelift_builder_create(module->module, builder->fn_context);

    return &builder->base;
}

void cranelift_builder_del(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    builder->bb_current = nullptr;
    cranelift_finalize(builder->builder);

    CraneliftFunction func = builder->function->func;
    cranelift_define_function(module->module, func, builder->fn_context);
}

struct ir_block *cranelift_builder_block_current(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return builder->bb_current;
}

struct ir_block *cranelift_builder_block_new(struct ir_builder *ctx, size_t num_params, struct ir_type *params[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    struct ir_block *new = arena_bump(&module->arena, sizeof *new);
    new->block = cranelift_create_block(builder->builder);
    INIT_LIST_HEAD(&new->params);

    for (size_t i = 0; i < num_params; i++) {
        struct ir_type *param = params[i];
        list_add_tail(&param->node, &new->params);

        struct ir_lowered_type *it;
        list_for_each_entry (it, &param->lowered, node) {
            cranelift_append_block_param(builder->builder, new->block, it->type);
        }
    }

    return new;
}

static inline struct ir_block *cranelift_builder_block_ref(struct cranelift_builder *builder, CraneliftBlock block)
{
    auto module = container_of(builder->module, struct cranelift_module, base);

    struct ir_block *new = arena_bump(&module->arena, sizeof *new);
    new->block = block;
    INIT_LIST_HEAD(&new->params);

    return new;
}

struct ir_block *cranelift_builder_block_pred(struct ir_builder *ctx, struct ir_block *block, struct ir_block *iter)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftBlock pred;
    if (!cranelift_block_pred(builder->builder, block->block, iter != nullptr, iter ? iter->block : 0, &pred))
        return nullptr;

    return cranelift_builder_block_ref(builder, pred);
}

static struct ir_value *cranelift_rebuild_param(struct CraneliftBuilder *ctx, struct ir_type *type,
                                                CraneliftBlock block, size_t index)
{
    if (!type->is_address)
        return ir_value_from(cranelift_block_param(ctx, block, index));

    CraneliftStackSlot slot = cranelift_create_stack_slot(ctx, type->size, type->align);
    CraneliftValue addr = cranelift_stack_addr(ctx, slot, 0);

    struct ir_lowered_type *it;
    list_for_each_entry (it, &type->lowered, node) {
        CraneliftValue value = cranelift_block_param(ctx, block, index++);
        cranelift_store(ctx, addr, value, it->offset, ir_lowered_alignof(type, it));
    }

    return ir_value_from(addr);
}

struct ir_value *cranelift_builder_block_param(struct ir_builder *ctx, struct ir_block *block, size_t index)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    size_t params_idx = 0;
    size_t lowered_idx = 0;

    CraneliftBlock current_block = block->block;
    if (current_block == builder->bb_entry) {
        struct ir_signature_param *it;
        list_for_each_entry (it, &builder->function->sig->params, node) {
            if (params_idx++ == index) {
                if (it->kind == IR_PARAM_NONE)
                    return cranelift_rebuild_param(builder->builder, it->type, current_block, lowered_idx);
                else
                    return ir_value_from(cranelift_block_param(builder->builder, current_block, lowered_idx));
            }
            lowered_idx += count_lowered_param(it);
        }
    } else {
        struct ir_type *it;
        list_for_each_entry (it, &block->params, node) {
            if (params_idx++ == index)
                return cranelift_rebuild_param(builder->builder, it, current_block, lowered_idx);

            lowered_idx += list_count_nodes(&it->lowered);
        }
    }

    unreachable();
}

bool cranelift_builder_block_empty(struct ir_builder *ctx, struct ir_block *block)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return cranelift_block_empty(builder->builder, block->block);
}

void cranelift_builder_block_append(struct ir_builder *ctx, struct ir_block *block)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    if (!builder->bb_exist) {
        builder->bb_exist = true;
        builder->bb_entry = block->block;
        cranelift_append_block_function_params(builder->builder, block->block);
    }

    builder->bb_current = block;
    cranelift_switch_to_block(builder->builder, block->block);
}

void cranelift_builder_block_switch(struct ir_builder *ctx, struct ir_block *block)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    builder->bb_current = block;
    cranelift_switch_to_block(builder->builder, block->block);
}

void cranelift_builder_block_replace(struct ir_builder *ctx, struct ir_block *from, struct ir_block *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    cranelift_block_replace(builder->builder, from->block, to->block);
}

struct ir_value *cranelift_builder_global_addr(struct ir_builder *ctx, struct ir_global *global)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);
    return ir_value_from(cranelift_global_addr(builder->builder, module->module, global->global));
}

struct ir_value *cranelift_builder_function_addr(struct ir_builder *ctx, struct ir_function *fn)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);
    return ir_value_from(cranelift_function_addr(builder->builder, module->module, fn->func));
}

struct ir_value *cranelift_builder_iconst(struct ir_builder *ctx, struct ir_type *type, struct mpi value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftType ty = cranelift_type_from(type);
    if (ty == CRANELIFT_TYPE_I128) {
        CraneliftValue lo = cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, value.lo);
        CraneliftValue hi = cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, value.hi);
        return ir_value_from(cranelift_iconcat(builder->builder, lo, hi));
    }

    return ir_value_from(cranelift_iconst(builder->builder, ty, value.lo));
}

struct ir_value *cranelift_builder_fconst(struct ir_builder *ctx, struct ir_type *type, f64 value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fconst(builder->builder, cranelift_type_from(type), value));
}

struct ir_value *cranelift_builder_last_inst(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    if (cranelift_builder_block_empty(ctx, builder->bb_current))
        return nullptr;

    return ir_value_from(cranelift_last_inst(builder->builder));
}

bool cranelift_builder_value_unused(struct ir_builder *ctx, struct ir_value *value)
{
    return false;
}

void cranelift_builder_value_remove(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    cranelift_inst_remove(builder->builder, cranelift_value_from(value));
}

void cranelift_builder_unreachable(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    builder->bb_current = nullptr;
    cranelift_trap(builder->builder);
}

void cranelift_builder_return(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    builder->bb_current = nullptr;
    struct ir_signature *sig = builder->function->sig;

    if (sig->result_ty == nullptr) {
        cranelift_return(builder->builder, 0, nullptr);
        return;
    }

    CraneliftValue ret_value = cranelift_value_from(value);
    if (!sig->result_ty->is_address) {
        cranelift_return(builder->builder, 1, &ret_value);
        return;
    }

    size_t num_returns = list_count_nodes(&sig->result_ty->lowered);
    CraneliftValue *values = arena_bump(&module->arena, num_returns * sizeof(*values));

    size_t i = 0;
    struct ir_lowered_type *it;

    list_for_each_entry (it, &sig->result_ty->lowered, node) {
        values[i++] =
            cranelift_load(builder->builder, it->type, ret_value, it->offset, ir_lowered_alignof(sig->result_ty, it));
    }

    cranelift_return(builder->builder, i, values);
}

static size_t cranelift_expand_value(struct cranelift_builder *ctx, struct ir_type *type, struct ir_value *value,
                                     CraneliftValue values[])
{
    if (!type->is_address) {
        values[0] = cranelift_value_from(value);
        return 1;
    }

    size_t index = 0;
    CraneliftValue addr = cranelift_value_from(value);

    struct ir_lowered_type *it;
    list_for_each_entry (it, &type->lowered, node) {
        values[index++] = cranelift_load(ctx->builder, it->type, addr, it->offset, ir_lowered_alignof(type, it));
    }

    return index;
}

static CraneliftValue *cranelift_block_values(struct cranelift_builder *ctx, struct ir_block *block,
                                              struct ir_value *values[], size_t *num_lowered)
{
    auto module = container_of(ctx->module, struct cranelift_module, base);

    struct ir_type *it;
    list_for_each_entry (it, &block->params, node) {
        *num_lowered += list_count_nodes(&it->lowered);
    }

    size_t values_idx = 0;
    CraneliftValue *new = arena_bump(&module->arena, *num_lowered * sizeof(*new));

    size_t i = 0;
    list_for_each_entry (it, &block->params, node) {
        values_idx += cranelift_expand_value(ctx, it, values[i++], &new[values_idx]);
    }

    return new;
}

void cranelift_builder_br(struct ir_builder *ctx, struct ir_block *block, struct ir_value *values[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    size_t num_lowered = 0;
    CraneliftValue *argv = cranelift_block_values(builder, block, values, &num_lowered);

    builder->bb_current = nullptr;
    cranelift_br(builder->builder, block->block, num_lowered, argv);
}

void cranelift_builder_brif(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *true_block,
                            struct ir_block *false_block, struct ir_value *true_values[],
                            struct ir_value *false_values[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    builder->bb_current = nullptr;
    CraneliftValue v_cond = cranelift_value_from(cond);

    size_t num_lowered_trues = 0;
    CraneliftValue *trues = cranelift_block_values(builder, true_block, true_values, &num_lowered_trues);

    size_t num_lowered_falses = 0;
    CraneliftValue *falses = cranelift_block_values(builder, false_block, false_values, &num_lowered_falses);

    cranelift_brif(builder->builder, v_cond, true_block->block, false_block->block, num_lowered_trues, trues,
                   num_lowered_falses, falses);
}

void cranelift_builder_br_table(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *default_block,
                                size_t num_cases, struct mpi values[], struct ir_block *blocks[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    u64 *cranelift_values = arena_bump(&module->arena, num_cases * sizeof(u64));
    CraneliftBlock *cranelift_blocks = arena_bump(&module->arena, num_cases * sizeof(CraneliftBlock));

    for (size_t i = 0; i < num_cases; i++) {
        cranelift_values[i] = mpi_u64(values[i]);
        cranelift_blocks[i] = blocks[i]->block;
    }

    builder->bb_current = nullptr;
    cranelift_br_table(builder->builder, cranelift_value_from(cond), default_block->block, num_cases, cranelift_values,
                       cranelift_blocks);
}

struct ir_value *cranelift_builder_alloca(struct ir_builder *ctx, struct ir_type *type, u64 align)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftStackSlot slot = cranelift_create_stack_slot(builder->builder, type->size, align);
    return ir_value_from(cranelift_stack_addr(builder->builder, slot, 0));
}

static inline struct ir_value *iconst_i32(struct ir_builder *ctx, u64 value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_iconst(builder->builder, CRANELIFT_TYPE_I32, value));
}

static inline struct ir_value *iconst_i64(struct ir_builder *ctx, u64 value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, value));
}

struct ir_value *cranelift_builder_load(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 offset,
                                        u64 align)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    CraneliftValue addr = cranelift_value_from(ptr);

    if (!type->is_address) {
        CraneliftType ty = cranelift_type_from(type);
        return ir_value_from(cranelift_load(builder->builder, ty, addr, offset, align));
    }

    if (offset != 0) {
        addr = cranelift_iadd(builder->builder, addr, cranelift_value_from(iconst_i64(ctx, offset)));
    }

    return ir_value_from(addr);
}

void cranelift_builder_store(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, struct ir_value *value,
                             u64 offset, u64 align)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    CraneliftValue addr = cranelift_value_from(ptr);
    CraneliftValue store = cranelift_value_from(value);

    if (!type->is_address) {
        cranelift_store(builder->builder, addr, store, offset, align);
        return;
    }

    if (offset != 0) {
        addr = cranelift_iadd(builder->builder, addr, cranelift_value_from(iconst_i64(ctx, offset)));
    }

    cranelift_emit_small_memory_copy(builder->builder, module->module, addr, store, type->size, align, align, true);
}

struct ir_value *cranelift_builder_store_value(struct ir_builder *ctx, struct ir_value *store, struct ir_value *ptr)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftValue value;
    if (!cranelift_store_value(builder->builder, cranelift_value_from(store), cranelift_value_from(ptr), &value))
        return nullptr;

    return ir_value_from(value);
}

void cranelift_builder_memcpy(struct ir_builder *ctx, struct ir_value *dest, struct ir_value *src, u64 len, u64 align)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);
    cranelift_emit_small_memory_copy(builder->builder, module->module, cranelift_value_from(dest),
                                     cranelift_value_from(src), len, align, align, true);
}

void cranelift_builder_memset(struct ir_builder *ctx, struct ir_value *dest, u8 value, u64 len, u64 align)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);
    cranelift_emit_small_memset(builder->builder, module->module, cranelift_value_from(dest), value, len, align);
}

void cranelift_builder_va_start(struct ir_builder *ctx, struct ir_value *ptr)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    struct target *target = module->target;
    if (target_is_x86_64(target)) {
        struct ir_signature *sig = builder->function->sig;
        struct variadic_usage usage = cranelift_variadic_usage(module, sig);

        CraneliftValue fp = cranelift_frame_pointer(builder->builder);
        CraneliftValue overflow = cranelift_iadd(
            builder->builder, fp, cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, 16 + usage.stack_bytes));

        CraneliftStackSlot reg_slot = cranelift_create_stack_slot(builder->builder, 176, 16);
        CraneliftValue reg_save = cranelift_stack_addr(builder->builder, reg_slot, 0);

        size_t gp_idx = 0;
        size_t fp_idx = 0;
        size_t values_idx = 0;

        struct ir_signature_param *it;
        list_for_each_entry (it, &sig->params, node) {
            if (it->is_variadic)
                break;

            if (it->kind == IR_PARAM_BYVAL) {
                values_idx++;
                continue;
            }

            if (it->kind == IR_PARAM_SRET) {
                CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, values_idx++);
                if (gp_idx < 6) {
                    cranelift_store(builder->builder, reg_save, param, gp_idx * 8, 8);
                    gp_idx++;
                }
                continue;
            }

            struct ir_lowered_type *lowered;
            list_for_each_entry (lowered, &it->type->lowered, node) {
                CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, values_idx++);
                if (cranelift_type_is_fp(lowered->type)) {
                    if (fp_idx < 8) {
                        cranelift_store(builder->builder, reg_save, param, 48 + fp_idx * 16, 8);
                        fp_idx++;
                    }
                } else {
                    if (gp_idx < 6) {
                        cranelift_store(builder->builder, reg_save, param, gp_idx * 8, 8);
                        gp_idx++;
                    }
                }
            }
        }

        while (gp_idx < 6) {
            CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, values_idx++);
            cranelift_store(builder->builder, reg_save, param, gp_idx * 8, 8);
            gp_idx++;
        }

        while (fp_idx < 8) {
            CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, values_idx++);
            cranelift_store(builder->builder, reg_save, param, 48 + fp_idx * 16, 8);
            fp_idx++;
        }

        CraneliftValue addr = cranelift_value_from(ptr);
        cranelift_store(builder->builder, addr, cranelift_value_from(iconst_i32(ctx, usage.gp_used * 8)), 0, 4);
        cranelift_store(builder->builder, addr, cranelift_value_from(iconst_i32(ctx, 48 + usage.fp_used * 16)), 4, 4);
        cranelift_store(builder->builder, addr, overflow, 8, 8);
        cranelift_store(builder->builder, addr, reg_save, 16, 8);
        return;
    }

    if (target_is_aarch64(target)) {
        struct ir_signature *sig = builder->function->sig;
        struct variadic_usage usage = cranelift_variadic_usage(module, sig);

        CraneliftValue fp = cranelift_frame_pointer(builder->builder);
        CraneliftValue offset = cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, 16 + usage.stack_bytes);
        CraneliftValue va_start_addr = cranelift_iadd(builder->builder, fp, offset);

        if (target_is_linux(target)) {
            CraneliftStackSlot gr_slot = cranelift_create_stack_slot(builder->builder, 64, 8);
            CraneliftValue gr_base = cranelift_stack_addr(builder->builder, gr_slot, 0);
            CraneliftStackSlot vr_slot = cranelift_create_stack_slot(builder->builder, 128, 16);
            CraneliftValue vr_base = cranelift_stack_addr(builder->builder, vr_slot, 0);

            size_t gp_idx = 0;
            size_t fp_idx = 0;
            size_t values_idx = 0;

            struct ir_signature_param *it;
            list_for_each_entry (it, &sig->params, node) {
                if (it->is_variadic)
                    break;

                if (it->kind == IR_PARAM_BYVAL) {
                    values_idx++;
                    continue;
                }

                if (it->kind == IR_PARAM_SRET) {
                    CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, values_idx++);
                    if (gp_idx < 8) {
                        cranelift_store(builder->builder, gr_base, param, gp_idx * 8, 8);
                        gp_idx++;
                    }
                    continue;
                }

                struct ir_lowered_type *lowered;
                list_for_each_entry (lowered, &it->type->lowered, node) {
                    CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, values_idx++);
                    if (cranelift_type_is_fp(lowered->type)) {
                        if (fp_idx < 8) {
                            cranelift_store(builder->builder, vr_base, param, fp_idx * 16, 8);
                            fp_idx++;
                        }
                    } else {
                        if (gp_idx < 8) {
                            cranelift_store(builder->builder, gr_base, param, gp_idx * 8, 8);
                            gp_idx++;
                        }
                    }
                }
            }

            while (gp_idx < 8) {
                CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, values_idx++);
                cranelift_store(builder->builder, gr_base, param, gp_idx * 8, 8);
                gp_idx++;
            }

            while (fp_idx < 8) {
                CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, values_idx++);
                cranelift_store(builder->builder, vr_base, param, fp_idx * 16, 8);
                fp_idx++;
            }

            size_t gr_offs = usage.gp_used * 8 - 64;
            size_t vr_offs = usage.fp_used * 16 - 128;

            CraneliftValue gr_top =
                cranelift_iadd(builder->builder, gr_base, cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, 64));
            CraneliftValue vr_top =
                cranelift_iadd(builder->builder, vr_base, cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, 128));

            CraneliftValue addr = cranelift_value_from(ptr);
            cranelift_store(builder->builder, addr, va_start_addr, 0, 8);
            cranelift_store(builder->builder, addr, gr_top, 8, 8);
            cranelift_store(builder->builder, addr, vr_top, 16, 8);
            cranelift_store(builder->builder, addr, cranelift_value_from(iconst_i32(ctx, gr_offs)), 24, 4);
            cranelift_store(builder->builder, addr, cranelift_value_from(iconst_i32(ctx, vr_offs)), 28, 4);
        } else {
            CraneliftValue addr = cranelift_value_from(ptr);
            cranelift_store(builder->builder, addr, va_start_addr, 0, 8);
        }
        return;
    }

    unreachable();
}

void cranelift_builder_va_end(struct ir_builder *ctx, struct ir_value *ptr)
{
    return;
}

struct ir_value *cranelift_builder_ptradd(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftValue index = cranelift_sextend(builder->builder, cranelift_value_from(value), CRANELIFT_TYPE_I64);
    return ir_value_from(cranelift_iadd(builder->builder, cranelift_value_from(ptr), index));
}

static inline struct ir_value *cranelift_builder_scaled_gep(struct ir_builder *ctx, size_t size, struct ir_value *ptr,
                                                            struct ir_value *index)
{
    if (size == 0)
        return ptr;

    if (size != 1) {
        index = cranelift_builder_imul_imm(ctx, index, size, false);
    }

    return cranelift_builder_ptradd(ctx, ptr, index);
}

struct ir_value *cranelift_builder_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr,
                                       struct ir_value *index, bool nuw)
{
    return cranelift_builder_scaled_gep(ctx, type->size, ptr, index);
}

struct ir_value *cranelift_builder_array_gep(struct ir_builder *ctx, struct ir_type *array_ty, struct ir_type *elem_ty,
                                             struct ir_value *ptr, struct ir_value *index, bool nuw)
{
    return cranelift_builder_scaled_gep(ctx, elem_ty->size, ptr, index);
}

struct ir_value *cranelift_builder_struct_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr,
                                              u64 index, u64 offset, bool nuw)
{
    return cranelift_builder_scaled_gep(ctx, offset, ptr, iconst_i64(ctx, 1));
}

struct ir_value *cranelift_builder_ptrmask(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_band(builder->builder, cranelift_value_from(ptr), cranelift_value_from(value)));
}

static inline size_t cranelift_expand_signature_value(struct cranelift_builder *ctx, struct ir_signature_param *param,
                                                      struct ir_value *arg, CraneliftValue values[])
{
    if (param->kind != IR_PARAM_NONE) {
        values[0] = cranelift_value_from(arg);
        return 1;
    }

    return cranelift_expand_value(ctx, param->type, arg, values);
}

static CraneliftValue *cranelift_signature_values(struct cranelift_builder *ctx, struct ir_signature *sig,
                                                  struct ir_value *args[], size_t *num_values)
{
    auto module = container_of(ctx->module, struct cranelift_module, base);

    *num_values = count_lowered_signature(sig);
    CraneliftValue *new = arena_bump(&module->arena, *num_values * sizeof(*new));

    size_t args_idx = 0;
    size_t values_idx = 0;

    struct ir_signature_param *it;
    list_for_each_entry (it, &sig->params, node) {
        values_idx += cranelift_expand_signature_value(ctx, it, args[args_idx++], &new[values_idx]);
    }

    return new;
}

static size_t cranelift_call_variadic(struct cranelift_builder *ctx, struct ir_signature *sig, CraneliftValue fn_addr,
                                      struct ir_value *args[], CraneliftValue results[])
{
    auto module = container_of(ctx->module, struct cranelift_module, base);

    struct target *target = module->target;
    if (target_is_linux(target) || target_is_x86_64(target)) {
        size_t num_values = 0;
        CraneliftValue *values = cranelift_signature_values(ctx, sig, args, &num_values);
        return cranelift_call_indirect(ctx->builder, &sig->sig, fn_addr, num_values, values, results);
    }

    if (target_is_darwin(target) && target_is_aarch64(target)) {
        struct variadic_usage usage = cranelift_variadic_usage(module, sig);

        size_t gp_padding = target->num_gpregs - usage.gp_used;
        size_t fp_padding = target->num_fpregs - usage.fp_used;
        size_t num_padding = gp_padding + fp_padding;

        size_t total = count_lowered_signature(sig) + num_padding;
        CraneliftValue *argv = arena_bump(&module->arena, total * sizeof(CraneliftValue));

        size_t argv_idx = 0;
        size_t params_idx = 0;

        struct ir_signature_param *it;
        list_for_each_entry (it, &sig->params, node) {
            if (it->is_variadic)
                break;

            argv_idx += cranelift_expand_signature_value(ctx, it, args[params_idx++], &argv[argv_idx]);
        }

        for (size_t i = 0; i < gp_padding; i++) {
            argv[argv_idx++] = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I64, 0);
            cranelift_signature_add_param(sig->sig, CRANELIFT_TYPE_I64);
        }

        for (size_t i = 0; i < fp_padding; i++) {
            argv[argv_idx++] = cranelift_fconst(ctx->builder, CRANELIFT_TYPE_F64, 0.0);
            cranelift_signature_add_param(sig->sig, CRANELIFT_TYPE_F64);
        }

        list_for_each_entry (it, &sig->params, node) {
            if (!it->is_variadic)
                continue;

            size_t num_values = count_lowered_param(it);
            if (num_values == 0)
                continue;

            CraneliftValue *values = arena_bump(&module->arena, num_values * sizeof(*values));
            cranelift_expand_signature_value(ctx, it, args[params_idx++], values);

            for (size_t i = 0; i < num_values; i++) {
                CraneliftValue value = values[i];
                CraneliftType type = cranelift_typeof(ctx->builder, value);

                if (type == CRANELIFT_TYPE_I32) {
                    value = cranelift_uextend(ctx->builder, value, CRANELIFT_TYPE_I64);
                    type = CRANELIFT_TYPE_I64;
                }

                argv[argv_idx++] = value;

                if (it->kind == IR_PARAM_BYVAL) {
                    cranelift_signature_add_param_by_val(sig->sig, type, it->type->size);
                } else {
                    cranelift_signature_add_param(sig->sig, type);
                }
            }
        }

        return cranelift_call_indirect(ctx->builder, &sig->sig, fn_addr, total, argv, results);
    }

    unreachable();
}

static inline CraneliftValue *cranelift_call_returns(struct cranelift_builder *ctx, struct ir_signature *sig)
{
    auto module = container_of(ctx->module, struct cranelift_module, base);

    if (sig->result_ty == nullptr)
        return nullptr;

    size_t num_results = list_count_nodes(&sig->result_ty->lowered);
    return arena_bump(&module->arena, num_results * sizeof(CraneliftValue));
}

static struct ir_value *cranelift_rebuild_returns(struct ir_builder *ctx, struct ir_signature *sig,
                                                  CraneliftValue results[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    if (sig->result_ty == nullptr)
        return nullptr;

    if (!sig->result_ty->is_address)
        return ir_value_from(results[0]);

    CraneliftStackSlot slot =
        cranelift_create_stack_slot(builder->builder, sig->result_ty->size, sig->result_ty->align);
    CraneliftValue addr = cranelift_stack_addr(builder->builder, slot, 0);

    size_t i = 0;
    struct ir_lowered_type *it;

    list_for_each_entry (it, &sig->result_ty->lowered, node) {
        cranelift_store(builder->builder, addr, results[i++], it->offset, ir_lowered_alignof(sig->result_ty, it));
    }

    return ir_value_from(addr);
}

struct ir_value *cranelift_builder_call(struct ir_builder *ctx, struct ir_function *fn, struct ir_signature *sig,
                                        struct ir_value *args[], bool noreturn)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    CraneliftValue *results = cranelift_call_returns(builder, sig);
    if (sig->is_vararg) {
        CraneliftValue addr = cranelift_function_addr(builder->builder, module->module, fn->func);
        cranelift_call_variadic(builder, sig, addr, args, results);
    } else {
        size_t num_values = 0;
        CraneliftValue *values = cranelift_signature_values(builder, sig, args, &num_values);
        cranelift_call(builder->builder, module->module, fn->func, num_values, values, results);
        cranelift_signature_destroy(sig->sig);
    }

    return cranelift_rebuild_returns(ctx, sig, results);
}

struct ir_value *cranelift_builder_call_indirect(struct ir_builder *ctx, struct ir_signature *sig,
                                                 struct ir_value *callee, struct ir_value *args[], bool noreturn)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    (void)noreturn;

    CraneliftValue *results = cranelift_call_returns(builder, sig);
    if (sig->is_vararg) {
        cranelift_call_variadic(builder, sig, cranelift_value_from(callee), args, results);
    } else {
        size_t num_values = 0;
        CraneliftValue *values = cranelift_signature_values(builder, sig, args, &num_values);
        cranelift_call_indirect(builder->builder, &sig->sig, cranelift_value_from(callee), num_values, values, results);
    }

    return cranelift_rebuild_returns(ctx, sig, results);
}

struct ir_value *cranelift_builder_fadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fadd(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fsub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fsub(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fneg(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fneg(builder->builder, cranelift_value_from(value)));
}

struct ir_value *cranelift_builder_fmul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fmul(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fmuladd(struct ir_builder *ctx, struct ir_value *value, struct ir_value *mul,
                                           struct ir_value *add)
{
    value = cranelift_builder_fmul(ctx, value, mul);
    return cranelift_builder_fadd(ctx, value, add);
}

struct ir_value *cranelift_builder_fdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fdiv(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_iadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_iadd(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_iadd_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_iadd_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_isub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_isub(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_isub_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    return cranelift_builder_iadd_imm(ctx, value, -imm, nsw);
}

struct ir_value *cranelift_builder_ineg(struct ir_builder *ctx, struct ir_value *value, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ineg(builder->builder, cranelift_value_from(value)));
}

struct ir_value *cranelift_builder_imul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_imul(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_imul_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_imul_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_sdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_sdiv(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_sdiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_sdiv_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_udiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_udiv(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_udiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_udiv_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_srem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_srem(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_srem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_srem_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_urem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_urem(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_urem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_urem_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_band(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_band(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_band_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_band_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_bnot(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_bnot(builder->builder, cranelift_value_from(value)));
}

struct ir_value *cranelift_builder_bor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs,
                                       bool disjoint)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_bor(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_bor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool disjoint)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_bor_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_bxor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_bxor(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_bxor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_bxor_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_ishl(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ishl(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_ishl_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ishl_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_ushr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ushr(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_ushr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ushr_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_sshr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_sshr(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_sshr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_sshr_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_fcmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_eq(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_ne(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_gt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_gt(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_ge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_ge(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_lt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_lt(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_le(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_le(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_ueq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_ueq(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_une(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_une(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_ugt(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_uge(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_ult(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_fcmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcmp_ule(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_eq(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_eq_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_eq_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_ne(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_ne_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_ne_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_sgt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_sgt(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_sgt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_sgt_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_sge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_sge(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_sge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_sge_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_slt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_slt(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_slt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_slt_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_sle(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_sle(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_sle_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_sle_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_ugt(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_ugt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_ugt_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_uge(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_uge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_uge_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_ult(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_ult_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_ult_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_icmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_ule(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_icmp_ule_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_icmp_ule_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_ireduce(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to, bool nsw)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ireduce(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_sextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_sextend(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_uextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_uextend(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_fcvt_from_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(
        cranelift_fcvt_from_sint(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_fcvt_from_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(
        cranelift_fcvt_from_uint(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_fcvt_to_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcvt_to_sint(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_fcvt_to_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fcvt_to_uint(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_fpromote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fpromote(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_fdemote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fdemote(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_reinterpret(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_bitcast(builder->builder, cranelift_value_from(from), cranelift_type_from(to)));
}

struct ir_value *cranelift_builder_ptr_to_int(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftType type = cranelift_type_from(to);
    CraneliftValue value = cranelift_value_from(from);

    if (type > CRANELIFT_TYPE_I64)
        return ir_value_from(cranelift_uextend(builder->builder, value, type));

    if (type < CRANELIFT_TYPE_I64)
        return ir_value_from(cranelift_ireduce(builder->builder, value, type));

    return ir_value_from(value);
}

struct ir_value *cranelift_builder_int_to_ptr(struct ir_builder *ctx, struct ir_value *from)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftValue value = cranelift_value_from(from);
    CraneliftType type = cranelift_typeof(builder->builder, cranelift_value_from(from));

    if (type < CRANELIFT_TYPE_I64)
        return ir_value_from(cranelift_uextend(builder->builder, value, CRANELIFT_TYPE_I64));

    if (type > CRANELIFT_TYPE_I64)
        return ir_value_from(cranelift_ireduce(builder->builder, value, CRANELIFT_TYPE_I64));

    return ir_value_from(value);
}

struct ir_value *cranelift_builder_select(struct ir_builder *ctx, struct ir_value *cond, struct ir_value *lhs,
                                          struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_select(builder->builder, cranelift_value_from(cond), cranelift_value_from(lhs),
                                          cranelift_value_from(rhs)));
}
