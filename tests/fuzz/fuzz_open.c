/* SPDX-License-Identifier: MIT */
/* fuzz_open.c - libFuzzer harness: every reader on untrusted bytes, then the writer on what they produced.
 *
 * The first input byte picks the knobs (password, code page, keep_damaged, a convert to ZIP or 7z), the rest is the
 * archive. Every entry is extracted into a sink that stops at 4 MiB; names are walked to their NUL. Memory is capped
 * with max_memory/max_dictionary so a declared-huge dictionary is a LIMIT, not an out-of-memory abort, and each input
 * is cancelled after 2 s of CPU: a small archive that honestly declares gigabytes (a decompression bomb) is the
 * caller's to stop, through cancel or the sink, and is not a finding.
 *
 *   make fuzz            build/fuzz/fuzz_open (clang, ASan + UBSan + libFuzzer)
 *   build/fuzz/fuzz_open -max_len=131072 -timeout=15 -rss_limit_mb=2500 CORPUS_DIR
 * A corpus: the fixtures, each prefixed by a knob byte (0x00, 0x21, 0xA1 cover reading, convert to ZIP, to 7z).
 */
#include "fulta/arc.h"

#include <stdint.h>
#include <string.h>
#include <time.h>

#define SINK_CAP (UINT64_C(4) << 20)

static clock_t g_start;
static int over_time(void *ctx) { (void)ctx; return clock() - g_start > 2 * CLOCKS_PER_SEC; }

static fulta_arc_err_t cap_write(void *ctx, const void *data, size_t n) {
    uint64_t *total = ctx;
    if (n && !data) __builtin_trap();
    *total += n;
    return *total > SINK_CAP ? FULTA_ARC_ERR_LIMIT : FULTA_ARC_OK;
}

static fulta_arc_err_t pw_cb(void *ctx, uint32_t attempt, const char **out) {
    (void)ctx;
    if (attempt >= 1) return FULTA_ARC_ERR_PASSWORD_NEEDED;
    *out = "password";
    return FULTA_ARC_OK;
}

static int wprogress(void *ctx, uint64_t done, uint64_t total) { (void)ctx; (void)done; (void)total; return over_time(NULL); }

static fulta_arc_err_t w_cap(void *ctx, const void *d, size_t n) {
    (void)d;
    uint64_t *t = ctx;
    *t += n;
    return *t > (UINT64_C(16) << 20) ? FULTA_ARC_ERR_LIMIT : FULTA_ARC_OK;
}
static fulta_arc_err_t w_patch(void *ctx, uint64_t off, const void *d, size_t n) {
    (void)d;
    uint64_t *t = ctx;
    return off + n > *t ? FULTA_ARC_ERR_IO : FULTA_ARC_OK;
}

typedef struct { const uint8_t *p; size_t n, pos; unsigned step; } fuzz_rd_t;
static fulta_arc_err_t fuzz_read(void *ctx, void *buf, size_t cap, size_t *got) {
    fuzz_rd_t *r = ctx;
    size_t k = r->n - r->pos;
    if (k > cap) k = cap;
    size_t s = 1 + (r->pos * 31 + r->step) % 4096;
    if (k > s) k = s;
    memcpy(buf, r->p + r->pos, k);
    r->pos += k;
    *got = k;
    return FULTA_ARC_OK;
}

static int inline_submit(void *ctx, void (*fn)(void *), void *arg) { (void)ctx; fn(arg); return 0; }

/* The damage modes (fulta_arc_extract_ex): a hash of every byte, and of the first `mark` bytes. */
typedef struct { uint64_t n, mark, h, hmark; } hsink_t;
static fulta_arc_err_t h_write(void *ctx, const void *data, size_t n) {
    hsink_t *s = ctx;
    const uint8_t *p = data;
    if (s->n + n > SINK_CAP) return FULTA_ARC_ERR_LIMIT;   /* refused, so not counted: delivered is what was taken */
    for (size_t i = 0; i < n; i++) {
        s->h = (s->h ^ p[i]) * 0x100000001B3ull;
        if (++s->n == s->mark) s->hmark = s->h;
    }
    return FULTA_ARC_OK;
}
static bool is_damage(fulta_arc_err_t e) {
    return e == FULTA_ARC_ERR_CORRUPT || e == FULTA_ARC_ERR_TRUNCATED || e == FULTA_ARC_ERR_CHECKSUM ||
           e == FULTA_ARC_ERR_VOLUME_MISSING;
}
typedef struct { fulta_arc_err_t re, ke; fulta_arc_damage_t rd, kd; bool skip; } modes_t;
/* REFUSE then RECOVER on one entry, and the invariants between them. */
static modes_t modes(fulta_arc_t *a, size_t i) {
    modes_t m = {0};
    hsink_t r = {.mark = UINT64_MAX, .h = 1469598103934665603ull};
    fulta_arc_sink_t s = {.ctx = &r, .write = h_write};
    m.re = fulta_arc_extract_ex(a, i, &s, FULTA_ARC_DAMAGE_REFUSE, &m.rd);
    hsink_t k = {.mark = r.n, .h = 1469598103934665603ull, .hmark = r.n ? 0 : 1469598103934665603ull};
    s.ctx = &k;
    m.ke = fulta_arc_extract_ex(a, i, &s, FULTA_ARC_DAMAGE_RECOVER, &m.kd);
    if (m.rd.verified > m.rd.delivered || m.kd.verified > m.kd.delivered) __builtin_trap();
    if (m.rd.delivered != r.n || m.kd.delivered != k.n) __builtin_trap();
    /* only data outcomes are compared: a cancel, a limit or a password (whose callback answers once per archive,
       so an earlier call changes the next one's code) are not about the bytes */
    bool rd = m.re == FULTA_ARC_OK || is_damage(m.re), kd = m.ke == FULTA_ARC_OK || m.ke == FULTA_ARC_DAMAGED ||
                                                          is_damage(m.ke);
    m.skip = !rd || !kd;
    if (m.skip) return m;
    if (m.ke == FULTA_ARC_DAMAGED && !is_damage(m.kd.error)) __builtin_trap();
    if (m.re == FULTA_ARC_OK && (m.ke != FULTA_ARC_OK || k.n != r.n || k.h != r.h)) __builtin_trap();
    if (is_damage(m.re)) {
        if (m.rd.error != m.re) __builtin_trap();
        if (m.ke == FULTA_ARC_DAMAGED) {                     /* REFUSE's bytes are a prefix of RECOVER's */
            if (m.kd.error != m.rd.error || m.kd.verified != m.rd.verified || k.n < r.n || k.hmark != r.h)
                __builtin_trap();
        }
    }
    return m;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    g_start = clock();
    if (size < 1) return 0;
    uint8_t k = data[0];
    data++; size--;
    fulta_arc_options_t o = {
        .max_memory = UINT64_C(256) << 20, .max_dictionary = UINT64_C(64) << 20,
        .password = (k & 1) ? pw_cb : NULL,
        .codepage = (fulta_arc_codepage_t)((k >> 1) & 3),          /* AUTO, UTF8, 437, 949 */
        .keep_damaged = (k & 8) != 0,
        .name = "fuzz.bin",
        .cancel = over_time,
    };
    /* the forward-only API on the same bytes (as a reader that gives them in pieces of 1 to 4096), checked the same
       way; and the indexed open below */
    {
        fuzz_rd_t rd = {data, size, 0, (unsigned)(k >> 4) * 271u + 1u};
        fulta_arc_reader_t r = {.ctx = &rd, .read = fuzz_read};
        fulta_arc_stream_t *st = NULL;
        if (fulta_arc_stream_open(&r, &o, &st) == FULTA_ARC_OK) {
            const fulta_arc_entry_t *e;
            for (int i = 0; i < 4096 && fulta_arc_stream_next(st, &e) == FULTA_ARC_OK; i++) {
                if (!e || !e->name || !e->method || e->name[0] == '/') __builtin_trap();
                uint64_t total = 0;
                if (i & 1) {                                         /* every other entry skipped unread */
                    fulta_arc_sink_t s = {.ctx = &total, .write = cap_write};
                    (void)fulta_arc_stream_extract(st, &s);
                }
            }
            fulta_arc_stream_close(st);
        }
    }
    /* xz through the parallel blocks (RFC-0005), threads 3: memory safety and the pool's teardown on any input */
    if (size >= 6 && !memcmp(data, "\xFD" "7zXZ\0", 6)) {
        fuzz_rd_t rd = {data, size, 0, (unsigned)(k >> 4) * 271u + 1u};
        fulta_arc_reader_t r = {.ctx = &rd, .read = fuzz_read};
        fulta_arc_options_t o3 = o;
        o3.threads = 3;
        fulta_arc_stream_t *st = NULL;
        if (fulta_arc_stream_open(&r, &o3, &st) == FULTA_ARC_OK) {
            const fulta_arc_entry_t *e;
            for (int i = 0; i < 4096 && fulta_arc_stream_next(st, &e) == FULTA_ARC_OK; i++) {
                uint64_t total = 0;
                fulta_arc_sink_t s = {.ctx = &total, .write = cap_write};
                if (i % 3 != 2) (void)fulta_arc_stream_extract(st, &s);   /* some left unread, so close abandons parts */
            }
            fulta_arc_stream_close(st);
        }
    }
    /* the indexed readers' parallel parts (RFC-0005 phases 1b, 2): a bare .xz, ZIP (method 95), lzip members, zstd frames,
       threads 3, on the built-in pool or (odd sizes) on an executor that runs each part inside submit */
    if (size >= 6 && (!memcmp(data, "\xFD" "7zXZ\0", 6) || !memcmp(data, "PK", 2) || !memcmp(data, "LZIP", 4) ||
                      !memcmp(data, "\x28\xB5\x2F\xFD", 4) || (data[0] & 0xF0) == 0x50 ||   /* zstd, skippable */
                      !memcmp(data, "BZh", 3) || !memcmp(data, "\x1F\x8B\x08", 3) || !memcmp(data, "7z\xBC\xAF", 4))) {         /* bzip2, gzip/BGZF, 7z */
        fulta_arc_options_t o3 = o;
        o3.threads = 3;
        if (size & 1) o3.executor = (fulta_arc_executor_t){NULL, inline_submit};
        fulta_arc_t *a3 = NULL;
        if (fulta_arc_open_memory(data, size, &o3, &a3) == FULTA_ARC_OK) {
            size_t n3 = fulta_arc_count(a3);
            for (size_t i = 0; i < n3 && i < 64; i++) {
                uint64_t total = 0;
                fulta_arc_sink_t s = {.ctx = &total, .write = cap_write};
                (void)fulta_arc_extract(a3, i, &s);
            }
            /* the damage modes, at 3 threads and at 0: the same codes and reports (RFC-0005 rule 9) */
            fulta_arc_options_t o0 = o3;
            o0.threads = 0;
            o0.executor = (fulta_arc_executor_t){0};
            fulta_arc_t *a0 = NULL;
            if (fulta_arc_open_memory(data, size, &o0, &a0) == FULTA_ARC_OK && fulta_arc_count(a0) == n3) {
                for (size_t i = 0; i < n3 && i < 4; i++) {
                    modes_t m3 = modes(a3, i), m0 = modes(a0, i);
                    if (m3.skip || m0.skip) continue;
                    if (m3.re != m0.re || m3.ke != m0.ke || m3.rd.error != m0.rd.error ||
                        m3.rd.verified != m0.rd.verified || m3.rd.delivered != m0.rd.delivered ||
                        m3.kd.error != m0.kd.error || m3.kd.verified != m0.kd.verified ||
                        m3.kd.delivered != m0.kd.delivered)
                        __builtin_trap();
                }
            }
            fulta_arc_close(a0);
        }
        fulta_arc_close(a3);
    }
    fulta_arc_t *arc = NULL;
    if (fulta_arc_open_memory(data, size, &o, &arc) != FULTA_ARC_OK) { fulta_arc_close(arc); return 0; }
    size_t n = fulta_arc_count(arc);
    for (size_t i = 0; i < n && i < 4096; i++) {
        const fulta_arc_entry_t *e = fulta_arc_entry(arc, i);
        if (!e || !e->name || !e->method) __builtin_trap();
        volatile size_t l = strlen(e->name) + strlen(e->method);
        for (size_t j = 0; j < e->name_raw_size; j++) l += e->name_raw[j];
        (void)l;
        if (e->name[0] == '/') __builtin_trap();                   /* never absolute */
        uint64_t total = 0;
        fulta_arc_sink_t s = {.ctx = &total, .write = cap_write};
        (void)fulta_arc_extract(arc, i, &s);
        if (k & 16) (void)fulta_arc_check_password(arc, i);
    }
    (void)fulta_arc_entry(arc, n);                                 /* out of range: NULL */
    if (k & 32) {                                                  /* the writer on untrusted names and data */
        fulta_arc_edit_t *ed = NULL;
        if (fulta_arc_edit_begin(arc, &ed) == FULTA_ARC_OK) {
            if (n && (k & 64)) (void)fulta_arc_edit_remove(ed, 0);
            uint64_t t = 0;
            fulta_arc_write_sink_t ws = {.ctx = &t, .write = w_cap, .patch = w_patch};
            fulta_arc_write_options_t wo = {.level = 1, .progress = wprogress};
            (void)fulta_arc_edit_write(ed, (k & 128) ? FULTA_ARC_FORMAT_7Z : FULTA_ARC_FORMAT_ZIP, &ws, &wo);
            fulta_arc_edit_free(ed);
        }
    }
    fulta_arc_close(arc);
    return 0;
}
