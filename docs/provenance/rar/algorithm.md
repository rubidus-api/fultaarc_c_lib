# RAR 2.0 - 7.0: the decoders

A summary of what `src/rar/20/`, `29/` and `50/` decode, with the tables a reader needs to follow the code. As [`format.md`](format.md), it was written
from FultaArc's specification, and the sources are named there. Bits are read from the highest of each byte.

## 1. What they share

**Prefix codes** are canonical: shorter codes first, and by symbol within a length, at most 15 bits. An over-full set is an error; a set with unused codes is
allowed, reading one is an error.

**Window.** Output goes through a ring at least as large as the dictionary. A match copies one byte at a time, so that it may overlap itself. **Solid** files go on
with the window, the codes, the remembered distances and the model of the file before; only the packed input starts anew. A file's stream is
decoded to its own end, beyond its size if need be, because the next file may depend on it.

**Code lengths (2.9 and 5).** Twenty lengths of 4 bits come first; the value 15 is followed by 4 more bits: 0 means a length of 15, z means z + 2 zeros. They make a
code whose symbols 0-15 are lengths, 16 and 17 repeat the last length (3 + 3 bits, 11 + 7 bits), 18 and 19 write zeros (the same counts). In 2.9
a length is added to the saved one, modulo 16; in 5 it is the length.

```
LBASE = 0 1 2 3 4 5 6 7 8 10 12 14 16 20 24 28 32 40 48 56 64 80 96 112 128 160 192 224
LBITS = 0 0 0 0 0 0 0 0 1 1 1 1 2 2 2 2 3 3 3 3 4 4 4 4 5 5 5 5
DBASE, DBITS: two slots for each of 0, 0, 1 to 14 and 15 extra bits, the bases adding up (0 1 2 3 4 6 8 12 ... 196608), then 14 slots of 16 bits and 12 of 18
SDBASE = 0 4 8 16 32 64 128 192      SDBITS = 2 2 3 4 5 6 6 6
```

## 2. RAR 2.0 (versions 20 and 26)

A block begins with two bits: audio or not, and whether the saved lengths are kept. Lengths use a simpler code of 19 symbols (4 bits each): 0-15 add to
the saved length, 16 repeats (3 + 2 bits), 17 and 18 write zeros (3 + 3, 11 + 7 bits).

**LZ block:** 298 main, 48 distance and 28 length symbols. Main symbols: below 256 a byte; 256 the last match again; 257-260 one of four remembered distances
with a length from the length code (base 2); 261-268 a short distance, length 2; 269 the end of the block; 270-297 a length (base 3) and a distance. Lengths grow
by one from a distance of 0x2000 (after a remembered distance from 0x101) and again from 0x40000. Every match is remembered.

**Audio block:** one to four channels, 257 symbols each, 256 ending the block. A byte is predicted from the last byte, four differences with weights of the
channel, and the last difference of the channel before with a fifth; every 32 bytes the weight that would have helped most moves by one, within -17 and 16.

## 3. RAR 2.9 to 4.x (version 29)

A block starts at a byte. Its first bit chooses PPMd or LZ.

**LZ block:** a bit that keeps the saved lengths, then 404 of them: 299 main, 60 distance, 17 low-distance and 28 length symbols. Main symbols: below 256 a byte;
256 the end of the block (next bit 1) or of the file (0, and then a bit: whether the next solid file begins with a new block); 257 a filter; 258 the last match again; 259-262 a
remembered distance, moved to the front, with a length (base 2); 263-270 a short distance, length 2; 271-298 a length (base 3) and a
distance, the length growing from 0x2000 and from 0x40000. Distances with four extra bits or more take the lowest four from the low-distance code, where 16 means "the last
value, sixteen times".

**PPMd block:** seven bits: 0x20 a memory size follows (in MiB, less one) and the model starts anew; 0x40 an escape byte follows; the low five bits are the order less one, above 16 in
steps of three. The model is PPMd variant H with the original range coder (32 bits, limits 2^24 and 2^15); FultaArc uses the LZMA SDK's. After the escape
byte a symbol says: 0 the end of the block, 2 of the file, 3 a filter, 4 a match (24-bit distance + 2, length + 32), 5 a match at
distance 1 (length + 4), anything else the escape byte itself.

**Filters** are programs for a small machine, sent as byte strings. RAR itself sends six, known by the CRC-32 of their code; FultaArc runs those six as native code and refuses
others: x86 calls (E8, and E8 with E9), Itanium branches, delta (bytes of n channels, each as differences), RGB (the Paeth predictor and the green channel
taken off), audio (the predictor of §2 with three weights). A filter names a range of the output by its start and length. The window keeps the unfiltered bytes.

## 4. RAR 5.0 (version 50) and 7.0 (70)

A block starts at a byte: a byte of flags (bits 0-2 the bits used in the last byte, less one; 3-5 the number of size bytes, less one; 6 the last block of the
file; 7 new tables), a check byte (0x5A and the flags and the size bytes, by XOR), the size.

Tables: 306 main, 64 distance (80 in RAR 7), 16 low-distance, 44 repeat-length lengths. Main symbols: below 256 a byte; 256 a filter; 257 the last match again; 258-261 a
remembered distance, moved to the front, with a length from the repeat-length code; 262-305 a length slot and a distance. A slot below 8 is the length less 2;
above, two bits of the slot lead b = slot / 4 - 1 further bits. A distance slot below 4 is the distance less 1; above, one bit leads b = slot / 2 - 1
bits, of which the lowest four come from the low-distance code when b is 4 or more. Lengths grow beyond distances of 0x100, 0x2000 and 0x40000.

**Filters** (start, length, 3 bits of type): delta, E8, E8 with E9, ARM branches. Calls are reckoned modulo 2^24. Ranges do not overlap.

## 5. Limits FultaArc sets

Dictionaries up to `max_dictionary` (1 GiB unless the caller says otherwise), 1024 programs, 8192 pending filters, filter ranges of 0x3C000 bytes (RAR 3) and 4 MiB (RAR 5), an
iteration logarithm of 24, order 64 and 256 MiB for PPMd.
