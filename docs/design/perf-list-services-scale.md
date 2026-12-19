# List churn and background-service scale

Phase 1 evidence gates P2 (large-list churn, issue #1450) and P12 (background services) from
[`performance-audit-2026-12.md`](performance-audit-2026-12.md). Two probes, both deterministic in
their counted rows and trend-only in their wall times:

- `tests/benchmarks/memory/list_churn_probe.cpp` (+ `list_churn_scene.hpp`), CTest `list_churn`.
- `tests/benchmarks/cpu/service_scale_probe.cpp`, CTest `service_scale`.

Both are registered `LABELS uninstrumented_baseline SKIP_RETURN_CODE 77` and exit 77 in a Debug
build, the `cpu_benchmark` rule: the numbers are uninstrumented Release numbers and a Debug build
is a different claim. Allocation counts come from the replaced global `operator new` of
`frame_alloc_probe`/`alloc_per_frame_tests`, switched on only around the measured region. Nothing
here asserts a wall-time bound.

## Machine

Linux devserver (Xeon E5-2680 v4, 28 threads), GCC 15.2.0, Release (`-O3`, mold linker), numbers
recorded 2026-12-12. Wall times are medians over 9 repeats per row (3 with `--quick`); treat them
as orders of magnitude, not budgets.

## Probe A: large-list churn

There is no runtime "list sync" API: the keyed reconcile exists only as the code the compiler emits
into a generated component (`apply_list_<n>` in
[`src/compiler/codegen/src/children/emit_list.cpp`](../../src/compiler/codegen/src/children/emit_list.cpp), with the
park/revive branches of `emit_item_instances.cpp`). `list_churn_scene.hpp` is that emission
instantiated by hand over the same runtime pieces it names -- `ui::ListKeyIndex`, `ui::ListKeySet`,
`ui::ParkedRows<ParkedRow>` and `Node` add/insert/remove -- with two deliberate simplifications: a
row is a node with one text child, and the content hash is FNV-1a over the row's text
(`ui::effect_hash`, the hash the generated `apply_item` pass compares). Per-item component
instances (mount/detach calls) are not modelled; they exist only when the template instantiates a
child component. Style/layout/paint are `frame_alloc_probe`'s rows, not this one's.

Shapes, at N = 1 000 and 10 000 rows (key `key-<i>`, text `Item row <i>`), each sync measured on a
fresh seeded list:

| shape | meaning |
|---|---|
| `noop` | the same table re-applied; the key/order hash must short-circuit |
| `park_restore` | odd rows filtered out, then restored under the same keys (the `ParkedRows` revive path) |
| `fresh_restore` | same filter, restored under new keys (`new-<i>`); every row rebuilt, old evens park |
| `one_changed` | one row's text changes under the same keys (the content-hash memo target) |

| shape | N | allocs | bytes | rebuilt | reused | parked | revived | content_changed | median µs |
|---|---|---|---|---|---|---|---|---|---|
| noop | 1 000 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 24 |
| park_restore | 1 000 | 25 | 342 548 | 0 | 500 | 0 | 500 | 0 | 956 |
| fresh_restore | 1 000 | 7 575 | 745 204 | 1 000 | 0 | 500 | 0 | 1 000 | 2 129 |
| one_changed | 1 000 | 3 | 65 | 0 | 0 | 0 | 0 | 1 | 18 |
| noop | 10 000 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 194 |
| park_restore | 10 000 | 27 | 2 588 452 | 0 | 5 000 | 0 | 5 000 | 0 | 87 246 |
| fresh_restore | 10 000 | 10 000 | 8 091 100 | 10 000 | 0 | 5 000 | 0 | 10 000 | 98 160 |
| one_changed | 10 000 | 3 | 65 | 0 | 0 | 0 | 0 | 1 | 197 |

### Verdict on #1450: PARTIAL

The claim under audit was: parked rows (#1453) landed, but an unchanged eager keyed list still pays
O(n) key-hash plus O(n) content-hash per sync, and a filter/restore round-trip pays the rebuild
cost twice.

What the numbers say:

- **No-op sync is allocation-free and already short-circuits.** `noop` costs 0 allocs / 0 bytes at
  both sizes; the only cost is the O(n) FNV pass over keys and content (24 µs at 1 000, 194 µs at
  10 000 -- linear, ~0.02 µs/row). The "pays O(n) hashing per sync" half is true in CPU time and
  false in allocations: there is nothing to memoize away except the hash itself.
- **Park-restore is allocation-light but byte-heavy, and time-heavy.** Restoring 5 000 parked rows
  at N=10 000 allocates only 27 times, but moves 2.59 MB (table vectors, key index, detached-table
  growth) and takes 87 ms. The allocation count is the win #1453 promised; the bytes and the time
  are not. The time is dominated by the scene layer, not the reconcile: a throwaway timing check
  against `libtessera_scene.a` measures `Node::remove_child` at ~41 µs/op growing linearly with
  sibling count (0.2 µs/op at 1 000 children, 41 µs/op at 10 000) versus `insert_child` at
  0.08 µs/op flat. `remove_child` calls `refresh_subtree_height()`
  ([`src/ui/scene/node_depth.cpp`](../../src/ui/scene/node_depth.cpp)), an O(children) rescan, on
  every removal, so one detach-all/reinsert-all sync is O(N²) at the scene layer. That -- not the
  key tables -- is why `park_restore` at 10 000 rows costs 87 ms while `noop` costs 0.2 ms.
- **Fresh-restore rebuilds everything, as expected, and parks the evens.** 10 000 rebuilt rows,
  10 000 allocations, 8.09 MB, 98 ms; the 5 000 evens from the filter are parked (the bound follows
  the live peak, so nothing evicts on a single round-trip). This is the ceiling a list pays when
  keys churn for real; parking cannot help it.
- **One changed row is already memoized to O(1) allocations.** `one_changed` applies exactly one
  content change with 0--3 allocations (65 bytes at N=1 000, 0 at 10 000 in the final run) -- the
  content-hash compare does the work the audit asked for (3 allocs / 65 bytes: the changed row's
  text payload). The residual cost is the O(n) hash pass to *find* the change (197 µs at 10 000),
  the same linear scan as `noop`.

So: #1450's allocation complaint is **refuted** for the unchanged and park-hit paths (0 and ~25
allocs), **confirmed** for the fresh-key path (N allocs, by construction), and the material cost
that remains is the O(N²) scene detach -- a finding this probe surfaced rather than the one it was
built to measure.

## Probe B: background-service scale

`service_scale_probe.cpp`, modelled on `held_animation_probe`'s registration. Four rows:

- **completion_queue_throughput** -- post K payload-free tasks to a real `CompletionQueue`
  (capacity K+64, so nothing drops), drain with `run`, report tasks/sec, allocations and median
  post+drain µs. The brief named `ManualExecutor` for count determinism; that executor is the same
  deque-plus-`std::function` shape with no threads or priorities, and `CompletionQueue::run` on
  the probe thread is equally deterministic -- so the production lane is the one measured.
  `ManualExecutor` is exercised in the wake row instead. A null `std::function` cannot be used:
  `post` drops it by design, so each task is a captureless counter increment.
- **wake_latency** -- deterministic `ManualClock` ticks: post K tasks to a `ManualExecutor`, drain
  one task per 1/60 s tick, record each callback's tick. FIFO makes callback *i* land on tick
  *i-1*; p50/max are exact.
- **datastore_churn** -- a `DataStore` **does** exist (`include/tessera/runtime/data_store.hpp`), so
  the row runs: N observers on one key, push twice, drain the completion queue (the tick that
  notifies). The store coalesces to once per key per tick, so deliveries must be exactly 2N.
- **ui_responsiveness_under_load** -- trend-only, real thread: while a one-worker `WorkerExecutor`
  burns a fixed CPU chunk per task, time 100 `AppHost` frame ticks (style, layout, damage, paint;
  `ManualClock` so the tick count is deterministic) on a 41-node scene, with and without the load.

| row | size | result |
|---|---|---|
| completion_queue_throughput | 1 000 | posted=executed=1 000, dropped=0, allocs=104, 63 µs, 15.9 M tasks/s |
| completion_queue_throughput | 10 000 | posted=executed=10 000, dropped=0, allocs=1 008, 739 µs, 13.5 M tasks/s |
| completion_queue_throughput | 100 000 | posted=executed=100 000, dropped=0, allocs=100 011, 7 284 µs, 13.7 M tasks/s |
| wake_latency | 1 000 | executed=1 000, p50=500 ticks, max=999 ticks |
| wake_latency | 10 000 | executed=10 000, p50=5 000 ticks, max=9 999 ticks |
| datastore_churn | 100 subscribers | deliveries=200 (2 pushes), notifications=200, 2.9 µs |
| datastore_churn | 1 000 subscribers | deliveries=2 000, notifications=2 000, 21.2 µs |
| ui_responsiveness_under_load | 100 frames | idle p50=0.3 µs p95=0.3 µs; under load p50=0.3 µs p95=0.3 µs (trend-only) |

### What bounds exist today

- **Completion queue:** throughput is flat (~14 M tasks/s) and allocations are ~1 per task at
  100k (the `std::function` storage plus deque chunk growth); the queue is capacity-bounded and
  drops past capacity (`dropped` counted, here 0 because capacity was sized to K). Post/drain is
  O(1) per task with a mutex per `post`/`run` batch -- no quadratic term at 100k.
- **Wake latency under a 1-per-tick drain** is exactly the FIFO position: a callback posted
  behind K others waits K ticks at a 64-completion budget per tick. That is the bound today --
  `RuntimeLoop`'s default `completion_budget` is 64, so a 10 000-task burst clears in ~157 ticks
  (~2.6 s at 60 Hz) if nothing raises the budget. The probe drains one per tick to make the ticks
  exact; the production drain rate is the budget, and it is configurable.
- **DataStore fan-out** is linear in subscribers per push (200 deliveries for 100 subscribers over
  2 pushes, 2 000 for 1 000), coalesced to one round per key per tick -- the coalescing is asserted
  exactly. The store's cache is a bounded LRU (default 256 entries).
- **UI responsiveness under a burning worker** shows no measurable tick inflation on this machine
  (p50/p95 identical at 0.3 µs, trend-only): the frame path here is idle-cheap because the scene
  is clean after warm-up, and the worker runs on its own thread. This row says the *machinery*
  does not stall the UI thread; it does not measure a busy scene under load, which would need a
  dirty-every-frame scene.

## Phase 3 targets

From Probe A:

1. **`Node::remove_child` is O(children) per call** (`refresh_subtree_height` rescan):
   a detach-all/reinsert-all sync is O(N²) in time (87 ms at 10 000 rows). Batch the height
   refresh, or make removal incremental like insertion (`raise_subtree_height` is O(1) amortized
   on the way up). Target: `park_restore` at N=10 000 under 5 ms.
2. **Park-restore bytes:** 2.59 MB moved for 5 000 revived rows with only 27 allocations -- large
   vector/table rebuilds per sync. Reuse the item/key vectors across syncs (capacity already
   reserved; the moves are the cost). Target: under 0.5 MB.
3. The O(n) key+content hash per sync (194 µs at 10 000 rows) is the floor for an eager list;
   memoizing it means trusting the source vector's identity, which the generated code deliberately
   does not. Not a target unless a profile shows it above layout/paint.

From Probe B:

1. **Wake latency is budget-bound:** with the default 64 completions/tick, a 10 000-task burst
   takes ~157 ticks to clear. If services ever post bursts, raise the budget adaptively or drain
   `Visible` completions before the frame. Target: p50 wake under load measured with a busy
   (dirty-every-frame) scene, not the idle scene used here.
2. **~1 allocation per completion task** at 100k: an intrusive task node (as the continuation lane
   already uses) would take the queue to ~0 allocs/task. Target: `allocs_per_task` 1 → 0.
3. **DataStore fan-out** is linear and coalesced -- no change needed; re-measure if subscriber
   counts in real apps pass 1 000.

## Reproducing

```sh
cmake --build build/release -j 28 --target list_churn_probe service_scale_probe
./build/release/tests/benchmarks/memory/list_churn_probe          # add --quick for 3 repeats
./build/release/tests/benchmarks/cpu/service_scale_probe          # add --quick for 3 repeats
ctest --test-dir build/release -R 'list_churn|service_scale'
```

Neighbouring guards still green after this slice: `alloc_per_frame_tests` (all 7 rows within
budget), `frame_alloc_probe` (idle row 0 allocs/frame), `held_animation_probe` (held fills cost
0 extra nodes/frame).
