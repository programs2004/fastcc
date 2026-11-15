// RUN: not %cpp %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error:
#error

// CHECK: error: "E"
#error "E"

// CHECK: warning:
#warning

// CHECK: warning: "W"
#warning "W"
