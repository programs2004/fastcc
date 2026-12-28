#include "mirgen.h"

#include "aarch64.h"
#include "abi.h"
#include "report.h"
#include "target.h"
#include "x86_64.h"

#include "linux/align.h"
#include "linux/ilog2.h"
#include "linux/math.h"
#include "linux/minmax.h"
#include "linux/overflow.h"

#include <assert.h>
#include <string.h>

static void mirgen_module_init(struct MirGenModule *ctx, struct MirModule *module)
{
    ctx->module = module;
    hash_init(ctx->entries);
    arena_init(&ctx->arena);
}

static void mirgen_module_dispose(struct MirGenModule *ctx)
{
    arena_dispose(&ctx->arena);
}

struct MirGenEntry {
    const void *key;
    void *value;
    struct hlist_node node;
};

static void mirgen_put(struct MirGenModule *ctx, const void *key, void *value)
{
    struct MirGenEntry *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->value = value;
    hash_add(ctx->entries, &new->node, (uintptr_t)key);
}

static void *mirgen_lookup(struct MirGenModule *ctx, const void *key)
{
    struct hlist_node *node = ctx->entries[hash_min((uintptr_t)key, HASH_BITS(ctx->entries))].first;
    while (node) {
        auto entry = hlist_entry(node, struct MirGenEntry, node);
        if (entry->key == key)
            return entry->value;

        node = node->next;
    }

    return nullptr;
}

static void *mirgen_get(struct MirGenModule *ctx, const void *key)
{
    void *value = mirgen_lookup(ctx, key);
    assert(value);
    return value;
}

static void mirgen_builder_init(struct MirGenBuilder *ctx, struct MirGenModule *module, struct HirFunction *function)
{
    hash_init(ctx->skips);
    hash_init(ctx->blocks);
    hash_init(ctx->results);
    arena_init(&ctx->arena);

    struct HirFunctionType *type = function->type;
    ctx->module = module;
    ctx->abi = abi_function_info(module, type->result, type->params, type->count, type->count);
    mir_builder_init(&ctx->builder, module->module, mirgen_get(module, function));
}

static void mirgen_builder_dispose(struct MirGenBuilder *ctx)
{
    arena_dispose(&ctx->arena);
}

struct MirGenBlock {
    const struct HirBlock *key;
    struct MirBlock *first;
    struct MirBlock *last;
    struct hlist_node node;
};

static struct MirGenBlock *mirgen_block_lookup(struct MirGenBuilder *ctx, struct HirBlock *block)
{
    struct MirGenBlock *it;
    hash_for_each_possible (ctx->blocks, it, node, (uintptr_t)block) {
        if (it->key == block)
            return it;
    }

    return nullptr;
}

static struct MirBlock *mirgen_block(struct MirGenBuilder *ctx, struct HirBlock *block)
{
    struct MirGenBlock *found = mirgen_block_lookup(ctx, block);
    if (found)
        return found->first;

    struct MirGenBlock *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = block;
    new->first = mir_block_new(&ctx->builder);
    new->last = new->first;

    hash_add(ctx->blocks, &new->node, (uintptr_t)block);
    return new->first;
}

struct MirGenResult {
    size_t index;
    const struct HirInst *inst;
    struct MirGenValue *value;
    struct hlist_node node;
};

static void mirgen_result_put(struct MirGenBuilder *ctx, struct HirInst *inst, size_t index, struct MirGenValue *value)
{
    struct MirGenResult *new = arena_bump(&ctx->arena, sizeof *new);
    new->inst = inst;
    new->index = index;
    new->value = value;
    hash_add(ctx->results, &new->node, (uintptr_t)inst);
}

static struct MirGenValue *mirgen_result(struct MirGenBuilder *ctx, struct HirInst *inst, size_t index)
{
    struct MirGenResult *it;
    hash_for_each_possible (ctx->results, it, node, (uintptr_t)inst) {
        if (it->inst == inst && it->index == index)
            return it->value;
    }

    unreachable();
}

static enum MirLinkageKind mirgen_linkage(enum HirLinkageKind linkage)
{
    switch (linkage) {
    case HIR_LINKAGE_LOCAL:
        return MIR_LINKAGE_LOCAL;
    case HIR_LINKAGE_EXPORT:
        return MIR_LINKAGE_EXPORT;
    case HIR_LINKAGE_IMPORT:
        return MIR_LINKAGE_IMPORT;
    default:
        unreachable();
    }
}

static enum MirAtomicOrdering mirgen_ordering(enum HirAtomicOrdering ordering)
{
    switch (ordering) {
    case HIR_ATOMIC_NONE:
        return MIR_ATOMIC_NONE;
    case HIR_ATOMIC_RELAXED:
        return MIR_ATOMIC_RELAXED;
    case HIR_ATOMIC_ACQUIRE:
        return MIR_ATOMIC_ACQUIRE;
    case HIR_ATOMIC_RELEASE:
        return MIR_ATOMIC_RELEASE;
    case HIR_ATOMIC_ACQ_REL:
        return MIR_ATOMIC_ACQ_REL;
    case HIR_ATOMIC_SEQ_CST:
        return MIR_ATOMIC_SEQ_CST;
    default:
        unreachable();
    }
}

static struct MirType *mirgen_integer_type(struct MirGenModule *ctx, u64 size)
{
    switch (size) {
    case 1:
        return mir_type_i1();
    case 8:
        return mir_type_i8();
    case 16:
        return mir_type_i16();
    case 32:
        return mir_type_i32();
    case 64:
        return mir_type_i64();
    case 128:
        return mir_type_i128();
    default:
        return &mir_type_integer(ctx->module, size)->type;
    }
}

static u64 integer_memory_size(struct HirType *type)
{
    if (container_of(type, struct HirIntegerType, type)->IsBitInt)
        return hir_type_sizeof(type) * 8;

    return type->size;
}

static bool integer_has_padding(struct HirType *type)
{
    return hir_type_is_integer(type) && integer_memory_size(type) != type->size;
}

static struct HirFieldInfo *hir_type_field_at(struct HirRecordType *type, size_t index)
{
    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (index-- == 0)
            return it;
    }

    unreachable();
}

static bool hir_type_signed(struct HirType *type)
{
    if (hir_type_is_bool(type))
        return false;

    if (!hir_type_is_integer(type))
        return false;

    return container_of(type, struct HirIntegerType, type)->IsSigned;
}

static struct HirType *hir_type_scalar(struct HirType *type)
{
    if (!hir_type_is_vector(type))
        return type;

    return container_of(type, struct HirVectorType, type)->elem;
}

static struct HirType *hir_type_pointee(struct HirType *type)
{
    if (!hir_type_is_pointer(type))
        return nullptr;

    return container_of(type, struct HirPointerType, type)->pointee;
}

static struct MirType *mirgen_complex_type(struct MirGenModule *ctx, struct HirComplexType *type)
{
    struct MirType *elem = mirgen_memory_type(ctx, type->elem);
    struct MirType *fields[] = {elem, elem};
    return &mir_type_struct(ctx->module, fields, 2, false)->type;
}

static struct MirType *mirgen_array_type(struct MirGenModule *ctx, struct HirArrayType *type)
{
    struct MirType *elem = mirgen_memory_type(ctx, type->elem);
    return &mir_type_array(ctx->module, elem, type->count)->type;
}

static struct MirType *mirgen_vector_type(struct MirGenModule *ctx, struct HirVectorType *type)
{
    if (hir_type_is_bool(type->elem)) {
        u32 size = max(type->count, u32(8));
        return &mir_type_integer(ctx->module, size)->type;
    }

    struct MirType *elem = mirgen_type(ctx, type->elem);
    return &mir_type_vector(ctx->module, elem, type->count)->type;
}

static struct MirType *mirgen_padding_type(struct MirGenModule *ctx, u64 size)
{
    if (size == 1)
        return mir_type_i8();

    return &mir_type_array(ctx->module, mir_type_i8(), size)->type;
}

static struct HirFieldInfo *union_largest_field(struct HirRecordType *type)
{
    u64 max = 0;
    struct HirFieldInfo *field = nullptr;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        u64 size = hir_type_sizeof(it->type);
        if (field == nullptr || size > max || (size == max && it->type->alignment > field->type->alignment)) {
            field = it;
            max = size;
        }
    }

    return field;
}

static struct MirStructType *mirgen_union_type(struct MirGenModule *ctx, struct HirRecordType *type)
{
    if (list_empty(&type->fields))
        return mir_type_struct(ctx->module, nullptr, 0, false);

    struct HirFieldInfo *field = union_largest_field(type);
    struct MirType *fields[2] = {mirgen_memory_type(ctx, field->type)};

    size_t num_fields = 1;
    u64 field_size = hir_type_sizeof(field->type);

    u64 record_size = hir_type_sizeof(&type->type);
    if (field_size < record_size) {
        u64 pad_size = record_size - field_size;
        fields[num_fields++] = &mir_type_array(ctx->module, mir_type_i8(), pad_size)->type;
    }

    return mir_type_struct(ctx->module, fields, num_fields, false);
}

static void struct_type_add_padding(struct MirGenModule *ctx, struct MirType *fields[], size_t *index, u64 *offset,
                                    u64 target)
{
    if (*offset == target)
        return;

    assert(*offset < target && IS_ALIGNED(target - *offset, 8));

    u64 size = (target - *offset) / 8;
    fields[(*index)++] = mirgen_padding_type(ctx, size);
    *offset = target;
}

struct StructLayout {
    struct MirType *type;
    u64 offset;
};

static struct MirStructType *mirgen_struct_type(struct MirGenModule *ctx, struct HirRecordType *type, size_t indexes[])
{
    size_t count = list_count_nodes(&type->fields);

    size_t num_indexes = 0, num_fields = 0;
    struct StructLayout *mir_fields = arena_bump(&ctx->arena, count * sizeof(struct StructLayout));

    bool packed = false;
    struct BitFieldStorage storage = {};

    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (it->IsBitField && it->size != 0) {
            if (it->offset + it->size > storage.offset + storage.size) {
                storage = hir_bitfield_storage(type, it);

                struct MirType *field = &mir_type_integer(ctx->module, storage.size)->type;
                mir_fields[num_fields++] = (struct StructLayout){.type = field, .offset = storage.offset};
            }

            indexes[num_indexes++] = num_fields - 1;
            continue;
        }

        storage = (struct BitFieldStorage){};
        if (it->IsBitField) {
            indexes[num_indexes++] = 0;
            continue;
        }

        struct MirType *field = mirgen_memory_type(ctx, it->type);
        mir_fields[num_fields++] = (struct StructLayout){.type = field, .offset = it->offset};
        indexes[num_indexes++] = num_fields - 1;
    }

    u64 natural = 0;
    for (size_t i = 0; i < num_fields; i++) {
        struct MirType *field = mir_fields[i].type;
        natural = ALIGN(natural, mir_type_alignof(field) * 8);

        if (natural != mir_fields[i].offset) {
            packed = true;
            break;
        }

        natural += mir_type_sizeof(field) * 8;
    }

    size_t mir_index = 0;
    size_t *positions = arena_bump(&ctx->arena, num_fields * sizeof(size_t));
    struct MirType **fields = arena_bump(&ctx->arena, (num_fields * 2 + 1) * sizeof(struct MirType *));

    u64 offset = 0;
    for (size_t i = 0; i < num_fields; i++) {
        if (packed)
            struct_type_add_padding(ctx, fields, &mir_index, &offset, mir_fields[i].offset);

        positions[i] = mir_index;
        fields[mir_index++] = mir_fields[i].type;
        offset = mir_fields[i].offset + mir_type_sizeof(mir_fields[i].type) * 8;
    }

    for (size_t i = 0; i < count; i++) {
        indexes[i] = positions[indexes[i]];
    }

    u64 size = hir_type_sizeof(&type->type);
    if (packed && offset != size * 8)
        struct_type_add_padding(ctx, fields, &mir_index, &offset, size * 8);

    return mir_type_struct(ctx->module, fields, mir_index, packed);
}

struct MirGenRecord {
    struct MirStructType *type;
    size_t indexes[];
};

static struct MirGenRecord *mirgen_record_type(struct MirGenModule *ctx, struct HirRecordType *type)
{
    struct MirGenRecord *found = mirgen_lookup(ctx, type);
    if (found)
        return found;

    size_t count = !type->IsUnion ? list_count_nodes(&type->fields) : 0;
    struct MirGenRecord *new = arena_bump(&ctx->arena, struct_size(new, indexes, count));

    if (type->IsUnion) {
        new->type = mirgen_union_type(ctx, type);
    } else {
        new->type = mirgen_struct_type(ctx, type, new->indexes);
    }

    mirgen_put(ctx, type, new);
    return new;
}

struct MirType *mirgen_memory_type(struct MirGenModule *ctx, struct HirType *type)
{
    switch (type->kind) {
    case HIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct HirArrayType, type);
        return mirgen_array_type(ctx, derived);
    }

    case HIR_TYPE_BOOL:
        return mir_type_i8();

    case HIR_TYPE_COMPLEX: {
        auto derived = container_of(type, struct HirComplexType, type);
        return mirgen_complex_type(ctx, derived);
    }

    case HIR_TYPE_F16:
        return mir_type_f16();

    case HIR_TYPE_F32:
        return mir_type_f32();

    case HIR_TYPE_F64:
        return mir_type_f64();

    case HIR_TYPE_F80:
        return mir_type_f80();

    case HIR_TYPE_F128:
        return mir_type_f128();

    case HIR_TYPE_FUNCTION:
        unreachable();

    case HIR_TYPE_INTEGER:
        return mirgen_integer_type(ctx, integer_memory_size(type));

    case HIR_TYPE_POINTER:
        return mir_type_ptr();

    case HIR_TYPE_RECORD: {
        auto derived = container_of(type, struct HirRecordType, type);
        return &mirgen_record_type(ctx, derived)->type->type;
    }

    case HIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct HirVectorType, type);
        return mirgen_vector_type(ctx, derived);
    }

    case HIR_TYPE_VOID:
        return nullptr;
    }
}

static struct MirAbiType mirgen_result_type(struct MirGenModule *ctx, struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    switch (abi->kind) {
    case Direct:
        return mir_abi_type(abi->coercion ?: mirgen_type(ctx, entry->type));

    case Extend: {
        struct MirType *type = mirgen_type(ctx, entry->type);
        return abi->SignExt ? mir_abi_type_sext(type) : mir_abi_type_uext(type);
    }

    case Indirect:
    case Ignore:
        return mir_abi_type(nullptr);
    }
}

static struct MirStructType *argument_expansion(struct ArgEntry *entry)
{
    struct MirType *coercion = entry->info.coercion;
    if (!coercion || !mir_type_is_struct(coercion))
        return nullptr;

    return container_of(coercion, struct MirStructType, type);
}

static size_t argument_num_params(struct ArgEntry *entry)
{
    if (entry->info.kind == Ignore)
        return 0;

    struct MirStructType *expansion = argument_expansion(entry);
    return expansion ? expansion->count : 1;
}

static size_t argument_types(struct MirGenModule *ctx, struct ArgEntry *entry, struct MirAbiType params[])
{
    struct ArgInfo *abi = &entry->info;
    switch (abi->kind) {
    case Direct: {
        struct MirStructType *expansion = argument_expansion(entry);
        if (!expansion) {
            params[0] = mir_abi_type(abi->coercion ?: mirgen_type(ctx, entry->type));
            return 1;
        }

        for (size_t i = 0; i < expansion->count; i++) {
            params[i] = mir_abi_type(expansion->fields[i]);
        }

        return expansion->count;
    }

    case Extend: {
        struct MirType *type = mirgen_type(ctx, entry->type);
        params[0] = abi->SignExt ? mir_abi_type_sext(type) : mir_abi_type_uext(type);
        return 1;
    }

    case Indirect:
        if (abi->IndirectByVal) {
            params[0] = mir_abi_type_byval(mirgen_type(ctx, entry->type));
        } else {
            params[0] = mir_abi_type(mir_type_ptr());
        }

        return 1;

    case Ignore:
        return 0;
    }
}

static struct MirFunctionType *mirgen_function_type(struct MirGenModule *ctx, struct FunctionInfo *info, bool variadic)
{
    size_t count = info->result.info.kind == Indirect;
    for (size_t i = 0; i < info->num_required; i++) {
        count += argument_num_params(&info->args[i]);
    }

    size_t index = 0;
    struct MirAbiType *params = arena_bump(&ctx->arena, count * sizeof(struct MirAbiType));

    if (info->result.info.kind == Indirect) {
        params[index++] = mir_abi_type_sret(mirgen_type(ctx, info->result.type));
    }

    for (size_t i = 0; i < info->num_required; i++) {
        index += argument_types(ctx, &info->args[i], params + index);
    }

    struct MirAbiType result = mirgen_result_type(ctx, &info->result);
    return mir_type_function(ctx->module, result, params, count, variadic);
}

struct MirType *mirgen_type(struct MirGenModule *ctx, struct HirType *type)
{
    if (hir_type_is_bool(type))
        return mir_type_i1();

    if (hir_type_is_integer(type))
        return mirgen_integer_type(ctx, type->size);

    if (hir_type_is_vector(type)) {
        auto vector = container_of(type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem))
            return &mir_type_vector(ctx->module, mir_type_i1(), vector->count)->type;
    }

    if (hir_type_is_function(type)) {
        auto derived = container_of(type, struct HirFunctionType, type);
        struct FunctionInfo *info =
            abi_function_info(ctx, derived->result, derived->params, derived->count, derived->count);
        return &mirgen_function_type(ctx, info, derived->variadic)->type;
    }

    if (hir_type_is_pointer(type)) {
        auto derived = container_of(type, struct HirPointerType, type);
        if (hir_type_is_function(derived->pointee))
            return mirgen_type(ctx, derived->pointee);
    }

    return mirgen_memory_type(ctx, type);
}

static struct HirValue *unsugar_operand(struct MirGenBuilder *ctx, struct HirInst *inst)
{
    switch (inst->kind) {
    case HIR_INST_BITCAST:
    case HIR_INST_BOOL_TO_INT:
    case HIR_INST_INTEGRAL: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        if (hir_type_is_pointer(derived->type))
            return derived->value;

        struct MirType *src = mirgen_type(ctx->module, derived->value->type);
        struct MirType *dst = mirgen_type(ctx->module, derived->type);
        return mir_type_equal(src, dst) ? derived->value : nullptr;
    }

    case HIR_INST_GET_MEMBER: {
        auto derived = container_of(inst, struct HirGetMemberInst, inst);
        auto record = container_of(hir_type_pointee(derived->addr->type), struct HirRecordType, type);
        return record->IsUnion ? derived->addr : nullptr;
    }

    default:
        return nullptr;
    }
}

static struct HirValue *zext_operand(struct MirGenBuilder *ctx, struct HirValue *value)
{
    struct HirInst *inst = hir_value_inst(value);
    if (!inst)
        return nullptr;

    struct HirValue *operand = unsugar_operand(ctx, inst);
    if (operand)
        return zext_operand(ctx, operand);

    if (inst->kind != HIR_INST_BOOL_TO_INT && inst->kind != HIR_INST_INTEGRAL)
        return nullptr;

    auto derived = container_of(inst, struct HirCastInst, inst);
    return derived->value->type->size == 1 ? derived->value : nullptr;
}

static bool eval_constant_integer(struct HirValue *value, s64 *result)
{
    if (value->kind != HIR_VALUE_INTEGER)
        return false;

    *result = mpi_to_u64(container_of(value, struct HirIntegerValue, value)->number);
    return true;
}

static struct HirValue *eval_constant_offset(struct MirGenBuilder *ctx, struct HirInst *inst, s64 *offset)
{
    struct HirValue *operand = unsugar_operand(ctx, inst);
    if (operand)
        return operand;

    s64 index;
    switch (inst->kind) {
    case HIR_INST_GET_ELEMENT: {
        auto derived = container_of(inst, struct HirGetElementInst, inst);
        if (!eval_constant_integer(derived->index, &index))
            return nullptr;

        auto array = container_of(hir_type_pointee(derived->addr->type), struct HirArrayType, type);
        *offset += index * hir_type_sizeof(array->elem);
        return derived->addr;
    }

    case HIR_INST_GET_MEMBER: {
        auto derived = container_of(inst, struct HirGetMemberInst, inst);
        auto record = container_of(hir_type_pointee(derived->addr->type), struct HirRecordType, type);
        struct HirFieldInfo *field = hir_type_field_at(record, derived->index);

        bool is_bitfield = field->IsBitField && field->size != 0;
        *offset += (is_bitfield ? hir_bitfield_storage(record, field).offset : field->offset) / 8;
        return derived->addr;
    }

    case HIR_INST_PTR_STRIDE: {
        auto derived = container_of(inst, struct HirGetElementInst, inst);
        if (!eval_constant_integer(derived->index, &index))
            return nullptr;

        *offset += index * hir_type_sizeof(hir_type_pointee(derived->addr->type));
        return derived->addr;
    }

    default:
        return nullptr;
    }
}

static struct HirGlobal *eval_constant_global(struct MirGenBuilder *ctx, struct HirInst *inst, s64 *offset)
{
    *offset = 0;

    while (inst) {
        struct HirValue *addr = eval_constant_offset(ctx, inst, offset);
        if (!addr)
            return nullptr;

        if (addr->kind == HIR_VALUE_GLOBAL) {
            auto base = container_of(addr, struct HirGlobalValue, value);
            *offset += base->offset;
            return base->global;
        }

        inst = hir_value_inst(addr);
    }

    return nullptr;
}

static struct HirStoreInst *call_dst_store(struct HirCallInst *call)
{
    auto next = list_next_entry(&call->inst, node);
    if (next->kind != HIR_INST_STORE || call->num_reads != 1)
        return nullptr;

    auto store = container_of(next, struct HirStoreInst, inst);
    if (hir_value_inst(store->src) != &call->inst || !hir_type_is_aggregate(store->src->type))
        return nullptr;

    return store;
}

struct MirGenSkip {
    size_t num_skips;
    const void *key;
    struct hlist_node node;
};

static struct MirGenSkip *mirgen_skip_lookup(struct MirGenBuilder *ctx, const void *key)
{
    struct MirGenSkip *it;
    hash_for_each_possible (ctx->skips, it, node, (uintptr_t)key) {
        if (it->key == key)
            return it;
    }

    return nullptr;
}

static void mirgen_skip(struct MirGenBuilder *ctx, const void *key)
{
    struct MirGenSkip *found = mirgen_skip_lookup(ctx, key);
    if (found) {
        found->num_skips++;
        return;
    }

    struct MirGenSkip *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->num_skips = 1;
    hash_add(ctx->skips, &new->node, (uintptr_t)key);
}

static void mirgen_skip_zext(struct MirGenBuilder *ctx, struct HirValue *value)
{
    if (zext_operand(ctx, value))
        mirgen_skip(ctx, hir_value_inst(value));
}

static void mirgen_skip_result(struct MirGenBuilder *ctx, struct HirValue *addr)
{
    if (addr->kind == HIR_VALUE_RESULT && ctx->abi->result.info.kind == Ignore)
        mirgen_skip(ctx, addr);
}

static size_t mirgen_num_skips(struct MirGenBuilder *ctx, const void *key)
{
    struct MirGenSkip *found = mirgen_skip_lookup(ctx, key);
    return found ? found->num_skips : 0;
}

static bool mirgen_is_skipped(struct MirGenBuilder *ctx, struct HirInst *inst)
{
    size_t num_skips = mirgen_num_skips(ctx, inst);
    return num_skips != 0 && num_skips >= inst->num_reads;
}

static void mirgen_skip_operands(struct MirGenBuilder *ctx, struct HirInst *inst)
{
    switch (inst->kind) {
    case HIR_INST_BITCAST:
    case HIR_INST_BOOL_TO_INT:
    case HIR_INST_INTEGRAL: {
        struct HirValue *operand = unsugar_operand(ctx, inst);
        if (operand && mirgen_is_skipped(ctx, inst)) {
            mirgen_skip(ctx, hir_value_inst(operand));
        }
        break;
    }

    case HIR_INST_CALL: {
        auto derived = container_of(inst, struct HirCallInst, inst);
        for (size_t i = 0; i < derived->count; i++) {
            struct HirValue *value = derived->args[i].value;
            if (hir_type_is_aggregate(value->type)) {
                mirgen_skip(ctx, hir_value_inst(value));
            }
        }

        struct HirStoreInst *store = call_dst_store(derived);
        if (store) {
            mirgen_skip(ctx, &store->inst);
            mirgen_skip_result(ctx, store->dst);
        }
        break;
    }

    case HIR_INST_INT_COMPLEX_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        if (derived->value->kind != HIR_VALUE_COMPLEX)
            break;

        auto complex = container_of(derived->value, struct HirComplexValue, value);
        mirgen_skip_zext(ctx, complex->real);
        mirgen_skip_zext(ctx, complex->imag);
        break;
    }

    case HIR_INST_INT_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        mirgen_skip_zext(ctx, derived->value);
        break;
    }

    case HIR_INST_LOAD: {
        auto derived = container_of(inst, struct HirLoadInst, inst);
        if (mirgen_is_skipped(ctx, inst)) {
            mirgen_skip_result(ctx, derived->addr);
        }
        break;
    }

    case HIR_INST_RETURN: {
        auto derived = container_of(inst, struct HirReturnInst, inst);
        if (hir_type_is_aggregate(ctx->abi->result.type)) {
            mirgen_skip(ctx, hir_value_inst(derived->value));
        }
        break;
    }

    default:
        break;
    }
}

static struct MirValue *mirgen_zero(struct MirGenModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_PTR:
    case MIR_TYPE_FUNCTION:
        return mir_emit_integer(ctx->module, type, u64_to_mpi(0));

    case MIR_TYPE_F16:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f16));

    case MIR_TYPE_F32:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f32));

    case MIR_TYPE_F64:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f64));

    case MIR_TYPE_F80:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f80));

    case MIR_TYPE_F128:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f128));

    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        return mir_emit_integer(ctx->module, type, mpi_umin_new(derived->size));
    }

    case MIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct MirArrayType, type);
        struct MirValue *elem = mirgen_zero(ctx, derived->elem);
        struct MirValue **elems = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++) {
            elems[i] = elem;
        }

        return mir_emit_array(ctx->module, derived, elems);
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);
        struct MirValue **fields = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++) {
            fields[i] = mirgen_zero(ctx, derived->fields[i]);
        }

        return mir_emit_struct(ctx->module, derived, fields);
    }

    case MIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct MirVectorType, type);
        struct MirValue *elem = mirgen_zero(ctx, derived->elem);
        struct MirValue **elems = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++) {
            elems[i] = elem;
        }

        return mir_emit_vector(ctx->module, derived, elems);
    }
    }
}

static struct MirValue *mirgen_constant(struct MirGenModule *ctx, struct HirValue *value);

static struct mpi mir_integer_constant(struct MirValue *value)
{
    assert(value->kind == MIR_VALUE_INTEGER);
    return container_of(value, struct MirIntegerValue, value)->number;
}

static struct MirValue *mirgen_storage_constant(struct MirGenModule *ctx, struct HirType *type, struct HirValue *value)
{
    if (value->kind == HIR_VALUE_POISON)
        return mir_emit_poison(ctx->module, mirgen_memory_type(ctx, type));

    if (value->kind == HIR_VALUE_UNDEF)
        return mir_emit_undef(ctx->module, mirgen_memory_type(ctx, type));

    struct MirValue *constant = mirgen_constant(ctx, value);
    if (hir_type_is_bool(type))
        return mir_emit_integer(ctx->module, mir_type_i8(), mir_integer_constant(constant));

    if (integer_has_padding(type)) {
        u64 size = integer_memory_size(type);
        struct mpi number = mir_integer_constant(constant);

        if (hir_type_signed(type)) {
            number = mpi_sextend(number, size);
        } else {
            number = mpi_uextend(number, size);
        }

        return mir_emit_integer(ctx->module, mirgen_memory_type(ctx, type), number);
    }

    return constant;
}

static struct MirValue *mirgen_array_constant(struct MirGenModule *ctx, struct HirArrayValue *value)
{
    auto type = container_of(value->type, struct HirArrayType, type);

    size_t count = value->count;
    size_t num_elems = type->count;

    struct MirValue **values = arena_bump(&ctx->arena, count * sizeof(struct MirValue *));
    for (size_t i = 0; i < count; i++) {
        values[i] = mirgen_storage_constant(ctx, type->elem, value->elems[i]);
    }

    size_t num_nonzero = count;
    while (num_nonzero > 0 && mir_value_is_zero(values[num_nonzero - 1])) {
        num_nonzero--;
    }

    if (num_nonzero == 0)
        return mirgen_zero(ctx, mirgen_type(ctx, value->type));

    struct MirType *common = values[0]->type;
    for (size_t i = 1; i < count; i++) {
        if (!mir_type_equal(common, values[i]->type)) {
            common = nullptr;
            break;
        }
    }

    u64 num_trailing = num_elems - num_nonzero;
    if (num_trailing >= 8) {
        if (common && num_nonzero >= 8) {
            struct MirArrayType *leading = mir_type_array(ctx->module, common, num_nonzero);
            struct MirArrayType *trailing = mir_type_array(ctx->module, common, num_trailing);

            struct MirType *types[2] = {
                &leading->type,
                &trailing->type,
            };

            struct MirValue *fields[2] = {
                mir_emit_array(ctx->module, leading, values),
                mirgen_zero(ctx, &trailing->type),
            };

            struct MirStructType *struct_ty = mir_type_struct(ctx->module, types, 2, true);
            return mir_emit_struct(ctx->module, struct_ty, fields);
        }

        size_t num_fields = num_nonzero + 1;
        struct MirType **types = arena_bump(&ctx->arena, num_fields * sizeof(struct MirType *));
        struct MirValue **fields = arena_bump(&ctx->arena, num_fields * sizeof(struct MirValue *));

        for (size_t i = 0; i < num_nonzero; i++) {
            types[i] = values[i]->type;
            fields[i] = values[i];
        }

        struct MirType *elem = common ?: mirgen_memory_type(ctx, type->elem);
        struct MirArrayType *trailing = mir_type_array(ctx->module, elem, num_trailing);
        types[num_fields - 1] = &trailing->type;
        fields[num_fields - 1] = mirgen_zero(ctx, &trailing->type);

        struct MirStructType *struct_ty = mir_type_struct(ctx->module, types, num_fields, true);
        return mir_emit_struct(ctx->module, struct_ty, fields);
    }

    struct MirValue **new = values;
    if (count < num_elems) {
        struct MirValue *filler = mirgen_zero(ctx, mirgen_memory_type(ctx, type->elem));
        if (common && !mir_type_equal(common, filler->type)) {
            common = nullptr;
        }

        new = arena_bump(&ctx->arena, num_elems * sizeof(struct MirValue *));
        for (size_t i = 0; i < num_elems; i++) {
            new[i] = i < count ? values[i] : filler;
        }
    }

    if (common) {
        struct MirArrayType *array_ty = mir_type_array(ctx->module, common, num_elems);
        return mir_emit_array(ctx->module, array_ty, new);
    }

    struct MirType **types = arena_bump(&ctx->arena, num_elems * sizeof(struct MirType *));
    for (size_t i = 0; i < num_elems; i++) {
        types[i] = new[i]->type;
    }

    struct MirStructType *struct_ty = mir_type_struct(ctx->module, types, num_elems, true);
    return mir_emit_struct(ctx->module, struct_ty, new);
}

static void struct_constant_add_padding(struct MirGenModule *ctx, struct MirType *types[], struct MirValue *values[],
                                        size_t *index, u64 size)
{
    if (size == 0)
        return;

    struct MirType *type = mirgen_padding_type(ctx, size);
    types[*index] = type;
    values[(*index)++] = mirgen_zero(ctx, type);
}

static struct MirValue *mirgen_union_constant(struct MirGenModule *ctx, struct HirUnionValue *value)
{
    struct HirValue *member = value->member;
    struct MirValue *fields[2] = {mirgen_storage_constant(ctx, member->type, member)};

    u64 record_size = hir_type_sizeof(value->type);
    u64 field_size = mir_type_sizeof(fields[0]->type);

    size_t num_fields = 1;
    struct MirType *types[2] = {fields[0]->type};
    struct_constant_add_padding(ctx, types, fields, &num_fields, max(record_size, field_size) - field_size);

    struct MirStructType *struct_ty = mir_type_struct(ctx->module, types, num_fields, false);
    return mir_emit_struct(ctx->module, struct_ty, fields);
}

static struct MirValue *mirgen_struct_constant(struct MirGenModule *ctx, struct HirStructValue *value)
{
    auto record = container_of(value->type, struct HirRecordType, type);

    struct MirGenRecord *layout = mirgen_record_type(ctx, record);
    struct MirStructType *struct_ty = layout->type;

    size_t num_fields = struct_ty->count;
    struct MirValue **values = arena_bump(&ctx->arena, num_fields * sizeof(struct MirValue *));

    for (size_t i = 0; i < num_fields; i++) {
        values[i] = mirgen_zero(ctx, struct_ty->fields[i]);
    }

    size_t hir_index = 0;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record->fields, node) {
        size_t mir_index = layout->indexes[hir_index];
        struct HirValue *field = value->fields[hir_index++];

        if (!it->IsBitField) {
            values[mir_index] = mirgen_storage_constant(ctx, it->type, field);
            continue;
        }

        if (field->kind == HIR_VALUE_POISON || field->kind == HIR_VALUE_UNDEF)
            continue;

        struct BitFieldStorage storage = hir_bitfield_storage(record, it);
        auto storage_type = container_of(struct_ty->fields[mir_index], struct MirIntegerType, type);

        struct mpi number = mir_integer_constant(mirgen_constant(ctx, field));
        number = mpi_uextend(mpi_ireduce(number, it->size), storage_type->size);
        number = mpi_ishl_imm_u(number, it->offset - storage.offset);
        number = mpi_bor(mir_integer_constant(values[mir_index]), number);
        values[mir_index] = mir_emit_integer(ctx->module, &storage_type->type, number);
    }

    size_t mir_index = 0;
    size_t capacity = num_fields * 2 + 1;

    struct MirType **constant_types = arena_bump(&ctx->arena, capacity * sizeof(struct MirType *));
    struct MirValue **constant_values = arena_bump(&ctx->arena, capacity * sizeof(struct MirValue *));

    u64 offset = 0;
    for (size_t i = 0; i < num_fields; i++) {
        struct MirType *field_type = struct_ty->fields[i];

        u64 field_offset = offset;
        if (!struct_ty->packed) {
            field_offset = ALIGN(offset, mir_type_alignof(field_type));
        }

        struct_constant_add_padding(ctx, constant_types, constant_values, &mir_index, field_offset - offset);
        constant_types[mir_index] = values[i]->type;
        constant_values[mir_index++] = values[i];
        offset = field_offset + mir_type_sizeof(field_type);
    }

    struct_constant_add_padding(ctx, constant_types, constant_values, &mir_index,
                                mir_type_sizeof(&struct_ty->type) - offset);

    struct_ty = mir_type_struct(ctx->module, constant_types, mir_index, struct_ty->packed);
    return mir_emit_struct(ctx->module, struct_ty, constant_values);
}

static struct MirValue *mirgen_constant(struct MirGenModule *ctx, struct HirValue *value)
{
    switch (value->kind) {
    case HIR_VALUE_POISON:
        return mir_emit_poison(ctx->module, mirgen_type(ctx, value->type));

    case HIR_VALUE_UNDEF:
        return mir_emit_undef(ctx->module, mirgen_type(ctx, value->type));

    case HIR_VALUE_ZERO:
        return mirgen_zero(ctx, mirgen_type(ctx, value->type));

    case HIR_VALUE_FLOAT: {
        auto derived = container_of(value, struct HirFloatValue, value);
        return mir_emit_float(ctx->module, mirgen_type(ctx, value->type), derived->number);
    }

    case HIR_VALUE_INTEGER: {
        auto derived = container_of(value, struct HirIntegerValue, value);
        return mir_emit_integer(ctx->module, mirgen_type(ctx, value->type), derived->number);
    }

    case HIR_VALUE_COMPLEX: {
        auto derived = container_of(value, struct HirComplexValue, value);
        auto type = container_of(mirgen_type(ctx, value->type), struct MirStructType, type);

        struct MirValue *fields[] = {
            mirgen_constant(ctx, derived->real),
            mirgen_constant(ctx, derived->imag),
        };

        return mir_emit_struct(ctx->module, type, fields);
    }

    case HIR_VALUE_ARRAY: {
        auto derived = container_of(value, struct HirArrayValue, value);
        return mirgen_array_constant(ctx, derived);
    }

    case HIR_VALUE_STRUCT: {
        auto derived = container_of(value, struct HirStructValue, value);
        return mirgen_struct_constant(ctx, derived);
    }

    case HIR_VALUE_UNION: {
        auto derived = container_of(value, struct HirUnionValue, value);
        return mirgen_union_constant(ctx, derived);
    }

    case HIR_VALUE_VECTOR: {
        auto derived = container_of(value, struct HirVectorValue, value);
        auto type = container_of(mirgen_type(ctx, value->type), struct MirVectorType, type);

        struct MirValue **elems = arena_bump(&ctx->arena, type->count * sizeof(struct MirValue *));
        for (u32 i = 0; i < type->count; i++) {
            elems[i] = mirgen_constant(ctx, derived->elems[i]);
        }

        return mir_emit_vector(ctx->module, type, elems);
    }

    case HIR_VALUE_GLOBAL: {
        auto derived = container_of(value, struct HirGlobalValue, value);
        return mir_emit_global(ctx->module, mirgen_get(ctx, derived->global), derived->offset);
    }

    case HIR_VALUE_FUNCTION: {
        auto derived = container_of(value, struct HirFunctionValue, value);
        return mir_emit_function(ctx->module, mirgen_get(ctx, derived->function));
    }

    case HIR_VALUE_RESULT:
    case HIR_VALUE_INST:
        unreachable();
    }
}

struct MirGenValue *mirgen_value_new(struct MirGenBuilder *ctx, struct MirValue *value)
{
    struct MirGenValue *new = arena_bump(&ctx->arena, sizeof *new);
    new->real = value;
    new->imag = nullptr;
    return new;
}

static struct MirGenValue *mirgen_complex_new(struct MirGenBuilder *ctx, struct MirValue *real, struct MirValue *imag)
{
    struct MirGenValue *new = mirgen_value_new(ctx, real);
    new->imag = imag;
    return new;
}

static struct MirGenValue *mirgen_value(struct MirGenBuilder *ctx, struct HirValue *value)
{
    switch (value->kind) {
    case HIR_VALUE_POISON:
        if (hir_type_is_complex(value->type)) {
            auto complex = container_of(value->type, struct HirComplexType, type);
            struct MirValue *poison = mir_emit_poison(ctx->module->module, mirgen_type(ctx->module, complex->elem));
            return mirgen_complex_new(ctx, poison, poison);
        }
        break;

    case HIR_VALUE_UNDEF:
        if (hir_type_is_complex(value->type)) {
            auto complex = container_of(value->type, struct HirComplexType, type);
            struct MirValue *undef = mir_emit_undef(ctx->module->module, mirgen_type(ctx->module, complex->elem));
            return mirgen_complex_new(ctx, undef, undef);
        }
        break;

    case HIR_VALUE_COMPLEX: {
        auto derived = container_of(value, struct HirComplexValue, value);
        struct MirGenValue *real = mirgen_value(ctx, derived->real);
        struct MirGenValue *imag = mirgen_value(ctx, derived->imag);
        return mirgen_complex_new(ctx, real->real, imag->real);
    }

    case HIR_VALUE_RESULT:
        return mirgen_value_new(ctx, ctx->ret_place);

    case HIR_VALUE_INST: {
        auto derived = container_of(value, struct HirInstValue, value);
        return mirgen_result(ctx, derived->inst, derived->index);
    }

    default:
        break;
    }

    return mirgen_value_new(ctx, mirgen_constant(ctx->module, value));
}

struct MirValue *mirgen_scalar(struct MirGenBuilder *ctx, struct HirValue *value)
{
    return mirgen_value(ctx, value)->real;
}

static struct MirValue *mirgen_record(struct MirGenBuilder *ctx, struct HirValue *value)
{
    struct MirGenValue *parts = mirgen_value(ctx, value);
    if (!parts->imag)
        return parts->real;

    struct MirValue *record = mir_emit_poison(ctx->module->module, mirgen_type(ctx->module, value->type));
    record = mir_emit_insert_member(&ctx->builder, record, parts->real, 0);
    return mir_emit_insert_member(&ctx->builder, record, parts->imag, 1);
}

struct MirValue *mirgen_alloca(struct MirGenBuilder *ctx, struct HirType *type)
{
    return mir_emit_alloca(&ctx->builder, mirgen_memory_type(ctx->module, type), type->alignment);
}

void mirgen_memcpy(struct MirGenBuilder *ctx, struct MirValue *dst, u64 dst_alignment, struct MirValue *src,
                   u64 src_alignment, u64 size)
{
    struct MirValue *len = mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(size));
    mir_emit_memcpy(&ctx->builder, dst, dst_alignment, src, src_alignment, len);
}

struct MirValue *mirgen_member_ptr(struct MirGenBuilder *ctx, struct MirType *type, struct MirValue *addr, size_t index)
{
    struct MirValue *indices[] = {
        mir_emit_integer(ctx->module->module, mir_type_i32(), u64_to_mpi(0)),
        mir_emit_integer(ctx->module->module, mir_type_i32(), u64_to_mpi(index)),
    };

    return mir_emit_getelementptr(&ctx->builder, type, addr, indices, 2);
}

static struct MirValue *mirgen_addr_offset(struct MirGenBuilder *ctx, struct MirValue *addr, u64 offset)
{
    if (offset == 0)
        return addr;

    struct MirValue *index = mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(offset));
    return mir_emit_ptradd(&ctx->builder, addr, index);
}

static struct MirValue *bool_vector_from_memory(struct MirGenBuilder *ctx, struct MirValue *value,
                                                struct HirVectorType *type)
{
    u32 size = max(type->count, u32(8));
    struct MirType *padded = &mir_type_vector(ctx->module->module, mir_type_i1(), size)->type;
    value = mir_emit_bitcast(&ctx->builder, value, padded);

    if (size == type->count)
        return value;

    s32 mask[] = {0, 1, 2, 3, 4, 5, 6, 7};
    struct MirValue *poison = mir_emit_poison(ctx->module->module, padded);
    return mir_emit_shuffle_vector(&ctx->builder, value, poison, mask, type->count);
}

static struct MirValue *bool_vector_to_memory(struct MirGenBuilder *ctx, struct MirValue *value,
                                              struct HirVectorType *type)
{
    u32 size = max(type->count, u32(8));
    if (size != type->count) {
        s32 mask[] = {0, 1, 2, 3, 4, 5, 6, 7};
        for (u32 i = type->count; i < size; i++) {
            mask[i] = -1;
        }

        struct MirValue *poison = mir_emit_poison(ctx->module->module, mirgen_type(ctx->module, &type->type));
        value = mir_emit_shuffle_vector(&ctx->builder, value, poison, mask, size);
    }

    return mir_emit_bitcast(&ctx->builder, value, mirgen_memory_type(ctx->module, &type->type));
}

static struct MirValue *integer_from_memory(struct MirGenBuilder *ctx, struct MirValue *value, struct HirType *type)
{
    if (type->size == 1)
        return mir_emit_icmp_ne_imm(&ctx->builder, value, u64_to_mpi(0));

    return mir_emit_ireduce(&ctx->builder, value, mirgen_type(ctx->module, type));
}

static struct MirGenValue *mirgen_load_ordered(struct MirGenBuilder *ctx, struct HirType *type, struct MirValue *addr,
                                               enum MirAtomicOrdering ordering)
{
    if (hir_type_is_complex(type)) {
        struct MirType *record = mirgen_type(ctx->module, type);
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;

        struct MirValue *real_ptr = mirgen_member_ptr(ctx, record, addr, 0);
        struct MirGenValue *real = mirgen_load_ordered(ctx, elem, real_ptr, ordering);

        struct MirValue *imag_ptr = mirgen_member_ptr(ctx, record, addr, 1);
        struct MirGenValue *imag = mirgen_load_ordered(ctx, elem, imag_ptr, ordering);

        return mirgen_complex_new(ctx, real->real, imag->real);
    }

    struct MirType *mir_type;
    if (hir_type_is_pointer(type)) {
        mir_type = mirgen_type(ctx->module, type);
    } else {
        mir_type = mirgen_memory_type(ctx->module, type);
    }

    struct MirValue *value = mir_emit_load(&ctx->builder, mir_type, addr, type->alignment);

    if (ordering != MIR_ATOMIC_NONE)
        mir_set_ordering(mir_emit_inst(value), ordering);

    if (hir_type_is_bool(type) || integer_has_padding(type)) {
        value = integer_from_memory(ctx, value, type);
    }

    if (hir_type_is_vector(type)) {
        auto vector = container_of(type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem)) {
            value = bool_vector_from_memory(ctx, value, vector);
        }
    }

    return mirgen_value_new(ctx, value);
}

struct MirGenValue *mirgen_load(struct MirGenBuilder *ctx, struct HirType *type, struct MirValue *addr)
{
    return mirgen_load_ordered(ctx, type, addr, MIR_ATOMIC_NONE);
}

static struct MirInst *mirgen_store_value(struct MirGenBuilder *ctx, struct HirType *type, struct MirValue *addr,
                                          struct MirValue *value)
{
    if (hir_type_is_bool(type)) {
        value = mir_emit_uextend(&ctx->builder, value, mir_type_i8());
    }

    if (integer_has_padding(type)) {
        struct MirType *memory = mirgen_memory_type(ctx->module, type);
        if (hir_type_signed(type)) {
            value = mir_emit_sextend(&ctx->builder, value, memory);
        } else {
            value = mir_emit_uextend(&ctx->builder, value, memory);
        }
    }

    if (hir_type_is_vector(type)) {
        auto vector = container_of(type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem)) {
            value = bool_vector_to_memory(ctx, value, vector);
        }
    }

    return mir_emit_store(&ctx->builder, addr, value, type->alignment);
}

struct MirInst *mirgen_store(struct MirGenBuilder *ctx, struct HirType *type, struct MirValue *addr,
                             struct MirGenValue *value)
{
    if (!value->imag)
        return mirgen_store_value(ctx, type, addr, value->real);

    struct MirType *record = mirgen_type(ctx->module, type);
    struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
    struct MirValue *real_ptr = mirgen_member_ptr(ctx, record, addr, 0);
    struct MirValue *imag_ptr = mirgen_member_ptr(ctx, record, addr, 1);

    mirgen_store_value(ctx, elem, real_ptr, value->real);
    return mirgen_store_value(ctx, elem, imag_ptr, value->imag);
}

static bool hir_type_is_vec3(struct HirType *type)
{
    if (!hir_type_is_vector(type))
        return false;

    auto vector = container_of(type, struct HirVectorType, type);
    return vector->count == 3 && !hir_type_is_bool(vector->elem);
}

static struct MirGenValue *mirgen_load_scalar(struct MirGenBuilder *ctx, struct HirType *type, struct MirValue *addr)
{
    if (!hir_type_is_vec3(type))
        return mirgen_load(ctx, type, addr);

    struct MirType *lane = mirgen_type(ctx->module, hir_type_scalar(type));
    struct MirType *memory = &mir_type_vector(ctx->module->module, lane, 4)->type;

    struct MirValue *value = mir_emit_load(&ctx->builder, memory, addr, type->alignment);
    struct MirValue *poison = mir_emit_poison(ctx->module->module, memory);
    value = mir_emit_shuffle_vector(&ctx->builder, value, poison, (s32[]){0, 1, 2}, 3);

    return mirgen_value_new(ctx, value);
}

static struct MirInst *mirgen_store_scalar(struct MirGenBuilder *ctx, struct HirType *type, struct MirValue *addr,
                                           struct MirGenValue *value)
{
    if (!hir_type_is_vec3(type))
        return mirgen_store(ctx, type, addr, value);

    struct MirValue *undef = mir_emit_undef(ctx->module->module, value->real->type);
    struct MirValue *padded = mir_emit_shuffle_vector(&ctx->builder, value->real, undef, (s32[]){0, 1, 2, 3}, 4);
    return mir_emit_store(&ctx->builder, addr, padded, type->alignment);
}

static struct MirValue *mirgen_add(struct MirGenBuilder *ctx, struct HirType *lane, struct MirValue *lhs,
                                   struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fadd(&ctx->builder, lhs, rhs);

    return mir_emit_iadd(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_sub(struct MirGenBuilder *ctx, struct HirType *lane, struct MirValue *lhs,
                                   struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fsub(&ctx->builder, lhs, rhs);

    return mir_emit_isub(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_div(struct MirGenBuilder *ctx, struct HirType *lane, struct MirValue *lhs,
                                   struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fdiv(&ctx->builder, lhs, rhs);

    if (hir_type_signed(lane))
        return mir_emit_sdiv(&ctx->builder, lhs, rhs);

    return mir_emit_udiv(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_minus(struct MirGenBuilder *ctx, struct HirType *lane, struct MirValue *value)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fneg(&ctx->builder, value);

    return mir_emit_ineg(&ctx->builder, value);
}

static struct MirValue *mirgen_eq(struct MirGenBuilder *ctx, struct HirType *lane, struct MirValue *lhs,
                                  struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fcmp_oeq(&ctx->builder, lhs, rhs);

    return mir_emit_icmp_eq(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_ne(struct MirGenBuilder *ctx, struct HirType *lane, struct MirValue *lhs,
                                  struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fcmp_une(&ctx->builder, lhs, rhs);

    return mir_emit_icmp_ne(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_int_to_bool(struct MirGenBuilder *ctx, struct HirValue *value)
{
    // note: Clang uses the original i1 of an extended i1 instead of comparing the extended value with zero.
    struct HirValue *bit = zext_operand(ctx, value);
    if (bit)
        return mirgen_scalar(ctx, bit);

    return mir_emit_icmp_ne_imm(&ctx->builder, mirgen_scalar(ctx, value), u64_to_mpi(0));
}

static struct MirValue *mirgen_integral(struct MirGenBuilder *ctx, struct MirValue *value, struct HirType *from,
                                        struct HirType *to)
{
    struct HirType *src = hir_type_scalar(from);
    struct HirType *dst = hir_type_scalar(to);

    if (src->size == dst->size)
        return value;

    struct MirType *type = mirgen_type(ctx->module, to);
    if (src->size > dst->size)
        return mir_emit_ireduce(&ctx->builder, value, type);

    if (hir_type_signed(src))
        return mir_emit_sextend(&ctx->builder, value, type);

    return mir_emit_uextend(&ctx->builder, value, type);
}

static struct MirValue *mirgen_floating(struct MirGenBuilder *ctx, struct MirValue *value, struct HirType *from,
                                        struct HirType *to)
{
    struct HirType *src = hir_type_scalar(from);
    struct HirType *dst = hir_type_scalar(to);

    if (src->size == dst->size)
        return value;

    struct MirType *type = mirgen_type(ctx->module, to);
    if (src->size > dst->size)
        return mir_emit_fdemote(&ctx->builder, value, type);

    return mir_emit_fpromote(&ctx->builder, value, type);
}

static struct MirValue *mirgen_int_to_float(struct MirGenBuilder *ctx, struct MirValue *value, struct HirType *from,
                                            struct HirType *to)
{
    struct MirType *type = mirgen_type(ctx->module, to);
    struct HirType *src = hir_type_scalar(from);

    if (hir_type_signed(src))
        return mir_emit_fcvt_from_sint(&ctx->builder, value, type);

    return mir_emit_fcvt_from_uint(&ctx->builder, value, type);
}

static struct MirValue *mirgen_float_to_int(struct MirGenBuilder *ctx, struct MirValue *value, struct HirType *to)
{
    struct MirType *type = mirgen_type(ctx->module, to);
    struct HirType *dst = hir_type_scalar(to);

    if (hir_type_signed(dst))
        return mir_emit_fcvt_to_sint(&ctx->builder, value, type);

    return mir_emit_fcvt_to_uint(&ctx->builder, value, type);
}

static struct MirValue *mirgen_int_to_ptr(struct MirGenBuilder *ctx, struct MirValue *value, struct HirType *from,
                                          struct HirType *to)
{
    struct HirType *intptr = hir_type_signed(from) ? hir_type_i64() : hir_type_u64();
    struct MirValue *addr = mir_emit_inttoptr(&ctx->builder, mirgen_integral(ctx, value, from, intptr));
    return mir_emit_bitcast(&ctx->builder, addr, mirgen_type(ctx->module, to));
}

static struct MirValue *coerce_integer(struct MirGenBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    u64 src_size = mir_type_bitsof(value->type);
    u64 dst_size = mir_type_bitsof(type);

    if (src_size > dst_size)
        return mir_emit_ireduce(&ctx->builder, value, type);

    if (src_size < dst_size)
        return mir_emit_uextend(&ctx->builder, value, type);

    return value;
}

static struct MirValue *coerce_int_or_ptr(struct MirGenBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (mir_type_is_integer(value->type) && mir_type_is_integer(type))
        return coerce_integer(ctx, value, type);

    if (mir_type_is_integer(value->type))
        return mir_emit_inttoptr(&ctx->builder, coerce_integer(ctx, value, mir_type_i64()));

    if (mir_type_is_integer(type)) {
        value = mir_emit_ptrtoint(&ctx->builder, value, mir_type_i64());
        return coerce_integer(ctx, value, type);
    }

    return value;
}

static struct MirValue *coerce_struct_addr(struct MirGenBuilder *ctx, struct MirValue *addr, struct HirType **type,
                                           u64 size)
{
    if (!hir_type_is_record(*type))
        return addr;

    auto record_ty = container_of(*type, struct HirRecordType, type);
    if (list_empty(&record_ty->fields))
        return addr;

    auto field = record_ty->IsUnion ? union_largest_field(record_ty)
                                    : list_first_entry(&record_ty->fields, struct HirFieldInfo, node);

    u64 field_size = DIV_ROUND_UP(field->type->size, 8);
    u64 record_size = DIV_ROUND_UP(record_ty->size, 8);

    if (field_size < size && field_size < record_size)
        return addr;

    addr = mirgen_member_ptr(ctx, mirgen_type(ctx->module, *type), addr, 0);
    *type = field->type;
    return coerce_struct_addr(ctx, addr, type, size);
}

static bool mir_type_is_int_or_ptr(struct MirType *type)
{
    return mir_type_is_integer(type) || mir_type_is_pointer(type);
}

static struct MirValue *coercion_alloca(struct MirGenBuilder *ctx, struct MirType *coercion)
{
    return mir_emit_alloca(&ctx->builder, coercion, mir_type_alignof(coercion));
}

static struct MirValue *mirgen_coerced_load(struct MirGenBuilder *ctx, struct MirValue *addr, struct MirType *storage,
                                            struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;
    struct MirType *coercion = abi->coercion;

    if (abi->offset != 0) {
        addr = mirgen_addr_offset(ctx, addr, abi->offset);
        return mir_emit_load(&ctx->builder, coercion, addr, type->alignment);
    }

    u64 src_size = hir_type_sizeof(type);
    u64 dst_size = mir_type_sizeof(coercion);

    if (hir_type_is_vector(type)) {
        src_size = mir_type_sizeof(storage);
    }

    if (hir_type_is_record(type)) {
        addr = coerce_struct_addr(ctx, addr, &type, dst_size);
        storage = mirgen_memory_type(ctx->module, type);
    }

    if (mir_type_is_int_or_ptr(storage) && mir_type_is_int_or_ptr(coercion)) {
        struct MirValue *value = mir_emit_load(&ctx->builder, storage, addr, type->alignment);
        return coerce_int_or_ptr(ctx, value, coercion);
    }

    u64 alignment = type->alignment;
    if (src_size < dst_size) {
        struct MirValue *tmp = coercion_alloca(ctx, coercion);
        mirgen_memcpy(ctx, tmp, mir_type_alignof(coercion), addr, alignment, src_size);

        addr = tmp;
        alignment = mir_type_alignof(coercion);
    }

    return mir_emit_load(&ctx->builder, coercion, addr, alignment);
}

static void mirgen_coerced_store(struct MirGenBuilder *ctx, struct MirValue *dst, struct MirValue *value,
                                 struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;
    struct MirType *coercion = abi->coercion;

    u64 dst_size = hir_type_sizeof(type) - abi->offset;
    u64 src_size = mir_type_sizeof(coercion);

    if (abi->offset == 0) {
        dst = coerce_struct_addr(ctx, dst, &type, src_size);
    }

    if (src_size > dst_size && !mir_type_is_integer(coercion)) {
        struct MirValue *tmp = coercion_alloca(ctx, coercion);
        mir_emit_store(&ctx->builder, tmp, value, mir_type_alignof(coercion));
        mirgen_memcpy(ctx, dst, type->alignment, tmp, mir_type_alignof(coercion), dst_size);
        return;
    }

    if (src_size > dst_size) {
        value = coerce_integer(ctx, value, mirgen_integer_type(ctx->module, dst_size * 8));
    }

    dst = mirgen_addr_offset(ctx, dst, abi->offset);
    mir_emit_store(&ctx->builder, dst, value, type->alignment);
}

static struct MirValue *function_param_expand(struct MirGenBuilder *ctx, struct MirParamValue *param,
                                              struct MirStructType *expansion, struct HirType *type)
{
    struct MirValue *dst = mirgen_alloca(ctx, type);
    u64 dst_size = hir_type_sizeof(type);
    u64 src_size = mir_type_sizeof(&expansion->type);

    bool use_temporary = src_size > dst_size;
    struct MirValue *record = use_temporary ? coercion_alloca(ctx, &expansion->type) : dst;

    for (size_t i = 0; i < expansion->count; i++) {
        struct MirValue *field = mirgen_member_ptr(ctx, &expansion->type, record, i);
        mir_emit_store(&ctx->builder, field, &param->value, mir_type_alignof(expansion->fields[i]));
        param = list_next_entry(param, node);
    }

    if (use_temporary)
        mirgen_memcpy(ctx, dst, type->alignment, record, mir_type_alignof(&expansion->type), dst_size);

    return dst;
}

static struct MirGenValue *function_param_coerce(struct MirGenBuilder *ctx, struct MirParamValue *param,
                                                 struct ArgEntry *entry)
{
    struct HirType *type = entry->type;
    if (entry->info.kind == Indirect)
        return mirgen_load_scalar(ctx, type, &param->value);

    struct MirValue *dst;
    struct MirStructType *expansion = argument_expansion(entry);

    if (expansion) {
        dst = function_param_expand(ctx, param, expansion, type);
    } else {
        dst = mirgen_alloca(ctx, type);
        mirgen_coerced_store(ctx, dst, &param->value, entry);
    }

    return hir_type_is_scalar(type) ? mirgen_load_scalar(ctx, type, dst) : mirgen_value_new(ctx, dst);
}

static struct MirValue *function_param_store(struct MirGenBuilder *ctx, struct MirParamValue *param,
                                             struct ArgEntry *entry)
{
    struct HirType *type = entry->type;
    switch (entry->info.kind) {
    case Direct:
    case Extend: {
        struct MirValue *dst = mirgen_alloca(ctx, type);
        mirgen_store_scalar(ctx, type, dst, mirgen_value_new(ctx, &param->value));
        return dst;
    }

    case Indirect:
        if (!entry->info.IndirectByVal) {
            struct MirType *pointer = mir_type_ptr();
            struct MirValue *dst = coercion_alloca(ctx, pointer);
            mir_emit_store(&ctx->builder, dst, &param->value, mir_type_alignof(pointer));
        }

        return &param->value;

    case Ignore:
        return mirgen_alloca(ctx, type);
    }
}

static bool function_param_in_prolog(struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    return abi->coercion != nullptr || (abi->kind == Indirect && hir_type_is_vector(entry->type));
}

static void function_prolog(struct MirGenBuilder *ctx, struct MirGenValue *result[])
{
    struct FunctionInfo *info = ctx->abi;

    auto it = list_first_entry_or_null(&ctx->builder.function->params, struct MirParamValue, node);
    if (it && info->result.info.kind == Indirect) {
        it = list_next_entry(it, node);
    }

    for (size_t i = 0; i < info->num_args; i++) {
        struct ArgEntry *entry = &info->args[i];
        if (function_param_in_prolog(entry)) {
            result[i] = function_param_coerce(ctx, it, entry);
        }

        size_t count = argument_num_params(entry);
        while (count--) {
            it = list_next_entry(it, node);
        }
    }
}

static void function_params_decl(struct MirGenBuilder *ctx, struct MirGenValue *result[])
{
    struct FunctionInfo *info = ctx->abi;

    auto it = list_first_entry_or_null(&ctx->builder.function->params, struct MirParamValue, node);
    if (it && info->result.info.kind == Indirect) {
        it = list_next_entry(it, node);
    }

    for (size_t i = 0; i < info->num_args; i++) {
        struct ArgEntry *entry = &info->args[i];
        if (!function_param_in_prolog(entry)) {
            result[i] = mirgen_value_new(ctx, function_param_store(ctx, it, entry));
        } else if (hir_type_is_scalar(entry->type)) {
            struct MirValue *dst = mirgen_alloca(ctx, entry->type);
            mirgen_store_scalar(ctx, entry->type, dst, result[i]);
            result[i] = mirgen_value_new(ctx, dst);
        }

        size_t count = argument_num_params(entry);
        while (count--) {
            it = list_next_entry(it, node);
        }
    }
}

static void mirgen_emit_params(struct MirGenBuilder *ctx, struct HirInst *inst)
{
    size_t count = ctx->abi->num_args;
    struct MirGenValue **params = arena_bump(&ctx->arena, count * sizeof(struct MirGenValue *));
    function_prolog(ctx, params);
    function_params_decl(ctx, params);

    for (size_t i = 0; i < count; i++) {
        mirgen_result_put(ctx, inst, i, params[i]);
    }
}

static struct HirInst *function_exit_inst(struct MirGenBuilder *ctx, struct HirBlock *block)
{
    auto inst = list_last_entry(&block->insts, struct HirInst, node);
    list_for_each_entry_continue_reverse (inst, &block->insts, node) {
        if (inst->kind == HIR_INST_ALLOCA)
            continue;

        if (inst->kind == HIR_INST_PARAMS && ctx->abi->num_args == 0)
            continue;

        s64 offset;
        if (unsugar_operand(ctx, inst) || eval_constant_global(ctx, inst, &offset))
            continue;

        return inst;
    }

    return nullptr;
}

static struct HirValue *function_exit_value(struct MirGenBuilder *ctx, struct HirBlock *block)
{
    struct ArgEntry *entry = &ctx->abi->result;
    if (!hir_type_is_scalar(entry->type) || entry->info.coercion)
        return nullptr;

    if (entry->info.kind != Direct && entry->info.kind != Extend)
        return nullptr;

    auto exit = list_last_entry(&block->insts, struct HirInst, node);
    if (exit->kind == HIR_INST_RETURN)
        return container_of(exit, struct HirReturnInst, inst)->value;

    struct HirInst *last = function_exit_inst(ctx, block);
    if (!last || last->kind != HIR_INST_STORE)
        return nullptr;

    auto store = container_of(last, struct HirStoreInst, inst);
    if (store->dst->kind != HIR_VALUE_RESULT)
        return nullptr;

    mirgen_skip(ctx, last);
    mirgen_skip(ctx, store->dst);
    return store->src;
}

static bool function_exits_init(struct MirGenBuilder *ctx, struct HirFunction *function)
{
    size_t count = 0;
    struct HirBlock *exit = nullptr;
    struct HirBlock *epilog = nullptr;

    struct HirBlock *it;
    list_for_each_entry (it, &function->blocks, node) {
        auto last = list_last_entry(&it->insts, struct HirInst, node);
        if (last->kind != HIR_INST_RETURN && last->kind != HIR_INST_RETURN_IMPLICIT)
            continue;

        exit = it;
        count++;

        if (last->kind == HIR_INST_RETURN_IMPLICIT && !function_exit_inst(ctx, it)) {
            epilog = it;
        }
    }

    ctx->epilog = nullptr;
    ctx->ret_value = nullptr;

    if (count > 1) {
        ctx->epilog = epilog ? mirgen_block(ctx, epilog) : mir_block_new(&ctx->builder);
    } else if (count == 1) {
        ctx->ret_value = function_exit_value(ctx, exit);
    }

    return count != 0 && !ctx->ret_value;
}

static struct MirValue *function_result_init(struct MirGenBuilder *ctx, struct HirFunction *function, bool has_epilog)
{
    struct ArgEntry *entry = &ctx->abi->result;
    struct HirType *type = entry->type;

    if (entry->info.kind == Indirect) {
        auto param = list_first_entry(&ctx->builder.function->params, struct MirParamValue, node);
        return &param->value;
    }

    if (hir_type_is_void(type))
        return nullptr;

    struct HirResultValue *result = function->result;
    bool used = result->num_reads > mirgen_num_skips(ctx, &result->value);
    bool returned = has_epilog && entry->info.kind != Ignore;

    if (!used && !returned)
        return nullptr;

    if (hir_type_is_bool_or_integer(type))
        return mir_emit_alloca(&ctx->builder, mirgen_type(ctx->module, type), type->alignment);

    return mirgen_alloca(ctx, type);
}

static bool function_result_unpadded(struct MirGenBuilder *ctx, struct HirValue *addr)
{
    return addr->kind == HIR_VALUE_RESULT && hir_type_is_bool_or_integer(ctx->abi->result.type);
}

static void function_epilog(struct MirGenBuilder *ctx)
{
    struct ArgEntry *entry = &ctx->abi->result;
    struct HirType *type = entry->type;

    switch (entry->info.kind) {
    case Direct:
    case Extend: {
        struct MirType *storage = mirgen_type(ctx->module, type);

        struct MirValue *value;
        if (entry->info.coercion) {
            value = mirgen_coerced_load(ctx, ctx->ret_place, storage, entry);
        } else {
            value = mir_emit_load(&ctx->builder, storage, ctx->ret_place, type->alignment);
        }

        mir_emit_return(&ctx->builder, value);
        return;
    }

    case Indirect:
        if (hir_type_is_complex(type) || hir_type_is_vector(type)) {
            struct MirGenValue *value = mirgen_load_scalar(ctx, type, ctx->ret_place);
            mirgen_store_scalar(ctx, type, ctx->ret_place, value);
        }

        mir_emit_return(&ctx->builder, nullptr);
        return;

    case Ignore:
        mir_emit_return(&ctx->builder, nullptr);
        return;
    }
}

static void mirgen_emit_return_implicit(struct MirGenBuilder *ctx)
{
    if (ctx->ret_value) {
        mir_emit_return(&ctx->builder, mirgen_scalar(ctx, ctx->ret_value));
    } else if (ctx->epilog && ctx->epilog != ctx->builder.current) {
        mir_emit_br(&ctx->builder, ctx->epilog);
    } else {
        function_epilog(ctx);
    }
}

static void mirgen_emit_return(struct MirGenBuilder *ctx, struct HirReturnInst *inst)
{
    struct HirType *type = ctx->abi->result.type;
    if (ctx->ret_place && !ctx->ret_value && !hir_type_is_aggregate(type)) {
        if (hir_type_is_complex(type) || ctx->abi->result.info.kind == Indirect) {
            mirgen_store_scalar(ctx, type, ctx->ret_place, mirgen_value(ctx, inst->value));
        } else {
            mir_emit_store(&ctx->builder, ctx->ret_place, mirgen_scalar(ctx, inst->value), type->alignment);
        }
    }

    mirgen_emit_return_implicit(ctx);
}

static void function_end(struct MirGenBuilder *ctx)
{
    if (ctx->epilog && list_empty(&ctx->epilog->node)) {
        mir_builder_append(&ctx->builder, ctx->epilog);
        function_epilog(ctx);
    }

    mir_builder_dispose(&ctx->builder);
}

static struct MirValue *mirgen_global_ptr(struct MirGenBuilder *ctx, struct HirGlobal *global, s64 offset)
{
    struct MirValue *base = mir_emit_global(ctx->module->module, mirgen_get(ctx->module, global), 0);
    return mirgen_addr_offset(ctx, base, offset);
}

static struct MirGenValue *mirgen_emit_get_element(struct MirGenBuilder *ctx, struct HirGetElementInst *inst)
{
    // note: Clang folds the address of a member or an element of a global into the global plus a byte offset.
    s64 offset;
    struct HirGlobal *global = eval_constant_global(ctx, &inst->inst, &offset);

    if (global)
        return mirgen_value_new(ctx, mirgen_global_ptr(ctx, global, offset));

    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirType *type = mirgen_type(ctx->module, hir_type_pointee(inst->addr->type));

    struct MirValue *indices[] = {
        mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(0)),
        mirgen_scalar(ctx, inst->index),
    };

    return mirgen_value_new(ctx, mir_emit_getelementptr(&ctx->builder, type, addr, indices, 2));
}

struct MirValue *mirgen_get_member(struct MirGenBuilder *ctx, struct HirRecordType *record, struct MirValue *addr,
                                   size_t index)
{
    if (record->IsUnion)
        return addr;

    struct HirFieldInfo *field = hir_type_field_at(record, index);
    struct MirGenRecord *layout = mirgen_record_type(ctx->module, record);
    size_t mir_index = layout->indexes[index];

    if (field->IsBitField && field->size != 0 && mir_index == 0)
        return addr;

    return mirgen_member_ptr(ctx, &layout->type->type, addr, mir_index);
}

static struct MirGenValue *mirgen_emit_get_member(struct MirGenBuilder *ctx, struct HirGetMemberInst *inst)
{
    s64 offset;
    struct HirGlobal *global = eval_constant_global(ctx, &inst->inst, &offset);

    if (global)
        return mirgen_value_new(ctx, mirgen_global_ptr(ctx, global, offset));

    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    auto record = container_of(hir_type_pointee(inst->addr->type), struct HirRecordType, type);
    return mirgen_value_new(ctx, mirgen_get_member(ctx, record, addr, inst->index));
}

static struct MirGenValue *mirgen_emit_ptr_stride(struct MirGenBuilder *ctx, struct HirGetElementInst *inst)
{
    s64 offset;
    struct HirGlobal *global = eval_constant_global(ctx, &inst->inst, &offset);

    if (global)
        return mirgen_value_new(ctx, mirgen_global_ptr(ctx, global, offset));

    struct MirType *type = mirgen_type(ctx->module, hir_type_pointee(inst->addr->type));
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *index = mirgen_scalar(ctx, inst->index);
    return mirgen_value_new(ctx, mir_emit_getelementptr(&ctx->builder, type, addr, &index, 1));
}

static void call_store_record(struct MirGenBuilder *ctx, struct MirValue *addr, struct MirValue *value)
{
    auto record = container_of(value->type, struct MirStructType, type);
    for (size_t i = 0; i < record->count; i++) {
        struct MirValue *field = mirgen_member_ptr(ctx, &record->type, addr, i);
        struct MirValue *member = mir_emit_extract_member(&ctx->builder, value, i);
        mir_emit_store(&ctx->builder, field, member, mir_type_alignof(member->type));
    }
}

static void call_store_result(struct MirGenBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                              struct ArgEntry *entry)
{
    struct HirType *type = entry->type;
    struct MirType *coercion = value->type;

    u64 size = hir_type_sizeof(type);
    if (mir_type_sizeof(coercion) > size) {
        struct MirValue *tmp = coercion_alloca(ctx, coercion);
        mir_emit_store(&ctx->builder, tmp, value, mir_type_alignof(coercion));
        mirgen_memcpy(ctx, addr, type->alignment, tmp, mir_type_alignof(coercion), size);
        return;
    }

    if (mir_type_is_struct(coercion)) {
        call_store_record(ctx, addr, value);
        return;
    }

    if (hir_type_is_record(type) && mir_type_is_vector(coercion)) {
        auto record_ty = container_of(type, struct HirRecordType, type);

        auto field = list_first_entry_or_null(&record_ty->fields, struct HirFieldInfo, node);
        if (field && hir_type_sizeof(field->type) == size) {
            struct MirValue *member = mirgen_get_member(ctx, record_ty, addr, 0);
            mir_emit_store(&ctx->builder, member, value, field->type->alignment);
            return;
        }
    }

    addr = mirgen_addr_offset(ctx, addr, entry->info.offset);
    mir_emit_store(&ctx->builder, addr, value, type->alignment);
}

static size_t call_argument_expand(struct MirGenBuilder *ctx, struct MirValue *result[], struct MirValue *addr,
                                   struct MirStructType *expansion, struct HirType *type)
{
    u64 size = hir_type_sizeof(type);
    if (mir_type_sizeof(&expansion->type) > size) {
        struct MirValue *tmp = coercion_alloca(ctx, &expansion->type);
        mirgen_memcpy(ctx, tmp, mir_type_alignof(&expansion->type), addr, type->alignment, size);
        addr = tmp;
    }

    for (size_t i = 0; i < expansion->count; i++) {
        struct MirType *member = expansion->fields[i];
        struct MirValue *field = mirgen_member_ptr(ctx, &expansion->type, addr, i);
        result[i] = mir_emit_load(&ctx->builder, member, field, mir_type_alignof(member));
    }

    return expansion->count;
}

static size_t call_argument(struct MirGenBuilder *ctx, struct MirValue *result[], struct MirGenValue *value, bool hasLV,
                            struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;
    struct MirValue *addr = value->real;

    switch (abi->kind) {
    case Direct: {
        if (hir_type_is_complex(type) || (hir_type_is_scalar(type) && abi->coercion)) {
            addr = mirgen_alloca(ctx, type);
            mirgen_store_scalar(ctx, type, addr, value);
        }

        struct MirStructType *expansion = argument_expansion(entry);
        if (expansion)
            return call_argument_expand(ctx, result, addr, expansion, type);

        if (abi->coercion) {
            result[0] = mirgen_coerced_load(ctx, addr, mirgen_memory_type(ctx->module, type), entry);
        } else {
            result[0] = hir_type_is_aggregate(type) ? mirgen_load(ctx, type, addr)->real : value->real;
        }

        return 1;
    }

    case Extend:
        result[0] = value->real;
        return 1;

    case Indirect: {
        if (hir_type_is_aggregate(type) && (!hasLV || abi->IndirectByVal)) {
            result[0] = addr;
            return 1;
        }

        struct MirValue *dst = mirgen_alloca(ctx, type);
        if (hir_type_is_aggregate(type)) {
            mirgen_memcpy(ctx, dst, type->alignment, addr, type->alignment, hir_type_sizeof(type));
        } else {
            mirgen_store_scalar(ctx, type, dst, value);
        }

        result[0] = dst;
        return 1;
    }

    case Ignore:
        return 0;
    }
}

static struct MirGenValue *mirgen_call(struct MirGenBuilder *ctx, struct FunctionInfo *info, bool variadic,
                                       struct MirValue *callee, struct MirGenValue *args[], const bool hasLV[],
                                       struct MirValue *dst)
{
    struct MirFunctionType *mir_type = mirgen_function_type(ctx->module, info, variadic);
    callee = mir_emit_bitcast(&ctx->builder, callee, &mir_type->type);

    size_t num_varargs = 0;
    for (size_t i = info->num_required; i < info->num_args; i++) {
        num_varargs += argument_num_params(&info->args[i]);
    }

    struct ArgInfo *abi = &info->result.info;
    struct HirType *type = info->result.type;

    size_t num_params = mir_type->count + num_varargs;
    struct MirValue **params = arena_bump(&ctx->arena, num_params * sizeof(struct MirValue *));

    size_t index = 0;
    if (abi->kind == Indirect) {
        if (!dst) {
            dst = mirgen_alloca(ctx, type);
        }

        params[index++] = dst;
    }

    for (size_t i = 0; i < info->num_args; i++) {
        index += call_argument(ctx, &params[index], args[i], hasLV[i], &info->args[i]);
    }

    size_t varargs_index = 0;
    struct MirAbiType *varargs = arena_bump(&ctx->arena, num_varargs * sizeof(struct MirAbiType));

    for (size_t i = info->num_required; i < info->num_args; i++) {
        varargs_index += argument_types(ctx->module, &info->args[i], varargs + varargs_index);
    }

    struct MirValue *result = mir_emit_call(&ctx->builder, callee, params, num_params, varargs);
    if (hir_type_is_void(type))
        return nullptr;

    if (hir_type_is_aggregate(type)) {
        if (!dst || abi->kind == Ignore) {
            dst = mirgen_alloca(ctx, type);
        }

        if (abi->kind == Direct) {
            call_store_result(ctx, dst, result, &info->result);
        }

        return mirgen_value_new(ctx, dst);
    }

    if (abi->kind == Indirect)
        return mirgen_load_scalar(ctx, type, dst);

    if (hir_type_is_complex(type) && mir_type_is_struct(result->type)) {
        struct MirValue *real = mir_emit_extract_member(&ctx->builder, result, 0);
        struct MirValue *imag = mir_emit_extract_member(&ctx->builder, result, 1);
        return mirgen_complex_new(ctx, real, imag);
    }

    if (hir_type_is_complex(type) || abi->coercion) {
        struct MirValue *addr = mirgen_alloca(ctx, type);
        call_store_result(ctx, addr, result, &info->result);
        return mirgen_load_scalar(ctx, type, addr);
    }

    return mirgen_value_new(ctx, result);
}

static struct MirGenValue *mirgen_emit_call(struct MirGenBuilder *ctx, struct HirCallInst *inst)
{
    struct HirType *pointee = hir_type_pointee(inst->callee->type);
    auto type = container_of(pointee, struct HirFunctionType, type);

    size_t count = inst->count;
    bool *hasLV = arena_bump(&ctx->arena, count * sizeof(bool));
    struct HirType **types = arena_bump(&ctx->arena, count * sizeof(struct HirType *));
    struct MirGenValue **args = arena_bump(&ctx->arena, count * sizeof(struct MirGenValue *));

    for (size_t i = 0; i < count; i++) {
        struct HirValue *value = inst->args[i].value;
        hasLV[i] = inst->args[i].hasLV;
        types[i] = i < type->count ? type->params[i] : value->type;

        if (hir_type_is_aggregate(value->type)) {
            // note: Clang passes a struct argument by the address it is read from, without loading the struct.
            auto inst = hir_value_inst(value);
            value = container_of(inst, struct HirLoadInst, inst)->addr;
        }

        args[i] = mirgen_value(ctx, value);
    }

    struct MirValue *callee = mirgen_scalar(ctx, inst->callee);
    struct FunctionInfo *info = abi_function_info(ctx->module, type->result, types, count, type->count);

    // note: Clang writes the struct result of a call directly to the destination it is stored to.
    struct HirStoreInst *store = call_dst_store(inst);
    struct MirValue *dst = store ? mirgen_scalar(ctx, store->dst) : nullptr;
    struct MirGenValue *value = mirgen_call(ctx, info, type->variadic, callee, args, hasLV, dst);

    if (!hir_type_is_aggregate(type->result))
        return value;

    if (store || inst->num_reads == 0)
        return nullptr;

    return mirgen_load(ctx, type->result, value->real);
}

static void mirgen_emit_atomic_clear(struct MirGenBuilder *ctx, struct HirAtomicFlagInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;

    struct MirValue *zero = mir_emit_integer(ctx->module->module, mir_type_i8(), u64_to_mpi(0));
    struct MirInst *store = mir_emit_store(&ctx->builder, addr, zero, alignment);
    mir_set_ordering(store, mirgen_ordering(inst->ordering));
}

static struct MirGenValue *mirgen_emit_atomic_test_and_set(struct MirGenBuilder *ctx, struct HirAtomicFlagInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    struct MirValue *one = mir_emit_integer(ctx->module->module, mir_type_i8(), u64_to_mpi(1));
    struct MirValue *old = mir_emit_atomic_xchg(&ctx->builder, addr, one, alignment, ordering);
    return mirgen_value_new(ctx, mir_emit_icmp_ne_imm(&ctx->builder, old, u64_to_mpi(0)));
}

static struct MirGenValue *mirgen_emit_atomic_cmpxchg(struct MirGenBuilder *ctx, struct HirCmpXchgInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *expected = mirgen_scalar(ctx, inst->expected);
    struct MirValue *desired = mirgen_scalar(ctx, inst->desired);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
    enum MirAtomicOrdering failure = mirgen_ordering(inst->failure_ordering);

    struct MirValue *success;
    struct MirValue *old =
        mir_emit_cmpxchg(&ctx->builder, addr, expected, desired, alignment, ordering, failure, &success);

    mirgen_result_put(ctx, &inst->inst, 1, mirgen_value_new(ctx, success));
    return mirgen_value_new(ctx, old);
}

static struct MirGenValue *mirgen_emit_atomic_cmpxchg_weak(struct MirGenBuilder *ctx, struct HirCmpXchgInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *expected = mirgen_scalar(ctx, inst->expected);
    struct MirValue *desired = mirgen_scalar(ctx, inst->desired);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
    enum MirAtomicOrdering failure = mirgen_ordering(inst->failure_ordering);

    struct MirValue *success;
    struct MirValue *old =
        mir_emit_cmpxchg_weak(&ctx->builder, addr, expected, desired, alignment, ordering, failure, &success);

    mirgen_result_put(ctx, &inst->inst, 1, mirgen_value_new(ctx, success));
    return mirgen_value_new(ctx, old);
}

static struct MirValue *mirgen_atomic_add(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    if (hir_type_is_floating(inst->value->type))
        return mir_emit_atomic_fadd(&ctx->builder, addr, value, alignment, ordering);

    return mir_emit_atomic_add(&ctx->builder, addr, value, alignment, ordering);
}

static struct MirValue *mirgen_atomic_sub(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    if (hir_type_is_floating(inst->value->type))
        return mir_emit_atomic_fsub(&ctx->builder, addr, value, alignment, ordering);

    return mir_emit_atomic_sub(&ctx->builder, addr, value, alignment, ordering);
}

static struct MirValue *mirgen_atomic_and(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    return mir_emit_atomic_and(&ctx->builder, addr, value, alignment, mirgen_ordering(inst->ordering));
}

static struct MirValue *mirgen_atomic_xor(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    return mir_emit_atomic_xor(&ctx->builder, addr, value, alignment, mirgen_ordering(inst->ordering));
}

static struct MirValue *mirgen_atomic_or(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    return mir_emit_atomic_or(&ctx->builder, addr, value, alignment, mirgen_ordering(inst->ordering));
}

static struct MirValue *mirgen_atomic_nand(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    return mir_emit_atomic_nand(&ctx->builder, addr, value, alignment, mirgen_ordering(inst->ordering));
}

static struct MirValue *mirgen_atomic_max(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    if (hir_type_is_floating(inst->value->type))
        return mir_emit_atomic_fmax(&ctx->builder, addr, value, alignment, ordering);

    if (hir_type_signed(inst->value->type))
        return mir_emit_atomic_smax(&ctx->builder, addr, value, alignment, ordering);

    return mir_emit_atomic_umax(&ctx->builder, addr, value, alignment, ordering);
}

static struct MirValue *mirgen_atomic_min(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    if (hir_type_is_floating(inst->value->type))
        return mir_emit_atomic_fmin(&ctx->builder, addr, value, alignment, ordering);

    if (hir_type_signed(inst->value->type))
        return mir_emit_atomic_smin(&ctx->builder, addr, value, alignment, ordering);

    return mir_emit_atomic_umin(&ctx->builder, addr, value, alignment, ordering);
}

static struct MirGenValue *mirgen_emit_atomic_max_fetch(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct HirType *type = inst->value->type;
    struct MirValue *old = mirgen_atomic_max(ctx, inst);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    if (hir_type_is_floating(type))
        return mirgen_value_new(ctx, mir_emit_fmaxnum(&ctx->builder, old, value));

    struct MirValue *cond;
    if (hir_type_signed(type)) {
        cond = mir_emit_icmp_sgt(&ctx->builder, old, value);
    } else {
        cond = mir_emit_icmp_ugt(&ctx->builder, old, value);
    }

    return mirgen_value_new(ctx, mir_emit_select(&ctx->builder, cond, old, value));
}

static struct MirGenValue *mirgen_emit_atomic_min_fetch(struct MirGenBuilder *ctx, struct HirAtomicRMWInst *inst)
{
    struct HirType *type = inst->value->type;
    struct MirValue *old = mirgen_atomic_min(ctx, inst);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    if (hir_type_is_floating(type))
        return mirgen_value_new(ctx, mir_emit_fminnum(&ctx->builder, old, value));

    struct MirValue *cond;
    if (hir_type_signed(type)) {
        cond = mir_emit_icmp_slt(&ctx->builder, old, value);
    } else {
        cond = mir_emit_icmp_ult(&ctx->builder, old, value);
    }

    return mirgen_value_new(ctx, mir_emit_select(&ctx->builder, cond, old, value));
}

static struct MirFunction *runtime_function(struct MirGenBuilder *ctx, const char *name, struct FunctionInfo *info)
{
    struct MirFunction *it;
    list_for_each_entry (it, &ctx->module->module->functions, node) {
        if (!strcmp(it->symbol->name, name))
            return it;
    }

    struct MirFunctionType *type = mirgen_function_type(ctx->module, info, false);
    struct MirSymbol *symbol = mir_symbol_new(ctx->module->module, &type->type, MIR_LINKAGE_IMPORT, name, false);
    return mir_module_function(ctx->module->module, symbol, false);
}

static struct MirGenValue *complex_runtime_call(struct MirGenBuilder *ctx, const char *name,
                                                struct HirComplexType *type, struct MirGenValue *lhs,
                                                struct MirGenValue *rhs)
{
    struct HirType *params[] = {type->elem, type->elem, type->elem, type->elem};
    struct FunctionInfo *info = abi_function_info(ctx->module, &type->type, params, 4, 4);
    struct MirValue *callee = mir_emit_function(ctx->module->module, runtime_function(ctx, name, info));

    bool hasLV[] = {false, false, false, false};
    struct MirGenValue *args[] = {
        mirgen_value_new(ctx, lhs->real),
        mirgen_value_new(ctx, lhs->imag),
        mirgen_value_new(ctx, rhs->real),
        mirgen_value_new(ctx, rhs->imag),
    };

    return mirgen_call(ctx, info, false, callee, args, hasLV, nullptr);
}

static const char *complex_mul_name(struct HirType *elem)
{
    switch (elem->kind) {
    case HIR_TYPE_F16:
        return "__mulhc3";
    case HIR_TYPE_F32:
        return "__mulsc3";
    case HIR_TYPE_F64:
        return "__muldc3";
    case HIR_TYPE_F80:
        return "__mulxc3";
    case HIR_TYPE_F128:
        return "__multc3";
    default:
        unreachable();
    }
}

static struct MirGenValue *mirgen_complex_fmul(struct MirGenBuilder *ctx, struct HirComplexType *type,
                                               struct MirGenValue *lhs, struct MirGenValue *rhs)
{
    struct MirValue *ac = mir_emit_fmul(&ctx->builder, lhs->real, rhs->real);
    struct MirValue *bd = mir_emit_fmul(&ctx->builder, lhs->imag, rhs->imag);
    struct MirValue *ad = mir_emit_fmul(&ctx->builder, lhs->real, rhs->imag);
    struct MirValue *bc = mir_emit_fmul(&ctx->builder, lhs->imag, rhs->real);

    struct MirValue *real = mir_emit_fsub(&ctx->builder, ac, bd);
    struct MirValue *imag = mir_emit_fadd(&ctx->builder, ad, bc);

    struct MirBlock *bb_current = ctx->builder.current;
    struct MirBlock *bb_imag = mir_block_new(&ctx->builder);
    struct MirBlock *bb_libm = mir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = mir_block_new(&ctx->builder);

    struct MirValue *real_nan = mir_emit_fcmp_uno(&ctx->builder, real, real);
    mir_emit_brif(&ctx->builder, real_nan, bb_imag, bb_cont);

    mir_builder_append(&ctx->builder, bb_imag);
    struct MirValue *imag_nan = mir_emit_fcmp_uno(&ctx->builder, imag, imag);
    mir_emit_brif(&ctx->builder, imag_nan, bb_libm, bb_cont);

    mir_builder_append(&ctx->builder, bb_libm);
    struct MirGenValue *libm = complex_runtime_call(ctx, complex_mul_name(type->elem), type, lhs, rhs);
    mir_emit_br(&ctx->builder, bb_cont);

    mir_builder_append(&ctx->builder, bb_cont);
    struct MirValue *phi_real = mir_emit_phi(&ctx->builder, real->type);
    struct MirValue *phi_imag = mir_emit_phi(&ctx->builder, imag->type);

    mir_phi_add_incoming(&ctx->builder, phi_real, bb_current, real);
    mir_phi_add_incoming(&ctx->builder, phi_imag, bb_current, imag);
    mir_phi_add_incoming(&ctx->builder, phi_real, bb_imag, real);
    mir_phi_add_incoming(&ctx->builder, phi_imag, bb_imag, imag);
    mir_phi_add_incoming(&ctx->builder, phi_real, bb_libm, libm->real);
    mir_phi_add_incoming(&ctx->builder, phi_imag, bb_libm, libm->imag);

    return mirgen_complex_new(ctx, phi_real, phi_imag);
}

static struct MirGenValue *mirgen_complex_imul(struct MirGenBuilder *ctx, struct MirGenValue *lhs,
                                               struct MirGenValue *rhs)
{
    struct MirValue *ac = mir_emit_imul(&ctx->builder, lhs->real, rhs->real);
    struct MirValue *bd = mir_emit_imul(&ctx->builder, lhs->imag, rhs->imag);
    struct MirValue *real = mir_emit_isub(&ctx->builder, ac, bd);

    struct MirValue *bc = mir_emit_imul(&ctx->builder, lhs->imag, rhs->real);
    struct MirValue *ad = mir_emit_imul(&ctx->builder, lhs->real, rhs->imag);
    struct MirValue *imag = mir_emit_iadd(&ctx->builder, bc, ad);

    return mirgen_complex_new(ctx, real, imag);
}

static struct MirGenValue *mirgen_emit_mul(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    struct MirGenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirGenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        auto complex = container_of(type, struct HirComplexType, type);
        if (hir_type_is_floating(complex->elem))
            return mirgen_complex_fmul(ctx, complex, lhs, rhs);

        return mirgen_complex_imul(ctx, lhs, rhs);
    }

    if (hir_type_is_floating(hir_type_scalar(type)))
        return mirgen_value_new(ctx, mir_emit_fmul(&ctx->builder, lhs->real, rhs->real));

    return mirgen_value_new(ctx, mir_emit_imul(&ctx->builder, lhs->real, rhs->real));
}

static const char *complex_div_name(struct HirType *elem)
{
    switch (elem->kind) {
    case HIR_TYPE_F16:
        return "__divhc3";
    case HIR_TYPE_F32:
        return "__divsc3";
    case HIR_TYPE_F64:
        return "__divdc3";
    case HIR_TYPE_F80:
        return "__divxc3";
    case HIR_TYPE_F128:
        return "__divtc3";
    default:
        unreachable();
    }
}

static struct MirGenValue *mirgen_complex_idiv(struct MirGenBuilder *ctx, struct HirType *elem, struct MirGenValue *lhs,
                                               struct MirGenValue *rhs)
{
    struct MirValue *ac = mir_emit_imul(&ctx->builder, lhs->real, rhs->real);
    struct MirValue *bd = mir_emit_imul(&ctx->builder, lhs->imag, rhs->imag);
    struct MirValue *real = mir_emit_iadd(&ctx->builder, ac, bd);

    struct MirValue *cc = mir_emit_imul(&ctx->builder, rhs->real, rhs->real);
    struct MirValue *dd = mir_emit_imul(&ctx->builder, rhs->imag, rhs->imag);
    struct MirValue *denominator = mir_emit_iadd(&ctx->builder, cc, dd);

    struct MirValue *bc = mir_emit_imul(&ctx->builder, lhs->imag, rhs->real);
    struct MirValue *ad = mir_emit_imul(&ctx->builder, lhs->real, rhs->imag);
    struct MirValue *imag = mir_emit_isub(&ctx->builder, bc, ad);

    real = mirgen_div(ctx, elem, real, denominator);
    imag = mirgen_div(ctx, elem, imag, denominator);

    return mirgen_complex_new(ctx, real, imag);
}

static struct MirGenValue *mirgen_emit_div(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    struct MirGenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirGenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        auto complex = container_of(type, struct HirComplexType, type);
        if (hir_type_is_floating(complex->elem))
            return complex_runtime_call(ctx, complex_div_name(complex->elem), complex, lhs, rhs);

        return mirgen_complex_idiv(ctx, complex->elem, lhs, rhs);
    }

    struct HirType *lane = hir_type_scalar(type);
    return mirgen_value_new(ctx, mirgen_div(ctx, lane, lhs->real, rhs->real));
}

static struct MirGenValue *mirgen_emit_add(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    struct MirGenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirGenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_add(ctx, elem, lhs->real, rhs->real);
        struct MirValue *imag = mirgen_add(ctx, elem, lhs->imag, rhs->imag);
        return mirgen_complex_new(ctx, real, imag);
    }

    struct HirType *lane = hir_type_scalar(type);
    return mirgen_value_new(ctx, mirgen_add(ctx, lane, lhs->real, rhs->real));
}

static struct MirGenValue *mirgen_emit_sub(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    struct MirGenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirGenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_sub(ctx, elem, lhs->real, rhs->real);
        struct MirValue *imag = mirgen_sub(ctx, elem, lhs->imag, rhs->imag);
        return mirgen_complex_new(ctx, real, imag);
    }

    struct HirType *lane = hir_type_scalar(type);
    return mirgen_value_new(ctx, mirgen_sub(ctx, lane, lhs->real, rhs->real));
}

static struct MirGenValue *mirgen_emit_clrsb(struct MirGenBuilder *ctx, struct HirUnaryInst *inst)
{
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    struct MirValue *negative = mir_emit_icmp_slt_imm(&ctx->builder, value, u64_to_mpi(0));
    struct MirValue *inverted = mir_emit_bxor_imm(&ctx->builder, value, u64_to_mpi(-1));
    struct MirValue *magnitude = mir_emit_select(&ctx->builder, negative, inverted, value);
    struct MirValue *count = mir_emit_clz(&ctx->builder, magnitude, false);
    return mirgen_value_new(ctx, mir_emit_isub_imm(&ctx->builder, count, u64_to_mpi(1)));
}

static struct MirGenValue *mirgen_emit_ffs(struct MirGenBuilder *ctx, struct HirUnaryInst *inst)
{
    struct HirType *type = hir_type_i32();
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    if (mir_value_is_zero(value))
        return mirgen_value_new(ctx, mirgen_zero(ctx->module, mirgen_type(ctx->module, type)));

    struct MirValue *count = mir_emit_ctz(&ctx->builder, value, true);
    struct MirValue *index = mir_emit_iadd_imm(&ctx->builder, count, u64_to_mpi(1));

    struct MirValue *zero = mirgen_zero(ctx->module, value->type);
    struct MirValue *is_zero = mir_emit_icmp_eq(&ctx->builder, value, zero);
    struct MirValue *result = mir_emit_select(&ctx->builder, is_zero, zero, index);

    return mirgen_value_new(ctx, mirgen_integral(ctx, result, inst->value->type, type));
}

static struct MirGenValue *mirgen_emit_parity(struct MirGenBuilder *ctx, struct HirUnaryInst *inst)
{
    struct MirValue *popcount = mir_emit_popcnt(&ctx->builder, mirgen_scalar(ctx, inst->value));
    return mirgen_value_new(ctx, mir_emit_band_imm(&ctx->builder, popcount, u64_to_mpi(1)));
}

static struct MirGenValue *mirgen_emit_float_complex_to_bool(struct MirGenBuilder *ctx, struct HirUnaryInst *inst)
{
    struct HirType *elem = container_of(inst->value->type, struct HirComplexType, type)->elem;
    struct MirValue *zero = mirgen_zero(ctx->module, mirgen_type(ctx->module, elem));

    struct MirGenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mir_emit_fcmp_une(&ctx->builder, value->real, zero);
    struct MirValue *imag = mir_emit_fcmp_une(&ctx->builder, value->imag, zero);
    return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, real, imag));
}

static struct MirGenValue *mirgen_emit_int_complex_to_bool(struct MirGenBuilder *ctx, struct HirUnaryInst *inst)
{
    struct MirValue *real, *imag;
    if (inst->value->kind == HIR_VALUE_COMPLEX) {
        auto complex = container_of(inst->value, struct HirComplexValue, value);
        real = mirgen_int_to_bool(ctx, complex->real);
        imag = mirgen_int_to_bool(ctx, complex->imag);
    } else {
        struct MirGenValue *value = mirgen_value(ctx, inst->value);
        real = mir_emit_icmp_ne_imm(&ctx->builder, value->real, u64_to_mpi(0));
        imag = mir_emit_icmp_ne_imm(&ctx->builder, value->imag, u64_to_mpi(0));
    }

    return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, real, imag));
}

static struct MirGenValue *mirgen_emit_float_complex(struct MirGenBuilder *ctx, struct HirCastInst *inst)
{
    struct HirType *src = container_of(inst->value->type, struct HirComplexType, type)->elem;
    struct HirType *dst = container_of(inst->type, struct HirComplexType, type)->elem;

    struct MirGenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_floating(ctx, value->real, src, dst);
    struct MirValue *imag = mirgen_floating(ctx, value->imag, src, dst);
    return mirgen_complex_new(ctx, real, imag);
}

static struct MirGenValue *mirgen_emit_float_complex_to_int_complex(struct MirGenBuilder *ctx, struct HirCastInst *inst)
{
    struct HirType *dst = container_of(inst->type, struct HirComplexType, type)->elem;

    struct MirGenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_float_to_int(ctx, value->real, dst);
    struct MirValue *imag = mirgen_float_to_int(ctx, value->imag, dst);
    return mirgen_complex_new(ctx, real, imag);
}

static struct MirGenValue *mirgen_emit_int_complex(struct MirGenBuilder *ctx, struct HirCastInst *inst)
{
    struct HirType *src = container_of(inst->value->type, struct HirComplexType, type)->elem;
    struct HirType *dst = container_of(inst->type, struct HirComplexType, type)->elem;

    struct MirGenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_integral(ctx, value->real, src, dst);
    struct MirValue *imag = mirgen_integral(ctx, value->imag, src, dst);
    return mirgen_complex_new(ctx, real, imag);
}

static struct MirGenValue *mirgen_emit_int_complex_to_float_complex(struct MirGenBuilder *ctx, struct HirCastInst *inst)
{
    struct HirType *src = container_of(inst->value->type, struct HirComplexType, type)->elem;
    struct HirType *dst = container_of(inst->type, struct HirComplexType, type)->elem;

    struct MirGenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_int_to_float(ctx, value->real, src, dst);
    struct MirValue *imag = mirgen_int_to_float(ctx, value->imag, src, dst);
    return mirgen_complex_new(ctx, real, imag);
}

static struct MirGenValue *mirgen_emit_eq(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    struct MirGenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirGenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_eq(ctx, elem, lhs->real, rhs->real);
        struct MirValue *imag = mirgen_eq(ctx, elem, lhs->imag, rhs->imag);
        return mirgen_value_new(ctx, mir_emit_band(&ctx->builder, real, imag));
    }

    return mirgen_value_new(ctx, mirgen_eq(ctx, type, lhs->real, rhs->real));
}

static struct MirGenValue *mirgen_emit_ne(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    struct MirGenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirGenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_ne(ctx, elem, lhs->real, rhs->real);
        struct MirValue *imag = mirgen_ne(ctx, elem, lhs->imag, rhs->imag);
        return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, real, imag));
    }

    return mirgen_value_new(ctx, mirgen_ne(ctx, type, lhs->real, rhs->real));
}

static u32 struct_member_index(struct MirStructType *type, struct HirFieldInfo *field)
{
    u64 offset = 0;
    for (u32 index = 0; index < type->count; index++) {
        struct MirType *member = type->fields[index];
        if (!type->packed) {
            offset = ALIGN(offset, mir_type_alignof(member));
        }

        if (offset * 8 == field->offset)
            return index;

        offset += mir_type_sizeof(member);
    }

    unreachable();
}

static struct MirGenValue *mirgen_emit_extract_member(struct MirGenBuilder *ctx, struct HirExtractMemberInst *inst)
{
    struct MirValue *record = mirgen_scalar(ctx, inst->record);
    auto struct_ty = container_of(record->type, struct MirStructType, type);
    auto record_ty = container_of(inst->record->type, struct HirRecordType, type);

    struct HirFieldInfo *field = hir_type_field_at(record_ty, inst->index);
    u32 index = struct_member_index(struct_ty, field);

    struct MirValue *member = mir_emit_extract_member(&ctx->builder, record, index);
    if (hir_type_is_bool(field->type) && member->type != mir_type_i1()) {
        member = mir_emit_icmp_ne_imm(&ctx->builder, member, u64_to_mpi(0));
    }

    if (hir_type_is_complex(field->type)) {
        struct MirValue *real = mir_emit_extract_member(&ctx->builder, member, 0);
        struct MirValue *imag = mir_emit_extract_member(&ctx->builder, member, 1);
        return mirgen_complex_new(ctx, real, imag);
    }

    return mirgen_value_new(ctx, member);
}

static struct MirGenValue *mirgen_emit_get_bitfield(struct MirGenBuilder *ctx, struct HirGetBitfieldInst *inst)
{
    struct BitFieldInfo *field = inst->field;
    u64 size = field->storage->size;

    struct MirValue *value = mirgen_load(ctx, field->storage, mirgen_scalar(ctx, inst->addr))->real;
    if (hir_type_signed(field->type)) {
        u64 left = size - (field->size + field->offset);
        value = mir_emit_ishl_imm(&ctx->builder, value, u64_to_mpi(left));

        u64 right = size - field->size;
        value = mir_emit_sshr_imm(&ctx->builder, value, u64_to_mpi(right));
    } else {
        value = mir_emit_ushr_imm(&ctx->builder, value, u64_to_mpi(field->offset));
        if (field->size + field->offset < size) {
            struct mpi mask = mpi_uextend(mpi_umax_new(field->size), size);
            value = mir_emit_band_imm(&ctx->builder, value, mask);
        }
    }

    if (hir_type_is_bool(field->type))
        return mirgen_value_new(ctx, mir_emit_ireduce(&ctx->builder, value, mir_type_i1()));

    return mirgen_value_new(ctx, mirgen_integral(ctx, value, field->storage, field->type));
}

static struct MirGenValue *mirgen_emit_insert_member(struct MirGenBuilder *ctx, struct HirInsertMemberInst *inst)
{
    struct MirValue *record = mirgen_scalar(ctx, inst->record);
    auto struct_ty = container_of(record->type, struct MirStructType, type);
    auto record_ty = container_of(inst->record->type, struct HirRecordType, type);

    u32 index = struct_member_index(struct_ty, hir_type_field_at(record_ty, inst->index));
    struct MirValue *member = mirgen_record(ctx, inst->value);

    struct MirType *type = struct_ty->fields[index];
    if (hir_type_is_bool(inst->value->type) && type != mir_type_i1()) {
        member = mir_emit_uextend(&ctx->builder, member, type);
    }

    return mirgen_value_new(ctx, mir_emit_insert_member(&ctx->builder, record, member, index));
}

static struct MirGenValue *mirgen_emit_phi(struct MirGenBuilder *ctx, struct HirPhiInst *inst)
{
    if (hir_type_is_complex(inst->type)) {
        struct HirType *elem = container_of(inst->type, struct HirComplexType, type)->elem;
        struct MirValue *real = mir_emit_phi(&ctx->builder, mirgen_type(ctx->module, elem));
        struct MirValue *imag = mir_emit_phi(&ctx->builder, mirgen_type(ctx->module, elem));
        return mirgen_complex_new(ctx, real, imag);
    }

    struct MirType *type = mirgen_type(ctx->module, inst->type);
    return mirgen_value_new(ctx, mir_emit_phi(&ctx->builder, type));
}

static struct MirValue *rotate_amount(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    struct HirType *type = inst->lhs->type;
    struct MirValue *amount = mirgen_integral(ctx, mirgen_scalar(ctx, inst->rhs), inst->rhs->type, type);

    if (hir_type_signed(type))
        return mir_emit_srem_imm(&ctx->builder, amount, u64_to_mpi(type->size));

    return mir_emit_urem_imm(&ctx->builder, amount, u64_to_mpi(type->size));
}

static struct MirGenValue *mirgen_emit_select(struct MirGenBuilder *ctx, struct HirSelectInst *inst)
{
    struct MirValue *cond = mirgen_scalar(ctx, inst->cond);
    struct MirGenValue *then_value = mirgen_value(ctx, inst->then_value);
    struct MirGenValue *else_value = mirgen_value(ctx, inst->else_value);

    struct MirValue *real = mir_emit_select(&ctx->builder, cond, then_value->real, else_value->real);
    if (hir_type_is_complex(inst->then_value->type)) {
        struct MirValue *imag = mir_emit_select(&ctx->builder, cond, then_value->imag, else_value->imag);
        return mirgen_complex_new(ctx, real, imag);
    }

    return mirgen_value_new(ctx, real);
}

static struct MirGenValue *mirgen_emit_set_bitfield(struct MirGenBuilder *ctx, struct HirSetBitfieldInst *inst)
{
    struct BitFieldInfo *field = inst->field;
    struct HirType *storage = field->storage;

    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);

    if (inst->value->type->size < storage->size) {
        value = mir_emit_uextend(&ctx->builder, value, mirgen_type(ctx->module, storage));
    } else {
        value = mirgen_integral(ctx, value, inst->value->type, storage);
    }

    if (field->size == storage->size) {
        mirgen_store_value(ctx, storage, addr, value);
        return mirgen_value_new(ctx, mirgen_integral(ctx, value, storage, field->type));
    }

    struct MirValue *old = mirgen_load(ctx, storage, addr)->real;
    struct mpi mask = mpi_uextend(mpi_umax_new(field->size), storage->size);

    if (!hir_type_is_bool(field->type)) {
        value = mir_emit_band_imm(&ctx->builder, value, mask);
    }

    struct MirValue *result = value;
    value = mir_emit_ishl_imm(&ctx->builder, value, u64_to_mpi(field->offset));
    mask = mpi_ishl_imm_u(mask, field->offset);

    old = mir_emit_band_imm(&ctx->builder, old, mpi_bnot(mask));
    value = mir_emit_bor(&ctx->builder, old, value);
    mirgen_store_value(ctx, storage, addr, value);

    if (hir_type_is_bool(field->type)) {
        result = mirgen_integral(ctx, result, storage, hir_type_u8());
        return mirgen_value_new(ctx, mir_emit_icmp_ne_imm(&ctx->builder, result, u64_to_mpi(0)));
    }

    if (hir_type_signed(field->type)) {
        u64 high = storage->size - field->size;
        result = mir_emit_ishl_imm(&ctx->builder, result, u64_to_mpi(high));
        result = mir_emit_sshr_imm(&ctx->builder, result, u64_to_mpi(high));
    }

    return mirgen_value_new(ctx, mirgen_integral(ctx, result, storage, field->type));
}

static struct MirValue *shift_amount(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    u64 size = inst->lhs->type->size;
    struct MirType *type = mirgen_type(ctx->module, inst->lhs->type);
    struct MirValue *amount = mirgen_scalar(ctx, inst->rhs);

    if (inst->rhs->type->size > size)
        return mir_emit_ireduce(&ctx->builder, amount, type);

    if (inst->rhs->type->size < size)
        return mir_emit_uextend(&ctx->builder, amount, type);

    return amount;
}

static bool hir_value_is_constant(struct HirValue *value)
{
    if (value->kind == HIR_VALUE_COMPLEX) {
        auto complex = container_of(value, struct HirComplexValue, value);
        return hir_value_is_constant(complex->real) && hir_value_is_constant(complex->imag);
    }

    return value->kind != HIR_VALUE_RESULT && value->kind != HIR_VALUE_INST;
}

static void mirgen_emit_store(struct MirGenBuilder *ctx, struct HirStoreInst *inst)
{
    struct HirType *type = inst->src->type;
    struct MirValue *dst = mirgen_scalar(ctx, inst->dst);

    struct MirGenValue *src;
    if (hir_value_is_constant(inst->src)) {
        // note: a complex constant is stored whole, while mirgen_value splits it into parts.
        src = mirgen_value_new(ctx, mirgen_constant(ctx->module, inst->src));
    } else {
        src = mirgen_value(ctx, inst->src);
    }

    struct MirInst *store;
    if (function_result_unpadded(ctx, inst->dst)) {
        store = mir_emit_store(&ctx->builder, dst, src->real, type->alignment);
    } else {
        store = mirgen_store(ctx, type, dst, src);
    }

    if (inst->ordering != HIR_ATOMIC_NONE)
        mir_set_ordering(store, mirgen_ordering(inst->ordering));
}

static void mirgen_emit_switch(struct MirGenBuilder *ctx, struct HirSwitchInst *inst)
{
    struct MirValue *cond = mirgen_scalar(ctx, inst->cond);
    struct MirInst *new = mir_emit_switch(&ctx->builder, cond, mirgen_block(ctx, inst->else_block));
    auto derived = container_of(new, struct SwitchInst, inst);

    struct HirSwitchCase *it;
    list_for_each_entry (it, &inst->cases, node) {
        mir_switch_add_case(&ctx->builder, derived, it->value, mirgen_block(ctx, it->block));
    }
}

static struct MirGenValue *mirgen_emit_minus(struct MirGenBuilder *ctx, struct HirUnaryInst *inst)
{
    struct MirGenValue *value = mirgen_value(ctx, inst->value);

    struct HirType *type = inst->value->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_minus(ctx, elem, value->real);
        struct MirValue *imag = mirgen_minus(ctx, elem, value->imag);
        return mirgen_complex_new(ctx, real, imag);
    }

    return mirgen_value_new(ctx, mirgen_minus(ctx, hir_type_scalar(type), value->real));
}

static struct MirGenValue *mirgen_emit_not(struct MirGenBuilder *ctx, struct HirUnaryInst *inst)
{
    struct MirGenValue *value = mirgen_value(ctx, inst->value);

    struct HirType *type = inst->value->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        return mirgen_complex_new(ctx, value->real, mirgen_minus(ctx, elem, value->imag));
    }

    return mirgen_value_new(ctx, mir_emit_bnot(&ctx->builder, value->real));
}

static struct MirGenValue *mirgen_emit_va_arg(struct MirGenBuilder *ctx, struct HirVAArgInst *inst)
{
    struct MirValue *result;
    if (target_x86_64(ctx->module->module->target)) {
        result = x86_emit_va_arg(ctx, inst);
    } else if (target_aarch64(ctx->module->module->target)) {
        result = aarch64_emit_va_arg(ctx, inst);
    } else {
        unreachable();
    }

    if (!hir_type_is_aggregate(inst->type))
        return mirgen_load_scalar(ctx, inst->type, result);

    return mirgen_value_new(ctx, result ?: mir_emit_poison(ctx->module->module, mir_type_ptr()));
}

static struct MirGenValue *vec_compare_result(struct MirGenBuilder *ctx, struct HirVecCompareInst *inst,
                                              struct MirValue *mask)
{
    if (!hir_type_is_bool(hir_type_scalar(inst->type))) {
        mask = mir_emit_sextend(&ctx->builder, mask, mirgen_type(ctx->module, inst->type));
    }

    return mirgen_value_new(ctx, mask);
}

static struct MirGenValue *mirgen_emit_vec_shuffle_dynamic(struct MirGenBuilder *ctx, struct HirBinaryInst *inst)
{
    struct MirValue *vec = mirgen_scalar(ctx, inst->lhs);
    struct MirValue *indices = mirgen_scalar(ctx, inst->rhs);

    auto vector = container_of(vec->type, struct MirVectorType, type);
    auto mask = container_of(indices->type, struct MirVectorType, type);

    struct mpi bound = u64_to_mpi(roundup_pow_of_two(vector->count) - 1);
    struct MirValue **elems = arena_bump(&ctx->arena, mask->count * sizeof(struct MirValue *));

    for (u32 i = 0; i < mask->count; i++) {
        elems[i] = mir_emit_integer(ctx->module->module, mask->elem, bound);
    }

    struct MirValue *wrap = mir_emit_vector(ctx->module->module, mask, elems);
    indices = mir_emit_band(&ctx->builder, indices, wrap);

    struct MirValue *result = mir_emit_poison(ctx->module->module, vec->type);
    for (u32 i = 0; i < vector->count; i++) {
        struct MirValue *lane = mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(i));
        struct MirValue *index = mir_emit_extract_element(&ctx->builder, indices, lane);
        struct MirValue *value = mir_emit_extract_element(&ctx->builder, vec, index);
        result = mir_emit_insert_element(&ctx->builder, result, value, lane);
    }

    return mirgen_value_new(ctx, result);
}

static struct MirGenValue *mirgen_emit_vec_splat(struct MirGenBuilder *ctx, struct HirCastInst *inst)
{
    auto vector = container_of(inst->type, struct HirVectorType, type);

    struct MirValue *poison = mir_emit_poison(ctx->module->module, mirgen_type(ctx->module, inst->type));
    struct MirValue *index = mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(0));
    struct MirValue *lane = mirgen_scalar(ctx, inst->value);
    struct MirValue *result = mir_emit_insert_element(&ctx->builder, poison, lane, index);

    s32 *mask = arena_bump(&ctx->arena, vector->count * sizeof(s32));
    memset(mask, 0, vector->count * sizeof(s32));

    result = mir_emit_shuffle_vector(&ctx->builder, result, poison, mask, vector->count);
    return mirgen_value_new(ctx, result);
}

static struct MirGenValue *mirgen_emit_vec_ternary(struct MirGenBuilder *ctx, struct HirSelectInst *inst)
{
    struct MirValue *cond = mirgen_scalar(ctx, inst->cond);
    if (!hir_type_is_bool(hir_type_scalar(inst->cond->type))) {
        cond = mir_emit_icmp_slt(&ctx->builder, cond, mirgen_zero(ctx->module, cond->type));
    }

    struct MirValue *lhs = mirgen_scalar(ctx, inst->then_value);
    struct MirValue *rhs = mirgen_scalar(ctx, inst->else_value);
    return mirgen_value_new(ctx, mir_emit_select(&ctx->builder, cond, lhs, rhs));
}

static struct MirGenValue *mirgen_inst(struct MirGenBuilder *ctx, struct HirInst *inst)
{
    switch (inst->kind) {
    case HIR_INST_ABS: {
        auto derived = container_of(inst, struct HirAbsInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_iabs(&ctx->builder, value, derived->poison));
    }

    case HIR_INST_ACOS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_acos(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_ADD: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_add(ctx, derived);
    }

    case HIR_INST_ADD_OVERFLOW: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value, *overflow;
        if (hir_type_signed(type)) {
            value = mir_emit_sadd_overflow(&ctx->builder, lhs, rhs, &overflow);
        } else {
            value = mir_emit_uadd_overflow(&ctx->builder, lhs, rhs, &overflow);
        }

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, overflow));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_ADD_SAT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_signed(type)) {
            value = mir_emit_sadd_sat(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_uadd_sat(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_ALLOCA: {
        auto derived = container_of(inst, struct HirAllocaInst, inst);
        return mirgen_value_new(ctx, mirgen_alloca(ctx, derived->type));
    }

    case HIR_INST_ALLOCA_DYNAMIC: {
        auto derived = container_of(inst, struct HirAllocaDynamicInst, inst);
        struct MirValue *count = mirgen_scalar(ctx, derived->count);
        struct MirType *type = mirgen_memory_type(ctx->module, derived->type);
        struct MirValue *addr = mir_emit_alloca_dynamic(&ctx->builder, type, count, derived->alignment);
        return mirgen_value_new(ctx, addr);
    }

    case HIR_INST_AND: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_band(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_ASIN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_asin(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_ASSUME: {
        auto derived = container_of(inst, struct HirAssumeInst, inst);
        mir_emit_assume(&ctx->builder, mirgen_scalar(ctx, derived->cond));
        return nullptr;
    }

    case HIR_INST_ASSUME_ALIGNED: {
        auto derived = container_of(inst, struct HirAssumeAlignedInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *offset = derived->offset ? mirgen_scalar(ctx, derived->offset) : nullptr;
        mir_emit_assume_aligned(&ctx->builder, addr, derived->alignment, offset);
        return nullptr;
    }

    case HIR_INST_ASSUME_SEPARATE_STORAGE: {
        auto derived = container_of(inst, struct HirAssumeSeparateStorageInst, inst);
        struct MirValue *addr1 = mirgen_scalar(ctx, derived->addr1);
        struct MirValue *addr2 = mirgen_scalar(ctx, derived->addr2);
        mir_emit_assume_separate_storage(&ctx->builder, addr1, addr2);
        return nullptr;
    }

    case HIR_INST_ATAN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_atan(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_ATAN2: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_atan2(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_ATOMIC_ADD_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_add(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_add(ctx, derived->value->type, old, value));
    }

    case HIR_INST_ATOMIC_AND_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_and(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_band(&ctx->builder, old, value));
    }

    case HIR_INST_ATOMIC_CLEAR: {
        auto derived = container_of(inst, struct HirAtomicFlagInst, inst);
        mirgen_emit_atomic_clear(ctx, derived);
        return nullptr;
    }

    case HIR_INST_ATOMIC_CMPXCHG: {
        auto derived = container_of(inst, struct HirCmpXchgInst, inst);
        return mirgen_emit_atomic_cmpxchg(ctx, derived);
    }

    case HIR_INST_ATOMIC_CMPXCHG_WEAK: {
        auto derived = container_of(inst, struct HirCmpXchgInst, inst);
        return mirgen_emit_atomic_cmpxchg_weak(ctx, derived);
    }

    case HIR_INST_ATOMIC_FETCH_ADD: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_add(ctx, derived));
    }

    case HIR_INST_ATOMIC_FETCH_AND: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_and(ctx, derived));
    }

    case HIR_INST_ATOMIC_FETCH_FMAXIMUM: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_fmaximum(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old);
    }

    case HIR_INST_ATOMIC_FETCH_FMAXIMUM_NUM: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_fmaximumnum(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old);
    }

    case HIR_INST_ATOMIC_FETCH_FMINIMUM: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_fminimum(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old);
    }

    case HIR_INST_ATOMIC_FETCH_FMINIMUM_NUM: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_fminimumnum(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old);
    }

    case HIR_INST_ATOMIC_FETCH_MAX: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_max(ctx, derived));
    }

    case HIR_INST_ATOMIC_FETCH_MIN: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_min(ctx, derived));
    }

    case HIR_INST_ATOMIC_FETCH_NAND: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_nand(ctx, derived));
    }

    case HIR_INST_ATOMIC_FETCH_OR: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_or(ctx, derived));
    }

    case HIR_INST_ATOMIC_FETCH_SUB: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_sub(ctx, derived));
    }

    case HIR_INST_ATOMIC_FETCH_UDEC: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_udec_wrap(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old);
    }

    case HIR_INST_ATOMIC_FETCH_UINC: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_uinc_wrap(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old);
    }

    case HIR_INST_ATOMIC_FETCH_XOR: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_xor(ctx, derived));
    }

    case HIR_INST_ATOMIC_MAX_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_emit_atomic_max_fetch(ctx, derived);
    }

    case HIR_INST_ATOMIC_MIN_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_emit_atomic_min_fetch(ctx, derived);
    }

    case HIR_INST_ATOMIC_NAND_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_nand(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        struct MirValue *result = mir_emit_band(&ctx->builder, old, value);
        return mirgen_value_new(ctx, mir_emit_bnot(&ctx->builder, result));
    }

    case HIR_INST_ATOMIC_OR_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_or(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, old, value));
    }

    case HIR_INST_ATOMIC_SUB_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_sub(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_sub(ctx, derived->value->type, old, value));
    }

    case HIR_INST_ATOMIC_TEST_AND_SET: {
        auto derived = container_of(inst, struct HirAtomicFlagInst, inst);
        return mirgen_emit_atomic_test_and_set(ctx, derived);
    }

    case HIR_INST_ATOMIC_XCHG: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_xchg(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old);
    }

    case HIR_INST_ATOMIC_XOR_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_xor(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_bxor(&ctx->builder, old, value));
    }

    case HIR_INST_BITCAST: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx->module, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_bitcast(&ctx->builder, value, type));
    }

    case HIR_INST_BITREV: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_bitrev(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_BOOL_TO_FLOAT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx->module, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_fcvt_from_uint(&ctx->builder, value, type));
    }

    case HIR_INST_BOOL_TO_INT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        if (hir_type_scalar(derived->type)->size != 1) {
            value = mir_emit_uextend(&ctx->builder, value, mirgen_type(ctx->module, derived->type));
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_BR: {
        auto derived = container_of(inst, struct HirBrInst, inst);
        mir_emit_br(&ctx->builder, mirgen_block(ctx, derived->block));
        return nullptr;
    }

    case HIR_INST_BRIF: {
        auto derived = container_of(inst, struct HirBrIfInst, inst);
        struct MirValue *cond = mirgen_scalar(ctx, derived->cond);
        struct MirBlock *then_block = mirgen_block(ctx, derived->then_block);
        struct MirBlock *else_block = mirgen_block(ctx, derived->else_block);
        mir_emit_brif(&ctx->builder, cond, then_block, else_block);
        return nullptr;
    }

    case HIR_INST_BSWAP: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_bswap(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_CALL: {
        auto derived = container_of(inst, struct HirCallInst, inst);
        return mirgen_emit_call(ctx, derived);
    }

    case HIR_INST_CANONICALIZE: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_canonicalize(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_CEIL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_ceil(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_CLMUL: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_clmul(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_CLRSB: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_clrsb(ctx, derived);
    }

    case HIR_INST_CLZ: {
        auto derived = container_of(inst, struct HirCountZeroInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_clz(&ctx->builder, value, derived->is_zero_poison));
    }

    case HIR_INST_COMPLEX_IMAG: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_value_new(ctx, mirgen_value(ctx, derived->value)->imag);
    }

    case HIR_INST_COMPLEX_IMAG_PTR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirType *type = mirgen_type(ctx->module, hir_type_pointee(derived->value->type));
        struct MirValue *addr = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_member_ptr(ctx, type, addr, 1));
    }

    case HIR_INST_COMPLEX_REAL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_value_new(ctx, mirgen_value(ctx, derived->value)->real);
    }

    case HIR_INST_COMPLEX_REAL_PTR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirType *type = mirgen_type(ctx->module, hir_type_pointee(derived->value->type));
        struct MirValue *addr = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_member_ptr(ctx, type, addr, 0));
    }

    case HIR_INST_COS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_cos(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_COSH: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_cosh(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_CTZ: {
        auto derived = container_of(inst, struct HirCountZeroInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_ctz(&ctx->builder, value, derived->is_zero_poison));
    }

    case HIR_INST_DIV: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_div(ctx, derived);
    }

    case HIR_INST_EQ: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_eq(ctx, derived);
    }

    case HIR_INST_EXP: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_exp(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_EXP10: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_exp10(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_EXP2: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_exp2(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_EXTRACT_MEMBER: {
        auto derived = container_of(inst, struct HirExtractMemberInst, inst);
        return mirgen_emit_extract_member(ctx, derived);
    }

    case HIR_INST_FABS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_fabs(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_FCOPYSIGN: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcopysign(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_FENCE:
        mir_emit_fence(&ctx->builder, mirgen_ordering(inst->ordering));
        return nullptr;

    case HIR_INST_FENCE_SINGLETHREAD:
        mir_emit_fence_singlethread(&ctx->builder, mirgen_ordering(inst->ordering));
        return nullptr;

    case HIR_INST_FFS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_ffs(ctx, derived);
    }

    case HIR_INST_FLOATING: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_floating(ctx, value, derived->value->type, derived->type));
    }

    case HIR_INST_FLOAT_COMPLEX: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_float_complex(ctx, derived);
    }

    case HIR_INST_FLOAT_COMPLEX_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_float_complex_to_bool(ctx, derived);
    }

    case HIR_INST_FLOAT_COMPLEX_TO_INT_COMPLEX: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_float_complex_to_int_complex(ctx, derived);
    }

    case HIR_INST_FLOAT_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        struct MirValue *zero = mirgen_zero(ctx->module, value->type);
        return mirgen_value_new(ctx, mir_emit_fcmp_une(&ctx->builder, value, zero));
    }

    case HIR_INST_FLOAT_TO_INT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_float_to_int(ctx, value, derived->type));
    }

    case HIR_INST_FLOOR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_floor(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_FMA: {
        auto derived = container_of(inst, struct HirFMulAddInst, inst);
        struct MirValue *a = mirgen_scalar(ctx, derived->a);
        struct MirValue *b = mirgen_scalar(ctx, derived->b);
        struct MirValue *c = mirgen_scalar(ctx, derived->c);
        return mirgen_value_new(ctx, mir_emit_fma(&ctx->builder, a, b, c));
    }

    case HIR_INST_FMAXIMUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fmaximum(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_FMAXIMUMNUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fmaximumnum(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_FMAXNUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fmaxnum(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_FMINIMUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fminimum(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_FMINIMUMNUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fminimumnum(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_FMINNUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fminnum(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_FMOD: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_frem(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_FMULADD: {
        auto derived = container_of(inst, struct HirFMulAddInst, inst);
        struct MirValue *a = mirgen_scalar(ctx, derived->a);
        struct MirValue *b = mirgen_scalar(ctx, derived->b);
        struct MirValue *c = mirgen_scalar(ctx, derived->c);
        return mirgen_value_new(ctx, mir_emit_fmuladd(&ctx->builder, a, b, c));
    }

    case HIR_INST_FREXP: {
        auto derived = container_of(inst, struct HirFrexpInst, inst);
        u64 alignment = hir_type_pointee(derived->exp->type)->alignment;
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        struct MirValue *exp = mirgen_scalar(ctx, derived->exp);
        return mirgen_value_new(ctx, mir_emit_frexp(&ctx->builder, value, exp, alignment));
    }

    case HIR_INST_FSHL: {
        auto derived = container_of(inst, struct HirFunnelShiftInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        struct MirValue *amount = mirgen_scalar(ctx, derived->amount);
        return mirgen_value_new(ctx, mir_emit_fshl(&ctx->builder, lhs, rhs, amount));
    }

    case HIR_INST_FSHR: {
        auto derived = container_of(inst, struct HirFunnelShiftInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        struct MirValue *amount = mirgen_scalar(ctx, derived->amount);
        return mirgen_value_new(ctx, mir_emit_fshr(&ctx->builder, lhs, rhs, amount));
    }

    case HIR_INST_GE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_oge(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sge(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_uge(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_GET_BITFIELD: {
        auto derived = container_of(inst, struct HirGetBitfieldInst, inst);
        return mirgen_emit_get_bitfield(ctx, derived);
    }

    case HIR_INST_GET_ELEMENT: {
        auto derived = container_of(inst, struct HirGetElementInst, inst);
        return mirgen_emit_get_element(ctx, derived);
    }

    case HIR_INST_GET_MEMBER: {
        auto derived = container_of(inst, struct HirGetMemberInst, inst);
        return mirgen_emit_get_member(ctx, derived);
    }

    case HIR_INST_GT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_ogt(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sgt(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ugt(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_INSERT_MEMBER: {
        auto derived = container_of(inst, struct HirInsertMemberInst, inst);
        return mirgen_emit_insert_member(ctx, derived);
    }

    case HIR_INST_INTEGRAL: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_integral(ctx, value, derived->value->type, derived->type));
    }

    case HIR_INST_INT_COMPLEX: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_int_complex(ctx, derived);
    }

    case HIR_INST_INT_COMPLEX_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_int_complex_to_bool(ctx, derived);
    }

    case HIR_INST_INT_COMPLEX_TO_FLOAT_COMPLEX: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_int_complex_to_float_complex(ctx, derived);
    }

    case HIR_INST_INT_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_value_new(ctx, mirgen_int_to_bool(ctx, derived->value));
    }

    case HIR_INST_INT_TO_FLOAT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_int_to_float(ctx, value, derived->value->type, derived->type));
    }

    case HIR_INST_INT_TO_PTR: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_int_to_ptr(ctx, value, derived->value->type, derived->type));
    }

    case HIR_INST_IS_CONSTANT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_record(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_is_constant(&ctx->builder, value));
    }

    case HIR_INST_IS_FP_CLASS: {
        auto derived = container_of(inst, struct HirIsFPClassInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_is_fp_class(&ctx->builder, value, derived->mask));
    }

    case HIR_INST_LDEXP: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *exp = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_ldexp(&ctx->builder, value, exp));
    }

    case HIR_INST_LE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_ole(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sle(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ule(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_LLRINT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx->module, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_llrint(&ctx->builder, value, type));
    }

    case HIR_INST_LLROUND: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx->module, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_llround(&ctx->builder, value, type));
    }

    case HIR_INST_LOAD: {
        auto derived = container_of(inst, struct HirLoadInst, inst);
        struct HirType *type = hir_type_pointee(derived->addr->type);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

        if (function_result_unpadded(ctx, derived->addr)) {
            struct MirType *mir_type = mirgen_type(ctx->module, type);
            struct MirValue *value = mir_emit_load(&ctx->builder, mir_type, addr, type->alignment);

            if (ordering != MIR_ATOMIC_NONE)
                mir_set_ordering(mir_emit_inst(value), ordering);

            return mirgen_value_new(ctx, value);
        }

        return mirgen_load_ordered(ctx, type, addr, ordering);
    }

    case HIR_INST_LOG: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_log(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_LOG10: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_log10(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_LOG2: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_log2(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_LRINT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx->module, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_lrint(&ctx->builder, value, type));
    }

    case HIR_INST_LROUND: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx->module, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_lround(&ctx->builder, value, type));
    }

    case HIR_INST_LT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_olt(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_slt(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ult(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_MAX: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fmaxnum(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_smax(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_umax(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_MEMCPY: {
        auto derived = container_of(inst, struct HirMemCpyInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *src = mirgen_scalar(ctx, derived->src);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        u64 dst_alignment = hir_type_pointee(derived->dst->type)->alignment;
        u64 src_alignment = hir_type_pointee(derived->src->type)->alignment;
        mir_emit_memcpy(&ctx->builder, dst, dst_alignment, src, src_alignment, len);
        return nullptr;
    }

    case HIR_INST_MEMCPY_INLINE: {
        auto derived = container_of(inst, struct HirMemCpyInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *src = mirgen_scalar(ctx, derived->src);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        u64 dst_alignment = hir_type_pointee(derived->dst->type)->alignment;
        u64 src_alignment = hir_type_pointee(derived->src->type)->alignment;
        mir_emit_memcpy_inline(&ctx->builder, dst, dst_alignment, src, src_alignment, len);
        return nullptr;
    }

    case HIR_INST_MEMMOVE: {
        auto derived = container_of(inst, struct HirMemCpyInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *src = mirgen_scalar(ctx, derived->src);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        u64 dst_alignment = hir_type_pointee(derived->dst->type)->alignment;
        u64 src_alignment = hir_type_pointee(derived->src->type)->alignment;
        mir_emit_memmove(&ctx->builder, dst, dst_alignment, src, src_alignment, len);
        return nullptr;
    }

    case HIR_INST_MEMSET: {
        auto derived = container_of(inst, struct HirMemSetInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *val = mirgen_scalar(ctx, derived->val);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        mir_emit_memset(&ctx->builder, dst, val, len, hir_type_pointee(derived->dst->type)->alignment);
        return nullptr;
    }

    case HIR_INST_MEMSET_INLINE: {
        auto derived = container_of(inst, struct HirMemSetInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *val = mirgen_scalar(ctx, derived->val);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        mir_emit_memset_inline(&ctx->builder, dst, val, len, hir_type_pointee(derived->dst->type)->alignment);
        return nullptr;
    }

    case HIR_INST_MIN: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fminnum(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_smin(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_umin(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_MINUS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_minus(ctx, derived);
    }

    case HIR_INST_MODF: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        struct MirValue *integral;
        struct MirValue *fraction = mir_emit_modf(&ctx->builder, value, &integral);

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, integral));
        return mirgen_value_new(ctx, fraction);
    }

    case HIR_INST_MUL: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_mul(ctx, derived);
    }

    case HIR_INST_MUL_OVERFLOW: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value, *overflow;
        if (hir_type_signed(type)) {
            value = mir_emit_smul_overflow(&ctx->builder, lhs, rhs, &overflow);
        } else {
            value = mir_emit_umul_overflow(&ctx->builder, lhs, rhs, &overflow);
        }

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, overflow));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_NE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_ne(ctx, derived);
    }

    case HIR_INST_NEARBYINT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_nearbyint(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_NOT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_not(ctx, derived);
    }

    case HIR_INST_OBJECT_SIZE: {
        auto derived = container_of(inst, struct HirObjectSizeInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *size = mir_emit_object_size(&ctx->builder, addr, derived->min, true, derived->dynamic);
        return mirgen_value_new(ctx, size);
    }

    case HIR_INST_ONE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_one(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_OR: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_ORD: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ord(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_PARAMS:
        mirgen_emit_params(ctx, inst);
        return nullptr;

    case HIR_INST_PARITY: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_parity(ctx, derived);
    }

    case HIR_INST_PDEP: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_pdep(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_PEXT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_pext(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_PHI: {
        auto derived = container_of(inst, struct HirPhiInst, inst);
        return mirgen_emit_phi(ctx, derived);
    }

    case HIR_INST_POPCNT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_popcnt(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_POW: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_pow(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_POWI: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *exp = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_powi(&ctx->builder, value, exp));
    }

    case HIR_INST_PTRMASK: {
        auto derived = container_of(inst, struct HirPtrMaskInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *mask = mirgen_scalar(ctx, derived->mask);
        return mirgen_value_new(ctx, mir_emit_ptrmask(&ctx->builder, addr, mask));
    }

    case HIR_INST_PTR_STRIDE: {
        auto derived = container_of(inst, struct HirGetElementInst, inst);
        return mirgen_emit_ptr_stride(ctx, derived);
    }

    case HIR_INST_PTR_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_icmp_ne_imm(&ctx->builder, value, u64_to_mpi(0)));
    }

    case HIR_INST_PTR_TO_INT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx->module, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_ptrtoint(&ctx->builder, value, type));
    }

    case HIR_INST_REDUCE_ADD: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_add(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REDUCE_AND: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_and(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REDUCE_FADD: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *start = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *vec = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_reduce_fadd(&ctx->builder, start, vec));
    }

    case HIR_INST_REDUCE_FMAXIMUM: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_fmaximum(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REDUCE_FMINIMUM: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_fminimum(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REDUCE_MAX: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->value->type);
        struct MirValue *vec = mirgen_scalar(ctx, derived->value);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_reduce_fmax(&ctx->builder, vec);
        } else if (hir_type_signed(type)) {
            value = mir_emit_reduce_smax(&ctx->builder, vec);
        } else {
            value = mir_emit_reduce_umax(&ctx->builder, vec);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REDUCE_MIN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->value->type);
        struct MirValue *vec = mirgen_scalar(ctx, derived->value);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_reduce_fmin(&ctx->builder, vec);
        } else if (hir_type_signed(type)) {
            value = mir_emit_reduce_smin(&ctx->builder, vec);
        } else {
            value = mir_emit_reduce_umin(&ctx->builder, vec);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REDUCE_MUL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_mul(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REDUCE_OR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_or(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REDUCE_XOR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_xor(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_REM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_signed(type)) {
            value = mir_emit_srem(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_urem(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_RETURN: {
        auto derived = container_of(inst, struct HirReturnInst, inst);
        mirgen_emit_return(ctx, derived);
        return nullptr;
    }

    case HIR_INST_RETURN_IMPLICIT:
        mirgen_emit_return_implicit(ctx);
        return nullptr;

    case HIR_INST_RINT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_rint(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_ROTATE_LEFT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *amount = rotate_amount(ctx, derived);
        return mirgen_value_new(ctx, mir_emit_rotl(&ctx->builder, value, amount));
    }

    case HIR_INST_ROTATE_RIGHT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *amount = rotate_amount(ctx, derived);
        return mirgen_value_new(ctx, mir_emit_rotr(&ctx->builder, value, amount));
    }

    case HIR_INST_ROUND: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_round(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_ROUNDEVEN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_roundeven(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_SELECT: {
        auto derived = container_of(inst, struct HirSelectInst, inst);
        return mirgen_emit_select(ctx, derived);
    }

    case HIR_INST_SET_BITFIELD: {
        auto derived = container_of(inst, struct HirSetBitfieldInst, inst);
        return mirgen_emit_set_bitfield(ctx, derived);
    }

    case HIR_INST_SHL: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *amount = shift_amount(ctx, derived);
        return mirgen_value_new(ctx, mir_emit_ishl(&ctx->builder, value, amount));
    }

    case HIR_INST_SHR: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *amount = shift_amount(ctx, derived);

        if (hir_type_signed(hir_type_scalar(type)))
            return mirgen_value_new(ctx, mir_emit_sshr(&ctx->builder, value, amount));

        return mirgen_value_new(ctx, mir_emit_ushr(&ctx->builder, value, amount));
    }

    case HIR_INST_SIN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_sin(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_SINCOS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        struct MirValue *cos;
        struct MirValue *sin = mir_emit_sincos(&ctx->builder, value, &cos);

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, cos));
        return mirgen_value_new(ctx, sin);
    }

    case HIR_INST_SINCOSPI: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        struct MirValue *cos;
        struct MirValue *sin = mir_emit_sincospi(&ctx->builder, value, &cos);

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, cos));
        return mirgen_value_new(ctx, sin);
    }

    case HIR_INST_SINH: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_sinh(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_SQRT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_sqrt(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_STORE: {
        auto derived = container_of(inst, struct HirStoreInst, inst);
        mirgen_emit_store(ctx, derived);
        return nullptr;
    }

    case HIR_INST_SUB: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_sub(ctx, derived);
    }

    case HIR_INST_SUB_OVERFLOW: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value, *overflow;
        if (hir_type_signed(type)) {
            value = mir_emit_ssub_overflow(&ctx->builder, lhs, rhs, &overflow);
        } else {
            value = mir_emit_usub_overflow(&ctx->builder, lhs, rhs, &overflow);
        }

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, overflow));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_SUB_SAT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_signed(type)) {
            value = mir_emit_ssub_sat(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_usub_sat(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_SWITCH: {
        auto derived = container_of(inst, struct HirSwitchInst, inst);
        mirgen_emit_switch(ctx, derived);
        return nullptr;
    }

    case HIR_INST_TAN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_tan(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_TANH: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_tanh(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_TRUNC: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_trunc(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_UEQ: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ueq(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_UGE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_uge(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_UGT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ugt(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_ULE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ule(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_ULT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ult(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_UNO: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_uno(&ctx->builder, lhs, rhs));
    }

    case HIR_INST_UNREACHABLE:
        mir_emit_unreachable(&ctx->builder);
        return nullptr;

    case HIR_INST_VA_ARG: {
        auto derived = container_of(inst, struct HirVAArgInst, inst);
        return mirgen_emit_va_arg(ctx, derived);
    }

    case HIR_INST_VA_COPY: {
        auto derived = container_of(inst, struct HirVACopyInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *src = mirgen_scalar(ctx, derived->src);
        mir_emit_va_copy(&ctx->builder, dst, src);
        return nullptr;
    }

    case HIR_INST_VA_END: {
        auto derived = container_of(inst, struct HirVAInst, inst);
        mir_emit_va_end(&ctx->builder, mirgen_scalar(ctx, derived->addr));
        return nullptr;
    }

    case HIR_INST_VA_START: {
        auto derived = container_of(inst, struct HirVAInst, inst);
        mir_emit_va_start(&ctx->builder, mirgen_scalar(ctx, derived->addr));
        return nullptr;
    }

    case HIR_INST_VEC_EQ: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return vec_compare_result(ctx, derived, mirgen_eq(ctx, type, lhs, rhs));
    }

    case HIR_INST_VEC_EXTRACT: {
        auto derived = container_of(inst, struct HirVecExtractInst, inst);
        struct MirValue *vec = mirgen_scalar(ctx, derived->vec);
        struct MirValue *index = mirgen_scalar(ctx, derived->index);
        return mirgen_value_new(ctx, mir_emit_extract_element(&ctx->builder, vec, index));
    }

    case HIR_INST_VEC_GE: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_oge(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sge(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_uge(&ctx->builder, lhs, rhs);
        }

        return vec_compare_result(ctx, derived, value);
    }

    case HIR_INST_VEC_GT: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_ogt(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sgt(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ugt(&ctx->builder, lhs, rhs);
        }

        return vec_compare_result(ctx, derived, value);
    }

    case HIR_INST_VEC_INSERT: {
        auto derived = container_of(inst, struct HirVecInsertInst, inst);
        struct MirValue *vec = mirgen_scalar(ctx, derived->vec);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        struct MirValue *index = mirgen_scalar(ctx, derived->index);
        return mirgen_value_new(ctx, mir_emit_insert_element(&ctx->builder, vec, value, index));
    }

    case HIR_INST_VEC_LE: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_ole(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sle(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ule(&ctx->builder, lhs, rhs);
        }

        return vec_compare_result(ctx, derived, value);
    }

    case HIR_INST_VEC_LT: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_olt(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_slt(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ult(&ctx->builder, lhs, rhs);
        }

        return vec_compare_result(ctx, derived, value);
    }

    case HIR_INST_VEC_NE: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return vec_compare_result(ctx, derived, mirgen_ne(ctx, type, lhs, rhs));
    }

    case HIR_INST_VEC_SHUFFLE: {
        auto derived = container_of(inst, struct HirVecShuffleInst, inst);
        struct MirValue *vec1 = mirgen_scalar(ctx, derived->vec1);
        struct MirValue *vec2 = mirgen_scalar(ctx, derived->vec2);
        struct MirValue *value = mir_emit_shuffle_vector(&ctx->builder, vec1, vec2, derived->indices, derived->count);
        return mirgen_value_new(ctx, value);
    }

    case HIR_INST_VEC_SHUFFLE_DYNAMIC: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_vec_shuffle_dynamic(ctx, derived);
    }

    case HIR_INST_VEC_SPLAT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_vec_splat(ctx, derived);
    }

    case HIR_INST_VEC_TERNARY: {
        auto derived = container_of(inst, struct HirSelectInst, inst);
        return mirgen_emit_vec_ternary(ctx, derived);
    }

    case HIR_INST_XOR: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_bxor(&ctx->builder, lhs, rhs));
    }

    default:
        unreachable();
    }
}

static void mirgen_block_insts(struct MirGenBuilder *ctx, struct HirBlock *block)
{
    struct MirGenBlock *target = mirgen_block_lookup(ctx, block);

    struct HirInst *inst;
    list_for_each_entry (inst, &block->insts, node) {
        if (mirgen_is_skipped(ctx, inst))
            continue;

        struct MirGenValue *value = mirgen_inst(ctx, inst);
        if (value)
            mirgen_result_put(ctx, inst, 0, value);

        if (ctx->builder.current) {
            target->last = ctx->builder.current;
        }
    }
}

static void mirgen_phi_incomings(struct MirGenBuilder *ctx, struct HirPhiInst *phi)
{
    struct MirGenValue *result = mirgen_result(ctx, &phi->inst, 0);

    struct HirPhiIncoming *it;
    list_for_each_entry (it, &phi->incomings, node) {
        struct MirGenBlock *pred = mirgen_block_lookup(ctx, it->block);
        struct MirGenValue *value = mirgen_value(ctx, it->value);
        mir_phi_add_incoming(&ctx->builder, result->real, pred->last, value->real);

        if (result->imag)
            mir_phi_add_incoming(&ctx->builder, result->imag, pred->last, value->imag);
    }
}

static void mirgen_function(struct MirGenBuilder *ctx, struct HirFunction *function)
{
    // note: to match the LLVM IR of Clang, conditions, struct calls, and returns must not leave behind the zext, load,
    //       and store instructions that they bypass. a created MIR instruction is never erased, so whether to create
    //       each one must be decided before lowering. this depends on the later instructions that read its result, so
    //       the instructions are visited in reverse.

    struct HirBlock *it;
    list_for_each_entry_reverse (it, &function->blocks, node) {
        struct HirInst *inst;
        list_for_each_entry_reverse (inst, &it->insts, node) {
            mirgen_skip_operands(ctx, inst);
        }
    }

    // note: Clang erases the return block and the return slot at the end if they are not needed, so whether to create
    //       them is decided before lowering the body.

    auto entry = list_first_entry(&function->blocks, struct HirBlock, node);
    mir_builder_append(&ctx->builder, mirgen_block(ctx, entry));

    bool has_epilog = function_exits_init(ctx, function);
    ctx->ret_place = function_result_init(ctx, function, has_epilog);
    mirgen_block_insts(ctx, entry);

    struct HirBlock *block = entry;
    list_for_each_entry_continue (block, &function->blocks, node) {
        mir_builder_append(&ctx->builder, mirgen_block(ctx, block));
        mirgen_block_insts(ctx, block);
    }

    list_for_each_entry (block, &function->blocks, node) {
        struct HirInst *inst;
        list_for_each_entry (inst, &block->insts, node) {
            if (inst->kind != HIR_INST_PHI)
                break;

            auto phi = container_of(inst, struct HirPhiInst, inst);
            mirgen_phi_incomings(ctx, phi);
        }
    }

    function_end(ctx);
}

void mirgen_module(struct MirModule *ctx, struct HirModule *module)
{
    mir_module_init(ctx, module->target);

    struct MirGenModule mod;
    mirgen_module_init(&mod, ctx);

    struct HirFunction *function;
    list_for_each_entry (function, &module->functions, node) {
        struct HirFunctionType *type = function->type;
        struct FunctionInfo *abi = abi_function_info(&mod, type->result, type->params, type->count, type->count);

        enum MirLinkageKind linkage = mirgen_linkage(function->linkage);
        struct MirType *mir_type = &mirgen_function_type(&mod, abi, type->variadic)->type;
        struct MirSymbol *symbol = mir_symbol_new(ctx, mir_type, linkage, function->name, function->mangling);
        mirgen_put(&mod, function, mir_module_function(ctx, symbol, function->always_inline));
    }

    struct HirGlobal *global;
    list_for_each_entry (global, &module->globals, node) {
        struct MirType *type = mirgen_memory_type(&mod, global->type);

        struct MirValue *value = nullptr;
        if (global->init) {
            value = mirgen_storage_constant(&mod, global->type, global->init);
            type = value->type;
        } else if (global->linkage != HIR_LINKAGE_IMPORT) {
            value = mirgen_zero(&mod, type);
        }

        enum MirLinkageKind linkage = mirgen_linkage(global->linkage);
        struct MirSymbol *symbol = mir_symbol_new(ctx, type, linkage, global->name, global->mangling);
        mirgen_put(&mod, global, mir_module_global(ctx, symbol, value, global->type->alignment, global->constant));
    }

    list_for_each_entry (function, &module->functions, node) {
        if (list_empty(&function->blocks))
            continue;

        struct MirGenBuilder ctx;
        mirgen_builder_init(&ctx, &mod, function);

        mirgen_function(&ctx, function);
        mirgen_builder_dispose(&ctx);
    }

    mirgen_module_dispose(&mod);
}
