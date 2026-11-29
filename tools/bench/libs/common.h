/* SPDX-License-Identifier: MIT */
/* common.h - FultaArc: the shared timing loop of the library comparison harnesses (tools/bench/libs). MIT.
 *
 *   h_<lib> ARCHIVE REPEAT
 *
 * One untimed run checks the output (CRC-32 over the concatenated bytes of every regular entry, in archive order),
 * then REPEAT timed runs; prints files, bytes, crc and the best process CPU and wall time. Peak memory is not
 * printed here: measure it with `run` (fork/exec/wait4), since a parent's ru_maxrss survives exec. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "zlib.h"

static int g_verify;
static uint32_t g_crc;
static uint64_t g_bytes;
static size_t g_files;

static inline void consume(const void *p, size_t n) {
    if (!n) return;                       /* a library may end an entry with an empty block and a NULL pointer */
    g_bytes += n;
    if (g_verify) g_crc = (uint32_t)crc32_z(g_crc, p, n);
}
static double now(clockid_t c) {
    struct timespec t;
    clock_gettime(c, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static int run_once(const char *path);    /* 0 on success */

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s ARCHIVE REPEAT\n", argv[0]); return 2; }
    int rep = atoi(argv[2]);
    double bw = 0, bc = 0;
    g_verify = 1;
    if (run_once(argv[1])) { printf("ERROR\n"); return 1; }
    uint32_t crc = g_crc;
    uint64_t bytes = g_bytes;
    size_t files = g_files;
    g_verify = 0;
    for (int r = 0; r < rep; r++) {
        g_bytes = 0;
        g_files = 0;
        double w = now(CLOCK_MONOTONIC), c = now(CLOCK_PROCESS_CPUTIME_ID);
        if (run_once(argv[1])) { printf("ERROR\n"); return 1; }
        w = now(CLOCK_MONOTONIC) - w;
        c = now(CLOCK_PROCESS_CPUTIME_ID) - c;
        if (!r || w < bw) bw = w;
        if (!r || c < bc) bc = c;
    }
    printf("files=%zu bytes=%llu crc=%08x cpu=%.3f wall=%.3f\n", files, (unsigned long long)bytes, crc, bc, bw);
    return 0;
}
