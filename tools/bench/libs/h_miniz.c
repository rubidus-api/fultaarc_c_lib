/* SPDX-License-Identifier: MIT */
/* h_miniz.c - miniz (vendor/miniz) in the library comparison: ZIP only, every file to a callback. MIT. */
#include "miniz.h"

#include "common.h"

static size_t cb(void *o, mz_uint64 ofs, const void *b, size_t n) {
    (void)o;
    (void)ofs;
    consume(b, n);
    return n;
}
static int run_once(const char *p) {
    mz_zip_archive z;
    memset(&z, 0, sizeof z);
    if (!mz_zip_reader_init_file(&z, p, 0)) return 1;
    int bad = 0;
    mz_uint n = mz_zip_reader_get_num_files(&z);
    for (mz_uint i = 0; i < n && !bad; i++) {
        if (mz_zip_reader_is_file_a_directory(&z, i)) continue;
        if (!mz_zip_reader_extract_to_callback(&z, i, cb, NULL, 0)) bad = 1;
        g_files++;
    }
    mz_zip_reader_end(&z);
    return bad;
}
