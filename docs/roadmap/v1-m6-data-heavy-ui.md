# V1-M6 Data-heavy UI ([milestone 6](https://github.com/thnak/Tessera/milestone/6)) — Big Step E

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

Acceptance: a streaming dashboard at target frame rate with deterministic goldens.

- [x] Fixed-timestep clock + time scale — `include/tessera/runtime/fixed_step.hpp`.
- [x] #182: Zero-allocation ring buffers for chart series — allocation-counting test —
      `include/tessera/ui/chart/chart_series.hpp` (`ChartSample{double,float}` + fixed-capacity
      `ChartSeriesRing`: overwrite-oldest, logical oldest→newest, two-span renderer view, strictly
      increasing timestamps, `noexcept` and allocation-free after construction),
      `docs/specs/chart-series-v1.md` (capacity/overwrite/wrap/iteration/threading contract),
      tests `chart_series_ring` (`chart_series_ring_tests.cpp` semantics +
      `chart_series_ring_allocation.cpp` replaced-global-`operator new` zero-allocation proof across
      five wrap-arounds).
- [x] #183: Retained/immediate hybrid chart nodes with damage rects; frame-budget metrics in the overlay.
- [x] #184: Streaming dashboard sample under sustained load with deterministic goldens. Evidence:
      `samples/stream_dashboard/` (four chart panels on a scripted integer load, work meter, shared
      damage -> redraw plan path, `stream_dashboard` CLI reporting frame-budget overruns),
      `docs/specs/chart-node-v1.md` section 11, ctest `stream_dashboard_golden` (bit-exact CPU-rasterizer
      goldens `tests/golden/baseline/stream_dashboard/`, damage-only repaint == full paint over 900
      frames, budget accounting) and `stream_dashboard_allocation` (zero allocations after the rings wrap).
- [x] #233: `DataStore::set/update` push entry for app-fed data —
      `include/tessera/runtime/data_store.hpp`, `src/runtime/data_store_core.cpp` (per-key version +
      fetch epoch, CompletionQueue tick notification, bounded LRU), `docs/specs/async-data-v1.md`
      §8/§8.1 + G-21, test `data_store` (notification/coalescing, last-write-wins, push over an
      in-flight fetch, eviction).
