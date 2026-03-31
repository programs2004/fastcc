// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected '('
#embed "embed.bin" prefix

// CHECK: error: expected ')'
#embed "embed.bin" prefix(

// CHECK: error: cannot specify parameter 'prefix' twice in the same '#embed' directive
#embed "embed.bin" prefix() prefix()
