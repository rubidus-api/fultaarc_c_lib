# RAR 1.5 encryption

FultaArc decodes password-protected RAR 1.5 entries (`HEAD_FLAGS & 0x0004`) using the standalone MIT stream cipher
[`src/rar/15/enc/rar15_cipher.c`](../../../../../src/rar/15/enc/rar15_cipher.c), derived in the separate clean room
`fultaarc-cleanroom-rar15-enc3` (final commit `2c3c4a4`, byte-identical to `02-mit-library/src/rar15_cipher.c`,
SHA-256 `1fd0002b6d00443552837502962deb18c9119f090b1cd1a279f53372cf36e5cf`).

| FultaArc | What | Checked by |
|---|---|---|
| `src/rar/15/enc/rar15_cipher.c` | the room's file, byte-identical | `src/rar/15-enc.sha256`, `tests/tools/rar-15-pin.sh` in `make test` |
| `src/rar/15/enc/rar15.h`, `rar15_cipher.h` | FultaArc's headers for it | - |
| `src/rar/glue15.c` | FultaArc's code that calls it | `tests/test_rar_15.c` |

**A note on wording (FultaArc's).** Where these pages say "small 16-bit word-state machine" or the like (`RECALL-208`), the room's ledger says more exactly: the owner proposed the 8086's four
16-bit general registers (about 64 bits of state) as an architectural hint; on 2026-11-15 it was first decided not to use it, and on 2026-11-16 it was approved as a low-confidence prior that the data may override. The family of four
16-bit words seeded by CRC-32 that cycle 218 searched was refuted; the generator that was found has five 16-bit words. The pages keep the room's text.

**External comparison note (FultaArc, post-clean-room).** According to an external comparison (FultaArc's clean-room sessions never inspected UnRAR source code), FultaArc's RAR 1.5 decryption algorithm is mathematically equivalent to UnRAR's algorithm while differing substantially in internal state representation, state transition equations, and implementation structure. Rather than renaming variables or porting C++ to C99, FultaArc uses a distinct mathematical formulation — a 5-word state machine reconstructed independently in place of UnRAR's 4-word state machine — where an algebraic correspondence between the two state machines accounts for generating the identical keystream: *an independently derived, mathematically equivalent realization of the RAR 1.5 stream cipher.*

## Published Reports, Specifications & Interactive Guides

| Document | Language | What it contains |
|---|---|---|
| [`guide.html`](guide.html) | English | Interactive offline step-by-step derivation guide (Stages 0–IV, `Z_2^4` gauge equivalence, worked `pw="a"` trace, JS simulators) |
| [`guide.ko.html`](guide.ko.html) | 한국어 | 단계별 대화형 유도 가이드 (오프라인 HTML) |
| [`algorithm.md`](algorithm.md) | English | Encrypted archive decryption & decompression (`0x30..0x35`) specification |
| [`algorithm.ko.md`](algorithm.ko.md) | 한국어 | 암호화 아카이브 복호화 및 압축 해제 규격서 (`0x30..0x35`) |
| [`derivation.md`](derivation.md) | English | Formal mathematical research report |
| [`derivation.ko.md`](derivation.ko.md) | 한국어 | 공식 수학적 연구 보고서 |
| [`record/FINAL.md`](record/FINAL.md) | English | Clean-room mission summary (`6/6` Universal Decryption Gate runs, `600/600` passwords, `1,800/1,800` files) |
| [`record/FINAL-REVIEW-324.md`](record/FINAL-REVIEW-324.md) | English | Independent Cycle 324 review and hardened C99 verification record |
| [`provenance.md`](provenance.md) | English | Source boundaries, approved priors, incident disclosures, and synthetic gate fixture provenance |
| [`record/APPENDIX-2026-11-23-c322-c323-session-log.md`](record/APPENDIX-2026-11-23-c322-c323-session-log.md) | English | Redacted historical transparency appendix for the Cycle 322 -> 323 exploration interval |

## The room's file names

The pages keep the room's text; only their file names, the links between them, and clearly marked FultaArc notes are FultaArc's. Inside the pages and the
release bundles they carry the room's names, and other paths there (`tools/...`, `work/...`, `docs/...`) are the room's too:

| Here | In the room and the bundles |
|---|---|
| `guide[.ko].html` | `RAR15-DERIVATION-GUIDE[.ko].html` |
| `algorithm[.ko].md` | `RAR15-DECRYPT-UNPACK-SPEC[.ko].md` (its HTML copies are in the bundles) |
| `derivation[.ko].md` | `RAR15-KEYSTREAM-RESEARCH-REPORT[.ko].md` |
| `provenance.md` | `PROVENANCE.md` |
| `record/` | `FINAL.md`, `FINAL-REVIEW-324.md`, `APPENDIX-2026-11-23-c322-c323-session-log.md` (same names) |

There is no separate `format.md`: the container is in [`../format.md`](../format.md).

## Reproducible Evidence Release Bundles

The full clean-room release & offline evidence bundles (containing these reports, the standalone MIT C99 library, and the reproducible Cycles `001..324` research archive + `verify_bundle.py`) are packaged for GitHub Release distribution:

- `fultaarc-cleanroom-rar15-enc3-release-en.zip` — SHA-256 `a8f5ed1350355852b12b2f9d6c0dcc60ada6743cdc71dcf74101fb8265b4009d`
- `fultaarc-cleanroom-rar15-enc3-release-ko.zip` — SHA-256 `a85cd8e384a814dcb42d1a01a051b86c23837bc5b14e687f9d8e155bac143b2a`

**Public packaging note:** Prior to public distribution, five archived run logs under
`03-reproducible-evidence/work/archive/{323,324}*/runs/` (`323-full-keystream-generator-blind/runs/0046.err` and
`324-c322-to-c323-constructive-bridge/runs/{0003.err,0005.err,0012.err,0014.out}`) had their local workspace path
prefix masked to `<repo>/`, with `SHA256SUMS.txt` updated accordingly (`archive.jsonl` inside the bundle retains the
pre-masking hash values for those five run logs). The unmodified original archives are preserved in FultaArc's private
evidence record.
