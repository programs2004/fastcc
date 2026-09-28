// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

extern struct Incomplete incomplete;
extern struct Incomplete *pointer;

void discard_incomplete(void)
{
    // CHECK: error: incomplete type 'struct Incomplete' where a complete type is required
    incomplete;

    // CHECK: error: incomplete type 'struct Incomplete' where a complete type is required
    *pointer;

    // CHECK: error: incomplete type 'struct Incomplete' where a complete type is required
    (void)incomplete;

    // CHECK: error: incomplete type 'struct Incomplete' where a complete type is required
    (incomplete, pointer);

    // CHECK: error: incomplete type 'struct Incomplete' where a complete type is required
    for (;; incomplete)
        break;
}
