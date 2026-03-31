// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: '#' is not followed by a macro parameter
#define A() #

// CHECK: error: '#' is not followed by a macro parameter
#define B() #a
