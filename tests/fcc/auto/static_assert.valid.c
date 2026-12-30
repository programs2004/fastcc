// RUN: %cc -fsyntax-only %s

static_assert("");
static_assert(L"");

constexpr int zeros[2] = {0};
static_assert(zeros);
