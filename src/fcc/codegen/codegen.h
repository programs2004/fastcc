#ifndef CODEGEN_H
#define CODEGEN_H

#include "ast_decl.h"
#include "ast_expr.h"
#include "ast_type.h"
#include "mir.h"

struct codegen {
    struct arena arena;
    struct target *target;
    struct break_ctx *brk;
    struct ASTContext *ast;

    struct MirModule *module;
    struct MirBuilder builder;

    struct FunctionDecl *fn_decl;
    struct MirValue *fn_return;
    struct MirBlock *fn_return_block;

    struct rb_root types;
    struct rb_root blocks;
    struct rb_root values;
    struct rb_root globals;
    struct rb_root deferred;
    struct rb_root functions;
};

void codegen_init(struct codegen *ctx, struct ASTContext *ast, struct MirModule *module);

struct AggValueSlot {
    bool zeroed;
    struct MirValue *addr;
};

void value_slot_init(struct AggValueSlot *slot, struct MirValue *addr);

void codegen_zero_init(struct codegen *ctx, struct QualType *type, struct AggValueSlot *slot);

struct break_ctx {
    enum break_kind {
        BREAK_LOOP,
        BREAK_SWITCH,
    } kind;

    struct break_ctx *prev;
    struct MirBlock *bb_break;
};

struct loop_ctx {
    union {
        struct break_ctx;
        struct break_ctx brk;
    };

    struct MirBlock *bb_continue;
};

void loop_push(struct codegen *ctx, struct loop_ctx *loop, struct MirBlock *bb_break, struct MirBlock *bb_continue);

struct switch_ctx {
    union {
        struct break_ctx;
        struct break_ctx brk;
    };

    struct CaseStmt *entry;
    struct SwitchInst *inst;
    struct MirBlock *bb_case;
    struct MirBlock *bb_default;
};

void switch_push(struct codegen *ctx, struct switch_ctx *sw, struct MirBlock *bb_break, struct MirBlock *bb_default,
                 struct SwitchInst *inst);

void break_pop(struct codegen *ctx);

struct MirBlock *codegen_block_new(struct codegen *ctx);

void codegen_block(struct codegen *ctx, struct MirBlock *block);

void codegen_branch(struct codegen *ctx, struct MirBlock *block);

void codegen_branch_with(struct codegen *ctx, struct MirBlock *block, struct MirValue *args[]);

struct MirValue *codegen_alloca(struct codegen *ctx, struct QualType *type);

struct MirValue *codegen_load(struct codegen *ctx, struct QualType *type, struct MirValue *addr);

void codegen_store(struct codegen *ctx, struct QualType *type, struct MirValue *dst, struct MirValue *value);

struct MirValue *codegen_gep(struct codegen *ctx, struct PointerType *type, struct MirValue *ptr, struct MirValue *idx,
                             bool nuw);

struct MirValue *codegen_array_gep(struct codegen *ctx, struct IncompleteArrayType *type, struct MirValue *ptr,
                                   struct MirValue *idx, bool nuw);

struct MirValue *codegen_struct_gep(struct codegen *ctx, struct RecordType *type, struct FieldDecl *field,
                                    struct MirValue *ptr);

struct MirValue *codegen_member(struct codegen *ctx, struct RecordType *type, struct ValueDecl *decl,
                                struct MirValue *ptr);

enum abi_type_kind {
    ABI_TYPE_COERCE,
    ABI_TYPE_DIRECT,
    ABI_TYPE_INDIRECT,
};

struct abi_type {
    enum abi_type_kind kind;
    bool noundef;
    struct MirType *type;
    struct MirType *byval;
    enum MirExtendKind extend;
};

struct abi_registers {
    bool gp_first;
    size_t num_gp;
    size_t num_fp;
};

void codegen_classify_return(struct codegen *ctx, struct QualType *type, struct abi_type *abi);

void codegen_classify_argument(struct codegen *ctx, struct QualType *type, struct abi_type *abi);

void codegen_classify_registers(struct codegen *ctx, struct QualType *type, struct abi_registers *abi);

struct MirValue *codegen_load_return(struct codegen *ctx, struct QualType *type, struct MirValue *value);

struct MirValue *codegen_argument_store(struct codegen *ctx, struct QualType *type, struct MirValue *value);

struct MirSignature *codegen_function_signature(struct codegen *ctx, struct FunctionProtoType *proto_ty, bool noreturn);

struct MirValue *codegen_call(struct codegen *ctx, struct CallExpr *expr);

void codegen_call_aggregate(struct codegen *ctx, struct CallExpr *expr, struct MirValue *dst);

struct MirType *codegen_get_type(struct codegen *ctx, struct Decl *key);

void codegen_put_type(struct codegen *ctx, struct Decl *key, struct MirType *addr);

struct MirBlock *codegen_get_block(struct codegen *ctx, struct Decl *key);

void codegen_put_block(struct codegen *ctx, struct Decl *key, struct MirBlock *addr);

struct MirValue *codegen_get_value(struct codegen *ctx, struct Decl *key);

void codegen_put_value(struct codegen *ctx, struct Decl *key, struct MirValue *addr);

struct MirGlobal *codegen_get_global(struct codegen *ctx, struct Decl *key);

void codegen_put_global(struct codegen *ctx, struct Decl *key, struct MirGlobal *addr);

struct MirFunction *codegen_get_function(struct codegen *ctx, struct Decl *key);

void codegen_put_function(struct codegen *ctx, struct Decl *key, struct MirFunction *addr);

struct FunctionEmit {
    struct FunctionDecl *decl;
    struct rb_node node;
};

void codegen_put_deferred(struct codegen *ctx, struct FunctionDecl *decl);

void codegen_del_deferred(struct codegen *ctx, struct FunctionDecl *decl);

void codegen_translation_unit(struct codegen *ctx, struct TranslationUnitDecl *unit);

#endif
