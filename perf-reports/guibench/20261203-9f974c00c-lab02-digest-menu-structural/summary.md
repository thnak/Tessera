# guibench perf report: lab02-digest-menu-structural

Commit 9f974c00cec175bab0eb42c0f94ac9b4df7421af (dirty), 2026-12-03T03:02:56Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-4ubuntu4) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) Silver 4208 CPU @ 2.10GHz (16 logical CPUs), kernel 6.17.0-41-generic, perf version 6.17.13.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. lab-02; branch tree plus the structural-menu patch (conditional render of the export menu)

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| menu | 15 | 248.9 | 228.8 | 554 | 542 | 0.98 | 0.58 | 6.85 | - | 0.63 | 1383 |

Top self symbols by cycles (percent of UI-thread samples):

- **menu**: 6.28% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 6.11% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 5.76% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node; 4.20% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 3.97% tessera::ui::paint::(anonymous namespace)::sync_node(tessera::ui::Node

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
