# ALZ

FultaArc reads ESTsoft's ALZ archive format (`.alz`, split volumes `.a00`, `.a01`, ..., and self-extracting programs) with
`src/alz/`, written from the record of a black-box clean room (`fultaarc-cleanroom-alzegg`) and, for ALZ's cut-down bzip2, with
that room's own decoder. Four pages document it:

| Page | What it answers |
|---|---|
| [`format.md`](format.md) | how ALZ headers, variable-width sizes, split volumes, ZipCrypto, and `DLZ\x01` bzip2 framing work |
| [`derivation.md`](derivation.md) | how each rule was derived from ALZip 4.9–12.37 outputs alone and verified against `unalz 0.65` |
| [`provenance.md`](provenance.md) | what FultaArc ships, which part came from where, and SHA-256 evidence anchors |
