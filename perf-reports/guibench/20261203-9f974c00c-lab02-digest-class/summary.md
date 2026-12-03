# guibench perf report: lab02-digest-class

Commit 9f974c00cec175bab0eb42c0f94ac9b4df7421af, 2026-12-03T02:53:54Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-4ubuntu4) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) Silver 4208 CPU @ 2.10GHz (16 logical CPUs), kernel 6.17.0-41-generic, perf version 6.17.13.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. lab-02 (Xeon Silver 4208, shared box, 8 cores pinned); branch tree, show/hide by class

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| menu | 83 | 27.0 | 11.2 | 49 | 42 | 0.86 | 5.78 | 8.44 | - | 1.87 | 1 |
| compare | 82 | 28.5 | 12.6 | 51 | 50 | 0.98 | 4.76 | 7.85 | - | 1.60 | 1 |
| filter | 12 | 381.0 | 363.0 | 892 | 762 | 0.85 | 0.51 | 11.22 | - | 3.57 | 920 |
| sort | 12 | 332.1 | 311.7 | 801 | 702 | 0.88 | 0.48 | 13.29 | - | 5.23 | 1201 |

Top self symbols by cycles (percent of UI-thread samples):

- **menu**: 14.32% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 11.98% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 7.53% __memmove_evex_unaligned_erms; 4.45% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay; 4.30% tessera::ui::UpdateScheduler::tick(double)
- **compare**: 13.74% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 11.61% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 7.35% __memmove_evex_unaligned_erms; 4.18% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay; 4.16% tessera::ui::UpdateScheduler::tick(double)
- **filter**: 9.41% tessera::ui::Node::remove_child(tessera::ui::Node const&); 4.28% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 4.04% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 3.81% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node; 3.43% _int_malloc
- **sort**: 15.04% tessera::ui::Node::remove_child(tessera::ui::Node const&); 5.10% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 4.71% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 4.64% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node; 3.62% tessera::ui::paint::(anonymous namespace)::sync_node(tessera::ui::Node

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
