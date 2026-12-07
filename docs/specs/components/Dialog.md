# Dialog

A component spec in the [template](_template.md) format, written against the target contract of
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4. A Dialog is a modal
surface that interrupts the page for a task and returns focus when it closes. Section 9 records what
exists today and what is missing; no Dialog is implemented.

```text
component: Dialog
family: Overlay
tier: 6
status: draft
implementation: none
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `onOpenChange`, `title`, `description`, `footer`, `size`, `dismissOnOutside` | section 3 |
| Behavior | Controlled open; the modal layer's scrim, focus trap and restore do the work | FR1 to FR5 |
| Dismissal | Escape and Back close when dismissible; a press outside does not by default | FR6, FR7, ORD1 |
| Lifecycle | Opens, closes and mounts at a frame boundary; no callback after close | FR8, FR9 |
| Accessibility | Role `dialog`, `aria-modal`, a mandatory name, initial focus, restore | AR1 to AR8 |
| Theming | One target for the box and one per region; no host-owned scrim part | section 6 |
| Compatibility | A part name or a closed value is never removed in a minor release | AV1, AV2 |

## 2. Intent and ownership

A Dialog asks for a decision or collects a short task without leaving the page. It is not a
confirmation that needs an explicit acknowledgement (AlertDialog), an inline message (Banner) or a
non-modal panel (Popover).

- **Owns:** its title, its regions, the close affordance, its size and which dismissal paths it
  allows. It owns the state that says whether it is open, through the controlled `open` prop.
- **Does not own:** the layer, the scrim, the focus trap and the focus restore (the window's
  `OverlayHost`, [overlays-and-layers-v1.md](../overlays-and-layers-v1.md) sections 4 and 10.1);
  the action labels and their behaviour (the caller's footer content); the colours, radius and
  shadow (the theme).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | boolean | required | The only input that opens or closes the Dialog | n/a |
| `onOpenChange` | `(open: bool) => void` | required | Called when the host dismisses the Dialog, so the owner can set `open` false | Compile error |
| `title` | text | required | The visible title and the accessible name | Compile error when missing |
| `description` | text | none | Supporting text, associated with the content | n/a |
| `footer` | node | none | The action row; usually Buttons | n/a |
| `closeLabel` | text | `"Close"` | The close button's name; empty hides the button | n/a |
| `size` | `sm`, `md`, `lg` | `md` | Width tier from the container size tokens | Falls back to `md` with a dev diagnostic |
| `dismissOnOutside` | boolean | false | Whether a press outside closes | n/a |
| `dismissOnEscape` | boolean | true | Whether Escape and Back close | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Dialog MUST open in the modal layer (`OverlayLayer::Modal`), never the overlay layer. The host installs the full-window scrim, `role="dialog"`, `aria-modal="true"` and the focus trap. | Inert background and a trap are properties of the modal layer, not of a component. |
| FR2 | `open` MUST be the only input that opens or closes. A host dismissal MUST call `onOpenChange(false)` and MUST NOT close the entry by itself. | A controlled prop keeps one owner of the state (ADR-081 item 2; `OverlayBinding::update` acts on edges). |
| FR3 | On open focus MUST move to the first focusable node inside the content, or to the dialog box when it has none. | Focus order (WCAG 2.4.3); `set_modal_root` focuses the first sequential candidate. |
| FR4 | While open, Tab and Shift+Tab MUST stay inside the content and wrap at both ends, and a node outside MUST be rejected by `FocusManager::allows_focus`. | The trap is what makes the modal real for keyboard and screen reader (use-focus-trap rules 7 and 8). |
| FR5 | On close focus MUST return to the node that held it when the Dialog opened, if that node is still attached, visible and focusable; otherwise focus MUST stay where it is. | A keyboard user must land back where they were (WCAG 2.4.3); the host already does this. |
| FR6 | With `dismissOnEscape`, Escape and Back MUST close the Dialog and MUST be consumed. Without it, the Dialog MUST consume them and the overlay search MUST stop at it. | A modal owns the keyboard; nothing beneath it may react (overlays section 10.2, `dismiss_top`). |
| FR7 | A press outside MUST NOT close the Dialog unless `dismissOnOutside` is true. The scrim MUST take every pointer hit the content does not. | Destructive actions need an explicit choice, not a stray click (overlays section 10.1). |
| FR8 | Closing MUST cancel async work the content started; no completion, timer or effect callback of the Dialog MAY run after its close. | A callback after teardown is a dangling write (ADR-025, overlays section 5). |
| FR9 | Opening, closing and mounting MUST happen at a frame boundary. A call made mid-frame records a request that the next `begin_frame` applies. | No mid-frame layer mutation (overlays sections 2 and 10.1). |

| State | Carried by | Painted by |
|---|---|---|
| closed | No entry and no layer node | nothing |
| opening (pending) | Entry recorded, not mounted | nothing |
| open | Content root with role `dialog`, `aria-modal="true"` | `base`, `size:x` |
| closing | Entry closing; content still present until unmount | `base` |
| focus-visible | `:focus-visible` on the focused descendant | the shared focus ring tokens |
| nested (below another modal) | Tree order and the modal stack | `base`, dimmed by the inner scrim |

| Id | Rule |
|---|---|
| ORD1 | `dismissOnEscape: false` beats Escape and Back: the Dialog stays and stops the overlay search. |
| ORD2 | With nested modal Dialogs, the inner one is topmost; closing it restores focus into the outer Dialog, never to the page. |
| ORD3 | A host dismissal followed by `open: false` closes the entry once; the close is idempotent and no second `onOpenChange` is emitted. |
| AV1 | A theme may change colour, radius, padding, shadow, maximum width and the backdrop treatment. It may not change the layer, the trap, the dismissal defaults or which parts exist. |
| AV2 | A size tier may only change width and spacing, never the regions present or their order. |
| PR1 | Opening mounts at the frame boundary and allocates only in the mount callback. A settled open Dialog MUST NOT allocate per frame. |
| PR2 | A closed Dialog MUST cost nothing: no layer node, no focus work and no layout (`OverlayHost` creates its layers on first use). |
| PR3 | A theme or size change MUST NOT relayout the page behind the scrim. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The content root has role `dialog` and `aria-modal="true"`; a visible modal makes every earlier node inert in the semantics tree (`BuildStats::skipped_inert`). | 4.1.2 |
| AR2 | The Dialog MUST have an accessible name, taken from `title`. A Dialog without `title` is a compile error, not a nameless dialog. | 4.1.2 |
| AR3 | A `description` SHOULD be associated with the dialog so a screen reader reads it after the name. Until `aria-describedby` is resolved this is an evidence gap, not a promise. | 1.3.1 |
| AR4 | Initial focus MUST land inside the Dialog and MUST be visible on first paint. | 2.4.3, 2.4.7 |
| AR5 | The focus trap MUST NOT be an inescapable keyboard trap: when the Dialog is dismissible, Escape MUST leave it. | 2.1.2 |
| AR6 | Closing MUST restore focus to the opener (FR5); focus MUST never fall to the document root. | 2.4.3 |
| AR7 | The close control MUST be at least 24 by 24 px, with a focus ring of at least 2 px at 3:1 against the Dialog and the surface. | 2.5.8, 1.4.11 |
| AR8 | Title text MUST meet 4.5:1 against its surface; the Dialog boundary SHOULD meet 3:1 where the shadow is the only separation. | 1.4.3, 1.4.11 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `dialog` | target | The component's own box inside the host content root; carries the size class. |
| `header` | target | Holds the title and the close control. |
| `title` | target | The visible title; the proposed source of the accessible name. |
| `body` | target | The content slot and the description. |
| `footer` | target | The action row; Buttons are the caller's children. |
| `close` | delegatesTo Button | The close affordance is a ghost, icon-only Button, so target size and focus ring are Button's. |
| scrim | none (delegatesTo OverlayHost) | The host creates it with class `tessera-overlay-scrim` and an inline colour; it is not a part and a theme cannot restyle it. |

- **Attributes:** `data-size` is the ADR-064 item 5 spelling for the size tier, but `data-*` is
  rejected by the JSX subset and is not a selector input today, so the size is a class suffix
  (`tdlg-sm`) until that changes. State is carried by presence in the modal layer and by
  `:focus-visible`; there is no closed state to style.
- **Variables:** `--dialog-max-width` (default from `--size-container-md`), `--dialog-padding`,
  `--dialog-gap`. Private: `--_dialog-title-gap`.
- **Theme keys:** `base`, `size:sm`, `size:lg`. Dismissal and focus are not theme keys.
- **Tokens read:** `--color-background-surface`, `--color-text-primary`, `--color-text-muted`,
  `--color-border`, `--radius-container`, `--shadow-high`, `--spacing-*`, focus tokens.

## 7. Relationships

- **Composes:** Heading (title), Text (description), Button (close and footer actions), Icon.
- **Hooks:** none directly. The host owns the trap; `useScrollLock` is not needed because the scrim
  takes the wheel target. `useAnnounce` is available for content that changes while open.
- **Layer:** the modal layer of `OverlayHost` (`include/tessera/ui/overlay/overlay.hpp`), opened by
  `AppHost::open_overlay`/`close_overlay`. The TSX surface is the proposed `<Overlay layer="modal">`
  of [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md); until it is accepted the
  primitive is `packages/tessera-ui/primitives/DismissableLayer.tsx`, which is inline and not modal.
- **Families:** Overlay, tier 6 composites (ADR-064 item 3); AlertDialog shares this anatomy.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | Evidence gap: no Dialog. Host half: `overlay_host` (`test_modal_blocks_pointer_and_traps_focus`) | open | Base takes a hit behind it |
| FR2 | Evidence gap: no controlled overlay in TSX; host half: `overlay_binding` (`test_dismissal_reaches_owner`) | open, closing | Entry closes without `onOpenChange` |
| FR3 | Evidence gap: no Dialog. Host half: `overlay_host` (`test_modal_blocks_pointer_and_traps_focus`) | open | Focus stays on the opener |
| FR4 | Evidence gap: no Dialog. Host half: `focus_trap` (`test_tab_traversal_stays_inside`) | open | Tab leaves the dialog |
| FR5 | Evidence gap: no Dialog. Host half: `focus_trap` (`test_release_restores_focus`) | closing | Focus lost to the root |
| FR6 | Evidence gap: no Dialog. Host half: `overlay_dismiss` (`test_escape_and_back`) | open, non-dismissible | Escape closes a non-dismissible dialog |
| FR7 | Evidence gap: no Dialog. Host half: `overlay_dismiss` (`test_press_outside`) | open | Outside press closes |
| FR8 | Evidence gap: no Dialog; no cancellation test | closing | Callback after close |
| FR9 | Evidence gap: no Dialog. Host half: `overlay_host` (`test_lazy_and_frame_boundary`) | opening | Tree changes mid-frame |
| ORD1 | Evidence gap: no Dialog; `overlay_dismiss` covers the host's stop rule only | open | Escape passes to the page |
| ORD2 | Evidence gap: no nested Dialogs to test | nested | Focus skips the outer dialog |
| ORD3 | Evidence gap: no Dialog. Host half: `overlay_host` (`test_handle_lifetime_and_close_if`, closing twice reports false) | closing | Two dismiss callbacks |
| AR1 | Evidence gap: no Dialog. Host half: `overlay_host` (`test_modal_semantics`) | open | Page not inert |
| AR2 | Evidence gap: no Dialog; no compile-time name check | open | Nameless dialog |
| AR3 | Evidence gap: `aria-describedby` is accepted but the accessibility tree resolves only `aria-description` (`src/ui/accessibility/a11y_tree.cpp`) | open | Description not read |
| AR4 | Evidence gap: no Dialog. Host half: `overlay_host` | open | Focus off-screen |
| AR5 | Evidence gap: no Dialog | open, dismissible | Escape does nothing |
| AR6 | Evidence gap: no Dialog. Host half: `focus_trap` (`test_release_restores_focus`) | closing | Focus at the root |
| AR7 | Evidence gap: no Dialog; Button's target-size test does not exist either | open | Close target under 24 px |
| AR8 | Evidence gap: no contrast test for a dialog surface | open | Title under 4.5:1 |

## 9. Current state

No `Dialog.tsx` exists. `packages/tessera-ui/primitives/DismissableLayer.tsx` is implemented and
tested (`primitives`), and it is the primitive a Dialog is built on today. It is not a modal: one
`View` with `role="dialog"`, `tabIndex={-1}`, `aria-label`, `display: none` while closed, and a
key-guarded `setOpen(false)` on Escape. It has no scrim, no `aria-modal`, no focus trap, no focus
restore, no outside-press policy and no controlled `open`.

What the engine already provides (`OverlayHost`, `docs/specs/overlays-and-layers-v1.md` section 10):
the modal layer and scrim, `role="dialog"` and `aria-modal="true"`, the trap and restore, Escape and
Back dismissal with the modal stop rule, outside-press policy, the failed-mount fallback and the
a11y inert rule. Tests: `overlay_host`, `overlay_dismiss`, `overlay_placement`, `overlay_binding`.

Gaps against this spec:

- **TSX cannot open an overlay.** The declarative `<Overlay>` is [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md),
  still Proposed and owner-gated; the engine half (`OverlayBinding`) is built. Tracked by #1059 and
  #1052. No Dialog can land before it.
- **The content root is named from `OverlaySpec.id`.** `OverlayHost` writes `aria-label` from `id` on
  the node that carries `role="dialog"`; a TSX component's own root is a child of that node and
  cannot set `aria-labelledby` on it. Name-from-`title` (AR2) therefore needs an API to name the
  content root, or `id` has to become the name. No issue yet — file before implementation.
- **The scrim is host-owned and hard-coded.** It is `rgba(0, 0, 0, 0.32)` inline with class
  `tessera-overlay-scrim`; it is not a part and reads no token, so ADR-064 item 5's "one target per
  painted part" does not hold for it. No issue yet — file before implementation.
- **`data-*` is rejected.** ADR-064 item 5 promises `data-variant`/`data-size` for styling; the JSX
  subset rejects `data-*` (`common-and-events.md` section 1) and `SceneStyleTree` exposes only
  `role` and `aria-*` as selector attributes (`src/ui/style/scene_style_capture.cpp`). Variants are
  classes today. No issue yet — file before implementation.
- **`aria-modal` cannot be written from TSX.** The schema's common prop table has no row for it; only
  the C++ host sets it (`aria-live` has a row since issue #1077). No issue yet — file before implementation.
- **No `aria-describedby` resolution.** The prop is accepted (ADR-066 item 1) but the semantics tree
  reads only `aria-description`, which is not a TSX prop. No issue yet — file before implementation.

## 10. Decisions and open questions

- **DEC1:** A Dialog is a modal-layer overlay, not a portal and not an inline `display:none` layer.
  Portals are rejected in V1 (`component-model-v1.md` section 8) and the host already owns the
  scrim, trap and restore.
- **DEC2:** `open` is controlled (ADR-081 item 2). A dismissal is a request to the owner, so the
  owner can refuse it.
- **DEC3:** Outside-press dismissal is off by default; Escape is on. This matches the overlay
  defaults for dialogs and the "destructive actions need an explicit choice" rule.
- **DEC4:** `title` is required rather than optional with an `aria-label` fallback: one name source
  is easier to audit than two.
- **DEC5:** The close affordance is a Button, not a raw icon node, so its target size and focus ring
  are already specified.
- **DEC6:** AlertDialog reuses this anatomy and states only its differences, so the two cannot drift.
- **Open:** whether Dialog ships only after ADR-081 is accepted, or also gets a C++-only host path
  for native callers; whether content state survives a close (today the entry unmounts); whether a
  size tier is a prop or a width variable.
