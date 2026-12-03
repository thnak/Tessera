# guibench perf report: live-structural

Commit b65bcab226f8395d536e86515c8107b2c900a29e (dirty), 2026-12-03T01:32:43Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) CPU E5-2680 v4 @ 2.40GHz (28 logical CPUs), kernel 7.0.0-44-generic, perf version 7.0.14.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. b65bcab2 plus a throwaway 'live' bench scenario (toggle_live each iteration, bench-live.patch); label live-structural also renders the spinner conditionally (structural-spinner.patch)

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| live | 15 | 245.1 | 225.7 | 507 | 803 | 1.58 | 0.64 | 5.32 | 39.8 | 0.48 | 1245 |

Top self symbols by cycles (percent of UI-thread samples):

- **live**: 4.61% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 3.56% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 3.55% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 3.41% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 3.30% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
