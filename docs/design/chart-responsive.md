# Chart responsive rules

Status: implemented. `options.responsive` (`chart_responsive.hpp`), the `responsive: [{ breakpoint,
options }]` of the ApexCharts feature list as overrides of the few options a small chart changes, not a
second options branch.

## 1. A rule

`ChartResponsiveRule` has a match and an override.

- **Match**: `max_width` (the chart is at most that many logical pixels wide, inclusive) or `size_class`
  (the chart width falls in that `responsive::SizeClass` bucket). With neither, a rule never matches.
- **Override** (every field optional): legend show and position, data labels, title and subtitle,
  x and y labels, axis titles, tick amounts, `font_scale` (0.5..2, clamps each font to 6..72 px), marker
  size, stroke width, bar column width, grid.

Matching rules apply in author order, later ones winning. `resolve_chart_responsive(spec, width)` returns
the spec with the matching rules applied and **no rules left**, so resolving twice changes nothing (a font
scale must not apply twice). The options chart resolves on construction and on every `set_spec`,
`update_series`, `update_options` and `append_data`, from the spec as authored; `spec()` returns the
resolved one. The width is the raster width over the text context's device scale (logical pixels).
Resolution happens when the chart is built or replaced, never per frame; a chart that crosses a
breakpoint is a new spec, so the tween matches its items by key like any update.

## 2. Mapping to the stylesheet

The rule's buckets are the ones the stylesheet and `useBreakpoint()` use
([`responsive.md`](responsive.md)): compact below 600, medium 600 to 839, expanded from 840
(`responsive/size_class.hpp`, one source). A rule with `size_class = Compact` and a stylesheet block
`@container chart (max-width: 599px)` describe the same bucket; the chart evaluates against **its own
width** (container-query semantics). An app that wants the window width instead passes the window
width to `resolve_chart_responsive` itself, which is what a `@media (max-width: ...)` block means.
Validation: `TESSERA_CHART_RESPONSIVE`.

## 3. Tests

`chart_update` (`responsive_rules`: matching, order, idempotence, raster at device scale, update keeps
the rules) and the pixels in `chart_states_golden` (`responsive_light`, `responsive_dark`: a wide, a
medium and a compact chart of one spec).
