// RUN: %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:"

// CHECK: warning: undefining builtin macro
#undef __has_embed

// CHECK: warning: undefining builtin macro
#undef __has_include

// CHECK: warning: undefining builtin macro
#undef __has_c_attribute

// CHECK: warning: undefining builtin macro
#undef __STDC__
