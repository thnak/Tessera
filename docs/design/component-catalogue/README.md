# Component catalogue (Astryx reference)

Status: reference (2026-12-10). This folder is the component list and per-component **anatomy**
that Tessera adopts under [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
items 3 to 5. It records the design, not an implementation: the built components, their specs and
their status stay in [`component-library.md`](../component-library.md),
[`v1-widget-set.md`](../v1-widget-set.md) and the component specs under `docs/specs/components/`
(start from [`_template.md`](../../specs/components/_template.md)).
Where this catalogue and the implementation notes disagree, the code and its tests win.

## 1. Source and provenance

- Reference system: **Astryx** at <https://github.com/meta/astryx>, MIT, reviewed at commit
  `2c21084c7fac805a428b0bf928582505146bc43b` (2026-12-10). The review reads `main` and the
  package-local `.doc.mjs` records (`packages/<package>/src/<Component>/<Component>.doc.mjs`).
- Satellite packages in the same repository: `@astryxdesign/core` (the foundational set),
  `@astryxdesign/charts` (the composable chart shell and marks), `@astryxdesign/richtext`
  (`RichTextEditor`, `RichTextView`), `@astryxdesign/vega` (`VegaChart`) and `@astryxdesign/lab`
  (experimental). The catalogue marks each component's package.
- **No Astryx source, documentation prose or assets are copied.** The catalogue reproduces the
  public component names, the category labels and the *named parts* of each component as
  structural facts, and writes every description in Tessera's own words. Astryx is a design
  reference with no code dependency; the reference commit and license are recorded in
  [`dependencies.md`](../../specs/dependencies.md) and [`THIRD_PARTY_NOTICES.md`](../../../THIRD_PARTY_NOTICES.md).

The chart public API has a second reference, ApexCharts, which is copied only at the level of its
public options surface and typed in Tessera's own records: see
[`chart-options-typed.md`](../../reference/chart-options-typed.md) and
[`chart-apexcharts-parity.md`](../chart-apexcharts-parity.md) section 8. Its pinned commits are the
main library `10db4c71` and the thin wrappers `react-apexcharts` `59cd70c8`, `vue-apexcharts`
`da94b2dd` and `ng-apexcharts` `eb10d6ca` (all 2026-12-08); the license is dual (commercial above a
revenue threshold) and only the `<Chart options series type>` wrapper surface plus the option names
and shapes are reused.

## 2. The anatomy model

Each component is described by its **named parts**, and each part maps to exactly one of four
things in a Tessera spec ([ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 4, template [`_template.md`](../../specs/components/_template.md) section 6):

| Mapping | Meaning |
|---|---|
| `target` | A painted part a theme reaches with `::part(name)`. |
| `inherits` | The part takes its style from the host; no target of its own. |
| `delegatesTo` | Another component owns the part; name it. |
| `none` | Intentionally unstyleable, a reachability gap, or unsettled; the reason is recorded. |

The parts in the tables are the *starting* anatomy. A Tessera component may rename a part when its
model differs (for example `::part()` instead of generated classes), add a part for a state Astryx
carries in code, or drop a part it does not paint. A component's own spec is the authority on its
final parts, states and variables. A `—` in the anatomy column means the upstream record declares no
named parts (common in the experimental `lab` package); the component's own spec supplies them.

Families come from Astryx's shared family contracts (`family:buttons`, `family:input-fields`,
`family:layout-primitives`, `family:layout-regions`, `family:navigation-destinations`,
`family:overlay-dismissal`, `family:action-groups`). In Tessera the same shared rules live in the
component spec that owns them and are linked from siblings, so a family rule is never copied into
each component ([ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 9).

## 3. The catalogue

Twelve categories, in Astryx's display order. The **Tessera** column is one of `Built — <name>`,
`Spec — <name>`, `Partial — <name>`, or `Planned`, and is a snapshot at the status line above.

| Category | File | Components |
|---|---|---:|
| Action | [`action.md`](action.md) | 10 |
| Chat | [`chat.md`](chat.md) | 13 |
| Container | [`container.md`](container.md) | 5 |
| Content | [`content.md`](content.md) | 23 |
| Data Visualization | [`data-visualization.md`](data-visualization.md) | 24 |
| Feedback & Status | [`feedback-and-status.md`](feedback-and-status.md) | 9 |
| Form Controls | [`form-controls.md`](form-controls.md) | 32 |
| Layout | [`layout.md`](layout.md) | 12 |
| Navigation | [`navigation.md`](navigation.md) | 15 |
| Overlay | [`overlay.md`](overlay.md) | 13 |
| Table & List | [`table-and-list.md`](table-and-list.md) | 6 |
| Utility | [`utility.md`](utility.md) | 7 |

The 169 named components include experimental `lab` and `vega` packages, which are recorded so the
catalogue is complete; they are not a V1 commitment. The 28 foundational components and the V1
scope remain in [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 3 and
[`v1-widget-set.md`](../v1-widget-set.md), not here.

## 4. How to use it

1. **Starting a component.** Read its row and its category file for the named parts, then copy
   [`_template.md`](../../specs/components/_template.md) to `docs/specs/components/<Name>.md` and
   fill the anatomy table (section 6) from the parts listed here.
2. **Reviewing a component.** Check that every part in the row has a mapping in the spec, and that
   every state Astryx carries (hover, pressed, focus, disabled, pending, open, selected) has an
   attribute or pseudo-class in the spec's state table.
3. **Comparing scope.** Use the Tessera column to see which families are empty, partial or
   complete; the authoritative built/planned list is still
   [`v1-widget-set.md`](../v1-widget-set.md) section 9.

## 5. Extending or refreshing the catalogue

The tables are generated from the Astryx `*.doc.mjs` records: `name`, `category` and the module's
`anatomy` array. To refresh, clone Astryx at a new commit, extract those three fields, and update a
category file by hand — the generated shape is one row per component and no prose is copied. Record
the new commit here and in [`dependencies.md`](../../specs/dependencies.md). A component Astryx adds
gets a row even when Tessera does not plan it, so the list stays a complete map of the reference.
