/* SPDX-License-Identifier: MIT */
/* test_alz_bzip2.c - ALZ method 1 (src/alz/alz_bzip2.c), T034. MIT.
 *
 * The streams are made here: libbzip2 compresses an input of one block, and its block body is put between ALZ's marks
 * (docs/provenance/alz/format.md section 5). So the encoder, not the decoder under test, says what the bytes are. Each is
 * decoded from pieces of several sizes, in a buffer of exactly its size; then every cut and a set of flips must end in
 * an error or in the right number of bytes, and refused allocations in NOMEM. */
#include "testlib.h"

#include "alz/alz_bzip2.h"
#include "proven/heap.h"

#include <stdlib.h>
#include <string.h>

#define BZ_NO_STDIO
#include "bzlib.h"

typedef struct bits { uint8_t *p; size_t n; } bits_t;   /* n bits, most significant first */

static unsigned bit(const uint8_t *p, size_t i) { return p[i / 8] >> (7 - i % 8) & 1; }
static uint64_t peek(const uint8_t *p, size_t at, unsigned n) {
    uint64_t v = 0;
    for (unsigned i = 0; i < n; i++) v = v << 1 | bit(p, at + i);
    return v;
}
static void put(bits_t *b, unsigned v) {
    if (b->n % 8 == 0) b->p[b->n / 8] = 0;
    b->p[b->n / 8] |= (uint8_t)(v << (7 - b->n % 8));
    b->n++;
}
static void put32(bits_t *b, uint32_t v) { for (int i = 31; i >= 0; i--) put(b, v >> i & 1); }

/* one block of `in`, as ALZ frames it */
static void add_block(bits_t *b, const uint8_t *in, size_t n) {
    unsigned cap = (unsigned)(n + n / 50 + 1000);
    uint8_t *z = malloc(cap);
    int r = z ? BZ2_bzBuffToBuffCompress((char *)z, &cap, (char *)(uintptr_t)in, (unsigned)n, 9, 0, 30) : BZ_MEM_ERROR;
    CHECK(r == BZ_OK, "libbzip2 compresses %zu bytes", n);
    if (r != BZ_OK) { free(z); return; }
    CHECK(peek(z, 32, 48) == UINT64_C(0x314159265359), "a block first");
    size_t end = 0;
    for (unsigned pad = 0; pad < 8 && !end; pad++)
        if (peek(z, (size_t)cap * 8 - pad - 80, 48) == UINT64_C(0x177245385090)) end = (size_t)cap * 8 - pad - 80;
    CHECK(end != 0, "the end mark");
    put32(b, 0x444C5A01);
    for (size_t i = 32 + 48 + 32 + 1; i < end; i++) put(b, bit(z, i));
    free(z);
}

typedef struct src { const uint8_t *p; size_t n, at, piece; uint8_t *copy; } src_t;
/* each piece is in a block of its own, freed at the next: a decoder that keeps a pointer is caught */
static size_t next(void *c, const uint8_t **p) {
    src_t *s = c;
    free(s->copy);
    s->copy = NULL;
    size_t n = s->n - s->at < s->piece ? s->n - s->at : s->piece;
    if (!n) return 0;
    s->copy = malloc(n);
    if (!s->copy) return 0;
    memcpy(s->copy, s->p + s->at, n);
    s->at += n;
    *p = s->copy;
    return n;
}

static fa_alz_bz_t run(proven_allocator_t a, const uint8_t *p, size_t n, size_t piece, uint8_t *out, size_t size) {
    src_t s = {p, n, 0, piece, NULL};
    fa_alz_bz_t r = fa_alz_bunzip2(a, next, &s, out, size);
    free(s.copy);
    return r;
}

static uint32_t g_rng = 20261129;
static uint32_t rnd(void) { g_rng = g_rng * 1664525u + 1013904223u; return g_rng >> 8; }

static void one(const char *name, const uint8_t *const *in, const size_t *len, size_t blocks, bool cuts) {
    size_t size = 0;
    for (size_t i = 0; i < blocks; i++) size += len[i];
    bits_t b = {malloc(size * 2 + 4096), 0};
    uint8_t *out = malloc(size + 1);
    for (size_t i = 0; i < blocks; i++) add_block(&b, in[i], len[i]);
    put32(&b, 0x444C5A02);
    size_t n = (b.n + 7) / 8;
    static const size_t pieces[] = {1, 2, 3, 4, 5, 7, 64, 4096, SIZE_MAX};
    for (size_t k = 0; k < sizeof pieces / sizeof pieces[0]; k++) {
        if (n > 200000 && pieces[k] < 64) continue;
        memset(out, 0xA5, size + 1);
        fa_alz_bz_t r = run(proven_heap_allocator(), b.p, n, pieces[k], out, size);
        bool same = r == FA_ALZ_BZ_OK;
        size_t at = 0;
        for (size_t i = 0; i < blocks && same; at += len[i++]) same = memcmp(out + at, in[i], len[i]) == 0;
        CHECK(same && out[size] == 0xA5, "%s: pieces of %zu: %d", name, pieces[k], (int)r);
    }
    CHECK(run(proven_heap_allocator(), b.p, n, 64, out, size - 1) == FA_ALZ_BZ_CORRUPT, "%s: one byte too many", name);
    uint8_t *big = malloc(size + 1);
    CHECK(run(proven_heap_allocator(), b.p, n, 64, big, size + 1) == FA_ALZ_BZ_CORRUPT, "%s: one byte too few", name);
    free(big);
    if (cuts) {
        for (size_t c = 0; c < n; c++) {
            fa_alz_bz_t r = run(proven_heap_allocator(), b.p, c, 64, out, size);
            CHECK(r == FA_ALZ_BZ_CORRUPT, "%s cut at %zu of %zu: %d", name, c, n, (int)r);
        }
        uint8_t *m = malloc(n);
        for (int k = 0; k < 4000; k++) {
            memcpy(m, b.p, n);
            for (unsigned f = 1 + rnd() % 3; f; f--) m[rnd() % n] ^= (uint8_t)(1u << rnd() % 8);
            out[size] = 0xA5;
            fa_alz_bz_t r = run(proven_heap_allocator(), m, n, 1 + rnd() % 70, out, size);
            CHECK((r == FA_ALZ_BZ_OK || r == FA_ALZ_BZ_CORRUPT) && out[size] == 0xA5, "%s flip %d: %d", name, k, (int)r);
        }
        free(m);
    }
    free(out);
    free(b.p);
}

static proven_allocator_t g_heap;
static int g_left, g_live;
static proven_result_mem_mut_t f_alloc(void *c, size_t n, size_t al) {
    (void)c;
    if (g_left-- <= 0) return (proven_result_mem_mut_t){.err = PROVEN_ERR_NOMEM};
    proven_result_mem_mut_t r = g_heap.alloc_fn(g_heap.ctx, n, al);
    if (proven_is_ok(r.err)) g_live++;
    return r;
}

int main(void) {
    enum { N = 60000 };
    static uint8_t text[N], noise[N], runs[N], zero[N], all[256], byte[1] = {'x'};
    for (size_t i = 0; i < N; i++) {
        text[i] = (uint8_t)"the quick brown fox jumps over the lazy dog "[rnd() % 44];
        noise[i] = (uint8_t)rnd();
        runs[i] = (uint8_t)(i / 1 % 700 < 600 ? 'a' + i / 700 % 3 : rnd());
    }
    for (int i = 0; i < 256; i++) all[i] = (uint8_t)i;
    one("one byte", (const uint8_t *[]){byte}, (size_t[]){1}, 1, true);
    one("all bytes", (const uint8_t *[]){all}, (size_t[]){256}, 1, true);
    one("text", (const uint8_t *[]){text}, (size_t[]){2000}, 1, true);
    one("four equal bytes at the end", (const uint8_t *[]){zero}, (size_t[]){4}, 1, true);
    one("runs", (const uint8_t *[]){runs}, (size_t[]){N}, 1, false);
    one("noise", (const uint8_t *[]){noise}, (size_t[]){N}, 1, false);
    one("zeros", (const uint8_t *[]){zero}, (size_t[]){N}, 1, true);
    one("blocks", (const uint8_t *[]){text, byte, runs, noise, zero}, (size_t[]){N, 1, N, N, N}, 5, false);
    one("two blocks", (const uint8_t *[]){text, all}, (size_t[]){300, 256}, 2, true);
    /* the largest block libbzip2 makes at -9 (900,000 less 19 in its accounting) */
    static uint8_t full[899900];
    for (size_t i = 0; i < sizeof full; i++) full[i] = (uint8_t)(i & 1 ? rnd() | 1 : rnd() & ~1u);
    one("a full block", (const uint8_t *[]){full}, (size_t[]){sizeof full}, 1, false);
    uint8_t o[4];
    CHECK(run(proven_heap_allocator(), NULL, 0, 1, o, 1) == FA_ALZ_BZ_CORRUPT, "nothing");
    CHECK(run(proven_heap_allocator(), (const uint8_t *)"DLZ\x03....", 8, 1, o, 1) == FA_ALZ_BZ_CORRUPT, "another mark");
    /* allocations refused one after another */
    g_heap = proven_heap_allocator();
    proven_allocator_t fail = g_heap;
    fail.alloc_fn = f_alloc;
    for (int k = 0; k < 5; k++) {
        g_left = k;
        CHECK(run(fail, (const uint8_t *)"DLZ\x02", 4, 4, o, 1) == FA_ALZ_BZ_NOMEM, "allocation %d refused", k);
    }
    return t_report("test_alz_bzip2");
}
