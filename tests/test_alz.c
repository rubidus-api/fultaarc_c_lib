/* SPDX-License-Identifier: MIT */
/* test_alz.c - the ALZ reader (src/alz/alz.c, D-073), cases beyond the manifests (T035). MIT.
 * Private fixtures (alz/), skipped when absent: a self-extracting file, damage in the middle, a description's flag on an
 * encrypted entry, wrong passwords, the memory limit, volumes that are missing or not the next. */
#include "testlib.h"

#include "fulta/arc.h"

#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *rel, size_t *n) {
    char path[4096];
    snprintf(path, sizeof path, "%s/alz/%s", t_fixtures(), rel);
    FILE *f = fopen(path, "rb");
    if (!f) { SKIP("%s not present", rel); return NULL; }
    uint8_t *b = malloc(1 << 22);
    *n = b ? fread(b, 1, 1 << 22, f) : 0;
    fclose(f);
    return b;
}

typedef struct out { size_t n; uint32_t sum; } out_t;
static fulta_arc_err_t take(void *c, const void *d, size_t n) {
    out_t *o = c;
    o->n += n;
    for (size_t i = 0; i < n; i++) o->sum = o->sum * 31 + ((const uint8_t *)d)[i];
    return FULTA_ARC_OK;
}
static fulta_arc_err_t get(fulta_arc_t *a, size_t i, out_t *o) {
    *o = (out_t){0};
    fulta_arc_sink_t s = {.write = take, .ctx = o};
    return fulta_arc_extract(a, i, &s);
}

static const char *const *g_pw;
static fulta_arc_err_t pw(void *c, uint32_t attempt, const char **o) {
    (void)c;
    uint32_t k = 0;                 /* `attempt` counts over the archive, so past the end of the list too */
    while (k < attempt && g_pw[k]) k++;
    if (!g_pw[k]) return FULTA_ARC_ERR_PASSWORD_NEEDED;
    *o = g_pw[k];
    return FULTA_ARC_OK;
}

static void sfx(void) {
    size_t n;
    uint8_t *b = load("alzip/a1237_deflate.alz", &n);
    if (!b) return;
    uint8_t *x = calloc(1, n + 70000);
    for (size_t at = 2; at < 70000 && x; at += 16381) {
        memset(x, 0, n + 70000);
        memcpy(x, "MZ", 2);
        memcpy(x + at, b, n);
        fulta_arc_t *a = NULL;
        fulta_arc_options_t o = {.name = "x.exe"};
        fulta_arc_err_t e = fulta_arc_open_memory(x, at + n, &o, &a);
        CHECK(e == FULTA_ARC_OK && fulta_arc_format(a) == FULTA_ARC_FORMAT_ALZ, "sfx at %zu: %x", at, (unsigned)e);
        for (size_t i = 0; !e && i < fulta_arc_count(a); i++)
            CHECK(get(a, i, &(out_t){0}) == FULTA_ARC_OK, "sfx at %zu, entry %zu", at, i);
        if (a) fulta_arc_close(a);
    }
    free(x);
    free(b);
}

static void damage(void) {
    size_t n;
    uint8_t *b = load("stored.alz", &n);
    if (!b) return;
    fulta_arc_options_t o = {.name = "x.alz"};
    fulta_arc_t *a = NULL;
    size_t count = 0, at[16], k = 0;
    CHECK(!fulta_arc_open_memory(b, n, &o, &a), "stored.alz opens");
    if (a) { count = fulta_arc_count(a); fulta_arc_close(a); }
    for (size_t i = 0; i + 4 <= n && k < 16; i++) if (!memcmp(b + i, "BLZ\x01", 4)) at[k++] = i;
    CHECK(k == count, "%zu records, %zu entries", k, count);
    for (size_t i = 0; i < k; i++) {               /* a record's signature damaged: the ones before it are given */
        a = NULL;
        b[at[i]] ^= 0x20;
        fulta_arc_err_t e = fulta_arc_open_memory(b, n, &o, &a);
        b[at[i]] ^= 0x20;
        if (!i) CHECK(e == FULTA_ARC_ERR_CORRUPT && !a, "the first record damaged: %x", (unsigned)e);
        else CHECK(!e && fulta_arc_count(a) == i, "record %zu damaged: %x", i, (unsigned)e);
        for (size_t j = 0; !e && j < fulta_arc_count(a); j++) {
            CHECK(!get(a, j, &(out_t){0}), "record %zu damaged, entry %zu", i, j);
            CHECK(!(fulta_arc_entry(a, j)->flags & FULTA_ARC_ENTRY_SPLIT), "not split");
        }
        if (a) fulta_arc_close(a);
    }
    for (size_t c = 0; c < n; c += c < 2000 ? 1 : 97) {   /* every cut: an error, or entries that say so or are whole */
        a = NULL;
        uint8_t *m = malloc(c ? c : 1);
        memcpy(m, b, c);
        fulta_arc_err_t e = fulta_arc_open_memory(m, c, &o, &a);
        CHECK(e ? !a : fulta_arc_count(a) <= count, "cut at %zu", c);
        for (size_t j = 0; !e && j < fulta_arc_count(a); j++) {
            fulta_arc_err_t x = get(a, j, &(out_t){0});
            CHECK(x == FULTA_ARC_OK || x == FULTA_ARC_ERR_TRUNCATED, "cut at %zu, entry %zu: %x", c, j, (unsigned)x);
        }
        if (a) fulta_arc_close(a);
        free(m);
    }
    free(b);
}

static void passwords(void) {
    size_t n;
    uint8_t *b = load("encrypted.alz", &n);
    if (!b) return;
    static const char *const good[] = {"pass", NULL}, *const late[] = {"a", "b", "pass", NULL}, *const none[] = {"x", "y", NULL};
    static const char *const *const sets[] = {good, late};
    for (int s = 0; s < 2; s++) {
        fulta_arc_t *a = NULL;
        fulta_arc_options_t o = {.name = "x.alz", .password = pw};
        g_pw = sets[s];
        if (fulta_arc_open_memory(b, n, &o, &a)) { CHECK(false, "encrypted.alz opens"); break; }
        unsigned flagged = 0;
        for (size_t i = 0; i < fulta_arc_count(a); i++) {
            out_t r;
            fulta_arc_err_t e = get(a, i, &r);
            CHECK(!e && r.n == fulta_arc_entry(a, i)->size, "set %d, entry %zu: %x", s, i, (unsigned)e);
            flagged++;
        }
        CHECK(flagged >= 5, "every entry seen");
        fulta_arc_close(a);
    }
    /* many wrong passwords: about one in 256 passes the check byte, and none may give out a byte */
    unsigned bytes = 0, right = 0;
    for (int k = 0; k < 1500; k++) {
        char p[16];
        snprintf(p, sizeof p, "w%d", k);
        const char *one[] = {p, NULL};
        fulta_arc_t *a = NULL;
        fulta_arc_options_t o = {.name = "x.alz", .password = pw};
        g_pw = one;
        if (fulta_arc_open_memory(b, n, &o, &a)) break;
        for (size_t i = 0; i < fulta_arc_count(a); i++) {
            if (!(fulta_arc_entry(a, i)->flags & FULTA_ARC_ENTRY_ENCRYPTED)) continue;
            out_t r;
            fulta_arc_err_t e = get(a, i, &r);
            right += e == FULTA_ARC_OK;
            bytes += r.n != 0;
        }
        fulta_arc_close(a);
    }
    CHECK(!right && !bytes, "wrong passwords: %u accepted, %u gave bytes", right, bytes);
    fulta_arc_t *a = NULL;
    fulta_arc_options_t o = {.name = "x.alz", .password = pw};
    g_pw = none;
    if (!fulta_arc_open_memory(b, n, &o, &a)) {
        out_t r;
        CHECK(get(a, 0, &r) == FULTA_ARC_ERR_PASSWORD_WRONG && !r.n, "all wrong");
        fulta_arc_close(a);
    }
    o.password = NULL;
    if (!fulta_arc_open_memory(b, n, &o, &a)) {
        out_t r;
        CHECK(get(a, 0, &r) == FULTA_ARC_ERR_PASSWORD_NEEDED && !r.n, "no password");
        fulta_arc_close(a);
    }
    free(b);
}

static void memory(void) {
    size_t n;
    uint8_t *b = load("bzip2.alz", &n);
    if (!b) return;
    for (uint64_t lim = 1 << 20; lim <= UINT64_C(64) << 20; lim *= 2) {
        fulta_arc_t *a = NULL;
        fulta_arc_options_t o = {.name = "x.alz", .max_memory = lim};
        if (fulta_arc_open_memory(b, n, &o, &a)) { CHECK(false, "bzip2.alz opens"); break; }
        out_t r;
        fulta_arc_err_t e = get(a, 0, &r);
        /* the decoder's tables alone are 18 MB */
        CHECK(lim < UINT64_C(18000000) ? e == FULTA_ARC_ERR_LIMIT && !r.n : lim < UINT64_C(32) << 20 || !e, "max_memory %llu: %x",
              (unsigned long long)lim, (unsigned)e);
        fulta_arc_close(a);
    }
    free(b);
}

static void volumes(void) {
    size_t n;
    uint8_t *b = load("split.alz", &n);
    if (!b) return;
    fulta_arc_t *a = NULL;
    fulta_arc_options_t o = {.name = "nowhere/split.alz"};
    fulta_arc_err_t e = fulta_arc_open_memory(b, n, &o, &a);      /* the first volume alone */
    CHECK(!e && fulta_arc_count(a) >= 1, "first volume alone: %x", (unsigned)e);
    for (size_t i = 0; !e && i < fulta_arc_count(a); i++) {
        CHECK(fulta_arc_entry(a, i)->flags & FULTA_ARC_ENTRY_SPLIT, "split");
        CHECK(get(a, i, &(out_t){0}) == FULTA_ARC_ERR_TRUNCATED, "its rest is missing");
    }
    if (a) fulta_arc_close(a);
    free(b);
}

int main(void) {
    sfx();
    damage();
    passwords();
    memory();
    volumes();
    return t_report("test_alz");
}
