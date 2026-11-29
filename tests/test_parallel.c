/* SPDX-License-Identifier: MIT */
/* test_parallel.c - FultaArc: parallel decoding (RFC-0005), T032. MIT.
 *
 * Every xz fixture of the stream set is read at threads 0 (the reference), 2, 3, 4, 8 and FULTA_ARC_THREADS_MAX,
 * through the stream API (into a sink, pulled 7 bytes at a time, from a reader of 1-13 bytes per call) and through
 * fulta_arc_open_file. Every run must give the reference's entries, bytes and errors. Then the same comparison over
 * damaged copies: a bit flipped at spread points of a multi-block file and the file cut at spread points. The final
 * code must be the same, and so must every entry before the first failing one. Also: max_memory too small for any
 * part (it decodes in line, with the same result), a caller allocator (nothing left, every allocation failing in turn
 * at 2 threads), cancel, and repeated runs of one file giving one result. */
#include "fulta/arc.h"
#include "core/internal.h"
#include "testlib.h"

#include <stdatomic.h>
#include <stdint.h>
#include "proven_sys_thread.h"   /* the test executor's threads */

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

#define MAXE 64
typedef struct {
    int n;
    char name[MAXE][200];
    acc_t data[MAXE];
    fulta_arc_err_t err[MAXE];
    fulta_arc_err_t end;                /* the code that ended the run */
} listing_t;

typedef struct { const uint8_t *p; size_t n, pos; unsigned step; } mem_rd_t;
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

typedef enum { M_SINK, M_PULL7, M_TINY } mode_t_;

static void streamed(const uint8_t *p, size_t n, const char *name, mode_t_ mode, const fulta_arc_options_t *opt,
                     listing_t *L) {
    memset(L, 0, sizeof *L);
    mem_rd_t m = {p, n, 0, mode == M_TINY ? 13u : 0u};
    fulta_arc_reader_t r = {.ctx = &m, .read = mem_read};
    fulta_arc_options_t o = *opt;
    o.name = name;
    fulta_arc_stream_t *s = NULL;
    fulta_arc_err_t e = fulta_arc_stream_open(&r, &o, &s);
    if (e) { L->end = e; return; }
    const fulta_arc_entry_t *en;
    while ((e = fulta_arc_stream_next(s, &en)) == FULTA_ARC_OK && L->n < MAXE) {
        int i = L->n++;
        snprintf(L->name[i], sizeof L->name[i], "%s", en->name);
        L->data[i] = (acc_t){~0u, 0};
        if (mode == M_PULL7) {
            uint8_t b[7];
            size_t got;
            while ((e = fulta_arc_stream_read(s, b, sizeof b, &got)) == FULTA_ARC_OK && got) acc(&L->data[i], b, got);
        } else {
            fulta_arc_sink_t sk = {&L->data[i], acc_write};
            e = fulta_arc_stream_extract(s, &sk);
        }
        L->err[i] = e;
        if (e) break;
    }
    L->end = e;
    fulta_arc_stream_close(s);
}

static void indexed(const char *path, const char *name, const fulta_arc_options_t *opt, listing_t *L) {
    memset(L, 0, sizeof *L);
    fulta_arc_options_t o = *opt;
    o.name = name;
    fulta_arc_t *a = NULL;
    if ((L->end = fulta_arc_open_file(path, &o, &a))) return;
    for (size_t i = 0; i < fulta_arc_count(a) && L->n < MAXE; i++) {
        int k = L->n++;
        snprintf(L->name[k], sizeof L->name[k], "%s", fulta_arc_entry(a, i)->name);
        L->data[k] = (acc_t){~0u, 0};
        fulta_arc_sink_t s = {&L->data[k], acc_write};
        L->err[k] = fulta_arc_extract(a, i, &s);
    }
    fulta_arc_close(a);
}

/* the indexed reader over memory (a bare .xz, a ZIP entry of method 95) */
static void indexed_mem(const uint8_t *p, size_t n, const char *name, const fulta_arc_options_t *opt, listing_t *L) {
    memset(L, 0, sizeof *L);
    fulta_arc_options_t o = *opt;
    o.name = name;
    fulta_arc_t *a = NULL;
    if ((L->end = fulta_arc_open_memory(p, n, &o, &a))) return;
    for (size_t i = 0; i < fulta_arc_count(a) && L->n < MAXE; i++) {
        int k = L->n++;
        snprintf(L->name[k], sizeof L->name[k], "%s", fulta_arc_entry(a, i)->name);
        L->data[k] = (acc_t){~0u, 0};
        fulta_arc_sink_t s = {&L->data[k], acc_write};
        L->err[k] = fulta_arc_extract(a, i, &s);
    }
    fulta_arc_close(a);
}

/* exact: every entry equal. Otherwise (a damaged input) the end code and every entry before the first failure. */
static bool same(const listing_t *a, const listing_t *b, bool exact, const char *what) {
    bool ok = a->end == b->end;
    CHECK(a->end == b->end, "%s: ended 0x%x, the reference 0x%x", what, b->end, a->end);
    if (exact) {
        ok = ok && a->n == b->n;
        CHECK(a->n == b->n, "%s: %d entries, the reference %d", what, b->n, a->n);
    }
    int n = a->n < b->n ? a->n : b->n;
    for (int i = 0; ok && i < n; i++) {
        if (!exact && (a->err[i] || b->err[i])) {
            CHECK(a->err[i] == b->err[i], "%s: entry %d error 0x%x, the reference 0x%x", what, i, b->err[i], a->err[i]);
            ok = a->err[i] == b->err[i];
            break;
        }
        bool eq = !strcmp(a->name[i], b->name[i]) && a->data[i].crc == b->data[i].crc && a->data[i].n == b->data[i].n &&
                  a->err[i] == b->err[i];
        CHECK(eq, "%s: entry %d (%s): bytes %llu/%llu err 0x%x/0x%x", what, i, a->name[i],
              (unsigned long long)b->data[i].n, (unsigned long long)a->data[i].n, b->err[i], a->err[i]);
        ok = eq;
    }
    return ok;
}

static const unsigned THREADS[] = {2, 3, 4, 8, FULTA_ARC_THREADS_MAX};
#define NT (sizeof THREADS / sizeof *THREADS)

static void whole_files(const char *fx) {
    static const char *files[] = {"pax.tar.xz", "pax.blocks-crc32.tar.xz", "pax.blocks-none.tar.xz",
                                  "pax.blocks-sha256.tar.xz", "pax.two-streams.tar.xz", "blob.bin.xz"};
    for (size_t f = 0; f < sizeof files / sizeof *files; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, files[f]);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("%s: not found", path); free(p); continue; }
        static listing_t ref, got;
        fulta_arc_options_t o0 = {0};
        for (int mode = M_SINK; mode <= M_TINY; mode++) {
            streamed(p, n, files[f], (mode_t_)mode, &o0, &ref);
            CHECK(ref.end == FULTA_ARC_END && ref.n > 0, "%s: the reference read (0x%x, %d entries)", files[f], ref.end, ref.n);
            for (size_t t = 0; t < NT; t++) {
                fulta_arc_options_t o = {.threads = THREADS[t]};
                char what[300];
                snprintf(what, sizeof what, "%s stream mode %d threads %u", files[f], mode, THREADS[t]);
                streamed(p, n, files[f], (mode_t_)mode, &o, &got);
                same(&ref, &got, true, what);
            }
        }
        indexed(path, files[f], &o0, &ref);
        for (size_t t = 0; t < NT; t++) {
            fulta_arc_options_t o = {.threads = THREADS[t]};
            char what[300];
            snprintf(what, sizeof what, "%s indexed threads %u", files[f], THREADS[t]);
            indexed(path, files[f], &o, &got);
            same(&ref, &got, true, what);
        }
        free(p);
    }
}

/* a damaged multi-block file: flipped bits and cuts, at threads 0 against 2 and 4 */
static void damaged(const char *fx, const char *file, int points) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/%s", fx, file);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || n < 64) { SKIP("%s: not found", path); free(p); return; }
    uint8_t *q = malloc(n);
    static listing_t ref, got;
    fulta_arc_options_t o0 = {0};
    int differ = 0, errors = 0;
    for (int k = 0; k < points; k++) {
        size_t at = 12 + (size_t)((uint64_t)(n - 13) * (uint64_t)k / (uint64_t)points);
        memcpy(q, p, n);
        q[at] ^= (uint8_t)(1u << (k % 8));
        streamed(q, n, file, M_SINK, &o0, &ref);
        if (ref.end != FULTA_ARC_END) errors++;
        for (unsigned t = 2; t <= 4; t += 2) {
            fulta_arc_options_t o = {.threads = t};
            streamed(q, n, file, M_SINK, &o, &got);
            char what[300];
            snprintf(what, sizeof what, "%s flip at %zu threads %u", file, at, t);
            if (!same(&ref, &got, false, what)) differ++;
        }
        size_t cut = 1 + (size_t)((uint64_t)(n - 1) * (uint64_t)k / (uint64_t)points);
        streamed(p, cut, file, M_PULL7, &o0, &ref);
        for (unsigned t = 2; t <= 4; t += 2) {
            fulta_arc_options_t o = {.threads = t};
            streamed(p, cut, file, M_PULL7, &o, &got);
            char what[300];
            snprintf(what, sizeof what, "%s cut at %zu threads %u", file, cut, t);
            CHECK(got.end != FULTA_ARC_END || cut == n, "%s: a cut file ended cleanly", what);
            if (!same(&ref, &got, false, what)) differ++;
        }
    }
    CHECK(errors > points / 4, "%s: flips found (%d of %d)", file, errors, points);
    CHECK(differ == 0, "%s: %d damaged runs differ from one thread", file, differ);
    free(q);
    free(p);
}

/* ---- damage aimed at each block: its padding, its check, and its header's sizes (header CRC made right again) ---- */
static uint32_t crc32_of(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    for (size_t i = 0; i < n; i++) c = crc_t[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return ~c;
}
static size_t vli(const uint8_t *p, size_t n, uint64_t *v) {
    *v = 0;
    for (size_t i = 0; i < n && i < 9; i++) {
        *v |= (uint64_t)(p[i] & 0x7F) << (7 * i);
        if (!(p[i] & 0x80)) return i + 1;
    }
    return 0;
}
static size_t put_vli(uint8_t *p, uint64_t v) {
    size_t i = 0;
    while (v >= 0x80) { p[i++] = (uint8_t)(v | 0x80); v >>= 7; }
    p[i++] = (uint8_t)v;
    return i;
}

static void aimed(const char *fx, const char *file, bool idx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/%s", fx, file);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || n < 64) { SKIP("%s: not found", path); free(p); return; }
    uint8_t *q = malloc(n);
    static listing_t ref, got, pr, kr, kg;
    fulta_arc_options_t o0 = {0}, o3 = {.threads = 3}, kd1 = {.keep_damaged = true}, kd3 = {.keep_damaged = true, .threads = 3};
    size_t base = 0;                                     /* where the xz starts: 0, or inside a ZIP entry */
    while (base + 6 < n && memcmp(p + base, "\xFD" "7zXZ\0", 6)) base++;
    size_t cs = (size_t[]){0, 4, 4, 4, 8, 8, 8, 16, 16, 16, 32, 32, 32, 64, 64, 64}[p[base + 7] & 0x0F];
    size_t at = base + 12;
    int blocks = 0, pads = 0, runs = 0;
    uint64_t total = 0;                                  /* the stream's decoded size, from the block headers */
    for (size_t b = base + 12; b + 8 < n && p[b] && (p[b + 1] & 0xC0);) {
        size_t hs = ((size_t)p[b] + 1) * 4;
        uint64_t c = 0, u = 0;
        size_t m = vli(p + b + 2, hs - 2, &c);
        if (!m || !vli(p + b + 2 + m, hs - 2 - m, &u)) break;
        total += u;
        b += hs + (size_t)c + ((4 - ((hs + c) & 3)) & 3) + cs;
    }
    if (idx) indexed_mem(p, n, file, &o0, &pr);
    bool tar = idx && pr.n > 1;                          /* a tar inside: a damaged one stays the xz wrapper */
    while (at + 8 < n && p[at]) {                        /* the blocks of the first stream */
        size_t hs = ((size_t)p[at] + 1) * 4;
        if (at + hs > n || !(p[at + 1] & 0xC0)) break;   /* a block without sizes: not a part */
        uint64_t csize = 0, usize = 0;
        size_t k1 = vli(p + at + 2, hs - 2, &csize), k2 = vli(p + at + 2 + k1, hs - 2 - k1, &usize);
        if (!k1 || !k2) break;
        size_t data = at + hs, np = (size_t)((4 - ((hs + csize) & 3)) & 3), next = data + (size_t)csize + np + cs;
        if (next > n) break;
        blocks++;
        for (int kind = 0; kind < 6; kind++) {
            memcpy(q, p, n);
            if (kind == 0) { if (!np) continue; q[data + (size_t)csize] = 1; pads++; }      /* nonzero padding */
            else if (kind == 1) { if (!cs && idx) continue; q[data + (size_t)csize + np] ^= 0x40; }   /* the check */
            else {                                       /* a size in the header, one off; the header CRC redone */
                uint64_t c2 = csize + (kind == 2 ? 1 : kind == 3 ? (uint64_t)-1 : 0);
                uint64_t u2 = usize + (kind == 4 ? 1 : kind == 5 ? (uint64_t)-1 : 0);
                uint8_t h[1024];
                memcpy(h, p + at, hs);
                size_t w = 2 + put_vli(h + 2, c2);
                w += put_vli(h + w, u2);
                size_t rest = 2 + k1 + k2;               /* the filter flags and the header padding after the sizes */
                if (w + (hs - 4 - rest) > hs - 4) continue;
                memmove(h + w, p + at + rest, hs - 4 - rest);
                memset(h + w + (hs - 4 - rest), 0, rest > w ? rest - w : 0);
                uint32_t c = crc32_of(h, hs - 4);
                h[hs - 4] = (uint8_t)c; h[hs - 3] = (uint8_t)(c >> 8); h[hs - 2] = (uint8_t)(c >> 16); h[hs - 1] = (uint8_t)(c >> 24);
                memcpy(q + at, h, hs);
            }
            if (idx) { indexed_mem(q, n, file, &o0, &ref); indexed_mem(q, n, file, &o3, &got); }
            else { streamed(q, n, file, M_SINK, &o0, &ref); streamed(q, n, file, M_SINK, &o3, &got); }
            char what[300];
            snprintf(what, sizeof what, "%s %s block %d damage %d", idx ? "indexed" : "stream", file, blocks, kind);
            /* Both readers refuse every kind (the indexed one since D-058: the padding and the header's sizes too). */
            if (!idx) CHECK(ref.end != FULTA_ARC_END && (ref.end || ref.err[0]), "%s: not refused on one thread", what);
            else CHECK(!ref.end && ref.n == 1 && ref.err[0] == (kind == 1 ? FULTA_ARC_ERR_CHECKSUM : FULTA_ARC_ERR_CORRUPT),
                       "%s: one thread gave 0x%x, %d entries, 0x%x", what, ref.end, ref.n, ref.err[0]);
            same(&ref, &got, false, what);
            if (idx) {                                   /* keep_damaged: every byte past a defect of form, then DAMAGED */
                indexed_mem(q, n, file, &kd1, &kr);
                indexed_mem(q, n, file, &kd3, &kg);
                char kw[320];
                snprintf(kw, sizeof kw, "%s keep_damaged", what);
                same(&kr, &kg, kind != 1, kw);              /* a failed check: rule 9's one read call of slack */
                CHECK(!kr.end && kr.n == 1 && kr.err[0] == FULTA_ARC_DAMAGED, "%s: 0x%x, %d entries, 0x%x", kw, kr.end,
                      kr.n, kr.err[0]);
                if (kind != 1 && tar) CHECK(kr.data[0].n == total, "%s: %llu bytes of %llu", kw,
                                            (unsigned long long)kr.data[0].n, (unsigned long long)total);
                if (kind != 1 && !tar) CHECK(kr.data[0].n == pr.data[0].n && kr.data[0].crc == pr.data[0].crc,
                                             "%s: not every byte (%llu of %llu)", kw, (unsigned long long)kr.data[0].n,
                                             (unsigned long long)pr.data[0].n);
            }
            runs++;
        }
        at = next;
    }
    CHECK(blocks >= 2 && pads >= 1 && runs >= blocks * 4, "%s: %d blocks, %d with padding, %d runs", file, blocks, pads, runs);
    free(q);
    free(p);
}


/* ---- the indexed reader (RFC-0005 phase 1b): a bare .xz and a ZIP entry of method 95, of 12 blocks each ---------- */
static const char *BARE[] = {"blob.blocks-crc32.bin.xz", "blob.blocks-crc64.bin.xz", "blob.blocks-sha256.bin.xz",
                             "blob.blocks-none.bin.xz", "blob.blocks.zip", "blob.blocks-nosize-crc32.bin.xz",
                             "blob.blocks-nosize-none.bin.xz", "blob.members.lz", "blob.members-trailing.lz",
                             "blob.frames.zst", "blob.frames-nosize.zst", "blob.frames-nocheck.zst",
                             "blob.frames-skip.zst", "blob.streams.bz2", "blob.streams-empty.bz2",
                             "blob.streams-trailing.bz2", "blob.bgzf.gz", "blob.bgzf-trailing.gz",
                             "blob.members.gz", "blob.bgzf-small.gz"};
#define NBARE (sizeof BARE / sizeof *BARE)

static void bare_files(const char *fx) {
    for (size_t f = 0; f < NBARE; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, BARE[f]);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("%s: not found", path); free(p); continue; }
        static listing_t ref, got;
        fulta_arc_options_t o0 = {0};
        indexed_mem(p, n, BARE[f], &o0, &ref);
        CHECK(ref.end == FULTA_ARC_OK && ref.n == 1 && !ref.err[0] && ref.data[0].n == 465769,
              "%s: the reference read (0x%x, %d entries, 0x%x)", BARE[f], ref.end, ref.n, ref.err[0]);
        for (size_t t = 0; t < NT; t++) {
            fulta_arc_options_t o = {.threads = THREADS[t]};
            char what[300];
            snprintf(what, sizeof what, "%s indexed threads %u", BARE[f], THREADS[t]);
            indexed_mem(p, n, BARE[f], &o, &got);
            same(&ref, &got, true, what);
        }
        free(p);
    }
}

static void bare_damaged(const char *fx, const char *file, int points) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/%s", fx, file);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || n < 64) { SKIP("%s: not found", path); free(p); return; }
    uint8_t *q = malloc(n);
    static listing_t ref, got;
    fulta_arc_options_t o0 = {0};
    int differ = 0, errors = 0;
    for (int k = 0; k < points; k++) {
        size_t at = 12 + (size_t)((uint64_t)(n - 13) * (uint64_t)k / (uint64_t)points);
        memcpy(q, p, n);
        q[at] ^= (uint8_t)(1u << (k % 8));
        indexed_mem(q, n, file, &o0, &ref);
        if (ref.end || ref.err[0]) errors++;
        for (unsigned t = 2; t <= 4; t += 2) {
            fulta_arc_options_t o = {.threads = t};
            indexed_mem(q, n, file, &o, &got);
            char what[300];
            snprintf(what, sizeof what, "indexed %s flip at %zu threads %u", file, at, t);
            if (!same(&ref, &got, false, what)) differ++;
        }
        size_t cut = 1 + (size_t)((uint64_t)(n - 1) * (uint64_t)k / (uint64_t)points);
        indexed_mem(p, cut, file, &o0, &ref);
        fulta_arc_options_t o4 = {.threads = 4};
        indexed_mem(p, cut, file, &o4, &got);
        char what[300];
        snprintf(what, sizeof what, "indexed %s cut at %zu", file, cut);
        if (!same(&ref, &got, false, what)) differ++;
    }
    CHECK(errors > points / 4, "indexed %s: flips found (%d of %d)", file, errors, points);
    CHECK(differ == 0, "indexed %s: %d damaged runs differ from one thread", file, differ);
    free(q);
    free(p);
}


/* ---- lzip of many members (phase 2): blob.members.lz is the xz blob's data in 12 members of 40000 bytes ---------
 * The index route walks the trailers back from the end; with data after the last member it reads front to back, as
 * the stream API does. Every route gives the same bytes. Damage never gives other bytes without an error. */
static void lzip_members(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/blob.blocks-crc64.bin.xz", fx);
    size_t xn = 0, n = 0, tn = 0;
    uint8_t *x = slurp(path, &xn);
    snprintf(path, sizeof path, "%s/stream/blob.members.lz", fx);
    uint8_t *p = slurp(path, &n);
    snprintf(path, sizeof path, "%s/stream/blob.members-trailing.lz", fx);
    uint8_t *t = slurp(path, &tn);
    if (!x || !xn || !p || !n || !t || !tn) { SKIP("lzip members: fixtures not found"); free(x); free(p); free(t); return; }
    static listing_t ref, got;
    fulta_arc_options_t o0 = {0};
    indexed_mem(x, xn, "blob.bin.xz", &o0, &ref);
    CHECK(!ref.end && ref.n == 1 && !ref.err[0] && ref.data[0].n == 465769, "lzip members: the xz reference");
    const struct { const uint8_t *p; size_t n; const char *nm; uint64_t size; } F[] = {
        {p, n, "blob.members.lz", 465769}, {t, tn, "blob.members-trailing.lz", 0}};
    for (int f = 0; f < 2; f++) {
        char what[300];
        indexed_mem(F[f].p, F[f].n, F[f].nm, &o0, &got);
        snprintf(what, sizeof what, "%s indexed", F[f].nm);   /* the name differs: bytes compared below */
        CHECK(!got.end && got.n == 1 && !got.err[0] && got.data[0].n == ref.data[0].n && got.data[0].crc == ref.data[0].crc,
              "%s: 0x%x, %d entries, 0x%x, %llu bytes", what, got.end, got.n, got.err[0], (unsigned long long)got.data[0].n);
        fulta_arc_t *a = NULL;
        if (!fulta_arc_open_memory(F[f].p, F[f].n, &(fulta_arc_options_t){.name = F[f].nm}, &a)) {
            const fulta_arc_entry_t *e = fulta_arc_entry(a, 0);
            CHECK(e && e->size == F[f].size && !(e->flags & FULTA_ARC_ENTRY_UNSUPPORTED), "%s: size %llu, flags 0x%x",
                  what, e ? (unsigned long long)e->size : 0ull, e ? e->flags : 0u);
            fulta_arc_close(a);
        }
        for (int mode = M_SINK; mode <= M_TINY; mode++) {
            streamed(F[f].p, F[f].n, F[f].nm, (mode_t_)mode, &o0, &got);
            snprintf(what, sizeof what, "%s stream mode %d", F[f].nm, mode);
            CHECK(got.end == FULTA_ARC_END && got.n == 1 && got.data[0].n == ref.data[0].n &&
                  got.data[0].crc == ref.data[0].crc, "%s: 0x%x, %llu bytes", what, got.end,
                  (unsigned long long)got.data[0].n);
        }
    }
    /* flips: an error, or every byte as it should be; cuts: an error, or a whole number of members */
    uint8_t *q = malloc(n);
    int errors = 0, wrong = 0, cutbad = 0, points = 80;
    for (int k = 0; k < points; k++) {
        size_t at = (size_t)((uint64_t)n * (uint64_t)k / (uint64_t)points);
        memcpy(q, p, n);
        q[at] ^= (uint8_t)(1u << (k % 8));
        indexed_mem(q, n, "blob.members.lz", &o0, &got);
        bool bad = got.end || got.n != 1 || got.err[0];
        if (bad) errors++;
        else if (got.data[0].n != ref.data[0].n || got.data[0].crc != ref.data[0].crc) wrong++;
        streamed(q, n, "blob.members.lz", M_SINK, &o0, &got);
        if (got.end == FULTA_ARC_END && (got.data[0].n != ref.data[0].n || got.data[0].crc != ref.data[0].crc)) wrong++;
        size_t cut = 1 + (size_t)((uint64_t)(n - 1) * (uint64_t)k / (uint64_t)points);
        indexed_mem(p, cut, "blob.members.lz", &o0, &got);
        if (!got.end && got.n == 1 && !got.err[0] && got.data[0].n % 40000 && got.data[0].n != ref.data[0].n) cutbad++;
        streamed(p, cut, "blob.members.lz", M_SINK, &o0, &got);
        if (got.end == FULTA_ARC_END && got.data[0].n % 40000 && got.data[0].n != ref.data[0].n) cutbad++;
    }
    CHECK(errors >= points * 3 / 4, "lzip members: %d of %d flips refused", errors, points);
    CHECK(!wrong, "lzip members: %d flips gave other bytes without an error", wrong);
    CHECK(!cutbad, "lzip members: %d cuts ended cleanly inside a member", cutbad);
    /* a tar in members: opened as the tar, the same as the tar.xz of the same tar */
    static listing_t tx, tl;
    snprintf(path, sizeof path, "%s/stream/pax.blocks-crc32.tar.xz", fx);
    indexed(path, "pax.tar.xz", &o0, &tx);
    snprintf(path, sizeof path, "%s/stream/pax.members.tar.lz", fx);
    indexed(path, "pax.tar.lz", &o0, &tl);
    CHECK(tx.n > 1, "pax.blocks tar.xz: %d entries", tx.n);
    same(&tx, &tl, true, "pax.members.tar.lz indexed against the tar.xz");
    size_t pn = 0;
    uint8_t *pp = slurp(path, &pn);
    if (pp) {
        snprintf(path, sizeof path, "%s/stream/pax.blocks-crc32.tar.xz", fx);
        size_t xx = 0;
        uint8_t *xp = slurp(path, &xx);
        if (xp) {
            streamed(xp, xx, "pax.tar.xz", M_SINK, &o0, &tx);
            streamed(pp, pn, "pax.tar.lz", M_PULL7, &o0, &tl);
            same(&tx, &tl, true, "pax.members.tar.lz streamed against the tar.xz");
        }
        free(xp);
    }
    free(pp);
    free(q);
    free(x);
    free(p);
    free(t);
}


/* Damage aimed at one lzip member (the fourth of blob.members.lz): its trailer CRC; its size one short with the CRC
 * made right for the shorter data (LZMA then runs past it); four bytes after its LZMA end, the member size made
 * right (the data is then not all used). Each is refused by the index route and by the stream. */
static void put_le(uint8_t *p, uint64_t v, int n) { for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static uint64_t get_le(const uint8_t *p, int n) { uint64_t v = 0; for (int i = n - 1; i >= 0; i--) v = v << 8 | p[i]; return v; }

static void lzip_aimed(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/blob.members.lz", fx);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    snprintf(path, sizeof path, "%s/stream/blob.blocks-crc64.bin.xz", fx);
    fulta_arc_t *a = NULL;
    void *data = NULL;
    size_t dn = 0;
    if (!p || !n || fulta_arc_open_file(path, NULL, &a) || fulta_arc_extract_alloc(a, 0, &data, &dn)) {
        SKIP("lzip aimed: fixtures"); free(p); fulta_arc_close(a); return;
    }
    fulta_arc_close(a);
    size_t off[64], ms[64], k = 0;                      /* the members, walked from the end */
    for (size_t pos = n; pos > 0 && k < 64;) { ms[k] = (size_t)get_le(p + pos - 8, 8); off[k] = pos - ms[k]; pos = off[k]; k++; }
    CHECK(k == 12, "lzip aimed: %zu members", k);
    size_t m = k - 4, mo = off[m], mz = ms[m];          /* the fourth member from the start */
    const uint8_t *md = (const uint8_t *)data + 3 * 40000;
    static listing_t got;
    fulta_arc_options_t o0 = {0};
    uint8_t *q = malloc(n + 4);
    for (int kind = 0; kind < 3; kind++) {
        size_t qn = n;
        memcpy(q, p, n);
        uint8_t *t = q + mo + mz - 20;
        if (kind == 0) t[1] ^= 0x10;                                           /* the CRC */
        else if (kind == 1) {                                                  /* one byte short, CRC of the rest */
            put_le(t + 4, 40000 - 1, 8);
            put_le(t, crc32_of(md, 40000 - 1), 4);
        } else {                                                               /* 4 bytes after the LZMA end */
            memmove(q + mo + mz - 20 + 4, p + mo + mz - 20, n - (mo + mz - 20));
            memset(q + mo + mz - 20, 0, 4);
            put_le(q + mo + mz - 20 + 4 + 12, mz + 4, 8);
            qn = n + 4;
        }
        const fulta_arc_err_t want = kind == 0 ? FULTA_ARC_ERR_CHECKSUM : FULTA_ARC_ERR_CORRUPT;
        static listing_t g3;
        indexed_mem(q, qn, "blob.members.lz", &o0, &got);
        indexed_mem(q, qn, "blob.members.lz", &(fulta_arc_options_t){.threads = 3}, &g3);
        char w3[100];
        snprintf(w3, sizeof w3, "lzip aimed %d at three threads", kind);
        same(&got, &g3, false, w3);
        CHECK(!got.end && got.n == 1 && got.err[0] == want && got.data[0].n == 3 * 40000 + (kind == 0 ? 40000 : kind == 1 ? 39999 : 40000),
              "lzip aimed %d indexed: 0x%x, %d entries, 0x%x after %llu bytes", kind, got.end, got.n, got.err[0],
              (unsigned long long)got.data[0].n);
        streamed(q, qn, "blob.members.lz", M_SINK, &o0, &got);
        CHECK(got.end != FULTA_ARC_END && got.end && got.data[0].n >= 3 * 40000, "lzip aimed %d stream: 0x%x after %llu bytes",
              kind, got.end, (unsigned long long)got.data[0].n);
    }
    free(q);
    fulta_arc_free(data);
    free(p);
}


/* The index lies: one record's sizes one off, its CRC made right again. One thread finds most (a block shorter than
 * the index says is TRUNCATED, a longer one fails its check, a moved block fails to parse); N threads must agree. */
static void index_lies(const char *fx, const char *file) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/%s", fx, file);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || n < 64) { SKIP("%s: not found", path); free(p); return; }
    uint8_t *q = malloc(n);
    static listing_t ref, got;
    fulta_arc_options_t o0 = {0}, o3 = {.threads = 3};
    size_t isize = ((size_t)p[n - 8] | (size_t)p[n - 7] << 8 | (size_t)p[n - 6] << 16 | (size_t)p[n - 5] << 24) * 4 + 4;
    size_t ix = n - 12 - isize, at = ix + 1;
    uint64_t nrec = 0;
    at += vli(p + at, isize, &nrec);
    int runs = 0, refused = 0;
    for (uint64_t r = 0; r < nrec; r++) {
        size_t fld[2];
        uint64_t v[2];
        for (int k = 0; k < 2; k++) { fld[k] = at; at += vli(p + at, 9, &v[k]); }
        for (int k = 0; k < 2; k++) {
            for (int d = -1; d <= 1; d += 2) {
                uint8_t tmp[10];
                size_t old = vli(p + fld[k], 9, &v[k]), len = put_vli(tmp, v[k] + (uint64_t)(int64_t)d);
                if (len != old) continue;                /* keep the index's size */
                memcpy(q, p, n);
                memcpy(q + fld[k], tmp, len);
                uint32_t c = crc32_of(q + ix, isize - 4);
                for (int b = 0; b < 4; b++) q[ix + isize - 4 + b] = (uint8_t)(c >> (8 * b));
                indexed_mem(q, n, file, &o0, &ref);
                indexed_mem(q, n, file, &o3, &got);
                char what[300];
                snprintf(what, sizeof what, "indexed %s record %llu %s %+d", file, (unsigned long long)r,
                         k ? "uncompressed" : "unpadded", d);
                same(&ref, &got, false, what);
                if (ref.end || ref.err[0]) refused++;
                fulta_arc_options_t k1 = {.keep_damaged = true}, k3 = {.keep_damaged = true, .threads = 3};
                indexed_mem(q, n, file, &k1, &ref);
                indexed_mem(q, n, file, &k3, &got);
                char kw[320];
                snprintf(kw, sizeof kw, "%s keep_damaged", what);
                same(&ref, &got, false, kw);
                runs++;
            }
        }
    }
    /* Every lie is refused (D-058): one whose padded size does not change fails the block's checks, and an
       uncompressed size one short, without a check, finds LZMA2 not at its end. */
    CHECK(runs >= 4 * (int)nrec - 4 && refused == runs, "indexed %s: %d index lies, %d refused on one thread", file,
          runs, refused);
    free(q);
    free(p);
}

/* Proof that the parts ran: at 4 threads the reader holds several 40000-byte blocks at once, at 0 it holds none.
 * The allocator's counters are plain: rule 1 says only the calling thread allocates, and TSan would see otherwise. */
static size_t g_bytes, g_peak;
static void *b_alloc(void *c, size_t n, size_t al) {
    (void)c; (void)al;
    size_t *h = malloc(n + 16);
    if (!h) return NULL;
    h[0] = n;
    if ((g_bytes += n) > g_peak) g_peak = g_bytes;
    return (char *)h + 16;
}
static void b_free(void *c, void *ptr) {
    (void)c;
    if (!ptr) return;
    size_t *h = (size_t *)((char *)ptr - 16);
    g_bytes -= h[0];
    free(h);
}
static void *b_realloc(void *c, void *ptr, size_t o, size_t n, size_t al) {
    (void)o;
    if (!ptr) return b_alloc(c, n, al);
    size_t *h = (size_t *)((char *)ptr - 16), old = h[0];
    size_t *q = realloc(h, n + 16);
    if (!q) return NULL;
    q[0] = n;
    g_bytes = g_bytes - old + n;
    if (g_bytes > g_peak) g_peak = g_bytes;
    return (char *)q + 16;
}
static const fulta_arc_allocator_t BA = {b_alloc, b_realloc, b_free, NULL};

static void bare_parallel_ran(const char *fx) {
    static const char *F[][2] = {{"blob.blocks-crc64.bin.xz", "x.bin.xz"}, {"blob.members.lz", "x.bin.lz"},
                                 {"blob.frames.zst", "x.bin.zst"}, {"blob.streams.bz2", "x.bin.bz2"},
                                 /* compressed tars: the redecode source takes the same parts (D-065) */
                                 {"pax.members.tar.lz", "x.tar.lz"}, {"pax.frames.tar.zst", "x.tar.zst"},
                                 {"pax.streams.tar.bz2", "x.tar.bz2"},
                                 {"blob.bgzf-small.gz", "x.bin.gz"},                  /* BGZF (D-066): */
                                 {"pax.bgzf-small.tar.gz", "x.tar.gz"},               /* several parts */
                                 {"blob.blocks.bz2", "x.bin.bz2"},    /* one bzip2 stream at its blocks (D-067) */
                                 {"blob.l2resets.7z", "x.7z"}, {"blob.l2resets-solid.7z", "x.7z"}};   /* LZMA2 (D-068) */
    for (int f = 0; f < 12; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f][0]);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("parallel ran: fixture"); free(p); continue; }
        static listing_t got;
        size_t peak[2];
        for (int i = 0; i < 2; i++) {
            fulta_arc_options_t o = {.threads = i ? 4 : 0, .allocator = BA};
            g_bytes = g_peak = 0;
            indexed_mem(p, n, F[f][1], &o, &got);
            CHECK(!got.end && !got.err[0] && g_bytes == 0, "parallel ran %s, threads %d: 0x%x 0x%x, %zu bytes left",
                  F[f][0], i ? 4 : 0, got.end, got.err[0], g_bytes);
            peak[i] = g_peak;
        }
        CHECK(peak[1] >= peak[0] + 3 * 40000, "parallel ran %s: peak %zu bytes at 4 threads, %zu at 0", F[f][0],
              peak[1], peak[0]);
        free(p);
    }
}


/* ---- the caller's executor (RFC-0005 phase 1b, part 2) ------------------------------------------------------------
 * Test executors: one that refuses, one that runs fn inside submit, a pool of real threads (3, or 1 that sleeps
 * before each job so the calling thread claims parts too), and one that runs nothing until the archive is closed,
 * so every ticket it holds is abandoned and freed late. Each must give threads 0's result and leave nothing. */
enum { EX_REFUSE, EX_INLINE, EX_THREADS, EX_SLOW, EX_LATE };
typedef struct { void (*fn)(void *); void *arg; } tjob_t;
typedef struct {
    int kind;
    tjob_t q[256];
    unsigned head, tail;
    proven_sys_semaphore_t lock, items;
    proven_sys_thread_t th[3];
    int nth;
    atomic_long ran, submitted;
} tex_t;

static void tex_lock(tex_t *x) { (void)proven_sys_semaphore_wait(&x->lock); }
static void tex_unlock(tex_t *x) { (void)proven_sys_semaphore_post(&x->lock); }

static void *tex_worker(void *arg) {
    tex_t *x = arg;
    for (;;) {
        (void)proven_sys_semaphore_wait(&x->items);
        tex_lock(x);
        tjob_t j = x->q[x->head++ % 256];
        tex_unlock(x);
        if (!j.fn) return NULL;
        if (x->kind == EX_SLOW) for (int i = 0; i < 2000; i++) proven_sys_thread_yield();
        j.fn(j.arg);
        atomic_fetch_add(&x->ran, 1);
    }
}

static int tex_submit(void *ctx, void (*fn)(void *), void *arg) {
    tex_t *x = ctx;
    if (x->kind == EX_REFUSE) return 1;
    atomic_fetch_add(&x->submitted, 1);
    if (x->kind == EX_INLINE) { fn(arg); atomic_fetch_add(&x->ran, 1); return 0; }
    tex_lock(x);
    bool full = x->tail - x->head >= 255;
    if (!full) x->q[x->tail++ % 256] = (tjob_t){fn, arg};
    tex_unlock(x);
    if (full) { atomic_fetch_sub(&x->submitted, 1); return 1; }   /* a full queue refuses */
    if (x->kind != EX_LATE) (void)proven_sys_semaphore_post(&x->items);
    return 0;
}

static void tex_init(tex_t *x, int kind) {
    memset(x, 0, sizeof *x);
    x->kind = kind;
    (void)proven_sys_semaphore_init(&x->lock);
    (void)proven_sys_semaphore_init(&x->items);
    tex_unlock(x);
    x->nth = kind == EX_THREADS ? 3 : kind == EX_SLOW ? 1 : 0;
    for (int i = 0; i < x->nth; i++) x->th[i] = proven_sys_thread_create(tex_worker, x);
}

/* After the archive is closed: a late executor runs what it was given (each call finds its ticket taken and frees
 * it); a thread pool is stopped and joined. */
static void tex_done(tex_t *x) {
    if (x->kind == EX_LATE) {
        while (x->head != x->tail) { tjob_t j = x->q[x->head++ % 256]; j.fn(j.arg); atomic_fetch_add(&x->ran, 1); }
    }
    for (int i = 0; i < x->nth; i++) {
        tex_lock(x);
        x->q[x->tail++ % 256] = (tjob_t){NULL, NULL};
        tex_unlock(x);
        (void)proven_sys_semaphore_post(&x->items);
    }
    for (int i = 0; i < x->nth; i++) proven_sys_thread_join(x->th[i]);
    proven_sys_semaphore_destroy(&x->lock);
    proven_sys_semaphore_destroy(&x->items);
}

static const char *EXNAME[] = {"refuse", "inline", "threads", "slow", "late"};

static void executor_tests(const char *fx) {
    static const struct { const char *file; bool idx; } F[] = {
        {"pax.blocks-crc32.tar.xz", false}, {"pax.blocks-sha256.tar.xz", true}, {"blob.blocks-crc64.bin.xz", true},
        {"blob.blocks.zip", true}, {"blob.members.lz", true}, {"blob.frames.zst", true},
        {"blob.streams.bz2", true}, {"text.streams-big.bz2", true},   /* parts that run more than once */
        {"blob.bgzf-small.gz", true}, {"blob.blocks.bz2", true}};
    long ran_threads = 0, ran_late = 0;
    int found = 0;
    for (size_t f = 0; f < sizeof F / sizeof *F; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f].file);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("executor: %s", path); free(p); continue; }
        found++;
        uint8_t *q = malloc(n);
        static listing_t ref, got;
        fulta_arc_options_t o0 = {0};
        for (int kind = EX_REFUSE; kind <= EX_LATE; kind++) {
            for (int dmg = 0; dmg < 4; dmg++) {          /* whole, then a bit flipped at three places */
                memcpy(q, p, n);
                if (dmg) q[12 + (n - 13) * (size_t)dmg / 4] ^= 0x08;
                if (F[f].idx) indexed_mem(q, n, F[f].file, &o0, &ref);
                else streamed(q, n, F[f].file, M_SINK, &o0, &ref);
                for (unsigned th = 2; th <= 8; th *= 2) {
                    tex_t x;
                    tex_init(&x, kind);
                    fulta_arc_options_t o = {.threads = th, .executor = {&x, tex_submit}};
                    if (F[f].idx) indexed_mem(q, n, F[f].file, &o, &got);
                    else streamed(q, n, F[f].file, dmg & 1 ? M_PULL7 : M_SINK, &o, &got);
                    tex_done(&x);
                    char what[300];
                    snprintf(what, sizeof what, "executor %s, %s, damage %d, threads %u", EXNAME[kind], F[f].file, dmg, th);
                    same(&ref, &got, dmg == 0, what);
                    CHECK(atomic_load(&x.ran) == atomic_load(&x.submitted), "%s: %ld of %ld calls ran", what,
                          atomic_load(&x.ran), atomic_load(&x.submitted));
                    if (kind == EX_THREADS) ran_threads += atomic_load(&x.ran);
                    if (kind == EX_LATE) ran_late += atomic_load(&x.ran);
                }
            }
        }
        free(q);
        free(p);
    }
    if (found) CHECK(ran_threads > 20 && ran_late > 20, "executor: %ld calls on the pool's threads, %ld late calls", ran_threads,
          ran_late);
}


/* max_memory from 1 MiB to 64 MiB, by a quarter each step: between "nothing fits" and "several parts fit", so blocks
 * go in line, as parts, and both in one file. Whatever one thread gives, 4 and 8 threads give: a part's memory is
 * charged as what its chain allocates, so parts in flight never run the budget out where one thread would not. */
static void memory_sweep(const char *fx) {
    static const struct { const char *file; int route; } F[] = {   /* 0 stream, 1 indexed (a tar.xz: forward parts), */
        {"pax.blocks-crc32.tar.xz", 0}, {"pax.blocks-crc32.tar.xz", 1}, {"blob.blocks-crc64.bin.xz", 1},
        {"blob.blocks.zip", 1}, {"blob.members.lz", 1},                /* a bare .xz, ZIP 95, lzip: indexed parts */
        {"text.members.lz", 1},                                        /* 1.25 MiB members: their window counts */
        {"blob.frames.zst", 1}, {"text.frames.zst", 1},                /* zstd frames: one pass, or streamed */
        {"blob.streams.bz2", 1}, {"text.streams.bz2", 1},              /* bzip2 streams: parts, or one stream */
        {"pax.members.tar.lz", 1}, {"pax.frames.tar.zst", 1},          /* compressed tars: kept, or decoded again */
        {"pax.streams.tar.bz2", 1}, {"text.bgzf.gz", 1}, {"pax.bgzf-small.tar.gz", 1}, {"blob.bgzf-small.gz", 1},
        {"blob.blocks.bz2", 1},                                        /* bzip2 blocks: parts, or one thread */
        {"blob.l2resets.7z", 1}};                                      /* LZMA2 between resets */
    for (size_t f = 0; f < sizeof F / sizeof *F; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f].file);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("memory sweep: %s", path); free(p); continue; }
        static listing_t ref, got;
        int ok = 0, steps = 0, differ = 0;
        for (uint64_t mm = 1u << 20; mm <= (64u << 20); mm += mm >> 2, steps++) {
            fulta_arc_options_t o0 = {.max_memory = mm};
            if (F[f].route) indexed_mem(p, n, F[f].file, &o0, &ref);
            else streamed(p, n, F[f].file, M_SINK, &o0, &ref);
            if (F[f].route ? !ref.end && !ref.err[0] && ref.n > 0 : ref.end == FULTA_ARC_END) ok++;
            for (unsigned th = 4; th <= 8; th += 4) {
                fulta_arc_options_t o = {.max_memory = mm, .threads = th};
                if (F[f].route) indexed_mem(p, n, F[f].file, &o, &got);
                else streamed(p, n, F[f].file, M_SINK, &o, &got);
                char what[300];
                snprintf(what, sizeof what, "%s %s max_memory %llu KiB threads %u", F[f].route ? "indexed" : "stream",
                         F[f].file, (unsigned long long)(mm >> 10), th);
                if (!same(&ref, &got, true, what)) differ++;
            }
        }
        CHECK(differ == 0 && ok >= 5, "memory sweep %s route %d: %d differ, one thread read it at %d of %d sizes",
              F[f].file, F[f].route, differ, ok, steps);
        free(p);
    }
}

/* The open-time peek (512 bytes, to see whether the payload is a tar) decodes on one thread: an open at 4 threads
 * holds no more than one at 0. It once read blocks ahead and waited for a whole block. */
static void peek_one_thread(const char *fx) {
    /* a bare .xz only: a tar.xz's open also lists the tar, by decoding it once, and that is parallel on purpose */
    static const char *F[] = {"blob.blocks-crc64.bin.xz", "blob.blocks-sha256.bin.xz"};
    for (size_t f = 0; f < 2; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f]);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("peek: %s", path); free(p); continue; }
        size_t peak[2];
        for (int i = 0; i < 2; i++) {
            fulta_arc_options_t o = {.threads = i ? 4 : 0, .allocator = BA, .name = F[f]};
            g_bytes = g_peak = 0;
            fulta_arc_t *a = NULL;
            fulta_arc_err_t e = fulta_arc_open_memory(p, n, &o, &a);
            CHECK(!e, "peek %s: open 0x%x", F[f], e);
            if (!e) fulta_arc_close(a);
            peak[i] = g_peak;
        }
        CHECK(peak[1] <= peak[0] + 4096, "peek %s: the open held %zu bytes at 4 threads, %zu at 0", F[f], peak[1],
              peak[0]);
        free(p);
    }
}

/* max_memory below one part: every block decodes in line, with the same result */
static void memory_fit(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/pax.blocks-crc32.tar.xz", fx);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || !n) { SKIP("memory_fit: fixture"); free(p); return; }
    static listing_t ref, got;
    /* 9.5 MiB: one thread fits (an 8 MiB dictionary), no part does beside it: every block in line */
    fulta_arc_options_t o0 = {.max_memory = 19u << 19};
    streamed(p, n, "x.tar.xz", M_SINK, &o0, &ref);
    CHECK(ref.end == FULTA_ARC_END, "max_memory 9.5 MiB, one thread: 0x%x", ref.end);
    fulta_arc_options_t o = {.max_memory = 19u << 19, .threads = 4};
    streamed(p, n, "x.tar.xz", M_SINK, &o, &got);
    same(&ref, &got, true, "max_memory 9.5 MiB, threads 4");
    for (int r = 0; r < 20; r++) {                       /* one result, run after run */
        fulta_arc_options_t o2 = {.threads = 3};
        streamed(p, n, "x.tar.xz", M_PULL7, &o2, &got);
        fulta_arc_options_t o3 = {0};
        streamed(p, n, "x.tar.xz", M_PULL7, &o3, &ref);
        if (!same(&ref, &got, true, "repeat")) break;
    }
    free(p);
}

static long g_live, g_fail_at = -1, g_calls;
static void *t_alloc(void *c, size_t n, size_t al) {
    (void)c; (void)al;
    if (g_fail_at >= 0 && g_calls++ == g_fail_at) return NULL;
    void *p = malloc(n ? n : 1);
    if (p) g_live++;
    return p;
}
static void t_free(void *c, void *ptr) { (void)c; if (ptr) { g_live--; free(ptr); } }
static void *t_realloc(void *c, void *ptr, size_t o, size_t n, size_t al) {
    (void)c; (void)o; (void)al;
    if (g_fail_at >= 0 && g_calls++ == g_fail_at) return NULL;
    void *q = realloc(ptr, n ? n : 1);
    if (q && !ptr) g_live++;
    return q;
}
static const fulta_arc_allocator_t TA = {t_alloc, t_realloc, t_free, NULL};

static void bare_allocator_one(const char *fx, const char *file, const char *nm) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/%s", fx, file);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || !n) { SKIP("indexed allocator: fixture"); free(p); return; }
    static listing_t ref, got;
    fulta_arc_options_t o0 = {0};
    indexed_mem(p, n, nm, &o0, &ref);
    for (unsigned th = 0; th <= 2; th += 2) {
        fulta_arc_options_t o = {.threads = th, .allocator = TA};
        int ok_runs = 0, leaks = 0, bad = 0;
        for (long k = 0; k < 2000; k++) {
            g_live = 0; g_calls = 0; g_fail_at = k;
            indexed_mem(p, n, nm, &o, &got);
            if (g_live) leaks++;
            fulta_arc_err_t e = got.end ? got.end : got.err[0];
            if (!e) { ok_runs++; if (!same(&ref, &got, true, "indexed, allocation failure, clean end")) bad++; }
            else if (e != FULTA_ARC_ERR_NOMEM) { bad++; CHECK(false, "indexed, threads %u, allocation %ld failing: 0x%x", th, k, e); }
            if (g_calls <= k) break;
        }
        g_fail_at = -1;
        CHECK(leaks == 0, "indexed allocation failures, threads %u: %d runs left blocks", th, leaks);
        CHECK(bad == 0, "indexed allocation failures, threads %u: %d runs gave a wrong result", th, bad);
        CHECK(ok_runs > 0, "indexed allocation failures %s, threads %u: reached the end of the allocations", file, th);
    }
    free(p);
}

static void bare_allocator_tests(const char *fx) {
    bare_allocator_one(fx, "blob.blocks-sha256.bin.xz", "x.bin.xz");
    bare_allocator_one(fx, "blob.members.lz", "x.bin.lz");
    bare_allocator_one(fx, "blob.frames.zst", "x.bin.zst");
    bare_allocator_one(fx, "blob.streams.bz2", "x.bin.bz2");
    bare_allocator_one(fx, "blob.bgzf-small.gz", "x.bin.gz");
    bare_allocator_one(fx, "blob.blocks.bz2", "x.bin.bz2");
    bare_allocator_one(fx, "blob.l2resets.7z", "x.7z");
}

static void allocator_tests(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/pax.blocks-sha256.tar.xz", fx);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || !n) { SKIP("allocator: fixture"); free(p); return; }
    static listing_t ref, got;
    fulta_arc_options_t o0 = {0};
    streamed(p, n, "x.tar.xz", M_SINK, &o0, &ref);
    for (unsigned th = 0; th <= 2; th += 2) {            /* 0 too: a failed pax copy once gave a short name */
        fulta_arc_options_t o = {.threads = th, .allocator = TA};
        g_live = 0; g_fail_at = -1;
        streamed(p, n, "x.tar.xz", M_SINK, &o, &got);
        same(&ref, &got, true, "caller allocator");
        CHECK(g_live == 0, "caller allocator, threads %u: %ld blocks left", th, g_live);
        int ok_runs = 0, leaks = 0, bad = 0;
        for (long k = 0; k < 400; k++) {
            g_live = 0; g_calls = 0; g_fail_at = k;
            streamed(p, n, "x.tar.xz", M_SINK, &o, &got);
            if (g_live) leaks++;
            if (got.end == FULTA_ARC_END) { ok_runs++; if (!same(&ref, &got, true, "allocation failure, clean end")) bad++; }
            else if (got.end != FULTA_ARC_ERR_NOMEM) { bad++; CHECK(false, "threads %u, allocation %ld failing: 0x%x", th, k, got.end); }
            if (g_calls <= k) break;                     /* past the last allocation */
        }
        g_fail_at = -1;
        CHECK(leaks == 0, "allocation failures, threads %u: %d runs left blocks", th, leaks);
        CHECK(bad == 0, "allocation failures, threads %u: %d runs gave a wrong result", th, bad);
        CHECK(ok_runs > 0, "allocation failures, threads %u: reached the end of the allocations", th);
    }
    free(p);
}

static int g_cancel_after;
static int cancel_cb(void *c) { (void)c; return --g_cancel_after < 0; }

static void cancel_tests(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/pax.blocks-crc32.tar.xz", fx);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || !n) { SKIP("cancel: fixture"); free(p); return; }
    static listing_t got;
    for (int after = 0; after < 40; after += 3) {
        g_cancel_after = after;
        fulta_arc_options_t o = {.threads = 4, .cancel = cancel_cb};
        streamed(p, n, "x.tar.xz", M_PULL7, &o, &got);
        CHECK(got.end == FULTA_ARC_ERR_CANCELLED || got.end == FULTA_ARC_END, "cancel after %d: 0x%x", after, got.end);
    }
    free(p);
    static const char *F[][2] = {{"blob.blocks-crc32.bin.xz", "x.bin.xz"}, {"blob.members.lz", "x.bin.lz"},
                                 {"text.frames.zst", "x.bin.zst"}, {"text.streams.bz2", "x.bin.bz2"},
                                 {"text.streams-big.bz2", "x.bin.bz2"}, {"blob.bgzf-small.gz", "x.bin.gz"},
                                 {"blob.blocks.bz2", "x.bin.bz2"}, {"blob.l2resets.7z", "x.7z"}};
    for (int f = 0; f < 8; f++) {
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f][0]);
        if (!(p = slurp(path, &n)) || !n) { SKIP("indexed cancel: fixture"); free(p); return; }
        for (int after = 0; after < 20; after += 2) {
            g_cancel_after = after;
            fulta_arc_options_t o = {.threads = 4, .cancel = cancel_cb};
            indexed_mem(p, n, F[f][1], &o, &got);
            fulta_arc_err_t e = got.end ? got.end : got.err[0];
            CHECK(e == FULTA_ARC_ERR_CANCELLED || e == FULTA_ARC_OK, "indexed cancel %s after %d: 0x%x", F[f][0], after, e);
        }
        free(p);
    }
}

/* A memory source that counts the bytes read through it. */
typedef struct { const uint8_t *p; size_t n; uint64_t read; } csrc_t;
static fulta_arc_err_t csrc_read(void *ctx, uint64_t off, void *buf, size_t n, size_t *got) {
    csrc_t *c = ctx;
    size_t k = off < c->n ? c->n - (size_t)off : 0;
    if (k > n) k = n;
    if (k) memcpy(buf, c->p + off, k);
    c->read += k;
    *got = k;
    return FULTA_ARC_OK;
}

/* ---- zstd of several frames (phase 2, D-063): blob.frames*.zst hold the xz blob's data in frames of 40000 bytes -- */
static void zstd_frames(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/blob.blocks-crc32.bin.xz", fx);
    size_t xn = 0;
    uint8_t *x = slurp(path, &xn);
    if (!x || !xn) { SKIP("zstd frames: the xz reference"); free(x); return; }
    static listing_t ref, got;
    fulta_arc_options_t o0 = {0};
    indexed_mem(x, xn, "x.bin.xz", &o0, &ref);
    free(x);
    static const char *F[] = {"blob.frames.zst", "blob.frames-nosize.zst", "blob.frames-nocheck.zst",
                              "blob.frames-skip.zst"};
    for (size_t f = 0; f < 4; f++) {
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f]);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("zstd frames: %s", F[f]); free(p); continue; }
        for (unsigned th = 0; th <= 4; th += 4) {
            fulta_arc_options_t o = {.threads = th};
            indexed_mem(p, n, "x.bin.zst", &o, &got);
            CHECK(!got.end && got.n == 1 && !got.err[0] && got.data[0].n == ref.data[0].n &&
                      got.data[0].crc == ref.data[0].crc,
                  "%s threads %u: the xz file's bytes (0x%x 0x%x %llu)", F[f], th, got.end, got.err[0],
                  (unsigned long long)got.data[0].n);
        }
        streamed(p, n, "x.bin.zst", M_SINK, &o0, &got);  /* the stream API: one zstd stream, skippable frames too */
        CHECK(got.end == FULTA_ARC_END && got.n == 1 && got.data[0].crc == ref.data[0].crc, "%s: streamed", F[f]);
        free(p);
    }
    /* data after the last frame: the walk fails, so the file is one stream, as before: every frame, then CORRUPT */
    snprintf(path, sizeof path, "%s/stream/blob.frames-trailing.zst", fx);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (p && n) {
        for (unsigned th = 0; th <= 4; th += 4) {
            fulta_arc_options_t o = {.threads = th};
            indexed_mem(p, n, "x.bin.zst", &o, &got);
            CHECK(!got.end && got.n == 1 && got.err[0] == FULTA_ARC_ERR_CORRUPT && got.data[0].n == ref.data[0].n,
                  "trailing data, threads %u: 0x%x after %llu bytes", th, got.err[0], (unsigned long long)got.data[0].n);
        }
    } else SKIP("zstd frames: trailing");
    free(p);
    /* a window over max_dictionary: LIMIT, at every thread count and in the stream */
    snprintf(path, sizeof path, "%s/stream/text.frames.zst", fx);
    p = slurp(path, &n);
    if (p && n) {
        for (unsigned th = 0; th <= 4; th += 4) {
            fulta_arc_options_t o = {.threads = th, .max_dictionary = 1u << 16};
            indexed_mem(p, n, "x.bin.zst", &o, &got);
            CHECK(!got.end && got.err[0] == FULTA_ARC_ERR_LIMIT && got.data[0].n == 0,
                  "window limit, threads %u: 0x%x after %llu bytes", th, got.err[0], (unsigned long long)got.data[0].n);
        }
        fulta_arc_options_t o = {.max_dictionary = 1u << 16};
        streamed(p, n, "x.bin.zst", M_SINK, &o, &got);
        CHECK(got.end == FULTA_ARC_ERR_LIMIT || got.err[0] == FULTA_ARC_ERR_LIMIT, "window limit, streamed: 0x%x 0x%x",
              got.end, got.err[0]);
    } else SKIP("zstd frames: text");
    free(p);
    /* 2 MiB frames with a 512 KiB window under max_memory 1.5 MiB: too big to decode in one pass, so they stream in
       line, in the window's memory, at every thread count */
    static listing_t tf;
    snprintf(path, sizeof path, "%s/stream/text.frames.zst", fx);
    p = slurp(path, &n);
    if (p && n) indexed_mem(p, n, "x.bin.zst", &o0, &tf);
    free(p);
    snprintf(path, sizeof path, "%s/stream/text.frames-window.zst", fx);
    p = slurp(path, &n);
    if (p && n && tf.n) {
        for (unsigned th = 0; th <= 4; th += 4) {
            fulta_arc_options_t o = {.threads = th, .max_memory = 3u << 19, .allocator = BA};
            g_bytes = g_peak = 0;
            indexed_mem(p, n, "x.bin.zst", &o, &got);
            CHECK(!got.end && !got.err[0] && got.data[0].n == tf.data[0].n && got.data[0].crc == tf.data[0].crc,
                  "window frames, threads %u: 0x%x 0x%x", th, got.end, got.err[0]);
            CHECK(g_peak < (2u << 20) && g_bytes == 0, "window frames, threads %u: peak %zu bytes under max_memory 1.5 MiB",
                  th, g_peak);
        }
    } else SKIP("zstd frames: window");
    free(p);
    /* the walk reads little: open and one extract of 1 MiB frames read the file about once (a read per frame, a
       4 KiB window per block header) */
    snprintf(path, sizeof path, "%s/stream/text.frames.zst", fx);
    p = slurp(path, &n);
    if (p && n) {
        for (unsigned th = 0; th <= 4; th += 4) {
            csrc_t c = {p, n, 0};
            fulta_arc_source_t src = {.ctx = &c, .size = n, .read_at = csrc_read};
            fulta_arc_options_t o = {.threads = th, .name = "x.bin.zst"};
            fulta_arc_t *a = NULL;
            CHECK(!fulta_arc_open(&src, &o, &a), "walk reads: open");
            uint64_t at_open = c.read;
            acc_t acc = {~0u, 0};
            fulta_arc_sink_t sk = {&acc, acc_write};
            CHECK(a && !fulta_arc_extract(a, 0, &sk) && acc.n == tf.data[0].n, "walk reads: extract");
            CHECK(c.read < n + n / 8, "walk reads, threads %u: %llu bytes (%llu at open) of a %zu-byte file", th,
                  (unsigned long long)c.read, (unsigned long long)at_open, n);
            fulta_arc_close(a);
        }
    }
    free(p);
    /* tiny frames: 1-byte frames, an empty frame, one byte, as the walk must take them */
    snprintf(path, sizeof path, "%s/stream/tiny.frames.zst", fx);
    p = slurp(path, &n);
    if (p && n) {
        for (unsigned th = 0; th <= 4; th += 4) {
            fulta_arc_options_t o = {.threads = th};
            indexed_mem(p, n, "x.bin.zst", &o, &got);
            acc_t want = {~0u, 0};
            acc(&want, "tiny!", 5);
            acc(&want, "x", 1);
            CHECK(!got.end && !got.err[0] && got.data[0].n == 6 && got.data[0].crc == want.crc,
                  "tiny frames, threads %u: 0x%x 0x%x %llu bytes", th, got.end, got.err[0],
                  (unsigned long long)got.data[0].n);
        }
    } else SKIP("zstd frames: tiny");
    free(p);
    /* a tar in frames opens as the tar, as one zstd stream of it does (the tar is read front to back: one thread) */
    static listing_t tz;
    snprintf(path, sizeof path, "%s/stream/pax.tar.zst", fx);
    p = slurp(path, &n);
    if (p && n) indexed_mem(p, n, "x.tar.zst", &o0, &tz);
    free(p);
    snprintf(path, sizeof path, "%s/stream/pax.frames.tar.zst", fx);
    p = slurp(path, &n);
    if (p && n && tz.n) {
        for (unsigned th = 0; th <= 4; th += 4) {
            fulta_arc_options_t o = {.threads = th};
            indexed_mem(p, n, "x.tar.zst", &o, &got);
            char what[100];
            snprintf(what, sizeof what, "pax.frames.tar.zst threads %u", th);
            CHECK(got.n == tz.n && got.n > 3, "%s: %d entries, %d in one frame", what, got.n, tz.n);
            same(&tz, &got, true, what);
        }
    } else SKIP("zstd frames: tar");
    free(p);
}

/* ---- bzip2 of several streams (phase 2, D-064): blob.streams*.bz2 hold the xz blob's data in 40000-byte streams -- */
static void bzip2_streams(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/blob.blocks-crc32.bin.xz", fx);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || !n) { SKIP("bzip2 streams: the xz reference"); free(p); return; }
    static listing_t ref, got;
    fulta_arc_options_t o0 = {0};
    indexed_mem(p, n, "x.bin.xz", &o0, &ref);
    free(p);
    static const char *F[] = {"blob.streams.bz2", "blob.streams-empty.bz2", "blob.streams-trailing.bz2"};
    for (size_t f = 0; f < 3; f++) {
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f]);
        p = slurp(path, &n);
        if (!p || !n) { SKIP("bzip2 streams: %s", F[f]); free(p); continue; }
        for (unsigned th = 0; th <= 4; th += 4) {
            fulta_arc_options_t o = {.threads = th};
            indexed_mem(p, n, "x.bin.bz2", &o, &got);
            CHECK(!got.end && got.n == 1 && !got.err[0] && got.data[0].n == ref.data[0].n &&
                      got.data[0].crc == ref.data[0].crc,
                  "%s threads %u: the xz file's bytes (0x%x 0x%x %llu)", F[f], th, got.end, got.err[0],
                  (unsigned long long)got.data[0].n);
        }
        streamed(p, n, "x.bin.bz2", M_SINK, &o0, &got);
        CHECK(got.end == FULTA_ARC_END && got.n == 1 && got.data[0].crc == ref.data[0].crc, "%s: streamed", F[f]);
        free(p);
    }
    /* a stream header and block magic inside a stream's compressed bytes: the false split must cost only time */
    snprintf(path, sizeof path, "%s/stream/blob.streams.bz2", fx);
    p = slurp(path, &n);
    if (p && n) {
        static const uint8_t pat[10] = {'B', 'Z', 'h', '1', 0x31, 0x41, 0x59, 0x26, 0x53, 0x59};
        size_t starts[16], ns = 0;
        for (size_t i = 0; i + 10 <= n && ns < 16; i++) if (!memcmp(p + i, pat, 10)) starts[ns++] = i;
        CHECK(ns == 12, "bzip2 streams: 12 stream starts (%zu)", ns);
        if (ns >= 4) {
            uint8_t *q = malloc(n);
            for (int k = 0; k < 6; k++) {
                memcpy(q, p, n);
                size_t at = starts[2] + 12 + (starts[3] - starts[2] - 24) * (size_t)k / 6;
                memcpy(q + at, pat, 10);
                static listing_t r0, r4;
                indexed_mem(q, n, "x.bin.bz2", &o0, &r0);
                fulta_arc_options_t o4 = {.threads = 4};
                indexed_mem(q, n, "x.bin.bz2", &o4, &r4);
                char what[100];
                snprintf(what, sizeof what, "bzip2 planted magic at %zu", at);
                same(&r0, &r4, true, what);
                CHECK(r0.err[0] != 0, "%s: the planted bytes are damage (0x%x)", what, r0.err[0]);
            }
            free(q);
        }
    }
    free(p);
    /* bytes that start with 'B' after a stream: the one-thread decoder takes them for another stream and fails, so
       the parallel route must too (a stream ends a part only where the next part begins) */
    snprintf(path, sizeof path, "%s/stream/blob.streams.bz2", fx);
    p = slurp(path, &n);
    if (p && n) {
        static const uint8_t pat[10] = {'B', 'Z', 'h', '1', 0x31, 0x41, 0x59, 0x26, 0x53, 0x59};
        size_t second = 0;
        for (size_t i = 1; i + 10 <= n; i++) if (!memcmp(p + i, pat, 10)) { second = i; break; }
        static const char junk[] = "Bogus, not a stream";
        size_t jl = sizeof junk - 1;
        uint8_t *q = malloc(n + jl);
        for (int where = 0; where < 2 && second; where++) {   /* after the last stream; between the first two */
            size_t at = where ? second : n;
            memcpy(q, p, at);
            memcpy(q + at, junk, jl);
            memcpy(q + at + jl, p + at, n - at);
            static listing_t r0, r4;
            indexed_mem(q, n + jl, "x.bin.bz2", &o0, &r0);
            fulta_arc_options_t o4 = {.threads = 4};
            indexed_mem(q, n + jl, "x.bin.bz2", &o4, &r4);
            char what[100];
            snprintf(what, sizeof what, "bzip2 'B' junk %s", where ? "between streams" : "after the end");
            same(&r0, &r4, true, what);
            CHECK(r0.err[0] == FULTA_ARC_ERR_CORRUPT, "%s: CORRUPT (0x%x)", what, r0.err[0]);
        }
        free(q);
    }
    free(p);
    /* a false split in a valid file: one byte that is not 'B' after a stream ends the file for the one-thread decoder
       (OK, the rest ignored), even when a stream-start pattern follows. The parallel route gives the same, OK */
    snprintf(path, sizeof path, "%s/stream/blob.streams.bz2", fx);
    p = slurp(path, &n);
    if (p && n) {
        static const uint8_t pat[10] = {'B', 'Z', 'h', '1', 0x31, 0x41, 0x59, 0x26, 0x53, 0x59};
        size_t second = 0;
        for (size_t i = 1; i + 10 <= n; i++) if (!memcmp(p + i, pat, 10)) { second = i; break; }
        uint8_t tail[24] = {'x'};
        memcpy(tail + 1, pat, 10);
        memcpy(tail + 11, "junk, not a s", 13);
        uint8_t *q = malloc(n + sizeof tail);
        for (int where = 0; where < 2 && second; where++) {
            size_t at = where ? second : n;
            memcpy(q, p, at);
            memcpy(q + at, tail, sizeof tail);
            memcpy(q + at + sizeof tail, p + at, n - at);
            static listing_t r0, r4;
            indexed_mem(q, n + sizeof tail, "x.bin.bz2", &o0, &r0);
            fulta_arc_options_t o4 = {.threads = 4};
            indexed_mem(q, n + sizeof tail, "x.bin.bz2", &o4, &r4);
            char what[100];
            snprintf(what, sizeof what, "bzip2 false split %s", where ? "after the first stream" : "after the end");
            same(&r0, &r4, true, what);
            CHECK(!r0.end && !r0.err[0] && r0.data[0].n == (where ? 40000u : ref.data[0].n),
                  "%s: OK with the bytes before it (0x%x, %llu)", what, r0.err[0], (unsigned long long)r0.data[0].n);
        }
        free(q);
    }
    free(p);
    /* reads: each byte of the file once, as parts; a single stream at 4 threads reads its first 4 MiB twice at most */
    snprintf(path, sizeof path, "%s/stream/text.streams.bz2", fx);
    p = slurp(path, &n);
    if (p && n) {
        csrc_t c = {p, n, 0};
        fulta_arc_source_t src = {.ctx = &c, .size = n, .read_at = csrc_read};
        fulta_arc_options_t o = {.threads = 4, .name = "x.bin.bz2"};
        fulta_arc_t *a = NULL;
        CHECK(!fulta_arc_open(&src, &o, &a), "bzip2 reads: open");
        uint64_t at_open = c.read;
        acc_t acc = {~0u, 0};
        fulta_arc_sink_t sk = {&acc, acc_write};
        CHECK(a && !fulta_arc_extract(a, 0, &sk), "bzip2 reads: extract");
        CHECK(c.read - at_open <= n, "bzip2 reads: %llu bytes after open for a %zu-byte file",
              (unsigned long long)(c.read - at_open), n);
        fulta_arc_close(a);
    }
    free(p);
    /* under max_memory 8 MiB, parts in flight stay under it */
    snprintf(path, sizeof path, "%s/stream/text.streams.bz2", fx);
    p = slurp(path, &n);
    if (p && n) {
        fulta_arc_options_t o = {.threads = 8, .max_memory = 8u << 20, .allocator = BA};
        g_bytes = g_peak = 0;
        indexed_mem(p, n, "x.bin.bz2", &o, &got);
        CHECK(!got.end && !got.err[0] && g_bytes == 0 && g_peak <= (8u << 20),
              "bzip2 under max_memory 8 MiB: 0x%x, peak %zu", got.err[0], g_peak);
    }
    free(p);
    /* a tar in streams opens as the tar */
    static listing_t tz;
    snprintf(path, sizeof path, "%s/stream/pax.tar.bz2", fx);
    p = slurp(path, &n);
    if (p && n) indexed_mem(p, n, "x.tar.bz2", &o0, &tz);
    free(p);
    snprintf(path, sizeof path, "%s/stream/pax.streams.tar.bz2", fx);
    p = slurp(path, &n);
    if (p && n && tz.n) {
        fulta_arc_options_t o = {.threads = 4};
        indexed_mem(p, n, "x.tar.bz2", &o, &got);
        same(&tz, &got, true, "pax.streams.tar.bz2");
    } else SKIP("bzip2 streams: tar");
    free(p);
}

/* ---- BGZF (phase 3, D-066): a member whose Deflate stream ends before its trailer ------------------------------- */
static void bgzf_cases(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/blob.bgzf.gz", fx);
    size_t n = 0;
    uint8_t *p = slurp(path, &n);
    if (!p || n < 64) { SKIP("bgzf: fixture"); free(p); return; }
    size_t off = 0;                                     /* the fourth member: BSIZE at offset 16 (FLG = FEXTRA, XLEN 6) */
    for (int k = 0; k < 3; k++) off += (size_t)(p[off + 16] | p[off + 17] << 8) + 1;
    size_t size = (size_t)(p[off + 16] | p[off + 17] << 8) + 1;
    uint8_t *q = malloc(n + 2);
    memcpy(q, p, off + size - 8);                       /* two bytes between its Deflate data and its trailer */
    q[off + size - 8] = 0x55;
    q[off + size - 7] = 0xAA;
    memcpy(q + off + size - 6, p + off + size - 8, n - (off + size - 8));
    q[off + 16] = (uint8_t)(size + 1);                  /* BSIZE counts them */
    q[off + 17] = (uint8_t)((size + 1) >> 8);
    static listing_t r0, r4;
    fulta_arc_options_t o0 = {0}, o4 = {.threads = 4};
    indexed_mem(q, n + 2, "x.bin.gz", &o0, &r0);
    indexed_mem(q, n + 2, "x.bin.gz", &o4, &r4);
    same(&r0, &r4, true, "bgzf: bytes before a member's trailer");
    CHECK(r0.err[0] != 0, "bgzf: one thread reads them as the trailer and fails (0x%x)", r0.err[0]);
    /* chosen, as gzip -d and lzip: a later member's magic damaged ends the file there, OK, its bytes short */
    memcpy(q, p, n);
    q[off] ^= 0x01;
    indexed_mem(q, n, "x.bin.gz", &o0, &r0);
    indexed_mem(q, n, "x.bin.gz", &o4, &r4);
    same(&r0, &r4, true, "bgzf: a member's magic damaged");
    CHECK(!r0.err[0] && r0.data[0].n < 465769, "bgzf: a damaged magic ends the file, OK (0x%x, %llu bytes)", r0.err[0],
          (unsigned long long)r0.data[0].n);
    free(q);
    free(p);
    /* under max_memory 4 MiB, parts of 32 members stay under it */
    snprintf(path, sizeof path, "%s/stream/blob.bgzf-small.gz", fx);
    p = slurp(path, &n);
    if (p && n) {
        fulta_arc_options_t o = {.threads = 8, .max_memory = 4u << 20, .allocator = BA};
        g_bytes = g_peak = 0;
        indexed_mem(p, n, "x.bin.gz", &o, &r4);
        CHECK(!r4.end && !r4.err[0] && g_bytes == 0 && g_peak <= (4u << 20), "bgzf under max_memory 4 MiB: 0x%x, peak %zu",
              r4.err[0], g_peak);
    }
    free(p);
}

/* 8000 empty BGZF members (the end-of-file block, 28 bytes each): a part is bounded by members, not only by input,
 * so its output buffer is not 8000 times 64 KiB */
static void bgzf_many(void) {
    static const uint8_t eof[28] = {0x1f, 0x8b, 8, 4, 0, 0, 0, 0, 0, 0xff, 6, 0, 'B', 'C', 2, 0, 0x1b, 0, 3, 0,
                                    0, 0, 0, 0, 0, 0, 0, 0};
    size_t n = 8000 * sizeof eof;
    uint8_t *p = malloc(n);
    for (size_t i = 0; i < 8000; i++) memcpy(p + i * sizeof eof, eof, sizeof eof);
    static listing_t r;
    fulta_arc_options_t o = {.threads = 8, .allocator = BA};
    g_bytes = g_peak = 0;
    indexed_mem(p, n, "x.bin.gz", &o, &r);
    CHECK(!r.end && !r.err[0] && r.data[0].n == 0 && g_bytes == 0 && g_peak < (64u << 20),
          "bgzf of 8000 empty members: 0x%x 0x%x, peak %zu", r.end, r.err[0], g_peak);
    free(p);
}

/* ---- one bzip2 stream past 1 MiB, split at its bit-aligned blocks (D-067; the plan's E.1) ------------------------- */
static void bzip2_blocks(const char *fx) {
    static const char *F[] = {"blob.blocks.bz2", "blob.blocks-then-stream.bz2", "blob.blocks-trailing.bz2",
                              "blob.blocks-zero-end.bz2"};
    static const uint64_t SIZE[] = {1600000, 1650000, 1600000, 1100000};
    for (int f = 0; f < 4; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f]);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("bzip2 blocks: %s", F[f]); free(p); continue; }
        static listing_t r0, rt, rs;
        fulta_arc_options_t o0 = {0};
        indexed_mem(p, n, "x.bin.bz2", &o0, &r0);
        CHECK(!r0.end && !r0.err[0] && r0.data[0].n == SIZE[f], "%s: one thread (0x%x, %llu)", F[f], r0.err[0],
              (unsigned long long)r0.data[0].n);
        for (unsigned th = 2; th <= 8; th *= 2) {
            fulta_arc_options_t o = {.threads = th};
            indexed_mem(p, n, "x.bin.bz2", &o, &rt);
            char what[100];
            snprintf(what, sizeof what, "%s threads %u", F[f], th);
            same(&r0, &rt, true, what);
        }
        streamed(p, n, "x.bin.bz2", M_SINK, &o0, &rs);
        CHECK(rs.end == FULTA_ARC_END && rs.data[0].crc == r0.data[0].crc, "%s: streamed", F[f]);
        if (f == 3) {                                   /* its last byte is 0: a cut there loses only zero bits */
            static listing_t c0, c4;
            fulta_arc_options_t o4 = {.threads = 4};
            indexed_mem(p, n - 1, "x.bin.bz2", &o0, &c0);
            indexed_mem(p, n - 1, "x.bin.bz2", &o4, &c4);
            same(&c0, &c4, true, "bzip2 blocks: the zero last byte cut");
            CHECK(c0.err[0] == FULTA_ARC_ERR_TRUNCATED, "bzip2 blocks: the zero last byte cut is TRUNCATED (0x%x)",
                  c0.err[0]);
        }
        if (f == 0) {                                   /* every flip and cut: the bytes and the error of one thread */
            uint8_t *q = malloc(n);
            int differ = 0;
            for (int k = 1; k < 40; k++) {
                size_t at = (size_t)((uint64_t)n * (uint64_t)k / 40);
                memcpy(q, p, n);
                q[at] ^= (uint8_t)(1u << (k % 8));
                static listing_t d0, d4;
                fulta_arc_options_t o4 = {.threads = 4};
                indexed_mem(q, n, "x.bin.bz2", &o0, &d0);
                indexed_mem(q, n, "x.bin.bz2", &o4, &d4);
                char what[100];
                snprintf(what, sizeof what, "bzip2 blocks flip at %zu", at);
                if (!same(&d0, &d4, true, what)) differ++;
                indexed_mem(p, at, "x.bin.bz2", &o0, &d0);
                indexed_mem(p, at, "x.bin.bz2", &o4, &d4);
                snprintf(what, sizeof what, "bzip2 blocks cut at %zu", at);
                if (!same(&d0, &d4, true, what)) differ++;
            }
            CHECK(differ == 0, "bzip2 blocks: %d damaged runs differ", differ);
            /* the file's ends: flips in the first and last 16 bytes, cuts in the last 12 */
            for (size_t k = 0; k < 32; k++) {
                size_t at = k < 16 ? k : n - 32 + k;
                memcpy(q, p, n);
                q[at] ^= 0x04;
                static listing_t d0, d4;
                fulta_arc_options_t o4 = {.threads = 4};
                indexed_mem(q, n, "x.bin.bz2", &o0, &d0);
                indexed_mem(q, n, "x.bin.bz2", &o4, &d4);
                char what[100];
                snprintf(what, sizeof what, "bzip2 blocks flip at %zu (an end)", at);
                if (!same(&d0, &d4, true, what)) differ++;
            }
            for (size_t cut = n - 12; cut < n; cut++) {
                static listing_t d0, d4;
                fulta_arc_options_t o4 = {.threads = 4};
                indexed_mem(p, cut, "x.bin.bz2", &o0, &d0);
                indexed_mem(p, cut, "x.bin.bz2", &o4, &d4);
                char what[100];
                snprintf(what, sizeof what, "bzip2 blocks cut at %zu (the end)", cut);
                if (!same(&d0, &d4, true, what)) differ++;
                CHECK(d0.err[0] != 0, "%s: an error", what);
            }
            CHECK(differ == 0, "bzip2 blocks, ends: %d damaged runs differ", differ);
            /* the route runs: the stream is read once, not again by the one-thread decoder */
            {
                csrc_t c = {p, n, 0};
                fulta_arc_source_t src = {.ctx = &c, .size = n, .read_at = csrc_read};
                fulta_arc_options_t o = {.threads = 4, .name = "x.bin.bz2"};
                fulta_arc_t *a = NULL;
                CHECK(!fulta_arc_open(&src, &o, &a), "bzip2 blocks reads: open");
                uint64_t at_open = c.read;
                acc_t acc = {~0u, 0};
                fulta_arc_sink_t sk = {&acc, acc_write};
                CHECK(a && !fulta_arc_extract(a, 0, &sk) && acc.n == SIZE[f], "bzip2 blocks reads: extract");
                CHECK(c.read - at_open < n + n / 2, "bzip2 blocks: %llu bytes read for a %zu-byte file",
                      (unsigned long long)(c.read - at_open), n);
                fulta_arc_close(a);
            }
            /* under max_memory 4 MiB at 8 threads: the scan window and the parts stay near it */
            {
                fulta_arc_options_t o = {.threads = 8, .max_memory = 4u << 20, .allocator = BA};
                g_bytes = g_peak = 0;
                static listing_t d8;
                indexed_mem(p, n, "x.bin.bz2", &o, &d8);
                CHECK(!d8.end && !d8.err[0] && g_bytes == 0 && g_peak <= (6u << 20),
                      "bzip2 blocks under max_memory 4 MiB: 0x%x, peak %zu", d8.err[0], g_peak);
            }
            /* the stored combined CRC (in the last bytes): every block holds, the stream does not */
            for (size_t back = 2; back <= 4; back++) {
                memcpy(q, p, n);
                q[n - back] ^= 0x01;
                static listing_t d0, d4;
                fulta_arc_options_t o4 = {.threads = 4};
                indexed_mem(q, n, "x.bin.bz2", &o0, &d0);
                indexed_mem(q, n, "x.bin.bz2", &o4, &d4);
                same(&d0, &d4, true, "bzip2 blocks: the combined CRC");
                CHECK(d0.err[0] == FULTA_ARC_ERR_CORRUPT, "bzip2 blocks: a wrong combined CRC is CORRUPT (0x%x)",
                      d0.err[0]);
            }
            free(q);
        }
        free(p);
    }
}

/* ---- tars over the 64 MiB kept at open: entries are read by decoding again, with parts in flight (D-065) ------- */
static void big_tars(const char *fx) {
    static const char *F[][2] = {{"big.bgzf.tar.gz", "x.tar.gz"}, {"big.streams.tar.bz2", "x.tar.bz2"},
                                 {"big.members.tar.lz", "x.tar.lz"}, {"big.frames.tar.zst", "x.tar.zst"}};
    for (int f = 0; f < 4; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f][0]);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("big tars: %s", F[f][0]); free(p); continue; }
        static listing_t r0, r4;
        fulta_arc_options_t o0 = {0}, o4 = {.threads = 4};
        indexed_mem(p, n, F[f][1], &o0, &r0);
        indexed_mem(p, n, F[f][1], &o4, &r4);
        CHECK(!r0.end && r0.n == 3 && !r0.err[0] && !r0.err[1] && !r0.err[2] && r0.data[1].n == (70u << 20),
              "%s: three entries, the big one whole (0x%x, %d)", F[f][0], r0.end, r0.n);
        same(&r0, &r4, true, F[f][0]);
        fulta_arc_t *a = NULL;                          /* the last, then the first: the decoder starts again */
        o4.name = F[f][1];
        CHECK(!fulta_arc_open_memory(p, n, &o4, &a) && a && fulta_arc_count(a) == 3, "%s: open", F[f][0]);
        if (a) {
            CHECK((fulta_arc_entry(a, 0)->flags & FULTA_ARC_ENTRY_SOLID) != 0, "%s: decoded again (SOLID)", F[f][0]);
            for (int k = 2; k >= 0; k -= 2) {
                acc_t c = {~0u, 0};
                fulta_arc_sink_t sk = {&c, acc_write};
                CHECK(!fulta_arc_extract(a, (size_t)k, &sk) && c.n == r0.data[k].n && c.crc == r0.data[k].crc,
                      "%s: entry %d out of order", F[f][0], k);
            }
            fulta_arc_close(a);
        }
        free(p);
    }
}

/* ---- LZMA2 between dictionary resets (RFC-0005 phase 3, D-068; the plan's E.2) ------------------------------------
 * 7-Zip's -mx1 resets the dictionary every 1 MiB; blob.bin's second MiB is random, so that part starts with an
 * uncompressed chunk that resets it (control 0x01). The damage is put in the bare LZMA2 stream, decoded directly:
 * no container check stands between the two routes, and the bytes given before an error are compared too. */
typedef struct { fa_stream_t base; const uint8_t *p; size_t n, pos; size_t fail_at; } l2src_t;
static fulta_arc_err_t l2src_read(fa_stream_t *s, void *buf, size_t n, size_t *got) {
    l2src_t *z = (l2src_t *)s;
    *got = 0;
    if (z->pos >= z->fail_at) {                         /* fails once, then goes on: an error must not be asked twice */
        z->fail_at = SIZE_MAX;
        return FULTA_ARC_ERR_IO;
    }
    size_t k = z->n - z->pos;
    if (k > n) k = n;
    if (k > z->fail_at - z->pos) k = z->fail_at - z->pos;
    memcpy(buf, z->p + z->pos, k);
    z->pos += k;
    *got = k;
    return FULTA_ARC_OK;
}

typedef struct { acc_t a; fulta_arc_err_t e; size_t peak; } l2res_t;
static l2res_t l2_raw_in(proven_allocator_t al, const uint8_t *p, size_t n, size_t fail_at, uint8_t prop, uint64_t out_size, unsigned threads,
                         uint64_t cap) {
    l2res_t r = {.a = {~0u, 0}};
    fa_limits_t lim = {.alloc = al, .threads = threads, .par_cap = cap};
    l2src_t *src = fa_stream_new(al, sizeof *src, l2src_read, fa_stream_release);
    src->p = p;
    src->n = n;
    src->fail_at = fail_at;
    fa_stream_t *d = NULL;
    if ((r.e = fa_dec_lzma2(&src->base, prop, out_size, &lim, &d))) return r;
    static uint8_t buf[50000];                          /* no multiple of a part or of the input's reads */
    for (;;) {
        size_t got = 0;
        r.e = d->read(d, buf, sizeof buf, &got);
        if (r.e || !got) break;                         /* as a caller: what came with an error is not used */
        acc(&r.a, buf, got);
    }
    fa_stream_destroy(d);
    return r;
}

static l2res_t l2_raw(const uint8_t *p, size_t n, size_t fail_at, uint8_t prop, uint64_t out_size, unsigned threads,
                      uint64_t cap) {
    return l2_raw_in(proven_heap_allocator(), p, n, fail_at, prop, out_size, threads, cap);
}

static int l2_pair(const uint8_t *p, size_t n, size_t fail_at, uint8_t prop, uint64_t out_size, const char *what,
                   size_t at) {
    l2res_t a = l2_raw(p, n, fail_at, prop, out_size, 0, 1u << 30), b = l2_raw(p, n, fail_at, prop, out_size, 4, 1u << 30);
    bool eq = a.e == b.e && a.a.n == b.a.n && a.a.crc == b.a.crc;
    CHECK(eq, "lzma2 %s %zu: 0x%x %llu bytes, one thread 0x%x %llu", what, at, b.e, (unsigned long long)b.a.n, a.e,
          (unsigned long long)a.a.n);
    return !eq;
}

static void lzma2_resets(const char *fx) {
    static const char *F[] = {"blob.l2resets.7z", "blob.l2resets-solid.7z", "blob.l2resets-bcj.7z"};
    uint8_t *a7 = NULL;
    size_t n7 = 0;
    for (int f = 0; f < 3; f++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, F[f]);
        size_t n = 0;
        uint8_t *p = slurp(path, &n);
        if (!p || !n) { SKIP("lzma2 resets: %s", F[f]); free(p); continue; }
        static listing_t r0, rt;
        fulta_arc_options_t o0 = {0};
        indexed_mem(p, n, "x.7z", &o0, &r0);
        CHECK(!r0.end && !r0.err[0] && r0.data[0].n == 3673016 && (f != 1 || (r0.n == 2 && !r0.err[1])),
              "%s: one thread 0x%x 0x%x, %d entries", F[f], r0.end, r0.err[0], r0.n);
        for (size_t t = 0; t < NT; t++) {
            fulta_arc_options_t o = {.threads = THREADS[t]};
            indexed_mem(p, n, "x.7z", &o, &rt);
            same(&r0, &rt, true, F[f]);
        }
        if (f == 0) { a7 = p; n7 = n; } else free(p);
    }
    if (!a7) return;
    size_t head[256], nh = 0, at = 32;                  /* the packed stream starts after the 32-byte header */
    int resets = 0, ucopy = 0;
    uint64_t total = 0, upto[256];
    while (at + 6 < n7 && a7[at] && nh < 256) {
        uint8_t c = a7[at];
        head[nh] = at - 32;
        upto[nh++] = total;
        resets += c == 1 || c >= 0xE0;
        ucopy += c == 1;
        size_t lo = ((size_t)a7[at + 1] << 8 | a7[at + 2]) + 1;
        total += c >= 0x80 ? lo + ((uint64_t)(c & 0x1F) << 16) : lo;
        at += c >= 0x80 ? (c & 0x40 ? 6u : 5u) + ((size_t)a7[at + 3] << 8 | a7[at + 4]) + 1 : 3 + lo;
    }
    const uint8_t *z = a7 + 32;
    size_t n = at + 1 - 32;                             /* with the end byte */
    CHECK(resets >= 4 && ucopy >= 1 && total == 3673016 && z[n - 1] == 0, "lzma2: %d resets, %d by copy, %llu bytes",
          resets, ucopy, (unsigned long long)total);
    const uint8_t PROP = 12;                            /* 256 KiB, as 7-Zip's -mx1 wrote it */
    uint8_t *q = malloc(n + 1);
    int differ = 0;
    for (size_t i = 0; i < nh; i++) {
        uint8_t c = z[head[i]];
        bool near = c == 1 || c >= 0xE0 || (i + 1 < nh && (z[head[i + 1]] == 1 || z[head[i + 1]] >= 0xE0)) || i + 1 == nh;
        for (int b = 0; b < (near ? 8 : 1); b++) {      /* control, sizes, property, then data: near a reset, each */
            memcpy(q, z, n);
            q[head[i] + (size_t)b] ^= (uint8_t)(1u << ((i + (size_t)b) % 8));
            differ += l2_pair(q, n, SIZE_MAX, PROP, total, "header flip", head[i] + (size_t)b);
        }
        for (int c2 = 0; near && c2 < 4; c2++) {        /* cut before the header, in it and after; a failing source */
            size_t cut = head[i] + (size_t)(c2 * 2);
            differ += l2_pair(z, cut, SIZE_MAX, PROP, total, "cut", cut);
            if (c2 == 1) differ += l2_pair(z, n, cut, PROP, total, "source error", cut);
        }
        if (near && i) {                                /* the last byte of the chunk before: its range coder's end */
            memcpy(q, z, n);
            q[head[i] - 1] ^= 1;
            differ += l2_pair(q, n, SIZE_MAX, PROP, total, "chunk end flip", head[i] - 1);
            for (int d = -1; d <= 1; d++)               /* out_size around the boundary: the rest is not read */
                differ += l2_pair(z, n, SIZE_MAX, PROP, upto[i] + (uint64_t)(int64_t)d + (3u << 20), "out_size", i);
            differ += l2_pair(z, n, SIZE_MAX, PROP, upto[i] > 2100000 ? upto[i] : total, "out_size at a reset", i);
        }
    }
    static const uint8_t END[] = {1, 2, 3, 0x7F, 0x80, 0xE0};
    for (size_t k = 0; k < sizeof END; k++) {           /* the end byte, changed */
        memcpy(q, z, n);
        q[n - 1] = END[k];
        differ += l2_pair(q, n, SIZE_MAX, PROP, total, "end byte", END[k]);
        differ += l2_pair(q, n, SIZE_MAX, PROP, total + 1, "end byte, one byte more wanted", END[k]);
    }
    differ += l2_pair(z, n, SIZE_MAX, PROP, total + 1, "one byte more wanted", 0);
    differ += l2_pair(z, n, SIZE_MAX, 0, total, "a 4 KiB dictionary: distances past it", 0);
    differ += l2_pair(z, n, SIZE_MAX, 4, total, "a 16 KiB dictionary", 0);
    l2res_t ref = l2_raw(z, n, SIZE_MAX, PROP, total, 0, 1u << 30);
    CHECK(!ref.e && ref.a.n == total, "lzma2 one thread: 0x%x %llu", ref.e, (unsigned long long)ref.a.n);
    for (uint64_t cap = 1u << 20; cap <= 32u << 20; cap += cap / 3) {   /* a bound that fits no part, one, several */
        l2res_t r = l2_raw(z, n, SIZE_MAX, PROP, total, 8, cap);
        CHECK(r.e == ref.e && r.a.n == ref.a.n && r.a.crc == ref.a.crc, "lzma2 bound %llu: 0x%x",
              (unsigned long long)cap, r.e);
    }
    /* headers that promise much and hold little: 600 chunks of 2 MiB in 7 bytes each. No output is allocated for
     * them, and no more input is kept than there is. */
    static uint8_t lie[4201];
    for (int k = 0; k < 600; k++) memcpy(lie + 7 * k, "\xFF\xFF\xFF\x00\x00\x5D\x00", 7);
    differ += l2_pair(lie, sizeof lie, SIZE_MAX, PROP, UINT64_C(1) << 31, "lying sizes", 0);
    /* a part that leaves one byte held, or a few: the buffer grows from there (a hang once, found by fuzzing) */
    static const uint8_t ONE[] = {0xF9, 0xE5, 0xC0, 0x00, 0x00, 0x00, 0x00, 0xFD};
    for (size_t k = 1; k <= sizeof ONE; k++) differ += l2_pair(ONE, k, SIZE_MAX, PROP, 3u << 20, "few bytes", k);
    uint8_t *long1 = malloc(17 * 65539 + 8);
    for (size_t k = 0; k < 17; k++) {
        memset(long1 + k * 65539, 0xFF, 3);
        long1[k * 65539] = k % 16 ? 2 : 1;
        memset(long1 + k * 65539 + 3, (int)k, 65536);
    }
    for (size_t tail = 0; tail < 8; tail++)             /* 16 chunks are a part; the next reset's header is cut */
        differ += l2_pair(long1, 16 * 65539 + tail, SIZE_MAX, PROP, 3u << 20, "held after a part", tail);
    free(long1);
    CHECK(differ == 0, "lzma2 resets: %d runs differ from one thread", differ);
    free(q);
    free(a7);
}

/* What the route holds stays inside its bound while the walk reads on past parts in flight: six parts of 1 MiB of
 * stored chunks, then 15 MiB with no reset. */
static proven_result_mem_mut_t la_alloc(void *c, proven_size_t n, proven_size_t al) {
    void *p = b_alloc(c, n, al);
    return (proven_result_mem_mut_t){.err = p ? PROVEN_OK : PROVEN_ERR_NOMEM, .value = {p, p ? n : 0}};
}
static proven_result_mem_mut_t la_realloc(void *c, void *q, proven_size_t o, proven_size_t n, proven_size_t al) {
    void *p = b_realloc(c, q, o, n, al);
    return (proven_result_mem_mut_t){.err = p ? PROVEN_OK : PROVEN_ERR_NOMEM, .value = {p, p ? n : 0}};
}
static void lzma2_bound(void) {
    size_t chunks = 21 * 16, n = chunks * 65539 + 1;
    uint8_t *p = malloc(n);
    for (size_t k = 0; k < chunks; k++) {
        uint8_t *h = p + k * 65539;
        h[0] = k % 16 == 0 && k <= 6 * 16 ? 1 : 2;
        h[1] = h[2] = 0xFF;
        for (size_t i = 0; i < 65536; i++) h[3 + i] = (uint8_t)(i * 7 + k);
    }
    p[n - 1] = 0;
    uint64_t total = (uint64_t)chunks * 65536;
    for (uint64_t cap = 8u << 20; cap <= 32u << 20; cap += 4u << 20) {
        l2res_t r[2];
        size_t peak[2];
        for (int t = 0; t < 2; t++) {
            g_bytes = g_peak = 0;
            proven_allocator_t al = {NULL, la_alloc, la_realloc, b_free};
            r[t] = l2_raw_in(al, p, n, SIZE_MAX, 0, total, t ? 8 : 0, cap);
            peak[t] = g_peak;
            CHECK(g_bytes == 0, "lzma2 bound: %zu bytes left", g_bytes);
        }
        CHECK(!r[0].e && r[0].a.n == total && !r[1].e && r[1].a.n == total && r[0].a.crc == r[1].a.crc,
              "lzma2 bound %llu: 0x%x 0x%x", (unsigned long long)cap, r[0].e, r[1].e);
        CHECK(peak[1] <= cap + (1u << 20), "lzma2 bound %llu: peak %zu", (unsigned long long)cap, peak[1]);
        if (cap >= 16u << 20) CHECK(peak[1] > 4u << 20, "lzma2 bound %llu: parts in flight (peak %zu)",
                                    (unsigned long long)cap, peak[1]);
    }
    free(p);
}

int main(void) {
    crc_init();
    const char *fx = t_fixtures();
    CHECK(fulta_arc_cpu_count() >= 1, "cpu count %u", fulta_arc_cpu_count());
    whole_files(fx);
    damaged(fx, "pax.blocks-crc32.tar.xz", 150);
    damaged(fx, "pax.blocks-sha256.tar.xz", 60);
    damaged(fx, "pax.two-streams.tar.xz", 60);
    aimed(fx, "pax.blocks-crc32.tar.xz", false);
    aimed(fx, "pax.blocks-sha256.tar.xz", false);
    aimed(fx, "blob.blocks-crc64.bin.xz", true);
    aimed(fx, "blob.blocks-sha256.bin.xz", true);
    aimed(fx, "blob.blocks-none.bin.xz", true);
    aimed(fx, "pax.blocks-crc32.tar.xz", true);     /* a tar in it: strict, the wrapper's extract fails; kept, all of it */
    aimed(fx, "blob.blocks.zip", true);             /* ZIP method 95: the last block's checks too */
    bare_files(fx);
    bare_parallel_ran(fx);
    bare_damaged(fx, "blob.blocks-crc64.bin.xz", 120);
    bare_damaged(fx, "blob.blocks-none.bin.xz", 60);
    bare_damaged(fx, "blob.blocks-nosize-none.bin.xz", 60);
    bare_damaged(fx, "blob.blocks.zip", 60);
    bare_damaged(fx, "blob.members.lz", 80);
    bare_damaged(fx, "blob.frames.zst", 80);
    bare_damaged(fx, "blob.frames-nosize.zst", 40);
    bare_damaged(fx, "blob.frames-skip.zst", 40);
    bare_damaged(fx, "blob.streams.bz2", 80);
    bare_damaged(fx, "blob.streams-empty.bz2", 40);
    bare_damaged(fx, "text.streams-big.bz2", 40);   /* a stream that fails after a part gave 1 MiB of it */
    bare_damaged(fx, "pax.members.tar.lz", 40);     /* compressed tars through the redecode source (D-065) */
    bare_damaged(fx, "pax.frames.tar.zst", 40);
    bare_damaged(fx, "pax.streams.tar.bz2", 40);
    bare_damaged(fx, "blob.bgzf-small.gz", 80);     /* BGZF members (D-066), several parts */
    bare_damaged(fx, "pax.bgzf-small.tar.gz", 40);
    bare_damaged(fx, "blob.members.gz", 40);
    bare_damaged(fx, "blob.blocks.bz2", 60);        /* one bzip2 stream split at its blocks (D-067) */
    bare_damaged(fx, "blob.blocks-then-stream.bz2", 30);
    bare_damaged(fx, "blob.l2resets.7z", 16);       /* LZMA2 between dictionary resets (D-068) */
    bare_damaged(fx, "blob.l2resets-solid.7z", 6);
    bare_damaged(fx, "blob.l2resets-bcj.7z", 6);
    aimed(fx, "blob.blocks-crc32.bin.xz", true);
    aimed(fx, "blob.blocks-sha256.bin.xz", true);
    index_lies(fx, "blob.blocks-crc64.bin.xz");
    index_lies(fx, "blob.blocks-none.bin.xz");
    index_lies(fx, "blob.blocks-nosize-crc32.bin.xz");   /* headers without sizes: LZMA2's end and the data used */
    index_lies(fx, "blob.blocks-nosize-none.bin.xz");
    lzip_members(fx);
    zstd_frames(fx);
    bzip2_streams(fx);
    bgzf_cases(fx);
    big_tars(fx);
    bgzf_many();
    bzip2_blocks(fx);
    lzma2_resets(fx);
    lzma2_bound();
    lzip_aimed(fx);
    bare_allocator_tests(fx);
    executor_tests(fx);
    memory_sweep(fx);
    peek_one_thread(fx);
    memory_fit(fx);
    allocator_tests(fx);
    cancel_tests(fx);
    return t_report("test_parallel");
}
