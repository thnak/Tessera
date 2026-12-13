# ADR-136: A component host is `display: contents` by default

- Status: **Accepted**
- Date: 2026-12-13
- Related: [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base), [ADR-047](ADR-047-component-library-layers-and-design-language.md) (component parts), [ADR-063](ADR-063-browser-matching-user-agent-defaults.md) (user-agent defaults), [ADR-133](ADR-133-multi-root-components.md) (hostless instances), [stylesheet-v1](../docs/specs/stylesheet-v1.md) section 7, issue [#1237](https://github.com/thnak/Tessera/issues/1237)

## Context

A single-root component instance is a host node (`set_component_name`, `emit_composition.cpp`) with the callee's root as its only child. The host had no `display` of its own, so it laid out as a flex box and shrink-wrapped its root: `flex-grow` or a cross-axis stretch on the root never reached the caller's parent, because the host was the flex item. Every layout-shaped library component and sample therefore hand-wrote an author type-selector rule `Component { display: contents; }` (`layout.css` for `Stack`/`Spacer`, `menu.css`, `select.css`, `calendar.css`, notes' `app.css`, guibench, the gallery). ADR-133 rejected `display: contents` as the mechanism for multi-root instances because layout, hit-testing and a11y would each have to skip the node — but a single-root host's root is a real element that needs a box, and the host is the box that traps its sizing.

## Decision

1. **The cascade defaults a component host to `display: contents`.** `CompiledStyleSheet` feeds one synthetic declaration at user-agent origin for a `component_host` node (`add_host_display`, `compiled_stylesheet.cpp`): below every author, theme and inline declaration, above nothing else. No rule is added and no name is matched, so it works for user components the framework has never seen.
2. **Any sheet can give a host a real box back.** `Stack { display: flex; }` in an author sheet wins by origin, which is also how the pre-existing library type-selector rules keep working unchanged (they now restate the default).
3. **A root that observes its own size needs no exemption.** The observation is attached to the root node, not the host, and reads that node's box from the layout read model; Yoga lays the root out as a real flex/grid item through a contents host, so the delivered size is the root's own. (An early draft of this landing exempted such hosts in codegen with an inline `display`; it was dropped once the splice and the read-model lookup were checked — it would also have nested a second boxed host for a root that is itself an instance.)
4. **Multi-root instances are untouched.** They have no host node (ADR-133); their roots already join the caller's parent.
5. **A host's own box styling stops contributing space.** Margin, sizing and stretch that a sheet puts on the host name (`.g-row > * { margin-inline-end: … }`, a root's `width: 100%` the host used to shrink-wrap) now apply to a box-less node and no longer affect layout: Yoga splices the root into the parent's formatting context and the host's margins are not read. Callers that space components by targeting the host must target the callee root instead (a class on the root element, or `gap` on the container).
6. **Declared flex factors on a host travel to the item below it.** Yoga lays a contents host's children out as the nearest boxed ancestor's flex items and reads `flex-grow`/`flex-shrink` from those children, so a factor the cascade aimed at the host would be silently dropped - including the common `.parent > * { flex-shrink: 0 }` idiom, whose loss does not merely shift layout but, past a definite-height container, lets Yoga's freeze-out pass collapse the items to zero. To keep the host transparent for the idiom its own library sheets use, a factor the host's computed style itself declares (its own cascade delta, not the registry default) is forwarded through a chain of contents ancestors to the first real box, filling only factors that box does not itself declare. This is a deliberate deviation from browsers (where the factor on a `display: contents` element is inert): it is better than the silent collapse, it is narrow (grow/shrink only, first item only, declared only), and an item's own declaration always wins.

## Consequences

- Library sheets and samples no longer need the type-selector workaround for layout sharing; existing rules restating the default are harmless and are removed where this landing touches them.
- A host that a caller styles for its own box (background, border, padding on the component name) must now say so explicitly; before, it inherited a shrink-wrapped box silently. This is the breaking edge, named here so a surprised golden diff is audited against it rather than assumed correct.
- The gallery's lavapipe goldens moved broadly (58 of 83) exactly along this edge — button rows pack, full-width roots stop stretching the host chain, column gaps collapse — and were regenerated from lavapipe and audited band by band against the baseline before landing; the families with no host-box styling (charts, datagrid, foundations, lists, safe-area, swatch, tables) did not move at all.
- The matched-rules memo keys the default with a sentinel item: a universal selector matches hosts and plain nodes alike, and without the sentinel the two would share a memo entry and its `display`.
- Decision 6 is pinned by `component_host_layout` (a shrink declaration on the host holds the items' heights past a definite container; an item's own declaration overrides it) and by the wavec runtime suite, whose popover/menu/select cases were the ones that collapsed without it.

## Alternatives rejected

- **A UA-sheet rule per component name.** The UA sheet cannot name user components, and a universal `:not(...)` selector does not exist in the matcher.
- **Codegen emitting `display: contents` on every host.** An inline declaration cannot be overridden by an author sheet without `!important`, and it would live on the node where the cascade already has a weaker, correct place for a default.
- **Hostless single-root instances (extend ADR-133).** A single root is one node; splicing it into the caller would remove the host that `::part()` matching, refs and conditional branches attach to, for the same layout result the default already gives.
