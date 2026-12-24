/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * pkv2-depack.c — standalone "PKv2" depacker (Henryk Cygert format).
 *
 * Build:  cc -O2 -o pkv2-depack pkv2-depack.c ../src/depack.c
 * Usage:  pkv2-depack input.bin output.bin
 */
#include "../include/wacki.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void on_progress(int pct) { fprintf(stderr, "\r%3d%%", pct); }

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: %s in out\n", argv[0]); return 1; }
    FILE *fi = fopen(argv[1], "rb");
    if (!fi) { fprintf(stderr, "cannot open %s\n", argv[1]); return 1; }
    fseek(fi, 0, SEEK_END); long sz = ftell(fi); fseek(fi, 0, SEEK_SET);
    uint8_t *src = sz >= (long)sizeof(Pkv2Header) ? malloc((size_t)sz) : NULL;
    int ok = src && fread(src, 1, (size_t)sz, fi) == (size_t)sz;
    fclose(fi);

    const Pkv2Header *h = (const Pkv2Header *)src;
    if (!ok || h->magic != PKV2_MAGIC) { fprintf(stderr, "not PKv2\n"); return 1; }
    /* The decoder trusts compressed_size to describe the buffer it gets. */
    if (h->compressed_size > (unsigned long)sz) {
        fprintf(stderr, "truncated: %ld of %u bytes\n", sz, h->compressed_size);
        return 1;
    }

    uint8_t *dst = calloc(1, h->unpacked_size ? h->unpacked_size : 1);
    if (!dst) { fprintf(stderr, "no memory for %u bytes\n", h->unpacked_size); return 1; }
    ok = DepackPkv2Buffer(src, dst, on_progress);
    fprintf(stderr, "\n");
    if (!ok) { fprintf(stderr, "damaged PKv2 stream\n"); return 1; }

    FILE *fo = fopen(argv[2], "wb");
    if (!fo) { fprintf(stderr, "cannot write %s\n", argv[2]); return 1; }
    ok = fwrite(dst, 1, h->unpacked_size, fo) == h->unpacked_size;
    if (fclose(fo) != 0) ok = 0;
    if (!ok) fprintf(stderr, "write to %s failed\n", argv[2]);
    return ok ? 0 : 1;
}
