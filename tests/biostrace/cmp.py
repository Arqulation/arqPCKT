#!/usr/bin/env python3
# cmp.py <reference traces dir> <new traces dir>: per game, the start state and each BIOS call compared.
# Calls are matched by the game's own call site, RW3 and the registers going in (so timing differences don't matter);
# compared: registers out (current bank XWA-XHL, XIX-XSP), C and Z, and the writes outside the stack (address, size, data).
# Writes to character RAM by the font call (table fn 5) are compared by address only: the open BIOS's font is its own.
import os, sys, collections
def parse(path):
    start = None; mem = {}; calls = collections.defaultdict(list)
    for l in open(path, errors='replace'):
        w = l.split()
        if not w: continue
        if w[0] == 'START': start = w
        elif w[0] == 'MEM': mem[int(w[1], 16)] = w[2:]
        elif w[0] == 'CALL':
            parts = l.rstrip('\n').split(' | ')
            head = parts[0].split(); rin = parts[1].split(); b3in = parts[2].split()[1:]
            rout = parts[3].split()[1:]; flags = parts[5].split(); ws = parts[6].split()[1:]
            sp = int(rout[7], 16)
            writes = []
            for x in ws:
                a, s, d = x.split(':'); a = int(a, 16)
                if sp - 64 <= a < sp + 64: continue  # the stack
                writes.append((a, int(s), d))
            key = (head[5], head[9], tuple(rin[:4]), tuple(b3in))
            calls[key].append((tuple(rout), tuple(flags), writes, head[1]))
    return start, mem, calls
def sysram(mem):
    out = {}
    for base, row in mem.items():
        for i, b in enumerate(row):
            a = base + i
            if 0x6c00 <= a < 0x7000: out[a] = b
    return out
ref, new = sys.argv[1], sys.argv[2]
tot = collections.Counter(); bad = collections.defaultdict(list)
for f in sorted(os.listdir(ref)):
    if not os.path.exists(os.path.join(new, f)): tot['missing'] += 1; continue
    rs, rm, rc = parse(os.path.join(ref, f)); ns, nm, nc = parse(os.path.join(new, f))
    if not rs: continue
    tot['games'] += 1
    if not ns: bad[f].append('never reached the cartridge'); continue
    if rs[2] != ns[2]: bad[f].append('starts at %s, not %s' % (ns[2], rs[2]))
    a, b = sysram(rm), sysram(nm)
    diff = [k for k in sorted(set(a) | set(b)) if a.get(k, '00') != b.get(k, '00')]
    if diff: bad[f].append('system RAM differs at start: %d bytes, first %s' % (len(diff), ' '.join('%04x' % k for k in diff[:8])))
    for key, rl in rc.items():
        nl = nc.get(key)
        tot['call kinds'] += 1
        if not nl: tot['not reached with same inputs'] += 1; continue
        r, n = rl[0], nl[0]
        what = []
        if r[0][:4] != n[0][:4]: what.append('registers out %s vs %s' % (' '.join(n[0][:4]), ' '.join(r[0][:4])))
        if r[1] != n[1]: what.append('flags %s vs %s' % (' '.join(n[1]), ' '.join(r[1])))
        rw = r[2]; nw = n[2]
        font = any(0xa000 <= a < 0xc000 for a, _, _ in rw) and len(rw) > 40
        if font: rw = sorted(set(a for a, _, _ in rw)); nw = sorted(set(a for a, _, _ in nw))
        if sorted(rw) != sorted(nw): what.append('writes differ (%d vs %d)' % (len(nw), len(rw)))
        if what: tot['differ'] += 1; bad[f].append('call from %s rw3 %s: %s' % (key[0], key[1], '; '.join(what)))
        else: tot['same'] += 1
for f in sorted(bad):
    print(f); [print('   ', x) for x in bad[f][:12]]
print(dict(tot))
