// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

// A weak function may be null, so tests on its address are not always true.
[[gnu::weak]] void function(void);

static_assert(_Generic(function, void (*)(void): 1, default: 0));
static_assert(_Generic(&function, void (*)(void): 1, default: 0));
static_assert(sizeof(function == 0) == sizeof(int));

int function_conditions(void)
{
    int count = 0;

    if (function)
        count++;

    while (function) {
        count++;
        break;
    }

    do {
        count++;
    } while (!function);

    for (; function;) {
        count++;
        break;
    }

    return count + (function ? 1 : 2) + (function && count) + (function || count);
}

void function_calls(void (*pointer)(void))
{
    function();
    (function)();
    (*function)();
    (&function)();
    pointer();
    (*pointer)();
    (**pointer)();
}
