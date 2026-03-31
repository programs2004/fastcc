// RUN: %cc -E -P %s 2>&1 | FileCheck %s

// CHECK: 102, 99, 99
#embed "embed.bin" prefix()

// CHECK: 43, 43, 102, 99, 99
#embed "embed.bin" prefix(43, 43,)
