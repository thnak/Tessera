# ADR-095: A keyed list parks the rows it removes and revives them when the key returns

- Status: Implemented
- Date: 2026-12-07
- Area: runtime
- Issues: #1450
- Evidence: [emit_list.cpp](../src/compiler/codegen/src/children/emit_list.cpp) and the keyed-list park/revive tests implement parked removed rows (#1450).
- Related: [ADR-080](ADR-080-conditional-instance-keeps-state.md) (keep-alive branches),
  [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) (dormant subtrees), [ADR-089](ADR-089-structure-journal.md),
  issue #1450
- History: Accepted (the owner chose this direction on 2026-12-07)

## Context

A status filter or a search hides rows and shows them again. The generated keyed list
(`apply_list_<n>`) matched new keys against the previous table; a key that was gone was unmounted and
its record destroyed, and a key that came back built a new record: new nodes, a new component instance,
new style entries. On `samples/guibench` (3,000 rows, one pinned core) a filter cost 70 ms of UI-thread
CPU and a search 110 ms, with about 20% of the main-thread samples in `malloc`/`free` and another
quarter in style work for nodes that had existed a moment before. A pooled allocator for `Node` was tried
first and measured: within noise on four of five probes (issue #1450), so the cost is the rebuild, not the
allocator.

## Decision

A generated eager keyed list keeps the rows it removes, bounded:

1. A row whose key leaves the source is unmounted, leaves the scheduler and detaches from the
   router exactly as before, then its record (node subtree, component instances with their state,
   content hashes) moves into a per-list `tessera::ui::ParkedRows` table.
2. A key that is new to the previous table is looked up there first. A hit re-attaches the record,
   mounts its instances again and lets the normal content pass apply any changed prop; a miss builds a
   fresh record.
3. The table holds at most `max(kParkedRowsFloor (512), the list's peak live rows)` rows per list
   ([Amendment 1](#amendment-1-the-bound-follows-the-live-peak)); past that the oldest parked row is
   destroyed. A parked row keeps its node-id slot reserved.
4. Windowed and virtual lists are unchanged: they realize rows by position and never park.

## Consequences

- **Behavior change, on purpose.** Component state of a row now survives the key leaving and returning
  within the bound (a text field in a filtered row keeps its text, an expanded row stays expanded).
  Effects do not survive: the instance is unmounted while parked and mounted again on revival, so
  cleanups run and effects restart. Past 512 parked rows, or after the list is destroyed, state is
  dropped as before.
- **Memory.** At most 512 parked rows per list; guibench's resident set is unchanged in the filter and
  search probes (below). A list that churns through many distinct keys never holds more than the bound.
- **Cost moves.** The work saved is node and instance construction and the style entries' first
  resolution. Reconciliation still touches every removed and returning key once.

## Measured

Linux, GCC Release, Mesa lavapipe, `samples/guibench`, one pinned core, five interleaved rounds each,
median of the UI-thread engine CPU per probe:

| probe | rows | before | after | change |
|---|---:|---:|---:|---:|
| status filter | 300 | 7.25 ms | 5.00 ms | -31% |
| status filter | 3000 | 69.9 ms | 44.8 ms | -36% |
| search | 300 | 13.8 ms | 5.4 ms | -61% |
| search | 3000 | 109 ms | 102 ms | -6% (most hidden rows exceed the bound) |
| sort | 300 / 3000 | 5.4 / 29.4 ms | 5.3 / 29.3 ms | -1% / 0% |
| page-messages | 300 / 3000 | 9.8 / 49.5 ms | 10.0 / 49.9 ms | +3% / +1% |

Input-to-present latency of the filter probe at 3000 rows went from 102.7 to 90.0 ms. Peak resident
memory is unchanged in the filter probes (within 0.2%, three runs) and about 4% lower in the 3000-row
search (fewer rebuilt nodes churn the allocator). Numbers are relative:
lavapipe is a software rasterizer.

## Alternatives considered

- **A pooled `Node` allocator** (tried, dropped): no robust gain; the allocator already serves these
  sizes from its thread cache.
- **Parking by ADR-087 dormancy (attached but invisible):** keeps style entries too, but a filtered row
  would stay in the scene's child lists and in layout bookkeeping; deferred until the bound and the
  semantics here are proven.
- **Unbounded retention:** rejected, memory on low-end clients is a product constraint.
- **Dropping state on revival (reuse the nodes only):** possible if the owner later wants React's
  reset semantics; it would need an instance reset hook the generated base does not have.

## Amendment 1: the bound follows the live peak

Date: 2026-12-07. Issue #1450 follow-up.

**Problem.** The fixed bound of 512 made a search that hides every row of a 3,000-row list destroy
about 2,500 rows and build them again when the key returned (`OrderLine::build` 4.6% and
`Node::~Node` 2.6% of samples, 121 ms of UI-thread CPU per frame against 5 ms at 300 rows), which is
why search at 3,000 rows gained only 6%.

**Decision.** `ParkedRows` holds at most `max(kParkedRowsFloor, peak)` rows, where `kParkedRowsFloor` is
512 and `peak` is the most rows the list has had live at once. The generated list reports its row
counts before and after each reconcile pass (`begin_pass(old_count, new_count)`, one emitted line);
the runtime keeps the maximum. The oldest parked row is still destroyed first when over the bound.
Rows parked more than `kParkedRowsMaxAge` (256) reconcile passes ago are destroyed too. Both rules
count passes, never wall-clock time, so they are deterministic. Windowed and virtual lists are
unchanged: they never park.

**Why this is an honest memory ceiling.** Everything the table holds was a live row of the same list,
so at most the app's own peak number of realized rows is retained, and a list that churns through
many distinct keys is bounded by that peak, never by the number of keys it has seen. The park
therefore adds at most max(512, peak) rows on top of the live ones: the worst case is about twice
the list's own peak, and only for a list whose rows were all hidden.
The floor of 512 keeps small lists useful: a 20-row list still retains up to 512 parked rows across
churn. The age rule exists because the peak alone would hold a permanently shrunk list's peak-sized
memory forever: a source that shrinks and stays small now releases its parked rows after 256
passes. A pass is a reconcile of that list, so an idle list ages nothing, and the age check is O(1)
per pass when nothing is parked (no allocation on the steady-state path).

**Consequences changes.**
- Memory: at most `max(512, peak live rows)` parked rows per list, released after 256 passes
  without a return (was: at most 512, kept indefinitely).
- State survival: a row's component state now survives the key leaving for as long as the park keeps
  it, so a search over a big list retains the state of every hidden row until the age limit.
- Expected effect: the 3,000-row search retains all hidden rows, so its revival path replaces a
  rebuild of about 2,500 rows (to be measured; the figures above are from the 512 bound).
