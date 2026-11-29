#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Write the stream API's fixtures (T031) into DIR: tars made by Python's tarfile and compressed by the system's
gzip/bzip2/xz, and zstd by the vendored library through ZSTD (a small helper binary, given as argv[2]). MIT.

    python3 tests/tools/mkstream.py DIR ZSTD_HELPER
    python3 tests/tools/mkstream.py --frames DIR ZSTDFRAMES    (only the zstd frames, D-063; tests/tools/zstdframes.c)
    python3 tests/tools/mkstream.py --bzstreams DIR            (only the bzip2 streams, D-064)
    python3 tests/tools/mkstream.py --gzmembers DIR            (only the gzip members and BGZF, D-066)
    python3 tests/tools/mkstream.py --bigtars DIR ZSTDFRAMES   (tars over 64 MiB, decoded again, D-065)
    python3 tests/tools/mkstream.py --l2resets DIR             (LZMA2 with dictionary resets, D-068: needs 7z)

Contents are generated from fixed seeds, so a rerun gives the same tars (the compressors' output may differ by
version; the tests compare the stream with the indexed reader on the same file, not with stored bytes).
"""
import io, os, random, subprocess, sys, tarfile

def members(fmt):
    r = random.Random(1126)
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode='w', format=fmt) as t:
        def add(name, data=None, kind=tarfile.REGTYPE, link=''):
            ti = tarfile.TarInfo(name)
            ti.type = kind
            ti.mtime = 1700000000 + r.randrange(10000)
            ti.mode = 0o644
            if kind == tarfile.SYMTYPE or kind == tarfile.LNKTYPE:
                ti.linkname = link
            if data is not None:
                ti.size = len(data)
                t.addfile(ti, io.BytesIO(data))
            else:
                t.addfile(ti)
        add('dir/', kind=tarfile.DIRTYPE)
        add('dir/empty.txt', b'')
        add('dir/small.txt', b'hello stream\n')
        words = b'archive stream block window entry header pax gnu ustar member '.split()
        text = b' '.join(r.choice(words) for _ in range(60000))
        add('dir/text.txt', text)
        add('dir/random.bin', bytes(r.randrange(256) for _ in range(150000)))
        add('dir/' + 'long-name-' * 15 + '.txt', b'a name over 100 bytes\n')
        add('dir/link', kind=tarfile.SYMTYPE, link='small.txt')
        add('dir/hard', kind=tarfile.LNKTYPE, link='dir/small.txt')
        add('../escape.txt', b'sanitized\n')
        add('dir/zeros.bin', bytes(70000))
    return out.getvalue()

def main():
    d, zh = sys.argv[1], sys.argv[2]
    os.makedirs(d, exist_ok=True)
    for fmt, nm in ((tarfile.PAX_FORMAT, 'pax'), (tarfile.GNU_FORMAT, 'gnu')):
        tar = members(fmt)
        p = os.path.join(d, nm + '.tar')
        open(p, 'wb').write(tar)
        if nm != 'pax':
            continue
        subprocess.run(['gzip', '-9', '-k', '-f', p], check=True)                # pax.tar.gz (FNAME set)
        subprocess.run(['bzip2', '-9', '-k', '-f', p], check=True)               # pax.tar.bz2
        subprocess.run(['xz', '-6', '-k', '-f', p], check=True)                  # pax.tar.xz (CRC-64)
        for chk in ('none', 'crc32', 'sha256'):
            o = subprocess.run(['xz', '-c', '--check=' + chk, '--block-size=65536', p], check=True,
                               capture_output=True).stdout
            open(os.path.join(d, 'pax.blocks-%s.tar.xz' % chk), 'wb').write(o)
        half = len(tar) // 2                                                      # two xz streams, padding between
        a = subprocess.run(['xz', '-c', '-1'], input=tar[:half], check=True, capture_output=True).stdout
        b = subprocess.run(['xz', '-c', '-1'], input=tar[half:], check=True, capture_output=True).stdout
        open(os.path.join(d, 'pax.two-streams.tar.xz'), 'wb').write(a + bytes(8) + b)
        subprocess.run([zh, p, os.path.join(d, 'pax.tar.zst'), '6'], check=True)
        import lzenc
        open(os.path.join(d, 'pax.members.tar.lz'), 'wb').write(lzenc.members(tar, 65536))
    blob_blocks(d)
    blob = bytes(random.Random(7).randrange(256) for _ in range(5000)) * 20
    open(os.path.join(d, 'blob.bin'), 'wb').write(blob)
    for tool, ext in (('gzip', 'gz'), ('bzip2', 'bz2'), ('xz', 'xz')):
        o = subprocess.run([tool, '-c'], input=blob, check=True, capture_output=True).stdout
        open(os.path.join(d, 'blob.bin.' + ext), 'wb').write(o)
    os.remove(os.path.join(d, 'blob.bin'))

def blob_blocks(d):
    """Bare .xz files of several blocks, not a tar, for the indexed reader in parallel (T032, RFC-0005 phase 1b)."""
    r = random.Random(1127)
    words = b'block index part ring window check padding stream footer header '.split()
    data = b''
    for k in range(6):
        data += b' '.join(r.choice(words) for _ in range(9000)) + bytes(r.randrange(256) for _ in range(20000))
    for chk in ('crc32', 'crc64', 'sha256', 'none'):
        o = subprocess.run(['xz', '-c', '--check=' + chk, '--block-size=40000'], input=data, check=True,
                           capture_output=True).stdout
        open(os.path.join(d, 'blob.blocks-%s.bin.xz' % chk), 'wb').write(o)
        if chk == 'crc64':
            open(os.path.join(d, 'blob.blocks.zip'), 'wb').write(zip95(b'blob.bin', data, o))
    import lzenc                                  # lzip members of 40000 bytes (plzip's shape): the same data
    lz = lzenc.members(data, 40000)
    open(os.path.join(d, 'blob.members.lz'), 'wb').write(lz)
    open(os.path.join(d, 'blob.members-trailing.lz'), 'wb').write(lz + b'trailing data, not a member\n')
    r2 = random.Random(1128)                      # members of 1.25 MiB, a 2 MiB dictionary: a window the memory fit sees
    text = b' '.join(r2.choice(words) for _ in range((4 << 20) // 7))[:4 << 20]
    open(os.path.join(d, 'text.members.lz'), 'wb').write(lzenc.members(text, 1310720, 21))
    for chk in ('crc32', 'none'):                 # one thread: block headers without sizes (flags 0x00)
        o = subprocess.run(['xz', '-c', '-T1', '--check=' + chk, '--block-size=40000'], input=data, check=True,
                           capture_output=True).stdout
        open(os.path.join(d, 'blob.blocks-nosize-%s.bin.xz' % chk), 'wb').write(o)

def zstd_frames(d, zf):
    """zstd files of several frames (pzstd's shape and others), for the indexed reader in parallel (D-063). The data
    is blob_blocks' data, so the tests can compare it with the xz and lzip files."""
    import tempfile
    r = random.Random(1127)
    words = b'block index part ring window check padding stream footer header '.split()
    data = b''
    for k in range(6):
        data += b' '.join(r.choice(words) for _ in range(9000)) + bytes(r.randrange(256) for _ in range(20000))
    r2 = random.Random(1128)
    text = b' '.join(r2.choice(words) for _ in range((4 << 20) // 7))[:4 << 20]
    tar = members(tarfile.PAX_FORMAT)
    with tempfile.TemporaryDirectory() as t:
        def frames(src, out, size, flags):
            ip = os.path.join(t, 'in')
            open(ip, 'wb').write(src)
            subprocess.run([zf, ip, os.path.join(d, out), str(size), flags], check=True)
        frames(data, 'blob.frames.zst', 40000, 'c')                 # a checksum, a content size
        frames(data, 'blob.frames-nosize.zst', 40000, 'cn')         # no content size: the blocks bound the output
        frames(data, 'blob.frames-nocheck.zst', 40000, '')          # no checksum: nothing is verified
        frames(data, 'blob.frames-skip.zst', 40000, 'cs')           # a skippable frame before each (pzstd)
        frames(text, 'text.frames.zst', 1 << 20, 'c')               # 4 MiB in 1 MiB frames
        frames(text, 'text.frames-window.zst', 2 << 20, 'cn1')      # 2 MiB frames, a 512 KiB window: max_memory streams
        frames(tar, 'pax.frames.tar.zst', 65536, 'c')               # a tar in frames: the reprobe reads it
        frames(b'tiny!', 'tiny.a', 1, 'c')                          # 1-byte frames, then an empty one, then one byte
        frames(b'', 'tiny.b', 0, 'c')
        frames(b'x', 'tiny.c', 0, '')
        parts = [open(os.path.join(d, 'tiny.' + k), 'rb').read() for k in 'abc']
        for k in 'abc':
            os.remove(os.path.join(d, 'tiny.' + k))
        open(os.path.join(d, 'tiny.frames.zst'), 'wb').write(b''.join(parts))
        open(os.path.join(d, 'blob.frames-trailing.zst'), 'wb').write(
            open(os.path.join(d, 'blob.frames.zst'), 'rb').read() + b'trailing data, not a frame\n')

def bzip2_streams(d):
    """bzip2 files of several streams (pbzip2's shape: each piece compressed on its own), for the indexed reader in
    parallel (D-064). The blob data is blob_blocks' data; Python's bz2 is libbzip2, as pbzip2 uses."""
    import bz2
    r = random.Random(1127)
    words = b'block index part ring window check padding stream footer header '.split()
    data = b''
    for k in range(6):
        data += b' '.join(r.choice(words) for _ in range(9000)) + bytes(r.randrange(256) for _ in range(20000))
    r2 = random.Random(1128)
    text = b' '.join(r2.choice(words) for _ in range((4 << 20) // 7))[:4 << 20]
    def streams(src, size, level):
        return b''.join(bz2.compress(src[i:i + size], level) for i in range(0, len(src), size))
    s = streams(data, 40000, 1)                                     # 12 streams of 40000 bytes, BZh1
    open(os.path.join(d, 'blob.streams.bz2'), 'wb').write(s)
    half = len(data) // 2                                           # an empty stream between two
    open(os.path.join(d, 'blob.streams-empty.bz2'), 'wb').write(
        bz2.compress(data[:half], 1) + bz2.compress(b'', 1) + bz2.compress(data[half:], 1))
    open(os.path.join(d, 'blob.streams-trailing.bz2'), 'wb').write(s + b'trailing data, not a stream\n')
    open(os.path.join(d, 'text.streams.bz2'), 'wb').write(streams(text, 900000, 9))   # pbzip2's default
    open(os.path.join(d, 'text.streams-big.bz2'), 'wb').write(streams(text, 3 << 20, 9))   # streams past 1 MiB out
    open(os.path.join(d, 'pax.streams.tar.bz2'), 'wb').write(streams(members(tarfile.PAX_FORMAT), 100000, 9))
    # one stream past 1 MiB, split at its blocks (D-067): 1.5 MB of mostly random bytes at BZh1 (100 kB blocks)
    r3 = random.Random(1129)
    blocks = b''.join(bytes(r3.randrange(256) for _ in range(90000)) + text[k * 10000:(k + 1) * 10000]
                      for k in range(16))
    one = bz2.compress(blocks, 1)
    open(os.path.join(d, 'blob.blocks.bz2'), 'wb').write(one)
    open(os.path.join(d, 'blob.blocks-then-stream.bz2'), 'wb').write(one + bz2.compress(data[:50000], 1))
    open(os.path.join(d, 'blob.blocks-trailing.bz2'), 'wb').write(one + b'trailing data, not a stream\n')
    for seed in range(1130, 1400):                                # a last byte of 0: a cut there loses zero bits
        r4 = random.Random(seed)
        z = bz2.compress(bytes(r4.randrange(256) for _ in range(1100000)), 1)
        if z[-1] == 0:
            open(os.path.join(d, 'blob.blocks-zero-end.bz2'), 'wb').write(z)
            break

def bgzf(data, block=0xff00, level=6):
    """BGZF (the SAM/BAM spec, section 4.1): gzip members of at most 64 KiB, each with a "BC" subfield giving its size
    minus 1, then the 28-byte end-of-file member. Written field by field, as bgzip writes them."""
    import struct, zlib
    out = []
    for i in range(0, len(data), block):
        piece = data[i:i + block]
        c = zlib.compressobj(level, zlib.DEFLATED, -15)
        cdata = c.compress(piece) + c.flush()
        bsize = 12 + 6 + len(cdata) + 8 - 1
        out.append(struct.pack('<BBBBIBBHBBHH', 0x1f, 0x8b, 8, 4, 0, 0, 0xff, 6, 66, 67, 2, bsize) + cdata +
                   struct.pack('<II', zlib.crc32(piece) & 0xFFFFFFFF, len(piece)))
    out.append(bytes.fromhex('1f8b08040000000000ff0600424302001b0003000000000000000000'))
    return b''.join(out)

def gzip_members(d):
    """gzip files of several members (D-066): BGZF of the xz blob's data, of 4 MiB of text and of a tar, a BGZF with
    data after its end, and plain `cat a.gz b.gz` members."""
    import gzip
    r = random.Random(1127)
    words = b'block index part ring window check padding stream footer header '.split()
    data = b''
    for k in range(6):
        data += b' '.join(r.choice(words) for _ in range(9000)) + bytes(r.randrange(256) for _ in range(20000))
    r2 = random.Random(1128)
    text = b' '.join(r2.choice(words) for _ in range((4 << 20) // 7))[:4 << 20]
    b = bgzf(data)
    open(os.path.join(d, 'blob.bgzf.gz'), 'wb').write(b)
    open(os.path.join(d, 'blob.bgzf-trailing.gz'), 'wb').write(b + b'trailing data, not a member\n')
    open(os.path.join(d, 'text.bgzf.gz'), 'wb').write(bgzf(text))
    open(os.path.join(d, 'pax.bgzf.tar.gz'), 'wb').write(bgzf(members(tarfile.PAX_FORMAT)))
    open(os.path.join(d, 'blob.bgzf-small.gz'), 'wb').write(bgzf(data, 4096))      # 114 members: several parts
    open(os.path.join(d, 'pax.bgzf-small.tar.gz'), 'wb').write(bgzf(members(tarfile.PAX_FORMAT), 4096))
    half = len(data) // 2                                           # plain members, no sizes: read front to back
    open(os.path.join(d, 'blob.members.gz'), 'wb').write(
        gzip.compress(data[:half], mtime=0) + gzip.compress(data[half:], mtime=0))

def big_tars(d, zf):
    """Tars over the 64 MiB the open keeps in memory, so their entries are read by decoding again (D-065): a 70 MiB
    file of repeated text between two small ones, in each format whose parts decode in parallel. They compress to
    little."""
    import bz2, io, tempfile
    import lzenc
    line = bytes(range(32, 127)) * 10 + b'\n'
    big = (line * ((70 << 20) // len(line) + 1))[:70 << 20]
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode='w', format=tarfile.PAX_FORMAT) as t:
        for name, body in (('first.txt', b'the first entry\n'), ('big.txt', big), ('last.txt', b'the last entry\n')):
            ti = tarfile.TarInfo(name)
            ti.size = len(body)
            ti.mtime = 1700000000
            t.addfile(ti, io.BytesIO(body))
    tar = out.getvalue()
    open(os.path.join(d, 'big.bgzf.tar.gz'), 'wb').write(bgzf(tar))
    open(os.path.join(d, 'big.streams.tar.bz2'), 'wb').write(
        b''.join(bz2.compress(tar[i:i + 900000], 9) for i in range(0, len(tar), 900000)))
    open(os.path.join(d, 'big.members.tar.lz'), 'wb').write(lzenc.members(tar, 8 << 20, 23))
    with tempfile.TemporaryDirectory() as tmp:
        ip = os.path.join(tmp, 'in')
        open(ip, 'wb').write(tar)
        subprocess.run([zf, ip, os.path.join(d, 'big.frames.tar.zst'), str(4 << 20), 'c'], check=True)

def zip95(name, data, xz):
    """One ZIP entry of method 95 (xz), its data the multi-block stream `xz`, written field by field (APPNOTE 4.3)."""
    import struct, zlib
    crc = zlib.crc32(data) & 0xFFFFFFFF
    common = struct.pack('<HHHHHIIIHH', 63, 0, 95, 0, 0x21, crc, len(xz), len(data), len(name), 0)
    local = b'PK\x03\x04' + common + name
    central = (b'PK\x01\x02' + struct.pack('<H', 63) + common + struct.pack('<HHHII', 0, 0, 0, 0, 0) + name)
    cd_off = len(local) + len(xz)
    eocd = b'PK\x05\x06' + struct.pack('<HHHHIIH', 0, 0, 1, 1, len(central), cd_off, 0)
    return local + xz + central + eocd


def l2_walk(d, pos):
    """The end of the raw LZMA2 stream that starts at d[pos] (just past its end byte), and its reset kinds."""
    kinds = ''
    while d[pos]:
        c = d[pos]
        if c in (1, 2):
            pos += 3 + ((d[pos + 1] << 8 | d[pos + 2]) + 1)
            kinds += 'U' if c == 1 else ''
        else:
            kinds += 'L' if c >= 0xE0 else ''
            pos += (6 if c & 0x40 else 5) + ((d[pos + 3] << 8 | d[pos + 4]) + 1)
    return pos + 1, kinds

def l2_resets(d):
    """7z archives whose LZMA2 has a dictionary reset every 1 MiB, from the system's 7-Zip (its -mx1 multi-threaded
    LZMA2 encoder; 7-Zip 25.01 was used): one file, two files in one solid folder, and BCJ over LZMA2. A 1 MiB block
    of random bytes makes 7-Zip start that block with an uncompressed chunk that resets the dictionary (control 0x01). (T032, D-068)"""
    import tempfile
    r = random.Random(1129)
    words = b'reset chunk part window dictionary control property state range coder match literal '.split()
    text = lambda n: (b' '.join(r.choice(words) for _ in range(n // 6)) + b'\n')[:n]
    blob = text(1 << 20) + bytes(r.randrange(256) for _ in range(1 << 20)) + text(3 << 19) + bytes(r.randrange(256) for _ in range(3000))
    second = text((1 << 21) + 12345)
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, 'blob.bin'), 'wb').write(blob)
        open(os.path.join(t, 'second.bin'), 'wb').write(second)
        z7 = ['7z', 'a', '-mx1', '-mtm=off', '-mtc=off', '-mta=off', '-bso0', '-bsp0']
        for name, extra, files in (('blob.l2resets.7z', [], ['blob.bin']),
                                   ('blob.l2resets-solid.7z', ['-ms=on'], ['blob.bin', 'second.bin']),
                                   ('blob.l2resets-bcj.7z', ['-mf=BCJ'], ['blob.bin'])):
            out = os.path.join(os.path.abspath(d), name)
            if os.path.exists(out): os.remove(out)
            subprocess.run(z7 + extra + [out] + files, cwd=t, check=True)
    a = open(os.path.join(d, 'blob.l2resets.7z'), 'rb').read()
    end, kinds = l2_walk(a, 32)                   # one folder, one coder: the packed stream starts after the 32-byte header
    assert kinds.count('L') >= 3 and 'U' in kinds, kinds


if __name__ == '__main__':
    if sys.argv[1] == '--frames':
        zstd_frames(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == '--bzstreams':
        bzip2_streams(sys.argv[2])
    elif sys.argv[1] == '--gzmembers':
        gzip_members(sys.argv[2])
    elif sys.argv[1] == '--l2resets':
        l2_resets(sys.argv[2])
    elif sys.argv[1] == '--bigtars':
        big_tars(sys.argv[2], sys.argv[3])
    else:
        main()
