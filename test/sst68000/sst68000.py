#!/usr/bin/env python
"""Run Musashi's 68000 core against SingleStepTests/680x0 (68000/v1).

  python test/sst68000/sst68000.py --vectors /path/to/680x0 [--driver build/sst68000] [--limit N] [--json out.json] [FILE ...]

FILE is a vector file stem such as ADD.b or DIVU. The driver is built by
test/sst68000/build.sh. Graded per test: D0-D7, A0-A6, USP, SSP, SR, PC and
every final RAM byte, plus stray writes. Not graded: the prefetch queue
(Musashi does not model it; M68K_EMULATE_PREFETCH is off) and cycle counts /
bus transactions (reported separately as information only).

The suite ships no undefined-flag masks. Failures are classified, never
masked: a test whose only differences are SR bits the 68000 Programmer's
Reference Manual documents as undefined for that instruction is counted as
`undefined-flags`; a test that expects an address-error frame (vector 3) is
counted as `address-error` (M68K_EMULATE_ADDRESS_ERROR is off in this fork's
configuration). Two groups of vectors are counted as `suspect-vectors`:
* `e502 [ASL.b Q, D2]` 1583 and 1761 change the upper bytes of D2
  (SingleStepTests/680x0 issue #4);
* ASR by a register count larger than the operand size on a negative
  operand: the vectors clear X and C, but the last bit shifted out is the
  sign bit (M68000PRM; Moira, validated with WinUAE's hardware cputester,
  also sets them). Only tests whose sole difference is X/C qualify.
Everything else is `fail`.
"""
import argparse, gzip, json, os, subprocess, sys, tempfile, collections

REGS = ['d0', 'd1', 'd2', 'd3', 'd4', 'd5', 'd6', 'd7', 'a0', 'a1', 'a2', 'a3', 'a4', 'a5', 'a6', 'usp', 'ssp', 'sr', 'pc']
# SR bits (X N Z V C = 0x10 0x8 0x4 0x2 0x1) documented as undefined (M68000PRM).
N, Z, V, C = 8, 4, 2, 1
UNDEFINED = {'ABCD': N | V, 'SBCD': N | V, 'NBCD': N | V, 'CHK': Z | V | C}
# DIVU/DIVS: N and Z are undefined on overflow; all of N Z V are undefined on
# division by zero (the trap is taken). Handled per test below.


def be32(ram, a):
    return (ram.get(a, 0) << 24) | (ram.get(a + 1, 0) << 16) | (ram.get(a + 2, 0) << 8) | ram.get(a + 3, 0)


def encode(t, out):
    i, f = t['initial'], t['final']
    out.write('T %s\nI %s %d %d %d' % (t['name'].split(' ')[0] + '#' + str(t.get('_index')),
              ' '.join(str(i[r]) for r in REGS), i['prefetch'][0], i['prefetch'][1], len(i['ram'])))
    for a, v in i['ram']:
        out.write(' %d %d' % (a, v))
    out.write('\nF %s %d' % (' '.join(str(f[r]) for r in REGS), len(f['ram'])))
    for a, v in f['ram']:
        out.write(' %d %d' % (a, v))
    out.write(' %d\n' % t['length'])


KNOWN_BAD = {'e502 [ASL.b Q, D2] 1583', 'e502 [ASL.b Q, D2] 1761'}
SIZE_BITS = {0: 8, 1: 16, 2: 32}


def asr_beyond_size(t):
    op = int(t['name'][:4], 16)
    size = (op >> 6) & 3
    if (op & 0xf118) != 0xe000 or size == 3 or not op & 0x20:
        return False
    i = t['initial']
    bits = SIZE_BITS[size]
    count = i['d%d' % ((op >> 9) & 7)] & 63
    return count > bits and (i['d%d' % (op & 7)] >> (bits - 1)) & 1


def classify(stem, t, diffs):
    base = stem.split('.')[0]
    if t['name'] in KNOWN_BAD:
        return 'suspect-vectors'
    if base == 'ASR' and len(diffs) == 1 and diffs[0][0] == 'sr' and not (diffs[0][1] ^ diffs[0][2]) & ~0x11 and asr_beyond_size(t):
        return 'suspect-vectors'
    init_ram = {a: v for a, v in t['initial']['ram']}
    fin = t['final']
    # Address error: the suite's final PC is the vector-3 handler.
    if fin['pc'] == be32(init_ram, 12) and fin['pc'] != be32(init_ram, 16):
        if any(k in ('pc', 'ssp', 'usp', 'sr') or k.startswith('ram') for k, _, _ in diffs):
            return 'address-error'
    if diffs and all(k == 'sr' for k, _, _ in diffs):
        a, e = diffs[0][1], diffs[0][2]
        undefined = UNDEFINED.get(base, 0)
        if base in ('DIVU', 'DIVS'):
            undefined = N | Z | V if fin['pc'] == be32(init_ram, 0x14) else N | Z
        if undefined and ((a ^ e) & ~undefined) == 0:
            return 'undefined-flags'
    return 'fail'


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--vectors', required=True)
    p.add_argument('--driver', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '.build', 'sst68000'))
    p.add_argument('--limit', type=int)
    p.add_argument('--json')
    p.add_argument('files', nargs='*')
    a = p.parse_args()
    vdir = os.path.join(a.vectors, '68000', 'v1')
    stems = sorted(f[:-8] for f in os.listdir(vdir) if f.endswith('.json.gz'))
    if a.files:
        missing = set(a.files) - set(stems)
        if missing:
            sys.exit('unknown files: %s' % ' '.join(sorted(missing)))
        stems = [s for s in stems if s in a.files]
    total = collections.Counter()
    report = {}
    for stem in stems:
        tests = json.load(gzip.open(os.path.join(vdir, stem + '.json.gz')))[:a.limit]
        for k, t in enumerate(tests):
            t['_index'] = k
        with tempfile.TemporaryFile('w+') as src:
            for t in tests:
                encode(t, src)
            src.seek(0)
            res = subprocess.run([a.driver], stdin=src, capture_output=True, text=True)
        lines = res.stdout.splitlines()
        if res.returncode or len(lines) != len(tests):
            sys.exit('%s: driver exit %d after %d/%d tests: %s' % (stem, res.returncode, len(lines), len(tests), res.stderr))
        c = collections.Counter()
        first = {}
        fields = collections.Counter()
        for t, line in zip(tests, lines):
            parts = line.split()
            status, cyc, cyc_want = parts[1], int(parts[2]), int(parts[3])
            c['cycles-match' if cyc == cyc_want else 'cycles-differ'] += 1
            if status == 'PASS':
                c['pass'] += 1
                continue
            diffs = [(x.split(':')[0], int(x.split(':')[1]), int(x.split(':')[2])) for x in parts[4:]]
            kind = classify(stem, t, diffs)
            c[kind] += 1
            if kind == 'fail':
                for k, _, _ in diffs:
                    fields['ram' if k.startswith('ram') else k] += 1
            first.setdefault(kind, {'name': t['name'], 'diffs': parts[4:16]})
        total.update(c)
        total['files'] += 1
        n = len(tests)
        total['tests'] += n
        if c['pass'] == n:
            total['files-pass'] += 1
        if c['pass'] + c['undefined-flags'] == n:
            total['files-pass-defined'] += 1
        report[stem] = {'tests': n, **c, 'fail-fields': dict(fields), 'first': first}
        print(json.dumps({'file': stem, 'tests': n, **{k: c[k] for k in ('pass', 'fail', 'undefined-flags', 'address-error', 'suspect-vectors') if c[k]},
                          **({'first-fail': first['fail']} if 'fail' in first else {})}), flush=True)
    print(json.dumps({'summary': dict(total)}))
    if a.json:
        with open(a.json, 'x') as f:
            json.dump({'summary': dict(total), 'files': report}, f, indent=1)
    return 0 if total['pass'] == total['tests'] else 1


if __name__ == '__main__':
    sys.exit(main())
