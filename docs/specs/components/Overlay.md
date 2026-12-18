# Overlay

A component spec in the [template](_template.md) format (ADR-064 item 4). `Overlay` is not a library component: it is the framework element every overlay component is built on, decided in [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md) and specified in [elements-other.md section 4.2](../jsx-intrinsics-v1/elements-other.md), [overlay-lowering.md](../../design/overlay-lowering.md) and [overlays-and-layers-v1.md](../overlays-and-layers-v1.md). This page maps the catalogue anatomy onto it and does not repeat those rules. The catalogue's Astryx `Overlay` (base content, scrim, overlay content) is an inline layered container; Tessera's counterpart is the host's layering, below.

```text
component: Overlay
family: Overlay
tier: 0
status: current
implementation: complete as a primitive (compiler element, ADR-081); no library file
verified_by: [lowering_overlay, lowering_overlay_spotlight, overlay_binding, overlay_host, overlay_dismiss, overlay_spotlight, codegen_overlay_runtime]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `anchor`, `anchorId`, `anchorFallback`, `anchorPoint`, `layer`, `side`, `align`, `gap`, `ring`, `cutout`, `spotlightPadding`, `ringWidth`, `focus`, `dismissOnEscape`, `dismissOnOutside`, `persistent`, `priority`, `id`, `onDismiss` | elements-other 4.2 |
| Behavior | Controlled; one child mounted in the host's content root while `open` | ADR-081 |
| Dismissal | Host Escape, Back, outside press, blur call `onDismiss` | overlays-and-layers-v1 |
| Accessibility | The host content root carries role, modality and trap | overlays-and-layers-v1 |
| Theming | None: draws nothing; the scrim is the host's | section 6 |
| Compatibility | Closed token sets; a token is never removed in a minor release | ADR-081 |

## 2. Intent and ownership

One element lets a component open a layered surface without a portal or an imperative service. The layering of "base content, scrim, overlay content" is the `OverlayHost`'s stack, not a wrapper component.

- **Owns:** the open edge, placement, layer choice and dismissal reporting.
- **Does not own:** the content and its state (the owning component), the scrim, inertness and focus trap (the host), animation.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| all props | see elements-other 4.2 |  | The normative table is there | `TESSERA_IR_*` diagnostics |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Every overlay library component MUST use `<Overlay>` and no other opening path. | One path |
| FR2 | `open` MUST be the only input that opens or closes. | Controlled |
| FR3 | The element MUST NOT be a component root nor inside a `.map` template. | One content root per entry |

| State | Carried by | Painted by |
|---|---|---|
| closed | no host entry | nothing |
| open | host entry | the owner's content |

See overlays-and-layers-v1 for stacking `(priority, open order)`.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Role, modality and focus trap come from the host content root, never from `Overlay` (it takes no `role` or `aria-*`). | 4.1.2, 2.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Base content | none (intentional) | The page; the host makes it inert under a modal |
| Scrim | none (intentional) | Added by the host for a modal layer |
| Overlay content | delegatesTo | The owning component's subtree |

- **Tokens read:** None.

## 7. Relationships

Used by [Dialog](Dialog.md), [AlertDialog](AlertDialog.md), [Popover](Popover.md), [Tooltip](Tooltip.md), [Menu](Menu.md), [Select](Select.md), [Drawer](Drawer.md), [BottomSheet](BottomSheet.md), [CommandPalette](CommandPalette.md), [HoverCard](HoverCard.md), [Lightbox](Lightbox.md).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1 | `lowering_overlay`, `lowering_overlay_spotlight`, `overlay_binding`, `overlay_host`, `overlay_dismiss`, `overlay_spotlight`, `codegen_overlay_runtime` | open, closed, anchored, missing target | Analyzer accepts a bad placement; host drops focus |

## 9. Current state

Implemented; the compiler slice and host are done (ADR-081 follow-up), including the stable-id anchor
(`anchorId`, `anchorFallback`) and the host anchor ring / modal scrim cutout (`ring`, `cutout`,
`spotlightPadding`, `ringWidth`, issue #1616; overlays-and-layers-v1 section 10.4). No inline
layered-container variant exists (a non-portal base/scrim/overlay stack); none is planned, because
the host stack covers it.

## 10. Decisions and open questions

- DEC1: no inline `Overlay` container; the catalogue row maps to the host stack.
- DEC2 (#1327): `anchorPoint` for context menus (ADR-081 decision 3), placed as a rect anchor.
- DEC3 (#1616): cross-component anchors use the element-id string prop `anchorId`; spotlight ring and
  modal scrim cutout are host decorations on `OverlaySpec::spotlight`.
