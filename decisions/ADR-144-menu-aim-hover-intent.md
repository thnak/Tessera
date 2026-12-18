# ADR-144: Menu-aim hover intent as a behavior hook, with a host-owned wake deadline

- Status: Implemented
- Date: 2026-12-18
- Area: components
- Issues: #1890
- Evidence: 2026-12-18 landing: [`menu_aim_geometry.cpp`](../src/ui/behavior/menu_aim_geometry.cpp), [`menu_aim.cpp`](../src/ui/behavior/menu_aim.cpp), [`deadline_table.hpp`](../include/tessera/ui/behavior/deadline_table.hpp), [`use-menu-aim-v1.md`](../docs/specs/use-menu-aim-v1.md), tests `menu_aim_geometry`, `menu_aim`, `codegen_behavior_output`, `host_behavior_binding`, `library_menu_select`, `library_overlay_family`, and `preview_workbench_menus` (Studio `menu-aim.js`); follow-ups in section 5 remain.
- Related: [ADR-064](ADR-064-astryx-style-component-system.md) (behavior hooks, item 7),
  [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md) (idle zero presents, wake on demand),
  [ADR-020](ADR-020-window-resize-and-lifecycle.md), [ADR-021](ADR-021-async-runtime.md),
  [ADR-081](ADR-081-declarative-overlay-element.md) (library components own triggers and overlays),
  [`behavior-hooks-v1.md`](../docs/specs/behavior-hooks-v1.md),
  [`use-menu-aim-v1.md`](../docs/specs/use-menu-aim-v1.md),
  [`Menu.md`](../docs/specs/components/Menu.md) (FR11),
  [`HoverCard.md`](../docs/specs/components/HoverCard.md) (ORD1/DEC1),
  [`Tooltip.md`](../docs/specs/components/Tooltip.md) (AR3).

## 1. Context

Moving the pointer diagonally from a menu item toward its open submenu crosses sibling items. Without
hover intent the submenu closes because a sibling receives hover, and the user must retry; a fixed
switch delay hides that but feels sluggish on every move. Amazon's mega dropdown and
jquery-menu-aim popularised the dynamic-triangle solution: the pointer sample that opened the panel
and the two near panel corners define a cone; while the pointer stays inside it the user is aiming at
the panel, so sibling hovers are ignored; leaving the cone switches immediately with no fixed delay.

In Tessera the pointer samples arrive through the normalized `InputRouter`
(`src/ui/scene/input_dispatch.cpp`, `PointerSample` with x, y, timestamp and a monotonic sequence),
hover transitions fire through `hover_dispatch.cpp`, and CSS has no bucket-fill timer. `useEffect`
has no timer hook, and a timer in TSX would be wrong for a native state machine anyway. Two gaps
existed: no behavior could ask the host to wake at an absolute instant (tick alone runs only while a
frame runs, so an idle scene would never reach the threshold), and behavior outputs could not be read
as effect dependencies by the analyzer/lowering despite `behavior-hooks-v1.md` section 5 saying they
could.

## 2. Decision

These are the owner's answers recorded on issue #1890, executed here:

1. **Dynamic triangle with a cross-product test.** The triangle is rebuilt from the live panel rect
   and the anchor-side apex every sample; near corners are picked by squared distance with a fixed
   tie-break (TL, TR, BR, BL); containment uses double-precision cross products with closed edges
   and a degenerate triangle containing nothing. No sqrt, deterministic, unit-testable. Not the
   original slope comparison.
2. **A new non-exclusive behavior hook `useMenuAim(anchor, panel, { active, idleMs })`.** Two target
   refs (anchor and panel), `active` bool default false, `idleMs` number default 150. Outputs:
   `hovered`, `aiming`, `leaving`, `idle`, `blocked` (all bool, default false). The state machine is
   native C++ (`src/ui/behavior/menu_aim.cpp`); geometry is pure
   (`menu_aim_geometry.cpp`); no timer in TSX.
3. **Idle activates the hovered level after `idleMs` on the runtime clock.** The pointer must rest
   inside the triangle and over neither anchor nor panel. The component reacts to `idle` (closing the
   hover-opened level so a sibling can take over); the hook does not select or run a command.
4. **The hook owns a wake deadline through the host.** `Services::DeadlineSink` lets a behavior
   request `request_deadline(owner, at_s)`; the host keeps a fixed-capacity `DeadlineTable` and joins
   the earliest deadline into its idle wait (window run/pump, WebDevice group, TestApp, preview
   session). The host wakes, ticks behaviors with the runtime clock, and parks again. No extra
   presents; a scene with no armed deadline has zero extra wakes. `detach`, leaving the cone and
   reaching the threshold disarm the deadline.
5. **Nested submenus: one aim state per level.** Each `MenuItem` list/panel pair calls the hook
   itself; an arbiter (`MenuAimArbiter`) in the host services groups active entries by anchor
   parent, so a closed sibling reports `blocked` while the pointer lies in the open sibling's panel
   or triangle and suppresses its own hover-open. Only active entries take a table slot.
6. **Scope.** Menu/DropdownMenu/MoreMenu submenus (`MenuItem.tsx`); HoverCard and Tooltip grace
   across the anchor-to-content gap; Studio workbench menus (`menus.json`) via the same pure
   geometry and state in `designer/web/src/workbench/menu-aim.js`. Popover is click-owned with no
   hover-leave dismissal and NavHeadingMenu has no submenu level, so neither needs a grace region;
   both are recorded in the spec. A future mega-menu with submenus uses one hook per level.
7. **`onActivate` callback rejected for V1.** The manifest allows callback options, but the existing
   callback mechanism invokes handlers only through accelerator bindings on an input dispatch, not
   on a clock tick; an `idle` output is the fallback the issue allowed. A callback can be added later
   without changing the outputs.
8. **Output-state fallback and effect dependency support.** Components read `aim.<field>` in JSX and
   effect dependency arrays. The rules and lowering were extended so a dotted behavior output is a
   valid effect dependency (`beh::<name>.<field>`), and codegen hashes the generated accessor, so a
   changed output re-runs the effect exactly as a state cell would.

## 3. Consequences

- One behavior hook adds no timer to the TSX subset and no new core hook. Existing components
  without behaviors stay byte-identical except the library components that now call `useMenuAim`
  (their committed goldens were regenerated with `library_topnav_lowering_tests --write`).
- Every `MenuItem` calls `useMenuAim` because hooks are unconditional; plain items never activate
  and never take an arbiter slot, so a long menu does not exhaust the fixed table.
- Pointer samples are recorded by the router at the existing normalized input seam; touch samples
  are not recorded for hover, so click remains the touch path. Hover is never the only way to reach
  content: keyboard and click paths stay unchanged.
- Behavior outputs can now be effect dependencies (compiler rule, lowering, codegen accessor hash),
  matching what `behavior-hooks-v1.md` section 5 already specified.
- The wake extension is generic: any future behavior with a deadline (Toast, clipboard reset) can
  request one through the same sink instead of polling.

## 4. Alternatives

- **Fixed hover-switch delay.** Rejected by decision 1: it makes every sibling switch sluggish.
- **Slope comparison from the original post.** Rejected: more branches, division, and orientation
  handling than a cross-product triangle.
- **A TSX timer hook (`useTimeout`).** Rejected: the state machine is native and an idle scene must
  not need a frame or a user-space timer; the host deadline matches the runtime clock and parks.
- **One global aim state in the router.** Rejected: nested submenus and independent cards need one
  state per anchor/panel pair, and the host-owned arbiter already coordinates siblings without
  global mutable state in the behavior.
- **`onActivate` callback in V1.** Deferred as decision 7; the existing callback path cannot fire
  from a tick.

## 5. Follow-up

- Whether `idleMs` becomes a theme token (default stays 150 ms).
- Clamped/flipped panel behavior: already handled by reading the live panel rect; add a golden or
  visual trace when an overlay host test covers clamping.
- Studio's React renderer uses the pure `menu-aim.js` state with a browser deadline; a future
  WebAssembly/workbench renderer can share the same geometry constants.
- Headless component runtime traces (beyond lowering and behavior unit tests) for hover-open and the
  150 ms idle handover on `MenuItem`, `HoverCard` and `Tooltip` once the gallery page exists.
