# RAR (2.0 – 7.0 and 1.4 / 1.5)

FultaArc unpacks the complete RAR family from **RAR 1.4 through RAR 7.0**, using two distinct clean-room lineages matched
to each generation's availability of permissive documentation:

| Archives | Decoder in FultaArc | Method | Documentation |
|---|---|---|---|
| **RAR 1.4, 1.5** | [`src/rar/15/`](../../../src/rar/15) | **Black-box** clean room (`fultaarc-cleanroom-rar15`) | [`15/`](15/README.md) |
| **RAR 1.5 encryption** | [`src/rar/15/enc/`](../../../src/rar/15/enc) | **Black-box + SMT** clean room (`fultaarc-cleanroom-rar15-enc3`) | [`15/enc/`](15/enc/README.md) |
| **RAR 2.0** (LZ, audio) | [`src/rar/20/`](../../../src/rar/20) | Two-team **specification-based clean room** (`rar-spec` -> `rar-decoder`) | [`format.md`](format.md) · [`algorithm.md`](algorithm.md) · [`derivation.md`](derivation.md) · [`provenance.md`](provenance.md) |
| **RAR 2.9 - 4.x** (LZ, PPMd var.H, filters; key derivation in `enc/`) | [`src/rar/29/`](../../../src/rar/29) | the same room | the same pages |
| **RAR 5.0 - 7.0** (LZ, filters; key derivation in `enc/`) | [`src/rar/50/`](../../../src/rar/50) | the same room | the same pages |
| Shared by 2.0 - 7.0: the RAR 4 and RAR 5 containers, bits, tables, window, filters, AES and hashes | `src/rar/rar.c`, [`src/rar/container/`](../../../src/rar/container), [`src/rar/codec/`](../../../src/rar/codec) | the same room | the same pages |

[`format.md`](format.md) and [`algorithm.md`](algorithm.md) summarise the room's specification, which is in FultaArc's private record.

Neither lineage uses UnRAR source code or 7-Zip's RAR code.
