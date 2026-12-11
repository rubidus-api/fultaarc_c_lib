# RAR 2.0 - 7.0: the containers

A summary of how the archives FultaArc's `src/rar/container/` reads are laid out. It was written from FultaArc's own specification, which the
`rar-spec` room wrote from the sources at the end of this page; the specification itself, with the source of each line, is in the private
record. RAR 1.4 and 1.5 are in [`15/format.md`](15/format.md). Numbers are little-endian; u16 is two bytes, and so on.

## 1. Signature

`52 61 72 21 1A 07 00` starts a RAR 4 archive (RAR 1.5 to 4.x), `52 61 72 21 1A 07 01 00` a RAR 5 one. FultaArc looks for it in the first MiB, so
that a self-extracting program in front does not matter.

## 2. RAR 4

A block is a header, then its data. Every header begins: u16 CRC (the low half of the CRC-32 of the rest of the header), u8 type, u16 flags, u16 header size.
Flag 0x8000 says that a u32 data size follows at offset 7. Blocks of other types than these are skipped.

| Type | Block | What is read |
|---|---|---|
| 0x73 | archive | flags: 0x0001 volume, 0x0008 solid, 0x0010 new volume names, 0x0080 encrypted headers |
| 0x74 | file | below |
| 0x7A | service (comments, recovery data, ...) | laid out as a file; skipped |
| 0x7B | end | flag 0x0001: another volume follows. It may be missing |

A file header, from offset 7: u32 packed size, u32 size, u8 host system, u32 CRC-32, u32 DOS time, u8 version (20 and 26: RAR 2.0; 29: RAR 2.9 to
4.x), u8 method (0x30 stored, 0x31 to 0x35 compressed), u16 name length, u32 attributes; with flag 0x0100 the high halves of both sizes; the name;
with 0x0400 an 8-byte salt; with 0x1000 finer times. Other flags: 0x0001 and 0x0002 continued from the last and in the next volume, 0x0004
encrypted, 0x0010 solid; bits 5-7 are the dictionary (64 KiB shifted by 0 to 6; 7 means a directory). A size of all ones is unknown.

**Names.** Without flag 0x0200 the name is in a code page the archive does not tell. With it, a name without a zero byte is UTF-8; one with a
zero byte is a plain name, the zero, and a packed UTF-16 name: a byte that stands for the usual high byte, then two-bit codes, four to a
byte, that say whether the next unit is a byte, a byte with that high byte, two bytes, or a run taken from the plain name (as it is, or with a
correction added). `\` separates folders.

**Finer times.** A u16 holds four bits for each of four times (modification first). Bit 3: present; bit 2: add one second; bits 0-1: how many of the
three bytes of a count of 100 ns follow, the missing ones being the low ones.

## 3. RAR 5

Numbers called vint hold seven bits to a byte, the lowest first, bit 7 set when another byte follows. A block is: u32 CRC-32 of what follows up
to the end of the header; vint header size (at most 3 bytes); vint type; vint flags; with flag 1 the size of an extra area at the header's end; with flag 2
the size of the data after it. Flags 8 and 16: continued from the last, in the next volume.

| Type | Block | What is read |
|---|---|---|
| 1 | archive | vint flags: 1 volume, 2 a volume number follows, 4 solid |
| 2 | file | below |
| 3 | service | as a file; skipped |
| 4 | encryption of the headers | version, flags, u8 logarithm of the iteration count, 16-byte salt, with flag 1 a 12-byte check value |
| 5 | end | flag 1: another volume follows |

A file: vint flags (1 directory, 2 a u32 Unix time follows, 4 a CRC-32 follows, 8 size unknown), vint size, vint attributes, the time, the CRC-32, vint compression
information, vint host system, vint name length, the name in UTF-8. The compression information: bits 0-5 version (0: RAR 5, 1: RAR 7), bit 6
solid, bits 7-9 method (0 stored), bits 10-14 the dictionary (128 KiB shifted by it), and in version 1 bits 15-19 that many 32nds
more and bit 20 "compressed as version 0".

The extra area is a list of records (vint size, vint type). Read: 1 encryption (version, flags, iteration logarithm, 16-byte salt, 16-byte initial
vector, with flag 1 a 12-byte check value; flag 2: the checks are keyed), 2 hash (type 0: BLAKE2sp, 32 bytes), 3 times, 5 redirection
(links). Others are skipped.

## 4. Volumes

Names: `name.part1.rar`, `name.part2.rar`, ... with a number of constant width; or, in RAR 4 without flag 0x0010, `name.rar`, `name.r00` to `name.r99`,
`name.s00`, ... A file cut at a volume's end has a header in each; its packed data, joined, is one stream and one cipher chain. The check in every part
but the last is of that part's packed bytes; in the last it is of the whole file.

## 5. Checks

CRC-32 (ISO 3309) of the unpacked data, in RAR 5 also or instead BLAKE2sp, which is BLAKE2s in a tree of eight leaves that take 64-byte
pieces in turn. Where an encryption record says the checks are keyed, the CRC-32 (as four bytes) or the hash goes through HMAC-SHA-256 with a
key of its own; of a CRC's 32-byte result the eight 4-byte words are combined by XOR.

## 6. Encryption

**RAR 3 and 4.** AES-128 in CBC mode. Password in UTF-16LE (at most 128 characters), then the salt, then a 3-byte counter, hashed 2^18 times into
one SHA-1; every 2^14 rounds byte 19 of the digest so far gives one byte of the initial vector; the first 16 bytes of the last digest,
each four reversed, are the key. An entry without a salt is of an older scheme (RAR 2.0 / 2.6), which is not read. Nothing tells a wrong password but the data's check. Encrypted headers: an 8-byte salt and the header, padded to 16 bytes, each.

**RAR 5.** AES-256 in CBC mode. PBKDF2 with HMAC-SHA-256, the password in UTF-8, 2^n iterations: after 2^n the value is the key, after 16
more the key of the keyed checks, after 16 more the password check, folded to 8 bytes by XOR. The stored 12 bytes are those 8 and the first 4 of their SHA-256. Encrypted
headers: a 16-byte initial vector and the header, padded to 16 bytes, each.

## Where this comes from

The room read, and wrote its specification from: **libarchive 3.7.7**'s two RAR readers (BSD-2-Clause, the libarchive authors,
<https://github.com/libarchive/libarchive>), **nwaples/rardecode** at `fa6448a` (BSD-2-Clause, Nicholas Waples, <https://github.com/nwaples/rardecode>),
**RARLAB's technote** on RAR 5.0, the **LZMA SDK**'s PPMd (public domain), and public standards. Their exact files and hashes: [`provenance.md`](provenance.md) §6.
Their notices: [`LICENSES.md`](LICENSES.md). No text or code of theirs is copied here. This page's facts follow theirs; its words are FultaArc's.
