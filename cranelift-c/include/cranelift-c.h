#ifndef CRANELIFT_C_H
#define CRANELIFT_C_H

#include "linux/types.h"

#include <stddef.h>

typedef u32 CraneliftBlock;
typedef u32 CraneliftConstant;
typedef u32 CraneliftDataId;
typedef u32 CraneliftDynamicStackSlot;
typedef u32 CraneliftDynamicType;
typedef u32 CraneliftExceptionTable;
typedef u32 CraneliftFuncId;
typedef u32 CraneliftFuncRef;
typedef u32 CraneliftGlobalValue;
typedef u32 CraneliftImmediate;
typedef u32 CraneliftInst;
typedef u32 CraneliftJumpTable;
typedef u32 CraneliftMemFlags;
typedef u32 CraneliftSigRef;
typedef u32 CraneliftStackSlot;
typedef u32 CraneliftUserExternalNameRef;
typedef u32 CraneliftValue;

enum CraneliftType {
    CRANELIFT_TYPE_I8 = 0x74,
    CRANELIFT_TYPE_I16 = 0x75,
    CRANELIFT_TYPE_I32 = 0x76,
    CRANELIFT_TYPE_I64 = 0x77,
    CRANELIFT_TYPE_I128 = 0x78,
    CRANELIFT_TYPE_F16 = 0x79,
    CRANELIFT_TYPE_F32 = 0x7a,
    CRANELIFT_TYPE_F64 = 0x7b,
    CRANELIFT_TYPE_F128 = 0x7c,
    CRANELIFT_TYPE_I8X2 = 0x84,
    CRANELIFT_TYPE_I16X2 = 0x85,
    CRANELIFT_TYPE_I32X2 = 0x86,
    CRANELIFT_TYPE_I64X2 = 0x87,
    CRANELIFT_TYPE_I128X2 = 0x88,
    CRANELIFT_TYPE_F16X2 = 0x89,
    CRANELIFT_TYPE_F32X2 = 0x8a,
    CRANELIFT_TYPE_F64X2 = 0x8b,
    CRANELIFT_TYPE_F128X2 = 0x8c,
    CRANELIFT_TYPE_I8X4 = 0x94,
    CRANELIFT_TYPE_I16X4 = 0x95,
    CRANELIFT_TYPE_I32X4 = 0x96,
    CRANELIFT_TYPE_I64X4 = 0x97,
    CRANELIFT_TYPE_I128X4 = 0x98,
    CRANELIFT_TYPE_F16X4 = 0x99,
    CRANELIFT_TYPE_F32X4 = 0x9a,
    CRANELIFT_TYPE_F64X4 = 0x9b,
    CRANELIFT_TYPE_F128X4 = 0x9c,
    CRANELIFT_TYPE_I8X8 = 0xa4,
    CRANELIFT_TYPE_I16X8 = 0xa5,
    CRANELIFT_TYPE_I32X8 = 0xa6,
    CRANELIFT_TYPE_I64X8 = 0xa7,
    CRANELIFT_TYPE_F16X8 = 0xa9,
    CRANELIFT_TYPE_F32X8 = 0xaa,
    CRANELIFT_TYPE_F64X8 = 0xab,
    CRANELIFT_TYPE_I8X16 = 0xb4,
    CRANELIFT_TYPE_I16X16 = 0xb5,
    CRANELIFT_TYPE_I32X16 = 0xb6,
    CRANELIFT_TYPE_F16X16 = 0xb9,
    CRANELIFT_TYPE_F32X16 = 0xba,
    CRANELIFT_TYPE_I8X32 = 0xc4,
    CRANELIFT_TYPE_I16X32 = 0xc5,
    CRANELIFT_TYPE_F16X32 = 0xc9,
    CRANELIFT_TYPE_I8X64 = 0xd4,
    CRANELIFT_TYPE_I8X2XN = 0x104,
    CRANELIFT_TYPE_I16X2XN = 0x105,
    CRANELIFT_TYPE_I32X2XN = 0x106,
    CRANELIFT_TYPE_I64X2XN = 0x107,
    CRANELIFT_TYPE_I128X2XN = 0x108,
    CRANELIFT_TYPE_F16X2XN = 0x109,
    CRANELIFT_TYPE_F32X2XN = 0x10a,
    CRANELIFT_TYPE_F64X2XN = 0x10b,
    CRANELIFT_TYPE_F128X2XN = 0x10c,
    CRANELIFT_TYPE_I8X4XN = 0x114,
    CRANELIFT_TYPE_I16X4XN = 0x115,
    CRANELIFT_TYPE_I32X4XN = 0x116,
    CRANELIFT_TYPE_I64X4XN = 0x117,
    CRANELIFT_TYPE_I128X4XN = 0x118,
    CRANELIFT_TYPE_F16X4XN = 0x119,
    CRANELIFT_TYPE_F32X4XN = 0x11a,
    CRANELIFT_TYPE_F64X4XN = 0x11b,
    CRANELIFT_TYPE_F128X4XN = 0x11c,
    CRANELIFT_TYPE_I8X8XN = 0x124,
    CRANELIFT_TYPE_I16X8XN = 0x125,
    CRANELIFT_TYPE_I32X8XN = 0x126,
    CRANELIFT_TYPE_I64X8XN = 0x127,
    CRANELIFT_TYPE_F16X8XN = 0x129,
    CRANELIFT_TYPE_F32X8XN = 0x12a,
    CRANELIFT_TYPE_F64X8XN = 0x12b,
    CRANELIFT_TYPE_I8X16XN = 0x134,
    CRANELIFT_TYPE_I16X16XN = 0x135,
    CRANELIFT_TYPE_I32X16XN = 0x136,
    CRANELIFT_TYPE_F16X16XN = 0x139,
    CRANELIFT_TYPE_F32X16XN = 0x13a,
    CRANELIFT_TYPE_I8X32XN = 0x144,
    CRANELIFT_TYPE_I16X32XN = 0x145,
    CRANELIFT_TYPE_F16X32XN = 0x149,
    CRANELIFT_TYPE_I8X64XN = 0x154,
};

enum CraneliftLinkage {
    CRANELIFT_LINKAGE_IMPORT = 0,
    CRANELIFT_LINKAGE_LOCAL = 1,
    CRANELIFT_LINKAGE_PREEMPTIBLE = 2,
    CRANELIFT_LINKAGE_HIDDEN = 3,
    CRANELIFT_LINKAGE_EXPORT = 4,
};

enum CraneliftArgumentExtension {
    CRANELIFT_ARGUMENT_EXTENSION_NONE = 0,
    CRANELIFT_ARGUMENT_EXTENSION_UEXT = 1,
    CRANELIFT_ARGUMENT_EXTENSION_SEXT = 2,
};

enum CraneliftEndianness {
    CRANELIFT_ENDIANNESS_LITTLE = 0,
    CRANELIFT_ENDIANNESS_BIG = 1,
};

enum CraneliftAtomicRmwOp {
    CRANELIFT_ATOMIC_RMW_OP_ADD = 0,
    CRANELIFT_ATOMIC_RMW_OP_SUB = 1,
    CRANELIFT_ATOMIC_RMW_OP_AND = 2,
    CRANELIFT_ATOMIC_RMW_OP_NAND = 3,
    CRANELIFT_ATOMIC_RMW_OP_OR = 4,
    CRANELIFT_ATOMIC_RMW_OP_XOR = 5,
    CRANELIFT_ATOMIC_RMW_OP_XCHG = 6,
    CRANELIFT_ATOMIC_RMW_OP_UMIN = 7,
    CRANELIFT_ATOMIC_RMW_OP_UMAX = 8,
    CRANELIFT_ATOMIC_RMW_OP_SMIN = 9,
    CRANELIFT_ATOMIC_RMW_OP_SMAX = 10,
};

enum CraneliftIntCC {
    CRANELIFT_INT_CC_EQUAL = 0,
    CRANELIFT_INT_CC_NOT_EQUAL = 1,
    CRANELIFT_INT_CC_SIGNED_LESS_THAN = 2,
    CRANELIFT_INT_CC_SIGNED_GREATER_THAN_OR_EQUAL = 3,
    CRANELIFT_INT_CC_SIGNED_GREATER_THAN = 4,
    CRANELIFT_INT_CC_SIGNED_LESS_THAN_OR_EQUAL = 5,
    CRANELIFT_INT_CC_UNSIGNED_LESS_THAN = 6,
    CRANELIFT_INT_CC_UNSIGNED_GREATER_THAN_OR_EQUAL = 7,
    CRANELIFT_INT_CC_UNSIGNED_GREATER_THAN = 8,
    CRANELIFT_INT_CC_UNSIGNED_LESS_THAN_OR_EQUAL = 9,
};

enum CraneliftFloatCC {
    CRANELIFT_FLOAT_CC_ORDERED = 0,
    CRANELIFT_FLOAT_CC_UNORDERED = 1,
    CRANELIFT_FLOAT_CC_EQUAL = 2,
    CRANELIFT_FLOAT_CC_NOT_EQUAL = 3,
    CRANELIFT_FLOAT_CC_ORDERED_NOT_EQUAL = 4,
    CRANELIFT_FLOAT_CC_UNORDERED_OR_EQUAL = 5,
    CRANELIFT_FLOAT_CC_LESS_THAN = 6,
    CRANELIFT_FLOAT_CC_LESS_THAN_OR_EQUAL = 7,
    CRANELIFT_FLOAT_CC_GREATER_THAN = 8,
    CRANELIFT_FLOAT_CC_GREATER_THAN_OR_EQUAL = 9,
    CRANELIFT_FLOAT_CC_UNORDERED_OR_LESS_THAN = 10,
    CRANELIFT_FLOAT_CC_UNORDERED_OR_LESS_THAN_OR_EQUAL = 11,
    CRANELIFT_FLOAT_CC_UNORDERED_OR_GREATER_THAN = 12,
    CRANELIFT_FLOAT_CC_UNORDERED_OR_GREATER_THAN_OR_EQUAL = 13,
};

enum CraneliftReloc {
    CRANELIFT_RELOC_ABS4 = 0,
    CRANELIFT_RELOC_ABS8 = 1,
    CRANELIFT_RELOC_X86_PC_REL4 = 2,
    CRANELIFT_RELOC_X86_CALL_PC_REL4 = 3,
    CRANELIFT_RELOC_X86_CALL_PLT_REL4 = 4,
    CRANELIFT_RELOC_X86_GOTPC_REL4 = 5,
    CRANELIFT_RELOC_X86_SEC_REL = 6,
    CRANELIFT_RELOC_ARM32_CALL = 7,
    CRANELIFT_RELOC_ARM64_CALL = 8,
    CRANELIFT_RELOC_S390X_PC_REL32_DBL = 9,
    CRANELIFT_RELOC_S390X_PLT_REL32_DBL = 10,
    CRANELIFT_RELOC_ELF_X86_64_TLS_GD = 11,
    CRANELIFT_RELOC_MACHO_X86_64_TLV = 12,
    CRANELIFT_RELOC_MACHO_AARCH64_TLS_ADR_PAGE21 = 13,
    CRANELIFT_RELOC_MACHO_AARCH64_TLS_ADR_PAGE_OFF12 = 14,
    CRANELIFT_RELOC_AARCH64_TLS_DESC_ADR_PAGE21 = 15,
    CRANELIFT_RELOC_AARCH64_TLS_DESC_LD64_LO12 = 16,
    CRANELIFT_RELOC_AARCH64_TLS_DESC_ADD_LO12 = 17,
    CRANELIFT_RELOC_AARCH64_TLS_DESC_CALL = 18,
    CRANELIFT_RELOC_AARCH64_ADR_GOT_PAGE21 = 19,
    CRANELIFT_RELOC_AARCH64_ADR_PREL_PG_HI21 = 20,
    CRANELIFT_RELOC_AARCH64_ADD_ABS_LO12_NC = 21,
    CRANELIFT_RELOC_AARCH64_LD64_GOT_LO12_NC = 22,
    CRANELIFT_RELOC_RISCV_CALL_PLT = 23,
    CRANELIFT_RELOC_RISCV_TLS_GD_HI20 = 24,
    CRANELIFT_RELOC_RISCV_PC_REL_LO12_I = 25,
    CRANELIFT_RELOC_RISCV_GOT_HI20 = 26,
    CRANELIFT_RELOC_RISCV_PC_REL_HI20 = 27,
    CRANELIFT_RELOC_S390X_TLS_GD64 = 28,
    CRANELIFT_RELOC_S390X_TLS_GD_CALL = 29,
    CRANELIFT_RELOC_PULLEY_PC_REL = 30,
    CRANELIFT_RELOC_PULLEY_CALL_INDIRECT_HOST = 31,
};

enum CraneliftMachOPlatform {
    CRANELIFT_MACHO_PLATFORM_UNKNOWN = 0,
    CRANELIFT_MACHO_PLATFORM_MACOS = 1,
    CRANELIFT_MACHO_PLATFORM_IOS = 2,
    CRANELIFT_MACHO_PLATFORM_TVOS = 3,
    CRANELIFT_MACHO_PLATFORM_WATCHOS = 4,
    CRANELIFT_MACHO_PLATFORM_BRIDGEOS = 5,
    CRANELIFT_MACHO_PLATFORM_MACCATALYST = 6,
    CRANELIFT_MACHO_PLATFORM_IOSSIMULATOR = 7,
    CRANELIFT_MACHO_PLATFORM_TVOSSIMULATOR = 8,
    CRANELIFT_MACHO_PLATFORM_WATCHOSSIMULATOR = 9,
    CRANELIFT_MACHO_PLATFORM_DRIVERKIT = 10,
    CRANELIFT_MACHO_PLATFORM_VISIONOS = 11,
    CRANELIFT_MACHO_PLATFORM_VISIONOSSIMULATOR = 12,
    CRANELIFT_MACHO_PLATFORM_FIRMWARE = 13,
    CRANELIFT_MACHO_PLATFORM_SEPOS = 14,
    CRANELIFT_MACHO_PLATFORM_MACOS_EXCLAVECORE = 15,
    CRANELIFT_MACHO_PLATFORM_MACOS_EXCLAVEKIT = 16,
    CRANELIFT_MACHO_PLATFORM_IOS_EXCLAVECORE = 17,
    CRANELIFT_MACHO_PLATFORM_IOS_EXCLAVEKIT = 18,
    CRANELIFT_MACHO_PLATFORM_TVOS_EXCLAVECORE = 19,
    CRANELIFT_MACHO_PLATFORM_TVOS_EXCLAVEKIT = 20,
    CRANELIFT_MACHO_PLATFORM_WATCHOS_EXCLAVECORE = 21,
    CRANELIFT_MACHO_PLATFORM_WATCHOS_EXCLAVEKIT = 22,
    CRANELIFT_MACHO_PLATFORM_VISIONOS_EXCLAVECORE = 23,
    CRANELIFT_MACHO_PLATFORM_VISIONOS_EXCLAVEKIT = 24,
    CRANELIFT_MACHO_PLATFORM_ANY = 0xFFFFFFFF,
};

typedef enum CraneliftArgumentExtension CraneliftArgumentExtension;
typedef enum CraneliftAtomicRmwOp CraneliftAtomicRmwOp;
typedef enum CraneliftEndianness CraneliftEndianness;
typedef enum CraneliftFloatCC CraneliftFloatCC;
typedef enum CraneliftIntCC CraneliftIntCC;
typedef enum CraneliftLinkage CraneliftLinkage;
typedef enum CraneliftMachOPlatform CraneliftMachOPlatform;
typedef enum CraneliftReloc CraneliftReloc;
typedef enum CraneliftType CraneliftType;

struct CraneliftModuleReloc {
    u32 offset;
    CraneliftReloc kind;
    u32 namespace;
    u32 index;
    s64 addend;
};

typedef struct CraneliftContext CraneliftContext;
typedef struct CraneliftDataDescription CraneliftDataDescription;
typedef struct CraneliftFlags CraneliftFlags;
typedef struct CraneliftFunction CraneliftFunction;
typedef struct CraneliftFunctionBuilder CraneliftFunctionBuilder;
typedef struct CraneliftFunctionBuilderContext CraneliftFunctionBuilderContext;
typedef struct CraneliftIsaBuilder CraneliftIsaBuilder;
typedef struct CraneliftModuleReloc CraneliftModuleReloc;
typedef struct CraneliftObjectBuilder CraneliftObjectBuilder;
typedef struct CraneliftObjectModule CraneliftObjectModule;
typedef struct CraneliftObjectProduct CraneliftObjectProduct;
typedef struct CraneliftSettingsBuilder CraneliftSettingsBuilder;
typedef struct CraneliftSignature CraneliftSignature;
typedef struct CraneliftTargetFrontendConfig CraneliftTargetFrontendConfig;
typedef struct CraneliftTargetIsa CraneliftTargetIsa;

CraneliftSettingsBuilder *cranelift_settings_builder(void);

void cranelift_settings_builder_set(CraneliftSettingsBuilder *ctx, const char *name, const char *value);

CraneliftFlags *cranelift_settings_flags_new(CraneliftSettingsBuilder *builder);

CraneliftIsaBuilder *cranelift_isa_lookup_by_name(const char *name);

CraneliftTargetIsa *cranelift_isa_builder_finish(CraneliftIsaBuilder *ctx, CraneliftFlags *flags);

CraneliftObjectBuilder *cranelift_object_builder_new(CraneliftTargetIsa *isa, const char *name);

CraneliftObjectModule *cranelift_object_module_new(CraneliftObjectBuilder *builder);

void cranelift_object_module_dispose(CraneliftObjectModule *ctx);

CraneliftObjectProduct *cranelift_object_module_finish(CraneliftObjectModule *ctx);

CraneliftTargetFrontendConfig *cranelift_object_module_target_config(CraneliftObjectModule *ctx);

void cranelift_target_frontend_config_dispose(CraneliftTargetFrontendConfig *ctx);

CraneliftContext *cranelift_object_module_make_context(CraneliftObjectModule *ctx);

void cranelift_object_module_clear_context(CraneliftObjectModule *ctx, CraneliftContext *context);

CraneliftSignature *cranelift_object_module_make_signature(CraneliftObjectModule *ctx);

CraneliftFuncId cranelift_object_module_declare_function(CraneliftObjectModule *ctx, const char *name,
                                                         CraneliftLinkage linkage, CraneliftSignature *signature);

CraneliftFuncId cranelift_object_module_declare_anonymous_function(CraneliftObjectModule *ctx,
                                                                   CraneliftSignature *signature);

CraneliftDataId cranelift_object_module_declare_data(CraneliftObjectModule *ctx, const char *name,
                                                     CraneliftLinkage linkage, bool writable, bool tls);

CraneliftFuncRef cranelift_object_module_declare_func_in_func(CraneliftObjectModule *ctx, CraneliftFuncId func,
                                                              CraneliftFunctionBuilder *builder);

CraneliftGlobalValue cranelift_object_module_declare_data_in_func(CraneliftObjectModule *ctx, CraneliftDataId data,
                                                                  CraneliftFunctionBuilder *builder);

CraneliftFuncRef cranelift_object_module_declare_func_in_data(CraneliftObjectModule *ctx, CraneliftFuncId func,
                                                              CraneliftDataDescription *description);

CraneliftGlobalValue cranelift_object_module_declare_data_in_data(CraneliftObjectModule *ctx, CraneliftDataId data,
                                                                  CraneliftDataDescription *description);

void cranelift_object_module_define_function(CraneliftObjectModule *ctx, CraneliftFuncId func,
                                             CraneliftContext *context);

void cranelift_object_module_define_function_bytes(CraneliftObjectModule *ctx, CraneliftFuncId func, u64 alignment,
                                                   const u8 bytes[], size_t num_bytes,
                                                   const CraneliftModuleReloc relocs[], size_t num_relocs);

void cranelift_object_module_define_data(CraneliftObjectModule *ctx, CraneliftDataId data,
                                         CraneliftDataDescription *description);

void cranelift_object_product_set_function_symbol_name(CraneliftObjectProduct *ctx, CraneliftFuncId func,
                                                       const char *name);

void cranelift_object_product_set_data_symbol_name(CraneliftObjectProduct *ctx, CraneliftDataId data, const char *name);

void cranelift_object_product_set_macho_build_version(CraneliftObjectProduct *ctx, CraneliftMachOPlatform platform,
                                                      u32 minos, u32 sdk);

u8 *cranelift_object_product_emit(CraneliftObjectProduct *ctx, size_t *num_bytes);

void cranelift_bytes_dispose(u8 bytes[], size_t num_bytes);

void cranelift_context_dispose(CraneliftContext *ctx);

CraneliftFunction *cranelift_context_func(CraneliftContext *ctx);

void cranelift_function_set_signature(CraneliftFunction *ctx, CraneliftSignature *signature);

char *cranelift_function_display(CraneliftFunction *ctx);

void cranelift_string_dispose(char *string);

void cranelift_signature_add_param(CraneliftSignature *ctx, CraneliftType type, CraneliftArgumentExtension extension);

void cranelift_signature_add_param_struct_argument(CraneliftSignature *ctx, CraneliftType type, u32 size);

void cranelift_signature_add_param_struct_return(CraneliftSignature *ctx, CraneliftType type);

void cranelift_signature_add_return(CraneliftSignature *ctx, CraneliftType type, CraneliftArgumentExtension extension);

CraneliftDataDescription *cranelift_data_description_new(void);

void cranelift_data_description_define_zeroinit(CraneliftDataDescription *ctx, size_t size);

void cranelift_data_description_define(CraneliftDataDescription *ctx, const u8 bytes[], size_t num_bytes);

void cranelift_data_description_set_align(CraneliftDataDescription *ctx, u64 align);

void cranelift_data_description_write_function_addr(CraneliftDataDescription *ctx, u32 offset,
                                                    CraneliftFuncRef func_ref);

void cranelift_data_description_write_data_addr(CraneliftDataDescription *ctx, u32 offset,
                                                CraneliftGlobalValue global_value, s64 addend);

CraneliftFunctionBuilderContext *cranelift_function_builder_context_new(void);

void cranelift_function_builder_context_dispose(CraneliftFunctionBuilderContext *ctx);

CraneliftFunctionBuilder *cranelift_function_builder_new(CraneliftFunction *func,
                                                         CraneliftFunctionBuilderContext *context);

CraneliftBlock cranelift_create_block(CraneliftFunctionBuilder *ctx);

void cranelift_switch_to_block(CraneliftFunctionBuilder *ctx, CraneliftBlock block);

void cranelift_function_builder_seal_all_blocks(CraneliftFunctionBuilder *ctx);

CraneliftJumpTable cranelift_create_jump_table(CraneliftFunctionBuilder *ctx, CraneliftBlock default_block,
                                               const CraneliftValue default_args[], size_t num_default_args,
                                               const CraneliftBlock blocks[], const CraneliftValue *const args[],
                                               const size_t num_args[], size_t num_blocks);

CraneliftStackSlot cranelift_create_sized_stack_slot(CraneliftFunctionBuilder *ctx, u32 size, u8 align_shift);

CraneliftDynamicStackSlot cranelift_create_dynamic_stack_slot(CraneliftFunctionBuilder *ctx,
                                                              CraneliftDynamicType dynamic_type);

CraneliftSigRef cranelift_import_signature(CraneliftFunctionBuilder *ctx, CraneliftSignature *signature);

CraneliftFuncRef cranelift_import_function(CraneliftFunctionBuilder *ctx, CraneliftUserExternalNameRef name,
                                           CraneliftSigRef signature, bool colocated);

CraneliftGlobalValue cranelift_create_global_value_dyn_scale_target_const(CraneliftFunctionBuilder *ctx,
                                                                          CraneliftType vector_type);

void cranelift_append_block_params_for_function_params(CraneliftFunctionBuilder *ctx, CraneliftBlock block);

void cranelift_function_builder_finalize(CraneliftFunctionBuilder *ctx, const CraneliftTargetFrontendConfig *config);

CraneliftValue cranelift_block_param(CraneliftFunctionBuilder *ctx, CraneliftBlock block, size_t index);

CraneliftValue cranelift_append_block_param(CraneliftFunctionBuilder *ctx, CraneliftBlock block, CraneliftType type);

CraneliftValue cranelift_inst_result(CraneliftFunctionBuilder *ctx, CraneliftInst inst, size_t index);

CraneliftUserExternalNameRef cranelift_declare_imported_user_function(CraneliftFunctionBuilder *ctx, u32 namespace,
                                                                      u32 index);

void cranelift_ext_func_set_colocated(CraneliftFunctionBuilder *ctx, CraneliftFuncRef func_ref, bool colocated);

CraneliftConstant cranelift_constants_insert(CraneliftFunctionBuilder *ctx, const u8 bytes[], size_t num_bytes);

CraneliftImmediate cranelift_immediates_push(CraneliftFunctionBuilder *ctx, const u8 bytes[], size_t num_bytes);

CraneliftMemFlags cranelift_mem_flags_new(CraneliftFunctionBuilder *ctx);

CraneliftMemFlags cranelift_mem_flags_with_aligned(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags,
                                                   bool aligned);

CraneliftMemFlags cranelift_mem_flags_with_endianness(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags,
                                                      CraneliftEndianness endianness);

CraneliftDynamicType cranelift_make_dynamic_ty(CraneliftFunctionBuilder *ctx, CraneliftType base_vector_type,
                                               CraneliftGlobalValue dynamic_scale);

CraneliftInst cranelift_jump(CraneliftFunctionBuilder *ctx, CraneliftBlock block, const CraneliftValue args[],
                             size_t num_args);

CraneliftInst cranelift_brif(CraneliftFunctionBuilder *ctx, CraneliftValue c, CraneliftBlock block_then,
                             const CraneliftValue then_args[], size_t num_then_args, CraneliftBlock block_else,
                             const CraneliftValue else_args[], size_t num_else_args);

CraneliftInst cranelift_br_table(CraneliftFunctionBuilder *ctx, CraneliftValue index, CraneliftJumpTable jump_table);

CraneliftInst cranelift_debugtrap(CraneliftFunctionBuilder *ctx);

CraneliftInst cranelift_trap(CraneliftFunctionBuilder *ctx, u8 code);

CraneliftInst cranelift_trapz(CraneliftFunctionBuilder *ctx, CraneliftValue c, u8 code);

CraneliftInst cranelift_trapnz(CraneliftFunctionBuilder *ctx, CraneliftValue c, u8 code);

CraneliftInst cranelift_return(CraneliftFunctionBuilder *ctx, const CraneliftValue rvals[], size_t num_rvals);

CraneliftInst cranelift_call(CraneliftFunctionBuilder *ctx, CraneliftFuncRef func_ref, const CraneliftValue args[],
                             size_t num_args);

CraneliftInst cranelift_call_indirect(CraneliftFunctionBuilder *ctx, CraneliftSigRef signature, CraneliftValue callee,
                                      const CraneliftValue args[], size_t num_args);

CraneliftInst cranelift_return_call(CraneliftFunctionBuilder *ctx, CraneliftFuncRef func_ref,
                                    const CraneliftValue args[], size_t num_args);

CraneliftInst cranelift_return_call_indirect(CraneliftFunctionBuilder *ctx, CraneliftSigRef signature,
                                             CraneliftValue callee, const CraneliftValue args[], size_t num_args);

CraneliftValue cranelift_func_addr(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftFuncRef func_ref);

CraneliftInst cranelift_try_call(CraneliftFunctionBuilder *ctx, CraneliftFuncRef func_ref, const CraneliftValue args[],
                                 size_t num_args, CraneliftExceptionTable exception_table);

CraneliftInst cranelift_try_call_indirect(CraneliftFunctionBuilder *ctx, CraneliftValue callee,
                                          const CraneliftValue args[], size_t num_args,
                                          CraneliftExceptionTable exception_table);

CraneliftValue cranelift_interrupt_poll(CraneliftFunctionBuilder *ctx, CraneliftValue load_ptr, CraneliftValue context,
                                        u8 code);

CraneliftValue cranelift_splat(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_swizzle(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_x86_pshufb(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_insertlane(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y, u8 idx);

CraneliftValue cranelift_extractlane(CraneliftFunctionBuilder *ctx, CraneliftValue x, u8 idx);

CraneliftValue cranelift_smin(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_umin(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_smax(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_umax(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_avg_round(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_uadd_sat(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_sadd_sat(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_usub_sat(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_ssub_sat(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_load(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftMemFlags flags,
                              CraneliftValue p, s32 offset);

CraneliftInst cranelift_store(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue x,
                              CraneliftValue p, s32 offset);

CraneliftValue cranelift_uload8(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftMemFlags flags,
                                CraneliftValue p, s32 offset);

CraneliftValue cranelift_sload8(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftMemFlags flags,
                                CraneliftValue p, s32 offset);

CraneliftInst cranelift_istore8(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue x,
                                CraneliftValue p, s32 offset);

CraneliftValue cranelift_uload16(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftMemFlags flags,
                                 CraneliftValue p, s32 offset);

CraneliftValue cranelift_sload16(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftMemFlags flags,
                                 CraneliftValue p, s32 offset);

CraneliftInst cranelift_istore16(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue x,
                                 CraneliftValue p, s32 offset);

CraneliftValue cranelift_uload32(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p, s32 offset);

CraneliftValue cranelift_sload32(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p, s32 offset);

CraneliftInst cranelift_istore32(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue x,
                                 CraneliftValue p, s32 offset);

CraneliftValue cranelift_stack_switch(CraneliftFunctionBuilder *ctx, CraneliftValue store_context_ptr,
                                      CraneliftValue load_context_ptr, CraneliftValue in_payload0);

CraneliftValue cranelift_uload8x8(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p, s32 offset);

CraneliftValue cranelift_sload8x8(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p, s32 offset);

CraneliftValue cranelift_uload16x4(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p,
                                   s32 offset);

CraneliftValue cranelift_sload16x4(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p,
                                   s32 offset);

CraneliftValue cranelift_uload32x2(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p,
                                   s32 offset);

CraneliftValue cranelift_sload32x2(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p,
                                   s32 offset);

CraneliftValue cranelift_stack_addr(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftStackSlot slot,
                                    s32 offset);

CraneliftValue cranelift_dynamic_stack_addr(CraneliftFunctionBuilder *ctx, CraneliftType type,
                                            CraneliftDynamicStackSlot slot);

CraneliftValue cranelift_symbol_value(CraneliftFunctionBuilder *ctx, CraneliftType type,
                                      CraneliftGlobalValue global_value);

CraneliftValue cranelift_tls_value(CraneliftFunctionBuilder *ctx, CraneliftType type,
                                   CraneliftGlobalValue global_value);

CraneliftValue cranelift_get_pinned_reg(CraneliftFunctionBuilder *ctx, CraneliftType type);

CraneliftInst cranelift_set_pinned_reg(CraneliftFunctionBuilder *ctx, CraneliftValue addr);

CraneliftValue cranelift_get_frame_pointer(CraneliftFunctionBuilder *ctx, CraneliftType type);

CraneliftValue cranelift_get_stack_pointer(CraneliftFunctionBuilder *ctx, CraneliftType type);

CraneliftValue cranelift_get_return_address(CraneliftFunctionBuilder *ctx, CraneliftType type);

CraneliftValue cranelift_get_exception_handler_address(CraneliftFunctionBuilder *ctx, CraneliftType type,
                                                       CraneliftBlock block, s64 index);

CraneliftValue cranelift_iconst(CraneliftFunctionBuilder *ctx, CraneliftType type, s64 n);

CraneliftValue cranelift_f16const(CraneliftFunctionBuilder *ctx, u16 n);

CraneliftValue cranelift_f32const(CraneliftFunctionBuilder *ctx, f32 n);

CraneliftValue cranelift_f64const(CraneliftFunctionBuilder *ctx, f64 n);

CraneliftValue cranelift_f128const(CraneliftFunctionBuilder *ctx, CraneliftConstant constant);

CraneliftValue cranelift_vconst(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftConstant constant);

CraneliftValue cranelift_shuffle(CraneliftFunctionBuilder *ctx, CraneliftValue a, CraneliftValue b,
                                 CraneliftImmediate mask);

CraneliftInst cranelift_nop(CraneliftFunctionBuilder *ctx);

CraneliftValue cranelift_select(CraneliftFunctionBuilder *ctx, CraneliftValue c, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_select_spectre_guard(CraneliftFunctionBuilder *ctx, CraneliftValue c, CraneliftValue x,
                                              CraneliftValue y);

CraneliftValue cranelift_bitselect(CraneliftFunctionBuilder *ctx, CraneliftValue c, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_blendv(CraneliftFunctionBuilder *ctx, CraneliftValue c, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_vany_true(CraneliftFunctionBuilder *ctx, CraneliftValue a);

CraneliftValue cranelift_vall_true(CraneliftFunctionBuilder *ctx, CraneliftValue a);

CraneliftValue cranelift_vhigh_bits(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue a);

CraneliftValue cranelift_icmp(CraneliftFunctionBuilder *ctx, CraneliftIntCC cond, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_icmp_imm_s(CraneliftFunctionBuilder *ctx, CraneliftIntCC cond, CraneliftValue x, s64 y);

CraneliftValue cranelift_icmp_imm_u(CraneliftFunctionBuilder *ctx, CraneliftIntCC cond, CraneliftValue x, s64 y);

CraneliftValue cranelift_iadd(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_iadd_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_iadd_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_isub(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_ineg(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_iabs(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_imul(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_imul_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_imul_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_umulhi(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_smulhi(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_sqmul_round_sat(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_x86_pmulhrsw(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_udiv(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_udiv_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_udiv_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_sdiv(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_sdiv_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_sdiv_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_urem(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_urem_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_urem_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_srem(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_srem_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_srem_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_sadd_overflow_cin(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                           CraneliftValue c_in, CraneliftValue *c_out);

CraneliftValue cranelift_uadd_overflow_cin(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                           CraneliftValue c_in, CraneliftValue *c_out);

CraneliftValue cranelift_uadd_overflow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                       CraneliftValue *of);

CraneliftValue cranelift_sadd_overflow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                       CraneliftValue *of);

CraneliftValue cranelift_usub_overflow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                       CraneliftValue *of);

CraneliftValue cranelift_ssub_overflow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                       CraneliftValue *of);

CraneliftValue cranelift_umul_overflow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                       CraneliftValue *of);

CraneliftValue cranelift_smul_overflow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                       CraneliftValue *of);

CraneliftValue cranelift_uadd_overflow_trap(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y, u8 code);

CraneliftValue cranelift_ssub_overflow_bin(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                           CraneliftValue b_in, CraneliftValue *b_out);

CraneliftValue cranelift_usub_overflow_bin(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y,
                                           CraneliftValue b_in, CraneliftValue *b_out);

CraneliftValue cranelift_band(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_band_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_band_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_bor(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_bor_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_bor_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_bxor(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_bxor_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_bxor_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_bnot(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_rotl(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_rotl_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_rotl_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_rotr(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_rotr_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_rotr_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_ishl(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_ishl_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_ishl_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_ushr(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_ushr_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_ushr_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_sshr(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_sshr_imm_s(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_sshr_imm_u(CraneliftFunctionBuilder *ctx, CraneliftValue x, s64 y);

CraneliftValue cranelift_bitrev(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_clz(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_cls(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_ctz(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_bswap(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_popcnt(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_fcmp(CraneliftFunctionBuilder *ctx, CraneliftFloatCC cond, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_fadd(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_fsub(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_fmul(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_fdiv(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_sqrt(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_fma(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y, CraneliftValue z);

CraneliftValue cranelift_fneg(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_fabs(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_fcopysign(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_fmin(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_fmax(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_ceil(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_floor(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_trunc(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_nearest(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_bitcast(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftMemFlags flags,
                                 CraneliftValue x);

CraneliftValue cranelift_scalar_to_vector(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue s);

CraneliftValue cranelift_bmask(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_ireduce(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_snarrow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_unarrow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_uunarrow(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_swiden_low(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_swiden_high(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_uwiden_low(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_uwiden_high(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_iadd_pairwise(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_x86_pmaddubsw(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_uextend(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_sextend(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_fpromote(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_fdemote(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_fvdemote(CraneliftFunctionBuilder *ctx, CraneliftValue x);

CraneliftValue cranelift_fvpromote_low(CraneliftFunctionBuilder *ctx, CraneliftValue a);

CraneliftValue cranelift_fcvt_to_uint(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_fcvt_to_sint(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_fcvt_to_uint_sat(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_fcvt_to_sint_sat(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_x86_cvtt2dq(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_fcvt_from_uint(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_fcvt_from_sint(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftValue x);

CraneliftValue cranelift_isplit(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue *hi);

CraneliftValue cranelift_iconcat(CraneliftFunctionBuilder *ctx, CraneliftValue lo, CraneliftValue hi);

CraneliftValue cranelift_atomic_rmw(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftMemFlags flags,
                                    CraneliftAtomicRmwOp op, CraneliftValue p, CraneliftValue x);

CraneliftValue cranelift_atomic_cas(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue p,
                                    CraneliftValue e, CraneliftValue x);

CraneliftValue cranelift_atomic_load(CraneliftFunctionBuilder *ctx, CraneliftType type, CraneliftMemFlags flags,
                                     CraneliftValue p);

CraneliftInst cranelift_atomic_store(CraneliftFunctionBuilder *ctx, CraneliftMemFlags flags, CraneliftValue x,
                                     CraneliftValue p);

CraneliftInst cranelift_fence(CraneliftFunctionBuilder *ctx);

CraneliftValue cranelift_extract_vector(CraneliftFunctionBuilder *ctx, CraneliftValue x, u8 y);

CraneliftInst cranelift_sequence_point(CraneliftFunctionBuilder *ctx);

CraneliftValue cranelift_stack_load(CraneliftFunctionBuilder *ctx, CraneliftType pointer_type, CraneliftType type,
                                    CraneliftStackSlot slot, s32 offset);

CraneliftInst cranelift_stack_store(CraneliftFunctionBuilder *ctx, CraneliftType pointer_type, CraneliftValue x,
                                    CraneliftStackSlot slot, s32 offset);

CraneliftValue cranelift_dynamic_stack_load(CraneliftFunctionBuilder *ctx, CraneliftType pointer_type,
                                            CraneliftType type, CraneliftDynamicStackSlot slot);

CraneliftInst cranelift_dynamic_stack_store(CraneliftFunctionBuilder *ctx, CraneliftType pointer_type, CraneliftValue x,
                                            CraneliftDynamicStackSlot slot);

CraneliftValue cranelift_band_not(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_bor_not(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

CraneliftValue cranelift_bxor_not(CraneliftFunctionBuilder *ctx, CraneliftValue x, CraneliftValue y);

#endif
