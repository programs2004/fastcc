// RUN: %cc -E -P %s | FileCheck %s

#define X(a) #a

// CHECK: ""
X()

// CHECK: "A"
X(A)

// CHECK: "A"
X(    A)

// CHECK: "A"
X(A    )

// CHECK: "A B"
X(A    B)

// CHECK: "\"A\""
X("A")

// CHECK: "\"\\\\\""
X("\\")
