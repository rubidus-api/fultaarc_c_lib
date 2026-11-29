/* SPDX-License-Identifier: MIT */
/* h_fultaarc.c - FultaArc in the library comparison: open, extract every file into a dropping sink. MIT. */
#include "fulta/arc.h"

#include "common.h"

static fulta_arc_err_t drop(void *c, const void *d, size_t n) {
    (void)c;
    consume(d, n);
    return FULTA_ARC_OK;
}
static int run_once(const char *p) {
    fulta_arc_t *a = NULL;
    if (fulta_arc_open_file(p, NULL, &a)) return 1;
    int bad = 0;
    for (size_t i = 0; i < fulta_arc_count(a) && !bad; i++) {
        if (fulta_arc_entry(a, i)->flags & FULTA_ARC_ENTRY_DIR) continue;
        fulta_arc_sink_t s = {NULL, drop};
        if (fulta_arc_extract(a, i, &s)) bad = 1;
        g_files++;
    }
    fulta_arc_close(a);
    return bad;
}
