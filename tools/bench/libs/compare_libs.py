#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compare FultaArc's decoding with other libraries on every archive in a directory. MIT.

    python3 tools/bench/libs/compare_libs.py DIR [--rounds N] [--cpu K] [--no-7z]

Run from the repository root after `make bench-libs`. Per archive, every harness that applies (FultaArc; its stream API for tars; libarchive,
miniz for ZIP, zlib gzread for .tar.gz, and `7z t -mmt1` when 7-Zip is on PATH) runs N interleaved rounds (default
5), pinned to CPU K (default 0) when `taskset` exists. Columns: best process CPU seconds, median, the ratio to
FultaArc, peak RSS in MiB (one run through build/bench/libs/run), and whether the output CRC matches FultaArc's
(7-Zip: its own test, by exit code; zlib: the tar's bytes, not compared). A harness that was not built shows NOT BUILT.
"""
import os, re, shutil, statistics, subprocess, sys

B = 'build/bench/libs'

def harnesses(name, use7z):
    n = name.lower()
    hs = ['h_fultaarc', 'h_libarchive']
    if n.endswith('.zip'):
        hs.append('h_miniz')
    if n.endswith(('.tar.gz', '.tgz', '.tar.xz', '.tar.bz2', '.tar.zst', '.tar.lz', '.tar.Z', '.tar')):
        hs.insert(1, 'h_fultaarc_stream')
    if n.endswith(('.tar.gz', '.tgz')):
        hs.append('h_zlib')
    if use7z and n.endswith(('.zip', '.7z')):
        hs.append('7z')
    return hs

def pin(cmd, cpu):
    return (['taskset', '-c', str(cpu)] + cmd) if shutil.which('taskset') else cmd

def run_harness(h, path, cpu):
    if h == '7z':
        r = subprocess.run([B + '/run'] + pin(['7z', 't', '-mmt1', '-bd', path], cpu), capture_output=True, text=True)
        m = re.search(r'rc=(\d+) maxrss_mib=([\d.]+) cpu=([\d.]+)', r.stderr)
        if not m or m.group(1) != '0':
            return None
        return {'cpu': float(m.group(3)), 'crc': '(7z t)', 'rss': float(m.group(2))}
    exe = os.path.join(B, h)
    r = subprocess.run(pin([exe, path, '1'], cpu), capture_output=True, text=True)
    m = re.search(r'crc=(\w+) cpu=([\d.]+)', r.stdout)
    if not m:
        return None
    return {'cpu': float(m.group(2)), 'crc': m.group(1)}

def rss(h, path):
    if h == '7z':
        return None
    r = subprocess.run([B + '/run', os.path.join(B, h), path, '0'], capture_output=True, text=True)
    m = re.search(r'maxrss_mib=([\d.]+)', r.stderr)
    return float(m.group(1)) if m else None

def main():
    a = sys.argv[1:]
    if not a or a[0].startswith('-'):
        print(__doc__)
        return 2
    d, rounds, cpu, use7z = a[0], 5, 0, shutil.which('7z') is not None
    if '--rounds' in a: rounds = int(a[a.index('--rounds') + 1])
    if '--cpu' in a: cpu = int(a[a.index('--cpu') + 1])
    if '--no-7z' in a: use7z = False
    if not os.path.exists(B + '/run'):
        print('run `make bench-libs` first')
        return 2
    names = sorted(f for f in os.listdir(d) if os.path.isfile(os.path.join(d, f)))
    plan = {f: harnesses(f, use7z) for f in names}
    res = {}
    for _ in range(rounds):
        for f in names:
            for h in plan[f]:
                if h != '7z' and not os.path.exists(os.path.join(B, h)):
                    continue
                m = run_harness(h, os.path.join(d, f), cpu)
                res.setdefault((f, h), []).append(m)
    for f in names:
        print(f)
        base = None
        ref_crc = None
        for h in plan[f]:
            if h != '7z' and not os.path.exists(os.path.join(B, h)):
                print('  %-13s NOT BUILT' % h)
                continue
            ms = res.get((f, h), [])
            if not ms or any(m is None for m in ms):
                print('  %-13s FAIL' % h)
                continue
            cpus = [m['cpu'] for m in ms]
            best = min(cpus)
            if h == 'h_fultaarc':
                base, ref_crc = best, ms[0]['crc']
            r = rss(h, os.path.join(d, f)) if h != '7z' else ms[0].get('rss')
            same = {'7z': '(7z t)', 'h_zlib': '(the tar itself)'}.get(h) or ('same' if ms[0]['crc'] == ref_crc else 'DIFFERS')
            print('  %-13s cpu %7.3f  median %7.3f  x%5.2f  rss %7s MiB  output %s' % (
                h, best, statistics.median(cpus), best / base if base else 0, '%.1f' % r if r else '-', same))
    return 0

if __name__ == '__main__':
    sys.exit(main())
