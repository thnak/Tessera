# SPDX-License-Identifier: MIT
"""Command line: run, status, wait-for, clean."""

from __future__ import annotations

import argparse
import json
import os
import sys
from typing import List, Optional

from . import __version__
from .alloc import validate_request
from .config import (EXIT_DISK, EXIT_QUEUE_TIMEOUT, EXIT_USAGE, Config, ConfigError, load_config,
                     parse_cpulist)
from .guard import disk_problems, refusal_message
from .lease import Lease
from .runner import execute
from .status import gather, render, would_start_now
from .store import Store, clean_orphans
from .system import System

USAGE = "boxq run --name WHO [--cores N | --cpus 16-27] [--exclusive] ... -- COMMAND ARGS"


def _parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="boxq", description="Lease queue for the shared build box.")
    p.add_argument("--version", action="version", version=__version__)
    sub = p.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run", help="lease cores, run a command, release", usage=USAGE)
    r.add_argument("--name", required=True, help="who/what, shown in status and the tmp dir name")
    g = r.add_mutually_exclusive_group()
    g.add_argument("--cores", type=int, help="number of cores (default BOXQ_DEFAULT_CORES)")
    g.add_argument("--cpus", help="explicit cpu list, e.g. 16-27")
    r.add_argument("--exclusive", action="store_true", help="whole box, nothing else runs")
    r.add_argument("--disk-gb", type=float, default=0.0, help="free space this job will need")
    r.add_argument("--sudo-perf", action="store_true", help="job uses sudo perf (BOXQ_SUDO_PERF=1)")
    r.add_argument("--timeout", type=int, help="kill the command after SEC (always set it)")
    r.add_argument("--ttl", type=int, help="lease lifetime in SEC when no --timeout (default 4h)")
    r.add_argument("--wait", type=float, help="give up queueing after SEC (exit 73)")
    r.add_argument("--keep", action="store_true", help="keep the BOXQ_TMP dir after release")
    w = sub.add_parser("wait-for", help="block until a request would start now")
    w.add_argument("--cores", type=int, default=None)
    w.add_argument("--exclusive", action="store_true")
    w.add_argument("--timeout", type=float, help="give up after SEC (exit 73)")
    s = sub.add_parser("status", help="show leases, queue, free cores, load, disk (exit 0 always)")
    s.add_argument("--json", action="store_true")
    s.add_argument("--cores", type=int, help="also estimate the wait for this many cores")
    c = sub.add_parser("clean", help="remove tmp dirs of leases that no longer exist")
    c.add_argument("--dry-run", action="store_true")
    c.add_argument("--include-kept", action="store_true", help="also remove --keep dirs")
    return p


def _split(argv: List[str]):
    if "--" in argv:
        i = argv.index("--")
        return argv[:i], argv[i + 1 :]
    return argv, []


def _make_lease(cfg: Config, system, args, command: List[str]) -> Lease:
    cpus = parse_cpulist(args.cpus) if args.cpus else []
    n = validate_request(cfg, args.cores, cpus, args.exclusive)
    pid = os.getpid()
    return Lease(
        id="", seq=0, name=args.name, pid=pid, pid_token=system.pid_token(pid), command=command,
        want_cores=n, exclusive=args.exclusive, cpus=cpus, disk_gb=args.disk_gb,
        sudo_perf=args.sudo_perf, ttl=args.ttl or cfg.ttl, timeout=args.timeout, keep=args.keep,
    )


def cmd_run(cfg, system, args, command) -> int:
    if not command:
        sys.stderr.write("boxq run: no command after --\nusage: " + USAGE + "\n")
        return EXIT_USAGE
    if os.environ.get("BOXQ_LEASE"):
        sys.stderr.write(f"boxq: already inside lease {os.environ['BOXQ_LEASE']}, running directly\n")
        os.execvp(command[0], command)
    store = Store(cfg, system)
    lease = _make_lease(cfg, system, args, command)
    problems = disk_problems(cfg, system, store.read_all(), lease.disk_gb)
    if problems:
        sys.stderr.write(refusal_message(cfg, problems) + "\n")
        return EXIT_DISK
    lease = store.enqueue(lease)
    return execute(cfg, system, store, lease, args.wait)


def cmd_wait_for(cfg, system, args) -> int:
    store = Store(cfg, system)
    n = validate_request(cfg, args.cores, [], args.exclusive)
    start = system.now()
    while not would_start_now(cfg, system, store, n, args.exclusive):
        if args.timeout and system.now() - start > args.timeout:
            return EXIT_QUEUE_TIMEOUT
        system.sleep(cfg.poll)
    return 0


def cmd_status(cfg, system, args) -> int:
    data = gather(cfg, system, Store(cfg, system), args.cores)
    print(json.dumps(data, indent=1, sort_keys=True) if args.json else render(data))
    return 0


def cmd_clean(cfg, system, args) -> int:
    removed = clean_orphans(Store(cfg, system), args.include_kept, args.dry_run)
    verb = "would remove" if args.dry_run else "removed"
    for path in removed:
        print(f"{verb} {path}")
    print(f"{verb} {len(removed)} dirs")
    return 0


def main(argv: Optional[List[str]] = None, system: Optional[System] = None) -> int:
    argv = list(sys.argv[1:] if argv is None else argv)
    head, command = _split(argv)
    args = _parser().parse_args(head)
    system = system or System()
    try:
        cfg = load_config(os.environ, system.total_cores())
        if args.cmd == "run":
            return cmd_run(cfg, system, args, command)
        if args.cmd == "wait-for":
            return cmd_wait_for(cfg, system, args)
        if args.cmd == "clean":
            return cmd_clean(cfg, system, args)
        return cmd_status(cfg, system, args)
    except ConfigError as e:
        sys.stderr.write(f"boxq: {e}\n")
        return 0 if args.cmd == "status" else EXIT_USAGE
    except Exception as e:  # status must always answer so agents can read it first
        if args.cmd != "status":
            raise
        print(f"boxq status unavailable: {e}")
        return 0
