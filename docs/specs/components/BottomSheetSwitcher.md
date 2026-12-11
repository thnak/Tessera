# BottomSheetSwitcher

A component spec in the [template](_template.md) format (ADR-064 item 4). A BottomSheetSwitcher shows one of several sheet panels at a time over a single shared scrim, swapping panels in place without closing and reopening the layer. The panels are an indexed slot ([ADR-131](../../../decisions/ADR-131-named-and-indexed-slots.md)): `panels={[<Pick />, <Confirm />]}`.

```text
component: BottomSheetSwitcher
family: Overlay
tier: 6
status: draft
implementation: complete, packages/tessera-ui/BottomSheetSwitcher.tsx, packages/tessera-ui/bottomsheet-switcher.css
verified_by: [library_slots, library_bottomsheet_switcher_lowering, library_bottomsheet_switcher_runtime]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `label`, `active`, `panelLabel`, `size`, dismissal flags, `handleLabel`, `onClose`, `panels` | section 3 |
| Behavior | One modal entry, one scrim; the active panel swaps in place | FR1 to FR3 |
| Dismissal | As [BottomSheet](BottomSheet.md) | FR3 |
| Accessibility | One region; the active panel named; focus moves to the new panel on swap | AR1, AR2 |
| Theming | Reuses `tbsh-*` parts, adds `tbsw-*` | section 6 |
| Compatibility | Hidden panels keep their state (ADR-080 keep-alive) | ORD1 |

## 2. Intent and ownership

Multi-step flows (pick, then confirm) in a sheet should not flash the scrim between steps. Without a switcher, each step is its own BottomSheet whose scrims cross-fade.

- **Owns:** which panel is active and the swap.
- **Does not own:** the panels' content (the caller), the layer and focus (the host).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | bool | required | Opens the shared entry | n/a |
| `label` | text | required | Name of the sheet region | n/a |
| `active` | int (1-based) | 1 | Active panel | ORD1 |
| `panelLabel` | text | `""` | Name of the active panel's sub-region | n/a |
| `size`, `dismissOnEscape`, `dismissOnOutside`, `handleLabel` | as [BottomSheet](BottomSheet.md) | as BottomSheet | Sheet height and dismissal | as BottomSheet |
| `onClose` | handler | none | Dismissal request | n/a |
| `panels` | `ReactNode[]` (indexed slot) | required | One element per sheet, in order | A fragment or conditional entry is a compile error (`TESSERA_IR_SLOT`) |

The step change is the caller's: it owns `active` and updates it from the panels' own buttons, so no `onActiveChange` is needed.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The switcher MUST be one modal `<Overlay>` for all panels. | One scrim |
| FR2 | Only the active panel MUST be in the layout and the accessibility tree. | Inert panels would be reachable otherwise |
| FR3 | A swap MUST move focus into the new panel and MUST NOT run `onClose`. | WCAG 2.4.3 |

| State | Carried by | Painted by |
|---|---|---|
| closed | no host entry | nothing |
| panel N active | `active` | the panel |

ORD1: an `active` outside 1 to `panels.length` (the caller's entry count, ADR-134) shows the first panel. Every panel is built once; a hidden one keeps its state, so returning to a step shows what the user left there.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The entry is one `region`; the active panel is a named sub-region. | 4.1.2 |
| AR2 | A swap MUST be announced politely (panel name). | 4.1.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Root | target | `tbsh-root tbsw` |
| Sheet | target | `tbsh tbsh-<size>` (BottomSheet's) |
| Handle | target | `tbsh-handle`, `tbsh-handle-bar` (BottomSheet's) |
| Panel host | target | `tbsh-content tbsw-panel` |
| Scrim | none (intentional) | Owned by the host |

- **Tokens read:** As [BottomSheet](BottomSheet.md).

## 7. Relationships

Reuses the [BottomSheet](BottomSheet.md) parts and the modal layer of `OverlayHost`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `library_slots` (one modal `Overlay`; the panels are one indexed Slot; the caller's array is the entries); `library_bottomsheet_switcher_runtime` (one modal-layer entry after open and after a swap) | static, swap | a second overlay or every panel attached |
| FR3 | `library_bottomsheet_switcher_lowering` (one modal `Overlay` with `focus="first"` and `focusScope` on the panel host; the `[active, open, wasActive]` effect over `focusFirst()`); `library_bottomsheet_switcher_runtime` (open at panel 1, swap to panel 2: focus lands on panel 2's first focusable inside the panel host, `onClose` not run, one entry; same-index re-render leaves focus alone; Escape closes and returns focus to the opener); `overlay_binding` (a binding descent stays pending for the frame drain and a live scope write retargets it) | open, swap, same-index, close | focus left on the handle or the old panel, `onClose` run, a second entry |
| AR2 | `library_bottomsheet_switcher_runtime` (the panel host is a polite live region; the swap queues exactly one polite announcement of the new `panelLabel`; a same-index re-render queues none); `a11y_live` (the collector contract) | swap, same-index | no announcement, a second announcement |
| ORD1 | `codegen_slots_runtime` (index change swaps in place, a hidden entry is kept alive); `codegen_list_index_runtime` (`panels.length` is the entry count); `library_slots` (the index expression reads `panels.length`); `library_bottomsheet_switcher_runtime` (an out-of-range `active` shows panel 1 and focus follows it) | swap, out of range | rebuilt or leaked entry, wrong panel out of range |

## 9. Current state

**Implemented.** Built on indexed slots (ADR-131): one `<Overlay layer="modal" side="bottom">`, and inside it `{panels[active < 1 || active > panels.length ? 0 : active - 1]}`, so only the active panel is attached and a swap keeps the scrim. The swap effect (the Button edge shape: the `[active, open, wasActive]` effect reads `wasActive` before it writes it) calls `focusFirst()` on an open swap; the Overlay is `focus="first"` with `focusScope` on the panel host, so the descent lands on the new panel's first focusable past the handle, and the request stays pending on the host entry until the per-frame `apply_focus` runs after `apply_state` attached the new panel. The sheet opens through the modal trap, which takes focus on open and restores the opener on close. AR2's announcement is the panel host's polite live region naming the active panel: a caller that changes `panelLabel` per step (as steps name themselves) gets one polite announcement per swap.

## 10. Decisions and open questions

- DEC1: an indexed slot rather than a hidden-class panel list: a hidden entry is detached, so it is neither laid out nor focusable.
- DEC2: ORD1 is "out of range shows the first panel" again: the callee reads the entry count as `panels.length` (issue #1610, ADR-134), so it clamps the index itself instead of relying on the indexed-slot rule that shows nothing outside the list.
- DEC3: the swap descent is scoped by a new `<Overlay focusScope={ref}>` prop (a `useRef` name, like `anchor`) rather than a component-side ref focus: the generated scope was always the Overlay's one child, whose first focusable here is the handle before the panel host, so `focusFirst()` needed the narrower subtree to land in the new panel. The binding keeps every `focusFirst()` pending for the host's per-frame drain (a handler runs ahead of the `apply_state` that attaches the swapped content) and a scope write retargets a live entry.
