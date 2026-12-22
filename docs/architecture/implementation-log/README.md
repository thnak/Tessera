# Implementation log, parts

[`implementation-log.md`](../implementation-log.md) is the main narrative (Big Steps B2, B3 and C up
to 2026-11-21). It is at its 600-line hard limit, so later days are split out here by theme.

- [`canvas-viewport-2026-11-27.md`](canvas-viewport-2026-11-27.md) — one day on the Studio canvas
  path: the viewport clamp (#690 slice a), the device scale the preview never applied (#599), the
  page-side size gate and #598 that did not reproduce, the drag-resize handles (#690 slice b), and the
  `-webkit-mask*` aliases that closed #617.
- [`header-reach-2026-12-19.md`](header-reach-2026-12-19.md) — `scripts/include_reach.py` and its budget;
  `computed_value.hpp` split so a colour or aggregate edit no longer rebuilds every scene node user
  (`color.hpp` 1531 to 443 TUs).
- [`codegen-compile-once-2026-12-19.md`](codegen-compile-once-2026-12-19.md) — each generated base is
  compiled once, in the developer `X.cpp` (`extern template` plus explicit instantiation in the CLI
  scaffold): design answers and the gallery build-time numbers; and the removal of `inline` from the
  member bodies, without which every parent still compiled its children's bodies.
- [`codegen-areas-2026-12-19.md`](codegen-areas-2026-12-19.md) — `src/compiler/codegen/src` split into fourteen area folders and libraries, with a layering gate
- [`style-areas-2026-12-19.md`](style-areas-2026-12-19.md) — `src/ui/style` split into twelve area folders
  and libraries (`core` to `theme`), the layering gate, the one symbol cycle found with `nm`, and the
  honest before/after rebuild numbers (reach and relinks do not change; consumers can now narrow).
- [`style-consumers-2026-12-19.md`](style-consumers-2026-12-19.md) — every target links the style areas it
  calls (found with `nm`), the `style-consumers` gate, the consumer matrix and the relink numbers
  (theme edit 1185 to 534 executables; values/selector/colour/properties barely move, and why).
- [`style-seam-2026-12-19.md`](style-seam-2026-12-19.md) — a `computed` style area below the cascade,
  `tessera_scene_style` glue, layout/paint/text/frame linking no cascade: selector and properties edits
  906 to 627 and 903 to 624 relinked executables, what `values`/`color` and `tessera_animation` still cost.
- [`foundation-value-2026-12-19.md`](foundation-value-2026-12-19.md) — a foundation value layer (`tessera_value`) below the style engine; colour and value parser edits 920 to 644 and 908 to 632 relinked executables, properties 624 to 518, what stays (animation, text-building tests, the foundation itself).
- [`animation-split-2026-12-19.md`](animation-split-2026-12-19.md) — `tessera_animation` links no cascade; the view-transition pseudo resolver is `tessera_animation_style`; cascade and selector edits 518 to 412 and 521 to 415 relinked executables, colour and value parsers unchanged (animation parses text).
- [`generator-writes-2026-12-19.md`](generator-writes-2026-12-19.md) — build-time generators write only
  when the content differs (`tessera::detail::write_if_changed`): a theme edit goes from 534 relinks and
  56 recompiles to 268 and 1, a properties edit from 1149 to 903 relinks.
