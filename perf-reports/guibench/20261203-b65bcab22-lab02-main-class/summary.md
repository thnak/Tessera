# guibench perf report: lab02-main-class

Commit b65bcab226f8395d536e86515c8107b2c900a29e, 2026-12-03T02:36:09Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-4ubuntu4) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) Silver 4208 CPU @ 2.10GHz (16 logical CPUs), kernel 6.17.0-41-generic, perf version 6.17.13.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. lab-02 (Xeon Silver 4208, shared box, 8 cores pinned); main tree, show/hide by class

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| menu | 89 | 26.4 | 11.0 | 48 | 42 | 0.88 | 5.78 | 8.64 | - | 1.85 | 1 |
| compare | 85 | 29.1 | 12.9 | 54 | 53 | 0.97 | 4.46 | 7.38 | - | 1.51 | 1 |
| filter | 12 | 411.0 | 390.0 | 923 | 955 | 1.04 | 0.51 | 9.40 | - | 2.89 | 1024 |
| sort | 12 | 366.3 | 345.1 | 860 | 921 | 1.07 | 0.49 | 10.78 | - | 4.00 | 1172 |

Top self symbols by cycles (percent of UI-thread samples):

- **menu**: 13.30% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 12.39% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 7.70% __memmove_evex_unaligned_erms; 4.58% tessera::ui::UpdateScheduler::tick(double); 4.40% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay
- **compare**: 13.48% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 11.32% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 7.49% __memmove_evex_unaligned_erms; 4.39% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay; 4.26% tessera::ui::UpdateScheduler::tick(double)
- **filter**: 8.91% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.93% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 3.58% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 3.53% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node; 3.29% __memcmp_evex_movbe
- **sort**: 14.77% tessera::ui::Node::remove_child(tessera::ui::Node const&); 4.48% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 4.12% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 3.86% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node; 3.48% __memcmp_evex_movbe

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
