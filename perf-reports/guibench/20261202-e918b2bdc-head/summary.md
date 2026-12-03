# guibench perf report: head

Commit e918b2bdc, 2026-12-02T16:47:07Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) CPU E5-2680 v4 @ 2.40GHz (28 logical CPUs), kernel 7.0.0-44-generic, perf version 7.0.14.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. guibench-perf HEAD: shape cache, sweep skip, hashed list reconcile, show/hide by class.

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| menu | 62 | 40.0 | 23.8 | 42 | 52 | 1.25 | 4.53 | 7.04 | 45.1 | 1.74 | 1 |
| compare | 59 | 43.9 | 27.7 | 46 | 63 | 1.35 | 3.65 | 6.34 | 44.5 | 1.48 | 1 |
| filter | 12 | 277.7 | 257.0 | 642 | 989 | 1.54 | 0.58 | 6.76 | 22.3 | 1.66 | 914 |
| sort | 13 | 280.4 | 264.9 | 618 | 960 | 1.55 | 0.59 | 7.44 | 19.3 | 2.40 | 1329 |
| search | 12 | 377.8 | 361.9 | 681 | 1199 | 1.76 | 0.46 | 4.92 | 21.8 | 1.24 | 395 |
| page-messages | 12 | 412.7 | 394.8 | 1064 | 1719 | 1.62 | 0.46 | 3.88 | 29.5 | 0.51 | 172 |
| hover | 89 | 21.9 | 6.0 | 20 | 33 | 1.65 | 0.68 | 4.71 | 15.2 | 1.93 | 1 |

Top self symbols by cycles (percent of UI-thread samples):

- **menu**: 13.12% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 9.06% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 8.05% tessera::ui::a11y::(anonymous namespace)::last_modal(tessera::ui::Node; 4.72% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay; 3.53% 0x00000000001a07c7
- **compare**: 11.96% void std::__introsort_loop<__gnu_cxx::__normal_iterator<tessera::ui::l; 7.70% tessera::ui::a11y::(anonymous namespace)::last_modal(tessera::ui::Node; 7.62% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 4.33% tessera::ui::layout::LayoutReadModel::publish(tessera::ui::layout::Lay; 3.41% 0x00000000001a07c7
- **filter**: 4.58% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.26% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 3.00% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 2.68% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 2.64% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<
- **sort**: 6.97% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.34% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 3.25% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 3.10% tessera::ui::style::layout_digest(tessera::ui::style::ComputedStyle co; 2.89% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co
- **search**: 3.61% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.33% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<; 2.54% 0x00000000000b3cb8; 2.42% tessera::ui::style::(anonymous namespace)::hash_name(std::basic_string; 2.03% std::_Hashtable<unsigned long, std::pair<unsigned long const, tessera:
- **page-messages**: 2.88% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<; 2.66% tessera::ui::style::(anonymous namespace)::hash_name(std::basic_string; 2.60% tessera::ui::layout::detail::(anonymous namespace)::sync_node(tessera:; 2.25% tessera::ui::paint::(anonymous namespace)::sync_node(tessera::ui::Node; 2.25% tessera::ui::layout::detail::(anonymous namespace)::forget_subtree(tes
- **hover**: 14.44% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 5.29% 0x00000000001a07c7; 3.89% tessera::ui::style::parse_background_layers(std::basic_string_view<cha; 1.98% 0xffffffff8c6001c4; 1.98% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
