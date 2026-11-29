# RAR 2.0 – 7.0 — provenance

This page records where FultaArc's RAR 2.0–7.0 decoder came from, which sources were used and under what licenses,
which sources were kept out, and how to verify the evidence record. For RAR 1.4 and 1.5 (including RAR 1.5 encryption),
see [`15/provenance.md`](15/provenance.md) and [`15/enc/provenance.md`](15/enc/provenance.md).

This is an engineering record, not legal advice. Where a step depended on a licence judgement, the record identifies who
made it; it does not state a legal conclusion.

---

## 1. Statement

FultaArc's RAR 2.0–7.0 support is **MIT-licensed C23 code** written by FultaArc contributors via a two-team
specification-based clean room.

- **Specification (`rar-spec`):** written from permissively licensed readers (`libarchive` BSD-2-Clause,
  `nwaples/rardecode` BSD-2-Clause), RARLAB's published RAR 5.0 technical note, public-domain LZMA SDK PPMd sources, and
  public cryptography standards.
- **Decoder (`rar-decoder`):** written strictly from that specification and public standards in an isolated repository
  that never contained UnRAR, `libarchive`, `rardecode`, 7-Zip, or any other RAR reader.
- **What FultaArc does not contain:** zero UnRAR source code, zero UnRAR license restrictions ("no re-creating the RAR
  compression algorithm" restriction does not apply — FultaArc only decompresses, and does not incorporate UnRAR),
  zero copyleft code, and zero 7-Zip RAR code.

---

## 2. What FultaArc contains

| Path | Role | Origin | License |
|---|---|---|---|
| `src/rar/rar.c`, `src/rar/rar.h`, `src/rar/container/*` | RAR 4 & RAR 5 container reader, volumes, timestamps, filters | `rar-decoder` clean room -> FultaArc `proven_allocator_t` port | MIT |
| `src/rar/rar_glue.c`, `src/rar/rar_codec.h`, `src/rar/rarcodec.h`, `src/rar/compat.h` | FultaArc format glue, solid-group error caching, bounds enforcement | FultaArc contributors | MIT |
| `src/rar/codec/codec.c`, `unpack.c`, `rc_internal.h`, `rc_unpack.h`; `src/rar/20/unpack.c`, `29/unpack.c`, `50/unpack.c` | RAR 2.0, 2.9/3.x, and 5.0–7.0 decompressors | `rar-decoder` clean room (written from `rar-spec` doc alone) | MIT |
| `src/rar/codec/filters.c` | Standard RAR 3 & RAR 5 byte filters (no arbitrary VM execution) | `rar-decoder` clean room | MIT |
| `src/rar/codec/crypto.c`, `src/rar/29/enc/kdf.c`, `src/rar/50/enc/kdf.c` | CRC-32, AES-128/256, SHA-1, HMAC-SHA-256, PBKDF2, RAR 3 KDF, BLAKE2s/BLAKE2sp | `rar-decoder` clean room (from FIPS/RFC/BLAKE2 + spec) | MIT |
| `vendor/lzma/Ppmd7.c`, `Ppmd7aDec.c` | PPMd var.H entropy model used by RAR 3 | LZMA SDK 26.05 (Igor Pavlov / Dmitry Shkarin) | Public Domain |

---

## 3. Permitted sources and terms

| Source | Role | Terms & Compatibility |
|---|---|---|
| **libarchive 3.7.7** RAR / RAR5 modules | Consulted by `rar-spec` only | **BSD-2-Clause**: allows commercial and MIT re-implementation/derivatives; test archives also BSD-2 |
| **nwaples/rardecode** | Consulted by `rar-spec` only | **BSD-2-Clause**: permissive license |
| **RARLAB RAR 5.0 Archive Format Technote** | Consulted by `rar-spec` for RAR 5 container format | Published technical format specification |
| **LZMA SDK `Ppmd7*`** (`vendor/lzma/`) | Compiled into FultaArc for RAR 3 PPMd var.H | **Public Domain** |
| **FIPS 197, FIPS 180-4, RFC 2104/4231/7693/8018, ISO 3309** | Used directly by `rar-decoder` | Public standards |
| RAR 2.50, WinRAR 2.90, RAR 3.93/6.24/7.12, UnRAR 7.3.1 | Run as **black-box fixtures/oracles only** (never read by `rar-spec` or `rar-decoder`) | Not distributed; outputs kept as private test fixtures |

---

## 4. Sources excluded from both clean-room stages

| Excluded material | Handling |
|---|---|
| UnRAR source code (any version) | Excluded from `rar-spec`, `rar-decoder`, and FultaArc; zero UnRAR code exists in FultaArc |
| 7-Zip RAR decoder | Excluded (LGPL + UnRAR-derived terms) |
| SharpCompress, junrar, unarr, The Unarchiver | Excluded from `rar-decoder` (never opened) |
| `libarchive` & `nwaples/rardecode` source code | Excluded from `rar-decoder` (read only by `rar-spec`) |
| Arbitrary custom RAR 3 VM bytecode programs | Intentionally unimplemented (`FULTA_ARC_ERR_UNSUPPORTED`) |

---

## 5. Verifiable evidence anchors (private archive)

The immutable git bundles of both clean-room stages are preserved in FultaArc's private evidence store and anchored by
these SHA-256 digests:

```text
47e2048be855e1228114253dd03921a18c54256c119515653b79c22e3e8c7602  rar-spec.bundle
3cfb86706c3cb69c450e5c32211d36c55c1cd933e5dcfd698e970c785af0ec0e  rar-spec-8cf3ffa.bundle
41806eba9e94125fa08910cec025842a74fe4e91b494af2abc3f280c8d3e0225  rar-decoder.bundle
```

FultaArc's public tree includes zero proprietary binaries or restricted test archives; all C tests pass cleanly with
missing private fixtures skipped gracefully, and pass full oracle/sanitization/fuzz verification when pointed at the
private fixture corpus.

`rar-decoder.bundle` holds the decoder room's **second round** only (baseline `470d686`, last commit `4de5afe`). The six commits of the
first round that [`derivation.md`](derivation.md) §2 names are in no bundle of their own: the private record has that round's applied
patches and its transcript.

---

## 6. What the specification was written from, exactly

| Source | Version | SHA-256 |
|---|---|---|
| libarchive `archive_read_support_format_rar.c` | tag `v3.7.7`, commit `b439d586f53911c84be5e380445a8a259e19114c` | `7fdb9c439c565d3584142b80d61a2911a7bcfc9452415fc1fbb8a443bae54b84` |
| libarchive `archive_read_support_format_rar5.c` | the same | `4cf3841573171a1faf5532d8faefaedd40ca1166a98ecc04152e0992d6ec557c` |
| nwaples/rardecode, 22 `.go` files | commit `fa6448afdc55be446d445361096def1df98a838c` | listed in the private record |
| RARLAB's technote | fetched 2026-10-01 | `e18581d50673c34e83d14436ba4d14caf15a9e85d74a12024771f71753560f06` |

FIPS 197, FIPS 180-4, RFC 2104, RFC 8018, RFC 7693 and ISO 3309 were cited in the specification from general knowledge, not read in that
session; the BLAKE2sp text was checked against the reference vectors.

## 7. Disclosed incidents and limits

- **A clone of 7-Zip, deleted after 12 seconds (2026-10-01, `rar-spec`).** To get the LZMA SDK's PPMd files, the session cloned 7-Zip's
  whole repository, which also holds RAR code the brief forbids. Between the clone and its deletion the only commands that touched it
  listed four PPMd file names, copied those files and read the version. The session disclosed it and the owner accepted it. No file of
  its RAR code was opened, by the session's transcript.
- **A stray file (`rar-decoder`).** A support-ticket text unrelated to RAR was in the room's root by mistake and was read while listing it.
- **Files outside the list (`rar-decoder`).** The room opened some of the project's own files for integration (a Makefile, the 7z reader's
  first lines, test conventions), none with RAR decoding code; its record lists them.
- **Terms of the RAR programs.** RAR and WinRAR were run to make and test archives. Their license texts are not quoted in this record.
- **A language model wrote the specification and the decoder.** What it learned in training cannot be inspected, so the logs show what was
  opened in the sessions and nothing more.

## 8. What FultaArc changed since the port (2026-10-03)

| Date | Change | Kind |
|---|---|---|
| 2026-10-22 | string views of `proven_c_lib` (D-028); RAR 1.5 refused here, read by `rar/15` (D-029) | refactoring |
| 2026-10-23 | an announced authenticity block with an unknown header CRC is skipped | **format rule**: not in the specification; from RAR 2.00's and 2.50's own installers, which carry such a block |
| 2026-11-03 | allocation (D-038) | refactoring |
| 2026-11-10, 2026-11-24 | security reviews: bounds, limits, wiping (D-041) | bounds |
| 2026-11-12 | entry times of RAR 2-5 (D-044) | **format rule**: the specification's §2.5 and §3.6 (EXT_TIME, file times) |
| 2026-11-29 | files moved and split (D-069, D-070), license lines | refactoring |

These were made by FultaArc's own sessions, which do not read UnRAR or other RAR readers by the project's rules. No separate statement
to that effect was recorded for each change at the time, and none is made here afterwards. The words in brackets name decisions in the
private record.
