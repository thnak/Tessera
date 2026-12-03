# guibench perf report: compare-structural

Commit b65bcab226f8395d536e86515c8107b2c900a29e (dirty), 2026-12-03T01:22:47Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) CPU E5-2680 v4 @ 2.40GHz (28 logical CPUs), kernel 7.0.0-44-generic, perf version 7.0.14.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. b65bcab2 plus a throwaway patch: the previous-period bar of each of the 24 chart slots is rendered conditionally ({compare && ...}), so toggling compare inserts and removes 24 nodes; nothing else changed

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| compare | 15 | 242.5 | 222.8 | 500 | 805 | 1.61 | 0.62 | 5.22 | 37.7 | 0.46 | 1169 |

Top self symbols by cycles (percent of UI-thread samples):

- **compare**: 4.18% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 4.04% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 3.73% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 3.56% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 3.30% tessera::ui::style::layout_digest(tessera::ui::style::ComputedStyle co

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
