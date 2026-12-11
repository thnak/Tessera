# BottomSheetSwitcher

A component spec in the [template](_template.md) format (ADR-064 item 4). A BottomSheetSwitcher shows one of several sheet panels at a time over a single shared scrim, swapping panels in place without closing and reopening the layer. The panels are an indexed slot ([ADR-131](../../../decisions/ADR-131-named-and-indexed-slots.md)): `panels={[<Pick />, <Confirm />]}`.

```text
component: BottomSheetSwitcher
family: Overlay
tier: 6
status: draft
implementation: partial, packages/tessera-ui/BottomSheetSwitcher.tsx, packages/tessera-ui/bottomsheet-switcher.css (FR3 focus move: section 9)
verified_by: [library_slots]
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
| FR1, FR2 | `library_slots` (one modal `Overlay`; the panels are one indexed Slot; the caller's array is the entries) | static | a second overlay or every panel attached |
| ORD1 | `codegen_slots_runtime` (index change swaps in place, a hidden entry is kept alive); `codegen_list_index_runtime` (`panels.length` is the entry count); `library_slots` (the index expression reads `panels.length`) | swap | rebuilt or leaked entry, wrong panel out of range |
| FR3, AR2 | Evidence gap: no headless run yet | n/a | n/a |

## 9. Current state

**Partial.** Built on indexed slots (ADR-131): one `<Overlay layer="modal" side="bottom">`, and inside it `{panels[active < 1 || active > panels.length ? 0 : active - 1]}`, so only the active panel is attached and a swap keeps the scrim. Missing: FR3's focus move into a swapped panel (the overlay moves focus on open only, and TSX has no focus call on a slot entry), and a headless run for AR2's polite announcement (the panel host is `aria-live="polite"`).

## 10. Decisions and open questions

- DEC1: an indexed slot rather than a hidden-class panel list: a hidden entry is detached, so it is neither laid out nor focusable.
- DEC2: ORD1 is "out of range shows the first panel" again: the callee reads the entry count as `panels.length` (issue #1610, ADR-134), so it clamps the index itself instead of relying on the indexed-slot rule that shows nothing outside the list.
- Open: FR3 focus move on swap.
