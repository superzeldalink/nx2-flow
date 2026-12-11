// erpt_fields_test.c: the loader's reader of the console's error reports (runtime/erpt_fields.c), on the PC, over a file.
// cc -O1 -Wall -o /tmp/t tools/bench/erpt_fields_test.c loader/runtime/erpt_fields.c && /tmp/t report.bin
#include <stdio.h>
int nx2_report_fields(const unsigned char *b, unsigned n, FILE *f);
int main(int argc, char **argv) {
    static unsigned char b[1 << 20];
    FILE *in = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!in) return 2;
    const unsigned n = (unsigned)fread(b, 1, sizeof b, in);
    fclose(in);
    return nx2_report_fields(b, n, stdout) > 0 ? 0 : 1;
}
