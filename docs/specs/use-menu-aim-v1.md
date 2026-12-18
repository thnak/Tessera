# `useMenuAim` v1

Status: Accepted, implemented (2026-12-18, issue #1890; [ADR-144](../../decisions/ADR-144-menu-aim-hover-intent.md)).
Specifies the `useMenuAim` behavior hook of [ADR-064](../../decisions/ADR-064-astryx-style-component-system.md)
item 7. The behavior-hook machinery it stands on is [`behavior-hooks-v1.md`](behavior-hooks-v1.md); this
file adds only what is specific to this hook.

Terms: the **anchor** is the item/trigger the pointer starts from (`nodes[0]`); the **panel** is the
open submenu, mega panel, card or hint (`nodes[1]`); the **apex** is the pointer sample that opened or
last rested on the anchor; the **aim region** is the triangle from the apex to the two near panel
corners, plus the anchor and panel boxes; **idle** is the pointer resting inside the aim region away
from both boxes for `idleMs`.

## 1. Call form

```tsx
const itemRef = useRef<View>(null);
const panelRef = useRef<View>(null);
const aim = useMenuAim(itemRef, panelRef, { active: open, idleMs: 150 });
```

One `const` binding at the top level of the component body. Two targets are required; the options
object is optional because both options have defaults. The hook is not exclusive: one component may
attach it to several anchor/panel pairs, and each level of a nested submenu calls it with its own
list/panel pair (issue #1890 decision 7).

## 2. Arguments

| Argument | Type | Default | Meaning |
|---|---|---|---|
| `anchor` | a `useRef` of any element | required | the item or trigger the pointer starts from |
| `panel` | a `useRef` of any element | required | the open submenu, card or hint box |
| `active` | `boolean` | `false` | whether the panel is open; a false hook reports only anchor hover/blocking |
| `idleMs` | `number` | `150` | the resting threshold on the runtime clock, in milliseconds; non-finite or negative keeps 150 |

## 3. Outputs

| Output | Type | Meaning |
|---|---|---|
| `hovered` | `boolean` | the pointer is over the anchor subtree |
| `aiming` | `boolean` | the panel is active and the pointer is over the anchor, over the panel, or inside the aim triangle |
| `leaving` | `boolean` | a fresh activation away from both boxes, or a pointer outside the aim region; switch at once |
| `idle` | `boolean` | the pointer rested inside the triangle (not on either box) for at least `idleMs` |
| `blocked` | `boolean` | the pointer is inside the aim region of another active sibling panel in the same list (anchor parent); a closed item ignores hover while true |

## 4. Geometry

The geometry lives in `include/tessera/ui/behavior/menu_aim_geometry.hpp` and is pure C++ with no
scene, clock or allocation:

1. **Dynamic triangle.** `menu_aim_triangle(apex, panel)` reads the live panel rect every sample and
   picks its two corners nearest the apex by squared distance. Ties break in the fixed corner order
   top-left, top-right, bottom-right, bottom-left, so an axis-aligned pointer is deterministic. The
   live rect means a panel flipped above/below, clamped by the overlay host, or opened to the start
   side in RTL gets the corners that face the pointer.
2. **Cross-product containment.** `menu_aim_in_triangle` evaluates three cross products in double
   precision and accepts a point when they do not have both a strictly positive and a strictly
   negative sign: edges and the apex count as inside, a degenerate (zero-area or non-finite) triangle
   contains nothing. No square root is taken. The original jquery-menu-aim slope comparison is not
   used (decision 1).
3. **Inclusive boxes.** `menu_aim_in_rect` is inclusive of the panel/anchor edges and contains
   nothing when the rect has zero width or height.
4. **Apex.** A fresh activation takes the current pointer sample. While the pointer is over the
   anchor the apex follows the latest anchor sample; once it leaves the anchor the apex stays fixed so
   the cone covers the travel to the panel and back.

## 5. Rules

Each rule is normative and has a test in `tests/unit/menu_aim_tests.cpp` or
`tests/unit/menu_aim_geometry_tests.cpp`.

1. **Defaults before attach and after detach.** All five outputs are `false`; an unattached hook
   needs both target nodes and otherwise stays unattached rather than half-attached.
2. **No router, defaults.** A build with no `InputRouter` reports the defaults and ignores `tick`.
3. **Activation roots the cone.** A `false`-to-`true` `active` takes the current pointer sample as
   the apex; a pointer on the anchor or panel is aiming immediately.
4. **On the anchor or panel holds.** While active, a pointer over the anchor subtree or the panel
   rect is `aiming` with `leaving` clear, even when a sibling item is the deepest hover target.
5. **Inside the triangle holds.** A pointer inside the triangle keeps `aiming` and suppresses
   sibling hovers through `blocked`; the panel stays open.
6. **Outside switches immediately.** The first sample outside the anchor, panel and triangle emits
   `leaving` and clears `aiming`/`idle` on that sample. There is no fixed delay.
7. **Activation away from the pointer leaves.** A keyboard-opened panel with the pointer elsewhere
   reports `leaving` rather than `aiming` on the activation sample; a pointer with no sample never
   forces a leave.
8. **Pointer timeout activates.** While the pointer rests inside the triangle and over neither box,
   the hook tracks the runtime-clock timestamp of the sample. The behavior requests an absolute wake
   deadline `sample_timestamp_s + idleMs / 1000` through the host `DeadlineSink`; `tick(now_s)` sets
   `idle` as soon as `now_s` reaches it and clears the deadline. A new pointer sample clears `idle`
   and re-arms the deadline from that sample. Leaving or detaching disarms it.
9. **The host wakes for the deadline.** The host owns a bounded `DeadlineTable` and joins the
   earliest behavior deadline into its idle wait (window run/pump, WebDevice group wait, TestApp and
   preview session). A static scene with no armed deadline still parks with zero presents and zero
   extra wakes; a hook never spins or blocks the UI thread.
10. **Sibling coordination.** Active hooks register with the host `MenuAimArbiter` (fixed capacity;
    a full table degrades to standalone). A hook reads `blocked` when another active entry in the
    same anchor-parent group contains the pointer in its panel or triangle. Only active entries own
    a slot, so a long menu of plain items that call the hook never fills the table.
11. **Inactive tracks only anchor hover and blocking.** With `active` false `aiming`, `leaving`,
    `idle` are false and tracking is reset; a closed submenu item still receives `blocked` while an
    open sibling's cone covers it.
12. **Detach resets.** Detach unregisters from the arbiter, clears the wake deadline to infinity,
    resets targets/options/outputs, and is idempotent.
13. **No allocation on the pointer path.** Samples read one fixed router `PointerSample` (x, y,
    timestamp, sequence) and fixed-capacity tables; no square root, no RNG, no hidden heap.
14. **Touch never hovers.** The router records no hover pointer sample for `PointerKind::Touch`; a
    touch open stays click-owned. Reduced motion does not change the geometry or timing.

## 6. Accessibility and components

- Hover must never be the only way to reach content (WCAG 1.4.13). MenuItem keeps click, Enter,
  Space and ArrowRight opening and ArrowLeft/Escape/outside press closing; `HoverCard` keeps Escape,
  outside press, focus and keyboard access; `Tooltip` keeps focus and Escape; touch uses click.
- **Menu/DropdownMenu/MoreMenu submenus** (`MenuItem.tsx`): hover opens a submenu; `aim.leaving` and
  `aim.idle` close the hover-opened submenu; keyboard-opened submenus stay open until their own
  close key. `blocked` lets a sibling wait instead of opening. One hook call per MenuItem pair covers
  nested levels. ARIA (`aria-haspopup`, `aria-expanded`, roles) is unchanged.
- **HoverCard** (`HoverCard.tsx`): the triangle from the trigger sample to the card corners bridges
  the anchor-to-content gap, resolving ORD1 without an open timer; leaving the triangle still hides
  the card unless the trigger or card is hovered or the trigger is focused.
- **Tooltip** (`Tooltip.tsx`): the same geometry uses the hint box even though the tooltip layer
  takes no hits; AR3 now holds while the pointer is over the hint box or in the triangle. Focus is
  still independent.
- **Popover** has no hover-leave dismissal (click-owned), so no grace region is needed;
  **NavHeadingMenu** is a single click/focus-owned panel with no submenu level. A future mega-menu
  with submenus calls the hook once per list/panel pair.
- **Studio menu bar** (`designer/web/src/workbench/menu-aim.js`, `MenuBar.tsx`) implements the same
  geometry and 150 ms idle state in pure ES modules over `menus.json`; the Node gate
  `scripts/ci/preview_workbench_menus.mjs` drives deterministic pointer traces with a manual clock.

## 7. States

| State | `active` | `hovered` | `aiming` | `leaving` | `idle` | `blocked` |
|---|---|---|---|---|---|---|
| detached | any | `false` | `false` | `false` | `false` | `false` |
| inactive | `false` | anchor hit | `false` | `false` | `false` | another cone |
| aiming on anchor/panel/triangle | `true` | anchor hit | `true` | `false` | `false` | another cone |
| resting inside triangle | `true` | `false` | `true` | `false` | at/after 150 ms | another cone |
| outside triangle | `true` | `false` | `false` | `true` | `false` | `false` |

## 8. What this hook does not do

- It does not open or close a panel; the component maps `hovered`, `aiming`, `leaving`, `idle` and
  `blocked` to its own state and refs.
- It has no `onActivate` callback (decision 8 fell back to the output state): issue #1890 asked to
  check whether callbacks are allowed, and the existing behavior callback path fires only through
  accelerator bindings on an input dispatch, not on a clock tick, so `idle` is the output the
  component reacts to. A future callback extension can add `onActivate` without changing the outputs.
- It does not select or run the item under the pointer. On idle the owning component closes/hands
  over the hovered level; a click or Enter still performs the action.
- It does not place or clamp the panel; it reads the live panel rect the overlay host produced.
- It does not make `idleMs` a theme token (still an open follow-up in issue #1890).

## 9. Verification map

| Rule | Test |
|---|---|
| 1, 3 to 8, 11 to 13 | `tests/unit/menu_aim_tests.cpp` (`menu_aim`) |
| 4, 5, 6 geometry | `tests/unit/menu_aim_geometry_tests.cpp` (`menu_aim_geometry`) |
| 9 deadline table/host | `menu_aim_tests`, `host_behavior_binding_tests`, `window_driver` / `app_window_behavior` seams |
| manifest, lowering, outputs as effect dependency | `hook_manifest_tests`, `behavior_registry_tests`, `lowering_behaviors_tests`, `rules_effect_deps_tests`, `codegen_behaviors_tests` |
| components | `library_menu_select`, `library_overlay_family`, `library_content`, `library_topnav_lowering` goldens via `--write` |
| 6 Studio | `node scripts/ci/preview_workbench_menus.mjs` (geometry, state, 150 ms manual-clock trace) |
