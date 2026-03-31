// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected '('
#embed "embed.bin" suffix

// CHECK: error: expected ')'
#embed "embed.bin" suffix(

// CHECK: error: cannot specify parameter 'suffix' twice in the same '#embed' directive
#embed "embed.bin" suffix() suffix()
