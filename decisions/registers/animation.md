# Animation decision register

One living entry point for animation decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `animation`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-034](../ADR-034-interaction-and-overscroll-animation.md) — Interaction animation and overscroll effects — **Implemented**.
- [ADR-035](../ADR-035-view-transitions.md) — View transitions (global UI transitions) — **Implemented**.
- [ADR-090](../ADR-090-no-imperative-animation-apis.md) — No imperative browser timing or animation API — **Implemented**.
- [ADR-135](../ADR-135-motion-timeline.md) — A declarative motion timeline for animated figures — **Implemented**.
- [ADR-139](../ADR-139-element-transitions.md) — Element transitions in V1: `AnimatePresence` and `SharedElement` lower from TSX, commit state first, animate paint only, and stay bounded — **Accepted**.
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the animation specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/specs/scroll-and-gestures-v1.md`](../../docs/specs/scroll-and-gestures-v1.md#10-deferredopen-questions)**

- **specs/scroll-and-gestures-v1.md#1** — Typed profiles resolved by HAL: iOS/macOS stretch, Android stretch with legacy glow, Windows/Linux none for wheel and stretch for touch; reduced motion clamps at once. Tuning edits profile data only. _resolved; ADR-034 items 6 and 7 plus spec section 3.1 fix the modes, resistance formula and reduced-motion rule, so only constants remain, which are data rather than design._
- **specs/scroll-and-gestures-v1.md#2** — No velocity handoff across a native or custom surface boundary in V1; declared custom-element scroll is independent and never chained. Trigger: an embedded native scroller ships beside a Tessera container. _DEFERRED; G-06 only defines declared internal scroll; handoff needs a foreign velocity contract per platform that does not exist yet._
- **specs/scroll-and-gestures-v1.md#3** — Overlay scrollbars only (8 px visual, 24 px hit), painted while scrolling and faded out 500 ms after the last scroll on the fixed-step clock; scrollbar-gutter is the only gutter control. _resolved; G-07 fixes overlay scrollbars and section 6 keeps them out of layout; one deterministic timer avoids per-platform timing and stays golden-testable._
- **specs/scroll-and-gestures-v1.md#4** — Core ships only None/Glow/Stretch/Bounce/Platform; refresh and custom effects become a library component over OverscrollState. Trigger: the component library ships after V1 (ADR-032). _DEFERRED; ADR-034 keeps core to five modes and ADR-033 section 4 defers custom effects, so core must not grow before Big Step C is proven._
- **specs/scroll-and-gestures-v1.md#5** — Anchor on (UiId, ItemKey) plus offset within the item, captured at the first stable visible item and reapplied on insert/remove; the anchor item is realized before it is measured. _resolved; Section 6 and virtualization section 6 already define key anchoring, so no estimator heuristic or guessing is required._
- **specs/scroll-and-gestures-v1.md#6** — Pinch/rotate never transform scroll content in V1; the arena gives the gesture to a custom element that declared it, otherwise it is cancelled and taps still work. _resolved; G-06 restricts custom elements to declared gestures and ADR-034 keeps content transforms to visual overscroll, so content zoom has no contract._

**[`docs/specs/animation-v1.md`](../../docs/specs/animation-v1.md#10-deferredopen-questions)**

- **specs/animation-v1.md#1** — No scroll-driven timelines and no per-element view-transition-name in V1 or V1.1; only whole-window root transitions. Trigger: V1.1 shader effects plus a scroll-timeline model. _DEFERRED; ADR-033 section 4 defers both; ADR-035 item 6 allows root only and rejects other names with a diagnostic._
- **specs/animation-v1.md#2** — V1 uses the section 7 asymptotic resistance with max = min(viewport*ratio, px cap) and the damped spring with the section 3.1 stop thresholds; platform numbers are profile data. _resolved; ADR-034 item 5 and the spec fix the curve shape and stop epsilon, so only constants vary and they can change without an API or spec revision._
- **specs/animation-v1.md#3** — Pull-to-refresh and custom effects are library components over OverscrollState. Trigger: the bundled component library ships after V1 (ADR-032, G-25). _DEFERRED; ADR-034 keeps core to five modes and ADR-033 section 4 defers custom effects, protecting V1 scope discipline._
- **specs/animation-v1.md#4** — No layout-property animation; `animation-composition` composes onto the underlying value for numbers, lengths, colours and `transform` (animation-runtime/ section 17), every other overlay stays last-writer-wins per target and property. Trigger: typed @property custom properties land in V1.1. _DEFERRED; style_overlay applies one winning sample per property and layout animation needs a relayout model; stylesheet section 9 puts @property at V1.1._
- **specs/animation-v1.md#5** — Interpolate in 8-bit sRGB as ui/style/color/color.hpp does. Trigger: HDR or wide-gamut output lands (HdrChanged/ColorGamutChanged, ADR-023), then widen the interpolation space. _DEFERRED; The texture baseline is R8G8B8A8_UNORM sRGB (resources.md section 3), so another interpolation space would not change output today._
- **specs/animation-v1.md#6** — Core overscroll never triggers haptics or audio; apps wire platform feedback themselves. Trigger: a HAL haptics service lands with Android support (Big Step F). _DEFERRED; ADR-034 keeps the effect visual and deterministic, and ADR-020/ADR-024 keep OS feedback below the HAL boundary._

**[`docs/design/animation.md`](../../docs/design/animation.md#11-deferredopen-questions)**

- **design/animation.md#1** — No additive composition in V1: one winning sample per target and property (last writer). Trigger: typed @property custom properties and multi-source composition land in V1.1. _DEFERRED; ui/animation/style_overlay.hpp overlays a single sample per property, and stylesheet section 9 puts @property at V1.1._
- **design/animation.md#2** — No scroll-timeline animation in V1. Trigger: a scroll-timeline model is designed after the B2 scroll core and Big Step E data-heavy slices ship. _DEFERRED; ADR-033 section 4 defers scroll-driven animation; the runtime is fixed-step time based today (ui/animation/runtime.hpp)._
- **design/animation.md#3** — Shared-element transitions stay out of V1 and V1.1; only whole-window root transitions. Trigger: node identity and layout interaction are designed after V1.1 (ADR-035 item 6). _DEFERRED; ADR-035 item 6 supports root only and records per-element transitions as unanswered with no release._
- **design/animation.md#4** — Springs are a component/runtime API (useAnimatedValue, ui/animation/spring_runtime.hpp), not a CSS easing; CSS keeps linear, cubic-bezier and steps only. _resolved; The spring runtime and retargeting already live outside the style system, and adding a CSS spring() would need ADR-016 spec work with no consumer._
- **design/animation.md#5** — sRGB only, as implemented. Trigger: HDR or wide-gamut output lands (HdrChanged/ColorGamutChanged, ADR-023), then widen interpolation and goldens together. _DEFERRED; Texture baseline is R8G8B8A8_UNORM sRGB and ADR-019 quality tiers do not include gamut._
- **design/animation.md#6** — Numeric profiles are HAL-derived data (iOS/macOS stretch, Android stretch with glow, Windows/Linux as spec section 3.1); tuning changes constants, not the contract. _resolved; ADR-034 items 2 to 6 make animation-v1 normative and this design note rationale-only, so curve questions belong to the spec constants._
- **design/animation.md#7** — No core haptic or audio coupling. Trigger: a HAL haptics service exists (Android first, Big Step F); apps may already call platform feedback directly. _DEFERRED; ADR-034 keeps the effect visual and deterministic and ADR-020 puts OS feedback below the HAL._

**[`docs/specs/view-transitions-v1.md`](../../docs/specs/view-transitions-v1.md#13-open-questions-no-decision-yet)**

- **specs/view-transitions-v1.md#1** — Any view-transition-name other than root is a diagnostic in V1 and V1.1 (per-element names are specified separately in `element-transitions-v1.md`, stage 2, proposed; the root transition itself is not implemented, #1314). Trigger: node identity and layout interaction are designed after V1.1 (ADR-035 item 6). _DEFERRED; The spec's out-of-scope list, the section 5 table and ADR-035 item 6 all reject it with no release scheduled._
- **specs/view-transitions-v1.md#2** — Whole-window only. Trigger: per-element transitions land first, because a subtree transition is the same identity and layout problem (ADR-035 item 6). _DEFERRED; ADR-035 item 6 supports root only and lists subtree transitions as unanswered with no release._
- **specs/view-transitions-v1.md#3** — Update stays synchronous setters; async/await in the update function is a compile error. Trigger: async-data gains a designed wait or suspend state and a compiler rule for it. _DEFERRED; ADR-035 item 1 restricts callbacks to hook setters and section 3.1 makes async a compile error, so there is nothing to wait on in V1._
- **specs/view-transitions-v1.md#4** — One pass, no blend, filter, mask or general clip-path; only circle, inset and ellipse SDF clips. Trigger: the renderer gains a general filter or blend pass (ADR-004 work). _DEFERRED; The section 5 table and section 7 not-allowed list forbid them, and SDF clipping reuses the existing rounded-rect path (ADR-035 item 4)._
- **specs/view-transitions-v1.md#5** — A and B stay window-sized under viewTransitionMaxMb (64 MiB default). Trigger: skip rate above about 5% on supported 4K and larger devices, measured in diagnostics. _DEFERRED; Section 9 budgets both textures and accepts a skip; reduced-resolution A adds resampling rules and would break fixed-progress goldens._
- **specs/view-transitions-v1.md#6** — Composition always renders the new tree into B. Trigger: profiling shows the second full-window render is a material cost on a low-end target. _DEFERRED; Section 4 makes B the deterministic composed input and forces full-window damage; direct drawing would break clip and interruption semantics._
- **specs/view-transitions-v1.md#7** — Compose premultiplied sRGB only. Trigger: HDR or wide-gamut output (HdrChanged/ColorGamutChanged, ADR-023) lands and needs transition parity. _DEFERRED; Section 7 bindings are premultiplied-alpha sRGB, matching the R8G8B8A8_UNORM baseline in resources.md section 3._
