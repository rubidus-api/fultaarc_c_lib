# Vendored proven_c_lib

- Upstream: `https://github.com/rubidus-api/proven_c_lib` (MIT; see `LICENSE` and `THIRD_PARTY_NOTICES.md`).
- Snapshot: release `v0.121.0`, taken on 2026-11-27 from the published tag's source archive
  (`https://github.com/rubidus-api/proven_c_lib/archive/refs/tags/v0.121.0.tar.gz`, tag commit `89f76bad100c4582ab81502cda9502363b38fa59`
  on the public repository): `include src/proven platform crypto LICENSE THIRD_PARTY_NOTICES.md`. Those paths are
  byte-identical to `git archive 88b79df3` (the release commit in the upstream working repository, which had not
  fetched the tag). (Was `v0.119.3`, `47b6ec70`, since 2026-11-24; `v0.114.0`, `5236974e`, since 2026-11-12; `v0.113.0`, `bd93f44`, since 2026-11-11; `v0.112.3`, `8bd8d20`, before;
  refreshed per D-005 #1, D-014, D-038, D-043, D-046, D-049, D-052).
- Changes since `v0.119.3` in `proven_base` + `proven_crypto`:
  - `v0.120.0`: `proven_crc32_update` folded by carry-less multiply (PCLMULQDQ, PMULL) where the processor has it,
    chosen at run time behind a self-test, the same output (new `platform/proven_sys_crc.c`); `proven_crc64` /
    `proven_crc64_update` (CRC-64/XZ), which FultaArc's xz reader now uses. `THIRD_PARTY_NOTICES.md` adds CORE-MATH,
    which is in proven_math (`math/`), not taken.
  - `v0.121.0`: nothing in the taken paths but the version.
- Changes from `v0.114.0` to `v0.119.3`:
  - `v0.119.2`: fixed-buffer UTF converters reject byte overlap and enforce `out_cap` / overflow bounds (B-046).
  - `v0.119.1`: `proven_chacha_rng_t` AVX2 8-lane reseed carry fix, `proven_float_scaled_round_sig_digits` buffer sizing,
    and barrier wipe in `proven_sys_random.c`.
  - `v0.117.0`: `proven_aes_rng_t` (AES-256-CTR cryptographic RNG).
  - `v0.114.4`: faster `proven_chacha_rng_*` (same output).
- Libraries taken: proven_base (`include/`, `src/proven/`, `platform/`) and proven_crypto (`crypto/`), which since
  v0.113.0 holds SHA-2 (`proven/sha2.h`); FultaArc uses its SHA-256. proven_codec (`codec/`), proven_net (`net/`) and,
  since v0.120.0, proven_math (`math/`) are not used and not taken (upstream's migration guide, step 1: no codec or net names in FultaArc's sources).
- Unmodified. Never edit the vendored upstream files in this repository; report defects upstream and resync.
- The whole of both libraries is compiled; a static link takes only what FultaArc calls.
