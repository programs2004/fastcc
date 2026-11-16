// RUN: %cc -fllvm -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

#include <stddef.h>

wchar_t *wcschr(const wchar_t *, wchar_t);
int wcscmp(const wchar_t *, const wchar_t *);
size_t wcslen(const wchar_t *);
int wcsncmp(const wchar_t *, const wchar_t *, size_t);
wchar_t *wmemchr(const wchar_t *, wchar_t, size_t);
int wmemcmp(const wchar_t *, const wchar_t *, size_t);
wchar_t *wmemcpy(wchar_t *, const wchar_t *, size_t);
wchar_t *wmemmove(wchar_t *, const wchar_t *, size_t);

wchar_t wide_array[] = L"abc";
wchar_t wide_array_sized[4] = L"abc";
constexpr wchar_t wide_constant_array[] = L"abc";
constexpr wchar_t wide_unterminated_array[3] = L"abc";
constexpr wchar_t wide_padded_array[8] = L"ab";
constexpr wchar_t wide_padded_list[8] = {L'a', L'b'};

static_assert(!__builtin_constant_p(__builtin_wcslen(wide_unterminated_array)));
static_assert(!__builtin_constant_p(__builtin_wcschr(wide_unterminated_array, L'\0')));
static_assert(__builtin_wmemcmp(wide_padded_array + 2, L"\0\0\0\0\0", 6) == 0);
static_assert(__builtin_wmemcmp(wide_padded_list + 2, L"\0\0\0\0\0", 6) == 0);
static_assert(__builtin_wcslen(wide_padded_array + 7) == 0);
static_assert(__builtin_wcslen(wide_padded_list + 7) == 0);

static_assert(__builtin_wcschr(L"abc", L'b') != nullptr);
static_assert(wcschr(L"abc", L'b') != nullptr);
static_assert(__builtin_wcschr(L"abc", L'z') == nullptr);
static_assert(wcschr(L"abc", L'z') == nullptr);
static_assert(__builtin_wcschr(L"abc", L'\0') != nullptr);
static_assert(__builtin_wcscmp(__builtin_wcschr(L"abc", L'b'), L"bc") == 0);

static_assert(__builtin_wcscmp(L"abc", L"abc") == 0);
static_assert(wcscmp(L"abc", L"abc") == 0);
static_assert(__builtin_wcscmp(L"abc", L"abd") == -1);
static_assert(wcscmp(L"abd", L"abc") == 1);
static_assert(__builtin_wcscmp(L"a\0b", L"a\0c") == 0);
static_assert(wcscmp(wide_constant_array, L"abd") == -1);

static_assert(__builtin_wcslen(L"") == 0);
static_assert(wcslen(L"fastcc") == 6);
static_assert(__builtin_wcslen(L"a\0b") == 1);
static_assert(wcslen(wide_constant_array) == 3);
static_assert(__builtin_wcslen(&L"abc"[1]) == 2);
static_assert(wcslen(wide_constant_array + 2) == 1);

static_assert(__builtin_wcsncmp(L"abc", L"abd", 0) == 0);
static_assert(wcsncmp(L"abc", L"abd", 2) == 0);
static_assert(__builtin_wcsncmp(L"abc", L"abd", 3) == -1);
static_assert(wcsncmp(L"abd", L"abc", 3) == 1);
static_assert(__builtin_wcsncmp(L"a\0b", L"a\0c", 3) == 0);
static_assert(wcsncmp(nullptr, nullptr, 0) == 0);

static_assert(__builtin_wmemchr(L"abc", L'b', 3) != nullptr);
static_assert(wmemchr(L"abc", L'b', 3) != nullptr);
static_assert(__builtin_wmemchr(L"abc", L'z', 3) == nullptr);
static_assert(wmemchr(L"abc", L'\0', 4) != nullptr);
static_assert(__builtin_wmemchr(L"abc", L'a', 0) == nullptr);

static_assert(__builtin_wmemcmp(L"abc", L"abc", 3) == 0);
static_assert(wmemcmp(L"abc", L"abd", 3) == -1);
static_assert(__builtin_wmemcmp(L"abc", L"abd", 1) == 0);
static_assert(wmemcmp(L"a\0b", L"a\0c", 3) == -1);
static_assert(wmemcmp(nullptr, nullptr, 0) == 0);
static_assert(wmemcmp(wide_constant_array, L"abd", 3) == -1);

static_assert(__builtin_wmemcpy(nullptr, nullptr, 0) == nullptr);
static_assert(wmemcpy(nullptr, nullptr, 0) == nullptr);
static_assert(__builtin_wmemmove(nullptr, nullptr, 0) == nullptr);
static_assert(wmemmove(nullptr, nullptr, 0) == nullptr);

const wchar_t *wcschr_builtin_constant = __builtin_wcschr(L"abc", L'b');
const wchar_t *wcschr_implicit_constant = wcschr(L"abc", L'b');
const wchar_t *wmemchr_array_constant = __builtin_wmemchr(wide_constant_array, L'c', 3);
const wchar_t *wide_offset_constant = __builtin_wcschr(L"abc", L'a') + 1;
const wchar_t *wide_constants[] = {L"abc", L"abc"};

wchar_t *wcschr_builtin(const wchar_t *value, wchar_t character)
{
    return __builtin_wcschr(value, character);
}

wchar_t *wcschr_implicit(const wchar_t *value, wchar_t character)
{
    return wcschr(value, character);
}

int wcscmp_builtin(const wchar_t *lhs, const wchar_t *rhs)
{
    return __builtin_wcscmp(lhs, rhs);
}

int wcscmp_implicit(const wchar_t *lhs, const wchar_t *rhs)
{
    return wcscmp(lhs, rhs);
}

size_t wcslen_builtin(const wchar_t *value)
{
    return __builtin_wcslen(value);
}

size_t wcslen_implicit(const wchar_t *value)
{
    return wcslen(value);
}

int wcsncmp_builtin(const wchar_t *lhs, const wchar_t *rhs, size_t size)
{
    return __builtin_wcsncmp(lhs, rhs, size);
}

int wcsncmp_implicit(const wchar_t *lhs, const wchar_t *rhs, size_t size)
{
    return wcsncmp(lhs, rhs, size);
}

wchar_t *wmemchr_builtin(const wchar_t *value, wchar_t character, size_t size)
{
    return __builtin_wmemchr(value, character, size);
}

wchar_t *wmemchr_implicit(const wchar_t *value, wchar_t character, size_t size)
{
    return wmemchr(value, character, size);
}

int wmemcmp_builtin(const wchar_t *lhs, const wchar_t *rhs, size_t size)
{
    return __builtin_wmemcmp(lhs, rhs, size);
}

int wmemcmp_implicit(const wchar_t *lhs, const wchar_t *rhs, size_t size)
{
    return wmemcmp(lhs, rhs, size);
}

wchar_t *wmemcpy_builtin(wchar_t *dst, const wchar_t *src, size_t size)
{
    return __builtin_wmemcpy(dst, src, size);
}

wchar_t *wmemcpy_implicit(wchar_t *dst, const wchar_t *src, size_t size)
{
    return wmemcpy(dst, src, size);
}

wchar_t *wmemmove_builtin(wchar_t *dst, const wchar_t *src, size_t size)
{
    return __builtin_wmemmove(dst, src, size);
}

wchar_t *wmemmove_implicit(wchar_t *dst, const wchar_t *src, size_t size)
{
    return wmemmove(dst, src, size);
}
