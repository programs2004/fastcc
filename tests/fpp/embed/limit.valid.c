// RUN: %cc -E -P %s 2>&1 | FileCheck %s

#embed "embed.bin" limit(0)

// CHECK: 102, 99
#embed "embed.bin" limit(2)

// CHECK: 102, 99, 99
#embed "embed.bin" limit(4)
