// RUN: %cc -fsyntax-only %s

enum Incomplete;
extern enum Incomplete incomplete;

void discard(long value, const void *pointer)
{
    value;
    *pointer;
    incomplete;
    (value, value);
    for (;; value)
        break;
}
