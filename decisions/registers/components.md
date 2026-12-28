# Components decision register

One living entry point for components decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `components`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-029](../ADR-029-interaction-completeness.md) — Interaction completeness: text editing, scrolling, overlays, forms — **Implemented**.
- [ADR-032](../ADR-032-bundled-component-library.md) — Bundled component library and design tokens — **Implemented** (amended by ADR-047).
- [ADR-047](../ADR-047-component-library-layers-and-design-language.md) — Component library layers, theme versioning, design language and coverage — **Implemented** (amends ADR-032; amended by ADR-064).
- [ADR-109](../ADR-109-data-grid.md) — A data grid built from controlled TSX parts and plain C++ models, over the table roles — **Implemented** (amended by ADR-155).
- [ADR-117](../ADR-117-map-chart-family-surface.md) — Map chart family surface, records and sample pack — **Implemented**.
- [ADR-144](../ADR-144-menu-aim-hover-intent.md) — Menu-aim hover intent as a behavior hook, with a host-owned wake deadline — **Implemented**.
- [ADR-155](../ADR-155-data-grid-footer-slot-and-variants.md) — `DataGrid` is a frame with a footer slot; paging lives in variant components — **Accepted** (amends ADR-109).
- [ADR-160](../ADR-160-option-collections.md) — Option lists report the query, select by id and share one virtualized listbox — **Accepted**.

### Proposed

- [ADR-064](../ADR-064-astryx-style-component-system.md) — The first-party UI library follows Astryx's system design: catalogue, anatomy, theme model and behavior hooks — **Proposed** (amends ADR-047).
- [ADR-156](../ADR-156-data-grid-editing.md) — Grid editing is a `GridEditor` with its own save queue; inline and dialog are two presentations — **Proposed**.
- [ADR-161](../ADR-161-data-grid-outline.md) — Grouped and tree grids are one flat outline of visible rows — **Proposed**.
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the components specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/design/component-library.md`](../../docs/design/component-library.md#9-deferredopen-questions)**

- **design/component-library.md#1** — Icons are not V1 core: when the library ships, pick one OFL/Apache-2.0 set, record it in dependencies.md and notices, and vendor only used glyphs. _DEFERRED; ADR-013 and ADR-032; trigger: first icon-bearing component (library ships after V1)._
- **design/component-library.md#2** — already decided: editing, grouping and pivot are deferred; the initial DataGrid is virtual rows/columns, sort, resize/reorder, selection, keyboard. _resolved; component-library.md section 8.1; G-25 gap resolution._
- **design/component-library.md#3** — Fonts stay app assets; an optional tessera-ui-fonts subpackage (OFL, own SemVer and notices) is the only bundled pack, and core ships no fonts. _resolved; component-library.md section 8.1; ADR-013._
- **design/component-library.md#4** — Token renames keep tokenVersion major plus a checked-in mapping; the codemod ships with the library. Trigger: the first tokenVersion 2 cut, after V1. _DEFERRED; component-library.md section 8.1 (SemVer and migration); library ships after V1._
- **design/component-library.md#5** — Charts and 3D ship as separate custom-element packages on the library roadmap, never as core components or renderer changes. _resolved; component-library.md section 3; ADR-028 and ADR-032._

**[`docs/design/accessibility.md`](../../docs/design/accessibility.md#9-open-questions)**

- **design/accessibility.md#1** — Explicit semantics are required for interactive, custom and 3D nodes; inference is limited to text/label names and roles from intrinsics. _resolved; a11y-v1.md §12 + G-18/Q-17 already decide this_
- ***design/accessibility.md#2** — Speak the AT-SPI2 D-Bus wire protocol directly from a minimal in-tree client (no libatspi/glib), implementing Application/Accessible/Action/Component/Text/Value plus focus/state/property events. _resolved; ADR-012 static linking + no-LGPL rule; documented in the bridge layer_ **Implemented:** `tessera_accessibility` — D-Bus address parsing + `Transport` seam with a loopback fake (`dbus_address.*`, `dbus_transport.*`), the bounded wire codec with golden bytes (`dbus_wire.*`, `dbus_reader.cpp`, `dbus_message.cpp`), SASL EXTERNAL (`dbus_auth.*`), role/state/interface mapping (`atspi_mapping.*`), Accessible/Application/Action/Component/Text/Value dispatch with actions deferred to a bounded UI-thread request queue (`atspi_bridge.*`, `atspi_methods.cpp`), and a bounded coalescing event queue that emits one signal per delivered event (`atspi_events.*`); spec §12.1 records the subset and limits. plus `AtspiSession` (two-connection handshake state machine, bounded `pump` on one joined worker thread) and read-only `Properties` (spec section 12.1). Tests `a11y_dbus_*`/`a11y_atspi_*` (13 total, no bus daemon or socket needed). Next slice: wire the session into the Linux host (dirty-driven snapshots, actions drained at a tick boundary, `Disabled`/`Timeout` -> accessibility off with a structured diagnostic), then `PropertiesChanged` and reconnect/backoff.
- ***design/accessibility.md#3** — UIA providers are COM objects created and owned by one dedicated MTA bridge thread; the UI thread publishes bounded snapshots and never calls into UIA. _resolved; ADR-021 no UI-thread blocking extended to the a11y bridge; COM MTA rules_ **Implemented:** `src/ui/accessibility/uia_*` - one MTA bridge thread (`uia_apartment_win.cpp`: `CoInitializeEx(COINIT_MULTITHREADED)`, bounded message pump, `RPC_E_CHANGED_MODE` -> `ApartmentUnavailable`), a single-slot drop-oldest `SnapshotHandoff` with reserved buffers (publish is allocation-free, `dropped` counted), `UiaBridge` phases/job ring/16 ms idle wait/5 s liveness/ordered join+restart, the provider surface (IRawElementProviderSimple/Fragment/FragmentRoot plus Invoke/Value/SelectionItem/Selection) with every call marshaled through `run_on_bridge`, and the Windows-only COM adapter behind `if(WIN32)`; the UI thread only publishes and drains the action ring. Spec section 12.2; tests `a11y_uia_*`. Remaining: host wiring (`WM_GETOBJECT`), UIA events, and ITextProvider/ISelectionProvider depth.
- **design/accessibility.md#4** — Expose realized items plus a virtual child count now; item-pattern details (UIA ItemContainer/AT-SPI virtualization) land together with VirtualList emission. _DEFERRED; Virtualized lists are not implemented yet (compiler.md §11 Deferred)_
- **design/accessibility.md#5** — Custom elements must declare role/name/description/value text in their manifest; no OCR or automatic path semantics in V1. _resolved; custom-elements-v1.md manifest contract + explicit-semantics rule_

**[`docs/specs/accessibility-v1.md`](../../docs/specs/accessibility-v1.md#11-deferredopen-questions)**

- **specs/accessibility-v1.md#1** — The bridge layer owns a versioned mapping table (roles, states, actions) per platform; unknown roles map to a generic container with a name and are never dropped. _resolved; a11y-v1.md §5 mapping contract_
- **specs/accessibility-v1.md#2** — Each top-level window exposes its own a11y root and focus scope; focus events carry the window id and no cross-window focus order is synthesized. _resolved; platform-shell-v1.md multi-window model; a11y-v1.md focus rules_
- **specs/accessibility-v1.md#3** — High-contrast token coverage is verified when the component library ships (G-25); until then apps use documented theme tokens. _DEFERRED; No component library implementation yet_
- **specs/accessibility-v1.md#4** — Post-V1 a11y round; no release assigned. _DEFERRED; Spec marks it after V1_
- **specs/accessibility-v1.md#5** — Lands with the Android accessibility backend in Big Step F. _DEFERRED; mobile-integration.md status_

**[`docs/specs/forms-and-validation-v1.md`](../../docs/specs/forms-and-validation-v1.md#9-deferredopen-questions)**

- **specs/forms-and-validation-v1.md#1** — Wizards are composed from multiple Form instances over one model (no dedicated wizard API); file fields are out of V1 until the storage/service layer lands. _resolved; forms-and-validation-v1.md §5 composition model_
- **specs/forms-and-validation-v1.md#2** — Client rules are the only source in V1; server-side schemas land with the services/networking layer. _DEFERRED; Spec marks it not-in-V1_
- **specs/forms-and-validation-v1.md#3** — No cross-window draft merge in V1; the first writer wins and the second window shows a conflict error. _DEFERRED; Multi-window ownership spec not written yet_
- ***specs/forms-and-validation-v1.md#4** — Field stays a library component (no intrinsic wrapper); codegen emits its props through the ordinary component path. _resolved; forms §5 + Q-09_ **Implemented:** library components are injected from `tessera-ui` imports (`src/compiler/lowering/src/library_components.cpp`: `import { Field } from "tessera-ui"` registers an ordinary component ref and its IR declaration — Field props `name`/`label`/`value`/`defaultValue`/`required`/`validators`/`errors`/`onValidate` + the `children` slot; a project declaration of the same name wins), and codegen passes value props through `apply_props()` and callback props as payload-record `std::function` bound on node events, with typed diagnostics for unknown/mis-bound/wrong-type props; generated code contains no validation rules. Tests `forms_lowering`, `forms_codegen`, `forms_codegen_runtime`; goldens `Field`/`FormPage`; spec §5.1 records the prop records.
- **specs/forms-and-validation-v1.md#5** — Field async rules run per field with an epoch token; form-level validation runs only on submit; both drain through CompletionQueue under the per-tick budget. _resolved; Forms core async seam + ADR-021_
- **specs/forms-and-validation-v1.md#6** — Keyed field arrays are supported without virtualization; revisit when a form exceeds 500 fields or per-keystroke validation exceeds 2 ms. _DEFERRED; Measured threshold rule (same as other bounded slogs)_

**[`docs/specs/text-editing-v1.md`](../../docs/specs/text-editing-v1.md#11-deferredopen-questions)**

- **specs/text-editing-v1.md#1** — No persisted undo history in V1; draft text may restore as a value but the undo stack starts empty. _resolved; state-restoration-v1.md §2_
- **specs/text-editing-v1.md#2** — Post-V1; requires the richer selection model and an editor command surface. _DEFERRED; Spec marks after V1_
- **specs/text-editing-v1.md#3** — The candidate window is OS-composed and styled by the platform; the app only positions the preedit/caret anchor via the HAL, including multi-monitor coordinates. _resolved; Native-first HAL rule; spec marks it platform UI_
- **specs/text-editing-v1.md#4** — Best-effort once mobile input translation lands; parity is not a V1 gate. _DEFERRED; Mobile integration is Big Step F_

**[`docs/specs/overlays-and-layers-v1.md`](../../docs/specs/overlays-and-layers-v1.md#9-deferredopen-questions)**

- **specs/overlays-and-layers-v1.md#1** — already decided: G-08 and section 8 - one host per window, extra hosts are explicit and never nested inside another host's layers; cross-window overlays need a window spec and are not V1. _resolved; G-08 fixes host ownership and modal inerting; nested hosts would break the G-09 back/focus ordering._
- **specs/overlays-and-layers-v1.md#2** — Dismiss when the drag passes 25% of sheet height or 800 px/s on release, else the overscroll spring returns it; nested menus dismiss depth-first, child before parent. _resolved; Reuses the ADR-034 damped spring and the G-09 back order; fixed thresholds keep headless and golden scripts deterministic._
- **specs/overlays-and-layers-v1.md#3** — Core ToastService queue is FIFO with at most 3 visible entries, identical keys replace in place, and dismissal is timed plus manual; priority classes are a library concern. _resolved; ADR-029 item 3 makes the toast layer core while ADR-032 keeps styling and policy in the library; a bounded FIFO avoids unowned priority semantics._
- **specs/overlays-and-layers-v1.md#4** — Overlays use ordinary enter/exit transitions on the fixed-step clock (ADR-034 item 8); route and overlay motion run independently and overlays draw above route content. _resolved; ADR-034 item 8 puts overlay effects on the same sampler and interruption rules, and ADR-035 already draws view transitions above overlay layers._
- **specs/overlays-and-layers-v1.md#5** — Primitives: OverlayHost, layer entries and the Dialog/Sheet/Toast entry types are core; styled and policy-rich components stay in the library. _resolved; ADR-029 item 3 requires host, service, focus and back handling in core; ADR-032 owns the product component surface._
- **specs/overlays-and-layers-v1.md#6** — Menu and popover content lays out normally in V1, bounded by a max-item diagnostic. Trigger: VirtualList lands and a real menu needs more than 200 entries. _DEFERRED; Overlay lists are not a V1 slice and virtualization is still design-only; a bounded diagnostic prevents silent huge menus._
