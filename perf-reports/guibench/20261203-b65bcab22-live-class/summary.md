# guibench perf report: live-class

Commit b65bcab226f8395d536e86515c8107b2c900a29e (dirty), 2026-12-03T01:30:51Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) CPU E5-2680 v4 @ 2.40GHz (28 logical CPUs), kernel 7.0.0-44-generic, perf version 7.0.14.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. b65bcab2 plus a throwaway 'live' bench scenario (toggle_live each iteration, bench-live.patch); label live-structural also renders the spinner conditionally (structural-spinner.patch)

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| live | 53 | 52.1 | 36.0 | 54 | 78 | 1.45 | 2.89 | 6.18 | 40.6 | 1.24 | 2 |

Top self symbols by cycles (percent of UI-thread samples):

- **live**: 10.75% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 7.42% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 5.70% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 5.65% tessera::ui::a11y::(anonymous namespace)::last_modal(tessera::ui::Node; 3.73% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
