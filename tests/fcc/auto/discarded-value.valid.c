// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

void discard(volatile long value)
{
    value;
    (value, value);
    for (;; value)
        break;
}
