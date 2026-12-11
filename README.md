[한국어](README.ko.md) | **English** — **FultaArc v0.2.1** — [Pages](https://rubidus-api.github.io/fultaarc_c_lib/) — [PDF(en)](https://github.com/rubidus-api/fultaarc_c_lib/releases/download/v0.2.1/FultaArc-manual-v0.2.1-en.pdf) · [PDF(ko)](https://github.com/rubidus-api/fultaarc_c_lib/releases/download/v0.2.1/FultaArc-manual-v0.2.1-ko.pdf) · [HTML(en)](https://github.com/rubidus-api/fultaarc_c_lib/releases/download/v0.2.1/FultaArc-manual-v0.2.1-en-html.zip) · [HTML(ko)](https://github.com/rubidus-api/fultaarc_c_lib/releases/download/v0.2.1/FultaArc-manual-v0.2.1-ko-html.zip)

# FultaArc

A C23 library, under the MIT license, that reads 18 archive and stream formats and writes and edits ZIP and 7z.

## Why

A program that opens the archives people send each other meets RAR, ALZ, EGG, LHA and old CAB files as well as ZIP. For some of these
there was no specification and library under a permissive license to build on. FultaArc reads them with decoders of its own, and
[publishes how each was made](docs/provenance/README.md): what was read, what was observed, and what was kept out.

## Get it

```sh
git clone https://github.com/rubidus-api/fultaarc_c_lib && cd fultaarc_c_lib
make SAN="" OPT="-O2 -DNDEBUG"        # build/host/libfultaarc.a; GCC or Clang with C23, GNU make
cc -std=c23 -O2 -Iinclude app.c build/host/libfultaarc.a -lm -lpthread -o app
```

The only header is `fulta/arc.h`. There are no dependencies to install: the libraries it uses are in `vendor/`. `make` alone builds with
AddressSanitizer and UndefinedBehaviorSanitizer, and a program that links that library needs the same flags.

## Use it

```c
#include "fulta/arc.h"
#include <stdio.h>

int main(int argc, char **argv) {
    fulta_arc_t *arc = NULL;
    fulta_arc_err_t e = argc > 1 ? fulta_arc_open_file(argv[1], NULL, &arc) : FULTA_ARC_ERR_INVALID_ARG;
    if (e) { fprintf(stderr, "%s\n", fulta_arc_strerror(e)); return 1; }
    for (size_t i = 0; i < fulta_arc_count(arc); i++) {
        const fulta_arc_entry_t *en = fulta_arc_entry(arc, i);
        fulta_arc_damage_t d;
        e = fulta_arc_test(arc, i, &d);
        printf("%-4s %-16s %7llu  %-10s %s\n", fulta_arc_format_name(fulta_arc_format(arc)), en->name,
               (unsigned long long)en->size, en->method, fulta_arc_strerror(e));
    }
    fulta_arc_close(arc);
    return 0;
}
```

Its output on a file made by the project's tests:

```
ALZ  01.jpg              3000  Deflate    ok
ALZ  02.jpg             20000  Deflate    ok
ALZ  03.jpg               700  Deflate    ok
ALZ  tiny.txt               4  Deflate    ok
ALZ  ComicInfo.xml         41  Deflate    ok
```

The [manual](https://rubidus-api.github.io/fultaarc_c_lib/en/index.html) has complete programs for extracting, passwords, split sets,
streams, writing and editing.

## What it reads and writes

| Format | Reads | Writes |
|---|---|---|
| ZIP | Store, Deflate, Deflate64, BZip2, LZMA, xz, PPMd, Zstandard, Shrink, Reduce, Implode; ZipCrypto, WinZip AES, PKWARE AES; Zip64, split | Store, Deflate, BZip2, LZMA, PPMd, Zstandard; WinZip AES; split; editing |
| 7z | every coder and filter of 7-Zip 25.01, Zstandard, BCJ2, AES, encrypted names, solid, split | Copy, LZMA, LZMA2, Deflate, BZip2, PPMd, filters, AES, encrypted names, split; editing |
| RAR 1.4 - 7.0 | all generations, solid, volumes, self-extracting; encryption of 1.4, 1.5, 3, 4 and 5 and later (not 2.0 / 2.6) | no |
| ALZ, EGG | Deflate, BZip2, LZMA, AZO; ZipCrypto, AES, LEA; volumes, self-extracting | no |
| LHA/LZH, CAB | `-lh0-` to `-lh7-`, LArc, PMarc; MSZIP, LZX, Quantum, sets | no |
| tar, cpio, ar, ISO 9660, UDF | pax, GNU, v7; Joliet, Rock Ridge, zisofs | no |
| gzip, bzip2, xz, zstd, lzip, compress | alone and around tar | no |

- **From a pipe or a download:** `fulta_arc_stream_*` reads tar and compressed tar front to back, in memory that does not grow with the
  archive.
- **On several threads**, when `options.threads` asks: xz blocks, lzip members, zstd frames, bzip2 streams and blocks, BGZF, and LZMA2 in
  7z between dictionary resets. The output and the errors are the same as on one thread.
- **Damaged files:** a call can refuse or recover a damaged entry, and reports how much of it was checked.
- **Hostile files:** names cannot lead out of a folder, `max_dictionary` and `max_memory` bound what an archive can make the library
  allocate, and all memory comes from an allocator the caller may give.

## What it does not do

- It does not write RAR, ALZ, EGG, LHA or CAB, and does not edit encrypted archives.
- It does not run RAR 3 programs other than the standard filters, and does not read UDF with metadata or sparable partitions.
- gzip of one member, and 7z of one LZMA stream, decode on one thread.

## Status

0.2.1. Each release is tested on Linux x86-64 with GCC 14 under AddressSanitizer and UndefinedBehaviorSanitizer, with ThreadSanitizer and
libFuzzer under clang, and the Windows x64 build is run on Windows 11. It has not been tested on big-endian machines, 32-bit systems,
ARM or macOS. Before 1.0, the API may change between minor versions; the changelog says how.

## Documents

- The manual: [web](https://rubidus-api.github.io/fultaarc_c_lib/en/index.html), and a PDF with each release.
- [Offline Format Specs & ISO C99 Decoders](https://rubidus-api.github.io/fultaarc_c_lib/en/spec/index.html): single-file HTML specifications, SVG/Canvas diagrams, SHA-256 provenance anchors, and C99 reference decoders (dual-licensed `MIT OR BSD-2-Clause`, compatible with `libarchive`).
- [Provenance](docs/provenance/README.md): how each decoder was made. [Third-party notices](THIRD_PARTY_NOTICES.md).
- [Changelog](CHANGELOG.md). [How RAR 1.5's encryption was worked out](docs/provenance/rar/15/enc/README.md), with the
  [reproducible evidence](https://github.com/rubidus-api/fultaarc_c_lib/releases/tag/v0.1.4) attached to v0.1.4.

## Building and testing

| Command | What it does |
|---|---|
| `make` | `build/host/libfultaarc.a`, with sanitizers |
| `make test` | the tests; those that need private test archives skip themselves |
| `make deep` | ThreadSanitizer and a short libFuzzer run (clang) |
| `make win64` | a Windows x64 library with mingw-w64 |
| `make bench` | an optimised library and a timing tool |

## License

[MIT](LICENSE). The vendored libraries keep their own permissive licenses: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
