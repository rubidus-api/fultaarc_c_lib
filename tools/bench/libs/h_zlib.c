/* SPDX-License-Identifier: MIT */
/* h_zlib.c - zlib gzread in the library comparison: the decompression floor for a .tar.gz (no tar parsing). MIT. */
#include "common.h"

static int run_once(const char *p) {
    gzFile f = gzopen(p, "rb");
    if (!f) return 1;
    gzbuffer(f, 1 << 17);
    static unsigned char buf[1 << 17];
    int n;
    while ((n = gzread(f, buf, sizeof buf)) > 0) consume(buf, (size_t)n);
    g_files = 1;
    gzclose(f);
    return n < 0;
}
