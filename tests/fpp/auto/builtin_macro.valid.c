// RUN: %cpp %s | FileCheck %s

#define LINE __LINE__
#define COUNTER __COUNTER__
#define INCLUDE_LEVEL __INCLUDE_LEVEL__

// CHECK: line 8
line __LINE__

// CHECK: line 11
line LINE

// CHECK: counter 0
counter COUNTER

// CHECK: level 0
level INCLUDE_LEVEL

// CHECK: file "builtin_macro.valid.c"
file __FILE_NAME__
