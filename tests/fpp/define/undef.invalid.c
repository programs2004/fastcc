// RUN: %cpp %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: warning: undefining builtin macro
#undef __has_embed

// CHECK: warning: undefining builtin macro
#undef __has_include

// CHECK: warning: undefining builtin macro
#undef __has_c_attribute

// CHECK: warning: undefining builtin macro
#undef __STDC__
