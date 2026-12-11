# Provenance of FultaArc's decoders

Some of FultaArc's decoders read formats for which no single permissive specification and reference library existed, or for
which FultaArc chose not to reuse third-party implementations directly. Those decoders were developed in **clean rooms**
— isolated repositories governed by a written brief specifying what may and may not be read, a step-by-step log tying
every rule to a cited source or observation, and periodic audits for ungrounded rules or forbidden material.

This directory publishes standalone engineering documentation for every clean-room decoder shipped in FultaArc:

- [`format.md`]` / `algorithm.md`: how the container layout or compression/encryption algorithm works.
- `derivation.md`: how each rule was established — cited permissive sources or logged black-box experiments, refuted
  hypotheses, and oracle cross-checks.
- `provenance.md`: exact files in FultaArc, permitted sources and terms, excluded sources, mechanical checks, and
  SHA-256 anchors in FultaArc's private evidence store.

> **Engineering record, not legal advice.** These documents record facts, dates, sources, and owner decisions at the time
> the work was performed. Where a step depended on a licence judgment, the record identifies who made it; it does not
> constitute a legal opinion.

## Where things are

A path is `<format>[/<generation>][/<part>]`, the same under `src/` and here: `rar/15/enc` is the encryption of RAR 1.5,
`egg/azo` the AZO method of EGG. RAR's generations are the numbers its own format uses for its unpackers (15, 20, 29, 50);
its 2.0 - 7.0 decoders come from one room and share one record in `rar/`. A room's own name, such as
`fultaarc-cleanroom-rar15-enc3`, names the project that did the work, not a place here. A folder holds only the pages that
exist for it; its `README.md` lists them.

## Clean-room decoders in FultaArc

| Format | Decoder in `src/` | Documentation | Method & Scope |
|---|---|---|---|
| **RAR 2.0 – 7.0** | `src/rar/` (excl. `15/`) | [`rar/`](rar/README.md) | **Two-team specification-based clean room**: specification written from BSD-2 readers (`libarchive` 3.7.7, `nwaples/rardecode`), RARLAB's published RAR 5.0 technote, and public-domain LZMA SDK PPMd; decoder implemented from specification alone (zero UnRAR code) |
| **RAR 1.4 / 1.5** | `src/rar/15/` | [`rar/15/`](rar/15/README.md) | **Black box from zero**: observed output of RAR 1.55 and RAR 1.40.2 beta for DOS run under DOSBox; byte-identical pinned sources (`rar-15-pin.sh`) |
| **RAR 1.5 Encryption** | `src/rar/15/enc/` | [`rar/15/enc/`](rar/15/enc/README.md) | **Black box + symbolic SMT**: RAR 1.5 XOR stream cipher derived from RAR 1.55 ciphertexts; byte-identical pinned cipher, EN/KO reports & offline HTML guides |
| **ALZ** | `src/alz/` | [`alz/`](alz/README.md) | **Black box from zero**: container and `DLZ\x01` bzip2 framing from ALZip 4.9–12.37 output alone in `fultaarc-cleanroom-alzegg`; the reader was written from that record in a session of its own ([`provenance.md`](alz/provenance.md) §1) |
| **EGG** | `src/egg/` | [`egg/`](egg/README.md) | **Two independent firewalled black-box clean rooms**: `egg-container` and `egg-verify` from ALZip 8.6–12.37 outputs, verified and extended in `fultaarc-cleanroom-alzegg` |
| **AZO (EGG method 3)** | `src/egg/azo/` | [`egg/azo/`](egg/azo/README.md) | **Three-round black-box clean room (decode-only)**: respects ESTsoft patent KR101049699B1; derived from ALZip `.com`/`.sys` output with disclosed public wiki + public-domain LZMA spec hypotheses |
| **LHA / LZH** | `src/lha/lhadec/` | [`lha/`](lha/README.md) | **Specification-based + black box**: public-domain `ar002` + black-box runs of `lhasa` (ISC), `UNLHA32.DLL`, and `PMarc` |
| **CAB Quantum** | `src/cab/quantum.c` | [`cab/quantum/`](cab/quantum/README.md) | **Black box from zero**: observed Microsoft `cabinet.dll`/`extrac32.exe` and `DIAMOND.EXE`, cross-checked against Windows 95 retail cabinets |

Formats outside this table are written from published standards or use vendored libraries: [`standards.md`](standards.md).
[`MANIFEST.txt`](MANIFEST.txt) lists every source file with its origin and SHA-256; `tests/tools/provenance-check.sh` compares them in
`make test`.

## How strong the evidence is

The records are not equally strong. These grades describe the engineering evidence, not a legal position.

| Grade | Meaning | Here |
|---|---|---|
| 0 | published standard, or a permissively licensed library | everything in [`standards.md`](standards.md) |
| 1 | two teams: one read permissively licensed sources and wrote a specification, the other implemented from it alone | RAR 2.0-7.0; LHA `-lh0-`, `-lh1-`, `-lh4-` to `-lh7-`, `-lhx-`, `-lz4-`, `-lz5-`, `-lzs-`, `-pm1-` |
| 2 | black box from zero, with a complete log | RAR 1.4/1.5, EGG, ALZ, CAB Quantum |
| 3 | black box with disclosed starting hypotheses or a gap in the log | AZO, RAR 1.5 encryption |
| + | the instrument's terms deserve a reader's own look: personal or non-commercial use, or no reverse engineering | LHA `-lh2-`, `-lh3-`, `-pm2-` (UNLHA32, PMarc), CAB Quantum (Diamond, Windows), RAR and ALZip (terms not quoted) |

**Language models took part in every room and in FultaArc's own sessions.** The logs show what was opened and run there. They cannot
show what a model met in training.

## Methodologies & rules followed across rooms

FultaArc distinguishes two clean-room structures, and states explicitly which one applies to each decoder:

1. **Specification-based two-team clean room** (`rar/`, `lha/`): Team A reads only verified permissive source code or
   published vendor technical notes and writes a standalone prose specification; Team B sees neither the restricted codebases
   nor Team A's upstream sources, and writes FultaArc's MIT decoder from the specification plus published standards
   (FIPS/RFC/public-domain algorithms) alone.
2. **Black-box behavioral clean room** (`rar/15/`, `rar/15/enc/`, `alz/`, `egg/`, `egg/azo/`, `cab/quantum/`): analysts observe
   only compressed archives, decompressed bytes, and exit status from existing tools executed as black boxes — never
   reading third-party format source code, and never disassembling, dumping, tracing, or inspecting binaries.

Every room operated under six standing rules:

1. **Trace or quarantine.** A rule is adopted only when it cites a logged observation, a verified permissive source,
   or named public mathematics. Unsupported guesses are quarantined.
2. **Hypothesis before probe.** Every black-box hypothesis and falsification condition is logged before running the
   experiment; measurements are quoted directly from saved logs.
3. **Memory is quarantined.** Recalled facts may suggest what to test, never dictate a specification rule; recalled
   hypotheses are logged and must be confirmed or refuted by data (for example, `rar/15/` step L0012 and `rar/15/enc/`).
4. **Periodic audits.** Rooms are audited for unlogged leaps, coincidence treated as proof, and boundary violations;
   false starts and errors are corrected in place and disclosed in the record.
5. **Finite is tested, never proven.** Passing all collected corpora is reported as tested scope, with unobserved cases
   marked and refused safely rather than guessed.
6. **No legal conclusions from engineering records.** Licenses and terms are checked from authoritative upstream files
   and quoted verbatim; whether a workflow is lawful rests with the project owner and legal counsel, not the log.

## Dual License for Decompression Analyses & Reference Algorithms

Strictly for the clean-room **decompression format analyses, algorithm specifications (`rar/`, `rar/15/`, `rar/15/enc/`, `alz/`, `egg/`, `egg/azo/`, `lha/`, `cab/quantum/`), diagrams, and published standalone ISO C99 reference decoders**, you may use, copy, modify, and redistribute them under **either** the project's **MIT License** (`LICENSE`) **or** the **2-Clause BSD License (`BSD-2-Clause`)** matching `libarchive`'s `COPYING` below (`SPDX-License-Identifier: MIT OR BSD-2-Clause`), so that `libarchive` and other BSD-licensed projects can adopt the findings and reference implementations directly. FultaArc's main library sources (`include/`, `src/`) remain under `LICENSE` (MIT License).

```text
Copyright (c) 2026 FultaArc contributors
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer
   in this position and unchanged.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR(S) ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR(S) BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
