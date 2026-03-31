// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected '('
#embed "embed.bin" if_empty

// CHECK: error: expected ')'
#embed "embed.bin" if_empty(

// CHECK: error: cannot specify parameter 'if_empty' twice in the same '#embed' directive
#embed "embed.bin" if_empty() if_empty()
