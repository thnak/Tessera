# Layout

Structural primitives: stacks, grids, containers, scroll areas and dividers. They arrange
content and paint almost nothing of their own.

Part of the [component catalogue](README.md). Columns: the Astryx public name, the
package it ships in (`core`, `charts`, `richtext`, `vega`, or the experimental `lab`),
its named anatomy parts, and the Tessera component that fills the role today.

| Component | Package | Anatomy (named parts) | Tessera |
|---|---|---|---|
| `AppShell` | core | Page shell; Skip link; Banner; Top navigation; Side navigation; Main content; Mobile nav drawer | Partial — Sidebar + Toolbar |
| `AspectRatio` | core | Ratio box; Content slot | Built — AspectRatio |
| `Center` | core | Container; Content | Built — Center |
| `Divider` | core | Divider group; Rule; Label | Built — [Divider](../../specs/components/Divider.md) |
| `FormLayout` | core | Layout container; Form title; Fields; Footer | Built — Form |
| `Grid` | core | Grid container; Spanning item | Built — Grid |
| `Layout` | core | Layout container; Header; Panel; Content area; Footer | Built — [Layout](../../specs/components/Layout.md) (named slots, ADR-131) |
| `LineClamp` | lab | — | Built — LineClamp |
| `Resizable` | core | Handle; Grip pill; Grab zone | Built — Resizable |
| `ScrollableArea` | core | Viewport; Content box | Built — ScrollableArea |
| `Section` | core | Section container; Consumer content | Built — Section |
| `Stack` | core | Stack container; Item; Content | Built — [Stack](../../specs/components/Stack.md) |
| `TwoPane` | core | Two panes; Hinge gap | Built — [TwoPane](../../specs/components/TwoPane.md) |

`Spacer` is a Tessera addition beyond the catalogue ([spec](../../specs/components/Spacer.md)).
`ScrollableArea` fills the V1 widget set's `ScrollView` slot (issue #1083).
