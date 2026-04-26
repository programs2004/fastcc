#ifndef CODEGEN_H
#define CODEGEN_H

#include "ast_decl.h"
#include "ast_type.h"
#include "ir.h"

struct break_ctx {
    enum break_kind {
        BREAK_LOOP,
        BREAK_SWITCH,
    } kind;

    struct break_ctx *prev;
    struct ir_block *bb_break;
};

struct loop_ctx {
    union {
        struct break_ctx;
        struct break_ctx brk;
    };

    struct ir_block *bb_continue;
};

void loop_init(struct loop_ctx *ctx, struct ir_block *bb_break, struct ir_block *bb_cond);

struct switch_ctx {
    union {
        struct break_ctx;
        struct break_ctx brk;
    };

    bool has_default;
    size_t bb_offset;
    struct ir_block **bb_cases;
    struct ir_block *bb_default;
};

void switch_init(struct switch_ctx *ctx, struct ir_block *bb_break, struct ir_block *bb_default,
                 struct ir_block *bb_cases[]);

struct codegen {
    struct arena arena;
    struct target *target;
    struct break_ctx *brk;
    struct ASTContext *ast;

    struct ir_module *module;
    struct ir_builder *builder;
    struct ir_value *fn_return;

    struct rb_root types;
    struct rb_root blocks;
    struct rb_root consts;
    struct rb_root values;
    struct rb_root globals;
    struct rb_root functions;
};

void codegen_init(struct codegen *ctx, struct ASTContext *ast, struct ir_module *module);

struct ir_value *codegen_load(struct codegen *ctx, struct QualType *type, struct ir_value *addr);

void codegen_store(struct codegen *ctx, struct QualType *type, struct ir_value *dst, struct ir_value *value);

enum abi_argument_kind {
    ABI_ARGUMENT_DIRECT,
    ABI_ARGUMENT_COERCE,
    ABI_ARGUMENT_INDIRECT,
};

struct abi_argument {
    enum abi_argument_kind kind;
    bool gp_first;
    size_t num_gp;
    size_t num_fp;
    size_t num_types;
    size_t offsets[4];
    struct ir_type *byval;
    struct ir_type *types[4];
};

void codegen_classify_argument(struct codegen *ctx, struct QualType *type, struct abi_argument *abi);

void codegen_argument_load(struct codegen *ctx, struct Expr *expr, struct ir_value *args[], struct ir_type *byvals[],
                           bool noundefs[], size_t *num_args);

struct ir_value *codegen_argument_store(struct codegen *ctx, struct ir_block *entry, struct QualType *type,
                                        size_t *arg_index);

struct ir_type *codegen_function_type(struct codegen *ctx, struct FunctionProtoType *proto_ty);

struct ir_function *codegen_function(struct codegen *ctx, const char *name, struct FunctionProtoType *proto_ty,
                                     enum ir_linkage linkage);

void codegen_return(struct codegen *ctx, struct Expr *result);

struct ir_type *codegen_return_type(struct codegen *ctx, struct QualType *type, bool *indirect);

void codegen_call_aggregate(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_function *fn,
                            size_t num_args, struct ir_value *args[], struct ir_type *byvals[], bool noundefs[],
                            struct ir_value *dst);

struct ir_value *codegen_call(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_function *fn,
                              size_t num_args, struct ir_value *args[], struct ir_type *byvals[], bool noundefs[]);

void codegen_call_indirect_aggregate(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_value *callee,
                                     size_t num_args, struct ir_value *args[], struct ir_type *byvals[],
                                     bool noundefs[], struct ir_value *dst);

struct ir_value *codegen_call_indirect(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_value *callee,
                                       size_t num_args, struct ir_value *args[], struct ir_type *byvals[],
                                       bool noundefs[]);

struct ir_type *codegen_get_type(struct codegen *ctx, struct Decl *key);

void codegen_put_type(struct codegen *ctx, struct Decl *key, struct ir_type *addr);

struct ir_block *codegen_get_block(struct codegen *ctx, struct Decl *key);

void codegen_put_block(struct codegen *ctx, struct Decl *key, struct ir_block *addr);

struct ir_const *codegen_get_const(struct codegen *ctx, struct Decl *key);

void codegen_put_const(struct codegen *ctx, struct Decl *key, struct ir_const *cnst);

struct ir_value *codegen_get_value(struct codegen *ctx, struct Decl *key);

void codegen_put_value(struct codegen *ctx, struct Decl *key, struct ir_value *addr);

struct ir_global *codegen_get_global(struct codegen *ctx, struct Decl *key);

void codegen_put_global(struct codegen *ctx, struct Decl *key, struct ir_global *addr);

struct ir_function *codegen_get_function(struct codegen *ctx, struct Decl *key);

void codegen_put_function(struct codegen *ctx, struct Decl *key, struct ir_function *addr);

void codegen_translation_unit(struct codegen *ctx, struct TranslationUnitDecl *unit);

#endif
