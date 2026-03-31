// RUN: %cc -E -P %s 2>&1 | FileCheck %s

// CHECK: 102, 99, 99
#embed "embed.bin" suffix()

// CHECK: 102, 99, 99, 43, 43
#embed "embed.bin" suffix(, 43, 43)
