// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected identifier
#embed "embed.bin" #

// CHECK: error: expected ')'
#embed "embed.bin" offset(

// CHECK: error: unknown embed preprocessor parameter 'offset'
#embed "embed.bin" offset()

// CHECK: error: expected identifier
#embed "embed.bin" fcc::

// CHECK: error: expected ')'
#embed "embed.bin" fcc::offset(

// CHECK: error: unknown embed preprocessor parameter 'fcc::offset'
#embed "embed.bin" fcc::offset()
