#!/usr/bin/env python3
"""Fold and symbolise a heap.c dump (see heap.c).

usage: report.py RUN.heap [TOP] [--live]   (--live: rank by live bytes, for a SIGUSR1 snapshot)

Prints the peak live heap, the per-stack peaks grouped by the first tessera:: or yoga frame (peaks are
per stack and need not coincide in time, so the sum can exceed the real peak), and the top stacks.
Needs addr2line; the executable named in the dump must still exist at the same path.
"""
import sys, subprocess, collections, re
live_mode = '--live' in sys.argv
args = [a for a in sys.argv if a != '--live']
path = args[1]; topn = int(args[2]) if len(args) > 2 else 25
METRIC = 0 if live_mode else 4   # per-stack live bytes now, or the per-stack peak
base = 0; exe = ''; stacks = []; peak = live = 0
for line in open(path):
    t = line.split()
    if t[0] == 'BASE': base = int(t[1], 16); exe = t[2]
    elif t[0] == 'PEAK': peak = int(t[1]); live = int(t[3])
    elif t[0] == 'S':
        v = list(map(int, t[1:6])); fr = [int(x, 16) for x in t[6:]]
        stacks.append((v, fr))
addrs = sorted({f - base for _, fr in stacks for f in fr if 0 <= f - base < 0x4000000})
res = {}
CH = 4000
for i in range(0, len(addrs), CH):
    chunk = addrs[i:i+CH]
    out = subprocess.run(['addr2line', '-f', '-C', '-i', '-p', '-e', exe] + ['0x%x' % (a - 1) for a in chunk], capture_output=True, text=True).stdout.split('\n')
    # -p -i: each address -> lines; inlined lines start with '(inlined by)'
    cur = None
    k = 0
    for ln in out:
        if not ln: continue
        if ln.startswith(' (inlined by) ') or ln.startswith('(inlined by)'):
            res[cur].append(ln.split('(inlined by)')[1].strip().split(' at ')[0])
        else:
            if k >= len(chunk): break
            cur = chunk[k]; k += 1
            res[cur] = [ln.split(' at ')[0]]
def names(fr):
    out = []
    for f in fr:
        a = f - base
        if a in res:
            for n in res[a]:
                n = re.sub(r'\(.*', '', n) if not n.startswith('operator') else n
                out.append(n[:90])
    return out
def first_tessera(fr):
    for n in names(fr):
        if 'tessera::' in n or 'facebook::yoga' in n:
            return n
    return '(none)'
agg = collections.defaultdict(lambda: [0, 0, 0, 0])
for v, fr in stacks:
    key = first_tessera(fr)
    a = agg[key]; a[0] += v[METRIC]; a[1] += v[2]; a[2] += v[3]; a[3] += v[0]
print('PEAK live total %.1f MB, live at exit %.1f MB' % (peak/1e6, live/1e6))
print('--- by first tessera::/yoga frame: peak_MB(sum of per-stack peaks) total_alloc_MB allocs live_at_exit_MB')
for k, a in sorted(agg.items(), key=lambda kv: -kv[1][0])[:topn]:
    print('%8.2f %9.2f %9d %8.2f  %s' % (a[0]/1e6, a[1]/1e6, a[2], a[3]/1e6, k))
print('--- top stacks by peak')
for v, fr in sorted(stacks, key=lambda s: -s[0][METRIC])[:12]:
    ns = [n for n in names(fr)][:7]
    print('%8.2f MB  %7d allocs (avg %d B): %s' % (v[METRIC]/1e6, v[3], v[2]//max(v[3],1), ' < '.join(ns)))
