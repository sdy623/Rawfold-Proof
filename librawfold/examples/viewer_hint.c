/* SPDX-License-Identifier: GPL-3.0-only
   Standalone read-only example. No image decoder, DLL or Lean required. */
#include "rawfold_probe.h"
#include <stdio.h>

int main(int argc, char **argv) {
    uint8_t tail[RF_TAIL_BYTES];
    if (argc != 2) {
        fputs("usage: viewer_hint FILE\n", stderr);
        return 2;
    }
    FILE *file = fopen(argv[1],"rb");
    if (!file) return 2;
    if (fseek(file,0,SEEK_END)) { fclose(file); return 2; }
    long end = ftell(file);
    if (end < 0) { fclose(file); return 2; }
    size_t n = (unsigned long)end < sizeof tail ? (size_t)end : sizeof tail;
    if (fseek(file,-(long)n,SEEK_END) || fread(tail,1,n,file) != n) {
        fclose(file);
        return 2;
    }
    fclose(file);
    switch (rf_probe_tail(tail,n)) {
        case RF_CR2C:  puts("CR2C: read-only archive candidate"); break;
        case RF_RARC1: puts("RARC1: read-only archive candidate"); break;
        case RF_RARC2: puts("RARC2: read-only archive candidate"); break;
        default: puts("No known footer"); return 1;
    }
    return 0;
}
