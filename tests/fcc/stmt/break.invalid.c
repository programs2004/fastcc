// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    for (;;) {
        // CHECK: error: expected ';' after break statement
        break # ;

        // CHECK: error: expected ';' after continue statement
        continue # ;
    }

    // CHECK: error: 'break' statement not in loop or switch statement
    break;

    // CHECK: error: 'continue' statement not in loop statement
    continue;
}
