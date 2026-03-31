// RUN: not %cc -E -P %s 2>&1 | FileCheck %s

// CHECK: error:
#error

// CHECK: error: "E"
#error "E"

// CHECK: warning:
#warning

// CHECK: warning: "W"
#warning "W"
