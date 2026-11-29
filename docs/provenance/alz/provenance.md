# ALZ — provenance

This page records where FultaArc's ALZ decoder came from, which part of it goes back to a specification written from
`unalz`, and how to check its evidence record.

This is an engineering record, not legal advice. Where a step depended on a licence judgement, the record identifies who
made it; it does not state a legal conclusion.

---

## 1. Statement

FultaArc's ALZ reader (`src/alz/`) is **MIT-licensed C23 code** from the black-box clean room `fultaarc-cleanroom-alzegg` (commit
`1f844a6`), which worked out the format from ALZip 4.9-12.37 outputs alone and read no `unalz` code:

- **`alz.c`** was written on 2026-11-29 in a session of its own from the room's specification (`alz.md`) and reader (`ae_alz.c`),
  FultaArc's internal interfaces and its tests. The session could read only its folder (its file access was restricted to it);
  it had neither the earlier reader, nor `unalz` or another ALZ reader, nor the web. The brief, the hashes of what it was given and
  its notes are kept in FultaArc's private record. Three lines of the new file also occur in the old one, all generic
  (`typedef struct alz_state {`, its end, `uint32_t crc = 0;`).
- **`bzip2/ae_bzip2.c`** is the room's file, byte-identical.
- A language model wrote both; what it learned in training cannot be inspected. The session was told to cite the room's record for
  every rule and to refuse what is not there. It left three test archives failing rather than fit the code to them: they had been
  made from the first version's specification, and two rules in them turned out not to be ALZip's (§6).

**The first version, up to v0.1.4.** It was ported from the `alz-decoder` project, which had written it from a specification made by
reading `unalz 0.65` (zlib license). On 2026-10-09 its record loop (33 lines) was replaced from the room; 500 of its 614 lines stayed
(by `git blame`), and so did its changed copy of bzip2. The pages and the README up to v0.1.4 said that the whole reader had been
replaced and that nothing went back to `unalz`. That was wrong.

---

## 2. What FultaArc contains

| Path | Role | Origin | License |
|---|---|---|---|
| `src/alz/alz.c` | ALZ reader: container, volumes, self-extracting files, ZipCrypto, passwords | written from `fultaarc-cleanroom-alzegg`'s record (§1) | MIT |
| `src/alz/bzip2/ae_bzip2.c` | ALZ-bzip2 decoder (`DLZ\x01`/`DLZ\x02`), SHA-256 `b4649678639d16aa8f0cf54a27074a8edd41068fde618851966f334553e72c1b` | `fultaarc-cleanroom-alzegg` `c/src/ae_bzip2.c` at `1f844a6`, byte-identical (`tests/tools/alz-bzip2-pin.sh`) | MIT |
| `src/alz/bzip2/ae.h`, `src/alz/alz_bzip2.c`, `src/alz/alz_bzip2.h` | its adapter to FultaArc | FultaArc contributors | MIT |

---

## 3. Sources used vs. sources kept out

| Category | Details | Status |
|---|---|---|
| **Black-box instruments** | ALZip 4.9, 5.03, 6.7, 8.12, 8.6, 12.37 run only to produce archives of chosen inputs | Permitted black-box observation; executables not inspected or redistributed |
| **Bzip2 upstream** | `bzip2 1.0.8` (`vendor/bzip2/`) | Permissive bzip2 license |
| **Code pages** | Microsoft CP949 Unicode mapping table | Unicode License v3 (`THIRD_PARTY_NOTICES.md`) |
| **Excluded code** | `unalz`, ESTsoft internal/proprietary code, disassembly/strings/`objdump` of ALZip | Excluded from `fultaarc-cleanroom-alzegg` and from the session that wrote `alz.c`; `unalz` had been read for the first version's specification |

---

## 4. Verifiable evidence anchors (private archive)

```text
f432402877a9ecbbe99291c70573735bdaa051c4a38e950e37da4d328d9fe952  alzegg.bundle
b948012c31b03a5a5d63ba36e8432d2e06efb3eabca796ede99ba8afd9b81869  alzegg-cleanroom-1f844a6b0c54.tar.gz
41288daabe24458cddb43b50a1947d2edd18fc7bedc8e775e7db9d979841b970  alz-decoder.bundle  (the first version)
```

---

## 6. What the rewrite changed

- **Bit 0x08 of the descriptor** marks a file with a description (ALZip 4.9 to 6.7). The first version took the password's check byte
  from the time when it was set, so it refused the right password of such a file. It is now always the CRC-32's highest byte.
- **A volume's end** is 16 bytes, as ALZip writes it. FultaArc's synthetic test archives had a 20-byte one, or none; they were made again.
- Self-extracting files are read. A password is accepted only once the entry's CRC-32 agrees (entries up to 256 MiB).
- Damaged and cut entries give the bytes that decode before the error, as other formats do, and everything decoded counts against
  `max_memory`.
