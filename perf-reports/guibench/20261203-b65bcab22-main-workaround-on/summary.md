# guibench perf report: main-workaround-on

Commit b65bcab226f8395d536e86515c8107b2c900a29e, 2026-12-03T00:39:17Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) CPU E5-2680 v4 @ 2.40GHz (28 logical CPUs), kernel 7.0.0-44-generic, perf version 7.0.14.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. main b65bcab2 as merged, show/hide by class (IDIOMS.md), built clean from git archive, no local patches

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| menu | 62 | 39.9 | 23.9 | 42 | 52 | 1.25 | 4.52 | 7.01 | 45.5 | 1.74 | 1 |
| compare | 60 | 44.1 | 27.8 | 46 | 63 | 1.35 | 3.65 | 6.34 | 44.6 | 1.47 | 1 |
| filter | 13 | 279.3 | 258.8 | 654 | 1005 | 1.54 | 0.65 | 6.64 | 22.7 | 1.60 | 1006 |
| sort | 13 | 284.1 | 264.7 | 616 | 959 | 1.56 | 0.61 | 7.42 | 19.6 | 2.47 | 1330 |
| search | 12 | 376.2 | 361.2 | 681 | 1200 | 1.76 | 0.45 | 4.91 | 21.8 | 1.23 | 393 |
| page-messages | 12 | 413.6 | 394.8 | 1070 | 1721 | 1.61 | 0.47 | 3.87 | 29.4 | 0.51 | 166 |
| hover | 87 | 22.0 | 6.1 | 20 | 33 | 1.64 | 0.68 | 4.69 | 17.6 | 1.93 | 1 |

Top self symbols by cycles (percent of UI-thread samples):

- **menu**: 13.19% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 9.58% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 8.45% tessera::ui::a11y::(anonymous namespace)::last_modal(tessera::ui::Node; 4.63% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay; 3.02% tessera::ui::a11y::(anonymous namespace)::aria_value(tessera::ui::Node
- **compare**: 12.12% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 7.57% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 7.35% tessera::ui::a11y::(anonymous namespace)::last_modal(tessera::ui::Node; 4.30% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay; 3.26% tessera::ui::a11y::(anonymous namespace)::aria_value(tessera::ui::Node
- **filter**: 4.27% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.06% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 2.81% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 2.70% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 2.63% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance
- **sort**: 6.65% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.88% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 3.27% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 3.18% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 2.94% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co
- **search**: 3.62% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.27% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<; 2.47% tessera::ui::style::(anonymous namespace)::hash_name(std::basic_string; 2.07% std::_Hashtable<unsigned long, std::pair<unsigned long const, tessera:; 2.05% 0x00000000000b3cb8
- **page-messages**: 2.95% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<; 2.48% tessera::ui::layout::detail::(anonymous namespace)::sync_node(tessera:; 2.41% tessera::ui::paint::(anonymous namespace)::sync_node(tessera::ui::Node; 2.40% tessera::ui::style::(anonymous namespace)::hash_name(std::basic_string; 2.26% std::_Hashtable<unsigned long, std::pair<unsigned long const, tessera:
- **hover**: 14.14% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 5.39% 0x00000000001a07c7; 3.67% tessera::ui::style::parse_background_layers(std::basic_string_view<cha; 2.20% 0xffffffff8c6001c4; 1.71% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
