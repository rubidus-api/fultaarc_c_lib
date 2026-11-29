/* SPDX-License-Identifier: MIT */
/* test_stream.c - FultaArc: the forward-only read API (fulta_arc_stream_*), T031. MIT.
 *
 * Every tar-family and stream-wrapper fixture is read through the stream three ways (pushed into a sink; pulled 7
 * bytes at a time; from a reader that gives 1 to 13 bytes per call) and compared with fulta_arc_open on the same
 * file: the same entries in the same order (name, raw name, flags, size, time, mode) and the same bytes. Then: a
 * pipe fed by a thread, truncation and corruption of each wrapper (an error, never a clean end), the formats it does
 * not read, a caller allocator (nothing left; every allocation failing in turn), max_memory, nested calls from a
 * sink, keep_damaged, cancel, and peak memory that does not follow the archive's size. */
#include "fulta/arc.h"
#include "testlib.h"

#include <dirent.h>
#include <stdint.h>
#if !defined(_WIN32)
#include <pthread.h>
#include <unistd.h>
#endif

static uint32_t crc_t[256];
static void crc_init(void) {
    for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c >> 1) ^ ((c & 1) ? 0xEDB88320u : 0); crc_t[i] = c; }
}
typedef struct { uint32_t crc; uint64_t n; } acc_t;
static void acc(acc_t *a, const void *d, size_t n) {
    const uint8_t *p = d;
    for (size_t i = 0; i < n; i++) a->crc = crc_t[(a->crc ^ p[i]) & 0xFF] ^ (a->crc >> 8);
    a->n += n;
}
static fulta_arc_err_t acc_write(void *c, const void *d, size_t n) { acc((acc_t *)c, d, n); return FULTA_ARC_OK; }

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);
    uint8_t *b = malloc(sz > 0 ? (size_t)sz : 1);
    *n = b && fread(b, 1, (size_t)sz, f) == (size_t)sz ? (size_t)sz : 0;
    fclose(f);
    return b;
}

/* ---- what fulta_arc_open sees ---- */

#define MAXE 64
typedef struct {
    int n;
    char name[MAXE][400];
    uint8_t raw[MAXE][400];
    size_t raw_n[MAXE];
    uint32_t flags[MAXE], mode[MAXE];
    uint64_t size[MAXE];
    int64_t mtime[MAXE];
    acc_t data[MAXE];
    fulta_arc_err_t err[MAXE];
    fulta_arc_format_t format;
} listing_t;

static void put_entry(listing_t *L, const fulta_arc_entry_t *e) {
    int i = L->n++;
    snprintf(L->name[i], sizeof L->name[i], "%s", e->name);
    L->raw_n[i] = e->name_raw_size < sizeof L->raw[i] ? e->name_raw_size : sizeof L->raw[i];
    memcpy(L->raw[i], e->name_raw, L->raw_n[i]);
    L->flags[i] = e->flags;
    L->size[i] = e->size;
    L->mtime[i] = e->mtime;
    L->mode[i] = e->unix_mode;
    L->data[i] = (acc_t){~0u, 0};
}

static bool indexed(const char *path, const char *name, listing_t *L) {
    memset(L, 0, sizeof *L);
    fulta_arc_options_t o = {.name = name};
    fulta_arc_t *a = NULL;
    if (fulta_arc_open_file(path, &o, &a)) return false;
    L->format = fulta_arc_format(a);
    for (size_t i = 0; i < fulta_arc_count(a) && L->n < MAXE; i++) {
        put_entry(L, fulta_arc_entry(a, i));
        fulta_arc_sink_t s = {&L->data[L->n - 1], acc_write};
        L->err[L->n - 1] = fulta_arc_extract(a, i, &s);
    }
    fulta_arc_close(a);
    return true;
}

/* ---- readers ---- */

typedef struct { const uint8_t *p; size_t n, pos; unsigned step; } mem_rd_t;   /* step 0: all it can */
static fulta_arc_err_t mem_read(void *ctx, void *buf, size_t cap, size_t *got) {
    mem_rd_t *m = ctx;
    size_t k = m->n - m->pos;
    if (k > cap) k = cap;
    if (m->step) { size_t s = 1 + (m->pos * 7 + 3) % m->step; if (k > s) k = s; }
    memcpy(buf, m->p + m->pos, k);
    m->pos += k;
    *got = k;
    return FULTA_ARC_OK;
}

typedef enum { M_SINK, M_PULL7, M_TINYREADS } mode_t_;

/* Stream the bytes through the API into L; returns the code that ended it (FULTA_ARC_END on a clean end). */
static fulta_arc_err_t streamed(const uint8_t *p, size_t n, const char *name, mode_t_ mode, listing_t *L,
                                const fulta_arc_options_t *opt) {
    memset(L, 0, sizeof *L);
    mem_rd_t m = {p, n, 0, mode == M_TINYREADS ? 13u : 0u};
    fulta_arc_reader_t r = {.ctx = &m, .read = mem_read};
    fulta_arc_options_t o = opt ? *opt : (fulta_arc_options_t){0};
    o.name = name;
    fulta_arc_stream_t *s = NULL;
    fulta_arc_err_t e = fulta_arc_stream_open(&r, &o, &s);
    if (e) return e;
    L->format = fulta_arc_stream_format(s);
    const fulta_arc_entry_t *en;
    while ((e = fulta_arc_stream_next(s, &en)) == FULTA_ARC_OK && L->n < MAXE) {
        put_entry(L, en);
        acc_t *d = &L->data[L->n - 1];
        if (mode == M_PULL7) {
            uint8_t b[7];
            size_t got;
            while ((e = fulta_arc_stream_read(s, b, sizeof b, &got)) == FULTA_ARC_OK && got) acc(d, b, got);
        } else {
            fulta_arc_sink_t sk = {d, acc_write};
            e = fulta_arc_stream_extract(s, &sk);
        }
        L->err[L->n - 1] = e;
        if (e) break;
    }
    fulta_arc_stream_close(s);
    return e;
}

static bool same(const listing_t *a, const listing_t *b, bool tar, const char *what) {
    bool ok = a->n == b->n;
    CHECK(a->n == b->n, "%s: %d entries, the indexed reader %d", what, b->n, a->n);
    for (int i = 0; ok && i < a->n; i++) {
        bool eq = strcmp(a->name[i], b->name[i]) == 0 && a->data[i].crc == b->data[i].crc &&
                  a->data[i].n == b->data[i].n && a->err[i] == b->err[i];
        if (tar)
            eq = eq && a->raw_n[i] == b->raw_n[i] && memcmp(a->raw[i], b->raw[i], a->raw_n[i]) == 0 &&
                 /* SOLID: an indexed tar over 64 MiB is decoded again (D-051); the stream API reads it once */
                 (a->flags[i] & ~FULTA_ARC_ENTRY_SOLID) == (b->flags[i] & ~FULTA_ARC_ENTRY_SOLID) &&
                 a->size[i] == b->size[i] && a->mtime[i] == b->mtime[i] &&
                 a->mode[i] == b->mode[i];
        CHECK(eq, "%s: entry %d (%s / %s): flags %x/%x size %llu/%llu bytes %llu/%llu err %x/%x", what, i,
              a->name[i], b->name[i], a->flags[i], b->flags[i], (unsigned long long)a->size[i],
              (unsigned long long)b->size[i], (unsigned long long)a->data[i].n, (unsigned long long)b->data[i].n,
              a->err[i], b->err[i]);
        ok = ok && eq;
    }
    return ok;
}

static bool is_wrapper(fulta_arc_format_t f) {
    return f == FULTA_ARC_FORMAT_GZIP || f == FULTA_ARC_FORMAT_BZIP2 || f == FULTA_ARC_FORMAT_XZ ||
           f == FULTA_ARC_FORMAT_ZSTD || f == FULTA_ARC_FORMAT_LZIP || f == FULTA_ARC_FORMAT_COMPRESS;
}

static int g_files;

static void one_file(const char *path, const char *base) {
    listing_t want, got;
    if (!indexed(path, base, &want)) return;
    if (want.format != FULTA_ARC_FORMAT_TAR && !is_wrapper(want.format)) return;
    if (is_wrapper(want.format) && want.n == 1 && (want.flags[0] & FULTA_ARC_ENTRY_UNSUPPORTED)) return;  /* lzip multi-member */
    size_t n;
    uint8_t *p = slurp(path, &n);
    if (!p) return;
    g_files++;
    fulta_arc_err_t expect = FULTA_ARC_END;               /* data after a zstd's frames: the error the indexed gives */
    if (strstr(base, "frames-trailing.zst"))
        for (int i = 0; i < want.n; i++) if (want.err[i]) { expect = want.err[i]; break; }
    static const char *MN[] = {"sink", "pull 7", "1-13 byte reads"};
    for (int mode = 0; mode < 3; mode++) {
        char what[300];
        snprintf(what, sizeof what, "%s (%s)", path, MN[mode]);
        fulta_arc_err_t e = streamed(p, n, base, (mode_t_)mode, &got, NULL);
        CHECK(e == expect, "%s: ended with %x, the indexed reader's %x", what, e, expect);
        CHECK(got.format == want.format, "%s: format %d, indexed %d", what, got.format, want.format);
        same(&want, &got, want.format == FULTA_ARC_FORMAT_TAR, what);
    }
    /* stream_open_file gives the same */
    memset(&got, 0, sizeof got);
    fulta_arc_options_t o = {.name = base};
    fulta_arc_stream_t *s = NULL;
    CHECK(fulta_arc_stream_open_file(path, &o, &s) == FULTA_ARC_OK, "%s: open_file", path);
    if (s) {
        const fulta_arc_entry_t *en;
        fulta_arc_err_t e;
        while ((e = fulta_arc_stream_next(s, &en)) == FULTA_ARC_OK && got.n < MAXE) {
            put_entry(&got, en);
            fulta_arc_sink_t sk = {&got.data[got.n - 1], acc_write};
            got.err[got.n - 1] = fulta_arc_stream_extract(s, &sk);
        }
        CHECK(e == expect, "%s: open_file ended with %x, the indexed reader's %x", path, e, expect);
        same(&want, &got, want.format == FULTA_ARC_FORMAT_TAR, path);
        fulta_arc_stream_close(s);
    }
    free(p);
}

static void all_fixtures(const char *fx) {
    static const char *DIRS[] = {"stream", "tar", "lzip", "compress"};
    int dirs = 0;
    for (size_t d = 0; d < sizeof DIRS / sizeof *DIRS; d++) {
        char dir[512];
        snprintf(dir, sizeof dir, "%s/%s", fx, DIRS[d]);
        DIR *dh = opendir(dir);
        if (!dh) { SKIP("%s not found", dir); continue; }
        dirs++;
        struct dirent *de;
        while ((de = readdir(dh))) {
            if (de->d_name[0] == '.') continue;
            char path[1024];
            snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
            one_file(path, de->d_name);
        }
        closedir(dh);
    }
    if (dirs) CHECK(g_files >= 20, "fixtures compared: %d", g_files);
}

/* ---- a pipe fed by a thread ---- */

#if !defined(_WIN32)

typedef struct { int fd; const uint8_t *p; size_t n; } feed_t;
static void *feeder(void *arg) {
    feed_t *f = arg;
    for (size_t off = 0; off < f->n;) {
        size_t k = f->n - off < 3001 ? f->n - off : 3001;
        ssize_t w = write(f->fd, f->p + off, k);
        if (w <= 0) break;
        off += (size_t)w;
    }
    close(f->fd);
    return NULL;
}
static fulta_arc_err_t fd_read(void *ctx, void *buf, size_t cap, size_t *got) {
    ssize_t r = read(*(int *)ctx, buf, cap);
    if (r < 0) return FULTA_ARC_ERR_IO;
    *got = (size_t)r;
    return FULTA_ARC_OK;
}

static void pipe_test(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/pax.tar.gz", fx);
    listing_t want, got;
    size_t n;
    uint8_t *p = slurp(path, &n);
    if (!p || !indexed(path, "pax.tar.gz", &want)) { SKIP("pipe: %s", path); free(p); return; }
    int fds[2];
    CHECK(pipe(fds) == 0, "pipe");
    feed_t f = {fds[1], p, n};
    pthread_t th;
    pthread_create(&th, NULL, feeder, &f);
    fulta_arc_reader_t r = {.ctx = &fds[0], .read = fd_read};
    fulta_arc_stream_t *s = NULL;
    memset(&got, 0, sizeof got);
    fulta_arc_err_t e = fulta_arc_stream_open(&r, NULL, &s);
    CHECK(e == FULTA_ARC_OK, "pipe: open (%x)", e);
    if (s) {
        const fulta_arc_entry_t *en;
        while ((e = fulta_arc_stream_next(s, &en)) == FULTA_ARC_OK && got.n < MAXE) {
            put_entry(&got, en);
            fulta_arc_sink_t sk = {&got.data[got.n - 1], acc_write};
            got.err[got.n - 1] = fulta_arc_stream_extract(s, &sk);
        }
        CHECK(e == FULTA_ARC_END, "pipe: ended with %x", e);
        same(&want, &got, true, "pipe");
        fulta_arc_stream_close(s);
    }
    pthread_join(th, NULL);
    close(fds[0]);
    free(p);
}
#else
static void pipe_test(const char *fx) { (void)fx; SKIP("pipe: POSIX only"); }
#endif

/* ---- truncation and corruption ---- */

/* strict: the wrapper checks its end (a trailer, a check, an end marker), so no cut may end cleanly. Without one
 * (compress), a cut may end cleanly only where the tar is already complete: then every entry is whole. */
static void cut_test(const char *fx, const char *file, bool strict) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", fx, file);
    size_t n;
    uint8_t *p = slurp(path, &n);
    listing_t full;
    if (!p || n < 64 || streamed(p, n, file, M_SINK, &full, NULL) != FULTA_ARC_END) { SKIP("cut: %s", path); free(p); return; }
    int clean = 0, partial = 0, cuts = 0;
    for (size_t k = 0; k < 120; k++) {
        size_t len = k < 80 ? n * k / 80 : n - (k - 79);  /* spread over the file, then every one of its last 40 bytes */
        if (len >= n) continue;
        listing_t got;
        fulta_arc_err_t e = streamed(p, len, file, M_SINK, &got, NULL);
        cuts++;
        if (e != FULTA_ARC_END) continue;
        clean++;
        bool whole = got.n == full.n;
        for (int i = 0; whole && i < got.n; i++) whole = got.data[i].n == full.data[i].n && got.data[i].crc == full.data[i].crc;
        partial += !whole;
    }
    if (strict) CHECK(clean == 0, "%s: %d of %d cuts ended as if whole", file, clean, cuts);
    CHECK(partial == 0, "%s: %d cuts ended cleanly with an entry short", file, partial);
    free(p);
}

static fulta_arc_err_t flipped(const char *fx, const char *file, size_t from_end, bool keep_damaged, int *damaged) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", fx, file);
    size_t n;
    uint8_t *p = slurp(path, &n);
    if (!p || n <= from_end) { free(p); return FULTA_ARC_ERR_IO; }
    p[n - from_end] ^= 0x01;
    listing_t got;
    fulta_arc_options_t o = {.keep_damaged = keep_damaged};
    fulta_arc_err_t e = streamed(p, n, file, M_SINK, &got, &o);
    *damaged = 0;
    for (int i = 0; i < got.n; i++) *damaged += got.err[i] == FULTA_ARC_DAMAGED;
    free(p);
    return e;
}

static void corrupt_tests(const char *fx) {
    int dmg;
    char probe[512];
    snprintf(probe, sizeof probe, "%s/stream/pax.tar.gz", fx);
    FILE *have = fopen(probe, "rb");                                            /* the private fixtures are here or not */
    if (!have) { SKIP("corrupt: %s", probe); return; }
    fclose(have);
    fulta_arc_err_t e = flipped(fx, "stream/pax.tar.gz", 8, false, &dmg);       /* the trailer's CRC-32 */
    CHECK(e == FULTA_ARC_ERR_CHECKSUM, "gzip trailer CRC flipped -> CHECKSUM (got %x)", e);
    e = flipped(fx, "stream/pax.tar.gz", 4, false, &dmg);                       /* ISIZE */
    CHECK(e == FULTA_ARC_ERR_CORRUPT, "gzip trailer ISIZE flipped -> CORRUPT (got %x)", e);
    e = flipped(fx, "stream/pax.tar.xz", 13, false, &dmg);                      /* the index CRC */
    CHECK(e == FULTA_ARC_ERR_CORRUPT, "xz index CRC flipped -> CORRUPT (got %x)", e);
    e = flipped(fx, "stream/pax.tar.xz", 2, false, &dmg);                       /* the footer magic */
    CHECK(e == FULTA_ARC_ERR_CORRUPT, "xz footer flipped -> CORRUPT (got %x)", e);
    e = flipped(fx, "stream/blob.bin.gz", 8, true, &dmg);                       /* keep_damaged, a raw entry */
    CHECK(e == FULTA_ARC_DAMAGED && dmg == 1, "keep_damaged: the read meets CHECKSUM -> DAMAGED once (got %x, %d)", e, dmg);
    e = flipped(fx, "tar/gnu.tar.lz", 20, false, &dmg);                         /* lzip trailer CRC-32 */
    CHECK(e == FULTA_ARC_ERR_CHECKSUM, "lzip trailer CRC flipped -> CHECKSUM (got %x)", e);
    e = flipped(fx, "tar/gnu.tar.lz", 4, false, &dmg);                          /* lzip member size */
    CHECK(e == FULTA_ARC_ERR_CORRUPT, "lzip member size flipped -> CORRUPT (got %x)", e);

    /* an xz index that lists a block's sizes wrong, its CRC made right again: the records do not match the blocks */
    {
        char xp[512];
        snprintf(xp, sizeof xp, "%s/stream/pax.tar.xz", fx);
        size_t xn;
        uint8_t *x = slurp(xp, &xn);
        if (x && xn > 64) {
            const uint8_t *ft = x + xn - 12;
            size_t isize = ((size_t)(ft[4] | ft[5] << 8 | ft[6] << 16 | (uint32_t)ft[7] << 24) + 1) * 4;
            uint8_t *ix = x + xn - 12 - isize;
            size_t q = 1;
            while (ix[q] & 0x80) q++;                     /* past the record count */
            ix[q + 1] ^= 0x01;                            /* the first record's unpadded size, low bits */
            acc_t c = {~0u, 0};
            acc(&c, ix, isize - 4);
            uint32_t v = ~c.crc;
            ix[isize - 4] = (uint8_t)v; ix[isize - 3] = (uint8_t)(v >> 8); ix[isize - 2] = (uint8_t)(v >> 16); ix[isize - 1] = (uint8_t)(v >> 24);
            listing_t got;
            fulta_arc_err_t r = streamed(x, xn, "x.tar.xz", M_SINK, &got, NULL);
            CHECK(r == FULTA_ARC_ERR_CORRUPT, "xz index records against the blocks -> CORRUPT (got %x)", r);
        } else SKIP("xz index: %s", xp);
        free(x);
    }

    /* an xz block check: the first block's check sits before the second block header; flip inside the data instead
       and expect a decode or check error */
    char path[512];
    snprintf(path, sizeof path, "%s/stream/pax.blocks-sha256.tar.xz", fx);
    size_t n;
    uint8_t *p = slurp(path, &n);
    if (p) {
        int bad = 0;
        for (size_t k = 1; k <= 9; k++) {
            uint8_t *q = malloc(n);
            memcpy(q, p, n);
            q[n * k / 10] ^= 0x40;
            listing_t got;
            fulta_arc_err_t r = streamed(q, n, "x.tar.xz", M_SINK, &got, NULL);
            bad += r != FULTA_ARC_END;
            free(q);
        }
        CHECK(bad == 9, "xz sha256 blocks: a flipped bit in each tenth is refused (%d of 9)", bad);
        free(p);
    }
}

/* ---- formats it does not read, arguments ---- */

static void refusals(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/zip7z/archives", fx);
    DIR *dh = opendir(path);
    struct dirent *de;
    int zips = 0;
    while (dh && (de = readdir(dh)) && zips < 3) {
        size_t l = strlen(de->d_name);
        if (l < 5 || (strcmp(de->d_name + l - 4, ".zip") && strcmp(de->d_name + l - 3, ".7z"))) continue;
        char f[1024];
        snprintf(f, sizeof f, "%s/%s", path, de->d_name);
        fulta_arc_stream_t *s = (fulta_arc_stream_t *)1;
        fulta_arc_err_t e = fulta_arc_stream_open_file(f, NULL, &s);
        CHECK(e == FULTA_ARC_ERR_UNSUPPORTED && s == NULL, "%s: UNSUPPORTED (got %x)", f, e);
        zips++;
    }
    if (dh) closedir(dh);
    if (!zips) SKIP("no zip7z fixture");
    uint8_t junk[3000];
    for (size_t i = 0; i < sizeof junk; i++) junk[i] = (uint8_t)(i * 131 + 7);
    listing_t got;
    CHECK(streamed(junk, sizeof junk, "x", M_SINK, &got, NULL) == FULTA_ARC_ERR_NOT_ARCHIVE, "junk -> NOT_ARCHIVE");
    CHECK(streamed(junk, 0, "x", M_SINK, &got, NULL) == FULTA_ARC_ERR_NOT_ARCHIVE, "empty -> NOT_ARCHIVE");
    fulta_arc_stream_t *s = (fulta_arc_stream_t *)1;
    fulta_arc_reader_t none = {0};
    CHECK(fulta_arc_stream_open(&none, NULL, &s) == FULTA_ARC_ERR_INVALID_ARG && s == NULL, "no read -> INVALID_ARG");
    CHECK(fulta_arc_stream_open(NULL, NULL, &s) == FULTA_ARC_ERR_INVALID_ARG, "NULL reader");
    CHECK(fulta_arc_stream_open_file(NULL, NULL, &s) == FULTA_ARC_ERR_INVALID_ARG, "NULL path");
    CHECK(fulta_arc_stream_open_file("/nonexistent/x.tar", NULL, &s) != FULTA_ARC_OK && s == NULL, "missing file");
    const fulta_arc_entry_t *en;
    size_t g;
    CHECK(fulta_arc_stream_next(NULL, &en) == FULTA_ARC_ERR_INVALID_ARG, "next(NULL)");
    CHECK(fulta_arc_stream_read(NULL, junk, 1, &g) == FULTA_ARC_ERR_INVALID_ARG, "read(NULL)");
    CHECK(fulta_arc_stream_format(NULL) == FULTA_ARC_FORMAT_UNKNOWN, "format(NULL)");
    fulta_arc_stream_close(NULL);
}

/* ---- allocator, limits, callbacks ---- */

static long g_live, g_fail_at = -1, g_calls;
static size_t g_bytes, g_peak;
typedef struct { size_t n; } hdr_t;   /* a size prefix, max-aligned */
#define HDR 16
static void *t_alloc(void *c, size_t n, size_t al) {
    (void)c; (void)al;
    if (g_fail_at >= 0 && g_calls++ == g_fail_at) return NULL;
    uint8_t *p = malloc(n + HDR);
    if (!p) return NULL;
    ((hdr_t *)p)->n = n;
    g_live++;
    g_bytes += n;
    if (g_bytes > g_peak) g_peak = g_bytes;
    return p + HDR;
}
static void t_free(void *c, void *ptr) {
    (void)c;
    if (!ptr) return;
    uint8_t *p = (uint8_t *)ptr - HDR;
    g_bytes -= ((hdr_t *)p)->n;
    g_live--;
    free(p);
}
static void *t_realloc(void *c, void *ptr, size_t o, size_t n, size_t al) {
    (void)o;
    if (!ptr) return t_alloc(c, n, al);
    if (!n) { t_free(c, ptr); return NULL; }
    void *q = t_alloc(c, n, al);
    if (!q) return NULL;
    size_t old = ((hdr_t *)((uint8_t *)ptr - HDR))->n;
    memcpy(q, ptr, old < n ? old : n);
    t_free(c, ptr);
    return q;
}
static const fulta_arc_allocator_t TA = {t_alloc, t_realloc, t_free, NULL};

static void allocator_tests(const char *fx) {
    static const char *FILES[] = {"stream/pax.tar.gz", "stream/pax.tar.xz", "stream/pax.tar.bz2", "stream/pax.tar.zst",
                                  "tar/gnu.tar.lz", "tar/gnu.tar.Z", "stream/blob.bin.gz", "stream/gnu.tar"};
    for (size_t f = 0; f < sizeof FILES / sizeof *FILES; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/%s", fx, FILES[f]);
        size_t n;
        uint8_t *p = slurp(path, &n);
        if (!p) { SKIP("%s", path); continue; }
        fulta_arc_options_t o = {.allocator = TA};
        listing_t got;
        g_fail_at = -1;
        g_peak = g_bytes = 0;
        fulta_arc_err_t e = streamed(p, n, FILES[f], M_SINK, &got, &o);
        CHECK(e == FULTA_ARC_END && g_live == 0, "%s under a caller allocator: %x, %ld blocks left", FILES[f], e, g_live);
        int crashed_free = 0, ok_runs = 0;
        for (long k = 0; k < 400; k++) {                  /* every allocation failing in turn */
            g_fail_at = k;
            g_calls = 0;
            e = streamed(p, n, FILES[f], M_SINK, &got, &o);
            if (g_live) crashed_free++;
            g_live = 0;
            if (e == FULTA_ARC_END) { ok_runs++; if (g_calls <= k) break; }   /* no allocation left to fail */
        }
        g_fail_at = -1;
        CHECK(crashed_free == 0, "%s: blocks left after a failed allocation in %d runs", FILES[f], crashed_free);
        free(p);
    }

    /* peak memory follows the decoder, not the archive: the 590 KiB tar inside gzip */
    char path[512];
    snprintf(path, sizeof path, "%s/stream/pax.tar.gz", fx);
    size_t n;
    uint8_t *p = slurp(path, &n);
    if (p) {
        fulta_arc_options_t o = {.allocator = TA};
        listing_t got;
        g_peak = g_bytes = 0;
        streamed(p, n, "pax.tar.gz", M_SINK, &got, &o);
        CHECK(g_peak < 256 * 1024, "pax.tar.gz streamed with a peak of %zu bytes (< 256 KiB)", g_peak);
        size_t sp = g_peak;
        g_peak = g_bytes = 0;
        fulta_arc_t *a = NULL;
        if (fulta_arc_open_memory(p, n, &o, &a) == FULTA_ARC_OK) fulta_arc_close(a);
        CHECK(g_peak > 2 * sp, "indexed open holds the tar (%zu bytes) where the stream did not (%zu)", g_peak, sp);
        free(p);
    }

    /* A wrapper opened by index names its one entry from the archive name. If that allocation fails, the open must
       fail with NOMEM: it once went on silently with the name "data". Every allocation fails in turn. */
    static const char *RAW[][2] = {{"stream/blob.bin.gz", "blob.bin"}, {"stream/blob.bin.bz2", "blob.bin"},
                                   {"stream/blob.bin.xz", "blob.bin"}, {"lzip/small.lz", "small"},
                                   {"compress/tiny.Z", "tiny"}};
    for (size_t f = 0; f < sizeof RAW / sizeof *RAW; f++) {
        snprintf(path, sizeof path, "%s/%s", fx, RAW[f][0]);
        p = slurp(path, &n);
        if (!p) { SKIP("%s", path); continue; }
        const char *base = strrchr(RAW[f][0], '/') + 1;
        fulta_arc_options_t o = {.allocator = TA, .name = base};
        int wrong = 0, opened = 0, failed = 0;
        for (long k = 0; k < 400; k++) {
            g_fail_at = k;
            g_calls = 0;
            fulta_arc_t *a = NULL;
            fulta_arc_err_t e = fulta_arc_open_memory(p, n, &o, &a);
            if (!e) {
                opened++;
                if (fulta_arc_count(a) != 1 || strcmp(fulta_arc_entry(a, 0)->name, RAW[f][1])) {
                    wrong++;
                    CHECK(false, "%s, allocation %ld failing: entry '%s'", RAW[f][0], k, fulta_arc_entry(a, 0)->name);
                }
                fulta_arc_close(a);
            } else if (e == FULTA_ARC_ERR_NOMEM) failed++;
            else { wrong++; CHECK(false, "%s, allocation %ld failing: open 0x%x", RAW[f][0], k, e); }
            g_live = 0;
            if (g_calls <= k) break;
        }
        g_fail_at = -1;
        CHECK(wrong == 0 && opened > 0 && failed > 0, "%s: names under allocation failure: %d wrong, %d opened, %d NOMEM",
              RAW[f][0], wrong, opened, failed);
        free(p);
    }

    snprintf(path, sizeof path, "%s/stream/pax.tar.xz", fx);   /* xz -6: an 8 MiB dictionary */
    p = slurp(path, &n);
    if (p) {
        fulta_arc_options_t o = {.max_memory = 1 << 20};
        listing_t got;
        fulta_arc_err_t e = streamed(p, n, "pax.tar.xz", M_SINK, &got, &o);
        CHECK(e == FULTA_ARC_ERR_LIMIT, "max_memory 1 MiB on xz -6 -> LIMIT (got %x)", e);
        o = (fulta_arc_options_t){.max_dictionary = 1 << 20};
        e = streamed(p, n, "pax.tar.xz", M_SINK, &got, &o);
        CHECK(e == FULTA_ARC_ERR_LIMIT, "max_dictionary 1 MiB on xz -6 -> LIMIT (got %x)", e);
        free(p);
    }
}

typedef struct { fulta_arc_stream_t *s; fulta_arc_err_t inner_read, inner_next; int calls; } nest_t;
static fulta_arc_err_t nest_write(void *c, const void *d, size_t n) {
    (void)d; (void)n;
    nest_t *t = c;
    uint8_t b[4];
    size_t g;
    const fulta_arc_entry_t *en;
    if (!t->calls++) { t->inner_read = fulta_arc_stream_read(t->s, b, 4, &g); t->inner_next = fulta_arc_stream_next(t->s, &en); }
    return FULTA_ARC_OK;
}
static int g_cancel_after;
static int cancel_cb(void *c) { (void)c; return --g_cancel_after < 0; }

static void callback_tests(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/pax.tar.gz", fx);
    fulta_arc_stream_t *s = NULL;
    if (fulta_arc_stream_open_file(path, NULL, &s)) { SKIP("callbacks: %s", path); return; }
    const fulta_arc_entry_t *en;
    nest_t t = {s, 0, 0, 0};
    while (fulta_arc_stream_next(s, &en) == FULTA_ARC_OK && !(en->size > 1000)) {}
    fulta_arc_sink_t sk = {&t, nest_write};
    CHECK(fulta_arc_stream_extract(s, &sk) == FULTA_ARC_OK, "nested: extract");
    CHECK(t.inner_read == FULTA_ARC_ERR_INVALID_ARG && t.inner_next == FULTA_ARC_ERR_INVALID_ARG,
          "a sink calling into its stream -> INVALID_ARG (%x %x)", t.inner_read, t.inner_next);
    /* entries skipped without reading list the same as read ones */
    int left = 0;
    while (fulta_arc_stream_next(s, &en) == FULTA_ARC_OK) left++;
    CHECK(left > 3, "skipping unread entries: %d more", left);
    size_t g;
    uint8_t b[4];
    CHECK(fulta_arc_stream_read(s, b, 4, &g) == FULTA_ARC_ERR_INVALID_ARG, "read after the end -> INVALID_ARG");
    CHECK(fulta_arc_stream_next(s, &en) == FULTA_ARC_END, "END again");
    fulta_arc_stream_close(s);

    /* cancel: the stream stops with CANCELLED */
    fulta_arc_options_t o = {.cancel = cancel_cb};
    g_cancel_after = 3;
    size_t n;
    uint8_t *p = slurp(path, &n);
    listing_t got;
    fulta_arc_err_t e = streamed(p, n, "pax.tar.gz", M_SINK, &got, &o);
    CHECK(e == FULTA_ARC_ERR_CANCELLED, "cancel -> CANCELLED (got %x)", e);
    free(p);

    /* a raw wrapper entry: the name from options.name, unknown size, bytes as the indexed reader gives them */
    snprintf(path, sizeof path, "%s/stream/blob.bin.xz", fx);
    fulta_arc_options_t on = {.name = "dir/blob.bin.xz"};
    if (fulta_arc_stream_open_file(path, &on, &s) == FULTA_ARC_OK) {
        CHECK(fulta_arc_stream_format(s) == FULTA_ARC_FORMAT_XZ, "raw: format xz");
        CHECK(fulta_arc_stream_next(s, &en) == FULTA_ARC_OK && strcmp(en->name, "blob.bin") == 0 &&
              (en->flags & FULTA_ARC_ENTRY_UNKNOWN_SIZE), "raw: one entry 'blob.bin', size unknown");
        acc_t a = {~0u, 0};
        fulta_arc_sink_t ak = {&a, acc_write};
        CHECK(fulta_arc_stream_extract(s, &ak) == FULTA_ARC_OK && a.n == 100000, "raw: 100000 bytes (%llu)",
              (unsigned long long)a.n);
        CHECK(fulta_arc_stream_next(s, &en) == FULTA_ARC_END, "raw: then END");
        fulta_arc_stream_close(s);
    } else SKIP("raw: %s", path);
}

int main(void) {
    crc_init();
    const char *fx = t_fixtures();
    all_fixtures(fx);
    pipe_test(fx);
    static const char *CUTS[] = {"stream/pax.tar.gz", "stream/pax.tar.xz", "stream/pax.blocks-crc32.tar.xz",
                                 "stream/pax.two-streams.tar.xz", "stream/pax.tar.bz2", "stream/pax.tar.zst",
                                 "tar/gnu.tar.lz", "tar/gnu.tar.Z", "stream/blob.bin.gz", "stream/blob.bin.xz"};
    for (size_t i = 0; i < sizeof CUTS / sizeof *CUTS; i++) cut_test(fx, CUTS[i], !strstr(CUTS[i], ".Z"));
    corrupt_tests(fx);
    refusals(fx);
    allocator_tests(fx);
    callback_tests(fx);
    return t_report("test_stream");
}
