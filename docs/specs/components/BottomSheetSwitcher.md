# BottomSheetSwitcher

A component spec in the [template](_template.md) format (ADR-064 item 4). A BottomSheetSwitcher shows one of several sheet panels at a time over a single shared scrim, swapping panels in place without closing and reopening the layer. **Blocked**: see section 9.

```text
component: BottomSheetSwitcher
family: Overlay
tier: 6
status: draft
implementation: none: blocked (section 9)
verified_by: [Evidence gap: blocked, see section 9]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `active`, `onClose`, `onActiveChange`, one panel per sheet | section 3 |
| Behavior | One modal entry, one scrim; the active panel swaps in place | FR1 to FR3 |
| Dismissal | As [BottomSheet](BottomSheet.md) | FR3 |
| Accessibility | One region; the active panel named; focus moves to the new panel on swap | AR1, AR2 |
| Theming | Reuses `tbsh-*` parts, adds `tbsw-*` | section 6 |
| Compatibility | n/a (unbuilt) | n/a |

## 2. Intent and ownership

Multi-step flows (pick, then confirm) in a sheet should not flash the scrim between steps. Without a switcher, each step is its own BottomSheet whose scrims cross-fade.

- **Owns:** which panel is active and the swap.
- **Does not own:** the panels' content (the caller), the layer and focus (the host).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | bool | required | Opens the shared entry | n/a |
| `active` | int (1-based) | 1 | Active panel | Out of range: the first panel |
| `onClose`, `onActiveChange` | handlers | none | Dismissal and swap requests | n/a |
| panels | named or indexed slots | required | One element per sheet | Blocked |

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

ORD1: an `active` outside the panel count shows the first panel.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The entry is one `region`; the active panel is a named sub-region. | 4.1.2 |
| AR2 | A swap MUST be announced politely (panel name). | 4.1.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Sheet dialogs | none (unsettled) | Blocked: needs indexed slots |
| Sheet panels | none (unsettled) | Blocked: needs indexed slots |
| Scrim | none (intentional) | Owned by the host |

- **Tokens read:** As [BottomSheet](BottomSheet.md).

## 7. Relationships

Would compose [BottomSheet](BottomSheet.md) parts. Needs the modal layer of `OverlayHost`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1, AR2 | Evidence gap: unbuilt, blocked | n/a | n/a |

## 9. Current state

**Blocked, not implemented.** Missing capability: a component can take **one** Slot only; the switcher needs one element per panel and a way to render only the active one. That is the *named slots* (an `element`-typed prop lowering to a named IR `Slot`) that [component-model-v1.md](../component-model-v1.md) reserves, or indexed children. No issue yet. Workaround that stays honest: the caller renders one [BottomSheet](BottomSheet.md) per step with `open={step === n}`; the scrims then swap rather than persist.

## 10. Decisions and open questions

- DEC1: blocked rather than approximated with a hidden-class panel list, because hidden panels would still be built and focusable.
- Open: file an issue for named slots (shared with Dialog footer, Popover custom trigger, Item leading).
