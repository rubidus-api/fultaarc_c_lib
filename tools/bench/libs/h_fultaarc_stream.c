/* SPDX-License-Identifier: MIT */
/* h_fultaarc_stream.c - FultaArc's forward-only API in the library comparison: every entry pushed into a dropping
 * sink, the file read front to back. FA_THREADS=N (or "max") sets options.threads (RFC-0005); with threads, compare
 * the wall time as well as the CPU time, which counts every thread. MIT. */
#include "fulta/arc.h"

#include <stdlib.h>
#include <string.h>

#include "common.h"

static fulta_arc_err_t drop(void *c, const void *d, size_t n) {
    (void)c;
    consume(d, n);
    return FULTA_ARC_OK;
}
static int run_once(const char *p) {
    fulta_arc_stream_t *s = NULL;
    fulta_arc_options_t o = {0};
    const char *t = getenv("FA_THREADS");
    if (t && *t) o.threads = strcmp(t, "max") == 0 ? FULTA_ARC_THREADS_MAX : (unsigned)strtoul(t, NULL, 10);
    if (fulta_arc_stream_open_file(p, &o, &s)) return 1;
    const fulta_arc_entry_t *en;
    fulta_arc_err_t e;
    while ((e = fulta_arc_stream_next(s, &en)) == FULTA_ARC_OK) {
        if (en->flags & FULTA_ARC_ENTRY_DIR) continue;
        fulta_arc_sink_t sk = {NULL, drop};
        if ((e = fulta_arc_stream_extract(s, &sk))) break;
        g_files++;
    }
    fulta_arc_stream_close(s);
    return e != FULTA_ARC_END;
}
