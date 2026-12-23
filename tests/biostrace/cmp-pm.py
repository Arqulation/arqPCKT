#!/usr/bin/env python3
# cmp-pm.py <reference dir> <new dir>: Pokemon mini, per game: start PC and RAM/registers at the cartridge's start, then each
# BIOS call (INT kk, and interrupt entries) matched by call site, entering opcode and registers in; compared: registers out
# (BA HL IX IY SP, SC, the pages) and the writes outside the stack.
import os, sys, collections
def kv(s): return dict(x.split('=') for x in s.split() if '=' in x)
def parse(p):
    start = None; mem = {}; calls = collections.defaultdict(list)
    for l in open(p, errors='replace'):
        if l.startswith('START'): start = l.split()
        elif l.startswith('MEM'): w = l.split(); mem[int(w[1], 16)] = w[2:]
        elif l.startswith('CALL'):
            parts = l.rstrip('\n').split(' | '); h = parts[0].split()
            rin = kv(parts[1]); rout = kv(parts[2]); ws = parts[3].split()[1:]
            sp = int(rout['SP'], 16) | 0x1000
            writes = sorted((a, d) for a, _, d in (x.split(':') for x in ws) if not (sp - 32 <= (int(a, 16) | 0x1000) < sp + 32))
            key = (h[4], h[6], h[7], rin['BA'], rin['HL'], rin['IX'], rin['IY'], rin['SC'])
            calls[key].append((rout, writes))
    return start, mem, calls
ref, new = sys.argv[1:3]; tot = collections.Counter(); bad = collections.defaultdict(list)
for f in sorted(os.listdir(ref)):
    rs, rm, rc = parse(os.path.join(ref, f))
    if not rs: continue
    if not os.path.exists(os.path.join(new, f)): tot['missing'] += 1; continue
    ns, nm, nc = parse(os.path.join(new, f)); tot['games'] += 1
    if not ns: bad[f].append('never reached the cartridge'); continue
    if rs[2] != ns[2]: bad[f].append('starts at %s, not %s' % (ns[2], rs[2]))
    d = [a + i for a, row in rm.items() for i, b in enumerate(row) if nm.get(a, ['00'] * 32)[i] != b]
    d += [a + i for a, row in nm.items() if a not in rm for i, b in enumerate(row) if b != '00']
    if d: bad[f].append('RAM/registers differ at start: %d bytes, first %s' % (len(d), ' '.join('%04x' % x for x in sorted(d)[:8])))
    for key, rl in rc.items():
        tot['call kinds'] += 1; nl = nc.get(key)
        if not nl: tot['not reached with same inputs'] += 1; continue
        (ro, rw), (no, nw) = rl[0], nl[0]
        what = [k for k in ('BA', 'HL', 'IX', 'IY', 'SP', 'SC', 'BR', 'EP', 'XP', 'YP') if ro.get(k) != no.get(k)]
        if rw != nw: what.append('writes (%d vs %d)' % (len(nw), len(rw)))
        if what: tot['differ'] += 1; bad[f].append('%s from %s op %s %s: %s' % (('INT ' + key[2]) if key[1] == 'fc' else 'entry', key[0], key[1], key[2], ', '.join(what)))
        else: tot['same'] += 1
for f in sorted(bad): print(f); [print('   ', x) for x in bad[f][:12]]
print(dict(tot))
