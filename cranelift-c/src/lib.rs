use cranelift::prelude::*;
use cranelift_codegen::Context;
use cranelift_codegen::binemit::Reloc;
use cranelift_codegen::ir::{
    AbiParam, ArgumentExtension, ArgumentPurpose, AtomicRmwOp, Block, BlockArg, Endianness,
    InstBuilder, MemFlagsData, Signature, StackSlot, StackSlotData, StackSlotKind, TrapCode, Type,
    UserFuncName, Value,
};
use cranelift_codegen::isa;
use cranelift_codegen::settings;
use cranelift_frontend::Switch;
use cranelift_frontend::{FunctionBuilder, FunctionBuilderContext};
use cranelift_module::DataId;
use cranelift_module::FuncId;
use cranelift_module::{Linkage, Module, ModuleReloc, ModuleRelocTarget, default_libcall_names};
use cranelift_object::{ObjectBuilder, ObjectModule};

use cranelift_object::object::macho::Version;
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
    I8X2 = 7,
    I8X4 = 8,
    I16X2 = 9,
    F16X2 = 10,
    I8X8 = 11,
    I16X4 = 12,
    I32X2 = 13,
    F16X4 = 14,
    F32X2 = 15,
    I8X16 = 16,
    I16X8 = 17,
    I32X4 = 18,
    I64X2 = 19,
    F16X8 = 20,
    F32X4 = 21,
    F64X2 = 22,
    I8X32 = 23,
    I16X16 = 24,
    I32X8 = 25,
    I64X4 = 26,
    I128X2 = 27,
    F16X16 = 28,
    F32X8 = 29,
    F64X4 = 30,
    F128X2 = 31,
    I8X64 = 32,
    I16X32 = 33,
    I32X16 = 34,
    I64X8 = 35,
    I128X4 = 36,
    F16X32 = 37,
    F32X16 = 38,
    F64X8 = 39,
    F128X4 = 40,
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
            CraneliftType::I8X2 => types::I8X2,
            CraneliftType::I8X4 => types::I8X4,
            CraneliftType::I16X2 => types::I16X2,
            CraneliftType::F16X2 => types::F16X2,
            CraneliftType::I8X8 => types::I8X8,
            CraneliftType::I16X4 => types::I16X4,
            CraneliftType::I32X2 => types::I32X2,
            CraneliftType::F16X4 => types::F16X4,
            CraneliftType::F32X2 => types::F32X2,
            CraneliftType::I8X16 => types::I8X16,
            CraneliftType::I16X8 => types::I16X8,
            CraneliftType::I32X4 => types::I32X4,
            CraneliftType::I64X2 => types::I64X2,
            CraneliftType::F16X8 => types::F16X8,
            CraneliftType::F32X4 => types::F32X4,
            CraneliftType::F64X2 => types::F64X2,
            CraneliftType::I8X32 => types::I8X32,
            CraneliftType::I16X16 => types::I16X16,
            CraneliftType::I32X8 => types::I32X8,
            CraneliftType::I64X4 => types::I64X4,
            CraneliftType::I128X2 => types::I128X2,
            CraneliftType::F16X16 => types::F16X16,
            CraneliftType::F32X8 => types::F32X8,
            CraneliftType::F64X4 => types::F64X4,
            CraneliftType::F128X2 => types::F128X2,
            CraneliftType::I8X64 => types::I8X64,
            CraneliftType::I16X32 => types::I16X32,
            CraneliftType::I32X16 => types::I32X16,
            CraneliftType::I64X8 => types::I64X8,
            CraneliftType::I128X4 => types::I128X4,
            CraneliftType::F16X32 => types::F16X32,
            CraneliftType::F32X16 => types::F32X16,
            CraneliftType::F64X8 => types::F64X8,
            CraneliftType::F128X4 => types::F128X4,
        }
    }
}

#[repr(u32)]
pub enum CraneliftArgumentExtension {
    None = 0,
    Uext = 1,
    Sext = 2,
}

impl From<CraneliftArgumentExtension> for ArgumentExtension {
    fn from(extension: CraneliftArgumentExtension) -> Self {
        match extension {
            CraneliftArgumentExtension::None => ArgumentExtension::None,
            CraneliftArgumentExtension::Uext => ArgumentExtension::Uext,
            CraneliftArgumentExtension::Sext => ArgumentExtension::Sext,
        }
    }
}

fn abi_param_with_extension(param: AbiParam, extension: CraneliftArgumentExtension) -> AbiParam {
    match extension.into() {
        ArgumentExtension::None => param,
        ArgumentExtension::Uext => param.uext(),
        ArgumentExtension::Sext => param.sext(),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_type_size(ty: CraneliftType) -> u8 {
    match ty {
        CraneliftType::I8 => 1,
        CraneliftType::I16 => 2,
        CraneliftType::I32 | CraneliftType::F32 => 4,
        CraneliftType::I64 | CraneliftType::F64 => 8,
        CraneliftType::I128 => 16,
        CraneliftType::I8X2 => 2,
        CraneliftType::I8X4 | CraneliftType::I16X2 | CraneliftType::F16X2 => 4,
        CraneliftType::I8X8
        | CraneliftType::I16X4
        | CraneliftType::I32X2
        | CraneliftType::F16X4
        | CraneliftType::F32X2 => 8,
        CraneliftType::I8X16
        | CraneliftType::I16X8
        | CraneliftType::I32X4
        | CraneliftType::I64X2
        | CraneliftType::F16X8
        | CraneliftType::F32X4
        | CraneliftType::F64X2 => 16,
        CraneliftType::I8X32
        | CraneliftType::I16X16
        | CraneliftType::I32X8
        | CraneliftType::I64X4
        | CraneliftType::I128X2
        | CraneliftType::F16X16
        | CraneliftType::F32X8
        | CraneliftType::F64X4
        | CraneliftType::F128X2 => 32,
        CraneliftType::I8X64
        | CraneliftType::I16X32
        | CraneliftType::I32X16
        | CraneliftType::I64X8
        | CraneliftType::I128X4
        | CraneliftType::F16X32
        | CraneliftType::F32X16
        | CraneliftType::F64X8
        | CraneliftType::F128X4 => 64,
    }
}

fn mem_flags_for_align(align: u8, size: u8) -> MemFlagsData {
    if align >= size {
        MemFlagsData::new().with_aligned()
    } else {
        MemFlagsData::new()
    }
}

fn align_shift(align: u8) -> u8 {
    align.trailing_zeros() as u8
}

pub type CraneliftBlock = u32;
pub type CraneliftValue = u32;
pub type CraneliftGlobal = u32;
pub type CraneliftContext = u32;
pub type CraneliftFunction = u32;
pub type CraneliftStackSlot = u32;

#[repr(u32)]
pub enum CraneliftRelocKind {
    X86CallPLTRel4 = 0,
}

#[repr(C)]
pub struct CraneliftFunctionReloc {
    offset: u32,
    addend: i64,
    kind: CraneliftRelocKind,
    function: CraneliftFunction,
}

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
fn block_args(values: *const CraneliftValue, num_values: usize) -> Vec<BlockArg> {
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

pub struct CraneliftData {
    desc: cranelift_module::DataDescription,
    contents: Vec<u8>,
}

pub struct CraneliftModule {
    module: Option<ObjectModule>,
    builder: FunctionBuilderContext,
    contexts: Vec<Context>,
    exact_global_names: Vec<(DataId, Vec<u8>)>,
    exact_function_names: Vec<(FuncId, Vec<u8>)>,
}

fn macho_build_version(triple: &Triple) -> Option<MachOBuildVersion> {
    if triple.binary_format != target_lexicon::BinaryFormat::Macho {
        return None;
    }

    let (platform, minos) = match triple.operating_system {
        OperatingSystem::MacOSX(Some(v)) | OperatingSystem::Darwin(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_MACOS,
            Version::new(v.major, v.minor, v.patch),
        ),
        OperatingSystem::IOS(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_IOS,
            Version::new(v.major, v.minor, v.patch),
        ),
        OperatingSystem::TvOS(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_TVOS,
            Version::new(v.major, v.minor, v.patch),
        ),
        OperatingSystem::WatchOS(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_WATCHOS,
            Version::new(v.major, v.minor, v.patch),
        ),
        OperatingSystem::VisionOS(Some(v)) | OperatingSystem::XROS(Some(v)) => (
            cranelift_object::object::macho::PLATFORM_XROS,
            Version::new(v.major, v.minor, v.patch),
        ),
        OperatingSystem::MacOSX(None) | OperatingSystem::Darwin(None) => {
            let minos = match triple.architecture {
                Architecture::Aarch64(_) => Version::new(11, 0, 0),
                Architecture::X86_64 => Version::new(10, 13, 0),
                _ => Version::new(11, 0, 0),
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
        exact_global_names: Vec::new(),
        exact_function_names: Vec::new(),
    }))
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_dispose(module: *mut CraneliftModule) {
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
pub extern "C" fn cranelift_signature_add_param(
    sig: *mut CraneliftSignature,
    ty: CraneliftType,
    extension: CraneliftArgumentExtension,
) {
    unsafe {
        let param = abi_param_with_extension(AbiParam::new(ty.into()), extension);
        (*sig).params.push(param);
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
pub extern "C" fn cranelift_signature_add_return(
    sig: *mut CraneliftSignature,
    ty: CraneliftType,
    extension: CraneliftArgumentExtension,
) {
    unsafe {
        let param = abi_param_with_extension(AbiParam::new(ty.into()), extension);
        (*sig).returns.push(param);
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
pub extern "C" fn cranelift_vconst(
    builder: *mut CraneliftBuilder,
    ty: CraneliftType,
    bytes: *const u8,
) -> CraneliftValue {
    unsafe {
        let ty: Type = ty.into();
        let data = std::slice::from_raw_parts(bytes, ty.bytes() as usize);
        let constant = builder_mut(builder).func.dfg.constants.insert(data.into());
        builder_mut(builder).ins().vconst(ty, constant).as_u32()
    }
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
    values: *const CraneliftValue,
    num_values: usize,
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
pub extern "C" fn cranelift_fence(builder: *mut CraneliftBuilder) {
    unsafe {
        builder_mut(builder).ins().fence();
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
pub extern "C" fn cranelift_atomic_load(
    builder: *mut CraneliftBuilder,
    ty: CraneliftType,
    addr: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .atomic_load(
                ty.into(),
                mem_flags_for_align(align, cranelift_type_size(ty)),
                Value::from_u32(addr),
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
pub extern "C" fn cranelift_atomic_store(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) {
    unsafe {
        let ty = builder_ref(builder)
            .func
            .dfg
            .value_type(Value::from_u32(value));

        builder_mut(builder).ins().atomic_store(
            mem_flags_for_align(align, ty.bytes() as u8),
            Value::from_u32(value),
            Value::from_u32(addr),
        );
    }
}

unsafe fn emit_atomic_rmw(
    builder: *mut CraneliftBuilder,
    op: AtomicRmwOp,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe {
        let ty = builder_ref(builder)
            .func
            .dfg
            .value_type(Value::from_u32(value));

        builder_mut(builder)
            .ins()
            .atomic_rmw(
                ty,
                mem_flags_for_align(align, ty.bytes() as u8),
                op,
                Value::from_u32(addr),
                Value::from_u32(value),
            )
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_xchg(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Xchg, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_add(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Add, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_sub(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Sub, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_and(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::And, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_nand(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Nand, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_or(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Or, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_xor(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Xor, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_smax(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Smax, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_smin(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Smin, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_umax(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Umax, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_umin(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    value: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe { emit_atomic_rmw(builder, AtomicRmwOp::Umin, addr, value, align) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_atomic_cas(
    builder: *mut CraneliftBuilder,
    addr: CraneliftValue,
    expected: CraneliftValue,
    desired: CraneliftValue,
    align: u8,
) -> CraneliftValue {
    unsafe {
        let ty = builder_ref(builder)
            .func
            .dfg
            .value_type(Value::from_u32(expected));

        builder_mut(builder)
            .ins()
            .atomic_cas(
                mem_flags_for_align(align, ty.bytes() as u8),
                Value::from_u32(addr),
                Value::from_u32(expected),
                Value::from_u32(desired),
            )
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_br(
    builder: *mut CraneliftBuilder,
    block: CraneliftBlock,
    values: *const CraneliftValue,
    num_values: usize,
) {
    unsafe {
        let args = block_args(values, num_values);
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
    true_values: *const CraneliftValue,
    num_trues: usize,
    false_values: *const CraneliftValue,
    num_falses: usize,
) {
    unsafe {
        let true_vals = block_args(true_values, num_trues);
        let false_vals = block_args(false_values, num_falses);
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
    case_values: *const u64,
    case_blocks: *const CraneliftBlock,
    num_cases: usize,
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
pub extern "C" fn cranelift_global_addr(
    builder: *mut CraneliftBuilder,
    module: *mut CraneliftModule,
    global: CraneliftGlobal,
) -> CraneliftValue {
    unsafe {
        let module = &mut *module;
        let pointer_type = module
            .module
            .as_ref()
            .unwrap()
            .target_config()
            .pointer_type();
        let gv = module
            .module
            .as_mut()
            .unwrap()
            .declare_data_in_func(DataId::from_u32(global), builder_mut(builder).func);
        builder_mut(builder)
            .ins()
            .symbol_value(pointer_type, gv)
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
unsafe fn emit_binop_overflow<F>(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    overflow: *mut CraneliftValue,
    emit: F,
) -> CraneliftValue
where
    F: FnOnce(&mut CraneliftBuilder, Value, Value) -> (Value, Value),
{
    let (sum, overflow_value) = emit(
        unsafe { builder_mut(builder) },
        Value::from_u32(lhs),
        Value::from_u32(rhs),
    );
    unsafe {
        *overflow = overflow_value.as_u32();
    }
    sum.as_u32()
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
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().iadd_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_band_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().band_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bor_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().bor_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bxor_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().bxor_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ishl_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().ishl_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ushr_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().ushr_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sshr_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().sshr_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_rotl_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().rotl_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_rotr_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().rotr_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sdiv_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().sdiv_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_srem_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().srem_imm_s(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_udiv_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().udiv_imm_u(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_urem_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().urem_imm_u(l, i)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sadd_overflow(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    overflow: *mut CraneliftValue,
) -> CraneliftValue {
    unsafe {
        emit_binop_overflow(builder, lhs, rhs, overflow, |b, l, r| {
            b.ins().sadd_overflow(l, r)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_uadd_overflow(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    overflow: *mut CraneliftValue,
) -> CraneliftValue {
    unsafe {
        emit_binop_overflow(builder, lhs, rhs, overflow, |b, l, r| {
            b.ins().uadd_overflow(l, r)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ssub_overflow(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    overflow: *mut CraneliftValue,
) -> CraneliftValue {
    unsafe {
        emit_binop_overflow(builder, lhs, rhs, overflow, |b, l, r| {
            b.ins().ssub_overflow(l, r)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_usub_overflow(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    overflow: *mut CraneliftValue,
) -> CraneliftValue {
    unsafe {
        emit_binop_overflow(builder, lhs, rhs, overflow, |b, l, r| {
            b.ins().usub_overflow(l, r)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_smul_overflow(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    overflow: *mut CraneliftValue,
) -> CraneliftValue {
    unsafe {
        emit_binop_overflow(builder, lhs, rhs, overflow, |b, l, r| {
            b.ins().smul_overflow(l, r)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_umul_overflow(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    overflow: *mut CraneliftValue,
) -> CraneliftValue {
    unsafe {
        emit_binop_overflow(builder, lhs, rhs, overflow, |b, l, r| {
            b.ins().umul_overflow(l, r)
        })
    }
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
pub extern "C" fn cranelift_swiden_low(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .swiden_low(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_uwiden_low(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .uwiden_low(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_scalar_to_vector(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .scalar_to_vector(target_type.into(), Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_iabs(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .iabs(Value::from_u32(val))
            .as_u32()
    }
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
    unsafe { emit_binop_imm(builder, lhs, imm, |b, l, i| b.ins().imul_imm_s(l, i)) }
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
pub extern "C" fn cranelift_udiv(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().udiv(l, r)) }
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
pub extern "C" fn cranelift_urem(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().urem(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_smax(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().smax(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_smin(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().smin(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_umax(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().umax(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_umin(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().umin(l, r)) }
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
pub extern "C" fn cranelift_clz(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .clz(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ctz(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .ctz(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_popcnt(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .popcnt(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bswap(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .bswap(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_bitrev(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .bitrev(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_rotl(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    amount: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .rotl(Value::from_u32(val), Value::from_u32(amount))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_rotr(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    amount: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .rotr(Value::from_u32(val), Value::from_u32(amount))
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
pub extern "C" fn cranelift_bxor(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().bxor(l, r)) }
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
pub extern "C" fn cranelift_ushr(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().ushr(l, r)) }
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
pub extern "C" fn cranelift_fabs(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .fabs(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fceil(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .ceil(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ffloor(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .floor(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_ftrunc(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .trunc(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fnearest(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .nearest(Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_sqrt(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .sqrt(Value::from_u32(val))
            .as_u32()
    }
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
pub extern "C" fn cranelift_fma(
    builder: *mut CraneliftBuilder,
    value: CraneliftValue,
    mul: CraneliftValue,
    add: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .fma(
                Value::from_u32(value),
                Value::from_u32(mul),
                Value::from_u32(add),
            )
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcopysign(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().fcopysign(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fmax(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().fmax(l, r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fmin(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_binop(builder, lhs, rhs, |b, l, r| b.ins().fmin(l, r)) }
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
pub extern "C" fn cranelift_splat(
    builder: *mut CraneliftBuilder,
    val: CraneliftValue,
    target_type: CraneliftType,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .splat(target_type.into(), Value::from_u32(val))
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_extractlane(
    builder: *mut CraneliftBuilder,
    vector: CraneliftValue,
    lane: u8,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .extractlane(Value::from_u32(vector), lane)
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_insertlane(
    builder: *mut CraneliftBuilder,
    vector: CraneliftValue,
    value: CraneliftValue,
    lane: u8,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .insertlane(Value::from_u32(vector), Value::from_u32(value), lane)
            .as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_shuffle(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
    mask: *const u8,
) -> CraneliftValue {
    unsafe {
        let lhs = Value::from_u32(lhs);
        let ty = builder_ref(builder).func.dfg.value_type(lhs);
        let data = std::slice::from_raw_parts(mask, ty.bytes() as usize);
        let mask = builder_mut(builder).func.dfg.immediates.push(data.into());
        builder_mut(builder)
            .ins()
            .shuffle(lhs, Value::from_u32(rhs), mask)
            .as_u32()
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
pub extern "C" fn cranelift_bitselect(
    builder: *mut CraneliftBuilder,
    cond: CraneliftValue,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe {
        builder_mut(builder)
            .ins()
            .bitselect(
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
            types::I8X2 => CraneliftType::I8X2,
            types::I8X4 => CraneliftType::I8X4,
            types::I16X2 => CraneliftType::I16X2,
            types::F16X2 => CraneliftType::F16X2,
            types::I8X8 => CraneliftType::I8X8,
            types::I16X4 => CraneliftType::I16X4,
            types::I32X2 => CraneliftType::I32X2,
            types::F16X4 => CraneliftType::F16X4,
            types::F32X2 => CraneliftType::F32X2,
            types::I8X16 => CraneliftType::I8X16,
            types::I16X8 => CraneliftType::I16X8,
            types::I32X4 => CraneliftType::I32X4,
            types::I64X2 => CraneliftType::I64X2,
            types::F16X8 => CraneliftType::F16X8,
            types::F32X4 => CraneliftType::F32X4,
            types::F64X2 => CraneliftType::F64X2,
            types::I8X32 => CraneliftType::I8X32,
            types::I16X16 => CraneliftType::I16X16,
            types::I32X8 => CraneliftType::I32X8,
            types::I64X4 => CraneliftType::I64X4,
            types::I128X2 => CraneliftType::I128X2,
            types::F16X16 => CraneliftType::F16X16,
            types::F32X8 => CraneliftType::F32X8,
            types::F64X4 => CraneliftType::F64X4,
            types::F128X2 => CraneliftType::F128X2,
            types::I8X64 => CraneliftType::I8X64,
            types::I16X32 => CraneliftType::I16X32,
            types::I32X16 => CraneliftType::I32X16,
            types::I64X8 => CraneliftType::I64X8,
            types::I128X4 => CraneliftType::I128X4,
            types::F16X32 => CraneliftType::F16X32,
            types::F32X16 => CraneliftType::F32X16,
            types::F64X8 => CraneliftType::F64X8,
            types::F128X4 => CraneliftType::F128X4,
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
pub extern "C" fn cranelift_finalize(builder: *mut CraneliftBuilder, module: *mut CraneliftModule) {
    unsafe {
        let mut builder = *Box::from_raw(builder);
        builder.seal_all_blocks();
        let config = (*module).module.as_ref().unwrap().target_config();
        builder.finalize(config);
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
            let exact_global_names = std::mem::take(&mut module.exact_global_names);
            let exact_function_names = std::mem::take(&mut module.exact_function_names);
            let mut product = obj_module.finish();
            for (data_id, name) in exact_global_names {
                let symbol = product.data_symbol(data_id);
                product.object.symbol_mut(symbol).name = name;
            }
            for (func_id, name) in exact_function_names {
                let symbol = product.function_symbol(func_id);
                product.object.symbol_mut(symbol).name = name;
            }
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
            .unwrap();

        if !module
            .exact_function_names
            .iter()
            .any(|(func_id, _)| *func_id == func)
        {
            module
                .exact_function_names
                .push((func, func_name.as_bytes().to_vec()));
        }

        func.as_u32()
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
pub extern "C" fn cranelift_define_function_bytes(
    module: *mut CraneliftModule,
    sig: *const CraneliftSignature,
    bytes: *const u8,
    num_bytes: usize,
    relocs: *const CraneliftFunctionReloc,
    num_relocs: usize,
) -> CraneliftFunction {
    unsafe {
        let module = (*module).module.as_mut().unwrap();
        let func = module.declare_anonymous_function(&*sig).unwrap();
        let bytes = std::slice::from_raw_parts(bytes, num_bytes);
        let relocs: Vec<_> = std::slice::from_raw_parts(relocs, num_relocs)
            .iter()
            .map(|reloc| ModuleReloc {
                offset: reloc.offset,
                kind: match reloc.kind {
                    CraneliftRelocKind::X86CallPLTRel4 => Reloc::X86CallPLTRel4,
                },
                name: ModuleRelocTarget::user(0, reloc.function),
                addend: reloc.addend,
            })
            .collect();

        module
            .define_function_bytes(func, 1, bytes, &relocs)
            .unwrap();

        func.as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_declare_global(
    module: *mut CraneliftModule,
    name: *const c_char,
    linkage: CraneliftLinkage,
    readonly: bool,
) -> CraneliftGlobal {
    unsafe {
        let module = &mut *module;
        let name_str = CStr::from_ptr(name).to_string_lossy().into_owned();

        let linkage: Linkage = linkage.into();
        let data_id = module
            .module
            .as_mut()
            .unwrap()
            .declare_data(&name_str, linkage, !readonly, false)
            .unwrap();

        if !module
            .exact_global_names
            .iter()
            .any(|(id, _)| *id == data_id)
        {
            module
                .exact_global_names
                .push((data_id, name_str.as_bytes().to_vec()));
        }

        data_id.as_u32()
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_data_create(num_bytes: usize, alignment: usize) -> *mut CraneliftData {
    let mut desc = cranelift_module::DataDescription::new();
    desc.set_align(alignment as u64);

    Box::into_raw(Box::new(CraneliftData {
        desc,
        contents: vec![0u8; num_bytes],
    }))
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_data_write(
    data: *mut CraneliftData,
    offset: usize,
    bytes: *const u8,
    num_bytes: usize,
) {
    if num_bytes == 0 {
        return;
    }

    unsafe {
        let data = &mut *data;
        let end = offset.checked_add(num_bytes).unwrap();
        let src = std::slice::from_raw_parts(bytes, num_bytes);
        data.contents[offset..end].copy_from_slice(src);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_data_write_global_addr(
    module: *mut CraneliftModule,
    data: *mut CraneliftData,
    offset: usize,
    global: CraneliftGlobal,
    addend: i64,
) {
    unsafe {
        let module = &mut *module;
        let data = &mut *data;

        let module_obj = module.module.as_mut().unwrap();
        let gv = module_obj.declare_data_in_data(DataId::from_u32(global), &mut data.desc);
        data.desc.write_data_addr(offset as u32, gv, addend);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_data_write_function_addr(
    module: *mut CraneliftModule,
    data: *mut CraneliftData,
    offset: usize,
    func: CraneliftFunction,
) {
    unsafe {
        let module = &mut *module;
        let data = &mut *data;

        let module_obj = module.module.as_mut().unwrap();
        let fv = module_obj.declare_func_in_data(FuncId::from_u32(func), &mut data.desc);
        data.desc.write_function_addr(offset as u32, fv);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_global_init(
    module: *mut CraneliftModule,
    global: CraneliftGlobal,
    data: *mut CraneliftData,
) {
    unsafe {
        let module = &mut *module;
        let data = *Box::from_raw(data);

        let mut desc = data.desc;
        desc.define(data.contents.into_boxed_slice());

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
    args: *const CraneliftValue,
    arg_count: usize,
    results: *mut CraneliftValue,
) -> usize {
    unsafe {
        let module = &mut *module;
        let arg_slice = std::slice::from_raw_parts(args, arg_count);
        let module_obj = module.module.as_mut().unwrap();
        let func_ref =
            module_obj.declare_func_in_func(FuncId::from_u32(func), builder_mut(builder).func);
        builder_mut(builder).func.dfg.ext_funcs[func_ref].colocated = true;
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
pub extern "C" fn cranelift_call_with_signature(
    builder: *mut CraneliftBuilder,
    module: *mut CraneliftModule,
    sig: *mut CraneliftSignature,
    func: CraneliftFunction,
    args: *const CraneliftValue,
    arg_count: usize,
    results: *mut CraneliftValue,
) -> usize {
    unsafe {
        let module = &mut *module;
        let arg_slice = std::slice::from_raw_parts(args, arg_count);
        let signature = *Box::from_raw(sig);
        let sig_ref = builder_mut(builder).import_signature(signature);
        let module_obj = module.module.as_mut().unwrap();
        let func_ref =
            module_obj.declare_func_in_func(FuncId::from_u32(func), builder_mut(builder).func);

        let ext_func = &mut builder_mut(builder).func.dfg.ext_funcs[func_ref];
        ext_func.colocated = true;
        ext_func.signature = sig_ref;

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
    sig: *mut CraneliftSignature,
    func_addr: CraneliftValue,
    args: *const CraneliftValue,
    arg_count: usize,
    results: *mut CraneliftValue,
) -> usize {
    unsafe {
        let arg_slice = std::slice::from_raw_parts(args, arg_count);

        let signature = *Box::from_raw(sig);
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
pub extern "C" fn cranelift_fcmp_ord(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::Ordered) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_fcmp_uno(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_fcmp(builder, lhs, rhs, FloatCC::Unordered) }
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

#[inline]
unsafe fn emit_icmp_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
    cc: IntCC,
    signed: bool,
) -> CraneliftValue {
    unsafe {
        let builder = builder_mut(builder);
        let lhs = Value::from_u32(lhs);
        if signed {
            builder.ins().icmp_imm_s(cc, lhs, imm).as_u32()
        } else {
            builder.ins().icmp_imm_u(cc, lhs, imm).as_u32()
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_eq_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::Equal, true) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ne_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::NotEqual, true) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sgt_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::SignedGreaterThan, true) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sge_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::SignedGreaterThanOrEqual, true) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_slt_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::SignedLessThan, true) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_sle_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::SignedLessThanOrEqual, true) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ugt_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::UnsignedGreaterThan, false) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_uge_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::UnsignedGreaterThanOrEqual, false) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ult_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::UnsignedLessThan, false) }
}

#[unsafe(no_mangle)]
pub extern "C" fn cranelift_icmp_ule_imm(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    imm: i64,
) -> CraneliftValue {
    unsafe { emit_icmp_imm(builder, lhs, imm, IntCC::UnsignedLessThanOrEqual, false) }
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
pub extern "C" fn cranelift_icmp_ne(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::NotEqual) }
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
pub extern "C" fn cranelift_icmp_sge(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::SignedGreaterThanOrEqual) }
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
pub extern "C" fn cranelift_icmp_sle(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::SignedLessThanOrEqual) }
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
pub extern "C" fn cranelift_icmp_uge(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::UnsignedGreaterThanOrEqual) }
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
pub extern "C" fn cranelift_icmp_ule(
    builder: *mut CraneliftBuilder,
    lhs: CraneliftValue,
    rhs: CraneliftValue,
) -> CraneliftValue {
    unsafe { emit_icmp(builder, lhs, rhs, IntCC::UnsignedLessThanOrEqual) }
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
            .bitcast(
                ty.into(),
                MemFlagsData::new().with_endianness(Endianness::Little),
                Value::from_u32(val),
            )
            .as_u32()
    }
}
