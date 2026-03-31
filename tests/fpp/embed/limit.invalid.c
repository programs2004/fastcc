// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected '('
#embed "embed.bin" limit

// CHECK: error: expected value in expression
#embed "embed.bin" limit(

// COM: CHECK: error: invalid token at start of a preprocessor expression
// #embed "embed.bin" limit( #

// CHECK: error: expected ')'
#embed "embed.bin" limit(0

// CHECK: error: cannot specify parameter 'limit' twice in the same '#embed' directive
#embed "embed.bin" limit(0) limit(0)

// CHECK: error: invalid value '-1'; must be positive
#embed "embed.bin" limit(0 - 1)
