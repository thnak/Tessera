# ADR-005: Yoga for Flexbox, with a small Grid subset

- Status: Superseded
- Date: 2026-11-07
- Area: layout
- Issues: none
- Superseded-by: ADR-143
- Evidence: Superseded by [ADR-143](ADR-143-layout-formatting-contexts.md) (the accepted LayoutContext decision replaces the Yoga half; grid becomes a context; slice 8 removed the Yoga adapter and the vendored fork from the build).
- Related: [ADR-003](ADR-003-thin-rhi-and-batched-2d-renderer.md) (thin render hardware interface and batched 2D renderer), [ADR-006](ADR-006-text-stack.md) (text stack)

## Context

Tessera exposes a CSS-like layout model. Flexbox is the primary layout for UI panels, toolbars,
and lists; Grid is secondary (dashboards). Implementing Flexbox from scratch is well-known to
be error-prone: intrinsic sizing, min/max constraints, wrapping, gap, baseline alignment, RTL,
absolute positioning, and percentage resolution interact in subtle ways.

Yoga is the production Flexbox engine used by React Native. It is MIT-licensed, C++,
cross-platform, and designed for exactly this use case.

## Decision

1. Use **Yoga** as the Flexbox engine. Do not write a Flexbox implementation in V1.
2. Put a `LayoutEngine` adapter in `src/ui/layout/` that translates our style tokens
   (`flex-direction`, `justify-content`, `align-items`, `gap`, `padding`, `min/max`,
   percentages, absolute positioning) into Yoga nodes.
3. Text measurement is injected into Yoga through a callback backed by the text stack
   ([ADR-006](ADR-006-text-stack.md)). Layout must not rasterize text.
4. **Grid**: implement a small CSS-grid subset on top of Yoga or vendor **taffy** behind a
   C ABI (application binary interface) if the Grid subset cannot be built on Yoga (the criterion is not specified). [V1](../docs/reference/glossary.md) supports:
   - fixed/repeat columns and rows
   - gaps
   - item span
   - basic alignment
   Not in V1: subgrid, masonry, auto-placement with complex dense packing.
5. **Integer-pixel paint alignment**: retain fractional geometry through layout, then round
   once at paint time using a single documented rounding rule. [Golden](../docs/reference/glossary.md) tests must use that
   rounding rule.
6. The adapter is the only place that knows about Yoga. UI code never includes Yoga headers.

## Consequences

### Positive

- Battle-tested Flexbox behavior.
- Text measurement integration is a known problem with documented solutions.
- Swapping the layout engine is possible without changing UI code because only the adapter depends on Yoga.

### Negative / risks

- Yoga's CSS behavior differs from browsers in edge cases (baseline, percentage resolution).
  Document divergences as they are found.
- An extra dependency and build target.
- Grid remains our code and therefore our bug surface; keep it small in V1.

## Alternatives considered

- **Write Flexbox ourselves.** Rejected: high cost, high risk, no differentiation.
- **Use taffy (Rust) for both Flexbox and Grid.** Rejected for V1: adds a Rust toolchain and
  FFI (foreign function interface), and Yoga is already proven in production.
- **Use a browser layout engine (Blink/WebKit).** Rejected: far too heavy; contradicts the
  "no browser in production" goal.
- **Pixel-absolute layout only.** Rejected: unusable for responsive UI.

## Follow-up

- Write [`docs/design/layout.md`](../docs/design/layout.md) covering the style mapping and rounding rule.
- Build a layout test corpus (JSX source + expected boxes) before adding Grid.
- Add Yoga to `third_party/` with its license note.
