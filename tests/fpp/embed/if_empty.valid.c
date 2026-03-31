// RUN: %cc -E -P %s 2>&1 | FileCheck %s

// CHECK: 102, 99, 99
#embed "embed.bin" if_empty()

// CHECK: 102, 99, 99
#embed "embed.bin" if_empty(102 97 115 116 99 99)

#embed "embed.bin" limit(0) if_empty()

// CHECK: 102 97 115 116 99 99
#embed "embed.bin" limit(0) if_empty(102 97 115 116 99 99)
