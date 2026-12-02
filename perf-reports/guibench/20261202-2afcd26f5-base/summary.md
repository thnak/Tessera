# guibench perf report: base

Commit 2afcd26f5, 2026-12-02T16:34:30Z, rows 3000, 5 runs per event group. c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0, RelWithDebInfo -fno-omit-frame-pointer -fno-var-tracking -O2 -g -DNDEBUG.
Intel(R) Xeon(R) CPU E5-2680 v4 @ 2.40GHz (28 logical CPUs), kernel 7.0.0-44-generic, perf version 7.0.14.
Scope: UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; worker threads under 'workers'. Base 2afcd26f5 plus bench probes and perf tools (c4fbdfba7, f55ef5839, e1f3cb7bb); framework perf changes and the show/hide sample workaround are off.

Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.
Mcycles, Minstr and page faults are per iteration.

| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| menu | 14 | 246.4 | 227.7 | 512 | 802 | 1.57 | 0.64 | 5.31 | 37.8 | 0.46 | 1178 |
| compare | 15 | 247.4 | 229.1 | 518 | 812 | 1.57 | 0.64 | 5.37 | 35.5 | 0.47 | 1540 |
| filter | 13 | 286.5 | 269.2 | 717 | 1176 | 1.64 | 0.60 | 6.83 | 22.0 | 1.35 | 1000 |
| sort | 12 | 316.2 | 294.0 | 720 | 1204 | 1.67 | 0.69 | 7.66 | 18.8 | 1.87 | 1094 |
| search | 12 | 402.8 | 388.2 | 707 | 1263 | 1.79 | 0.49 | 5.05 | 23.9 | 1.05 | 383 |
| page-messages | 12 | 411.1 | 393.5 | 1083 | 1746 | 1.61 | 0.47 | 4.07 | 28.9 | 0.49 | 155 |
| hover | 87 | 22.7 | 7.1 | 24 | 39 | 1.63 | 0.94 | 5.15 | 13.6 | 1.67 | 1 |

Top self symbols by cycles (percent of UI-thread samples):

- **menu**: 4.01% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 3.86% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 3.82% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node; 3.76% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 3.36% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No
- **compare**: 4.23% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 4.09% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 3.74% tessera::ui::frame::DiffingStyleProvider::resolve(tessera::ui::Node co; 3.39% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 3.33% tessera::ui::style::(anonymous namespace)::sync_node(tessera::ui::Node
- **filter**: 4.23% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.63% guibench::gen::AppBase<guibench::App>::apply_list_72(tessera::ui::Node; 2.70% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No; 2.50% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<; 2.45% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:
- **sort**: 6.44% tessera::ui::Node::remove_child(tessera::ui::Node const&); 4.80% guibench::gen::AppBase<guibench::App>::apply_list_72(tessera::ui::Node; 3.35% tessera::ui::style::ComputedStyle::Properties::const_iterator::advance; 3.10% tessera::ui::animation::StyleBridge::sync_node(tessera::ui::animation:; 2.81% tessera::app::(anonymous namespace)::fill_layout_input(tessera::ui::No
- **search**: 3.49% tessera::ui::Node::remove_child(tessera::ui::Node const&); 3.12% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<; 2.40% tessera::ui::style::(anonymous namespace)::hash_name(std::basic_string; 1.97% tessera::ui::paint::(anonymous namespace)::sync_node(tessera::ui::Node; 1.94% 0x00000000000b3cb8
- **page-messages**: 3.04% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<; 2.71% tessera::ui::layout::detail::(anonymous namespace)::sync_node(tessera:; 2.59% tessera::ui::paint::(anonymous namespace)::sync_node(tessera::ui::Node; 2.14% tessera::ui::style::(anonymous namespace)::hash_name(std::basic_string; 2.06% tessera::ui::layout::detail::(anonymous namespace)::forget_subtree(tes
- **hover**: 13.49% tessera::ui::paint::(anonymous namespace)::paint_node_body(tessera::ui; 5.06% 0x00000000001a07c7; 4.07% tessera::ui::style::parse_background_layers(std::basic_string_view<cha; 2.19% 0xffffffff8c6001c4; 1.73% tessera::ui::style::(anonymous namespace)::lower_bound_in(std::vector<

Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json.
