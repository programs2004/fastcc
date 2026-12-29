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

extern int imported_object __asm__("imported_object_label");
int exported_object __asm__("exported_object_label") = 1;
static int local_object __asm__("local_object_label") = 2;

int imported(int value) __asm__("imported_label");
int imported_variadic(const char *format, ...) __asm__("imported_variadic_label");
int exported(int value) __asm__("exported_label");
static int local(int value) __asm__("local_label");

int plain(int value);
extern int plain_object;

static int local(int value)
{
    return value + local_object;
}

int exported(int value)
{
    return local(value) + exported_object;
}

int call_labels(int value)
{
    int result = imported(value) + imported_variadic("%d", value);
    return result + exported(value) + imported_object;
}

int call_plain(int value)
{
    return plain(value) + plain_object;
}

int (*take_address(void))(int)
{
    return imported;
}

int *take_object_address(void)
{
    return &imported_object;
}
