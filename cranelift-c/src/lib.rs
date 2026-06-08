use cranelift::prelude::*;
use cranelift_codegen::Context;
use cranelift_codegen::flowgraph::ControlFlowGraph;
use cranelift_codegen::ir::{
    AbiParam, ArgumentPurpose, Block, BlockArg, Inst, InstBuilder, InstructionData, MemFlags,
    Signature, StackSlot, StackSlotData, StackSlotKind, TrapCode, Type, UserFuncName, Value,
};
use cranelift_codegen::isa;
use cranelift_codegen::settings;
use cranelift_frontend::Switch;
use cranelift_frontend::{FunctionBuilder, FunctionBuilderContext};
use cranelift_module::DataId;
use cranelift_module::FuncId;
use cranelift_module::{Linkage, Module, default_libcall_names};
use cranelift_object::{ObjectBuilder, ObjectModule};

use cranelift_object::object::write::MachOBuildVersion;

use std::ffi::CStr;
use std::os::raw::c_char;
use std::str::FromStr;
use target_lexicon::{Architecture, OperatingSystem, Triple};

#[repr(u32)]
pub enum CraneliftOptLevel {
    None = 0,
    Speed = 1,
    SpeedAndSize = 2,
}

impl From<CraneliftOptLevel> for &'static str {
    fn from(level: CraneliftOptLevel) -> &'static str {
        match level {
            CraneliftOptLevel::None => "none",
            CraneliftOptLevel::Speed => "speed",
            CraneliftOptLevel::SpeedAndSize => "speed_and_size",
        }
    }
}

#[repr(C)]
pub enum CraneliftLinkage {
    Import = 0,
    Local = 1,
    Preemptible = 2,
    Export = 3,
}

impl From<CraneliftLinkage> for Linkage {
    fn from(linkage: CraneliftLinkage) -> Self {
        match linkage {
            CraneliftLinkage::Import => Linkage::Import,
            CraneliftLinkage::Local => Linkage::Local,
            CraneliftLinkage::Preemptible => Linkage::Preemptible,
            CraneliftLinkage::Export => Linkage::Export,
        }
    }
}

#[repr(u32)]
#[derive(Copy, Clone, PartialEq)]
pub enum CraneliftType {
    I8 = 0,
    I16 = 1,
    I32 = 2,
    I64 = 3,
    I128 = 4,
    F32 = 5,
    F64 = 6,
}

impl From<CraneliftType> for Type {
    fn from(code: CraneliftType) -> Self {
        match code {
            CraneliftType::I8 => types::I8,
            CraneliftType::I16 => types::I16,
            CraneliftType::I32 => types::I32,
            CraneliftType::I64 => types::I64,
            CraneliftType::I128 => types::I128,
            CraneliftType::F32 => types::F32,
            CraneliftType::F64 => types::F64,
        }
    }
}

fn cranelift_type_size(ty: CraneliftType) -> u8 {
    match ty {
        CraneliftType::I8 => 1,
        CraneliftType::I16 => 2,
        CraneliftType::I32 | CraneliftType::F32 => 4,
        CraneliftType::I64 | CraneliftType::F64 => 8,
        CraneliftType::I128 => 16,
    }
}

fn mem_flags_for_align(align: u8, size: u8) -> MemFlags {
    if align >= size {
        MemFlags::new().with_aligned()
    } else {
        MemFlags::new()
    }
}

fn align_shift(align: u8) -> u8 {
    align.trailing_zeros() as u8
}

pub type CraneliftInst = u32;
pub type CraneliftBlock = u32;
pub type CraneliftValue = u32;
pub type CraneliftGlobal = u32;
pub type CraneliftContext = u32;
pub type CraneliftFunction = u32;
pub type CraneliftStackSlot = u32;

pub type CraneliftBuilder = FunctionBuilder<'static>;
pub type CraneliftSignature = Signature;

#[inline]
unsafe fn builder_mut<'a>(builder: *mut CraneliftBuilder) -> &'a mut CraneliftBuilder {
    unsafe { &mut *builder }
}

#[inline]
unsafe fn builder_ref<'a>(builder: *mut CraneliftBuilder) -> &'a CraneliftBuilder {
    unsafe { &*builder }
}

#[inline]
fn block_args(num_values: usize, values: *const CraneliftValue) -> Vec<BlockArg> {
    if num_values == 0 || values.is_null() {
        return Vec::new();
    }

    unsafe {
        std::slice::from_raw_parts(values, num_values)
            .iter()
            .map(|value| BlockArg::from(Value::from_u32(*value)))
            .collect()
    }
}

#[repr(C)]
pub struct CraneliftGlobalRef {
    offset: usize,
    global: CraneliftGlobal,
}

#[repr(C)]
pub struct CraneliftFuncRef {
    offset: usize,
    func: CraneliftFunction,
}

pub struct CraneliftModule {
    module: Option<ObjectModule>,
    builder: FunctionBuilderContext,
    contexts: Vec<Context>,
}

fn encode_macho_version(major: u16, minor: u8, patch: u8) -> u32 {
    (u32::from(major) << 16) | (u32::from(minor) << 8) | u32::from(patch)
}

fn macho_build_version(triple: &Triple) -> Option<MachOBuildVersion> {
    if triple.binary_format != target_lexicon::BinaryFormat::Macho {
        return None;
    }

    let (platform, minos) = match triple.operating_system {
        OperatingSystem::MacOSX(Some(v)) | OperatingSystem::Darwin(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_MACOS,
            encode_macho_version(v.major, v.minor, v.patch),
        ),
        OperatingSystem::IOS(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_IOS,
            encode_macho_version(v.major, v.minor, v.patch),
        ),
        OperatingSystem::TvOS(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_TVOS,
            encode_macho_version(v.major, v.minor, v.patch),
        ),
        OperatingSystem::WatchOS(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_WATCHOS,
            encode_macho_version(v.major, v.minor, v.patch),
        ),
        OperatingSystem::VisionOS(Some(v)) | OperatingSystem::XROS(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_XROS,
            encode_macho_version(v.major, v.minor, v.patch),
        ),
        OperatingSystem::MacOSX(None) | OperatingSystem::Darwin(None) => {
            let minos = match triple.architecture {
                Architecture::Aarch64(_) => encode_macho_version(11, 0, 0),
                Architecture::X86_64 => encode_macho_version(10, 13, 0),
                _ => encode_macho_version(11, 0, 0),
            };
            (cranelift_object::object::macho::PLATFORM_MACOS, minos)
        }
        _ => return None,
    };

    let mut info = MachOBuildVersion::default();
    info.platform = platform;
    info.minos = minos;
    info.sdk = minos;
    Some(info)
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_module_create(
    triple: *const c_char,
    level: CraneliftOptLevel,
    verify: bool,
) -> *mut CraneliftModule {
    let mut flag_builder = settings::builder();
    flag_builder.set("is_pic", "true").unwrap();
    flag_builder.set("preserve_frame_pointers", "true").unwrap();
    flag_builder.set("opt_level", level.into()).unwrap();
    flag_builder
        .set("enable_verifier", if verify { "true" } else { "false" })
        .unwrap();
    flag_builder
        .set("regalloc_checker", if verify { "true" } else { "false" })
        .unwrap();

    let isa = unsafe {
        let triple_str = CStr::from_ptr(triple).to_string_lossy().into_owned();
        let triple = Triple::from_str(&triple_str).unwrap_or_else(|_| Triple::host());

        let isa_builder = match isa::lookup(triple).ok() {
            Some(builder) => builder,
            None => return std::ptr::null_mut(),
        };

        let flags = settings::Flags::new(flag_builder);
        match isa_builder.finish(flags) {
            Ok(isa) => isa,
            Err(_) => return std::ptr::null_mut(),
        }
    };

    let builder = match ObjectBuilder::new(isa, "output", default_libcall_names()) {
        Ok(builder) => builder,
        Err(_) => return std::ptr::null_mut(),
    };

    let module = ObjectModule::new(builder);

    Box::into_raw(Box::new(CraneliftModule {
        module: Some(module),
        builder: FunctionBuilderContext::new(),
        contexts: Vec::new(),
    }))
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_free(module: *mut CraneliftModule) {
    unsafe {
        drop(Box::from_raw(module));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_signature_create(
    module: *mut CraneliftModule,
) -> *mut CraneliftSignature {
    let call_conv = unsafe {
        let module = &mut *module;
        module.module.as_ref().unwrap().isa().default_call_conv()
    };

    let sig = Signature::new(call_conv);
    Box::into_raw(Box::new(sig))
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_signature_destroy(sig: *mut CraneliftSignature) {
    if !sig.is_null() {
        unsafe {
            drop(Box::from_raw(sig));
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_signature_add_param(sig: *mut CraneliftSignature, ty: CraneliftType) {
    unsafe {
        (*sig).params.push(AbiParam::new(ty.into()));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_signature_add_param_by_val(
    sig: *mut CraneliftSignature,
    ty: CraneliftType,
    size: u32,
) {
    unsafe {
        (*sig).params.push(AbiParam::special(
            ty.into(),
            ArgumentPurpose::StructArgument(size),
        ));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_signature_add_param_struct_return(
    sig: *mut CraneliftSignature,
    ty: CraneliftType,
) {
    unsafe {
        (*sig)
            .params
            .push(AbiParam::special(ty.into(), ArgumentPurpose::StructReturn));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_signature_add_return(sig: *mut CraneliftSignature, ty: CraneliftType) {
    unsafe {
        (*sig).returns.push(AbiParam::new(ty.into()));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_context_create(
    module: *mut CraneliftModule,
    psig: *mut *mut CraneliftSignature,
    name: *const c_char,
) -> CraneliftContext {
    unsafe {
        let sig = *psig;
        let signature = *Box::from_raw(sig);
        *psig = std::ptr::null_mut();

        let module = &mut *module;
        let idx = module.contexts.len() as u32;
        let mut ctx = Context::new();
        let func_name = CStr::from_ptr(name).to_string_lossy().into_owned();
        ctx.func.name = UserFuncName::testcase(&func_name);
        ctx.func.signature = signature;
        module.contexts.push(ctx);
        idx
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_builder_create(
    module: *mut CraneliftModule,
    ctx: CraneliftContext,
) -> *mut CraneliftBuilder {
    unsafe {
        let module = &mut *module;
        let func_ptr = &mut module.contexts[ctx as usize].func as *mut _;
        let builder_ctx_ptr = &mut module.builder as *mut FunctionBuilderContext;
        let builder = FunctionBuilder::new(&mut *func_ptr, &mut *builder_ctx_ptr);
        Box::into_raw(Box::new(builder))
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_create_block(builder: *mut CraneliftBuilder) -> CraneliftBlock {
    unsafe { builder_mut(builder).create_block().as_u32() }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_append_block_function_params(
    builder: *mut CraneliftBuilder,
    block: CraneliftBlock,
) {
    unsafe {
        builder_mut(builder).append_block_params_for_function_params(Block::from_u32(block));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_append_block_param(
    builder: *mut CraneliftBuilder,
    block: CraneliftBlock,
    ty: CraneliftType,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .append_block_param(Block::from_u32(block), ty.into())
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_switch_to_block(builder: *mut CraneliftBuilder, block: CraneliftBlock) {
    unsafe { builder_mut(builder).switch_to_block(Block::from_u32(block)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_iconst(
    builder: *mut CraneliftBuilder,
    ty: CraneliftType,
    value: i64,
) -> CraneliftValue {
    unsafe { builder_mut(builder).ins().iconst(ty.into(), value).as_u32() }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_iconcat(
    builder: *mut CraneliftBuilder,
    lo: CraneliftValue,
    hi: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .iconcat(Value::from_u32(lo), Value::from_u32(hi))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fconst(
    builder: *mut CraneliftBuilder,
    ty: CraneliftType,
    value: f64,
) -> CraneliftValue {
    unsafe {
        match ty {
            CraneliftType::F32 => builder_mut(builder).ins().f32const(value as f32),
            CraneliftType::F64 => builder_mut(builder).ins().f64const(value),
            _ => unreachable!(),
        }
        .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_return(
    builder: *mut CraneliftBuilder,
    num_values: usize,
    values: *const CraneliftValue,
) {
    unsafe {
        if num_values == 0 {
            builder_mut(builder).ins().return_(&[]);
            return;
        }

        let value_slice = std::slice::from_raw_parts(values, num_values);
        let return_values: Vec<Value> = value_slice.iter().map(|&v| Value::from_u32(v)).collect();
        builder_mut(builder).ins().return_(&return_values);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_trap(builder: *mut CraneliftBuilder) {
    unsafe {
        builder_mut(builder).ins().trap(TrapCode::unwrap_user(1));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_create_stack_slot(
    builder: *mut CraneliftBuilder,
    size: usize,
    align: u8,
) -> CraneliftStackSlot {
    unsafe {
        builder_mut(builder)
            .create_sized_stack_slot(StackSlotData::new(
                StackSlotKind::ExplicitSlot,
                size as u32,
                align_shift(align),
            ))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_stack_addr(
    builder: *mut CraneliftBuilder,
    slot: CraneliftStackSlot,
    offset: usize,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .stack_addr(types::I64, StackSlot::from_u32(slot), offset as i32)
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_frame_pointer(builder: *mut CraneliftBuilder) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .get_frame_pointer(types::I64)
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_load(
    builder: *mut CraneliftBuilder,
    ty: CraneliftType,
    addr: CraneliftValue,
    offset: usize,
    align: u8,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .load(
                ty.into(),
                mem_flags_for_align(align, cranelift_type_size(ty)),
                Value::from_u32(addr),
                offset as i32,
            )
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_store(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    offset: usize,
    align: u8,
) {
    unsafe {
        let ty = builder_ref(builder)
            .func
            .dfg
            .value_type(Value::from_u32(value));

        builder_mut(builder).ins().store(
            mem_flags_for_align(align, ty.bytes() as u8),
            Value::from_u32(value),
            Value::from_u32(addr),
            offset as i32,
        );
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_br(
    builder: *mut CraneliftBuilder,
    block: CraneliftBlock,
    num_values: usize,
    values: *const CraneliftValue,
) {
    unsafe {
        let args = block_args(num_values, values);
        builder_mut(builder)
            .ins()
            .jump(Block::from_u32(block), args.iter());
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_brif(
    builder: *mut CraneliftBuilder,
    cond: CraneliftValue,
    block_true: CraneliftBlock,
    block_false: CraneliftBlock,
    num_trues: usize,
    true_values: *const CraneliftValue,
    num_falses: usize,
    false_values: *const CraneliftValue,
) {
    unsafe {
        let true_vals = block_args(num_trues, true_values);
        let false_vals = block_args(num_falses, false_values);
        builder_mut(builder).ins().brif(
            Value::from_u32(cond),
            Block::from_u32(block_true),
            true_vals.iter(),
            Block::from_u32(block_false),
            false_vals.iter(),
        );
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_br_table(
    builder: *mut CraneliftBuilder,
    cond: CraneliftValue,
    default_block: CraneliftBlock,
    num_cases: usize,
    case_values: *const u64,
    case_blocks: *const CraneliftBlock,
) {
    unsafe {
        let mut switch = Switch::new();
        let values = std::slice::from_raw_parts(case_values, num_cases);
        let blocks = std::slice::from_raw_parts(case_blocks, num_cases);
        for (val, blk) in values.iter().zip(blocks.iter()) {
            switch.set_entry(*val as u128, Block::from_u32(*blk));
        }
        switch.emit(
            builder_mut(builder),
            Value::from_u32(cond),
            Block::from_u32(default_block),
        );
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_block_param(
    builder: *mut CraneliftBuilder,
    block: CraneliftBlock,
    index: usize,
) -> CraneliftValue {
    unsafe { builder_ref(builder).block_params(Block::from_u32(block))[index].as_u32() }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_block_pred(
    builder: *mut CraneliftBuilder,
    block: CraneliftBlock,
    has_prev: bool,
    prev: CraneliftBlock,
    iter: *mut CraneliftBlock,
) -> bool {
    unsafe {
        let cfg = ControlFlowGraph::with_function(builder_ref(builder).func);
        let last = has_prev.then_some(Block::from_u32(prev));
        let mut found = last.is_none();

        for pred in cfg.pred_iter(Block::from_u32(block)).map(|pred| pred.block) {
            if !found {
                found = Some(pred) == last;
                continue;
            }

            if Some(pred) == last {
                continue;
            }

            *iter = pred.as_u32();
            return true;
        }

        false
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_block_empty(builder: *mut CraneliftBuilder, block: CraneliftBlock) -> bool {
    unsafe {
        builder_ref(builder)
            .func
            .layout
            .first_inst(Block::from_u32(block))
            .is_none()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_block_replace(
    builder: *mut CraneliftBuilder,
    from: CraneliftBlock,
    to: CraneliftBlock,
) {
    unsafe {
        let from = Block::from_u32(from);
        let to = Block::from_u32(to);
        let cfg = ControlFlowGraph::with_function(builder_ref(builder).func);
        let insts = cfg.pred_iter(from).map(|pred| pred.inst).collect::<Vec<_>>();
        let builder = builder_mut(builder);

        for inst in insts {
            builder.change_jump_destination(inst, from, to);
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_last_inst(builder: *mut CraneliftBuilder) -> CraneliftInst {
    unsafe {
        let builder = builder_ref(builder);
        let block = builder.current_block().expect("expected current block");
        builder
            .func
            .layout
            .last_inst(block)
            .expect("expected last instruction")
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_inst_remove(builder: *mut CraneliftBuilder, inst: CraneliftInst) {
    unsafe {
        let builder = builder_mut(builder);
        let inst = Inst::from_u32(inst);

        let dests = builder.func.dfg.insts[inst]
            .branch_destination(&builder.func.dfg.jump_tables, &builder.func.dfg.exception_tables)
            .iter()
            .map(|dest| dest.block(&builder.func.dfg.value_lists))
            .collect::<Vec<_>>();

        for dest in dests {
            builder.seal_block(dest);
        }

        builder.func.layout.remove_inst(inst);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_store_value(
    builder: *mut CraneliftBuilder,
    inst: CraneliftInst,
    addr: CraneliftValue,
    value: *mut CraneliftValue,
) -> bool {
    unsafe {
        let builder = builder_ref(builder);
        let inst = Inst::from_u32(inst);

        let (store_addr, offset, stored) = match &builder.func.dfg.insts[inst] {
            InstructionData::Store { args, offset, .. } => (args[1], i32::from(*offset), args[0]),
            InstructionData::StoreNoOffset { args, .. } => (args[1], 0, args[0]),
            _ => return false,
        };

        if store_addr != Value::from_u32(addr) || offset != 0 {
            return false;
        }

        *value = stored.as_u32();
        true
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_global_addr(
    builder: *mut CraneliftBuilder,
    module: *mut CraneliftModule,
    global: CraneliftGlobal,
) -> CraneliftValue {
    unsafe {
        let module = &mut *module;
        let gv = module
            .module
            .as_mut()
            .unwrap()
            .declare_data_in_func(DataId::from_u32(global), builder_mut(builder).func);
        builder_mut(builder)
            .ins()
            .global_value(types::I64, gv)
            .as_u32()
    }
}

#[inline]
unsafe fn emit_binop<F>(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    emit: F,
) -> CraneliftValue
where
    F: FnOnce(&mut CraneliftBuilder, Value, Value) -> Value,
{
    emit(
        unsafe { builder_mut(builder) },
        Value::from_u32(lhs),
        Value::from_u32(rhs),
    )
    .as_u32()
}

#[inline]
unsafe fn emit_binop_imm<F>(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
    emit: F,
) -> CraneliftValue
where
    F: FnOnce(&mut CraneliftBuilder, Value, i64) -> Value,
{
    emit(unsafe { builder_mut(builder) }, Value::from_u32(lhs), imm).as_u32()
}

#[inline]
unsafe fn emit_unary_typed_op<F>(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
    emit: F,
) -> CraneliftValue
where
    F: FnOnce(&mut CraneliftBuilder, Type, Value) -> Value,
{
    emit(
        unsafe { builder_mut(builder) },
        target_type.into(),
        Value::from_u32(val),
    )
    .as_u32()
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_iadd(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().iadd(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_iadd_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().iadd_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_isub(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().isub(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ineg(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .ineg(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_imul(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().imul(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_imul_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().imul_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sdiv(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().sdiv(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sdiv_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().sdiv_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_udiv(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().udiv(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_udiv_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().udiv_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_srem(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().srem(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_srem_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().srem_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_urem(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().urem(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_urem_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().urem_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_band(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().band(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_band_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().band_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bnot(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .bnot(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bor(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().bor(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bor_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().bor_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bxor(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().bxor(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bxor_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().bxor_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ishl(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().ishl(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ishl_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().ishl_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ushr(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().ushr(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ushr_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().ushr_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sshr(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().sshr(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sshr_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().sshr_imm(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fadd(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().fadd(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fsub(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().fsub(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fneg(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .fneg(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fmul(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().fmul(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fdiv(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().fdiv(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ireduce(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        let v = Value::from_u32(val);
        let target_ty = target_type.into();
        if builder_ref(builder).func.dfg.value_type(v) == target_ty {
            return val;
        }
        builder_mut(builder).ins().ireduce(target_ty, v).as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_uextend(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        let v = Value::from_u32(val);
        let target_ty = target_type.into();
        if builder_ref(builder).func.dfg.value_type(v) == target_ty {
            return val;
        }
        builder_mut(builder).ins().uextend(target_ty, v).as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sextend(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        let v = Value::from_u32(val);
        let target_ty = target_type.into();
        if builder_ref(builder).func.dfg.value_type(v) == target_ty {
            return val;
        }
        builder_mut(builder).ins().sextend(target_ty, v).as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_select(
    builder: *mut CraneliftBuilder,
    cond: CraneliftValue,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .select(
                Value::from_u32(cond),
                Value::from_u32(lhs),
                Value::from_u32(rhs),
            )
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_typeof(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftType {
    unsafe {
        let v = Value::from_u32(val);
        let vtype = builder_ref(builder).func.dfg.value_type(v);
        match vtype {
            types::I8 => CraneliftType::I8,
            types::I16 => CraneliftType::I16,
            types::I32 => CraneliftType::I32,
            types::I64 => CraneliftType::I64,
            types::I128 => CraneliftType::I128,
            types::F32 => CraneliftType::F32,
            types::F64 => CraneliftType::F64,
            _ => CraneliftType::I64,
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcvt_to_sint(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        emit_unary_typed_op(builder, val, target_type, |b, t, v| {
            b.ins().fcvt_to_sint(t, v)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcvt_to_uint(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        emit_unary_typed_op(builder, val, target_type, |b, t, v| {
            b.ins().fcvt_to_uint(t, v)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcvt_from_sint(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        emit_unary_typed_op(builder, val, target_type, |b, t, v| {
            b.ins().fcvt_from_sint(t, v)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcvt_from_uint(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        emit_unary_typed_op(builder, val, target_type, |b, t, v| {
            b.ins().fcvt_from_uint(t, v)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fpromote(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe { emit_unary_typed_op(builder, val, target_type, |b, t, v| b.ins().fpromote(t, v)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fdemote(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe { emit_unary_typed_op(builder, val, target_type, |b, t, v| b.ins().fdemote(t, v)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_finalize(builder: *mut CraneliftBuilder) {
    unsafe {
        let mut builder = *Box::from_raw(builder);
        builder.seal_all_blocks();
        builder.finalize();
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_write_ir(module: *const CraneliftModule, path: *const c_char) -> bool {
    unsafe {
        let path_str = CStr::from_ptr(path).to_string_lossy().into_owned();
        let module = &*module;
        let mut ir = String::new();
        for ctx in &module.contexts {
            if !ir.is_empty() {
                ir.push_str("\n\n");
            }
            ir.push_str(&format!("{}", ctx.func.display()));
        }
        std::fs::write(path_str, ir).is_ok()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_write_obj(
    module: *mut CraneliftModule,
    output_path: *const c_char,
) -> bool {
    unsafe {
        let path = CStr::from_ptr(output_path).to_string_lossy().into_owned();
        let module = &mut *module;

        if let Some(obj_module) = module.module.take() {
            let triple = obj_module.isa().triple().clone();
            let mut product = obj_module.finish();
            if let Some(info) = macho_build_version(&triple) {
                product.object.set_macho_build_version(info);
            }

            let obj = product.emit().unwrap();
            std::fs::write(path, obj).is_ok()
        } else {
            false
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_declare_function(
    module: *mut CraneliftModule,
    sig: *mut CraneliftSignature,
    name: *const c_char,
    linkage: CraneliftLinkage,
) -> CraneliftFunction {
    unsafe {
        let signature = &*sig;

        let module = &mut *module;
        let func_name = CStr::from_ptr(name).to_string_lossy().into_owned();
        let func = module
            .module
            .as_mut()
            .unwrap()
            .declare_function(&func_name, linkage.into(), signature)
            .unwrap()
            .as_u32();

        func
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_define_function(
    module: *mut CraneliftModule,
    func: CraneliftFunction,
    ctx: CraneliftContext,
) {
    unsafe {
        let module = &mut *module;
        let context = &mut module.contexts[ctx as usize];

        module
            .module
            .as_mut()
            .unwrap()
            .define_function(FuncId::from_u32(func), context)
            .unwrap();
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_declare_global(
    module: *mut CraneliftModule,
    name: *const c_char,
    linkage: CraneliftLinkage,
    is_const: bool,
) -> CraneliftGlobal {
    unsafe {
        let module = &mut *module;
        let name_str = CStr::from_ptr(name).to_string_lossy().into_owned();

        let linkage: Linkage = linkage.into();
        let data_id = module
            .module
            .as_mut()
            .unwrap()
            .declare_data(&name_str, linkage, !is_const, false)
            .unwrap();
        data_id.as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_global_init(
    module: *mut CraneliftModule,
    global: CraneliftGlobal,
    num_bytes: usize,
    bytes: *const u8,
    num_globals: usize,
    globals: *const CraneliftGlobalRef,
    num_funcs: usize,
    funcs: *const CraneliftFuncRef,
) {
    unsafe {
        let module = &mut *module;
        let mut desc = cranelift_module::DataDescription::new();
        desc.set_align(8);

        let mut contents = vec![0u8; num_bytes];
        if num_bytes > 0 {
            let src = std::slice::from_raw_parts(bytes, num_bytes);
            let n = contents.len().min(src.len());
            contents[..n].copy_from_slice(&src[..n]);
        }

        let module_obj = module.module.as_mut().unwrap();

        if num_globals > 0 {
            let global_refs = std::slice::from_raw_parts(globals, num_globals);
            for gref in global_refs {
                let gv = module_obj.declare_data_in_data(DataId::from_u32(gref.global), &mut desc);
                desc.write_data_addr(gref.offset as u32, gv, 0);
            }
        }

        if num_funcs > 0 {
            let func_refs = std::slice::from_raw_parts(funcs, num_funcs);
            for fref in func_refs {
                let fv = module_obj.declare_func_in_data(FuncId::from_u32(fref.func), &mut desc);
                desc.write_function_addr(fref.offset as u32, fv);
            }
        }

        desc.define(contents.into_boxed_slice());

        module
            .module
            .as_mut()
            .unwrap()
            .define_data(DataId::from_u32(global), &desc)
            .unwrap();
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_function_addr(
    builder: *mut CraneliftBuilder,
    module: *mut CraneliftModule,
    func: CraneliftFunction,
) -> CraneliftValue {
    unsafe {
        let module = &mut *module;
        let module_obj = module.module.as_mut().unwrap();
        let func_ref =
            module_obj.declare_func_in_func(FuncId::from_u32(func), builder_mut(builder).func);
        builder_mut(builder)
            .ins()
            .func_addr(types::I64, func_ref)
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_call(
    builder: *mut CraneliftBuilder,
    module: *mut CraneliftModule,
    func: CraneliftFunction,
    arg_count: usize,
    args: *const CraneliftValue,
    results: *mut CraneliftValue,
) -> usize {
    unsafe {
        let module = &mut *module;
        let arg_slice = std::slice::from_raw_parts(args, arg_count);
        let module_obj = module.module.as_mut().unwrap();
        let func_ref =
            module_obj.declare_func_in_func(FuncId::from_u32(func), builder_mut(builder).func);
        let arg_values: Vec<Value> = arg_slice.iter().map(|&a| Value::from_u32(a)).collect();
        let call = builder_mut(builder).ins().call(func_ref, &arg_values);
        let result_values = builder_ref(builder).func.dfg.inst_results(call);
        let len = result_values.len();
        for i in 0..len {
            *results.add(i) = result_values[i].as_u32();
        }
        len
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_call_indirect(
    builder: *mut CraneliftBuilder,
    psig: *mut *mut CraneliftSignature,
    func_addr: CraneliftValue,
    arg_count: usize,
    args: *const CraneliftValue,
    results: *mut CraneliftValue,
) -> usize {
    unsafe {
        let arg_slice = std::slice::from_raw_parts(args, arg_count);

        let sig = *psig;
        let signature = *Box::from_raw(sig);
        *psig = std::ptr::null_mut();

        let sig_ref = builder_mut(builder).import_signature(signature);
        let addr = Value::from_u32(func_addr);
        let arg_values: Vec<Value> = arg_slice.iter().map(|&a| Value::from_u32(a)).collect();
        let call = builder_mut(builder)
            .ins()
            .call_indirect(sig_ref, addr, &arg_values);
        let result_values = builder_ref(builder).func.dfg.inst_results(call);
        let len = result_values.len();
        for i in 0..len {
            *results.add(i) = result_values[i].as_u32();
        }
        len
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_emit_small_memory_copy(
    builder: *mut CraneliftBuilder,
    module: *mut CraneliftModule,
    dest: CraneliftValue,
    src: CraneliftValue,
    size: u64,
    dest_align: u8,
    src_align: u8,
    non_overlapping: bool,
) {
    unsafe {
        let module = &mut *module;
        let config = module.module.as_ref().unwrap().target_config();
        builder_mut(builder).emit_small_memory_copy(
            config,
            Value::from_u32(dest),
            Value::from_u32(src),
            size,
            dest_align,
            src_align,
            non_overlapping,
            MemFlags::new(),
        );
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_emit_small_memset(
    builder: *mut CraneliftBuilder,
    module: *mut CraneliftModule,
    buffer: CraneliftValue,
    ch: u8,
    size: u64,
    buffer_align: u8,
) {
    unsafe {
        let module = &mut *module;
        let config = module.module.as_ref().unwrap().target_config();
        builder_mut(builder).emit_small_memset(
            config,
            Value::from_u32(buffer),
            ch,
            size,
            buffer_align,
            MemFlags::new(),
        );
    }
}

#[inline]
unsafe fn emit_fcmp(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    cc: FloatCC,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .fcmp(cc, Value::from_u32(lhs), Value::from_u32(rhs))
            .as_u32()
    }
}

#[inline]
unsafe fn emit_icmp(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    cc: IntCC,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .icmp(cc, Value::from_u32(lhs), Value::from_u32(rhs))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_eq(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::Equal) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_ne(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::OrderedNotEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_gt(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::GreaterThan) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_ge(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::GreaterThanOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_lt(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::LessThan) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_le(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::LessThanOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_ueq(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::UnorderedOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_une(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::NotEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_ugt(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::UnorderedOrGreaterThan) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_uge(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::UnorderedOrGreaterThanOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_ult(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::UnorderedOrLessThan) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_ule(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::UnorderedOrLessThanOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_eq(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::Equal) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_eq_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::Equal, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ne(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::NotEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ne_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::NotEqual, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sgt(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::SignedGreaterThan) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sgt_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::SignedGreaterThan, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sge(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::SignedGreaterThanOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sge_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::SignedGreaterThanOrEqual, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_slt(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::SignedLessThan) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_slt_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::SignedLessThan, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sle(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::SignedLessThanOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sle_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::SignedLessThanOrEqual, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ugt(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::UnsignedGreaterThan) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ugt_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::UnsignedGreaterThan, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_uge(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::UnsignedGreaterThanOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_uge_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::UnsignedGreaterThanOrEqual, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ult(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::UnsignedLessThan) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ult_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::UnsignedLessThan, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ule(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::UnsignedLessThanOrEqual) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ule_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe {
        emit_binop_imm(builder, lhs, imm, |b, l, i| {
            b.ins().icmp_imm(IntCC::UnsignedLessThanOrEqual, l, i)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bitcast(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    ty: CraneliftType,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .bitcast(ty.into(), MemFlags::new(), Value::from_u32(val))
            .as_u32()
    }
}
