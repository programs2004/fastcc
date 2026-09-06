// RUN: not %cc -target aarch64-apple-darwin %s 2>&1 | FileCheck %s
// RUN: not %cc -target aarch64-unknown-linux-gnu %s 2>&1 | FileCheck %s
// RUN: not %cc -target x86_64-apple-darwin %s 2>&1 | FileCheck %s

// CHECK: error: __float128 is not supported on this target
__float128 value;
