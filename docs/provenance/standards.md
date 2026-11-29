# Formats written from published standards

The formats here need no clean room: each has a public description that may be implemented. FultaArc's readers and writers were
written from the sources named, or use a vendored library under a permissive license. Comments in the sources that name a document
such as `zip.md` or `crypto.md` mean FultaArc's own notes on these sources, which are in its private record.

This is an engineering record, not legal advice.

| Format or part | Code | Written from | Checked against |
|---|---|---|---|
| ZIP, with Shrink, Reduce, Implode, Deflate64 | `src/zip/`, `src/codec/inflate.c`, `src/codec/legacy.c` | PKWARE's APPNOTE, Info-ZIP's extra-field notes, WinZip's AES notes, RFC 1951; open points of the old methods from what PKZIP 0.90-2.04g wrote | Info-ZIP, 7-Zip, PKZIP's archives, libarchive's test archives |
| 7z, with its coders and filters | `src/7z/`, `src/codec/codecs.c` | the LZMA SDK's `DOC/7zFormat.txt` and `7zArcIn.c` (public domain); coders from the vendored SDK, bzip2, zstd | 7-Zip |
| Writing and editing ZIP and 7z | `src/write/` | the same documents; encoders from miniz, bzip2, the LZMA SDK and zstd | `7z t`, Python's `zipfile` |
| CAB (Store, MSZIP, LZX) | `src/cab/cab.c`, `src/codec/lzx.c` | Microsoft's [MS-CAB] and [MS-PATCH] rev 14.1 (Open Specifications, whose notice permits copies to develop implementations), RFC 1951 | 7-Zip. Quantum: [`cab/quantum/`](cab/quantum/README.md) |
| tar | `src/tar/` | POSIX.1 pax and ustar; GNU extensions as the BSD-licensed FreeBSD `tar(5)` describes them | GNU tar (run only) |
| cpio, ar | `src/cpio/`, `src/ar/` | POSIX; FreeBSD `cpio(5)`, `ar(5)` | 7-Zip, GNU `ar` (run only) |
| ISO 9660, Joliet, Rock Ridge, zisofs | `src/iso/` | ECMA-119, Microsoft's Joliet specification, IEEE P1281/P1282 | 7-Zip |
| UDF | `src/udf/` | ECMA-167, OSTA UDF | 7-Zip |
| gzip | `src/filter/gzip.c` | RFC 1952, RFC 1951 | zlib |
| bzip2 | `src/filter/bzip2.c` | bzip2's documentation and its 1.0.8 source (bzip2 license); decoder vendored | Python's `bz2` |
| xz | `src/codec/xz.c`, `src/filter/xz.c` | "The .xz File Format" 1.2.1 (public domain); decoder from the LZMA SDK | Python's `lzma`, 7-Zip |
| zstd | `src/filter/zstd.c` | RFC 8878; decoder and encoder vendored | zstd |
| lzip | `src/filter/lzip.c` | the published lzip format description; LZMA from the SDK | Python's `lzma` for the payload, the CRC-32 |
| compress (.Z) | `src/codec/compress.c`, `src/filter/compress.c` | the public description of LZW `compress` | `gzip -d` (run only) |
| Encryption and hashes | `src/crypto/`, `src/rar/codec/crypto.c` | FIPS 197, FIPS 180-4, RFC 2104, RFC 8018, RFC 7693, APPNOTE, WinZip's AES notes, KISA's LEA specification | the published vectors (`tests/test_crypto.c`) |
| Code pages | `src/text/cp_tables.c` | unicode.org's mapping files (Unicode License v3), by `tools/gen_codepages.py` | - |

## Parallel decoding

Splitting a stream among threads is FultaArc's own code over the same format descriptions: the blocks of an xz file by its index, the
members of lzip by their trailers, zstd's frames by their headers, BGZF's members by the size field the SAM specification puts in
them, bzip2's streams and blocks by a scan for their marks, LZMA2 in 7z at the dictionary resets of its chunk headers (the SDK). The
names `pbzip2`, `plzip`, `pzstd` in comments say whose output has several parts; the record does not name their sources, or
`lbzip2`'s, among what was used.

## Not settled here

Whether a patent covers decoding a format is not decided by this record. AZO: see [`egg/azo/provenance.md`](egg/azo/provenance.md).
