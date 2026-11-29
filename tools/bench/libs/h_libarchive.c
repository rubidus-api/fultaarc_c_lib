/* SPDX-License-Identifier: MIT */
/* h_libarchive.c - libarchive in the library comparison: read every regular entry's data blocks. MIT.
 * Uses only libarchive's public API (archive.h, archive_entry.h). */
#include "archive.h"
#include "archive_entry.h"

#include "common.h"

static int run_once(const char *p) {
    struct archive *a = archive_read_new();
    archive_read_support_filter_all(a);
    archive_read_support_format_all(a);
    if (archive_read_open_filename(a, p, 65536) != ARCHIVE_OK) {
        fprintf(stderr, "%s\n", archive_error_string(a));
        archive_read_free(a);
        return 1;
    }
    struct archive_entry *e;
    int r, bad = 0;
    while (!bad && (r = archive_read_next_header(a, &e)) == ARCHIVE_OK) {
        if (archive_entry_filetype(e) != AE_IFREG) continue;
        const void *b;
        size_t n;
        la_int64_t off;
        int k;
        while ((k = archive_read_data_block(a, &b, &n, &off)) == ARCHIVE_OK) consume(b, n);
        if (k != ARCHIVE_EOF) { fprintf(stderr, "%s\n", archive_error_string(a)); bad = 1; }
        g_files++;
    }
    if (!bad && r != ARCHIVE_EOF) bad = 1;
    archive_read_free(a);
    return bad;
}
