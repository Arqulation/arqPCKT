#!/usr/bin/env python3
# byfn.py ngp|pm <ref dir> <new dir>: calls matched by function and registers in, across all games; which outputs differ
import os, sys, collections
REAL = set('ff27a2 ff1034 ff1440 ff12b4 ff1222 ff8d8a ff6fd8 ff7042 ff7082 ff149b ff1033 ff1487 ff731f ff70ca ff17c4 ff1032 ff2bbd ff2c0c ff2c44 ff2c86 ff2cb4 ff2d27 ff2d33 ff2d3a ff2d4e ff2d6c ff2d85'.split())
mode, ref, new = sys.argv[1:4]
def kv(s): return dict(x.split('=') for x in s.split() if '=' in x)
def load(d):
    out = collections.defaultdict(dict)  # fn -> inputs -> (outs, writes)
    for f in os.listdir(d):
        for l in open(os.path.join(d, f), errors='replace'):
            if not l.startswith('CALL'): continue
            p = l.rstrip('\n').split(' | '); h = p[0].split()
            if mode == 'ngp':
                if h[1] not in ('swi1', 'call0'): continue
                if 'ref' in d and h[1] == 'call0' and h[3] not in REAL: continue
                tgt = 'table' if h[1] == 'call0' else h[3]
                rin = p[1].split(); b3 = p[2].split()[1:]; rout = p[3].split()[1:]; fl = p[5].split()
                sp = int(rout[7], 16)
                ws = tuple(sorted((x.split(':')[0], x.split(':')[2]) for x in p[6].split()[1:] if not (sp - 64 <= int(x.split(':')[0], 16) < sp + 64)))
                fn = (h[1], tgt if h[1] == 'call0' else 'swi1', h[9]); key = tuple(rin[:4]) + tuple(b3[:2])
                outs = dict(zip(['XWA', 'XBC', 'XDE', 'XHL'], rout[:4])); outs.update(dict(zip(['C', 'Z'], fl)))
            else:
                if h[6] != 'fc': continue
                rin = kv(p[1]); rout = kv(p[2]); sp = int(rout['SP'], 16) | 0x1000
                ws = tuple(sorted((a, d) for a, _, d in (x.split(':') for x in p[3].split()[1:]) if not (sp - 32 <= (int(a, 16) | 0x1000) < sp + 32)))
                fn = ('INT', h[7]); key = tuple(rin[k] for k in ('BA', 'HL', 'IX', 'IY', 'SC'))
                outs = {k: rout[k] for k in ('BA', 'HL', 'IX', 'IY', 'SC')}
            out[fn].setdefault(key, (outs, ws))
    return out
R, N = load(ref), load(new)
# the table functions only (NGP: call0 to a vector table target; SWI 1)
for fn in sorted(R):
    if fn not in N: continue
    same = 0; regs = collections.Counter(); wonly = collections.Counter(); wnew = collections.Counter(); n = 0; ex = None
    for key, (ro, rw) in R[fn].items():
        if key not in N[fn]: continue
        n += 1; no, nw = N[fn][key]
        d = [k for k in ro if ro[k] != no[k]]
        for k in d: regs[k] += 1
        ra = set(a for a, _ in rw); na = set(a for a, _ in nw)
        for a in ra - na: wonly[a] += 1
        for a in na - ra: wnew[a] += 1
        if not d and rw == nw: same += 1
        elif ex is None: ex = (key, ro, no)
    if n == 0: continue
    print(fn, 'matched', n, 'same', same, '| regs differ', dict(regs), '| only real writes', sorted(wonly)[:8], '| only open writes', sorted(wnew)[:8])
    if ex and regs: print('    e.g. in', ex[0], 'real', ex[1], 'open', ex[2])
