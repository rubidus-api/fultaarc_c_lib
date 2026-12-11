# AZO — provenance

This page records the origin, patent-respecting scope, permitted hypotheses, excluded materials, and verifiable evidence
anchors for FultaArc's AZO (`EGG method 3`) decoder.

This is an engineering record, not legal advice. Where a step depended on a licence or patent judgement, the record
identifies who made it; it does not state a legal conclusion.

---

## 1. Statement & patent-respecting decode-only scope

FultaArc's AZO support (`src/egg/azo/azo.c`) is **MIT-licensed C23 code** developed by FultaArc contributors from three
rounds of clean-room black-box analysis (`azo-blackbox`, 22 commits) and extended/corrected on binary corpora in
`fultaarc-cleanroom-alzegg`.

- **Decode-only by policy:** ESTsoft holds Korean patent **KR101049699B1** (covering AZO compression; term running to
  **2029-07-17**). Consistent with FultaArc's policy (`src/egg/azo/azo.c` decodes only; FultaArc writes only ZIP and 7z), **no
  AZO compressor/encoder was written, prototyped, or described**.

- **The patent's claims**, read from the registered gazette (announced 2011-07-15) on 2026-11-30. The title is "데이터의 압축방법" (method of
  compressing data). Claim 1 is deleted. Claim 2, the only independent one, begins "컴퓨터 데이터를 압축하는 방법으로서" (as a method of
  compressing computer data) and lists four steps: extracting repeated strings from the original data, encoding them into the compressed
  data, encoding the rest by LZ77 into it, and computing and storing probabilities in it. Claims 3 and 4 depend on it. No claim is to
  decompressing, to an apparatus, to a medium or to a program. This page draws no legal conclusion; the patent's present status and
  patents in other countries were not examined.

---

## 2. Honest disclosure of hypotheses

Rather than overclaiming pure zero-prior derivation, FultaArc's clean-room audit explicitly notes the two permitted public inputs allowed as **hypotheses to be tested against
ALZip outputs** by the `azo-blackbox` brief:

1. **Public encyclopedia summary (`namu.wiki/w/AZO`):** Read in Round 1 solely for high-level orientation (identifying
   `.com`/`.sys` file types triggering AZO and stating that AZO uses LZ77 with a binary range coder similar to LZMA).
2. **Public-domain LZMA SDK specification (`lzma-specification.txt`):** Consulted as structural background (FultaArc
   already vendors LZMA SDK 26.05 in public domain) while every exact AZO framing byte, slot formula, dual-tree rule,
    MTFT list size, and normalization branch was derived from and proved against ALZip's own bitstreams and decoder-oracle
   code-value bisections.

No proprietary or third-party AZO code was consulted.

---

## 3. What FultaArc contains

| Path | Role | Origin | License |
|---|---|---|---|
| `src/egg/azo/azo.c` | AZO chunk framing, `31 <flag>` / x86 call/jump transform, 32-bit binary arithmetic coder, dual-tree & MTF decoder | Derived from `azo-blackbox` + `fultaarc-cleanroom-alzegg` specs | MIT |

---

## 4. Sources excluded

| Excluded source | Handling |
|---|---|
| ESTsoft `UnEGG` source code & `EGG_Specification.pdf` | Never downloaded, read, or referenced |
| `EggDotNet` (including its AZO implementation), ClamAV EGG/AZO code | Never read or referenced |
| Disassembly, `strings`, debugging, or binary inspection of ALZip | Strictly prohibited and never performed |
| AZO compression / encoding | Intentionally omitted (decode-only) |

---

## 5. Verifiable evidence anchors (private archive)

```text
5e45fb9df33cfb2dab19b8e134189e37ca5c814614a90473267d7b2aa06c4d99  azo-blackbox.bundle
c0132a60239d58814fc7420046382af5ba39085e67a947ae72839059775f8fce  azo-decoder.bundle
f432402877a9ecbbe99291c70573735bdaa051c4a38e950e37da4d328d9fe952  alzegg.bundle
```

---

## 6. Limits, and what FultaArc changed

- **A language model** worked in the rooms and wrote `azo.c`. What it learned in training cannot be inspected.
- **Terms of ALZip.** ALZip was run unmodified to write archives. Its license text is not quoted in this record.
- `azo.c` was written by FultaArc on 2026-10-03 from the room's decoding model. Changed since: 2026-10-08 two corrections (**format rules**,
  from `fultaarc-cleanroom-alzegg`, steps S0085-S0090); 2026-10-09 a stream cut before its end record is refused; 2026-11-13 a faster coder
  with the same results (D-047); allocation, limits and bounds (2026-11-03, 11-10, 11-24).
