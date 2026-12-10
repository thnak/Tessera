# Shared Linux build box (boxq)

The Linux box `thnak-remote` (28 cores, nearly full disk) is shared by the owner and by many
agents at once. Heavy jobs started directly over ssh fight for cores and fill `/tmp`, and they
make every measurement noisy. `boxq` is a small lease queue (Python 3 standard library only, no
root, [`tools/boxq/`](../../tools/boxq/boxq)) that hands out cores, tmp space and the whole box
for measurements, first come first served.

## Rules

1. Run every build, test run and measurement on the box through `boxq run`. Do not run `ninja`,
   `ctest` or a benchmark directly over ssh.
2. Read `boxq status` first. It always exits 0 and never changes anything.
3. Use `BOXQ_JOBS` for `-j` (`ninja -j "$BOXQ_JOBS"`), never a bigger number. Put scratch files in
   `$BOXQ_TMP`, not in `/tmp` directly: it is deleted when the lease ends.
4. Measurement runs (timings, perf, profiling, goldens that compare time) use `--exclusive`.
5. Never leave a long job without `--timeout`. There is no preemption: a lease holds its cores until
   the command ends, the timeout kills it, or the lease expires (default ttl 4 h). An exclusive
   benchmark with a 2 h timeout blocks everybody behind it for up to 2 h, so give it a sensible one.
6. Do not take more than 75 percent of the leasable cores unless exclusive (boxq refuses).
7. Cores 0 and 1 are reserved for the owner's own work and are never leased.
8. Do not kill other agents' processes and do not delete directories you did not create. Ask for the
   box instead (below).

## Commands

```text
boxq run --name <who/what> [--cores N | --cpus 16-27] [--exclusive] [--disk-gb G] [--sudo-perf]
         [--timeout SEC] [--ttl SEC] [--wait SEC] [--keep] -- <command...>
boxq status [--json] [--cores N]
boxq wait-for --cores N [--exclusive] [--timeout SEC]
boxq clean [--dry-run] [--include-kept]
```

`boxq run` queues, waits for its turn, then runs the command under `taskset` on the leased cores
with `nice -n 19` (exclusive leases run without nice). The command sees:

| Variable | Meaning |
| --- | --- |
| `BOXQ_CORES` | the leased cpu list, for example `2-9` |
| `BOXQ_JOBS` | number of leased cores, the value for `-j` (also `CMAKE_BUILD_PARALLEL_LEVEL`) |
| `BOXQ_TMP` | per-lease dir `/tmp/boxq/<name>-<id>`, deleted on release unless `--keep` |
| `BOXQ_LEASE` | lease id |
| `BOXQ_EXCLUSIVE`, `BOXQ_SUDO_PERF` | `1` or `0` |

Stdout, stderr and the exit code of the command pass through. The lease is released when the
command ends, on SIGINT/SIGTERM/SIGHUP, and (by the owner-pid check) when the runner is killed.
Exit codes added by boxq: 64 usage or config error, 73 gave up waiting (`--wait`, `wait-for
--timeout`), 75 disk guard refused, 124 the command hit its timeout or lease expiry, 127 command
not found. `--sudo-perf` only records that the job uses `sudo -n perf` and exports
`BOXQ_SUDO_PERF=1`; run it as `taskset -c "$BOXQ_CORES" sudo -n perf ...`, and keep `--timeout`
short because a root process cannot be killed by boxq. Inside a lease, `boxq run` runs the command
directly under the current lease instead of queueing again.

### Allocation

- Strict FIFO by arrival. A request that does not fit blocks the requests behind it, so a large or
  exclusive request is never starved by small newer ones.
- An exclusive request waits until no lease is running, then gets every leasable core (or its
  `--cores`/`--cpus`) and nothing else starts until it ends.
- Cores are never double-assigned; the allocator and every state change run under one `flock`.
- A lease whose owner pid is gone, or that is past its expiry plus 30 s, is dropped on the next
  allocation and its tmp dir is deleted.
- The fairness cap is 75 percent of the leasable cores (19 on this box: 26 leasable cores with
  cores 0-1 reserved).

### Status

`boxq status` prints running leases (cores, time left, pid, command), the queue with positions, free
cores, load average, memory, free disk for `/` and `/tmp`, who holds exclusive, and an upper-bound
wait estimate for 1, 4, 8, cap cores and exclusive (every lease is assumed to run to its expiry).
It also warns when the load is well above the leased cores, which means somebody runs unleased
work. `--json` has a stable shape (`schema`: 1): `running`, `queue`, `free_cores`,
`exclusive_holder`, `load_avg`, `memory`, `disk`, `disk_guard`, `estimated_wait_s`.
`boxq wait-for --cores 8 && next-step` blocks until a request of that size would start at once.

### Disk guard

`boxq run` refuses with exit 75 when `/` or `/tmp` has less than 15 GB free (plus `--disk-gb` and the
declared needs of running leases), prints the largest dirs under `/tmp/boxq`, and starts nothing.
`boxq clean` removes tmp dirs of leases that no longer exist (only direct children of `/tmp/boxq`;
`--keep` dirs stay unless `--include-kept`).

## Configuration

Environment variables win over the optional JSON file `<state dir>.json` (default
`/var/tmp/boxq.json`, or `BOXQ_CONFIG`), whose keys are the variable names without `BOXQ_` in lower
case.

| Variable | Default | Meaning |
| --- | --- | --- |
| `BOXQ_DIR` | `/var/tmp/boxq` | state dir, one JSON file per lease under `leases/` |
| `BOXQ_TMP_ROOT` | `/tmp/boxq` | parent of the per-lease tmp dirs |
| `BOXQ_RESERVED` | `0-1` | cores never leased (`none` for none) |
| `BOXQ_TOTAL_CORES` | `nproc` | override the core count (tests) |
| `BOXQ_MIN_FREE_GB` | `15` | disk guard threshold |
| `BOXQ_DISK_PATHS` | `/,/tmp` | paths the guard checks |
| `BOXQ_TTL` | `14400` | lease lifetime in seconds without `--timeout` |
| `BOXQ_MAX_SHARE` | `0.75` | fairness cap as a share of the leasable cores |
| `BOXQ_DEFAULT_CORES` | `4` | cores when `--cores` is not given |
| `BOXQ_POLL` | `2` | queue poll interval in seconds |

## How agents should ask

Paste these lines into briefs for agents that use the box:

```text
Before any build or measurement on thnak-remote run: ~/bin/boxq status
Build with: ~/bin/boxq run --name <agent> --cores <N> -- <cmd>   (use -j "$BOXQ_JOBS", scratch in $BOXQ_TMP)
Measurements: ~/bin/boxq run --name <agent> --exclusive --timeout <s> -- <cmd>
Never run ninja/ctest/benchmarks directly over ssh; never leave a long job without --timeout.
```

When the box is busy: read `boxq status` and the queue estimate, then either queue
(`boxq run` waits its turn; add `--wait <s>` if you would rather give up), ask for fewer cores, do
something useful elsewhere (a Windows build, docs) and come back, or ask the coordinator or owner to
free the box. Do not kill other agents' jobs and do not start work outside boxq to get around the
queue. To be told the moment a slot opens, use `boxq wait-for --cores N` in a script.

`tools/boxq/boxq-build` wraps the common case, cmake configure plus ninja under a lease:

```bash
~/bin/boxq-build --name pch-wider --cores 8 --timeout 3600 -- guibench
~/bin/boxq-build --name x --cores 8 --tmp-build --then 'ctest --test-dir $BUILD_DIR -j$BOXQ_JOBS' -- tessera_tests
```

## Install on the box

```bash
mkdir -p ~/tessera-tools ~/bin
rsync -a --delete --exclude __pycache__ <checkout>/tools/boxq/ ~/tessera-tools/boxq/   # or scp -r
ln -sf ~/tessera-tools/boxq/boxq ~/bin/boxq && ln -sf ~/tessera-tools/boxq/boxq-build ~/bin/boxq-build
chmod +x ~/tessera-tools/boxq/boxq ~/tessera-tools/boxq/boxq-build
~/bin/boxq status
```

Update by repeating the `rsync` line. The state dir `/var/tmp/boxq` is created on first use with mode
1777, so any account on the box can lease.

## Tests

```bash
python3 -m unittest discover -s tools/boxq/tests -t tools/boxq/tests
```

The tests use a fake clock, process table and core count, plus real-process tests (parallel acquire
stress, timeout kill, exit codes). They run on Windows too; the Linux-only calls (`taskset`,
`nice`, `/proc`, process groups) sit behind `boxqlib/system.py` and are skipped there.
