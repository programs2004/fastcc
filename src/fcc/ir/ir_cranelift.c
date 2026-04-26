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
    enum cranelift_type_kind {
        CLIF_TYPE_VOID,
        CLIF_TYPE_BUILTIN,
        CLIF_TYPE_ARRAY,
        CLIF_TYPE_STRUCT,
        CLIF_TYPE_FUNCTION,
    } kind;

    size_t size;
    size_t align;
};

static inline void ir_type_init(struct ir_type *type, enum cranelift_type_kind kind, size_t size, size_t align)
{
    type->kind = kind;
    type->size = size;
    type->align = align;
}

struct ir_builtin_type {
    union {
        struct ir_type;
        struct ir_type base;
    };

    CraneliftType type;
};

static inline bool ir_type_builtin(struct ir_type *type)
{
    return type->kind == CLIF_TYPE_BUILTIN;
}

static inline struct ir_type *cranelift_builtin_type(struct ir_builtin_type *ty, size_t size, size_t align,
                                                     CraneliftType code)
{
    if (!ty->type) {
        ir_type_init(&ty->base, CLIF_TYPE_BUILTIN, size, align);
        ty->type = code;
    }

    return &ty->base;
}

struct ir_array_type {
    union {
        struct ir_type;
        struct ir_type base;
    };

    struct ir_type *elem_ty;
};

struct ir_field_type {
    size_t offset;
    struct ir_type *type;
};

struct ir_struct_type {
    union {
        struct ir_type;
        struct ir_type base;
    };

    size_t num_fields;
    struct ir_field_type fields[];
};

static struct ir_struct_type *ir_struct_type_new(struct arena *ctx, size_t num_fields)
{
    size_t size = sizeof(struct ir_struct_type) + num_fields * sizeof(struct ir_field_type);
    struct ir_struct_type *new = arena_bump(ctx, size);
    ir_type_init(&new->base, CLIF_TYPE_STRUCT, 0, 1);
    new->num_fields = num_fields;
    return new;
}

struct ir_function_type {
    union {
        struct ir_type;
        struct ir_type base;
    };

    bool is_sret;
    bool is_vararg;
    size_t num_params;
    CraneliftType *params;
    struct ir_type *result_ty;
};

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
    struct ir_type **byvals;
    struct ir_function_type *func_ty;
};

static struct ir_function *ir_function_new(struct ir_module *ctx, const char *name, struct ir_function_type *func_ty,
                                           CraneliftFunction fn_value, struct ir_type *byvals[])
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_function *value = arena_bump(&module->arena, sizeof *value);
    ir_const_init(ctx, &value->base, ir_type_ptr(ctx));

    value->name = name;
    value->func = fn_value;
    value->func_ty = func_ty;
    value->byvals = byvals;

    value->num_functions = 1;
    value->functions = arena_bump(&module->arena, sizeof(struct CraneliftFuncRef));

    value->functions[0] = (struct CraneliftFuncRef){
        .offset = 0,
        .func = fn_value,
    };

    return value;
}

static inline CraneliftType cranelift_type_from(struct ir_type *type)
{
    assert(type->kind != CLIF_TYPE_VOID);

    if (type->kind == CLIF_TYPE_BUILTIN) {
        auto builtin = container_of(type, struct ir_builtin_type, base);
        return builtin->type;
    }

    return CRANELIFT_TYPE_I64;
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

static struct variadic_usage cranelift_variadic_usage(struct cranelift_module *module, struct ir_function_type *type,
                                                      struct ir_type *byvals[])
{
    size_t gp_limit = module->target->num_gpregs;
    size_t fp_limit = module->target->num_fpregs;

    struct variadic_usage usage = {
        .gp_used = 0,
        .fp_used = 0,
        .stack_bytes = 0,
    };

    for (size_t i = 0; i < type->num_params; i++) {
        if (byvals[i] != nullptr) {
            size_t byval_size = aligned(byvals[i]->size, 8);
            usage.stack_bytes = aligned(usage.stack_bytes, 8);
            usage.stack_bytes += byval_size;
            continue;
        }

        CraneliftType param_ty = type->params[i];
        if (cranelift_type_is_fp(param_ty)) {
            if (usage.fp_used < fp_limit) {
                usage.fp_used++;
            } else {
                usage.stack_bytes = aligned(usage.stack_bytes, 8);
                usage.stack_bytes += 8;
            }
        } else {
            if (usage.gp_used < gp_limit) {
                usage.gp_used++;
            } else {
                usage.stack_bytes = aligned(usage.stack_bytes, 8);
                usage.stack_bytes += 8;
            }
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

static CraneliftValue *cranelift_values_from(struct arena *ctx, size_t num_values, struct ir_value *values[])
{
    if (!values || num_values == 0) {
        return nullptr;
    }

    CraneliftValue *new = arena_bump(ctx, num_values * sizeof(*new));
    for (size_t i = 0; i < num_values; i++) {
        new[i] = cranelift_value_from(values[i]);
    }

    return new;
}

static inline struct ir_block *ir_block_from(CraneliftBlock block)
{
    return (struct ir_block *)((uintptr_t)block << 1 | 1);
}

static inline CraneliftBlock cranelift_block_from(struct ir_block *block)
{
    return (CraneliftBlock)((uintptr_t)block >> 1);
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

struct ir_function_returns {
    size_t num_returns;
    size_t offsets[4];
    CraneliftType returns[4];
};

static inline void ir_function_returns_append(struct ir_function_returns *returns, CraneliftType type, size_t offset)
{
    assert(returns->num_returns < 4);
    size_t index = returns->num_returns++;
    returns->returns[index] = type;
    returns->offsets[index] = offset;
}

static void ir_function_returns_init(struct ir_function_returns *returns, struct ir_type *type, size_t base)
{
    switch (type->kind) {
    case CLIF_TYPE_VOID:
        break;

    case CLIF_TYPE_BUILTIN:
        ir_function_returns_append(returns, cranelift_type_from(type), base);
        break;

    case CLIF_TYPE_ARRAY: {
        auto arr_ty = container_of(type, struct ir_array_type, base);
        size_t elem_size = arr_ty->elem_ty->size;
        size_t num_elem = type->size / elem_size;

        for (size_t i = 0; i < num_elem; i++) {
            size_t offset = base + i * elem_size;
            ir_function_returns_init(returns, arr_ty->elem_ty, offset);
        }
        break;
    }

    case CLIF_TYPE_STRUCT: {
        auto struct_ty = container_of(type, struct ir_struct_type, base);
        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            struct ir_field_type *field = &struct_ty->fields[i];
            ir_function_returns_init(returns, field->type, base + field->offset);
        }
        break;
    }

    default:
        unreachable();
    }
}

static struct CraneliftSignature *cranelift_base_signature(struct cranelift_module *module,
                                                           struct ir_function_type *type, struct ir_type *byvals[])
{
    struct CraneliftSignature *new = cranelift_signature_create(module->module);

    struct ir_function_returns returns = {0};
    ir_function_returns_init(&returns, type->result_ty, 0);

    for (size_t i = 0; i < returns.num_returns; i++) {
        cranelift_signature_add_return(new, returns.returns[i]);
    }

    for (size_t i = 0; i < type->num_params; i++) {
        CraneliftType param_ty = type->params[i];
        if (i == 0 && type->is_sret) {
            cranelift_signature_add_param_struct_return(new, param_ty);
        } else if (byvals[i] != nullptr) {
            cranelift_signature_add_param_by_val(new, param_ty, byvals[i]->size);
        } else {
            cranelift_signature_add_param(new, param_ty);
        }
    }

    return new;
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
        .fn_string = cranelift_module_string,
        .fn_struct = cranelift_module_struct,
        .fn_type_array = cranelift_module_type_array,
        .fn_type_f128 = cranelift_module_type_f128,
        .fn_type_f32 = cranelift_module_type_f32,
        .fn_type_f64 = cranelift_module_type_f64,
        .fn_type_f80 = cranelift_module_type_f80,
        .fn_type_function = cranelift_module_type_function,
        .fn_type_i1 = cranelift_module_type_i1,
        .fn_type_i128 = cranelift_module_type_i128,
        .fn_type_i16 = cranelift_module_type_i16,
        .fn_type_i32 = cranelift_module_type_i32,
        .fn_type_i64 = cranelift_module_type_i64,
        .fn_type_i8 = cranelift_module_type_i8,
        .fn_type_ptr = cranelift_module_type_ptr,
        .fn_type_struct = cranelift_module_type_struct,
        .fn_type_void = cranelift_module_type_void,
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

void cranelift_module_del(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct cranelift_module, base);
    arena_free(&module->arena);
    cranelift_free(module->module);
}

struct ir_type *cranelift_module_type_i1(struct ir_module *ctx)
{
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 1, 1, CRANELIFT_TYPE_I8);
}

struct ir_type *cranelift_module_type_i8(struct ir_module *ctx)
{
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 1, 1, CRANELIFT_TYPE_I8);
}

struct ir_type *cranelift_module_type_i16(struct ir_module *ctx)
{
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 2, 2, CRANELIFT_TYPE_I16);
}

struct ir_type *cranelift_module_type_i32(struct ir_module *ctx)
{
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 4, 4, CRANELIFT_TYPE_I32);
}

struct ir_type *cranelift_module_type_i64(struct ir_module *ctx)
{
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 8, 8, CRANELIFT_TYPE_I64);
}

struct ir_type *cranelift_module_type_i128(struct ir_module *ctx)
{
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 16, 16, CRANELIFT_TYPE_I128);
}

struct ir_type *cranelift_module_type_f32(struct ir_module *ctx)
{
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 4, 4, CRANELIFT_TYPE_F32);
}

struct ir_type *cranelift_module_type_f64(struct ir_module *ctx)
{
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 8, 8, CRANELIFT_TYPE_F64);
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
    static struct ir_builtin_type ty;
    return cranelift_builtin_type(&ty, 8, 8, CRANELIFT_TYPE_I64);
}

struct ir_type *cranelift_module_type_void(struct ir_module *ctx)
{
    static struct ir_type ty;
    ir_type_init(&ty, CLIF_TYPE_VOID, 0, 1);
    return &ty;
}

struct ir_type *cranelift_module_type_array(struct ir_module *ctx, size_t num_elem, struct ir_type *elem_ty)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_array_type *new = arena_bump(&module->arena, sizeof *new);
    ir_type_init(&new->base, CLIF_TYPE_ARRAY, num_elem * elem_ty->size, elem_ty->align);

    new->elem_ty = elem_ty;
    return &new->base;
}

struct ir_type *cranelift_module_type_struct(struct ir_module *ctx, const char *name, size_t num_fields,
                                             struct ir_type *fields[])
{
    auto module = container_of(ctx, struct cranelift_module, base);
    struct ir_struct_type *new = ir_struct_type_new(&module->arena, num_fields);

    size_t align = 1;
    size_t offset = 0;

    for (size_t i = 0; i < num_fields; i++) {
        struct ir_type *field = fields[i];
        offset = aligned(offset, field->align);

        new->fields[i].type = field;
        new->fields[i].offset = offset;

        offset += field->size;
        align = field->align > align ? field->align : align;
    }

    new->size = aligned(offset, align);
    new->align = align;

    return &new->base;
}

struct ir_type *cranelift_module_type_function(struct ir_module *ctx, struct ir_type *return_ty, size_t num_params,
                                               struct ir_type *params[], bool is_vararg)
{
    auto module = container_of(ctx, struct cranelift_module, base);

    struct ir_function_type *new = arena_bump(&module->arena, sizeof *new);
    ir_type_init(&new->base, CLIF_TYPE_FUNCTION, 0, 1);

    new->is_sret = false;
    new->is_vararg = is_vararg;
    new->result_ty = return_ty;

    new->num_params = num_params;
    new->params = arena_bump(&module->arena, num_params * sizeof(*new->params));

    for (size_t i = 0; i < num_params; i++) {
        assert(ir_type_builtin(params[i]));
        new->params[i] = cranelift_type_from(params[i]);
    }

    return &new->base;
}

struct ir_function *cranelift_module_function(struct ir_module *ctx, const char *name, struct ir_type *func_ty,
                                              struct ir_type *sret_ty, struct ir_type *byvals[], bool noundefs[],
                                              enum ir_linkage linkage)
{
    auto module = container_of(ctx, struct cranelift_module, base);
    assert(func_ty->kind == CLIF_TYPE_FUNCTION);

    auto type = container_of(func_ty, struct ir_function_type, base);
    type->is_sret = sret_ty;

    struct CraneliftSignature *sig = cranelift_base_signature(module, type, byvals);
    if (type->is_vararg && (target_is_linux(module->target) || target_is_x86_64(module->target))) {
        struct variadic_usage usage = cranelift_variadic_usage(module, type, byvals);
        cranelift_variadic_signature_for_linux(module, sig, usage);
    }

    CraneliftFunction func = cranelift_declare_function(module->module, &sig, name, cranelift_linkage_from(linkage));
    return ir_function_new(ctx, name, type, func, byvals);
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
    auto type = container_of(arr_ty, struct ir_array_type, base);
    struct ir_type *elem_ty = type->elem_ty;

    size_t elem_size = elem_ty->size;
    struct ir_const *new = ir_const_new(ctx, arr_ty);

    for (size_t i = 0; i < num_elem; i++) {
        memcpy(new->bytes + (i * elem_size), elems[i]->bytes, elem_size);
        ir_const_merge(ctx, new, elems[i], i * elem_size);
    }

    return new;
}

struct ir_const *cranelift_module_struct(struct ir_module *ctx, struct ir_type *struct_ty, size_t num_fields,
                                         struct ir_const *fields[])
{
    auto type = container_of(struct_ty, struct ir_struct_type, base);

    struct ir_const *new = ir_const_new(ctx, struct_ty);

    for (size_t i = 0; i < num_fields; i++) {
        struct ir_field_type *field = &type->fields[i];
        struct ir_type *field_ty = field->type;

        size_t offset = field->offset;
        memcpy(new->bytes + offset, fields[i]->bytes, field_ty->size);
        ir_const_merge(ctx, new, fields[i], offset);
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

struct ir_builder *cranelift_builder_new(struct ir_module *ctx, struct ir_function *fn)
{
    static struct ir_builder_vtable cranelift_builder_vtable = {
        .fn_alloca = cranelift_builder_alloca,
        .fn_band = cranelift_builder_band,
        .fn_band_imm = cranelift_builder_band_imm,
        .fn_block = cranelift_builder_block_append,
        .fn_block_current = cranelift_builder_block_current,
        .fn_block_new = cranelift_builder_block_new,
        .fn_block_param = cranelift_builder_block_param,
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
        .fn_fneg = cranelift_builder_fneg,
        .fn_fpromote = cranelift_builder_fpromote,
        .fn_fsub = cranelift_builder_fsub,
        .fn_function_addr = cranelift_builder_function_addr,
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
        .fn_sextend = cranelift_builder_sextend,
        .fn_srem = cranelift_builder_srem,
        .fn_srem_imm = cranelift_builder_srem_imm,
        .fn_sshr = cranelift_builder_sshr,
        .fn_sshr_imm = cranelift_builder_sshr_imm,
        .fn_store = cranelift_builder_store,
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
    };

    auto module = container_of(ctx, struct cranelift_module, base);
    struct ir_function_type *type = fn->func_ty;

    struct CraneliftSignature *sig = cranelift_base_signature(module, type, fn->byvals);
    if (type->is_vararg && (target_is_linux(module->target) || target_is_x86_64(module->target))) {
        struct variadic_usage usage = cranelift_variadic_usage(module, type, fn->byvals);
        cranelift_variadic_signature_for_linux(module, sig, usage);
    }

    struct cranelift_builder *builder = arena_bump(&module->arena, sizeof *builder);
    memset(builder, 0, sizeof *builder);

    builder->vtable = &cranelift_builder_vtable;
    builder->module = ctx;
    builder->function = fn;
    builder->fn_context = cranelift_context_create(module->module, &sig, fn->name);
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

struct ir_block *cranelift_builder_block_new(struct ir_builder *ctx, size_t num_params, struct ir_type *params[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftBlock block = cranelift_create_block(builder->builder);
    for (size_t i = 0; i < num_params; i++) {
        CraneliftType type = cranelift_type_from(params[i]);
        cranelift_append_block_param(builder->builder, block, type);
    }

    return ir_block_from(block);
}

struct ir_value *cranelift_builder_block_param(struct ir_builder *ctx, struct ir_block *block, size_t index)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_block_param(builder->builder, cranelift_block_from(block), index));
}

void cranelift_builder_block_append(struct ir_builder *ctx, struct ir_block *block)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftBlock bb = cranelift_block_from(block);
    if (!builder->bb_exist) {
        builder->bb_exist = true;
        builder->bb_entry = bb;
        cranelift_append_block_function_params(builder->builder, bb);
    }

    builder->bb_current = block;
    cranelift_switch_to_block(builder->builder, bb);
}

struct ir_block *cranelift_builder_block_current(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return builder->bb_current;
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

void cranelift_builder_unreachable(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    builder->bb_current = nullptr;
    cranelift_trap(builder->builder);
}

void cranelift_builder_return(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    builder->bb_current = nullptr;
    struct ir_function_type *type = builder->function->func_ty;

    struct ir_function_returns returns = {0};
    ir_function_returns_init(&returns, type->result_ty, 0);

    if (returns.num_returns == 0) {
        cranelift_return(builder->builder, 0, nullptr);
        return;
    }

    CraneliftValue ret_value = cranelift_value_from(value);
    if (ir_type_builtin(type->result_ty)) {
        assert(returns.num_returns == 1);
        cranelift_return(builder->builder, 1, &ret_value);
        return;
    }

    CraneliftValue values[4];
    for (size_t i = 0; i < returns.num_returns; i++) {
        values[i] = cranelift_load(builder->builder, returns.returns[i], ret_value, returns.offsets[i]);
    }

    cranelift_return(builder->builder, returns.num_returns, values);
}

void cranelift_builder_br(struct ir_builder *ctx, struct ir_block *block, size_t num_values, struct ir_value *values[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);
    builder->bb_current = nullptr;

    CraneliftValue *argv = cranelift_values_from(&module->arena, num_values, values);
    cranelift_br(builder->builder, cranelift_block_from(block), num_values, argv);
}

void cranelift_builder_brif(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *true_block,
                            struct ir_block *false_block, size_t num_trues, struct ir_value *true_values[],
                            size_t num_falses, struct ir_value *false_values[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);
    builder->bb_current = nullptr;

    CraneliftValue v_cond = cranelift_value_from(cond);
    CraneliftBlock b_true = cranelift_block_from(true_block);
    CraneliftBlock b_false = cranelift_block_from(false_block);
    CraneliftValue *argv_true = cranelift_values_from(&module->arena, num_trues, true_values);
    CraneliftValue *argv_false = cranelift_values_from(&module->arena, num_falses, false_values);

    cranelift_brif(builder->builder, v_cond, b_true, b_false, num_trues, argv_true, num_falses, argv_false);
}

void cranelift_builder_br_table(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *default_block,
                                size_t num_cases, u64 values[], struct ir_block *blocks[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    CraneliftBlock *cranelift_blocks = arena_bump(&module->arena, num_cases * sizeof(CraneliftBlock));
    for (size_t i = 0; i < num_cases; i++) {
        cranelift_blocks[i] = cranelift_block_from(blocks[i]);
    }

    builder->bb_current = nullptr;
    cranelift_br_table(builder->builder, cranelift_value_from(cond), cranelift_block_from(default_block), num_cases,
                       values, cranelift_blocks);
}

struct ir_value *cranelift_builder_alloca(struct ir_builder *ctx, struct ir_type *type)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    CraneliftStackSlot slot = cranelift_create_stack_slot(builder->builder, type->size);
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

struct ir_value *cranelift_builder_load(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 offset)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    CraneliftValue addr = cranelift_value_from(ptr);

    if (type->kind == CLIF_TYPE_BUILTIN) {
        CraneliftType ty = cranelift_type_from(type);
        return ir_value_from(cranelift_load(builder->builder, ty, addr, offset));
    }

    if (offset != 0) {
        addr = cranelift_iadd(builder->builder, addr, cranelift_value_from(iconst_i64(ctx, offset)));
    }

    return ir_value_from(addr);
}

void cranelift_builder_store(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, struct ir_value *value,
                             u64 offset)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    CraneliftValue addr = cranelift_value_from(ptr);
    CraneliftValue store = cranelift_value_from(value);

    if (type->kind == CLIF_TYPE_BUILTIN) {
        cranelift_store(builder->builder, addr, store, offset);
        return;
    }

    if (offset != 0) {
        addr = cranelift_iadd(builder->builder, addr, cranelift_value_from(iconst_i64(ctx, offset)));
    }

    cranelift_emit_small_memory_copy(builder->builder, module->module, addr, store, type->size, 1, 1, true);
}

void cranelift_builder_memcpy(struct ir_builder *ctx, struct ir_value *dest, struct ir_value *src, u64 len)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);
    cranelift_emit_small_memory_copy(builder->builder, module->module, cranelift_value_from(dest),
                                     cranelift_value_from(src), len, 1, 1, true);
}

void cranelift_builder_memset(struct ir_builder *ctx, struct ir_value *dest, u8 value, u64 len)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);
    cranelift_emit_small_memset(builder->builder, module->module, cranelift_value_from(dest), value, len, 1);
}

void cranelift_builder_va_start(struct ir_builder *ctx, struct ir_value *ptr)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    CraneliftValue addr = cranelift_value_from(ptr);

    struct target *target = module->target;
    if (target_is_x86_64(target)) {
        struct ir_function_type *type = builder->function->func_ty;
        struct variadic_usage usage = cranelift_variadic_usage(module, type, builder->function->byvals);

        CraneliftValue fp = cranelift_frame_pointer(builder->builder);
        CraneliftValue overflow = cranelift_iadd(
            builder->builder, fp, cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, 16 + usage.stack_bytes));

        CraneliftStackSlot reg_slot = cranelift_create_stack_slot(builder->builder, 176);
        CraneliftValue reg_save = cranelift_stack_addr(builder->builder, reg_slot, 0);

        size_t gp_idx = 0;
        size_t fp_idx = 0;
        size_t param_idx = 0;

        while (param_idx < type->num_params) {
            CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, param_idx);

            struct ir_type *byval_ty = builder->function->byvals[param_idx];
            if (byval_ty != nullptr) {
                param_idx++;
                continue;
            }

            CraneliftType ty_param = type->params[param_idx++];
            if (cranelift_type_is_fp(ty_param)) {
                if (fp_idx < 8) {
                    cranelift_store(builder->builder, reg_save, param, 48 + fp_idx * 16);
                    fp_idx++;
                }
            } else {
                if (gp_idx < 6) {
                    cranelift_store(builder->builder, reg_save, param, gp_idx * 8);
                    gp_idx++;
                }
            }
        }

        while (gp_idx < 6) {
            CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, param_idx++);
            cranelift_store(builder->builder, reg_save, param, gp_idx * 8);
            gp_idx++;
        }

        while (fp_idx < 8) {
            CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, param_idx++);
            cranelift_store(builder->builder, reg_save, param, 48 + fp_idx * 16);
            fp_idx++;
        }

        cranelift_store(builder->builder, addr, cranelift_value_from(iconst_i32(ctx, usage.gp_used * 8)), 0);
        cranelift_store(builder->builder, addr, cranelift_value_from(iconst_i32(ctx, 48 + usage.fp_used * 16)), 4);
        cranelift_store(builder->builder, addr, overflow, 8);
        cranelift_store(builder->builder, addr, reg_save, 16);
        return;
    }

    if (target_is_aarch64(target)) {
        struct ir_function_type *type = builder->function->func_ty;
        struct variadic_usage usage = cranelift_variadic_usage(module, type, builder->function->byvals);

        CraneliftValue fp = cranelift_frame_pointer(builder->builder);
        CraneliftValue offset = cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, 16 + usage.stack_bytes);
        CraneliftValue va_start_addr = cranelift_iadd(builder->builder, fp, offset);

        if (target_is_linux(target)) {
            CraneliftStackSlot gr_slot = cranelift_create_stack_slot(builder->builder, 64);
            CraneliftValue gr_base = cranelift_stack_addr(builder->builder, gr_slot, 0);
            CraneliftStackSlot vr_slot = cranelift_create_stack_slot(builder->builder, 128);
            CraneliftValue vr_base = cranelift_stack_addr(builder->builder, vr_slot, 0);

            size_t gp_idx = 0;
            size_t fp_idx = 0;
            size_t param_idx = 0;

            while (param_idx < type->num_params) {
                CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, param_idx);

                struct ir_type *byval_ty = builder->function->byvals[param_idx];
                if (byval_ty != nullptr) {
                    param_idx++;
                    continue;
                }

                if (cranelift_type_is_fp(type->params[param_idx])) {
                    if (fp_idx < 8) {
                        cranelift_store(builder->builder, vr_base, param, fp_idx * 16);
                        fp_idx++;
                    }
                } else {
                    if (gp_idx < 8) {
                        cranelift_store(builder->builder, gr_base, param, gp_idx * 8);
                        gp_idx++;
                    }
                }

                param_idx++;
            }

            while (gp_idx < 8) {
                CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, param_idx++);
                cranelift_store(builder->builder, gr_base, param, gp_idx * 8);
                gp_idx++;
            }

            while (fp_idx < 8) {
                CraneliftValue param = cranelift_block_param(builder->builder, builder->bb_entry, param_idx++);
                cranelift_store(builder->builder, vr_base, param, fp_idx * 16);
                fp_idx++;
            }

            size_t gr_offs = usage.gp_used * 8 - 64;
            size_t vr_offs = usage.fp_used * 16 - 128;

            CraneliftValue gr_top =
                cranelift_iadd(builder->builder, gr_base, cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, 64));
            CraneliftValue vr_top =
                cranelift_iadd(builder->builder, vr_base, cranelift_iconst(builder->builder, CRANELIFT_TYPE_I64, 128));

            cranelift_store(builder->builder, addr, va_start_addr, 0);
            cranelift_store(builder->builder, addr, gr_top, 8);
            cranelift_store(builder->builder, addr, vr_top, 16);
            cranelift_store(builder->builder, addr, cranelift_value_from(iconst_i32(ctx, gr_offs)), 24);
            cranelift_store(builder->builder, addr, cranelift_value_from(iconst_i32(ctx, vr_offs)), 28);
        } else {
            cranelift_store(builder->builder, addr, va_start_addr, 0);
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

struct ir_value *cranelift_builder_ptrmask(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_band(builder->builder, cranelift_value_from(ptr), cranelift_value_from(value)));
}

static struct ir_value *cranelift_call_result(struct ir_builder *ctx, struct ir_function_type *type,
                                              CraneliftValue results[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);

    struct ir_function_returns returns = {0};
    ir_function_returns_init(&returns, type->result_ty, 0);

    if (returns.num_returns == 0)
        return nullptr;

    if (ir_type_builtin(type->result_ty)) {
        assert(returns.num_returns == 1);
        return ir_value_from(results[0]);
    }

    CraneliftStackSlot slot = cranelift_create_stack_slot(builder->builder, type->result_ty->size);
    CraneliftValue addr = cranelift_stack_addr(builder->builder, slot, 0);

    for (size_t i = 0; i < returns.num_returns; i++) {
        size_t offset = returns.offsets[i];
        cranelift_store(builder->builder, addr, results[i], offset);
    }

    return ir_value_from(addr);
}

static size_t cranelift_call_variadic(struct cranelift_builder *ctx, struct ir_function_type *type,
                                      CraneliftValue fn_addr, size_t num_args, struct ir_value *args[],
                                      struct ir_type *byvals[], CraneliftValue results[])
{
    auto module = container_of(ctx->module, struct cranelift_module, base);

    size_t num_fixed = type->num_params;
    struct target *target = module->target;

    if (target_is_linux(target) || target_is_x86_64(target)) {
        CraneliftValue *argv = arena_bump(&module->arena, num_args * sizeof(CraneliftValue));
        for (size_t i = 0; i < num_args; i++) {
            argv[i] = cranelift_value_from(args[i]);
        }

        struct CraneliftSignature *sig = cranelift_base_signature(module, type, byvals);
        for (size_t i = num_fixed; i < num_args; i++) {
            CraneliftType type = cranelift_typeof(ctx->builder, argv[i]);
            if (byvals[i] != nullptr) {
                cranelift_signature_add_param_by_val(sig, type, byvals[i]->size);
            } else {
                cranelift_signature_add_param(sig, type);
            }
        }

        return cranelift_call_indirect(ctx->builder, &sig, fn_addr, num_args, argv, results);
    }

    if (target_is_darwin(target) && target_is_aarch64(target)) {
        struct variadic_usage usage = cranelift_variadic_usage(module, type, byvals);

        size_t gp_padding = target->num_gpregs - usage.gp_used;
        size_t fp_padding = target->num_fpregs - usage.fp_used;
        size_t num_padding = gp_padding + fp_padding;

        size_t total = num_args + num_padding;
        CraneliftValue *argv = arena_bump(&module->arena, total * sizeof(CraneliftValue));

        struct CraneliftSignature *sig = cranelift_base_signature(module, type, byvals);
        for (size_t i = 0; i < num_fixed; i++) {
            argv[i] = cranelift_value_from(args[i]);
        }

        for (size_t i = 0; i < gp_padding; i++) {
            argv[num_fixed + i] = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I64, 0);
            cranelift_signature_add_param(sig, CRANELIFT_TYPE_I64);
        }

        for (size_t i = 0; i < fp_padding; i++) {
            argv[num_fixed + gp_padding + i] = cranelift_fconst(ctx->builder, CRANELIFT_TYPE_F64, 0.0);
            cranelift_signature_add_param(sig, CRANELIFT_TYPE_F64);
        }

        for (size_t i = num_fixed; i < num_args; i++) {
            CraneliftValue value = cranelift_value_from(args[i]);
            CraneliftType type = cranelift_typeof(ctx->builder, value);

            if (byvals[i] != nullptr) {
                argv[num_padding + i] = value;
                cranelift_signature_add_param_by_val(sig, type, byvals[i]->size);
            } else {
                if (type == CRANELIFT_TYPE_I32) {
                    value = cranelift_uextend(ctx->builder, value, CRANELIFT_TYPE_I64);
                    type = CRANELIFT_TYPE_I64;
                }

                argv[num_padding + i] = value;
                cranelift_signature_add_param(sig, type);
            }
        }

        return cranelift_call_indirect(ctx->builder, &sig, fn_addr, total, argv, results);
    }

    unreachable();
}

struct ir_value *cranelift_builder_call(struct ir_builder *ctx, struct ir_function *fn, size_t num_args,
                                        struct ir_value *args[], struct ir_type *byvals[], bool noundefs[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    CraneliftValue results[4];
    struct ir_function_type *type = fn->func_ty;

    if (type->is_vararg) {
        CraneliftValue addr = cranelift_function_addr(builder->builder, module->module, fn->func);
        cranelift_call_variadic(builder, type, addr, num_args, args, byvals, results);
    } else {
        assert(num_args == type->num_params);

        CraneliftValue *argv = arena_bump(&module->arena, num_args * sizeof(CraneliftValue));
        for (size_t i = 0; i < num_args; i++) {
            argv[i] = cranelift_value_from(args[i]);
        }

        cranelift_call(builder->builder, module->module, fn->func, num_args, argv, results);
    }

    return cranelift_call_result(ctx, type, results);
}

struct ir_value *cranelift_builder_call_indirect(struct ir_builder *ctx, struct ir_type *func_ty,
                                                 struct ir_value *callee, size_t num_args, struct ir_value *args[],
                                                 struct ir_type *byvals[], bool noundefs[])
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    auto module = container_of(builder->module, struct cranelift_module, base);

    assert(func_ty->kind == CLIF_TYPE_FUNCTION);
    auto type = container_of(func_ty, struct ir_function_type, base);

    CraneliftValue results[4];
    if (type->is_vararg) {
        cranelift_call_variadic(builder, type, cranelift_value_from(callee), num_args, args, byvals, results);
    } else {
        assert(num_args == type->num_params);

        CraneliftValue *argv = arena_bump(&module->arena, num_args * sizeof(CraneliftValue));
        for (size_t i = 0; i < num_args; i++) {
            argv[i] = cranelift_value_from(args[i]);
        }

        struct CraneliftSignature *sig = cranelift_base_signature(module, type, byvals);
        cranelift_call_indirect(builder->builder, &sig, cranelift_value_from(callee), num_args, argv, results);
    }

    return cranelift_call_result(ctx, type, results);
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

struct ir_value *cranelift_builder_fdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_fdiv(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_iadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_iadd(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_iadd_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_iadd_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_isub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_isub(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_ineg(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ineg(builder->builder, cranelift_value_from(value)));
}

struct ir_value *cranelift_builder_imul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_imul(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_imul_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_imul_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_sdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_sdiv(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_sdiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_sdiv_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_udiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_udiv(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_udiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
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

struct ir_value *cranelift_builder_bor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_bor(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_bor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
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

struct ir_value *cranelift_builder_ishl(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ishl(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_ishl_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ishl_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_ushr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ushr(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_ushr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_ushr_imm(builder->builder, cranelift_value_from(value), imm));
}

struct ir_value *cranelift_builder_sshr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct cranelift_builder, base);
    return ir_value_from(cranelift_sshr(builder->builder, cranelift_value_from(lhs), cranelift_value_from(rhs)));
}

struct ir_value *cranelift_builder_sshr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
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

struct ir_value *cranelift_builder_ireduce(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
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
