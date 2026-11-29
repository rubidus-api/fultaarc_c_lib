/* SPDX-License-Identifier: MIT */
/* zstdframes.c - write a file as several zstd frames, through the vendored zstd library (test fixtures, D-063). MIT.
 *
 *   cc -O2 -Ivendor/zstd tests/tools/zstdframes.c vendor/zstd/zstd.c -o zstdframes
 *   zstdframes IN OUT FRAME_SIZE [FLAGS]
 *
 * FLAGS, any of: c (a content checksum in each frame), n (no Frame_Content_Size), s (a skippable frame before each
 * frame, as pzstd writes one with the frame's size), 1-9 (the level, default 3). With FRAME_SIZE 0 the file is one
 * frame. */
#define ZSTD_STATIC_LINKING_ONLY
#include "zstd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);
    unsigned char *b = malloc(sz > 0 ? (size_t)sz : 1);
    *n = b && fread(b, 1, (size_t)sz, f) == (size_t)sz ? (size_t)sz : 0;
    fclose(f);
    return b;
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: zstdframes IN OUT FRAME_SIZE [FLAGS]\n"); return 2; }
    const char *flags = argc > 4 ? argv[4] : "";
    int level = 3, csum = strchr(flags, 'c') != NULL, nosize = strchr(flags, 'n') != NULL,
        skip = strchr(flags, 's') != NULL;
    for (const char *p = flags; *p; p++) if (*p >= '1' && *p <= '9') level = *p - '0';
    size_t n = 0;
    unsigned char *in = slurp(argv[1], &n);
    if (!in) { perror(argv[1]); return 1; }
    size_t fs = (size_t)strtoull(argv[3], NULL, 10);
    if (!fs) fs = n ? n : 1;
    FILE *out = fopen(argv[2], "wb");
    if (!out) { perror(argv[2]); return 1; }
    ZSTD_CCtx *c = ZSTD_createCCtx();
    ZSTD_CCtx_setParameter(c, ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(c, ZSTD_c_checksumFlag, csum);
    ZSTD_CCtx_setParameter(c, ZSTD_c_contentSizeFlag, !nosize);
    size_t cap = ZSTD_compressBound(fs);
    unsigned char *buf = malloc(cap);
    for (size_t off = 0; off < n || (n == 0 && off == 0); off += fs) {
        size_t k = n - off < fs ? n - off : fs;
        size_t r;
        if (nosize) {                                   /* streamed, so the size is not known to the frame */
            ZSTD_inBuffer ib = {in + off, k, 0};
            ZSTD_outBuffer ob = {buf, cap, 0};
            ZSTD_CCtx_reset(c, ZSTD_reset_session_only);
            r = ZSTD_compressStream2(c, &ob, &ib, ZSTD_e_end);
            if (ZSTD_isError(r) || r) { fprintf(stderr, "compress: %s\n", ZSTD_getErrorName(r)); return 1; }
            r = ob.pos;
        } else {
            r = ZSTD_compress2(c, buf, cap, in + off, k);
            if (ZSTD_isError(r)) { fprintf(stderr, "compress: %s\n", ZSTD_getErrorName(r)); return 1; }
        }
        if (skip) {                                     /* magic 0x184D2A50, size 4, the frame's size (LE32) */
            unsigned char sk[12] = {0x50, 0x2A, 0x4D, 0x18, 4, 0, 0, 0};
            for (int i = 0; i < 4; i++) sk[8 + i] = (unsigned char)(r >> (8 * i));
            fwrite(sk, 1, sizeof sk, out);
        }
        fwrite(buf, 1, r, out);
        if (n == 0) break;
    }
    fclose(out);
    ZSTD_freeCCtx(c);
    free(buf);
    free(in);
    return 0;
}
