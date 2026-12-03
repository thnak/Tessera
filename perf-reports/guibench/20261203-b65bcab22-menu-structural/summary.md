# guibench perf report: menu-structural

Commit b65bcab226f8395d536e86515c8107b2c900a29e (dirty), 2026-12-03T01:06:01Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) CPU E5-2680 v4 @ 2.40GHz (28 logical CPUs), kernel 7.0.0-44-generic, perf version 7.0.14.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. b65bcab2 plus a throwaway patch: the export menu is rendered conditionally ({info.menu && ...}) so opening it inserts and removing it deletes nodes; nothing else changed

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| menu | 14 | 243.9 | 224.8 | 500 | 799 | 1.60 | 0.64 | 5.21 | 39.9 | 0.45 | 1169 |

Top self symbols by cycles (percent of UI-thread samples):

- **menu**: 4.06% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 3.61% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 3.52% tessera::ui::style::layout_digest(tessera::ui::style::ComputedStyle co; 3.49% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 3.36% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
