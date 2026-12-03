# guibench perf report: lab02-main-menu-structural

Commit b65bcab226f8395d536e86515c8107b2c900a29e (dirty), 2026-12-03T02:45:39Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-4ubuntu4) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) Silver 4208 CPU @ 2.10GHz (16 logical CPUs), kernel 6.17.0-41-generic, perf version 6.17.13.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. lab-02; main tree plus the structural-menu patch (conditional render of the export menu)

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| menu | 13 | 276.8 | 253.9 | 631 | 761 | 1.21 | 0.56 | 5.52 | - | 0.44 | 1311 |

Top self symbols by cycles (percent of UI-thread samples):

- **menu**: 5.73% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 5.11% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 4.84% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node; 4.80% __memcmp_evex_movbe; 3.80% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
