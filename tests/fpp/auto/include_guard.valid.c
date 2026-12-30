// RUN: %cpp %s | FileCheck %s

// CHECK: first
// CHECK: second
#include "include_guard.valid.h"

#undef FIRST

// CHECK: first
#include "include_guard.valid.h"

// CHECK: end
end
