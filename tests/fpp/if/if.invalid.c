// RUN: not %cpp %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#if 0

// CHECK: warning: extra tokens at end of #else directive
#else END

// CHECK: warning: extra tokens at end of #endif directive
#endif END

#define A

// CHECK: warning: extra tokens at end of #ifdef directive
#ifdef A END
#else
#error "#ifdef takes the wrong branch"
#endif

// CHECK: warning: extra tokens at end of #ifndef directive
#ifndef A END
#error "#ifndef takes the wrong branch"
#endif

// CHECK: error: floating point literal in preprocessor expression
#if 1.0
#endif

// CHECK: error: division by zero in preprocessor expression
#if 1 / 0
#endif

// CHECK: warning: comma operator in operand of #if
#if (0, 1)
#endif

// CHECK: error: #elif without #if
#elif

// CHECK: error: #elifdef without #if
#elifdef

// CHECK: error: #elifndef without #if
#elifndef

// CHECK: error: #else without #if
#else

// CHECK: error: #endif without #if
#endif

// CHECK: error: unterminated conditional directive
#if 0

// CHECK: error: unterminated conditional directive
#if 0
