/* SPDX-License-Identifier: MIT */
/* test_damage.c - FultaArc: a damage mode per call and the damage report (fulta_arc_extract_ex, fulta_arc_test,
 * fulta_arc_stream_damage), T033. MIT.
 *
 * Whole files: every mode gives OK with verified == delivered == the size. Damaged copies (one byte flipped at spread
 * points): REFUSE gives the damage's error, RECOVER gives FULTA_ARC_DAMAGED with the same first damage and the same
 * verified count, REFUSE's bytes are a prefix of RECOVER's, the bytes below `verified` are the original's, and every
 * report and byte is the same at threads 0 and 3. fulta_arc_test gives RECOVER's report. A multi-block xz, a
 * multi-member lzip and a ZIP entry of method 95 report verified > 0 for damage past their first unit; a single-check
 * format reports 0. The mode does not outlive its call; a limit is never "damage"; every allocation failing in turn
 * leaves nothing behind. */
#include "fulta/arc.h"
#include "testlib.h"

#include <stdint.h>

typedef struct { uint8_t *p; size_t n, cap; } buf_t;
static fulta_arc_err_t buf_write(void *c, const void *d, size_t n) {
    buf_t *b = c;
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 65536;
        while (cap < b->n + n) cap *= 2;
        uint8_t *q = realloc(b->p, cap);
        if (!q) return FULTA_ARC_ERR_NOMEM;
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
    return FULTA_ARC_OK;
}

static bool is_damage(fulta_arc_err_t e) {
    return e == FULTA_ARC_ERR_CORRUPT || e == FULTA_ARC_ERR_TRUNCATED || e == FULTA_ARC_ERR_CHECKSUM ||
           e == FULTA_ARC_ERR_VOLUME_MISSING;
}

static bool same_report(const fulta_arc_damage_t *a, const fulta_arc_damage_t *b) {
    return a->error == b->error && a->verified == b->verified && a->delivered == b->delivered;
}

typedef struct { fulta_arc_err_t open, e; fulta_arc_damage_t d; buf_t out; } run_t;

static void run_free(run_t *r) { free(r->out.p); memset(r, 0, sizeof *r); }

/* Open `p` from memory as `name` and extract entry `index` with `mode`. */
static void run(const uint8_t *p, size_t n, const char *name, size_t index, unsigned threads, bool keep_opt,
                fulta_arc_damage_mode_t mode, run_t *r) {
    memset(r, 0, sizeof *r);
    fulta_arc_options_t o = {.name = name, .threads = threads, .keep_damaged = keep_opt};
    fulta_arc_t *a = NULL;
    r->open = fulta_arc_open_memory(p, n, &o, &a);
    if (r->open) return;
    fulta_arc_sink_t s = {&r->out, buf_write};
    r->e = fulta_arc_extract_ex(a, index, &s, mode, &r->d);
    fulta_arc_close(a);
}

static void test_run(const uint8_t *p, size_t n, const char *name, size_t index, unsigned threads,
                     fulta_arc_err_t *e, fulta_arc_damage_t *d) {
    fulta_arc_options_t o = {.name = name, .threads = threads};
    fulta_arc_t *a = NULL;
    memset(d, 0xA5, sizeof *d);
    if (fulta_arc_open_memory(p, n, &o, &a)) { *e = -1; return; }
    *e = fulta_arc_test(a, index, d);
    fulta_arc_close(a);
}

typedef struct {
    const char *dir, *file, *name;
    size_t index;
    bool units;        /* several checked units: verified can be past 0 */
    bool checked;      /* every byte is covered by a check */
} fx_t;

static const fx_t FX[] = {
    {"stream", "blob.blocks-crc32.bin.xz", "x.bin.xz", 0, true, true},
    {"stream", "blob.blocks-sha256.bin.xz", "x.bin.xz", 0, true, true},
    {"stream", "blob.blocks-nosize-crc32.bin.xz", "x.bin.xz", 0, true, true},
    {"stream", "blob.members.lz", "x.bin.lz", 0, true, true},
    {"stream", "blob.blocks.zip", "x.zip", 0, true, true},
    {"stream", "blob.bin.gz", "x.bin.gz", 0, false, true},
    {"stream", "blob.bin.bz2", "x.bin.bz2", 0, false, true},
    {"stream", "blob.bin.xz", "x.bin.xz", 0, false, true},
    {"lha", "lharc_atari_313a/lh5.lzh", "x.lzh", 0, false, true},
    {"stream", "blob.blocks-none.bin.xz", "x.bin.xz", 0, false, false},   /* no check: verified stays 0 */
    {"stream", "blob.frames.zst", "x.bin.zst", 0, true, true},            /* zstd frames with checksums */
    {"stream", "blob.frames-skip.zst", "x.bin.zst", 0, true, true},       /* pzstd's skippable frames */
    {"stream", "blob.frames-nocheck.zst", "x.bin.zst", 0, false, false},  /* no checksum: verified stays 0 */
    {"stream", "text.frames.zst", "x.bin.zst", 0, true, true},            /* 1 MiB frames of 8 blocks each */
    {"stream", "blob.streams.bz2", "x.bin.bz2", 0, true, true},           /* bzip2 streams, each with its CRC */
    {"stream", "text.streams-big.bz2", "x.bin.bz2", 0, true, true},       /* 3 MiB streams: parts past 1 MiB */
    {"stream", "blob.bgzf.gz", "x.bin.gz", 0, false, true},               /* BGZF: verified stays 0 for gzip */
    {"stream", "blob.bgzf-small.gz", "x.bin.gz", 0, false, true},         /* BGZF in several parts */
    {"stream", "blob.blocks.bz2", "x.bin.bz2", 0, false, true},           /* one bzip2 stream at its blocks */
    {"stream", "blob.members.gz", "x.bin.gz", 0, false, true},            /* two plain members */
    {"zip7z/archives", "izip_deflate.zip", "x.zip", SIZE_MAX, false, true},
    {"zip7z/archives", "7z_nonsolid.7z", "x.7z", SIZE_MAX, false, true},
    {"rar/15", "s0246_single25.rar", "x.rar", SIZE_MAX, false, true},
    {"legacy", "legacy_implode_4k_nolit.zip", "x.zip", SIZE_MAX, false, true},   /* PKZIP 1.01's trial pass */
    {"alzegg", "b001_tiny__v86__b1_def_v86.egg", "x.egg", SIZE_MAX, false, true},
    {"stream", "pax.tar", "x.tar", SIZE_MAX, false, false},
};

/* SIZE_MAX: the first entry that has bytes */
static size_t pick(const uint8_t *p, size_t n, const char *name) {
    fulta_arc_options_t o = {.name = name};
    fulta_arc_t *a = NULL;
    size_t r = 0;
    if (fulta_arc_open_memory(p, n, &o, &a)) return 0;
    for (size_t i = 0; i < fulta_arc_count(a); i++) {
        const fulta_arc_entry_t *e = fulta_arc_entry(a, i);
        if (!(e->flags & FULTA_ARC_ENTRY_DIR) && e->size > 1000) { r = i; break; }
    }
    fulta_arc_close(a);
    return r;
}

static bool prefix(const buf_t *a, const buf_t *b) { return a->n <= b->n && (!a->n || !memcmp(a->p, b->p, a->n)); }

static void whole(const uint8_t *p, size_t n, const fx_t *f, buf_t *ref) {
    static const fulta_arc_damage_mode_t modes[] = {FULTA_ARC_DAMAGE_DEFAULT, FULTA_ARC_DAMAGE_REFUSE,
                                                    FULTA_ARC_DAMAGE_RECOVER};
    for (int m = 0; m < 3; m++)
        for (unsigned th = 0; th <= 3; th += 3) {
            run_t r;
            run(p, n, f->name, f->index, th, false, modes[m], &r);
            CHECK(!r.open && r.e == FULTA_ARC_OK, "%s whole, mode %d, threads %u: open 0x%x, extract 0x%x", f->file,
                  m, th, r.open, r.e);
            CHECK(r.d.error == FULTA_ARC_OK && r.d.verified == r.out.n && r.d.delivered == r.out.n && r.out.n,
                  "%s whole, mode %d: report %x %llu %llu, %zu bytes", f->file, m, r.d.error,
                  (unsigned long long)r.d.verified, (unsigned long long)r.d.delivered, r.out.n);
            if (m == 0 && th == 0) { *ref = r.out; r.out = (buf_t){0}; }
            else CHECK(r.out.n == ref->n && (!ref->n || !memcmp(r.out.p, ref->p, ref->n)), "%s whole: the same bytes",
                       f->file);
            run_free(&r);
        }
    fulta_arc_err_t e;
    fulta_arc_damage_t d;
    test_run(p, n, f->name, f->index, 3, &e, &d);
    CHECK(e == FULTA_ARC_OK && d.error == FULTA_ARC_OK && d.verified == ref->n && d.delivered == ref->n,
          "%s whole: fulta_arc_test 0x%x", f->file, e);
}

/* One damaged copy: the invariants of the modes and the report. Returns 1 when verified went past 0. */
static int damaged_one(const uint8_t *q, size_t n, const fx_t *f, const buf_t *ref, size_t at) {
    run_t r0, k0, r3, k3;
    run(q, n, f->name, f->index, 0, false, FULTA_ARC_DAMAGE_REFUSE, &r0);
    run(q, n, f->name, f->index, 0, false, FULTA_ARC_DAMAGE_RECOVER, &k0);
    run(q, n, f->name, f->index, 3, false, FULTA_ARC_DAMAGE_REFUSE, &r3);
    run(q, n, f->name, f->index, 3, false, FULTA_ARC_DAMAGE_RECOVER, &k3);
    int past = 0;
    CHECK(r0.open == k0.open && r0.open == r3.open, "%s @%zu: open the same", f->file, at);
    if (r0.open) goto out;                       /* the damage is in what open reads: nothing to extract */
    if (r0.e == FULTA_ARC_OK) {
        if (f->checked)
            CHECK(r0.out.n == ref->n && !memcmp(r0.out.p, ref->p, ref->n), "%s @%zu: OK, so the original's bytes",
                  f->file, at);
        CHECK(k0.e == FULTA_ARC_OK && same_report(&r0.d, &k0.d), "%s @%zu: OK in both modes", f->file, at);
        goto threads;
    }
    CHECK(is_damage(r0.e) || r0.e == FULTA_ARC_ERR_UNSUPPORTED || r0.e == FULTA_ARC_ERR_LIMIT,
          "%s @%zu: REFUSE gave 0x%x", f->file, at, r0.e);
    if (!is_damage(r0.e)) {
        CHECK(r0.d.error == FULTA_ARC_OK && k0.e == r0.e, "%s @%zu: not damage, so not recovered (0x%x)", f->file,
              at, k0.e);
        goto threads;
    }
    CHECK(r0.d.error == r0.e, "%s @%zu: the report names REFUSE's error (0x%x, 0x%x)", f->file, at, r0.d.error, r0.e);
    CHECK(r0.d.delivered == r0.out.n && r0.d.verified <= r0.d.delivered, "%s @%zu: REFUSE counts", f->file, at);
    if (k0.e != FULTA_ARC_DAMAGED) {             /* found where the entry starts: nothing to keep, the error */
        CHECK(k0.e == r0.e && !k0.out.n && !r0.out.n && same_report(&k0.d, &r0.d),
              "%s @%zu: RECOVER gave 0x%x after %zu bytes", f->file, at, k0.e, k0.out.n);
        goto threads;
    }
    CHECK(k0.d.error == r0.d.error && k0.d.verified == r0.d.verified, "%s @%zu: the same first damage (%x/%llu, %x/%llu)",
          f->file, at, k0.d.error, (unsigned long long)k0.d.verified, r0.d.error, (unsigned long long)r0.d.verified);
    CHECK(k0.d.delivered == k0.out.n && k0.d.delivered >= r0.d.delivered, "%s @%zu: RECOVER counts", f->file, at);
    CHECK(prefix(&r0.out, &k0.out), "%s @%zu: REFUSE's bytes are a prefix of RECOVER's", f->file, at);
    if (f->checked)
        CHECK(r0.d.verified <= ref->n && (!r0.d.verified || !memcmp(r0.out.p, ref->p, (size_t)r0.d.verified)),
              "%s @%zu: the %llu verified bytes are the original's", f->file, at, (unsigned long long)r0.d.verified);
    if (!f->units) CHECK(r0.d.verified == 0, "%s @%zu: one check per entry, so verified 0", f->file, at);
    past = (r0.d.verified > 0) | (k0.d.delivered > k0.d.verified) << 1;   /* 2: bytes of the damaged unit came out */
    {
        fulta_arc_err_t e;
        fulta_arc_damage_t d;
        test_run(q, n, f->name, f->index, 3, &e, &d);
        CHECK(e == k0.e && same_report(&d, &k0.d), "%s @%zu: fulta_arc_test gives RECOVER's report", f->file, at);
    }
threads:
    CHECK(r3.e == r0.e && same_report(&r3.d, &r0.d) && r3.out.n == r0.out.n &&
              (!r0.out.n || !memcmp(r3.out.p, r0.out.p, r0.out.n)),
          "%s @%zu: REFUSE the same at 3 threads (0x%x/%llu/%llu, 0x%x/%llu/%llu)", f->file, at, r3.e,
          (unsigned long long)r3.d.verified, (unsigned long long)r3.d.delivered, r0.e,
          (unsigned long long)r0.d.verified, (unsigned long long)r0.d.delivered);
    CHECK(k3.e == k0.e && same_report(&k3.d, &k0.d) && k3.out.n == k0.out.n &&
              (!k0.out.n || !memcmp(k3.out.p, k0.out.p, k0.out.n)),
          "%s @%zu: RECOVER the same at 3 threads", f->file, at);
out:
    run_free(&r0); run_free(&k0); run_free(&r3); run_free(&k3);
    return past;
}

static void fixture_tests(const char *fx) {
    for (size_t i = 0; i < sizeof FX / sizeof *FX; i++) {
        const fx_t *f = &FX[i];
        char path[512];
        snprintf(path, sizeof path, "%s/%s/%s", fx, f->dir, f->file);
        size_t n = 0;
        uint8_t *p = t_read_file(path, &n);
        if (!p || !n) { SKIP("%s: fixture not found", f->file); free(p); continue; }
        fx_t fi = *f;
        if (fi.index == SIZE_MAX) fi.index = pick(p, n, fi.name);
        f = &fi;
        buf_t ref = {0};
        whole(p, n, f, &ref);
        uint8_t *q = malloc(n);
        int past = 0, partial = 0, points = 0;
        for (int k = 1; k < 48; k++) {
            size_t at = (size_t)((uint64_t)n * (uint64_t)k / 48);
            memcpy(q, p, n);
            q[at] ^= 0x10;
            int r = damaged_one(q, n, f, &ref, at);
            past += r & 1;
            partial += (r >> 1) & 1;
            points++;
        }
        if (f->units) {
            CHECK(past > 0, "%s: damage past the first unit gave verified > 0 (%d of %d)", f->file, past, points);
            /* blob.frames: one block a frame, so nothing decodes before damage inside it */
            if (!strstr(f->file, "blob.frames"))
                CHECK(partial > points / 3, "%s: RECOVER gave bytes of the damaged unit itself (%d of %d)", f->file,
                      partial, points);
        }
        /* cut short, as a download that stopped: the same invariants */
        int cut_past = 0, cut_bytes = 0;
        for (int k = 1; k < 24; k++) {
            size_t at = (size_t)((uint64_t)n * (uint64_t)k / 24);
            cut_past += damaged_one(p, at, f, &ref, at) & 1;
            run_t r;
            run(p, at, f->name, f->index, 0, false, FULTA_ARC_DAMAGE_RECOVER, &r);
            cut_bytes += r.out.n > 0;
            run_free(&r);
        }
        fprintf(stderr, "note: %s cut at 23 points: RECOVER gave bytes at %d, verified > 0 at %d\n", f->file,
                cut_bytes, cut_past);
        size_t fl = strlen(f->file);
        if (f->units && fl > 3 && !strcmp(f->file + fl - 3, ".xz"))   /* the index is gone: read front to back */
            CHECK(cut_bytes >= 20, "%s: a cut copy still gives the blocks before the cut (%d of 23)", f->file, cut_bytes);
        free(q);
        free(ref.p);
        free(p);
    }
}

/* The mode lasts one call; DEFAULT follows the option; a bad mode is refused. */
static void mode_tests(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/blob.blocks-crc32.bin.xz", fx);
    size_t n = 0;
    uint8_t *p = t_read_file(path, &n);
    if (!p || !n) { SKIP("mode: fixture"); free(p); return; }
    p[n * 2 / 3] ^= 0x10;
    for (int keep = 0; keep <= 1; keep++) {
        fulta_arc_options_t o = {.name = "x.bin.xz", .keep_damaged = keep};
        fulta_arc_t *a = NULL;
        CHECK(!fulta_arc_open_memory(p, n, &o, &a), "mode: open");
        if (!a) continue;
        buf_t b = {0};
        fulta_arc_sink_t s = {&b, buf_write};
        fulta_arc_err_t e;
        e = fulta_arc_extract_ex(a, 0, &s, FULTA_ARC_DAMAGE_DEFAULT, NULL);
        CHECK(keep ? e == FULTA_ARC_DAMAGED : is_damage(e), "mode: DEFAULT follows keep_damaged %d (0x%x)", keep, e);
        b.n = 0;
        e = fulta_arc_extract_ex(a, 0, &s, keep ? FULTA_ARC_DAMAGE_REFUSE : FULTA_ARC_DAMAGE_RECOVER, NULL);
        CHECK(keep ? is_damage(e) : e == FULTA_ARC_DAMAGED, "mode: the other mode (0x%x)", e);
        b.n = 0;
        e = fulta_arc_extract(a, 0, &s);
        CHECK(keep ? e == FULTA_ARC_DAMAGED : is_damage(e), "mode: the mode did not outlive its call (0x%x)", e);
        fulta_arc_damage_t d;
        memset(&d, 0xA5, sizeof d);
        e = fulta_arc_extract_ex(a, 0, &s, (fulta_arc_damage_mode_t)7, &d);
        CHECK(e == FULTA_ARC_ERR_INVALID_ARG && d.error == 0 && d.verified == 0 && d.delivered == 0,
              "mode: a bad mode is refused, the report zeroed");
        e = fulta_arc_extract_ex(a, 9, &s, FULTA_ARC_DAMAGE_RECOVER, &d);
        CHECK(e == FULTA_ARC_ERR_INVALID_ARG && d.error == 0, "mode: a bad index");
        e = fulta_arc_extract_ex(a, 0, NULL, FULTA_ARC_DAMAGE_RECOVER, &d);
        CHECK(e == FULTA_ARC_ERR_INVALID_ARG, "mode: no sink");
        e = fulta_arc_test(a, 0, NULL);
        CHECK(e == FULTA_ARC_DAMAGED, "mode: fulta_arc_test without a report (0x%x)", e);
        free(b.p);
        fulta_arc_close(a);
    }
    CHECK(fulta_arc_extract_ex(NULL, 0, NULL, 0, NULL) == FULTA_ARC_ERR_INVALID_ARG, "mode: no archive");
    CHECK(fulta_arc_test(NULL, 0, NULL) == FULTA_ARC_ERR_INVALID_ARG, "test: no archive");
    free(p);
}

/* A limit is not damage: RECOVER and keep_damaged give it as it is, and the report names no damage. */
static void limit_tests(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/blob.blocks-crc32.bin.xz", fx);
    size_t n = 0;
    uint8_t *p = t_read_file(path, &n);
    if (!p || !n) { SKIP("limit: fixture"); free(p); return; }
    for (int keep = 0; keep <= 1; keep++) {
        fulta_arc_options_t o = {.name = "x.bin.xz", .keep_damaged = keep, .max_memory = 4096};
        fulta_arc_t *a = NULL;
        fulta_arc_err_t e = fulta_arc_open_memory(p, n, &o, &a);
        if (e) { CHECK(e == FULTA_ARC_ERR_LIMIT, "limit: open 0x%x", e); continue; }
        buf_t b = {0};
        fulta_arc_sink_t s = {&b, buf_write};
        fulta_arc_damage_t d;
        e = fulta_arc_extract_ex(a, 0, &s, FULTA_ARC_DAMAGE_RECOVER, &d);
        CHECK(e == FULTA_ARC_ERR_LIMIT && d.error == FULTA_ARC_OK, "limit: RECOVER gives LIMIT (0x%x, report 0x%x)", e,
              d.error);
        e = fulta_arc_extract(a, 0, &s);
        CHECK(e == FULTA_ARC_ERR_LIMIT, "limit: keep_damaged %d gives LIMIT (0x%x)", keep, e);
        free(b.p);
        fulta_arc_close(a);
    }
    free(p);
}

typedef struct { const uint8_t *p; size_t n, pos; } rd_t;
static fulta_arc_err_t rd_read(void *c, void *buf, size_t cap, size_t *got) {
    rd_t *r = c;
    size_t k = r->n - r->pos;
    if (k > cap) k = cap;
    memcpy(buf, r->p + r->pos, k);
    r->pos += k;
    *got = k;
    return FULTA_ARC_OK;
}

/* The stream report: refused before the first entry; whole, then damaged, with and without keep_damaged. */
static void stream_tests(const char *fx) {
    char path[512];
    snprintf(path, sizeof path, "%s/stream/blob.bin.gz", fx);
    size_t n = 0;
    uint8_t *p = t_read_file(path, &n);
    if (!p || !n) { SKIP("stream: fixture"); free(p); return; }
    for (int dmg = 0; dmg <= 1; dmg++)
        for (int keep = 0; keep <= 1; keep++) {
            if (dmg) p[n / 2] ^= 0x10;                 /* put back at the end of this pass: the reader reads lazily */
            rd_t r = {p, n, 0};
            fulta_arc_reader_t rr = {.ctx = &r, .read = rd_read};
            fulta_arc_options_t o = {.name = "x.bin.gz", .keep_damaged = keep};
            fulta_arc_stream_t *s = NULL;
            CHECK(!fulta_arc_stream_open(&rr, &o, &s), "stream: open");
            if (!s) { if (dmg) p[n / 2] ^= 0x10; continue; }
            fulta_arc_damage_t d;
            CHECK(fulta_arc_stream_damage(s, &d) == FULTA_ARC_ERR_INVALID_ARG, "stream: no report before an entry");
            const fulta_arc_entry_t *en;
            CHECK(!fulta_arc_stream_next(s, &en), "stream: an entry");
            uint8_t b[4096];
            size_t got, total = 0;
            fulta_arc_err_t e;
            while (!(e = fulta_arc_stream_read(s, b, sizeof b, &got)) && got) total += got;
            CHECK(!fulta_arc_stream_damage(s, &d), "stream: a report");
            if (!dmg) {
                CHECK(!e && d.error == 0 && d.verified == total && d.delivered == total && total == 100000,
                      "stream: whole (%llu, %llu, %zu)", (unsigned long long)d.verified,
                      (unsigned long long)d.delivered, total);
            } else {
                CHECK(keep ? e == FULTA_ARC_DAMAGED : is_damage(e), "stream: damaged, keep %d (0x%x)", keep, e);
                CHECK(is_damage(d.error) && d.verified == 0 && d.delivered == total,
                      "stream: damaged report (0x%x, %llu, %llu, %zu)", d.error, (unsigned long long)d.verified,
                      (unsigned long long)d.delivered, total);
            }
            CHECK(fulta_arc_stream_next(s, &en) != FULTA_ARC_OK, "stream: one entry");
            CHECK(!fulta_arc_stream_damage(s, &d) && d.delivered == total, "stream: the last entry's report stays");
            fulta_arc_stream_close(s);
            if (dmg) p[n / 2] ^= 0x10;
        }
    CHECK(fulta_arc_stream_damage(NULL, NULL) == FULTA_ARC_ERR_INVALID_ARG, "stream: no stream");
    free(p);
    /* a tar entry in a wrapper is checked only when the wrapper ends: verified 0 until END */
    snprintf(path, sizeof path, "%s/stream/pax.tar.gz", fx);
    p = t_read_file(path, &n);
    if (!p || !n) { SKIP("stream tar: fixture"); free(p); return; }
    rd_t r = {p, n, 0};
    fulta_arc_reader_t rr = {.ctx = &r, .read = rd_read};
    fulta_arc_options_t o = {.name = "x.tar.gz"};
    fulta_arc_stream_t *s = NULL;
    CHECK(!fulta_arc_stream_open(&rr, &o, &s), "stream tar: open");
    if (s) {
        const fulta_arc_entry_t *en;
        fulta_arc_err_t e;
        int entries = 0, early = 0;
        uint64_t last = 0;
        while ((e = fulta_arc_stream_next(s, &en)) == FULTA_ARC_OK) {
            uint8_t b[4096];
            size_t got;
            uint64_t total = 0;
            while (!fulta_arc_stream_read(s, b, sizeof b, &got) && got) total += got;
            fulta_arc_damage_t d;
            fulta_arc_stream_damage(s, &d);
            entries++;
            early += total && d.verified != 0;
            last = total;
        }
        fulta_arc_damage_t d;
        CHECK(e == FULTA_ARC_END && entries > 1 && !early, "stream tar: verified 0 before the wrapper ends (%d of %d)",
              early, entries);
        CHECK(!fulta_arc_stream_damage(s, &d) && d.verified == d.delivered && d.delivered == last,
              "stream tar: after END the last entry is checked (%llu, %llu)", (unsigned long long)d.verified,
              (unsigned long long)d.delivered);
        fulta_arc_stream_close(s);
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

/* Every allocation failing in turn, RECOVER on damaged copies at 0 and 3 threads: NOMEM or the clean run's result,
 * and nothing left. */
static void alloc_tests(const char *fx) {
    static const char *files[][2] = {{"blob.blocks-crc32.bin.xz", "x.bin.xz"}, {"blob.members.lz", "x.bin.lz"}};
    for (int fi = 0; fi < 2; fi++) {
        char path[512];
        snprintf(path, sizeof path, "%s/stream/%s", fx, files[fi][0]);
        size_t n = 0;
        uint8_t *p = t_read_file(path, &n);
        if (!p || !n) { SKIP("alloc: fixture"); free(p); continue; }
        p[n * 2 / 3] ^= 0x10;
        for (unsigned th = 0; th <= 3; th += 3) {
            fulta_arc_options_t o = {.name = files[fi][1], .threads = th,
                                     .allocator = {t_alloc, t_realloc, t_free, NULL}};
            fulta_arc_err_t ref_e = 0;
            fulta_arc_damage_t ref_d = {0};
            int leaks = 0, bad = 0, ends = 0;
            for (long k = -1; k < 3000; k++) {
                g_live = 0; g_calls = 0; g_fail_at = k;
                fulta_arc_t *a = NULL;
                fulta_arc_err_t e = fulta_arc_open_memory(p, n, &o, &a);
                fulta_arc_damage_t d = {0};
                if (!e) {
                    buf_t b = {0};
                    fulta_arc_sink_t s = {&b, buf_write};
                    e = fulta_arc_extract_ex(a, 0, &s, FULTA_ARC_DAMAGE_RECOVER, &d);
                    free(b.p);
                    fulta_arc_close(a);
                }
                if (g_live) leaks++;
                if (k < 0) { ref_e = e; ref_d = d; continue; }
                if (e == ref_e) { if (!same_report(&d, &ref_d)) bad++; ends++; }
                else if (e != FULTA_ARC_ERR_NOMEM) { bad++; CHECK(false, "alloc %s, threads %u, failing %ld: 0x%x",
                                                                  files[fi][0], th, k, e); }
                if (g_calls <= k) break;
            }
            g_fail_at = -1;
            CHECK(ref_e == FULTA_ARC_DAMAGED, "alloc %s: the clean run recovers (0x%x)", files[fi][0], ref_e);
            CHECK(leaks == 0 && bad == 0 && ends > 0, "alloc %s, threads %u: %d leaks, %d wrong, %d whole runs",
                  files[fi][0], th, leaks, bad, ends);
        }
        free(p);
    }
}

static const char *g_pw;
static fulta_arc_err_t pw_cb(void *c, uint32_t at, const char **o) {
    (void)c;
    if (at || !g_pw) return FULTA_ARC_ERR_PASSWORD_NEEDED;
    *o = g_pw;
    return FULTA_ARC_OK;
}

static fulta_arc_err_t pw_extract(const uint8_t *p, size_t n, const char *name, const char *pw, fulta_arc_damage_t *d,
                                  size_t *got) {
    g_pw = pw;
    fulta_arc_options_t o = {.name = name, .password = pw_cb};
    fulta_arc_t *a = NULL;
    fulta_arc_err_t e = fulta_arc_open_memory(p, n, &o, &a);
    if (!e) {
        buf_t b = {0};
        fulta_arc_sink_t s = {&b, buf_write};
        e = fulta_arc_extract_ex(a, pick(p, n, name), &s, FULTA_ARC_DAMAGE_RECOVER, d);
        *got = b.n;
        free(b.p);
    }
    fulta_arc_close(a);
    g_pw = NULL;
    return e;
}

/* A wrong password is not damage, even under RECOVER: no DAMAGED with garbage. ZipCrypto checks one byte, so a wrong
 * password that passes it is looked for; its data must not be recovered. 7zAES has no check: bad data is WRONG. */
static void password_tests(const char *fx) {
    static const char *files[][3] = {{"7z_aes.7z", "x.7z", "pass1234"}, {"zip_zipcrypto7z.zip", "x.zip", "pass1234"},
                                     {"zip_aes256.zip", "x.zip", "pass1234"}};
    for (int fi = 0; fi < 3; fi++) {
        char path[512];
        snprintf(path, sizeof path, "%s/zip7z/archives/%s", fx, files[fi][0]);
        size_t n = 0;
        uint8_t *p = t_read_file(path, &n);
        if (!p || !n) { SKIP("password: %s", files[fi][0]); free(p); continue; }
        fulta_arc_damage_t d;
        size_t got = 0;
        fulta_arc_err_t e = pw_extract(p, n, files[fi][1], files[fi][2], &d, &got);
        CHECK(e == FULTA_ARC_OK && d.error == 0 && d.verified == got && got, "%s: the right password (0x%x)",
              files[fi][0], e);
        int passed = 0;
        int tries = fi == 1 ? 3000 : fi == 2 ? 40 : 1;   /* ZipCrypto: about 12 pass; AES: PBKDF2 is slow */
        int with_bytes = 0;                             /* past the check, and the garbage decoded for a while */
        for (int k = 0; k < tries; k++) {
            char w[16];
            snprintf(w, sizeof w, "w%d", k);
            e = pw_extract(p, n, files[fi][1], w, &d, &got);
            CHECK(e != FULTA_ARC_DAMAGED && e != FULTA_ARC_OK, "%s: wrong password %s gave 0x%x", files[fi][0], w, e);
            if (e == FULTA_ARC_ERR_PASSWORD_WRONG) {
                CHECK(d.error == 0, "%s: a wrong password is not damage", files[fi][0]);
            } else {
                passed++;                               /* past the check (ZipCrypto: 1 in 256; AES: 1 in 65,536) */
                with_bytes += got > 0;
                CHECK(is_damage(e) && d.error == e, "%s: %s passed the check and gave 0x%x", files[fi][0], w, e);
            }
        }
        if (fi == 1) CHECK(passed > 0 && with_bytes > 0, "zipcrypto: wrong passwords past the check: %d, %d with bytes",
                           passed, with_bytes);
        free(p);
    }
}

int main(void) {
    const char *fx = t_fixtures();
    fixture_tests(fx);
    mode_tests(fx);
    limit_tests(fx);
    stream_tests(fx);
    alloc_tests(fx);
    password_tests(fx);
    return t_report("test_damage");
}
