#![allow(clippy::missing_safety_doc)]

use cranelift_codegen::Context;
use cranelift_codegen::binemit::Reloc;
use cranelift_codegen::ir::condcodes::{FloatCC, IntCC};
use cranelift_codegen::ir::immediates::Ieee16;
use cranelift_codegen::ir::{
    AbiParam, ArgumentExtension, ArgumentPurpose, AtomicRmwOp, Block, BlockArg, Constant,
    ConstantData, DynamicStackSlot, DynamicStackSlotData, DynamicType, DynamicTypeData, Endianness,
    ExceptionTable, ExtFuncData, ExternalName, FuncRef, Function, GlobalValue, GlobalValueData,
    Immediate, Inst, InstBuilder, JumpTable, JumpTableData, MemFlags, MemFlagsData, SigRef,
    Signature, StackSlot, StackSlotData, StackSlotKind, TrapCode, Type, UserExternalName,
    UserExternalNameRef, Value, types,
};
use cranelift_codegen::isa::{self, TargetFrontendConfig};
use cranelift_codegen::settings::{self, Configurable};
use cranelift_frontend::{FunctionBuilder, FunctionBuilderContext};
use cranelift_module::{
    DataDescription, DataId, FuncId, Linkage, Module, ModuleReloc, ModuleRelocTarget,
    default_libcall_names,
};
use cranelift_object::object::macho::{self, Platform, Version};
use cranelift_object::object::write::MachOBuildVersion;
use cranelift_object::{ObjectBuilder, ObjectModule, ObjectProduct};

use std::ffi::{CStr, CString};
use std::num::NonZeroU8;
use std::os::raw::c_char;

pub type CraneliftBlock = u32;
pub type CraneliftConstant = u32;
pub type CraneliftDataId = u32;
pub type CraneliftDynamicStackSlot = u32;
pub type CraneliftDynamicType = u32;
pub type CraneliftExceptionTable = u32;
pub type CraneliftFuncId = u32;
pub type CraneliftFuncRef = u32;
pub type CraneliftGlobalValue = u32;
pub type CraneliftImmediate = u32;
pub type CraneliftInst = u32;
pub type CraneliftJumpTable = u32;
pub type CraneliftMemFlags = u32;
pub type CraneliftSigRef = u32;
pub type CraneliftStackSlot = u32;
pub type CraneliftUserExternalNameRef = u32;
pub type CraneliftValue = u32;

#[repr(u32)]
pub enum CraneliftType {
    I8 = 0x74,
    I16 = 0x75,
    I32 = 0x76,
    I64 = 0x77,
    I128 = 0x78,
    F16 = 0x79,
    F32 = 0x7a,
    F64 = 0x7b,
    F128 = 0x7c,
    I8X2 = 0x84,
    I16X2 = 0x85,
    I32X2 = 0x86,
    I64X2 = 0x87,
    I128X2 = 0x88,
    F16X2 = 0x89,
    F32X2 = 0x8a,
    F64X2 = 0x8b,
    F128X2 = 0x8c,
    I8X4 = 0x94,
    I16X4 = 0x95,
    I32X4 = 0x96,
    I64X4 = 0x97,
    I128X4 = 0x98,
    F16X4 = 0x99,
    F32X4 = 0x9a,
    F64X4 = 0x9b,
    F128X4 = 0x9c,
    I8X8 = 0xa4,
    I16X8 = 0xa5,
    I32X8 = 0xa6,
    I64X8 = 0xa7,
    F16X8 = 0xa9,
    F32X8 = 0xaa,
    F64X8 = 0xab,
    I8X16 = 0xb4,
    I16X16 = 0xb5,
    I32X16 = 0xb6,
    F16X16 = 0xb9,
    F32X16 = 0xba,
    I8X32 = 0xc4,
    I16X32 = 0xc5,
    F16X32 = 0xc9,
    I8X64 = 0xd4,
    I8X2XN = 0x104,
    I16X2XN = 0x105,
    I32X2XN = 0x106,
    I64X2XN = 0x107,
    I128X2XN = 0x108,
    F16X2XN = 0x109,
    F32X2XN = 0x10a,
    F64X2XN = 0x10b,
    F128X2XN = 0x10c,
    I8X4XN = 0x114,
    I16X4XN = 0x115,
    I32X4XN = 0x116,
    I64X4XN = 0x117,
    I128X4XN = 0x118,
    F16X4XN = 0x119,
    F32X4XN = 0x11a,
    F64X4XN = 0x11b,
    F128X4XN = 0x11c,
    I8X8XN = 0x124,
    I16X8XN = 0x125,
    I32X8XN = 0x126,
    I64X8XN = 0x127,
    F16X8XN = 0x129,
    F32X8XN = 0x12a,
    F64X8XN = 0x12b,
    I8X16XN = 0x134,
    I16X16XN = 0x135,
    I32X16XN = 0x136,
    F16X16XN = 0x139,
    F32X16XN = 0x13a,
    I8X32XN = 0x144,
    I16X32XN = 0x145,
    F16X32XN = 0x149,
    I8X64XN = 0x154,
}

impl From<CraneliftType> for Type {
    fn from(value: CraneliftType) -> Self {
        match value {
            CraneliftType::I8 => types::I8,
            CraneliftType::I16 => types::I16,
            CraneliftType::I32 => types::I32,
            CraneliftType::I64 => types::I64,
            CraneliftType::I128 => types::I128,
            CraneliftType::F16 => types::F16,
            CraneliftType::F32 => types::F32,
            CraneliftType::F64 => types::F64,
            CraneliftType::F128 => types::F128,
            CraneliftType::I8X2 => types::I8X2,
            CraneliftType::I16X2 => types::I16X2,
            CraneliftType::I32X2 => types::I32X2,
            CraneliftType::I64X2 => types::I64X2,
            CraneliftType::I128X2 => types::I128X2,
            CraneliftType::F16X2 => types::F16X2,
            CraneliftType::F32X2 => types::F32X2,
            CraneliftType::F64X2 => types::F64X2,
            CraneliftType::F128X2 => types::F128X2,
            CraneliftType::I8X4 => types::I8X4,
            CraneliftType::I16X4 => types::I16X4,
            CraneliftType::I32X4 => types::I32X4,
            CraneliftType::I64X4 => types::I64X4,
            CraneliftType::I128X4 => types::I128X4,
            CraneliftType::F16X4 => types::F16X4,
            CraneliftType::F32X4 => types::F32X4,
            CraneliftType::F64X4 => types::F64X4,
            CraneliftType::F128X4 => types::F128X4,
            CraneliftType::I8X8 => types::I8X8,
            CraneliftType::I16X8 => types::I16X8,
            CraneliftType::I32X8 => types::I32X8,
            CraneliftType::I64X8 => types::I64X8,
            CraneliftType::F16X8 => types::F16X8,
            CraneliftType::F32X8 => types::F32X8,
            CraneliftType::F64X8 => types::F64X8,
            CraneliftType::I8X16 => types::I8X16,
            CraneliftType::I16X16 => types::I16X16,
            CraneliftType::I32X16 => types::I32X16,
            CraneliftType::F16X16 => types::F16X16,
            CraneliftType::F32X16 => types::F32X16,
            CraneliftType::I8X32 => types::I8X32,
            CraneliftType::I16X32 => types::I16X32,
            CraneliftType::F16X32 => types::F16X32,
            CraneliftType::I8X64 => types::I8X64,
            CraneliftType::I8X2XN => types::I8X2XN,
            CraneliftType::I16X2XN => types::I16X2XN,
            CraneliftType::I32X2XN => types::I32X2XN,
            CraneliftType::I64X2XN => types::I64X2XN,
            CraneliftType::I128X2XN => types::I128X2XN,
            CraneliftType::F16X2XN => types::F16X2XN,
            CraneliftType::F32X2XN => types::F32X2XN,
            CraneliftType::F64X2XN => types::F64X2XN,
            CraneliftType::F128X2XN => types::F128X2XN,
            CraneliftType::I8X4XN => types::I8X4XN,
            CraneliftType::I16X4XN => types::I16X4XN,
            CraneliftType::I32X4XN => types::I32X4XN,
            CraneliftType::I64X4XN => types::I64X4XN,
            CraneliftType::I128X4XN => types::I128X4XN,
            CraneliftType::F16X4XN => types::F16X4XN,
            CraneliftType::F32X4XN => types::F32X4XN,
            CraneliftType::F64X4XN => types::F64X4XN,
            CraneliftType::F128X4XN => types::F128X4XN,
            CraneliftType::I8X8XN => types::I8X8XN,
            CraneliftType::I16X8XN => types::I16X8XN,
            CraneliftType::I32X8XN => types::I32X8XN,
            CraneliftType::I64X8XN => types::I64X8XN,
            CraneliftType::F16X8XN => types::F16X8XN,
            CraneliftType::F32X8XN => types::F32X8XN,
            CraneliftType::F64X8XN => types::F64X8XN,
            CraneliftType::I8X16XN => types::I8X16XN,
            CraneliftType::I16X16XN => types::I16X16XN,
            CraneliftType::I32X16XN => types::I32X16XN,
            CraneliftType::F16X16XN => types::F16X16XN,
            CraneliftType::F32X16XN => types::F32X16XN,
            CraneliftType::I8X32XN => types::I8X32XN,
            CraneliftType::I16X32XN => types::I16X32XN,
            CraneliftType::F16X32XN => types::F16X32XN,
            CraneliftType::I8X64XN => types::I8X64XN,
        }
    }
}

#[repr(u32)]
pub enum CraneliftLinkage {
    Import = 0,
    Local = 1,
    Preemptible = 2,
    Hidden = 3,
    Export = 4,
}

impl From<CraneliftLinkage> for Linkage {
    fn from(value: CraneliftLinkage) -> Self {
        match value {
            CraneliftLinkage::Import => Linkage::Import,
            CraneliftLinkage::Local => Linkage::Local,
            CraneliftLinkage::Preemptible => Linkage::Preemptible,
            CraneliftLinkage::Hidden => Linkage::Hidden,
            CraneliftLinkage::Export => Linkage::Export,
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
    fn from(value: CraneliftArgumentExtension) -> Self {
        match value {
            CraneliftArgumentExtension::None => ArgumentExtension::None,
            CraneliftArgumentExtension::Uext => ArgumentExtension::Uext,
            CraneliftArgumentExtension::Sext => ArgumentExtension::Sext,
        }
    }
}

#[repr(u32)]
pub enum CraneliftEndianness {
    Little = 0,
    Big = 1,
}

impl From<CraneliftEndianness> for Endianness {
    fn from(value: CraneliftEndianness) -> Self {
        match value {
            CraneliftEndianness::Little => Endianness::Little,
            CraneliftEndianness::Big => Endianness::Big,
        }
    }
}

#[repr(u32)]
pub enum CraneliftAtomicRmwOp {
    Add = 0,
    Sub = 1,
    And = 2,
    Nand = 3,
    Or = 4,
    Xor = 5,
    Xchg = 6,
    Umin = 7,
    Umax = 8,
    Smin = 9,
    Smax = 10,
}

impl From<CraneliftAtomicRmwOp> for AtomicRmwOp {
    fn from(value: CraneliftAtomicRmwOp) -> Self {
        match value {
            CraneliftAtomicRmwOp::Add => AtomicRmwOp::Add,
            CraneliftAtomicRmwOp::Sub => AtomicRmwOp::Sub,
            CraneliftAtomicRmwOp::And => AtomicRmwOp::And,
            CraneliftAtomicRmwOp::Nand => AtomicRmwOp::Nand,
            CraneliftAtomicRmwOp::Or => AtomicRmwOp::Or,
            CraneliftAtomicRmwOp::Xor => AtomicRmwOp::Xor,
            CraneliftAtomicRmwOp::Xchg => AtomicRmwOp::Xchg,
            CraneliftAtomicRmwOp::Umin => AtomicRmwOp::Umin,
            CraneliftAtomicRmwOp::Umax => AtomicRmwOp::Umax,
            CraneliftAtomicRmwOp::Smin => AtomicRmwOp::Smin,
            CraneliftAtomicRmwOp::Smax => AtomicRmwOp::Smax,
        }
    }
}

#[repr(u32)]
pub enum CraneliftIntCC {
    Equal = 0,
    NotEqual = 1,
    SignedLessThan = 2,
    SignedGreaterThanOrEqual = 3,
    SignedGreaterThan = 4,
    SignedLessThanOrEqual = 5,
    UnsignedLessThan = 6,
    UnsignedGreaterThanOrEqual = 7,
    UnsignedGreaterThan = 8,
    UnsignedLessThanOrEqual = 9,
}

impl From<CraneliftIntCC> for IntCC {
    fn from(value: CraneliftIntCC) -> Self {
        match value {
            CraneliftIntCC::Equal => IntCC::Equal,
            CraneliftIntCC::NotEqual => IntCC::NotEqual,
            CraneliftIntCC::SignedLessThan => IntCC::SignedLessThan,
            CraneliftIntCC::SignedGreaterThanOrEqual => IntCC::SignedGreaterThanOrEqual,
            CraneliftIntCC::SignedGreaterThan => IntCC::SignedGreaterThan,
            CraneliftIntCC::SignedLessThanOrEqual => IntCC::SignedLessThanOrEqual,
            CraneliftIntCC::UnsignedLessThan => IntCC::UnsignedLessThan,
            CraneliftIntCC::UnsignedGreaterThanOrEqual => IntCC::UnsignedGreaterThanOrEqual,
            CraneliftIntCC::UnsignedGreaterThan => IntCC::UnsignedGreaterThan,
            CraneliftIntCC::UnsignedLessThanOrEqual => IntCC::UnsignedLessThanOrEqual,
        }
    }
}

#[repr(u32)]
pub enum CraneliftFloatCC {
    Ordered = 0,
    Unordered = 1,
    Equal = 2,
    NotEqual = 3,
    OrderedNotEqual = 4,
    UnorderedOrEqual = 5,
    LessThan = 6,
    LessThanOrEqual = 7,
    GreaterThan = 8,
    GreaterThanOrEqual = 9,
    UnorderedOrLessThan = 10,
    UnorderedOrLessThanOrEqual = 11,
    UnorderedOrGreaterThan = 12,
    UnorderedOrGreaterThanOrEqual = 13,
}

impl From<CraneliftFloatCC> for FloatCC {
    fn from(value: CraneliftFloatCC) -> Self {
        match value {
            CraneliftFloatCC::Ordered => FloatCC::Ordered,
            CraneliftFloatCC::Unordered => FloatCC::Unordered,
            CraneliftFloatCC::Equal => FloatCC::Equal,
            CraneliftFloatCC::NotEqual => FloatCC::NotEqual,
            CraneliftFloatCC::OrderedNotEqual => FloatCC::OrderedNotEqual,
            CraneliftFloatCC::UnorderedOrEqual => FloatCC::UnorderedOrEqual,
            CraneliftFloatCC::LessThan => FloatCC::LessThan,
            CraneliftFloatCC::LessThanOrEqual => FloatCC::LessThanOrEqual,
            CraneliftFloatCC::GreaterThan => FloatCC::GreaterThan,
            CraneliftFloatCC::GreaterThanOrEqual => FloatCC::GreaterThanOrEqual,
            CraneliftFloatCC::UnorderedOrLessThan => FloatCC::UnorderedOrLessThan,
            CraneliftFloatCC::UnorderedOrLessThanOrEqual => FloatCC::UnorderedOrLessThanOrEqual,
            CraneliftFloatCC::UnorderedOrGreaterThan => FloatCC::UnorderedOrGreaterThan,
            CraneliftFloatCC::UnorderedOrGreaterThanOrEqual => {
                FloatCC::UnorderedOrGreaterThanOrEqual
            }
        }
    }
}

#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CraneliftReloc {
    Abs4 = 0,
    Abs8 = 1,
    X86PCRel4 = 2,
    X86CallPCRel4 = 3,
    X86CallPLTRel4 = 4,
    X86GOTPCRel4 = 5,
    X86SecRel = 6,
    Arm32Call = 7,
    Arm64Call = 8,
    S390xPCRel32Dbl = 9,
    S390xPLTRel32Dbl = 10,
    ElfX86_64TlsGd = 11,
    MachOX86_64Tlv = 12,
    MachOAarch64TlsAdrPage21 = 13,
    MachOAarch64TlsAdrPageOff12 = 14,
    Aarch64TlsDescAdrPage21 = 15,
    Aarch64TlsDescLd64Lo12 = 16,
    Aarch64TlsDescAddLo12 = 17,
    Aarch64TlsDescCall = 18,
    Aarch64AdrGotPage21 = 19,
    Aarch64AdrPrelPgHi21 = 20,
    Aarch64AddAbsLo12Nc = 21,
    Aarch64Ld64GotLo12Nc = 22,
    RiscvCallPlt = 23,
    RiscvTlsGdHi20 = 24,
    RiscvPCRelLo12I = 25,
    RiscvGotHi20 = 26,
    RiscvPCRelHi20 = 27,
    S390xTlsGd64 = 28,
    S390xTlsGdCall = 29,
    PulleyPcRel = 30,
    PulleyCallIndirectHost = 31,
}

impl From<CraneliftReloc> for Reloc {
    fn from(value: CraneliftReloc) -> Self {
        match value {
            CraneliftReloc::Abs4 => Reloc::Abs4,
            CraneliftReloc::Abs8 => Reloc::Abs8,
            CraneliftReloc::X86PCRel4 => Reloc::X86PCRel4,
            CraneliftReloc::X86CallPCRel4 => Reloc::X86CallPCRel4,
            CraneliftReloc::X86CallPLTRel4 => Reloc::X86CallPLTRel4,
            CraneliftReloc::X86GOTPCRel4 => Reloc::X86GOTPCRel4,
            CraneliftReloc::X86SecRel => Reloc::X86SecRel,
            CraneliftReloc::Arm32Call => Reloc::Arm32Call,
            CraneliftReloc::Arm64Call => Reloc::Arm64Call,
            CraneliftReloc::S390xPCRel32Dbl => Reloc::S390xPCRel32Dbl,
            CraneliftReloc::S390xPLTRel32Dbl => Reloc::S390xPLTRel32Dbl,
            CraneliftReloc::ElfX86_64TlsGd => Reloc::ElfX86_64TlsGd,
            CraneliftReloc::MachOX86_64Tlv => Reloc::MachOX86_64Tlv,
            CraneliftReloc::MachOAarch64TlsAdrPage21 => Reloc::MachOAarch64TlsAdrPage21,
            CraneliftReloc::MachOAarch64TlsAdrPageOff12 => Reloc::MachOAarch64TlsAdrPageOff12,
            CraneliftReloc::Aarch64TlsDescAdrPage21 => Reloc::Aarch64TlsDescAdrPage21,
            CraneliftReloc::Aarch64TlsDescLd64Lo12 => Reloc::Aarch64TlsDescLd64Lo12,
            CraneliftReloc::Aarch64TlsDescAddLo12 => Reloc::Aarch64TlsDescAddLo12,
            CraneliftReloc::Aarch64TlsDescCall => Reloc::Aarch64TlsDescCall,
            CraneliftReloc::Aarch64AdrGotPage21 => Reloc::Aarch64AdrGotPage21,
            CraneliftReloc::Aarch64AdrPrelPgHi21 => Reloc::Aarch64AdrPrelPgHi21,
            CraneliftReloc::Aarch64AddAbsLo12Nc => Reloc::Aarch64AddAbsLo12Nc,
            CraneliftReloc::Aarch64Ld64GotLo12Nc => Reloc::Aarch64Ld64GotLo12Nc,
            CraneliftReloc::RiscvCallPlt => Reloc::RiscvCallPlt,
            CraneliftReloc::RiscvTlsGdHi20 => Reloc::RiscvTlsGdHi20,
            CraneliftReloc::RiscvPCRelLo12I => Reloc::RiscvPCRelLo12I,
            CraneliftReloc::RiscvGotHi20 => Reloc::RiscvGotHi20,
            CraneliftReloc::RiscvPCRelHi20 => Reloc::RiscvPCRelHi20,
            CraneliftReloc::S390xTlsGd64 => Reloc::S390xTlsGd64,
            CraneliftReloc::S390xTlsGdCall => Reloc::S390xTlsGdCall,
            CraneliftReloc::PulleyPcRel => Reloc::PulleyPcRel,
            CraneliftReloc::PulleyCallIndirectHost => Reloc::PulleyCallIndirectHost,
        }
    }
}

#[repr(u32)]
pub enum CraneliftMachOPlatform {
    Unknown = 0,
    Macos = 1,
    Ios = 2,
    Tvos = 3,
    Watchos = 4,
    Bridgeos = 5,
    Maccatalyst = 6,
    Iossimulator = 7,
    Tvossimulator = 8,
    Watchossimulator = 9,
    Driverkit = 10,
    Visionos = 11,
    Visionossimulator = 12,
    Firmware = 13,
    Sepos = 14,
    MacosExclavecore = 15,
    MacosExclavekit = 16,
    IosExclavecore = 17,
    IosExclavekit = 18,
    TvosExclavecore = 19,
    TvosExclavekit = 20,
    WatchosExclavecore = 21,
    WatchosExclavekit = 22,
    VisionosExclavecore = 23,
    VisionosExclavekit = 24,
    Any = 0xFFFFFFFF,
}

impl From<CraneliftMachOPlatform> for Platform {
    fn from(value: CraneliftMachOPlatform) -> Self {
        match value {
            CraneliftMachOPlatform::Unknown => macho::PLATFORM_UNKNOWN,
            CraneliftMachOPlatform::Macos => macho::PLATFORM_MACOS,
            CraneliftMachOPlatform::Ios => macho::PLATFORM_IOS,
            CraneliftMachOPlatform::Tvos => macho::PLATFORM_TVOS,
            CraneliftMachOPlatform::Watchos => macho::PLATFORM_WATCHOS,
            CraneliftMachOPlatform::Bridgeos => macho::PLATFORM_BRIDGEOS,
            CraneliftMachOPlatform::Maccatalyst => macho::PLATFORM_MACCATALYST,
            CraneliftMachOPlatform::Iossimulator => macho::PLATFORM_IOSSIMULATOR,
            CraneliftMachOPlatform::Tvossimulator => macho::PLATFORM_TVOSSIMULATOR,
            CraneliftMachOPlatform::Watchossimulator => macho::PLATFORM_WATCHOSSIMULATOR,
            CraneliftMachOPlatform::Driverkit => macho::PLATFORM_DRIVERKIT,
            CraneliftMachOPlatform::Visionos => macho::PLATFORM_VISIONOS,
            CraneliftMachOPlatform::Visionossimulator => macho::PLATFORM_VISIONOSSIMULATOR,
            CraneliftMachOPlatform::Firmware => macho::PLATFORM_FIRMWARE,
            CraneliftMachOPlatform::Sepos => macho::PLATFORM_SEPOS,
            CraneliftMachOPlatform::MacosExclavecore => macho::PLATFORM_MACOS_EXCLAVECORE,
            CraneliftMachOPlatform::MacosExclavekit => macho::PLATFORM_MACOS_EXCLAVEKIT,
            CraneliftMachOPlatform::IosExclavecore => macho::PLATFORM_IOS_EXCLAVECORE,
            CraneliftMachOPlatform::IosExclavekit => macho::PLATFORM_IOS_EXCLAVEKIT,
            CraneliftMachOPlatform::TvosExclavecore => macho::PLATFORM_TVOS_EXCLAVECORE,
            CraneliftMachOPlatform::TvosExclavekit => macho::PLATFORM_TVOS_EXCLAVEKIT,
            CraneliftMachOPlatform::WatchosExclavecore => macho::PLATFORM_WATCHOS_EXCLAVECORE,
            CraneliftMachOPlatform::WatchosExclavekit => macho::PLATFORM_WATCHOS_EXCLAVEKIT,
            CraneliftMachOPlatform::VisionosExclavecore => macho::PLATFORM_VISIONOS_EXCLAVECORE,
            CraneliftMachOPlatform::VisionosExclavekit => macho::PLATFORM_VISIONOS_EXCLAVEKIT,
            CraneliftMachOPlatform::Any => macho::PLATFORM_ANY,
        }
    }
}

#[repr(C)]
pub struct CraneliftModuleReloc {
    offset: u32,
    kind: CraneliftReloc,
    namespace: u32,
    index: u32,
    addend: i64,
}

unsafe fn slice<'a, T>(ptr: *const T, len: usize) -> &'a [T] {
    if len == 0 {
        return &[];
    }

    unsafe { std::slice::from_raw_parts(ptr, len) }
}

unsafe fn values(ptr: *const CraneliftValue, len: usize) -> Vec<Value> {
    unsafe { slice(ptr, len) }
        .iter()
        .map(|value| Value::from_u32(*value))
        .collect()
}

unsafe fn block_args(ptr: *const CraneliftValue, len: usize) -> Vec<BlockArg> {
    unsafe { slice(ptr, len) }
        .iter()
        .map(|value| BlockArg::from(Value::from_u32(*value)))
        .collect()
}

unsafe fn str<'a>(ptr: *const c_char) -> &'a str {
    unsafe { CStr::from_ptr(ptr) }.to_str().unwrap()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_settings_builder() -> *mut settings::Builder {
    Box::into_raw(Box::new(settings::builder()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_settings_builder_set(
    ctx: *mut settings::Builder,
    name: *const c_char,
    value: *const c_char,
) {
    let ctx = unsafe { &mut *ctx };
    unsafe { ctx.set(str(name), str(value)).unwrap() }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_settings_flags_new(
    builder: *mut settings::Builder,
) -> *mut settings::Flags {
    let builder = unsafe { Box::from_raw(builder) };
    Box::into_raw(Box::new(settings::Flags::new(*builder)))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_isa_lookup_by_name(name: *const c_char) -> *mut isa::Builder {
    Box::into_raw(Box::new(isa::lookup_by_name(unsafe { str(name) }).unwrap()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_isa_builder_finish(
    ctx: *mut isa::Builder,
    flags: *mut settings::Flags,
) -> *mut isa::OwnedTargetIsa {
    let ctx = unsafe { Box::from_raw(ctx) };
    let flags = unsafe { Box::from_raw(flags) };
    Box::into_raw(Box::new(ctx.finish(*flags).unwrap()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_builder_new(
    isa: *mut isa::OwnedTargetIsa,
    name: *const c_char,
) -> *mut ObjectBuilder {
    let isa = unsafe { Box::from_raw(isa) };
    let builder = ObjectBuilder::new(*isa, unsafe { str(name) }, default_libcall_names());
    Box::into_raw(Box::new(builder.unwrap()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_new(
    builder: *mut ObjectBuilder,
) -> *mut ObjectModule {
    let builder = unsafe { Box::from_raw(builder) };
    Box::into_raw(Box::new(ObjectModule::new(*builder)))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_dispose(ctx: *mut ObjectModule) {
    drop(unsafe { Box::from_raw(ctx) });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_finish(
    ctx: *mut ObjectModule,
) -> *mut ObjectProduct {
    let ctx = unsafe { Box::from_raw(ctx) };
    Box::into_raw(Box::new(ctx.finish()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_target_config(
    ctx: *mut ObjectModule,
) -> *mut TargetFrontendConfig {
    let ctx = unsafe { &mut *ctx };
    Box::into_raw(Box::new(ctx.target_config()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_target_frontend_config_dispose(ctx: *mut TargetFrontendConfig) {
    drop(unsafe { Box::from_raw(ctx) });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_make_context(
    ctx: *mut ObjectModule,
) -> *mut Context {
    let ctx = unsafe { &mut *ctx };
    Box::into_raw(Box::new(ctx.make_context()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_clear_context(
    ctx: *mut ObjectModule,
    context: *mut Context,
) {
    let ctx = unsafe { &mut *ctx };
    unsafe { ctx.clear_context(&mut *context) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_make_signature(
    ctx: *mut ObjectModule,
) -> *mut Signature {
    let ctx = unsafe { &mut *ctx };
    Box::into_raw(Box::new(ctx.make_signature()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_declare_function(
    ctx: *mut ObjectModule,
    name: *const c_char,
    linkage: CraneliftLinkage,
    signature: *mut Signature,
) -> CraneliftFuncId {
    let ctx = unsafe { &mut *ctx };
    let signature = unsafe { Box::from_raw(signature) };
    let func = unsafe { ctx.declare_function(str(name), linkage.into(), &signature) };
    func.unwrap().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_declare_anonymous_function(
    ctx: *mut ObjectModule,
    signature: *mut Signature,
) -> CraneliftFuncId {
    let ctx = unsafe { &mut *ctx };
    let signature = unsafe { Box::from_raw(signature) };
    let func = ctx.declare_anonymous_function(&signature);
    func.unwrap().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_declare_data(
    ctx: *mut ObjectModule,
    name: *const c_char,
    linkage: CraneliftLinkage,
    writable: bool,
    tls: bool,
) -> CraneliftDataId {
    let ctx = unsafe { &mut *ctx };
    let data = unsafe { ctx.declare_data(str(name), linkage.into(), writable, tls) };
    data.unwrap().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_declare_func_in_func(
    ctx: *mut ObjectModule,
    func: CraneliftFuncId,
    builder: *mut FunctionBuilder<'static>,
) -> CraneliftFuncRef {
    let ctx = unsafe { &mut *ctx };
    let func_ref = unsafe { ctx.declare_func_in_func(FuncId::from_u32(func), (*builder).func) };
    func_ref.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_declare_data_in_func(
    ctx: *mut ObjectModule,
    data: CraneliftDataId,
    builder: *mut FunctionBuilder<'static>,
) -> CraneliftGlobalValue {
    let ctx = unsafe { &mut *ctx };
    let global_value = unsafe { ctx.declare_data_in_func(DataId::from_u32(data), (*builder).func) };
    global_value.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_declare_func_in_data(
    ctx: *mut ObjectModule,
    func: CraneliftFuncId,
    description: *mut DataDescription,
) -> CraneliftFuncRef {
    let ctx = unsafe { &mut *ctx };
    let func_ref = unsafe { ctx.declare_func_in_data(FuncId::from_u32(func), &mut *description) };
    func_ref.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_declare_data_in_data(
    ctx: *mut ObjectModule,
    data: CraneliftDataId,
    description: *mut DataDescription,
) -> CraneliftGlobalValue {
    let ctx = unsafe { &mut *ctx };
    let global_value =
        unsafe { ctx.declare_data_in_data(DataId::from_u32(data), &mut *description) };
    global_value.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_define_function(
    ctx: *mut ObjectModule,
    func: CraneliftFuncId,
    context: *mut Context,
) {
    let ctx = unsafe { &mut *ctx };
    let result = unsafe { ctx.define_function(FuncId::from_u32(func), &mut *context) };
    result.unwrap();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_define_function_bytes(
    ctx: *mut ObjectModule,
    func: CraneliftFuncId,
    alignment: u64,
    bytes: *const u8,
    num_bytes: usize,
    relocs: *const CraneliftModuleReloc,
    num_relocs: usize,
) {
    let ctx = unsafe { &mut *ctx };
    let relocs: Vec<ModuleReloc> = unsafe { slice(relocs, num_relocs) }
        .iter()
        .map(|reloc| ModuleReloc {
            offset: reloc.offset,
            kind: reloc.kind.into(),
            name: ModuleRelocTarget::user(reloc.namespace, reloc.index),
            addend: reloc.addend,
        })
        .collect();

    let bytes = unsafe { slice(bytes, num_bytes) };
    let result = ctx.define_function_bytes(FuncId::from_u32(func), alignment, bytes, &relocs);
    result.unwrap();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_module_define_data(
    ctx: *mut ObjectModule,
    data: CraneliftDataId,
    description: *mut DataDescription,
) {
    let ctx = unsafe { &mut *ctx };
    let description = unsafe { Box::from_raw(description) };
    let result = ctx.define_data(DataId::from_u32(data), &description);
    result.unwrap();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_product_set_function_symbol_name(
    ctx: *mut ObjectProduct,
    func: CraneliftFuncId,
    name: *const c_char,
) {
    let ctx = unsafe { &mut *ctx };
    let symbol = ctx.function_symbol(FuncId::from_u32(func));
    ctx.object.symbol_mut(symbol).name = unsafe { CStr::from_ptr(name) }.to_bytes().to_vec();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_product_set_data_symbol_name(
    ctx: *mut ObjectProduct,
    data: CraneliftDataId,
    name: *const c_char,
) {
    let ctx = unsafe { &mut *ctx };
    let symbol = ctx.data_symbol(DataId::from_u32(data));
    ctx.object.symbol_mut(symbol).name = unsafe { CStr::from_ptr(name) }.to_bytes().to_vec();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_product_set_macho_build_version(
    ctx: *mut ObjectProduct,
    platform: CraneliftMachOPlatform,
    minos: u32,
    sdk: u32,
) {
    let ctx = unsafe { &mut *ctx };
    let mut info = MachOBuildVersion::default();
    info.platform = platform.into();
    info.minos = Version(minos);
    info.sdk = Version(sdk);
    ctx.object.set_macho_build_version(info)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_object_product_emit(
    ctx: *mut ObjectProduct,
    num_bytes: *mut usize,
) -> *mut u8 {
    let ctx = unsafe { Box::from_raw(ctx) };
    let bytes = ctx.emit().unwrap().into_boxed_slice();
    unsafe { *num_bytes = bytes.len() };
    Box::into_raw(bytes).cast()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bytes_dispose(bytes: *mut u8, num_bytes: usize) {
    drop(unsafe { Box::from_raw(std::ptr::slice_from_raw_parts_mut(bytes, num_bytes)) });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_context_dispose(ctx: *mut Context) {
    drop(unsafe { Box::from_raw(ctx) });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_context_func(ctx: *mut Context) -> *mut Function {
    let ctx = unsafe { &mut *ctx };
    &mut ctx.func
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_function_set_signature(
    ctx: *mut Function,
    signature: *mut Signature,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.signature = *unsafe { Box::from_raw(signature) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_function_display(ctx: *mut Function) -> *mut c_char {
    let ctx = unsafe { &mut *ctx };
    let text = ctx.display().to_string();
    CString::new(text).unwrap().into_raw()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_string_dispose(string: *mut c_char) {
    drop(unsafe { CString::from_raw(string) });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_signature_add_param(
    ctx: *mut Signature,
    ty: CraneliftType,
    extension: CraneliftArgumentExtension,
) {
    let ctx = unsafe { &mut *ctx };
    let param = AbiParam {
        value_type: ty.into(),
        purpose: ArgumentPurpose::Normal,
        extension: extension.into(),
    };
    ctx.params.push(param)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_signature_add_param_struct_argument(
    ctx: *mut Signature,
    ty: CraneliftType,
    size: u32,
) {
    let ctx = unsafe { &mut *ctx };
    let param = AbiParam::special(ty.into(), ArgumentPurpose::StructArgument(size));
    ctx.params.push(param)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_signature_add_param_struct_return(
    ctx: *mut Signature,
    ty: CraneliftType,
) {
    let ctx = unsafe { &mut *ctx };
    let param = AbiParam::special(ty.into(), ArgumentPurpose::StructReturn);
    ctx.params.push(param)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_signature_add_return(
    ctx: *mut Signature,
    ty: CraneliftType,
    extension: CraneliftArgumentExtension,
) {
    let ctx = unsafe { &mut *ctx };
    let param = AbiParam {
        value_type: ty.into(),
        purpose: ArgumentPurpose::Normal,
        extension: extension.into(),
    };
    ctx.returns.push(param)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_data_description_new() -> *mut DataDescription {
    Box::into_raw(Box::new(DataDescription::new()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_data_description_define_zeroinit(
    ctx: *mut DataDescription,
    size: usize,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.define_zeroinit(size)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_data_description_define(
    ctx: *mut DataDescription,
    bytes: *const u8,
    num_bytes: usize,
) {
    let ctx = unsafe { &mut *ctx };
    unsafe { ctx.define(slice(bytes, num_bytes).into()) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_data_description_set_align(
    ctx: *mut DataDescription,
    align: u64,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.set_align(align)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_data_description_write_function_addr(
    ctx: *mut DataDescription,
    offset: u32,
    func_ref: CraneliftFuncRef,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.write_function_addr(offset, FuncRef::from_u32(func_ref))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_data_description_write_data_addr(
    ctx: *mut DataDescription,
    offset: u32,
    global_value: CraneliftGlobalValue,
    addend: i64,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.write_data_addr(offset, GlobalValue::from_u32(global_value), addend)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_function_builder_context_new() -> *mut FunctionBuilderContext {
    Box::into_raw(Box::new(FunctionBuilderContext::new()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_function_builder_context_dispose(
    ctx: *mut FunctionBuilderContext,
) {
    drop(unsafe { Box::from_raw(ctx) });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_function_builder_new(
    func: *mut Function,
    context: *mut FunctionBuilderContext,
) -> *mut FunctionBuilder<'static> {
    Box::into_raw(Box::new(unsafe {
        FunctionBuilder::new(&mut *func, &mut *context)
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_create_block(
    ctx: *mut FunctionBuilder<'static>,
) -> CraneliftBlock {
    let ctx = unsafe { &mut *ctx };
    ctx.create_block().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_switch_to_block(
    ctx: *mut FunctionBuilder<'static>,
    block: CraneliftBlock,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.switch_to_block(Block::from_u32(block))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_function_builder_seal_all_blocks(
    ctx: *mut FunctionBuilder<'static>,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.seal_all_blocks()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_create_jump_table(
    ctx: *mut FunctionBuilder<'static>,
    default_block: CraneliftBlock,
    default_args: *const CraneliftValue,
    num_default_args: usize,
    blocks: *const CraneliftBlock,
    args: *const *const CraneliftValue,
    num_args: *const usize,
    num_blocks: usize,
) -> CraneliftJumpTable {
    let ctx = unsafe { &mut *ctx };
    let default_args = unsafe { block_args(default_args, num_default_args) };
    let default = ctx
        .func
        .dfg
        .block_call(Block::from_u32(default_block), &default_args);
    let blocks = unsafe { slice(blocks, num_blocks) };
    let args = unsafe { slice(args, num_blocks) };
    let num_args = unsafe { slice(num_args, num_blocks) };
    let table: Vec<_> = (0..num_blocks)
        .map(|i| {
            let block_args = unsafe { block_args(args[i], num_args[i]) };
            ctx.func
                .dfg
                .block_call(Block::from_u32(blocks[i]), &block_args)
        })
        .collect();
    ctx.create_jump_table(JumpTableData::new(default, &table))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_create_sized_stack_slot(
    ctx: *mut FunctionBuilder<'static>,
    size: u32,
    align_shift: u8,
) -> CraneliftStackSlot {
    let ctx = unsafe { &mut *ctx };
    let data = StackSlotData::new(StackSlotKind::ExplicitSlot, size, align_shift);
    ctx.create_sized_stack_slot(data).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_create_dynamic_stack_slot(
    ctx: *mut FunctionBuilder<'static>,
    dynamic_type: CraneliftDynamicType,
) -> CraneliftDynamicStackSlot {
    let ctx = unsafe { &mut *ctx };
    let dynamic_type = DynamicType::from_u32(dynamic_type);
    let data = DynamicStackSlotData::new(StackSlotKind::ExplicitDynamicSlot, dynamic_type);
    ctx.create_dynamic_stack_slot(data).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_import_signature(
    ctx: *mut FunctionBuilder<'static>,
    signature: *mut Signature,
) -> CraneliftSigRef {
    let ctx = unsafe { &mut *ctx };
    let signature = unsafe { Box::from_raw(signature) };
    ctx.import_signature(*signature).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_import_function(
    ctx: *mut FunctionBuilder<'static>,
    name: CraneliftUserExternalNameRef,
    signature: CraneliftSigRef,
    colocated: bool,
) -> CraneliftFuncRef {
    let ctx = unsafe { &mut *ctx };
    let data = ExtFuncData {
        name: ExternalName::user(UserExternalNameRef::from_u32(name)),
        signature: SigRef::from_u32(signature),
        colocated,
        patchable: false,
    };
    ctx.import_function(data).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_create_global_value_dyn_scale_target_const(
    ctx: *mut FunctionBuilder<'static>,
    vector_type: CraneliftType,
) -> CraneliftGlobalValue {
    let ctx = unsafe { &mut *ctx };
    let data = GlobalValueData::DynScaleTargetConst {
        vector_type: vector_type.into(),
    };
    ctx.create_global_value(data).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_append_block_params_for_function_params(
    ctx: *mut FunctionBuilder<'static>,
    block: CraneliftBlock,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.append_block_params_for_function_params(Block::from_u32(block))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_function_builder_finalize(
    ctx: *mut FunctionBuilder<'static>,
    config: *const TargetFrontendConfig,
) {
    let ctx = unsafe { Box::from_raw(ctx) };
    ctx.finalize(unsafe { *config });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_block_param(
    ctx: *mut FunctionBuilder<'static>,
    block: CraneliftBlock,
    index: usize,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.block_params(Block::from_u32(block))[index].as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_append_block_param(
    ctx: *mut FunctionBuilder<'static>,
    block: CraneliftBlock,
    ty: CraneliftType,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.append_block_param(Block::from_u32(block), ty.into())
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_inst_result(
    ctx: *mut FunctionBuilder<'static>,
    inst: CraneliftInst,
    index: usize,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.inst_results(Inst::from_u32(inst))[index].as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_declare_imported_user_function(
    ctx: *mut FunctionBuilder<'static>,
    namespace: u32,
    index: u32,
) -> CraneliftUserExternalNameRef {
    let ctx = unsafe { &mut *ctx };
    let name = UserExternalName { namespace, index };
    ctx.func.declare_imported_user_function(name).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ext_func_set_colocated(
    ctx: *mut FunctionBuilder<'static>,
    func_ref: CraneliftFuncRef,
    colocated: bool,
) {
    let ctx = unsafe { &mut *ctx };
    ctx.func.dfg.ext_funcs[FuncRef::from_u32(func_ref)].colocated = colocated;
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_constants_insert(
    ctx: *mut FunctionBuilder<'static>,
    bytes: *const u8,
    num_bytes: usize,
) -> CraneliftConstant {
    let data = ConstantData::from(unsafe { slice(bytes, num_bytes) });
    let ctx = unsafe { &mut *ctx };
    ctx.func.dfg.constants.insert(data).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_immediates_push(
    ctx: *mut FunctionBuilder<'static>,
    bytes: *const u8,
    num_bytes: usize,
) -> CraneliftImmediate {
    let data = ConstantData::from(unsafe { slice(bytes, num_bytes) });
    let ctx = unsafe { &mut *ctx };
    ctx.func.dfg.immediates.push(data).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_mem_flags_new(
    ctx: *mut FunctionBuilder<'static>,
) -> CraneliftMemFlags {
    let ctx = unsafe { &mut *ctx };
    let flags = MemFlagsData::new();
    ctx.func.dfg.mem_flags.insert(flags).unwrap().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_mem_flags_with_aligned(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    aligned: bool,
) -> CraneliftMemFlags {
    let ctx = unsafe { &mut *ctx };
    let set = &mut ctx.func.dfg.mem_flags;
    let flags = set[MemFlags::from_u32(flags)].with_aligned(aligned);
    set.insert(flags).unwrap().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_mem_flags_with_endianness(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    endianness: CraneliftEndianness,
) -> CraneliftMemFlags {
    let ctx = unsafe { &mut *ctx };
    let set = &mut ctx.func.dfg.mem_flags;
    let flags = set[MemFlags::from_u32(flags)].with_endianness(endianness.into());
    set.insert(flags).unwrap().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_make_dynamic_ty(
    ctx: *mut FunctionBuilder<'static>,
    base_vector_ty: CraneliftType,
    dynamic_scale: CraneliftGlobalValue,
) -> CraneliftDynamicType {
    let data = DynamicTypeData::new(base_vector_ty.into(), GlobalValue::from_u32(dynamic_scale));
    let ctx = unsafe { &mut *ctx };
    ctx.func.dfg.make_dynamic_ty(data).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_jump(
    ctx: *mut FunctionBuilder<'static>,
    block: CraneliftBlock,
    args: *const CraneliftValue,
    num_args: usize,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let args = unsafe { block_args(args, num_args) };
    ctx.ins().jump(Block::from_u32(block), &args).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_brif(
    ctx: *mut FunctionBuilder<'static>,
    c: CraneliftValue,
    block_then: CraneliftBlock,
    then_args: *const CraneliftValue,
    num_then_args: usize,
    block_else: CraneliftBlock,
    else_args: *const CraneliftValue,
    num_else_args: usize,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let then_args = unsafe { block_args(then_args, num_then_args) };
    let else_args = unsafe { block_args(else_args, num_else_args) };
    ctx.ins()
        .brif(
            Value::from_u32(c),
            Block::from_u32(block_then),
            &then_args,
            Block::from_u32(block_else),
            &else_args,
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_br_table(
    ctx: *mut FunctionBuilder<'static>,
    index: CraneliftValue,
    jump_table: CraneliftJumpTable,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let jump_table = JumpTable::from_u32(jump_table);
    ctx.ins()
        .br_table(Value::from_u32(index), jump_table)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_debugtrap(ctx: *mut FunctionBuilder<'static>) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().debugtrap().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_trap(
    ctx: *mut FunctionBuilder<'static>,
    code: u8,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .trap(TrapCode::from_raw(NonZeroU8::new(code).unwrap()))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_trapz(
    ctx: *mut FunctionBuilder<'static>,
    c: CraneliftValue,
    code: u8,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .trapz(
            Value::from_u32(c),
            TrapCode::from_raw(NonZeroU8::new(code).unwrap()),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_trapnz(
    ctx: *mut FunctionBuilder<'static>,
    c: CraneliftValue,
    code: u8,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .trapnz(
            Value::from_u32(c),
            TrapCode::from_raw(NonZeroU8::new(code).unwrap()),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_return(
    ctx: *mut FunctionBuilder<'static>,
    rvals: *const CraneliftValue,
    num_rvals: usize,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let rvals = unsafe { values(rvals, num_rvals) };
    ctx.ins().return_(&rvals).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_call(
    ctx: *mut FunctionBuilder<'static>,
    func_ref: CraneliftFuncRef,
    args: *const CraneliftValue,
    num_args: usize,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let args = unsafe { values(args, num_args) };
    ctx.ins().call(FuncRef::from_u32(func_ref), &args).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_call_indirect(
    ctx: *mut FunctionBuilder<'static>,
    signature: CraneliftSigRef,
    callee: CraneliftValue,
    args: *const CraneliftValue,
    num_args: usize,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let args = unsafe { values(args, num_args) };
    let (signature, callee) = (SigRef::from_u32(signature), Value::from_u32(callee));
    ctx.ins().call_indirect(signature, callee, &args).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_return_call(
    ctx: *mut FunctionBuilder<'static>,
    func_ref: CraneliftFuncRef,
    args: *const CraneliftValue,
    num_args: usize,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let args = unsafe { values(args, num_args) };
    ctx.ins()
        .return_call(FuncRef::from_u32(func_ref), &args)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_return_call_indirect(
    ctx: *mut FunctionBuilder<'static>,
    signature: CraneliftSigRef,
    callee: CraneliftValue,
    args: *const CraneliftValue,
    num_args: usize,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let args = unsafe { values(args, num_args) };
    ctx.ins()
        .return_call_indirect(SigRef::from_u32(signature), Value::from_u32(callee), &args)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_func_addr(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    func_ref: CraneliftFuncRef,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let func_ref = FuncRef::from_u32(func_ref);
    ctx.ins().func_addr(ty.into(), func_ref).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_try_call(
    ctx: *mut FunctionBuilder<'static>,
    func_ref: CraneliftFuncRef,
    args: *const CraneliftValue,
    num_args: usize,
    exception_table: CraneliftExceptionTable,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let args = unsafe { values(args, num_args) };
    ctx.ins()
        .try_call(
            FuncRef::from_u32(func_ref),
            &args,
            ExceptionTable::from_u32(exception_table),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_try_call_indirect(
    ctx: *mut FunctionBuilder<'static>,
    callee: CraneliftValue,
    args: *const CraneliftValue,
    num_args: usize,
    exception_table: CraneliftExceptionTable,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let args = unsafe { values(args, num_args) };
    ctx.ins()
        .try_call_indirect(
            Value::from_u32(callee),
            &args,
            ExceptionTable::from_u32(exception_table),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_interrupt_poll(
    ctx: *mut FunctionBuilder<'static>,
    load_ptr: CraneliftValue,
    context: CraneliftValue,
    code: u8,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .interrupt_poll(
            Value::from_u32(load_ptr),
            Value::from_u32(context),
            TrapCode::from_raw(NonZeroU8::new(code).unwrap()),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_splat(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().splat(ty.into(), Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_swizzle(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .swizzle(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_x86_pshufb(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .x86_pshufb(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_insertlane(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    idx: u8,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (x, y) = (Value::from_u32(x), Value::from_u32(y));
    ctx.ins().insertlane(x, y, idx).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_extractlane(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    idx: u8,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().extractlane(Value::from_u32(x), idx).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_smin(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .smin(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_umin(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .umin(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_smax(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .smax(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_umax(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .umax(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_avg_round(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .avg_round(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uadd_sat(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .uadd_sat(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sadd_sat(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .sadd_sat(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_usub_sat(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .usub_sat(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ssub_sat(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .ssub_sat(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_load(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .load(ty.into(), flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_store(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    x: CraneliftValue,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .store(flags, Value::from_u32(x), Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uload8(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .uload8(ty.into(), flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sload8(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .sload8(ty.into(), flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_istore8(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    x: CraneliftValue,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .istore8(flags, Value::from_u32(x), Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uload16(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .uload16(ty.into(), flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sload16(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .sload16(ty.into(), flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_istore16(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    x: CraneliftValue,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .istore16(flags, Value::from_u32(x), Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uload32(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .uload32(flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sload32(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .sload32(flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_istore32(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    x: CraneliftValue,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .istore32(flags, Value::from_u32(x), Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_stack_switch(
    ctx: *mut FunctionBuilder<'static>,
    store_context_ptr: CraneliftValue,
    load_context_ptr: CraneliftValue,
    in_payload0: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .stack_switch(
            Value::from_u32(store_context_ptr),
            Value::from_u32(load_context_ptr),
            Value::from_u32(in_payload0),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uload8x8(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .uload8x8(flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sload8x8(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .sload8x8(flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uload16x4(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .uload16x4(flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sload16x4(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .sload16x4(flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uload32x2(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .uload32x2(flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sload32x2(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .sload32x2(flags, Value::from_u32(p), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_stack_addr(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    slot: CraneliftStackSlot,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let slot = StackSlot::from_u32(slot);
    ctx.ins().stack_addr(ty.into(), slot, offset).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_dynamic_stack_addr(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    slot: CraneliftDynamicStackSlot,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .dynamic_stack_addr(ty.into(), DynamicStackSlot::from_u32(slot))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_symbol_value(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    global_value: CraneliftGlobalValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let global_value = GlobalValue::from_u32(global_value);
    ctx.ins().symbol_value(ty.into(), global_value).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_tls_value(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    global_value: CraneliftGlobalValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .tls_value(ty.into(), GlobalValue::from_u32(global_value))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_get_pinned_reg(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().get_pinned_reg(ty.into()).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_set_pinned_reg(
    ctx: *mut FunctionBuilder<'static>,
    addr: CraneliftValue,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().set_pinned_reg(Value::from_u32(addr)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_get_frame_pointer(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().get_frame_pointer(ty.into()).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_get_stack_pointer(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().get_stack_pointer(ty.into()).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_get_return_address(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().get_return_address(ty.into()).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_get_exception_handler_address(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    block: CraneliftBlock,
    index: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .get_exception_handler_address(ty.into(), Block::from_u32(block), index)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_iconst(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    n: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().iconst(ty.into(), n).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_f16const(
    ctx: *mut FunctionBuilder<'static>,
    n: u16,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().f16const(Ieee16::with_bits(n)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_f32const(
    ctx: *mut FunctionBuilder<'static>,
    n: f32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().f32const(n).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_f64const(
    ctx: *mut FunctionBuilder<'static>,
    n: f64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().f64const(n).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_f128const(
    ctx: *mut FunctionBuilder<'static>,
    constant: CraneliftConstant,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().f128const(Constant::from_u32(constant)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_vconst(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    constant: CraneliftConstant,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .vconst(ty.into(), Constant::from_u32(constant))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_shuffle(
    ctx: *mut FunctionBuilder<'static>,
    a: CraneliftValue,
    b: CraneliftValue,
    mask: CraneliftImmediate,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, b) = (Value::from_u32(a), Value::from_u32(b));
    ctx.ins().shuffle(a, b, Immediate::from_u32(mask)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_nop(ctx: *mut FunctionBuilder<'static>) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().nop().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_select(
    ctx: *mut FunctionBuilder<'static>,
    c: CraneliftValue,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (c, x, y) = (Value::from_u32(c), Value::from_u32(x), Value::from_u32(y));
    ctx.ins().select(c, x, y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_select_spectre_guard(
    ctx: *mut FunctionBuilder<'static>,
    c: CraneliftValue,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .select_spectre_guard(Value::from_u32(c), Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bitselect(
    ctx: *mut FunctionBuilder<'static>,
    c: CraneliftValue,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (c, x, y) = (Value::from_u32(c), Value::from_u32(x), Value::from_u32(y));
    ctx.ins().bitselect(c, x, y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_blendv(
    ctx: *mut FunctionBuilder<'static>,
    c: CraneliftValue,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .blendv(Value::from_u32(c), Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_vany_true(
    ctx: *mut FunctionBuilder<'static>,
    a: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().vany_true(Value::from_u32(a)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_vall_true(
    ctx: *mut FunctionBuilder<'static>,
    a: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().vall_true(Value::from_u32(a)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_vhigh_bits(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    a: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().vhigh_bits(ty.into(), Value::from_u32(a)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_icmp(
    ctx: *mut FunctionBuilder<'static>,
    cond: CraneliftIntCC,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (x, y) = (Value::from_u32(x), Value::from_u32(y));
    ctx.ins().icmp(IntCC::from(cond), x, y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_icmp_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    cond: CraneliftIntCC,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .icmp_imm_s(IntCC::from(cond), Value::from_u32(x), y)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_icmp_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    cond: CraneliftIntCC,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .icmp_imm_u(IntCC::from(cond), Value::from_u32(x), y)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_iadd(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .iadd(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_iadd_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().iadd_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_iadd_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().iadd_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_isub(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .isub(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ineg(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().ineg(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_iabs(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().iabs(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_imul(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .imul(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_imul_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().imul_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_imul_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().imul_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_umulhi(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .umulhi(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_smulhi(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .smulhi(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sqmul_round_sat(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .sqmul_round_sat(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_x86_pmulhrsw(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .x86_pmulhrsw(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_udiv(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .udiv(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_udiv_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().udiv_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_udiv_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().udiv_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sdiv(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .sdiv(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sdiv_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().sdiv_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sdiv_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().sdiv_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_urem(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .urem(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_urem_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().urem_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_urem_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().urem_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_srem(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .srem(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_srem_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().srem_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_srem_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().srem_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sadd_overflow_cin(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    c_in: CraneliftValue,
    c_out: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, b) = ctx.ins().sadd_overflow_cin(
        Value::from_u32(x),
        Value::from_u32(y),
        Value::from_u32(c_in),
    );
    unsafe { *c_out = b.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uadd_overflow_cin(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    c_in: CraneliftValue,
    c_out: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, b) = ctx.ins().uadd_overflow_cin(
        Value::from_u32(x),
        Value::from_u32(y),
        Value::from_u32(c_in),
    );
    unsafe { *c_out = b.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uadd_overflow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    of: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, c) = ctx
        .ins()
        .uadd_overflow(Value::from_u32(x), Value::from_u32(y));
    unsafe { *of = c.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sadd_overflow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    of: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, c) = ctx
        .ins()
        .sadd_overflow(Value::from_u32(x), Value::from_u32(y));
    unsafe { *of = c.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_usub_overflow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    of: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, c) = ctx
        .ins()
        .usub_overflow(Value::from_u32(x), Value::from_u32(y));
    unsafe { *of = c.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ssub_overflow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    of: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, c) = ctx
        .ins()
        .ssub_overflow(Value::from_u32(x), Value::from_u32(y));
    unsafe { *of = c.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_umul_overflow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    of: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, c) = ctx
        .ins()
        .umul_overflow(Value::from_u32(x), Value::from_u32(y));
    unsafe { *of = c.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_smul_overflow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    of: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, c) = ctx
        .ins()
        .smul_overflow(Value::from_u32(x), Value::from_u32(y));
    unsafe { *of = c.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uadd_overflow_trap(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    code: u8,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .uadd_overflow_trap(
            Value::from_u32(x),
            Value::from_u32(y),
            TrapCode::from_raw(NonZeroU8::new(code).unwrap()),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ssub_overflow_bin(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    b_in: CraneliftValue,
    b_out: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, b) = ctx.ins().ssub_overflow_bin(
        Value::from_u32(x),
        Value::from_u32(y),
        Value::from_u32(b_in),
    );
    unsafe { *b_out = b.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_usub_overflow_bin(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    b_in: CraneliftValue,
    b_out: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, b) = ctx.ins().usub_overflow_bin(
        Value::from_u32(x),
        Value::from_u32(y),
        Value::from_u32(b_in),
    );
    unsafe { *b_out = b.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_band(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .band(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_band_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().band_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_band_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().band_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bor(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .bor(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bor_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().bor_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bor_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().bor_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bxor(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .bxor(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bxor_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().bxor_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bxor_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().bxor_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bnot(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().bnot(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_rotl(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .rotl(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_rotl_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().rotl_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_rotl_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().rotl_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_rotr(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .rotr(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_rotr_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().rotr_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_rotr_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().rotr_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ishl(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .ishl(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ishl_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().ishl_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ishl_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().ishl_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ushr(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .ushr(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ushr_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().ushr_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ushr_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().ushr_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sshr(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .sshr(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sshr_imm_s(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().sshr_imm_s(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sshr_imm_u(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: i64,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().sshr_imm_u(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bitrev(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().bitrev(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_clz(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().clz(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_cls(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().cls(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ctz(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().ctz(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bswap(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().bswap(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_popcnt(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().popcnt(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fcmp(
    ctx: *mut FunctionBuilder<'static>,
    cond: CraneliftFloatCC,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (x, y) = (Value::from_u32(x), Value::from_u32(y));
    ctx.ins().fcmp(FloatCC::from(cond), x, y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fadd(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fadd(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fsub(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fsub(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fmul(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fmul(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fdiv(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fdiv(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sqrt(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().sqrt(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fma(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
    z: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (x, y, z) = (Value::from_u32(x), Value::from_u32(y), Value::from_u32(z));
    ctx.ins().fma(x, y, z).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fneg(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().fneg(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fabs(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().fabs(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fcopysign(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fcopysign(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fmin(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fmin(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fmax(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fmax(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ceil(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().ceil(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_floor(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().floor(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_trunc(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().trunc(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_nearest(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().nearest(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bitcast(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    flags: CraneliftMemFlags,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .bitcast(ty.into(), flags, Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_scalar_to_vector(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    s: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .scalar_to_vector(ty.into(), Value::from_u32(s))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bmask(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().bmask(ty.into(), Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_ireduce(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().ireduce(ty.into(), Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_snarrow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .snarrow(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_unarrow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .unarrow(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uunarrow(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .uunarrow(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_swiden_low(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().swiden_low(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_swiden_high(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().swiden_high(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uwiden_low(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().uwiden_low(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uwiden_high(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().uwiden_high(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_iadd_pairwise(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .iadd_pairwise(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_x86_pmaddubsw(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .x86_pmaddubsw(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_uextend(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().uextend(ty.into(), Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sextend(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().sextend(ty.into(), Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fpromote(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().fpromote(ty.into(), Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fdemote(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().fdemote(ty.into(), Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fvdemote(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().fvdemote(Value::from_u32(x)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fvpromote_low(
    ctx: *mut FunctionBuilder<'static>,
    a: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().fvpromote_low(Value::from_u32(a)).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fcvt_to_uint(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fcvt_to_uint(ty.into(), Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fcvt_to_sint(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fcvt_to_sint(ty.into(), Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fcvt_to_uint_sat(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fcvt_to_uint_sat(ty.into(), Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fcvt_to_sint_sat(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fcvt_to_sint_sat(ty.into(), Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_x86_cvtt2dq(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .x86_cvtt2dq(ty.into(), Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fcvt_from_uint(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fcvt_from_uint(ty.into(), Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fcvt_from_sint(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .fcvt_from_sint(ty.into(), Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_isplit(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    hi: *mut CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let (a, b) = ctx.ins().isplit(Value::from_u32(x));
    unsafe { *hi = b.as_u32() };
    a.as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_iconcat(
    ctx: *mut FunctionBuilder<'static>,
    lo: CraneliftValue,
    hi: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .iconcat(Value::from_u32(lo), Value::from_u32(hi))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_atomic_rmw(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    flags: CraneliftMemFlags,
    op: CraneliftAtomicRmwOp,
    p: CraneliftValue,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    let (p, x) = (Value::from_u32(p), Value::from_u32(x));
    ctx.ins().atomic_rmw(ty.into(), flags, op, p, x).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_atomic_cas(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
    e: CraneliftValue,
    x: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    let (p, e, x) = (Value::from_u32(p), Value::from_u32(e), Value::from_u32(x));
    ctx.ins().atomic_cas(flags, p, e, x).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_atomic_load(
    ctx: *mut FunctionBuilder<'static>,
    ty: CraneliftType,
    flags: CraneliftMemFlags,
    p: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .atomic_load(ty.into(), flags, Value::from_u32(p))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_atomic_store(
    ctx: *mut FunctionBuilder<'static>,
    flags: CraneliftMemFlags,
    x: CraneliftValue,
    p: CraneliftValue,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    let flags = ctx.func.dfg.mem_flags[MemFlags::from_u32(flags)];
    ctx.ins()
        .atomic_store(flags, Value::from_u32(x), Value::from_u32(p))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_fence(ctx: *mut FunctionBuilder<'static>) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().fence().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_extract_vector(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: u8,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().extract_vector(Value::from_u32(x), y).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_sequence_point(
    ctx: *mut FunctionBuilder<'static>,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins().sequence_point().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_stack_load(
    ctx: *mut FunctionBuilder<'static>,
    pointer_type: CraneliftType,
    ty: CraneliftType,
    slot: CraneliftStackSlot,
    offset: i32,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .stack_load(
            pointer_type.into(),
            ty.into(),
            StackSlot::from_u32(slot),
            offset,
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_stack_store(
    ctx: *mut FunctionBuilder<'static>,
    pointer_type: CraneliftType,
    x: CraneliftValue,
    slot: CraneliftStackSlot,
    offset: i32,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .stack_store(
            pointer_type.into(),
            Value::from_u32(x),
            StackSlot::from_u32(slot),
            offset,
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_dynamic_stack_load(
    ctx: *mut FunctionBuilder<'static>,
    pointer_type: CraneliftType,
    ty: CraneliftType,
    slot: CraneliftDynamicStackSlot,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .dynamic_stack_load(
            pointer_type.into(),
            ty.into(),
            DynamicStackSlot::from_u32(slot),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_dynamic_stack_store(
    ctx: *mut FunctionBuilder<'static>,
    pointer_type: CraneliftType,
    x: CraneliftValue,
    slot: CraneliftDynamicStackSlot,
) -> CraneliftInst {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .dynamic_stack_store(
            pointer_type.into(),
            Value::from_u32(x),
            DynamicStackSlot::from_u32(slot),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_band_not(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .band_not(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bor_not(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .bor_not(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cranelift_bxor_not(
    ctx: *mut FunctionBuilder<'static>,
    x: CraneliftValue,
    y: CraneliftValue,
) -> CraneliftValue {
    let ctx = unsafe { &mut *ctx };
    ctx.ins()
        .bxor_not(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}
