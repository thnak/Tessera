# Other elements: Image, Path, Spacer, Scroll, VirtualList, VirtualGrid, ErrorBoundary, Suspense, Overlay, CustomElement, Canvas, Markdown, Lottie

Part of [`jsx-intrinsics-v1`](README.md). Notation: README section 2. Common attributes apply as
stated in [`common-and-events.md`](common-and-events.md) section 1 (its "Not on" column).

## 1. `Image`, `Path`, `Spacer`

Their props, types, required rules and diagnostics are normative in
[`jsx-subset-v1.md`](../jsx-subset-v1.md) section 11.1 and are not copied. This table adds the
lowering and the cases that section does not state.

| Element | Props (11.1) | IR | Children | Events | Ref | `className`/`style` |
|---|---|---|---|---|---|---|
| `Image` | `src` (E, required; an asset path or an `https://` URL, #1300), `alt` (E, required), `fit` (L, default `"contain"`), `decodeSize` (L, default `"display"`), `srcSet` (L), `sizes` (L), `placeholder` (L), `loading` (L, default `"eager"`), `sources` (E) | `props.src`, `props.alt`, `props.fit`, `props.decodeSize`, `props.srcSet`, `props.sizes`, `props.placeholder`, `props.loading`, `sources` | none | `onSizeChange`, `onLoad`, `onError` | `Image` | yes |
| `Path` | `d` (L, required), `viewBox` (L, required), `fill`, `fillGradient`, `stroke`, `strokeGradient` (L, default `"none"`/empty), `strokeWidth` (L, default `1`), `strokeDasharray` (E, default `"none"`), `strokeDashoffset` (E, default `0`), `pathLength` (L), `strokeLinecap` (L, default `"butt"`), `strokeLinejoin` (L, default `"miter"`), `fillRule` (L, default `"nonzero"`), `opacity`, `fillOpacity`, `strokeOpacity` (L, default `1`), `label` (E) | `props.d`, `props.viewBox`, `props.fill`, `props.fillGradient`, `props.stroke`, `props.strokeGradient`, `props.strokeWidth`, `props.strokeDasharray`, `props.strokeDashoffset`, `props.pathLength`, `props.strokeLinecap`, `props.strokeLinejoin`, `props.fillRule`, `props.opacity`, `props.fillOpacity`, `props.strokeOpacity`, `props.label` | none | none | `Path` | yes |
| `Spacer` | `size` (length), `grow` (L, default `0`); one of the two | `props.size`, `props.grow` | none | none | none | no |

- Implied roles: `Image` is `img` (`alt=""` makes it decorative), `Path` is `img` only when `label` is
  present, `Spacer` is always decorative.
- `Image.alt` is an E value of type `string` but must still be present; `alt` absent is
  `TESSERA_JSX_IMAGE_ALT` (11.1). A non-empty literal `alt` lowers to `aria-label`; `alt=""` lowers
  to `role="presentation"` (decorative).
- All three lower to leaf nodes; any child is `TESSERA_JSX_CHILDREN_NOT_ALLOWED`.
- `Image` lowers to a `PaintKind::Image` payload naming the literal `src` as the embedded-asset path
  (and/or a `srcSet` as its responsive `sources` list, #1299); the generated `<module>_images.hpp`
  bundle embeds that file (`assets.images`, [`project-config-v1.md`](../../specs/project-config-v1.md)).
  `decodeSize="original"` sets `PaintImageStyle::decode_original`; only `fit="contain"` (the default)
  is implemented, so another `fit` is `TESSERA_CODEGEN_UNSUPPORTED` until the draw carries a source
  rectangle (`src/compiler/codegen/src/media/emit_image.cpp`). A candidate may carry a `media` query
  (`<source media>`); the paint pass parses it once per distinct text and evaluates it against the
  host's one `MediaContext`, the snapshot the cascade resolved against, so a `@media` breakpoint, a
  theme switch and a DPR change re-select the source together (#1299). A query that does not parse
  matches nothing and the unconditional candidate paints. A `w`-descriptor `srcSet` may carry
  `sizes` (HTML `img sizes`, e.g. `"(min-width: 800px) 50vw, 100vw"`): the first entry whose media
  condition matches the viewport names the layout width a candidate's `w` is measured against
  (`vw` against the snapshot's viewport, `px` literal), so a 400 px file in a 200 px box is 2x. An
  absent, unmatched or unsupported `sizes` value falls back to the content-box width; a `sizes` on
  an `x` list or without a `srcSet` is `TESSERA_CODEGEN_UNSUPPORTED`.
- **Network sources (#1300).** A literal `https://` `src` (or `srcSet`/`<picture>` candidate) is kept
  verbatim and the node gets a `RemoteImageBinding` (`bind_remote_image`) before its payload moves
  in; a dynamic `src` is applied by `apply_state` through `paint::apply_image_src`, which applies the
  scheme rule at run time (`include/tessera/ui/paint/image_src.hpp`). `placeholder` lowers to
  `PaintImageExtras::placeholder_color` (a hex colour) or `placeholder_asset` (a project path);
  `loading="lazy"` to `PaintImageExtras::lazy`. While a network candidate is pending the sink draws
  the placeholder and reports nothing; the bytes arriving mark the node Paint dirty. The fetch, the
  caches and the bounds are [`network-images.md`](../../design/network-images.md).
- A `<picture>` (`html-aliases.md` section 5.1) lowers onto a **priority-grouped** list: each
  `<source>` becomes one group in source order and the `<img>` fallback is the last group. The
  runtime selects the density winner of the first group whose `media` matches, so a matching
  `<source>` beats the fallback at any density; each group also carries its own `sizes`. A plain
  `srcSet` or `src` is one group, so its selection is unchanged. The rewrite writes this shape as
  `sources={[...]}` (ADR-092): an array of `{ media?, sizes?, type?, candidates: [{ src, x?, w? }] }`
  that is not a general expression and lowers to `Node::image_sources`, not a node prop. Build-time
  format filtering uses the target platform's decode-capability table (`windows` and `linux` decode
  PNG, JPEG and WebP; `--target` selects the row, default host): a `<source type>` the target cannot
  decode is dropped with a `TESSERA_JSX_PICTURE_SOURCE` warning naming the source and the target
  (#1299 decision 2, #1359), and a picture left with no source for the target is an error.
- **Load outcome (`onLoad` / `onError`, #1358, ADR-098).** The paint sink reports the outcome of each
  image draw through `ImageLoadObserver` (`include/tessera/ui/paint/image_load.hpp`,
  `PaintImageExtras::load_observer`): `loaded` with the winning candidate index, or `exhausted` once
  every matching candidate failed. `ImageLoadTracker` turns those per-paint reports into one call
  per resolved selection (the matching chain plus the chosen candidate): a media or DPR change that
  selects a different source restarts the chain, and the old selection's outcome never fires.
  Reports run on the painting (UI) thread, inside the paint call. `Image.onLoad` takes an
  `ImageLoadEvent` (`{ index: int }`, the winning candidate) and `Image.onError` takes no payload;
  `img onLoad`/`onError` lower to these events (they are no longer `HTML_ATTR`). Because a handler
  mutates the scene, the generated component does not run it inside paint: the tracker records the
  report and schedules an update, and the handler runs from the top of `flush_update()`, outside the
  paint traversal. The contract is one `onLoad` per loaded selection and one `onError` per exhausted
  chain.
- `Path` lowers to the `props.*` values above; codegen then synthesizes one SVG document per
  node from those literals, embeds it as an asset named by the node's stable identity, and emits a
  `PaintKind::Vector` payload naming it ([`compiler.md`](../../design/compiler.md) section 11). The
  synthesized document is the only paint source, so `fill`/`stroke` must be colors a document can
  carry: a `var(--name)` value is rejected at codegen (there is no stylesheet in the document).
  `fillGradient`/`strokeGradient` carry the canonical descriptor the `<svg>` rewrite writes for
  `url(#id)` paint servers ([`html-aliases.md`](html-aliases.md) section 5.1); codegen parses it and
  writes the `<linearGradient>`/`<radialGradient>` into the document's `<defs>` with a `url(#id)`
  paint, falling back from the GPU path-encoder route to the CPU rasterizer for non-solid paints. A
  direct `Path` carrying both `fill` and `fillGradient` (or `stroke` and `strokeGradient`) is
  `TESSERA_CODEGEN_UNSUPPORTED`.
- `strokeDasharray` and `strokeDashoffset` are the exception to "literals only". A literal is a
  presentation-attribute declaration of the node; an expression over state, props or a list record
  is applied by `apply_state()` to the same declaration when its value changes. Either ranks under
  every stylesheet rule, animation and `style` of the node. The change restyles the node and damages
  its bounds; it runs no layout, and an unchanged value makes no frame. `pathLength={n}` makes both
  (from any source) units of which the whole outline is `n`, as in SVG, so that a route is drawn with
  no length known to the author:

  ```tsx
  <Path d={route} viewBox="0 0 100 100" stroke="currentColor" pathLength={1}
        strokeDasharray={1} strokeDashoffset={1 - progress} />
  ```

  Curves are measured as 32 chords each; a literal `d` with an arc is
  `TESSERA_CODEGEN_UNSUPPORTED` with `pathLength`, and a computed `d` is measured each time it
  changes.
- `Spacer.size` as a number lowers to the bare number (dp); as a string it keeps the unit text.
- Aliases that map here: `img` ([`html-aliases.md`](html-aliases.md)).

## 2. `Scroll`

IR kind `Scroll`. The only built-in scrollable container
([`scroll-and-gestures-v1.md`](../scroll-and-gestures-v1.md) section 1). Implied role `scroll view`.

| Prop | Type | Req | Default | Value | IR | Notes |
|---|---|---|---|---|---|---|
| `axis` | `"y"`, `"x"`, `"both"` | no | `"y"` | L | `props.axis` | Scroll axes [Q10] |
| `zoomable` | `bool` | no | `false` | L | `props.zoomable` | built-in pinch zoom; enables panning on both axes (issue #1861) |
| `minZoom` | `number` | no | `1` | L | `props.minZoom` | smallest pinch scale; `0 < minZoom <= maxZoom` |
| `maxZoom` | `number` | no | `4` | L | `props.maxZoom` | largest pinch scale; pairs with `minZoom` |
| `tabIndex` | `0`, `-1`, `int` | no | | E | `props.tabIndex` | a focusable scroller: the scroll keys move it; needs `role` and a name ([common-and-events.md](common-and-events.md) section 4) |
| `autoFocus` | `bool` | no | `false` | L | `props.autoFocus` | needs `tabIndex` |

Children: nodes only; text runs are `TESSERA_JSX_CHILDREN_NOT_ALLOWED` (subset 10.4). Events:
`onClick` (`ClickEvent`; a press on a row inside the scrollport bubbles here), `onScroll`
(`ScrollEvent`), the gesture props and capture forms `G` ([common-and-events.md](common-and-events.md)
section 4, #1861), the six pointer events, `onWheel` (`WheelEvent`). Ref: `Scroll`. A `Scroll` ref is
the reusable ref (`r` from `useRef`): the handler statements callable on it are `r.focus()`/`r.blur()`
and the scroll methods below, all no-ops while the ref holds no node, and the two `scrollTo`/`scrollBy`
forms also work on any ref whose node is a scroll container.

- `r.scrollTo(x, y)` (issue #1617) sets the absolute scroll offset: `x` and `y` are pure expressions
  (at most two arguments; a missing axis lowers to the literal `0`, so `scrollTo(100)` scrolls to
  `x = 100, y = 0`). Anything beyond two arguments is `TESSERA_IR_UNSUPPORTED`.
- `r.scrollBy(dx, dy)` adds a delta to the current offset, with the same argument rule.
- Both lower to the IR `scrollTo`/`scrollBy` actions and call `ui::scroll_to_programmatic` /
  `ui::scroll_by_programmatic` on the ref's node, so they honor the node's `scroll-behavior` (a
  `smooth` request eases through the scroll animation) and reduced motion (every smooth request is
  immediate), exactly like a developer-C++ programmatic scroll. The target is clamped to the scroll
  range, and a non-scrollable node does not move. `scroll_to_key` stays developer C++ (`VirtualRange`).

`scroll-behavior`, `overscroll-behavior`,
`overscroll-effect` and `scrollbar-gutter` are style properties
([`stylesheet-v1.md`](../stylesheet-v1.md) section 11), not props. Snapping, physics and sticky
configuration have no JSX form in V1 ("configured through `ScrollSnap`" names an API, not a prop)
[Q10]. `zoomable`/`minZoom`/`maxZoom` give the container built-in pinch zoom (scroll gesture spec
section 5.4); a `Pinch` claim scales the content about its midpoint, and the limits are clamped at
runtime so a `minZoom` above `maxZoom` resolves to that single scale. CSS `overflow: auto|scroll` also
makes a box scroll, on the axes it names
([`react-compat.md`](react-compat.md) section 6, Q10).

## 3. `VirtualList` and `VirtualGrid`

IR kinds `VirtualList`, `VirtualGrid`; semantics in [`virtualization-v1.md`](../virtualization-v1.md).
Implied role `list`.

### 3.1 JSX shape [Q9]

The virtualization spec shows only IR. The JSX form chosen here reuses the loop form of subset 10.5, so
no function-valued prop is needed (subset section 9 forbids it):

```tsx
<VirtualList itemSize={32} gap={4} onEndReached={loadMore}>
  {rows.map((row) => (
    <RowView key={row.id} label={row.label} />
  ))}
</VirtualList>
```

- Children: exactly one child, an expression of the list-loop form of subset 10.5. Any other child
  (text, element, second child, fragment) is `TESSERA_JSX_CHILDREN_COUNT`. The callback has one or two
  parameters; its body is one element (intrinsic or component) with `key`; nested loops count toward the
  depth limit of 2.
- Lowering: `props.data` is the receiver of `.map` (a list `ref` or static list); the callback
  element is the item template with `item` and `index` as locals; `key` is the key Expression.
  The template is stored as the node's `itemTemplate` (ir-v1 section 3.5, which now exists in the IR
  model, writer and validator) and the lowering lands it (`TESSERA_IR_VIRTUAL` for a wrong child
  shape, `TESSERA_IR_LIST_KEY` for a missing item key).
- The template is static: no `condition` on it, no dynamic component type.

### 3.2 Props

| Prop | Type | Req | Default | Value | IR | On | Notes |
|---|---|---|---|---|---|---|---|
| `itemSize` | length | one-of size | - | E | `props.itemSize` | `VirtualList` | Fixed main-axis size; O(1) range |
| `estimateSize` | length | one-of size | - | E | `props.estimateSize` | both | Variable size; when neither it nor `itemSize` is written the lowering records the decided 32 px estimate ([`virtualization-v1.md`](../virtualization-v1.md) section 13) |
| `rowHeight` | length | one-of size (grid) | - | E | `props.rowHeight` | `VirtualGrid` | Fixed row height |
| `columns` | int | one-of cols | - | E | `props.columns` | `VirtualGrid` | Fixed column count (at least 1) |
| `columnWidth` | length | one-of cols | - | E | `props.columnWidth` | `VirtualGrid` | Fixed column width |
| `overscan` | length | no | `ui.virtualListOverscanPx` (200) | E | `props.overscan` | both | dp realized beyond the viewport ([`buffer-config-v1.md`](../buffer-config-v1.md)) |
| `gap` | length | no | `0` | E | `props.gap` | both | Between items (and between grid rows and columns) |
| `orientation` | `"vertical"`, `"horizontal"` | no | `"vertical"` | L | `props.orientation` | both | |
| `stickyHeaders` | bool | deferred | - | - | - | both | No JSX form marks a header, so the prop is not accepted in V1 [Q9] |

Constraints: `one-of size` is exactly one of `itemSize`/`estimateSize` on `VirtualList`, exactly one
of `rowHeight`/`estimateSize` on `VirtualGrid` (`TESSERA_JSX_PROP_ONE_OF`); `one-of cols` is exactly one
of `columns`/`columnWidth` (`TESSERA_JSX_PROP_ONE_OF`). Using a grid-only prop on `VirtualList`, or the
reverse, is `TESSERA_JSX_SUBSET_UNKNOWN_PROP`.

Events: `onEndReached` (no payload; throttled; UI thread), `onScroll` (`ScrollEvent`). Ref:
`VirtualList` / `VirtualGrid` (for `scroll_to_key`).

## 4. `ErrorBoundary`

IR kind `ErrorBoundary`; semantics in [`error-boundaries-v1.md`](../error-boundaries-v1.md). Not
painted, no layout effect, so no `className`, `style`, `id`, `role`, `aria-*` and no `ref`.

| Prop | Type | Req | Default | Value | IR | Notes |
|---|---|---|---|---|---|---|
| `fallback` | one element | yes | - | N | node field `fallback` | An intrinsic or component element. Not a conditional, loop, fragment or text. It may not contain the same boundary. The attribute value form `{<X />}` is new to the subset ([Q8]) |
| `onError` | handler of `ErrorInfo` | no | diagnostics only | H | `events.onError` | See below |
| `resetKey` | string, int or bool | no | - | E | `props.resetKey` | Any change resets the boundary |
| `maxAutoRetries` | int | no | `0` | L | `props.maxAutoRetries` | At least 0; bounded and logged |
| `catchEvents` | bool | no | `true` | L | `props.catchEvents` | |

- Children: exactly one element (intrinsic or component), not text, not a fragment, not a conditional
  or loop (a missing child would break "exactly one"): `TESSERA_JSX_CHILDREN_COUNT`. Wrap siblings in a
  `View`.
- `onError` takes the three handler forms. The examples of the error-boundary spec,
  `onError={(error) => report(error)}`, call a function that is not a setter, which subset 9.2 forbids;
  in V1 that handler must be a native handler (`bind::`) or a setter of an `ErrorInfo` state [Q8].
- Events: `onError` only. Ref: rejected.

### 4.1 `Suspense`

IR kind `Suspense`; semantics in [`pending-ui-v1.md`](../pending-ui-v1.md). The shape of
`ErrorBoundary` without its error options: not painted, no layout effect, so no `className`,
`style`, `id`, `role`, `aria-*` and no `ref`.

| Prop | Type | Req | Default | Value | IR | Notes |
|---|---|---|---|---|---|---|
| `fallback` | one element | yes | - | N | node field `fallback` | The `fallback` rule of `ErrorBoundary` above |

- Children: exactly one element, with the `ErrorBoundary` rule and code (`TESSERA_JSX_CHILDREN_COUNT`).
- Events: none. Ref: rejected. A `lazy` component (`pending-ui-v1.md` section 7, ADR-121) is an
  ordinary component element here: it never suspends by itself, and it is built on its first show
  when it is a route element or a conditional branch; `lazy` is lazy initialization, never code
  loading.

### 4.2 `Overlay`

IR kind `Overlay`; decision [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md),
lowering note [`overlay-lowering.md`](../../design/overlay-lowering.md), host semantics
[`overlays-and-layers-v1.md`](../overlays-and-layers-v1.md). The declarative way to open an overlay:
it draws nothing where it is written, so it has no `className`, `style`, common `id`, `role`,
`aria-*`, `key` or `ref`. Its one child is the owning component's own subtree, mounted in the host's
overlay content root while `open` is true.

| Prop | Type | Req | Default | Value | IR | Notes |
|---|---|---|---|---|---|---|
| `open` | bool | yes | - | E | `props.open` | The only input that opens or closes the overlay (controlled, as `checked` is for `Switch`) |
| `anchor` | name of a `useRef` | no | window | N | `props.anchor` (the `ref::` id, a literal) | The ref must be attached to an element of the same component (`TESSERA_IR_UNRESOLVED`). Absent: a window anchor |
| `anchorId` | string | no | - | E | `props.anchorId` | The `id` element id of a node anywhere in the scene, owned by another component (#1616); resolved every frame, and a change while open retargets the live entry. Wins over `anchor`; a literal empty string is `TESSERA_IR_UNSUPPORTED` |
| `anchorFallback` | `"close"`, `"center"` | no | `"close"` | L | `props.anchorFallback` | What placement does when a node or `anchorId` target is missing: close (default), or centre the content and keep the entry open (Tour FR5) |
| `anchorPoint` | `{ x: number, y: number }` | no | - | E | `props.anchorPointX`, `props.anchorPointY` | A point in window logical px for a context menu at the pointer (#1327, ADR-081 decision 3), written `anchorPoint={{ x, y }}`; lowering splits it into the two expression props, read when the entry opens and taking precedence over `anchor` and `anchorId` |
| `layer` | `"overlay"`, `"modal"`, `"tooltip"`, `"toast"` | no | `"overlay"` | L | `props.layer` | A closed token |
| `side` | `"top"`, `"bottom"`, `"start"`, `"end"`, `"center"` | no | `"bottom"` | E | `props.side` | With no `anchor`, the window edge the overlay sits against. A string-token expression (ADR-100); a literal is a closed token, a runtime value outside the set keeps the default |
| `align` | `"start"`, `"center"`, `"end"` | no | `"center"` | E | `props.align` | As `side` |
| `gap` | number | no | `0` | E | `props.gap` | Logical pixels, at least 0 (a negative runtime value is clamped to 0; a negative literal is `TESSERA_IR_UNSUPPORTED`) |
| `ring`, `cutout` | bool | no | `false` | L | `props.ring`, `props.cutout` | Spotlight decorations (#1616): a `tessera-overlay-ring` border box around the resolved anchor, and a modal scrim cutout turned into four strips around it; both follow the anchor |
| `spotlightPadding` | number | no | `0` | L | `props.spotlightPadding` | Outward expansion of the ring and cutout around the anchor, at least 0 |
| `ringWidth` | number | no | `2` | L | `props.ringWidth` | Ring border width in logical pixels, at least 0 |
| `focus` | `"content"`, `"none"`, `"first"` | no | layer default | L | `props.focus` | `"first"` opens without taking focus (`OverlayFocus::First`); a handler's `focusFirst()` then descends into the content (see below) |
| `focusScope` | name of a `useRef` | no | - | N | `props.focusScope` (the `ref::` id, a literal) | With `focus="first"`: the subtree `focusFirst()` descends into, instead of the whole child. The ref must be attached inside this Overlay's child in the same component (`TESSERA_IR_UNRESOLVED`); an unassigned ref falls back to the child |
| `dismissOnEscape`, `dismissOnOutside` | bool | no | layer default | E | `props.<name>` | A bool expression (ADR-100), so a Dialog can take them as props. Absent: the layer default |
| `persistent` | bool | no | `false` | E | `props.persistent` | A bool expression (ADR-100) |
| `priority` | int | no | `0` | L | `props.priority` | Orders entries of one layer |
| `id` | string | no | - | L | `props.id` | The content root id and its `aria-label`; not the common selector `id` |
| `onDismiss` | handler, no payload | no | - | H | `events.onDismiss` | Runs when the host closes the entry (Escape, back, outside press, blur); the component sets its state |

- The expression-valued props (`side`, `align`, `gap`, the three flags, `anchorId`, and the two halves
  of `anchorPoint`) are read when the entry opens, before the `open` edge of the same update; unlike
  `anchor`, an `anchorId` change while open retargets the live entry on the next update. The other
  props stay literal: they are identity or structure.
- `anchorId` is the stable node-id anchor (#1616): codegen writes a literal id into the static base,
  and an expression calls `OverlayBinding::set_anchor_id` before the `open` edge on every update; a
  non-empty id clears the ref and point anchors on the binding, and the precedence is point, then
  `anchorId`, then `anchor`. `ring`/`cutout`/`spotlightPadding`/`ringWidth` populate
  `OverlaySpec::spotlight`; `anchorFallback="center"` sets `OverlaySpec::missing_anchor` to
  `OverlayMissingAnchor::Center`. The host builds and positions the ring and scrim strips
  (overlays-and-layers-v1 section 10.4).
- `anchorPoint` is the point anchor: codegen hands its two halves to `OverlayBinding::set_anchor_point`
  on every update, after the `anchor` and `anchorId` reads, so a point wins over both on the same
  update; a non-finite coordinate counts as 0.
- Children: exactly one element (`TESSERA_JSX_CHILDREN_COUNT`), not conditional, looped or a fragment.
  Wrap siblings in a `View`.
- `focus="first"`: the handler statement `focusFirst()` (no arguments, no receiver) moves focus
  to the first focusable node of this component's one `focus="first"` Overlay content, through the
  component's FocusManager; before the entry mounts the request stays pending on the entry and the
  host's per-frame `apply_focus` resolves it after layout. Lowering accepts it in any handler;
  codegen rejects it (`TESSERA_CODEGEN_UNSUPPORTED`) when the component has no `focus="first"`
  Overlay. Closing while focus is inside returns it to where it was, exactly as for `"content"`.
  A binding's `focusFirst()` always stays pending for that drain (a handler runs ahead of the
  `apply_state` carrying its change, so an immediate descent would read the old subtree); the
  direct `OverlayHost::focus_first` still descends synchronously for callers outside a handler.
- `focusScope={ref}`: with `focus="first"`, the subtree `focusFirst()` descends into, instead of
  the Overlay's one child — for a child whose first focusable sits before the content a swap
  targets (a sheet's handle before its panel host). Codegen writes the ref's live node id as the
  descent scope before every update (falling back to the child while the ref is unassigned), and
  the binding retargets a live entry on the same write, so a descent requested after the subtree
  inside changed lands in the new interior. An id that does not resolve inside the entry's
  content falls back to the whole content root. Without `focus="first"` the prop is
  `TESSERA_IR_OVERLAY`.
- Placement: an `Overlay` is a child of a container, never the component root, and never inside a
  `.map` list template (the host owns one content root per entry). Each `<Overlay>` of a component is
  its own binding.
- Lowering adds the built-in `tessera::appfw::OverlayService` (the window's `OverlayHost`) to the
  component's `services`; no `ui/services.json` entry is needed.
- Events: `onDismiss` only. Ref: rejected. The preview mounts the content inline under a placeholder
  node and shows the open state; placement and layering are device concerns.

## 5. `CustomElement`

IR kind `CustomElement`; manifest `ui/elements.json`
([`custom-elements-v1.md`](../custom-elements-v1.md)). Leaf.

| Attribute | Type | Req | Value | IR | Notes |
|---|---|---|---|---|---|
| `element` | string | yes | L | node field `element` | An `id` of `ui/elements.json` (`TESSERA_JSX_CUSTOM_ELEMENT_UNKNOWN`). No expression |
| `props` | object literal | no | L (keys), E (values) | each key becomes `props.<key>` | Keys are manifest props; types are manifest types (`bool`, `int`, `float`, `string`, `color`, `vec2`, `vec3`, `vec4`, `mat4`, `texture`, `buffer`, `node`); no unknown key, no spread, no missing required key (`TESSERA_JSX_PROP_REQUIRED`) |
| manifest events | handler | no | H | `events.on<Name>` | `select` becomes `onSelect`; the payload record is generated from the manifest `payload` |
| `onPointer`, `onKey`, `onWheel`, `onText`, `onGamepad` | handler | no | H | `events.<name>` | Allowed only when the manifest `input` list names `pointer`, `key`, `wheel`, `text`, `gamepad` respectively; payload is `ElementEvent`-derived record, defined by the manifest generator |

Children: none. `className`, `style`, `key`, `ref` (`CustomElement`), `id`, `role`, `aria-*` and
`automationId` follow the common table. The accessibility defaults come from the manifest `semantics`
and can be overridden by `role` and `aria-*`. The `props` attribute is flattened into node `props` as
shown in ir-v1 section 3.2, so a manifest prop must not be named like a reserved attribute
(`key`, `ref`, `className`, `style`, `id`, `role`, `element`, `props`, `aria-*`, `on*`); the manifest
validator rejects that.

The example of `custom-elements-v1.md` section 4 uses `selected ?? "none"` and `useState<number | null>`,
which the subset rejects (`??`, bare `number`); the example needs a correction [Q23].

## 6. `Canvas`

IR kind `Canvas`; design [`canvas-seam.md`](../../design/canvas-seam.md) (P18). A leaf box whose
painting belongs to an embedding library through a registered `canvas::CanvasSurface`; it paints
nothing by itself. Implied role `img`.

| Prop | Type | Req | Default | Value | IR | Notes |
|---|---|---|---|---|---|---|
| `label` | string | no | - | E | `props.label` | Accessible name, like `Path.label`: a string literal becomes `aria-label`, an explicit `aria-label` wins, a non-literal is rejected at codegen. Without it (or empty) codegen emits `role="presentation"` and the surface is decorative, like `Image alt=""`; an explicit `role` replaces either arm |

Children: none (`TESSERA_JSX_CANVAS_CHILDREN`). `className`/`style` apply; size is ordinary style
(`width`, `height`, `aspect-ratio`, flex), there are no size props. Events: the full `View` set
(click, pointer, wheel, long-press, context menu, keys, focus, `onSizeChange`, and the animation
events), because a foreign surface is interactive scene content; the surface owner subscribes like
any behaviour. Ref: `Canvas`. Codegen emits an ordinary scene node of element kind `Canvas` with
no paint payload; the app's `CanvasHost` (a `NodePaintHook` + `TickHost`) draws the registered
surface into the node's paint slot, inside its overflow clip, before its children.

## 7. `Markdown`

IR kind `Markdown`; component spec [`Markdown.md`](../../specs/components/Markdown.md) (issue #1615). A
leaf box whose runtime parser and `MarkdownBinding` render parsed blocks into scene children under
the host node; the host carries `tmd` in its class list and `role="region"` (implied).

| Prop / event | Type | Req | Default | Value | IR | Notes |
|---|---|---|---|---|---|---|
| `source` | string | yes | - | E | `props.source` | CommonMark-subset text, bounded and parsed once per distinct value; missing is `TESSERA_JSX_PROP_REQUIRED` |
| `label` | string | no | "Document" | E | `aria-label` | `label` lowers to `aria-label`; an explicit `aria-label` wins |
| `onLink` | `(url: string) => void` | no | none | H | `events.onLink` | The payload is the bare `string` destination; codegen wires a `MarkdownBinding` link callback, not a scene Event adapter |

Children: none (`TESSERA_IR_UNSUPPORTED`). `className`/`style`/`key`/`id`/`role`/`aria-*`/
`automationId` follow the common table; an authored `className` is prefixed with `tmd`. Mixed-type
block children are produced by the runtime binding rather than a JSX `.map` template; a `Markdown`
inside a list template is rejected by codegen as deferred. Codegen emits the host node, the
optional `MarkdownBinding` member and the link callback thunk; an unchanged dynamic source is a
cache hit in `MarkdownBinding::set_source` (no parse, allocation or node churn).

## 8. `Lottie`

IR kind `Lottie`; component spec [`Lottie.md`](../../specs/components/Lottie.md) (issue #1323). A leaf
box that a `LottieBinding` paints.

| Prop / event | Type | Req | Default | Value | IR | Notes |
|---|---|---|---|---|---|---|
| `src` | string | yes | - | E | `props.src` | A `.lottie.json` asset under `assets.images` |
| `label` | string | no | "" | E | `aria-label` | Named: `img`; empty: `aria-hidden` |
| `playing` / `defaultPlaying` / `autoPlay` | boolean | no | false | E | `props.playing` / `props.defaultPlaying` | `autoPlay` lowers to `defaultPlaying`; two of the three are `TESSERA_JSX_PROP_CONFLICT` |
| `loop` | boolean | no | false | E | `props.loop` | |
| `speed` | number | no | 1 | E | `props.speed` | 0.25 to 4 |
| `segmentStart`, `segmentEnd`, `marker` | number, number, string | no | whole | E | `props.*` | Composition frames; `marker` wins |
| `fit` | `"contain" \| "cover" \| "fill"` | no | `contain` | L | `props.fit` | |
| `onComplete`, `onError` | `() => void` | no | none | H | `events.*` | A handler parameter is rejected |

Children: none. Inside a list template it is rejected by codegen as deferred.
