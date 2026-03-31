// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: '##' cannot appear at start of macro expansion
#define X ##

// CHECK: error: '##' cannot appear at end of macro expansion
#define X # ##
