#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fold and symbolise the stacks written by sampler.c: self and inclusive percent per function."""
import argparse
import collections
import subprocess
import sys


def short(text):
    """Drop the template argument noise so one function reads on one line."""
    return text.replace("std::__cxx11::", "std::").replace("(anonymous namespace)::", "")


def symbolise(module, offsets):
    """Return {offset: [innermost function, ..., outermost function]} (addr2line -i expands inlining)."""
    ordered = sorted(offsets)
    chains = {}
    try:
        out = subprocess.run(
            ["addr2line", "-a", "-f", "-C", "-i", "-p", "-e", module] + ["0x%x" % o for o in ordered],
            capture_output=True, text=True, check=False).stdout.splitlines()
    except OSError:
        out = []
    current = None
    for line in out:
        if line.startswith("0x") and ": " in line:
            head, _, rest = line.partition(": ")
            current = int(head, 16)
            chains[current] = [short(rest.split(" at ")[0].strip())]
        elif current is not None and line.strip().startswith("(inlined by)"):
            chains[current].append(short(line.split("(inlined by)")[1].split(" at ")[0].strip()))
    return {o: chains.get(o) or ["%s+%x" % (module, o)] for o in ordered}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("samples")
    ap.add_argument("--top", type=int, default=30)
    ap.add_argument("--depth", type=int, default=64, help="frames per stack to count as inclusive")
    ap.add_argument("--under", help="only stacks that contain a function whose name has this substring")
    ap.add_argument("--callers", help="for samples charged to a function with this substring, list the nearest tessera:: or facebook:: callers")
    ap.add_argument("--skip", type=int, default=2, help="signal-handler frames to drop")
    args = ap.parse_args()

    stacks = []
    wanted = collections.defaultdict(set)
    for line in open(args.samples):
        frames = []
        for token in line.split()[args.skip:args.skip + args.depth]:
            module, _, offset = token.rpartition("+")
            frames.append((module, int(offset, 16)))
            wanted[module].add(int(offset, 16))
        if frames:
            stacks.append(frames)
    names = {m: symbolise(m, offs) for m, offs in wanted.items()}

    def chain(frame):
        return names[frame[0]].get(frame[1], ["?"])

    if args.under:
        stacks = [s for s in stacks if any(args.under in fn for f in s for fn in chain(f))]

    libc_samples = 0
    self_count = collections.Counter()
    incl_count = collections.Counter()
    for frames in stacks:
        # A sample inside libc (malloc, memcpy) is charged to the nearest caller in the executable,
        # because libc is stripped and its symbols would all collapse onto one wrong name.
        exe = frames[-1][0]
        owner = next((f for f in frames if f[0] == exe), frames[0])
        self_count[chain(owner)[0]] += 1
        if frames[0][0] != exe:
            libc_samples += 1
        seen = set()
        for frame in frames:
            seen.update(chain(frame))
        for fn in seen:
            incl_count[fn] += 1
    if args.callers:
        callers = collections.Counter()
        for frames in stacks:
            exe = frames[-1][0]
            idx = next((i for i, f in enumerate(frames) if f[0] == exe), 0)
            if args.callers not in chain(frames[idx])[0]:
                continue
            caller = "?"
            for f in frames[idx:]:
                hit = next((fn for fn in chain(f) if fn.startswith(("tessera::", "facebook::"))), None)
                if hit:
                    caller = hit
                    break
            callers[caller] += 1
        print("samples: %d" % len(stacks))
        for fn, n in callers.most_common(args.top):
            print("%6.1f%% %s" % (100.0 * n / len(stacks), fn[:150]))
        return 0
    total = len(stacks)
    print("samples: %d (%.1f%% inside shared libraries, charged to their caller below)" %
          (total, 100.0 * libc_samples / max(total, 1)))
    print("\n%-7s %s" % ("self%", "function"))
    for fn, n in self_count.most_common(args.top):
        print("%6.1f%% %s" % (100.0 * n / total, fn[:150]))
    print("\n%-7s %s" % ("incl%", "function"))
    for fn, n in incl_count.most_common(args.top * 2):
        print("%6.1f%% %s" % (100.0 * n / total, fn[:150]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
