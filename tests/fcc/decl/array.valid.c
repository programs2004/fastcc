// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

float fa[11], *afp[17];

extern int *x;
extern int y[];

extern int n;
extern int m;

void fcompat(void)
{
    int a[n][6][m];
    int (*p)[4][n + 1];
    int c[n][n][6][m];
    int (*r)[n][n][n + 1];

    r = c;
}

extern int n;
int B[100];

void fvla(int m, int C[m][m]);

void fvla(int m, int C[m][m])
{
    typedef int VLA[m][m];

    int D[m];
    int (*s)[m];
    static int (*q)[m] = &B;
}

void proto_star(int a[*]);
void proto_vla(int n, int a[n]);
void proto_ptr_vla(int n, int (*a)[n]);
void def_vla(int n, int a[n]);

const char *ptr = "string";
const char str[] = "string";
