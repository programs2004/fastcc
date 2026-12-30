// RUN: %cpp -target x86_64-unknown-linux-gnu %s | FileCheck %s --check-prefix=X86_64-LINUX
// RUN: %cpp -target x86_64-pc-linux-gnu %s | FileCheck %s --check-prefix=X86_64-LINUX
// RUN: %cpp -target x86_64-linux-gnu %s | FileCheck %s --check-prefix=X86_64-LINUX
// RUN: %cpp -target x86_64-redhat-linux %s | FileCheck %s --check-prefix=X86_64-LINUX
// RUN: %cpp -target x86_64-linux %s | FileCheck %s --check-prefix=X86_64-LINUX
// RUN: %cpp -target x86_64-linux-gnu2.17 %s | FileCheck %s --check-prefix=X86_64-LINUX
// RUN: %cpp -target amd64-linux-gnu %s | FileCheck %s --check-prefix=X86_64-LINUX
// RUN: %cpp -target linux-x86_64 %s | FileCheck %s --check-prefix=X86_64-LINUX

// RUN: %cpp -target aarch64-unknown-linux-gnu %s | FileCheck %s --check-prefix=AARCH64-LINUX
// RUN: %cpp -target aarch64-none-linux-gnu %s | FileCheck %s --check-prefix=AARCH64-LINUX
// RUN: %cpp -target aarch64-linux %s | FileCheck %s --check-prefix=AARCH64-LINUX
// RUN: %cpp -target arm64-linux-gnu %s | FileCheck %s --check-prefix=AARCH64-LINUX

// RUN: %cpp -target x86_64-apple-darwin %s | FileCheck %s --check-prefix=X86_64-DARWIN
// RUN: %cpp -target x86_64-apple-darwin18.2.0 %s | FileCheck %s --check-prefix=X86_64-DARWIN
// RUN: %cpp -target x86_64-apple-macosx10.15.7 %s | FileCheck %s --check-prefix=X86_64-DARWIN
// RUN: %cpp -target x86_64-macos %s | FileCheck %s --check-prefix=X86_64-DARWIN

// RUN: %cpp -target arm64-apple-darwin %s | FileCheck %s --check-prefix=AARCH64-DARWIN
// RUN: %cpp -target aarch64-apple-darwin %s | FileCheck %s --check-prefix=AARCH64-DARWIN
// RUN: %cpp -target arm64-apple-macosx %s | FileCheck %s --check-prefix=AARCH64-DARWIN
// RUN: %cpp -target arm64-apple-macos13.4 %s | FileCheck %s --check-prefix=AARCH64-DARWIN
// RUN: %cpp -target arm64-apple-macosx13.4-macho %s | FileCheck %s --check-prefix=AARCH64-DARWIN

// X86_64-LINUX: arch 1 __aarch64__
// AARCH64-LINUX: arch __x86_64__ 1
// X86_64-DARWIN: arch 1 __aarch64__
// AARCH64-DARWIN: arch __x86_64__ 1
arch __x86_64__ __aarch64__

// X86_64-LINUX: os 1 __APPLE__
// AARCH64-LINUX: os 1 __APPLE__
// X86_64-DARWIN: os __linux__ 1
// AARCH64-DARWIN: os __linux__ 1
os __linux__ __APPLE__

// X86_64-LINUX: endian 1
// AARCH64-LINUX: endian 1
// X86_64-DARWIN: endian 1
// AARCH64-DARWIN: endian 1
endian __LITTLE_ENDIAN__

// X86_64-LINUX: wchar int __WCHAR_UNSIGNED__
// AARCH64-LINUX: wchar unsigned int 1
// X86_64-DARWIN: wchar int __WCHAR_UNSIGNED__
// AARCH64-DARWIN: wchar int __WCHAR_UNSIGNED__
wchar __WCHAR_TYPE__ __WCHAR_UNSIGNED__

// X86_64-LINUX: float128 16
// AARCH64-LINUX: float128 __SIZEOF_FLOAT128__
// X86_64-DARWIN: float128 __SIZEOF_FLOAT128__
// AARCH64-DARWIN: float128 __SIZEOF_FLOAT128__
float128 __SIZEOF_FLOAT128__
