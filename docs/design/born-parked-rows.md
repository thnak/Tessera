# Born-parked rows: a `content-visibility: auto` row that starts outside the window is never built

Status: implemented, 2026-12-09 (`perf-born-parked`, [ADR-125](../../decisions/ADR-125-born-parked-rows.md)). Ranked item 1 of
[node-footprint.md](node-footprint.md) section 6. Owner rule: judge cache footprint, not only milliseconds.

## 1. The problem

[ADR-087](../../decisions/ADR-087-dormant-subtrees-and-windowing.md) slice 1 parks a `content-visibility: auto` node's children
when its box is outside the scrollport (plus one scrollport each side): the passes visit the row and not what is below
it. But the first frame of a scene had no layout, so no box was outside anything: the style tree was captured and every
node styled, the retained layout built an old engine node (416 B) and a retained node (384 B) for all 48 391 nodes of the
3 000-row guibench scene, and only then did the dormancy pass park the 2 900 far rows and free the contents. The peak
was seven times the steady state, and a peak is what the cache, the page tables and the resident set remember.

`Dormancy::park_unplaced` already existed for rows a list builds after the first frame (the incremental style path); a
first build, a theme or stylesheet change, and a scene a non-`subtree_local` sheet rebuilds on every structural change took
the rebuild path, which never asked it.

## 2. What is built

`AppHost::Impl::prepare_style_tree` binds the stylesheet to the dormancy pass **before** the first restyle (it was bound
after the first layout, so a scene's first frame saw a disabled pass). When the selector tree is rebuilt, and the sheet
declares `content-visibility`:

1. The tree is captured and `park_unplaced` reads each unplaced node's mode through a memo of the fresh tree (one cascade
   per node, not one per ancestor chain). A node that was never laid out (a zero box) and is `auto` or `hidden` parks:
   its children stay owned and in `children()` and leave `live_children()`.
2. When anything parked, the tree is released and captured again, so the style tree (193 B per node), the layout input, the
   retained layout and the read model see the row shells and not what they hide. The scene's `Node` objects still exist
   (generated code builds them); this change removes everything that was built **from** them.
3. The frame's window loop (unchanged) wakes the shells inside the window after the first layout, in the same frame,
   and re-lays out. A wake is the existing path: a journalled `Insert` per child, the contents are styled, laid out and
   retained then.

**A bug this exposed, fixed.** The pass walks a wide parent (a table body, a long list) through its vertical index, which holds
each row's extent in the parent's own box space with the parent's scroll offset already subtracted. When the wide parent is
itself the scroller (rows directly in a `Scroll`), the pass subtracted the offset a second time, so the rows a scroll
brought into the window stayed parked. Nobody had hit it because guibench's table body does not scroll and its fixed-height
rows never moved the index; a born-parked list of variable rows in a `Scroll` does. `dormancy_tests` has the case.

## 3. The size a shell keeps

A shell must not move what is around it, and must not be so small that every row fits in the window and wakes at once.
`Dormancy::shape_style` gives a parked node, in order:

| # | Source | Rule |
|---|---|---|
| 1 | its measured height | a row that was laid out and parked keeps it (ADR-087 slice 1) |
| 2 | `contain-intrinsic-size` | the last length (`auto 52px` is 52 px) |
| 3 | its own fixed `height` in px | a fixed-height row needs no measurement |
| 4 | the height last measured for a row of the same style | learned when a row parks or wakes, 256 styles, then cleared |
| 5 | 32 px | the estimate of [virtualization-v1](../specs/virtualization-v1.md) section 6 |

`hidden` skips 3 to 5: size containment gives zero. A guibench orders row is `auto 52px`, a messages card `auto 72px`.

## 4. No jump when a row wakes

A row that wakes **above** the viewport and comes out a different height than its placeholder moves everything after it,
including what the user looks at. `Dormancy::anchor_woken`, called after the layout of each wake round, sums those
differences per scroller (a row counts when it ended at or above the scroll offset before the wake: its top less what the
rows above it gained, plus its placeholder) and moves the scroll offset by the sum, state only, no Scroll event. A row
that wakes inside or below the viewport changes nothing here (it only shifts what is after it, which is how
virtualization-v1 section 6 reads). A row that straddles the viewport top is not anchored; its difference shows.
This is the path of a scroller with `overflow-anchor: none`. With the default `auto`, the layout apply already keeps
the first row in view where it was, wakes above it included (#1861), so `anchor_woken` skips that scroller rather
than count each wake twice.
`born_parked_tests` scrolls 2 400 px up through rows that measure 10 px more than their placeholder and checks the row in view
moves exactly as far as the scroll.

## 5. What the semantics are

| Topic | Rule (unchanged unless it says so) |
|---|---|
| Accessibility | A parked row's content is omitted until woken (ADR-087, as browsers do for `content-visibility: auto`); the row itself is in the tree. |
| Find in page, automation by key | Look through realized nodes; a born-parked row is found when woken. A windowed list (`windowing` on) is the answer for a list that must answer by key without waking. |
| Focus | A parked node is not reachable. `scroll_into_view` of a node below a parked row reveals the row's placeholder box (new) and the pass wakes the row once it is in the window, so the next focus request finds it laid out. |
| `scrollIntoView` | As above: wakes through the scroll, no new API. A parked target that comes from below is aligned at the start edge of the scrollport, so the row grows into the view when it wakes. |
| Anchors, `:target` | The row's box exists; a target inside a parked row scrolls to the row, then to the element after the wake. |
| `windowing="off"` | Unchanged: guibench's orders table is exactly this list (rows are `content-visibility: auto`); a windowed list never parks rows and is not touched. |
| Stylesheet without the property | Unchanged: `bind` leaves the pass off, nothing parks, nothing is captured twice. |

## 6. Results

Linux box (shared, load 6 to 20; so the absolute milliseconds are about twice those of [node-footprint.md](node-footprint.md)),
GCC 15 Release, `-fno-omit-frame-pointer`, one pinned core, Mesa lavapipe. "Before" is the same binary with the born-parked step
switched off by a temporary environment knob (not committed), so the build flags, the harness and the data are identical;
medians of three alternating runs, spread in brackets.

### 6.1 The first layout and memory at rest (`bench-memory`; `old_arena_peak` and `rss_peak_mib` are new harness fields)

| Rows | Metric | Before | After |
|---|---|---|---|
| 1 000 | scene nodes / live nodes (what the passes visit) | 16 391 / 2 657 | 16 391 / 2 657 |
| 1 000 | **old engine nodes at the peak of the first layout** | 16 904 | **2 703** |
| 1 000 | heap in use, MiB | 100.3 | 85.0 |
| 1 000 | resident set, MiB | 180.0 [179.9-180.1] | 159.2 [159.1-160.3] |
| 3 000 | scene nodes / live nodes | 48 391 / 6 657 | 48 391 / 6 657 |
| 3 000 | **old engine nodes at the peak of the first layout** | 48 904 | **6 703** |
| 3 000 | heap in use, MiB | 147.4 | 107.3 |
| 3 000 | resident set, MiB (peak equals rest) | 241.0 [241.0-241.0] | 182.9 [182.8-183.0] |
| 1 000 to 3 000 | heap slope, bytes per node | 1 541 | 732 |
| 1 000 to 3 000 | resident slope, bytes per node | 1 999 | 777 |

The old engine peak is now the live count (the retained node pool tracks it one for one): nothing is built for a row that never
wakes. The scene's own `Node` objects are all still there; they are built by generated code, see section 7.

### 6.2 UI-thread counters (`perf stat -t`, 5 s window, median of three [min-max], misses per 1 000 instructions)

| Rows | Scenario | IPC before | IPC after | L1d before | L1d after | LLC before | LLC after | dTLB before | dTLB after |
|---|---|---|---|---|---|---|---|---|---|
| 1 000 | filter | 1.14 | 1.22 | 17.0 | 16.8 | 1.87 | 1.59 | 1.11 | 0.77 |
| 1 000 | search | 1.12 | 1.22 | 12.4 | 12.0 | 1.90 | 1.53 | 0.74 | 0.63 |
| 1 000 | sort | 1.11 | 1.17 | 18.4 | 17.5 | 1.91 | 1.76 | 1.04 | 0.74 |
| 1 000 | scroll | 1.18 | 1.22 | 15.3 | 14.6 | 1.54 | 1.35 | 0.74 | 0.54 |
| 1 000 | hover | 0.97 | 0.98 | 14.2 | 14.1 | 1.60 | 1.49 | 0.61 | 0.52 |
| 3 000 | filter | 1.08 | 1.19 | 17.9 | 17.6 | 2.38 | 1.93 | 1.86 | 1.75 |
| 3 000 | search | 1.12 | 1.19 | 12.2 | 11.8 | 2.20 | 1.87 | 1.08 | 0.91 |
| 3 000 | sort | 1.08 | 1.11 | 21.3 | 20.6 | 2.40 | 2.38 | 1.95 | 1.99 |
| 3 000 | scroll | 1.18 | 1.31 | 17.7 | 16.9 | 1.63 | 1.28 | 1.10 | 1.37 |
| 3 000 | hover | 0.96 | 1.00 | 14.6 | 14.3 | 1.61 | 1.41 | 0.59 | 0.50 |

IPC rises in every row (0.01 to 0.13) and the LLC rate falls in every row (1 to 21 percent). dTLB falls 15 to 31 percent at
1 000 rows and 6 to 16 percent in three of the 3 000-row scenarios; it does not move for the 3 000-row sort (1.95 to 1.99)
and rises for the 3 000-row scroll (1.10 to 1.37): that scenario now wakes rows that were never built, so the first walk
of their new nodes is a miss that a pre-built, then parked, row did not have. Each cell has one slow run (IPC down to 0.7,
the other cores of the box were busy); the medians are the clean runs.

### 6.3 Time (`main_cpu_median_ms`, `bench-isolated.sh --bench 20`, median of three alternating runs)

Unchanged inside the noise, as expected (this change moves the first layout and memory, not the steady state): at
3 000 rows filter 68.7 to 66.9 [46.6-70.1], sort 41.2 to 42.0, search 57.5 to 58.5, scroll 3.55 to 3.57, hover 0.93 to
0.94, idle 2.34 to 2.31, page-messages 56.3 to 57.3; at 1 000 rows filter 25.9 to 24.5, sort 18.2 to 17.9, search 26.1 to
26.1, scroll 2.76 to 2.68, hover 0.97 to 0.93, idle 2.35 to 2.32, page-messages 22.4 to 21.9.

### 6.4 Pixels

`guibench --shot` after the scenario, born parked against the same binary with the step off: 1 000 and 3 000 rows at the top,
after 1, 5 and 40 wheel notches, after 15 down and 8 up, on the Messages page (variable card heights) at the top, after 3,
40 and 15-down-8-up notches, after a search and after a sort: **all identical byte for byte** (12 pairs of captures). The gallery
and every other golden do not declare `content-visibility`, so their path is the old one (the pass is not bound).


## 7. Tests

| Test | What it pins |
|---|---|
| `born_parked_tests` | Through the real host over a 200-row `Scroll`: the old engine peak is 235 nodes against 807 eager; rows in the window woke in the first frame, a far row is parked, keeps its children and its 50 px placeholder; the content height is the sum of the shells; scrolling up through 40 steps of rows that measure 10 px more than their placeholders keeps the row in view exactly where the scroll puts it; `scroll_into_view` of a cell of a parked row moves the scroller, wakes the row and leaves it inside the scrollport; a sheet without `content-visibility` parks nothing |
| `dormancy_tests` | The placeholder chain (intrinsic, fixed, learned, 32 px, `hidden` zero); `anchor_woken` moves the offset by the right sum and consumes the wakes; a scrolling wide parent wakes the rows it scrolls to, same as a full walk |
| `the old arena tests` | The arena's peak count and its reset |
| `guibench --shot` byte equality | Section 6.4 (a harness check, not in CTest: it needs the sample build) |

## 8. Not done

- The scene's `Node` objects (48 391 of them, 64 B plus parts each) are still built by generated code. Not building a
  row's children until its first wake is the third level of ADR-087 section 4 and needs the compiler.
- A row that straddles the viewport top when it wakes is not anchored.
- `content-visibility` from an inline style is still not read by the pass.
