// RUN: not %cc -fsyntax-only 2>&1 %s | FileCheck %s

int main(void)
{
    // CHECK: error: extraneous ')' before ';'
    (void)0);

    // CHECK: error: extraneous ']' before ';'
    (void)0];
}
