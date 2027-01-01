# JSX/TSX subset v1: JSX, elements, rejections and tests

Status: proposed. Second part of the normative [JSX/TSX subset v1](jsx-subset-v1.md) (split to
respect the 600-line document limit). Section numbers continue from part 1 (sections 0-9: terms,
lexical grammar, modules, types, components, hooks, expressions, handlers) so every `section N`
reference in the specs and ADRs stays valid.

## 10. JSX

### 10.1 Elements

```ebnf
JsxElement  = "<" TagName { Attr } ( "/>" | ">" { Child } "</" TagName ">" )
            | "<>" { Child } "</>" ;
TagName     = IDENT ;
Attr        = IDENT { "-" IDENT } [ "=" ( STRING | "{" AttrExpr "}" ) ]
            | "{" "..." SpreadSource "}" ;
Child       = JsxElement | JsxText | "{" ChildExpr "}" ;
```

- Tag names name an intrinsic (section 11), a project component or a library component imported from
  `"tessera"`; components start with an uppercase letter. A lowercase tag (`<div>`, `<span>`) is an
  alias of an intrinsic ([`jsx-intrinsics-v1`](jsx-intrinsics-v1/html-aliases.md),
  [ADR-039](../../decisions/ADR-039-lowercase-html-tags-accepted.md)); one with no mapping is `TESSERA_JSX_SUBSET_HTML_TAG`.
- Member tags (`<A.B>`), namespace tags (`<a:b>`), and a tag that is a variable (dynamic component
  type) are rejected. The only exception is the built-in startup namespaces `Startup` and
  `Resources` (`<Startup.Loading>`, `<Resources.Font>`, ...): they resolve in analysis against the
  closed member table of [`startup-api-v1.md`](startup-api-v1.md) section 4 and never become runtime
  tags ([ADR-042](../../decisions/ADR-042-jsx-startup-surface.md)).
- Opening and closing tag names must match. A mismatch is a parse error that names both tags.
- A fragment `<>...</>` as a child places its children directly in the parent, in order. Returned
  by a component, it makes a multi-root component whose roots an instance places in the caller's
  parent with no node of its own ([`ir-v1-multi-root.md`](ir-v1-multi-root.md), ADR-133); an empty
  fragment, or one with `{children}` or an `Overlay` as a root, is `TESSERA_IR_UNSUPPORTED`.

### 10.2 Attributes

- Value forms: a string literal, `{expr}` where `expr` is a pure expression or a handler (section 9),
  or no value (shorthand for `true`, boolean attributes only).
- Attribute names are identifiers; hyphens are allowed only in `aria-*` names.
- Reserved attribute names, handled by the front end: `key`, `ref`, `className`, `style`, `id`, `role`,
  `aria-*`, and event props (`onClick`, `onChange`, ...). The list is the one in
  [`component-model-v1.md`](component-model-v1.md) section 3.
- `ref={r}` accepts only a name declared by `useRef` whose element type matches the tag.
- `key={expr}` is required on the root element returned by a list-loop callback (section 10.5) and is
  rejected elsewhere unless the element is a direct list item.
- Unknown attributes on an intrinsic are errors (`TESSERA_JSX_SUBSET_UNKNOWN_PROP`). Attributes of a
  project or library component are checked against that component's props type.
- Spread (`{...src}`, issue #1884): allowed for the props name, an object literal or an identifier/
  member reference with a declared record type (a prop, state, loop item or member chain); each
  member expands like a written attribute (later wins). Non-record is `TESSERA_IR_RECORD_VALUE`; a CSS module map is `TESSERA_JSX_SUBSET_SPREAD`.
- `dangerouslySetInnerHTML` and any attribute whose name is not an identifier (for example
  `data-x`, `xlink:href`) are rejected.

### 10.3 `className` and `style`

- `className` is a string literal or a pure expression of type string. Class names are checked
  against the project stylesheets by the style engine ([`stylesheet-v1.md`](stylesheet-v1.md)); an
  unknown class is a warning, not an error.
- `style` must be an inline object literal with identifier keys in camelCase. The front end converts
  keys to CSS property names (`backgroundColor` to `background-color`). Values are literals or pure
  expressions. Keys must be known at compile time; spread and computed keys are rejected
  (`TESSERA_JSX_SUBSET_STYLE_DYNAMIC`). Properties and values are validated against the compatibility
  matrix in [`stylesheet-v1.md`](stylesheet-v1.md) section 11.
- A number value means pixels for length properties and a unitless number for the others, as in the
  stylesheet spec; a string value is parsed as CSS.
- A CSS custom property key is a quoted `<dashed-ident>` (`"--control-height"`). It is a passthrough,
  not a table property: the name is kept verbatim and the declaration is not validated against the
  compatibility matrix. A number value stays a bare number (`{"--gap": 8}` lowers to `8`, never
  `8px`), because the using property's substitution adds the unit. The value is a string or a pure
  expression; it applies to the node's own style and inherits to descendants at run time.
- State and prop values reach a stylesheet only through such a custom property
  (`style={{ "--w": width }}` read by `width: var(--w)`), because the keys of `style` stay static
  (`TESSERA_JSX_SUBSET_STYLE_DYNAMIC`). The generated update path rewrites the inline declaration
  only when its dependency cells are dirty, and the write marks the style domain only when the text
  changed ([ADR-113](../../decisions/ADR-113-dynamic-style-values-via-custom-properties.md); porting
  `sx` objects: [guide](../guides/sx-to-stylesheet.md)).

### 10.4 Children and conditional rendering

- **Text**: JSX text follows the standard JSX whitespace rule: lines are trimmed, blank lines are
  removed, remaining lines are joined with one space, and interior spaces are preserved. An explicit
  space is written `{" "}`.
- **Entities** in JSX text and in attribute strings: `&amp; &lt; &gt; &quot; &apos; &nbsp;` and
  numeric `&#N;` / `&#xN;`. Other named entities are errors.
- **Expression child** `{expr}`: a pure expression of type string or number (becomes text), a JSX
  element, a conditional form, or a list loop. Booleans and `null` render nothing.
- **Conditional**: `{cond && <X />}` lowers to the node's `condition`; `{cond ? <X /> : <Y />}` lowers
  to two nodes with complementary conditions; `{cond ? <X /> : null}` is allowed. The condition is a
  pure boolean expression. A condition that is not boolean is `TESSERA_JSX_TYPE_MISMATCH`.
- **Children of a user component.** `<Card>...</Card>` is accepted when `Card` declares
  `children: Children`; the children follow this section and are lowered into the `Component`
  node's `children`. Children on a component without the prop are `TESSERA_JSX_CHILDREN_NOT_ALLOWED`;
  `children=` as an attribute is `TESSERA_JSX_SUBSET_UNKNOWN_PROP`.
- **Element props** (ADR-131): a `ReactNode` prop takes JSX, a fragment, `cond && <X />`, a ternary
  of elements and `null`, and the callee places it with `{name}`; a `ReactNode[]` prop takes an array
  of elements and the callee shows `{name[i]}` (`name.length` is the entry count, ADR-134). `{children}` and `{name}` may be passed on inside
  another component's children. Rules: [`ir-v1-slots.md`](ir-v1-slots.md).
- A string or number directly in a position that does not accept text (for example as a child of
  `Scroll` when the element only accepts nodes) is an error from the element specification.

### 10.5 Lists

Only this form is accepted:

```tsx
{rows.map((row, index) => (
  <Row key={row.id} label={row.label} />
))}
```

- The receiver is a list-typed name (prop, state, local, or loop item field), a top-level array
  constant, or a `filter`/`slice`/`sort`/`map` chain of one, a spread `[...rows, extra]` whose first part is one,
  `new Set(list)`, `Object.keys(map)`, `Object.values(map)`, or a map-typed reference itself (whose keys it walks; read each value as `m[key]`) (`rows.filter(r => r.on)`, `rows.slice(0, 5)`). A `useMemo`
  that returns one of those is inlined into a local, so the loop's receiver is the derived
  expression itself. The callback has one or two parameters (item, optional index) and its body is
  a single JSX element expression (no block body).
- The derived source is cached: recomputed only when an input cell changes, then key-diffed like a
  plain reference. The returned element has `key={...}` with a pure string/integer expression. Two
  live items with the same key are reported once at run time (debug/headless), and the later one's
  key is made unique by its position so both render.
- Nesting of dynamic lists is limited to depth 2 ([`ir-v1.md`](ir-v1.md) section 5). An inner list
  reads both callbacks' parameters (different names); what its source may be and what it does not
  support are in [`compiler-node-state.md`](../design/compiler-node-state.md) section 6.
- Other array methods (`forEach`, `reverse`, `concat`, ...) are rejected (`TESSERA_JSX_SUBSET_ARRAY_METHOD`). The `.map`/`.reduce`/`.findIndex` value forms (issues #1533, #1884) are pure single-expression arrows in a value position (`list.map(item => <value>)`, `list.map((item, index) => <value>)`, `list.reduce((acc, item) => <value>, init)`, `list.findIndex((item[, index]) => <bool>)` yielding the zero-based index or -1), with a filter predicate's purity; the initial value is required and a three-parameter `reduce` arrow is rejected by name.
- Sorting (ADR-132): `sort()`, `sortBy(r => key)`, `sort((a, b) => less)` are stable and pure; `sortBy(k).thenBy(k2)` refines, and `compare(a, b)` is the order as -1/0/1.
- Large collections use `VirtualList`/`VirtualGrid` ([`virtualization-v1.md`](virtualization-v1.md)), not `.map`; their item template still requires a plain list reference.

### 10.6 Event props

An event prop name is `on` followed by an uppercase letter. The value is a handler (section 9). The
set of event names per element is defined by the element specifications; an unknown event name on an
intrinsic is `TESSERA_JSX_SUBSET_UNKNOWN_PROP`.

## 11. Intrinsic elements

JSX tag names that the front end maps to IR node kinds ([`ir-v1.md`](ir-v1.md) section 3). The
prop set of each is in [`jsx-intrinsics-v1`](jsx-intrinsics-v1/README.md) (the last column is the semantic spec).

| Tag | IR kind | Children | Props defined in |
|---|---|---|---|
| `View` | `View` | nodes and text | [`jsx-intrinsics-v1`](jsx-intrinsics-v1/README.md) |
| `Text` | `Text` | text and expressions | [`component-model-v1.md`](component-model-v1.md) |
| `Button` | `Button` | text and nodes | [`component-model-v1.md`](component-model-v1.md) |
| `TextInput`, `TextArea` | same | none | [`text-editing-v1.md`](text-editing-v1.md) |
| `Image` | `Image` | none | section 11.1 |
| `Path` | `Path` | none | section 11.1 |
| `Scroll` | `Scroll` | nodes | [`scroll-and-gestures-v1.md`](scroll-and-gestures-v1.md) |
| `Spacer` | `Spacer` | none | section 11.1 |
| `VirtualList`, `VirtualGrid` | same | one item template | [`virtualization-v1.md`](virtualization-v1.md) |
| `ErrorBoundary` | `ErrorBoundary` | exactly one child element | [`error-boundaries-v1.md`](error-boundaries-v1.md) |
| `Suspense` | `Suspense` | exactly one child element | [`pending-ui-v1.md`](pending-ui-v1.md) |
| `CustomElement` | `CustomElement` | none | [`custom-elements-v1.md`](custom-elements-v1.md); `Canvas`: [`jsx-intrinsics-v1`](jsx-intrinsics-v1/README.md) section 6 ([`canvas-seam.md`](../design/canvas-seam.md)) |

Library components (for example `Form`, `Field`, `DataGrid`) are imported from `"tessera"` and are
ordinary components for the front end; their props are validated against their declared prop types
([`component-library.md`](../design/component-library.md)).

Startup elements (`App`, `Startup.Loading`, `Startup.Resources`, `Resources.Font`,
`Resources.Image`, `Resources.Data`) are a third built-in group defined in
[`startup-api-v1.md`](startup-api-v1.md): they lower into the component startup record and produce
no scene nodes, so they are neither rows of the intrinsic table nor ordinary components.

### 11.1 `Image`, `Path` and `Spacer`

All three have no children and no event props (`onClick` and the like give `TESSERA_JSX_SUBSET_UNKNOWN_PROP`).
Every attribute value is a literal or a pure expression as stated per attribute. `key` is accepted as on any
element (section 10.5). These props were decided by the project owner.

**`Image`** (raster image from the project's image assets)

| Prop | Type | Required | Rule |
|---|---|---|---|
| `src` | string, literal or pure expression | yes | The scheme decides the kind (#1300 decision 1). A project-relative path is an asset: a file inside a directory listed in `assets.images` ([`project-config-v1.md`](project-config-v1.md)), compiled to the embedded-asset name the generated `<module>_images.hpp` bundle embeds (`src/compiler/codegen/src/media/emit_image.cpp`, `tools/codegen/regenerate_images.cpp`); the file must be PNG, JPEG or WebP and within the limits of [`resources.md`](../design/resources.md) section 2.1 (`TESSERA_JSX_IMAGE_FORMAT`, `TESSERA_JSX_IMAGE_SIZE`, checked at bundle time). An `https://` URL is a network image, fetched off the UI thread and cached as [`network-images.md`](../design/network-images.md) describes. Every other scheme (`http:`, `file:`, `data:`, a protocol-relative `//host`) is `TESSERA_CODEGEN_UNSUPPORTED`. An expression is allowed (decision 4): its value is checked at run time with the same rule, and a rejected value is a failed source (`onError`) |
| `alt` | string, pure expression | yes | The accessible name: a non-empty literal lowers to `aria-label` (an explicit `aria-label`/`aria-labelledby` wins the precedence). The empty string `""` marks the image as decorative: it lowers to `role="presentation"`, which the accessibility tree drops with its subtree ([`accessibility-v1.md`](accessibility-v1.md)) |
| `fit` | `"contain"` (literal) | no | Default `"contain"`: the decoded raster is mapped inside the content box preserving aspect ratio. This is the only mode the `ImageDraw` contract expresses today; `cover`, `fill` and `none` are `TESSERA_CODEGEN_UNSUPPORTED` until the draw carries a source rectangle |
| `decodeSize` | `"display"` or `"original"` (literal) | no | Default `"display"`: decode at display size x DPR ([`resources.md`](../design/resources.md) section 2.2). `"original"` decodes at source size (zoom and edit) and lowers to `PaintImageStyle::decode_original` |
| `srcSet` | string literal | no | A responsive candidate list: `"a.png 1x, b.png 2x"` (density) or `"a.png 400w, b.png 800w"` (width). Lowered to `PaintImageStyle::sources` (`ResponseSources`); the runtime selects the smallest candidate that covers the display box at the device scale and falls back through the list on a failed load (#1299). All candidates must use the same descriptor kind; at most 8. With `srcSet`, `src` is optional (the last fallback). A descriptor it does not understand, or a mixed list, is `TESSERA_CODEGEN_UNSUPPORTED` |
| `sizes` | string literal | no | The layout width a `w` descriptor is measured against, as HTML `img sizes` (`"(min-width: 800px) 50vw, 100vw"`). The first entry whose media condition matches names the width (`vw` against the viewport, `px` literal); an absent or unmatched `sizes` uses the content box. Only valid with a `w` `srcSet`: `sizes` on an `x` list, or without a `srcSet`, is `TESSERA_CODEGEN_UNSUPPORTED` (#1299) |
| `placeholder` | string literal | no | Shown until the image is decoded, and kept when every source failed (#1300): a hex colour (`#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`) or a project-relative asset path. A URL or any other value is `TESSERA_CODEGEN_UNSUPPORTED` |
| `loading` | `"eager"` or `"lazy"` (literal) | no | Default `"eager"`: a network source starts its fetch when the node is built. `"lazy"` starts it when the paint pass first reaches the node, i.e. near the viewport (#1300). Asset sources ignore it |
| `sources` | array of group literals | no | The structured priority-group list the `<picture>` rewrite writes (ADR-092, #1299), not authored in ordinary code: `[{ media?, sizes?, type?, candidates: [{ src, x?, w? }] }]`. Group `g` is a `<source>` in source order, the trailing group is the `<img>` fallback; the runtime takes the density winner of the first group whose `media` matches. A group's `type` is resolved at build time against the target's decode-capability table (`windows`/`linux`: PNG, JPEG, WebP): an undecodable group is left out with a warning naming the source and target, and no group left is an error (#1359). It lowers to the node's `image_sources` field, not `props` (a record-value array has no plain expression form, IR section 4.3). Each candidate fixes at most one of `x`/`w`; at most 8 groups and 8 candidates |
| `className`, `style` | as section 10.3 | no | Size, margin, opacity and the other properties of [`stylesheet-v1.md`](stylesheet-v1.md). Without a size, the element is the decoded image size in dp |

**`Path`** (vector path)

| Prop | Type | Required | Rule |
|---|---|---|---|
| `d` | string, pure expression | yes | SVG path data (SVG 1.1 section 8.3). The compiler parses a literal (`TESSERA_JSX_PATH_DATA` on error) and stores it in IR as written. A computed string is parsed when it is applied, with no length limit; text that is not path data, or the empty string, draws nothing |
| `viewBox` | string literal `"minX minY width height"` | yes | Four numbers separated by spaces, with width and height greater than 0. The path is scaled uniformly to fit the element box and centered (SVG `preserveAspectRatio="xMidYMid meet"`) |
| `fill` | CSS color literal, `var(--name)` or `var(--name, fallback)` literal, or `"none"` | no | Default `"none"`. `"currentColor"` tints the path with the node's `color`; it cannot be mixed with a literal color on one `Path`. A `var()` follows the node's custom properties; a stylesheet or `style` `fill` of the node wins over it, as over any attribute, and an inherited `fill` does not. A rule of the node that declares the same value as the parent's is not told apart from inheritance, so the attribute wins there. An undefined variable without a fallback fills black (`stroke`: paints nothing) |
| `fillGradient` | canonical gradient descriptor string literal | no | Written by the `<svg>` rewrite for `fill="url(#id)"` (#1159); exclusive with `fill`. Codegen writes the `<defs>` gradient into the synthesized document |
| `stroke` | same as `fill` | no | Default `"none"` |
| `strokeGradient` | canonical gradient descriptor string literal | no | Written by the `<svg>` rewrite for `stroke="url(#id)"` (#1159); exclusive with `stroke` |
| `strokeWidth` | number literal | no | In viewBox units. Default `1`. Ignored when `stroke` is `"none"` |
| `strokeDasharray`, `strokeDashoffset`, `pathLength` | dash: a number or string (`strokeDasharray` up to 16 non-negative numbers or `"none"`), a literal or a pure expression; `pathLength`: a positive number literal | no | In viewBox units, or in units of which the whole path is `pathLength` (which also scales stylesheet values; not with arc commands). Ranks like a `var()` `fill`, under a stylesheet `stroke-dasharray`/`stroke-dashoffset`. An expression repaints the path only, with no layout ([elements-other.md](jsx-intrinsics-v1/elements-other.md) section 1) |
| `strokeLinecap` | `"butt"`, `"round"` or `"square"` (literal) | no | Stroke end caps (SVG `stroke-linecap`). Default `"butt"`. Ignored when `stroke` is `"none"` |
| `strokeLinejoin` | `"miter"`, `"round"` or `"bevel"` (literal) | no | Stroke corner joins (SVG `stroke-linejoin`). Default `"miter"` |
| `fillRule` | `"nonzero"` or `"evenodd"` (literal) | no | Which regions of a self-overlapping path the fill covers (SVG `fill-rule`). Default `"nonzero"` |
| `opacity`, `fillOpacity`, `strokeOpacity` | number literal | no | Clamped to 0..1 (default `1`) and written into the synthesized SVG document as document/fill/stroke opacity (#1159) |
| `label` | string, pure expression | no | The accessible name. Without it the path is decorative and left out of the accessibility tree |
| `className`, `style` | as section 10.3 | no | Same as `Image` |

**`Spacer`** (empty space inside a flex container)

| Prop | Type | Required | Rule |
|---|---|---|---|
| `size` | length (number of dp, or a string with a unit of [`stylesheet-v1.md`](stylesheet-v1.md) section 8.1) | one of `size`, `grow` | Fixed size along the container's main axis (the flex basis) |
| `grow` | number literal, 0 or greater | one of `size`, `grow` | Share of the free main-axis space; default `0` |

A `Spacer` with neither prop is `TESSERA_JSX_SPACER_EMPTY`. It never shrinks, accepts no `className` or `style`, and is always decorative.

## 12. Rejected constructs

Every rejection is a compile error with a span, a stable code, a one-line message that names the
construct, and, where one exists, a suggested fix. There is no best-effort parsing of rejected code
and no silent skipping.

| Construct | Code | Suggestion |
|---|---|---|
| `class`, `this`, `new`, `extends` | `TESSERA_JSX_SUBSET_CLASS` | Use function components |
| `let`, `var`, reassignment, `++`, `--`, `+=` and other assignment operators | `TESSERA_JSX_SUBSET_MUTATION` | Use `const` and setters; in a handler the accumulating `let acc = init; for (const x of list) { acc += ...; }` form folds to `list.reduce(...)` (section 9.2) |
| `if`, `for`, `while`, `do`, `switch`, `try`, `throw`, labels in a component body | `TESSERA_JSX_SUBSET_STATEMENT` | Use `?:`, `&&`, `.map` in JSX. In a handler, `if`/`else`, `switch`, `for (const x of list) { ... }` with its `break`/`continue`, `list.forEach`, the accumulating `let` form (section 9.2), and an early `return;` are accepted; `var`, `while`, `do`, `for (;;)`/`for (let ...)`, `for...in`, a nested or rest destructured item, a `case` that falls through, a labeled jump, a jump outside any loop, and a jump or early return in an `async` handler or effect stay this code (the async one is `TESSERA_JSX_SUBSET_ASYNC`) and name the supported form. A handler `try` with no `await`, task binding or chain inside is this code: it has nothing to catch |
| `async`, `await`, `yield`, generators, promises | `TESSERA_JSX_SUBSET_ASYNC` | Use async data primitives ([`async-data-v1.md`](async-data-v1.md)); the exceptions are `useAsyncEffect(async () => { ... })` and its `useEffect(() => { void run(); async function run() { ... } })` spelling with `await sleep(ms)` or a service call, and `try`/`catch`/`finally` or an `onError` callback in it ([section 12.2](#122-async-effects-adr-104)), and the async handlers and `.then`/`.catch`/`.finally` chains of an async service method ([section 12.3](#123-async-handlers-and-promise-chains-adr-124)). `new Promise`, `Promise.resolve`/`Promise.reject`, `for await`, `async function*`, and `setTimeout`/`setInterval` in a handler or continuation are this code |
| `import()`, `require`, default import/export, `import * as` | `TESSERA_JSX_SUBSET_IMPORT` | Use named imports |
| Custom hooks | supported | Expanded at each call site ([`custom-hooks-v1.md`](custom-hooks-v1.md)) |
| Context outside the static form: a `createContext` without `<T>` whose default is not a literal, a `useContext` of something that is not a module-scope context, a provider codegen cannot resolve at compile time, or a handler-context provider value that is not a declared handler or `null` | `TESSERA_REACT_CONTEXT_FORM`, `TESSERA_REACT_CONTEXT_DYNAMIC`, `TESSERA_IR_UNSUPPORTED` | Use the static form ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 7); for app-wide or changing state use a service; a callback prop is forwarded through a declared handler |
| `useReducer` outside the limited form | `TESSERA_REACT_REDUCER_FORM` | Use the limited form ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 7) or a native handler |
| `memo`, `forwardRef`, portals; `useMemo`/`useCallback` outside the safe forms | `TESSERA_REACT_UNSUPPORTED_API` | Portals: use overlays ([`overlays-and-layers-v1.md`](overlays-and-layers-v1.md)). Compute in a `const`. `useMemo(() => pure expr, deps)` and `useCallback(setter-call arrow, deps)` lower as plain locals/handlers (Q16, `jsx-intrinsics-v1/react-compat.md` 4.2) |
| `useMemo`/`useCallback` list that disagrees with the inferred set, or names an expression | `TESSERA_REACT_MEMO_DEPS` | A mismatch is a warning (the compiler recomputes on the inferred set); a non-name element is an error like `useEffect`'s; an absent list is accepted (`react-compat.md` 4.2.1) |
| Lowercase tags with no alias mapping | `TESSERA_JSX_SUBSET_HTML_TAG` | See the alternative in `jsx-intrinsics-v1/html-aliases.md` |
| Member tags outside the built-in startup namespaces, namespace tags, dotted component types | `TESSERA_JSX_SUBSET_DYNAMIC_TAG` | Use a fixed tag; the startup exception is [`startup-api-v1.md`](startup-api-v1.md) section 4. A plain `<C>` whose tag resolves to a value at run time is a dynamic feature (section 19), not a member tag |
| `==`, `!=` (other than against `null`/`undefined`) | `TESSERA_JSX_SUBSET_LOOSE_EQUALITY` | Use `===`, `!==` |
| `??`, `?.`, `**`, bitwise operators, comma, `typeof` outside the interpreted tier, `instanceof`, `delete`, `void` (except `??`/`?.` over optionals, `key in value` membership, `void run();` starting the `async function run()` of an effect, section 12.2, and `typeof` in the interpreted tier, section 19) | `TESSERA_JSX_SUBSET_OPERATOR` | Not available in the compiled tier |
| Arbitrary calls, method calls other than `.set`/`.map` (`.test` only on a regex literal) | `TESSERA_JSX_SUBSET_CALL` | Use an allowlisted function or a native handler |
| Arrow or function values outside section 9, JSX as a value, dynamic `<C>` tags (compiled tier) | `TESSERA_JSX_SUBSET_FUNCTION_VALUE` | Declare a handler, or compile the unit for the interpreted tier (ADR-140, section 19) |
| Object/array literals outside sections 8.4 and 8.5 | `TESSERA_JSX_SUBSET_LITERAL` | Use state or a constant |
| Dynamic `style` keys or spread in `style` | `TESSERA_JSX_SUBSET_STYLE_DYNAMIC` | Use literal keys |
| `dangerouslySetInnerHTML`, `innerHTML`, DOM/window/document/localStorage/navigator access, `querySelector`, `addEventListener` | `TESSERA_JSX_SUBSET_DOM` | The typed substitute the hint names ([`dom-substitutes-v1.md`](dom-substitutes-v1.md), ADR-110); a literal `querySelector`/`getElementById`/`closest` is resolved at compile time inside the component (section 3.1, ADR-120); `dangerouslySetInnerHTML` has none |
| Hooks in conditions, loops, handlers or nested functions | `TESSERA_REACT_HOOK_ORDER` | Move to the top of the component |
| State setter called during render | `TESSERA_REACT_SETTER_IN_RENDER` | Call it in a handler or an effect |
| Missing or extra effect dependency | `TESSERA_REACT_EFFECT_DEPS` | Match dependencies exactly |
| Missing key on a list element | `TESSERA_REACT_LIST_KEY` | Add `key` |
| Types in `.jsx`; `enum`, `interface ... extends`, a generic `interface`, a generic alias with a default type argument or wrong arity, `never`, `object`, etc. | `TESSERA_JSX_SUBSET_TYPES` | Use the types of section 5 |
| Array methods other than `.map`, `.filter`, `.reduce`, `.slice`, `.sort` and `.findIndex` (`forEach`, `reverse`, ...) | `TESSERA_JSX_SUBSET_ARRAY_METHOD` | Compute the list into a local, or do it in developer C++ |
| Bare `number` type | `TESSERA_JSX_TYPE_NUMBER` | Write `int` or `float` (section 5); the help text names the likely one from the member or variable name (`count` gives `int`, `price` gives `float`; ADR-111 item 5) |
| `any` as a type | `TESSERA_JSX_TYPE_ANY` | Write the concrete type, or declare a record (ADR-058 typing rule 3); `unknown` is the interpreted-tier dynamic type (`TESSERA_TIER_DYNAMIC_UNKNOWN`, section 19) |
| `Record<K, V>`, `Map<K, V>`, `ReadonlyMap` with a key other than `string` or a string-literal union/alias, or without type arguments; bare `Set` | `TESSERA_JSX_TYPE_MAP` | `Record<string, V>`, `Map<string, V>`, `ReadonlyMap<string, V>` and a string-literal key union or alias (issue #1884) are accepted as the keyed collection `map<string,V>` (ADR-111 item 4, ir-v1.md section 2): read `m[k]` or `m.get(k)`, test `m.has(k)`, `Object.keys(m)`, `Object.values(m)`, loop directly over the map (keys, `mapKeys`), write by copy `{ ...m, [k]: v }` or `new Map(m).set(k, v)` / `.delete(k)`, empty `{}` or `new Map()`; a mutating `.set` on a map held in state, `.size`, `Object.entries` (`TESSERA_IR_UNSUPPORTED`, names `Object.keys`), a numeric or other key type and a map of maps are not accepted. `Set<T>`, `ReadonlySet<T>` and `new Set(list)` are accepted as a unique list `T[]` (not here: a bare `Set` without its type argument is this code) |
| `useState([])` or `useState({})` with no type argument | `TESSERA_JSX_TYPE_STATE_UNTYPED` | Write `useState<Item[]>([])` or `useState<Item>({})` |
| Reading an animated value (`v.value`) | `TESSERA_JSX_SUBSET_ANIMATED_READ` | Pass the animated value whole (section 7) |
| `return` inside an effect body other than the final cleanup | `TESSERA_REACT_EFFECT_RETURN` | Use the cleanup form (section 7) |
| `requestAnimationFrame`, `cancelAnimationFrame`, `requestIdleCallback` (bare or on `window`), `useAnimationFrame`/`useFrame`/`useTick` | `TESSERA_REACT_TIMING_API` | ADR-090: CSS `transition`/`@keyframes`, `useAnimatedValue`, `startViewTransition`, or a custom native element (ADR-028). `setTimeout`/`setInterval` get no dedicated code; they are accepted in an effect body (section 12.1) |
| `el.animate(...)`, `el.getAnimations()` | `TESSERA_REACT_WEB_ANIMATIONS_API` | ADR-090: CSS `transition`/`@keyframes`, or `useAnimatedValue` |
| Unknown `use...` hook name | `TESSERA_REACT_UNKNOWN_HOOK` | Use a core hook or a manifest hook (sections 7 and 7.1) |
| Known hook not in `ui.hooks.allowed` | `TESSERA_REACT_HOOK_NOT_ALLOWED` | Add it to `ui.hooks.allowed` (project sources only; package sources are exempt), or remove the call (warning when `ui.hooks.strict` is `false`) |
| Import cycle between files | `TESSERA_JSX_SUBSET_IMPORT_CYCLE` | Move shared code to a third file |
| Malformed or duplicate `bind::` id | `TESSERA_REACT_BIND_ID` | Use `[a-z][a-z0-9_]*`, unique in the project |
| `bind::` annotation in a position other than before a handler or `useEffect` | `TESSERA_REACT_BIND_POSITION` | Move the comment (section 9.3) |
| A hook written in a form other than those of section 7 (for example `const x = useState(0);`) | `TESSERA_REACT_HOOK_FORM` | Use the form of the table in section 7 |
| Native handler with an empty body | `TESSERA_REACT_NO_PREVIEW_BODY` (warning) | Write the preview body (section 9.3 of the subset spec) |
| Native handler body that is not setter calls plus an optional final `return` | `TESSERA_REACT_PREVIEW_BODY` (warning) | Keep only setter calls and a final `return`; the C++ is the real behavior |
| Member access on a value of unknown record type; a list index literal that is not a whole number | `TESSERA_JSX_SUBSET_MEMBER` | Declare a type for the value; write an `int` index (ADR-134) |
| Unknown attribute or event name on an intrinsic | `TESSERA_JSX_SUBSET_UNKNOWN_PROP` | See the element's spec (section 11) |
| Children on a leaf intrinsic or on a component without a `children: Children` prop | `TESSERA_JSX_CHILDREN_NOT_ALLOWED` | Remove them, or declare the prop (sections 5, 10.4) |
| Operand or argument type mismatch | `TESSERA_JSX_TYPE_MISMATCH` | Convert explicitly or fix the type |
| Exceeding a parser limit | `TESSERA_JSX_LIMIT_*` | Split the file or simplify the expression (section 15) |

### 12.1 Timers in effects (ADR-104)

A `useEffect` body with no `// Note: bind::<id>` annotation may hold timers, next to the setter, dispatch and service
calls it already allows (jsx-subset-v1.md section 9.2). Implemented; the design and its limits are
[ADR-104](../../decisions/ADR-104-timers-and-async-in-effects.md).

```tsx
useEffect(() => {
  const t = setTimeout(() => setToast(false), 3000);
  return () => clearTimeout(t); // optional: the effect owns the timer already
}, [toast]);
useEffect(() => { setInterval(tick, 1000); }, []); // `tick` is a declared inline handler
```

- **Forms.** `setTimeout(cb, ms[, { keepAlive: true }])` and `setInterval(cb, ms[, { keepAlive: true }])` as top-level
  statements, optionally `const t = ...`; `clearTimeout(t)`/`clearInterval(t)` only on a handle the same effect stored.
  `cb` is a parameterless arrow of setter/dispatch/service calls or an inline handler name (never a `bind::` handler or
  another timer); `ms` is a pure expression whose reads are effect dependencies (`TESSERA_REACT_EFFECT_DEPS`
  unchanged). The optional third argument is `{ keepAlive: true|false }` (one boolean literal, no spread), else
  `TESSERA_IR_UNSUPPORTED`. A component symbol named `setTimeout` shadows the global; any other use needs a native region.
- **Lifetime.** The effect owns what it starts: its cleanup, a change of dependencies and unmount cancel its timers, and the next run starts them again. No handle id is exposed.
- **Clock.** Deadlines are on the injected clock and the loop's timer queue, through the `TimerHost` service the
  component requires (`tessera.timers`, added implicitly): no wall-clock read, a static UI idles until the next
  deadline, a `Suspended` app holds the timers. An interval below 50 ms runs at 50 ms (ADR-090: not a frame driver).
- **Sugar.** `useTimeout(fn, ms[, { keepAlive: true }]);` and `useInterval(fn, ms[, { keepAlive: true }]);` as
  component-body statements, and `const d = useDebouncedValue<T>(v, ms[, { keepAlive: true }]);`, are rewritten by the
  shim pass to the effects above: `useEffect(() => { setTimeout(fn, ms[, opts]); }, [ms])` with a start marked `latest`; the debounce is
  `const [d, set] = useState<T>(v)` plus `useEffect(() => { setTimeout(() => set(v), ms[, opts]); }, [v, ms])`, so a
  change of `v` or `ms` cancels the pending copy and starts it again. `fn` is an arrow or a declared handler name (what
  it reads is no dependency and never restarts the timer); `ms` is a number literal
  or a name; `v` is a name and `useDebouncedValue` requires its type argument, as `useState` does. Any other shape is
  `TESSERA_SHIM_FORM`: a bound result for the two statement hooks, a compound argument, a missing delay or a malformed
  option. A project hook of the same name keeps its meaning. Bare names, no import. The timer runs the
  callback of the latest render ([state updates](state-updates-v1.md) section 4).
- **Clock (`useNow`, #1611).** `const now = useNow(ms[, { keepAlive: true }]);` as a component-body statement is the
  blessed way for a component to show time that moves. `now` is a `float`: whole milliseconds on the app clock,
  `TimerHost::now_ms()` (the injected clock, anchored to the Unix epoch by the composition root; `ManualClock` in
  tests). The clock is read when the effect runs (mount and every change of `ms`) and then every `ms`; `ms <= 0` reads
  once and arms nothing, so `useNow(running ? 1000 : 0)` starts and stops the tick and a static screen schedules no
  wake and presents nothing between changes. Unmount cancels the tick. It is rewritten by the shim pass to
  `const [now, set] = useState(<preview instant>)` plus an effect holding `tesseraClock(set, ms[, opts])`, which lowers
  to a `startTimer` of method `now` (ir-v1.md section 2.1); `ms` is a pure expression of props and state whose names
  are the effect's dependencies (a local constant cannot be one, so write the condition inline). Any other shape is
  `TESSERA_SHIM_FORM`. The initial value is the fixed preview instant 2026-01-01T00:00:00Z (1767225600000 ms): a
  design-time preview runs no effect and has no clock, so it renders that "now"; at run time the effect replaces it.
  A window's `WindowHost::services()` provides a per-window `TimerHost` over the group's clock and queue, anchored to
  the epoch once at startup (the group's own `WindowDevice::services()` host has no surface gate); `TestApp`
  (`timer_host()`) provides one on its `ManualClock`. The period clamp and its warning apply to a positive literal. It is not a frame driver (ADR-090): animate with CSS or `useAnimatedValue`.
- **Clamp warning.** A literal `setInterval` delay below 50 ms (the `TimerHost` clamp) lowers with the warning `TESSERA_JSX_TIMER_INTERVAL_CLAMPED`; an expression delay is clamped silently.
- **Surface pause.** A `TimerHost` owns a pause gate: a hidden, occluded or minimized `WindowHost` sets it (the preview
  sets it for a backgrounded or screen-off platform life), so non-`keepAlive` timers keep their deadlines, fire nothing
  and wake nothing until the surface returns; an overdue timer then fires once. `keepAlive` timers ignore it; the
  app-level `Suspended` pause and the clamp still apply. Cleanup and dependency changes cancel timers as before, so a cancelled callback never calls a setter after cleanup.

### 12.2 Async effects (ADR-104)

`useAsyncEffect`, and its `useEffect(() => { void run(); async function run() { ... } })` equivalent, are the one place
`async` and `await` are accepted; design and open points: [ADR-104](../../decisions/ADR-104-timers-and-async-in-effects.md).

```tsx
useAsyncEffect(async () => {
  setStatus("saving");
  await sleep(delayMs);
  setStatus("saved");
}, [delayMs], (e) => setError(e.message));
```

- **Form.** `useAsyncEffect(async () => { ... }, [deps], onError?)` is a component-body statement: a parameterless
  `async` arrow with a block body, imported from `"tessera"`, rewritten to the `useEffect` of an async arrow. The
  equivalent `useEffect(() => { void run(); async function run() { ... } }, [deps], onError?)` passes that arrow after
  checking its body is exactly `void run();` and one parameterless `async function run()` declaration, in either order.
  `void` is accepted only there; `async function`, `async` or `await` elsewhere is `TESSERA_JSX_SUBSET_ASYNC`. Reads are
  dependencies as before (`TESSERA_REACT_EFFECT_DEPS`), including `onError`'s.
- **Body.** The inline-effect statements of section 12.1 (setter, dispatch, service and timer calls) and top-level
  `await sleep(ms)` (`ms` pure; `sleep` is the global unless shadowed). Each `await` is a step boundary. No `bind::`
  region (it cannot hold an `await`), no `await` inside an `if` or another arrow, no `await` of anything but `sleep`, a
  service call or a task local, and no cleanup: `TESSERA_JSX_SUBSET_ASYNC` or `TESSERA_REACT_EFFECT_RETURN`.
- **Awaiting a `fetch`.** `const t = await fetch(url).then(r => r.text());` ([`query-v1.md`](query-v1.md) section 5).
- **Awaiting a service.** `await api.load(id);` and `const r = await api.load(id);` on a method the manifest declares
  `"async": true` ([`services-manifest-v1.md`](services-manifest-v1.md) section 2); async must be awaited and sync cannot
  (`TESSERA_REACT_SERVICE_ASYNC`). `r` is a local of later statements (scalar, record, list; `r.field` reads a field),
  not a C++ keyword. The C++ method is a coroutine taking the run's `TaskContext` first, so its request cancels with it.
- **Errors.** `try { ... } catch (e) { ... } finally { ... }` (also `catch {}`, `try/finally`), async effect only,
  top-level or nested. `await` in the try body only, not catch/finally (no `co_await` in a C++ handler; `try` elsewhere
  is `TESSERA_JSX_SUBSET_STATEMENT`). `e` and `e.message` are the error string; a cancelled run runs no clause.
  An uncaught error runs the optional fourth argument `onError`, a parameterless or `(e)` arrow of setter, dispatch and
  service calls only (`TESSERA_REACT_HOOK_ARG`, also on a sync effect); without it the run ends and
  `AsyncEffectHost::report_failure` records it (counted, last text, optional sink), never thrown into the frame loop.
  A window app's `WindowDevice` installs the diagnostics sink: the failure logs once as an `Async`-category error
  record (paths redacted, text bounded) and increments the `async.effect.failures` counter. An app root that wants a
  boundary route replaces the sink through `AsyncEffectHost::set_failure_sink`.
- **Lifetime.** The body is a task under the `AsyncEffectHost` service the component requires (`tessera.async_effects`,
  added implicitly); a changed dependency and unmount cancel it, and the task checks its token before every resume, so a
  cancelled run never reaches its next setter. Nothing runs inline (the first step posts to the completion queue); a full
  scope refuses the run. `sleep` is on the injected clock and shares the timers' pause. `WindowDevice::services()` and
  `WindowHost::services()` provide the host on the group's clock, timer queue and completion queue next to `TimerHost`;
  a host that attached another loop queue still drains the group's own queue every tick.
- **Task locals.** `const pending = api.load(id); ... const name = await pending;` (or `await pending;` for a void
  method) binds the `async` manifest method's lazy `Task<T>` local and awaits it later as one step. The binding is top
  level or in a try body and is awaited once there (an outer binding may be awaited inside a try body), never read as
  a value, and never left unawaited; errors follow the same `try`/`catch`/`onError`/host route, and a task that returns
  no value cannot be bound with `const` (`TESSERA_JSX_SUBSET_ASYNC` or `TESSERA_JSX_ASYNC_TYPE`).
- **Boundary route.** `AsyncEffectFailureRoute` turns an uncaught failure into a `BoundaryTable` `Async` report; no
  compiled error-boundary root registers it by itself yet.

### 12.3 Async handlers and promise chains (ADR-124)

A handler may start work that finishes later. Two spellings are accepted, over an `async` method of a `useService`
binding ([`services-manifest-v1.md`](services-manifest-v1.md) section 2); both lower to one *handler task* owned by one
async slot of the component ([ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md) decision 1).

```tsx
const save = async () => {
  try {
    const name = await api.load(id);
    setTitle(name);
  } catch (e) {
    setError(e.message);
  } finally {
    setDone(done + 1);
  }
};
<View onClick={() => api.load(id).then(name => api.count(name)).then(n => setSize(n))
                      .catch(e => setError(e.message)).finally(() => setBusy(false))} />
```

- **`async` handler.** `const f = async () => { ... }` (a declared handler) or `onX={async () => { ... }}`: a block body
  of handler statements, `await svc.m(...)` / `const r = await svc.m(...)`, `await sleep(ms)`, `try/catch/finally` (with
  `await` in the try body only) and chains. Parameters are plain names, as for a synchronous handler (the event, or what
  a callback prop passes); the run keeps its own copies of them and of the list values the handler reads. A step local
  may not take a parameter's name, and `preventDefault()` / `stopPropagation()` are `TESSERA_JSX_SUBSET_ASYNC` (the
  event is dispatched before the first step). No destructured parameter and no `bind::` region. One slot per call site:
  the rows of a list share it. `async` anywhere else is `TESSERA_JSX_SUBSET_ASYNC`.
- **Chain.** A top-level statement `svc.m(a).then(r => ...)...`: at most one `.catch`, one trailing `.finally`, `.then`
  steps before the `.catch`. A `.then` callback is an arrow of setter and service calls, or one arrow whose whole body
  is the next async service call (`r => svc.next(r)`), whose result the following `.then` receives. The parameter type
  is the manifest's result type; a step that returns no value has no parameter. Locals of the enclosing handler are not
  visible in a step (read state or props). A `useAsyncEffect` statement may be a chain too, with its own `.catch`. A
  `fetch` chain: [`query-v1.md`](query-v1.md) section 5. `.then(setter)` is not accepted.
- **Join (`Promise.all`, `Promise.race`, `Promise.allSettled`).** Over a **literal array of 2 to 8 calls of async
  service methods or `fetch(url).then(r => r.json<T>())` / `.text()`**, as `await Promise.all([a.x(), b.y()])` (a
  statement, or the initializer of a `const`) in an `async` handler or in a `try` body, or as the base of a chain,
  `Promise.all([...]).then(([a, b]) => ...).catch(...)`. It is **one step** of the handler task, however many children:
  the children start together under the run's token and are cancelled with it. The result is typed (decision 3):
  - `all` and `allSettled` resolve to a fixed-arity tuple, **destructured with one name per call**: `const [a, b] =
    await Promise.all([...])` or `.then(([a, b]) => ...)`. This array pattern (plain names, no holes, defaults, rest or
    nesting) is the only array destructuring the subset has; anywhere else it is `TESSERA_JSX_SUBSET_STATEMENT` (or
    `TESSERA_JSX_SUBSET_ASYNC` over a value that is not a join). Binding the tuple to one name, or the wrong number of
    names, is `TESSERA_JSX_ASYNC_TYPE`. `all` may have void children when its result is not bound.
  - `race` needs children of one result type and resolves to the winner's value: `const first = await
    Promise.race([...])` or `.then(first => ...)`. The losers are cancelled once the winner resolved (a token linked to
    the run's, so the run itself is untouched). A void child is `TESSERA_JSX_ASYNC_JOIN`.
  - `allSettled` never rejects, so it needs no error route; each member is a record `{ ok, value, error }` read as
    `a.ok`, `a.value`, `a.error`. V1 reads `value` as a default `T` and `error` as an empty string where they do not
    apply, instead of `T | null` / `string | null` (the surface has no null test on a local yet): test `a.ok` first.
  - `all` and `race` reject when a child fails (the first failure for `race`, an aggregate whose text is the first
    failure for `all`), so they need an error route like any failing step (`TESSERA_JSX_ASYNC_UNHANDLED`). The join is
    idempotent (latest wins) only when every child method is.
  - A non-literal list (`Promise.all(items)`), fewer than 2 or more than 8 members, a member that is not a call of an
    async method of a `useService` service, a `race` over different result types, or a bound void child is
    `TESSERA_JSX_ASYNC_JOIN`. A bare `fetch(url)` member, `Promise.resolve/reject` and `new Promise` stay rejected.
- **Error route.** A failing step needs a `.catch` or an enclosing `try` with a `catch` (`TESSERA_JSX_ASYNC_UNHANDLED`);
  an error boundary is not one, and there is no run-time unhandled rejection. A `try` with no step inside is
  `TESSERA_JSX_SUBSET_STATEMENT`; an `await` in `catch`/`finally`, or a chain in `.finally`, is `SUBSET_ASYNC`.
- **Optional results.** `?.` on a non-`optional<T>` result warns `TESSERA_JSX_ASYNC_TYPE`.
- **Bounds.** 8 steps in one chain or async handler and 8 async handlers or chains per component:
  `TESSERA_JSX_ASYNC_DEPTH`. A malformed chain (second `.catch`, `.finally` not last, `.then` after `.catch`, a
  two-argument `.then`, a callback that is not an arrow): `TESSERA_JSX_ASYNC_CHAIN`. A step with no derivable type (a
  parameter after a step that returns nothing, a `.then` body that is not setter calls or one async call):
  `TESSERA_JSX_ASYNC_TYPE`.
- **Lifetime.** The event starts the task and returns; the first step runs at the next completion drain, never inside
  the handler. A new start of the same site cancels the previous run (latest wins) when every awaited method is
  `"idempotent": true`; otherwise a second start while it runs is ignored and counted, and the call is not cancelled.
  Unmount cancels the run, and a cancelled run runs no clause. A refused spawn (closed or full scope) is a counted
  `Budget` failure of the host. A parked row's instances are unmounted. While the app is suspended a run waits between
  its steps (at most 32 runs; [async design](../design/async.md)). A run given a value that keys a `useResource` of the
  component drops its response once that key differs (ADR-124 decision 1.7; [async design](../design/async.md)). Not
  yet: `await` in loops (rejected by decision, ADR-124 owner decision 4).

## 13. Diagnostics

### 13.1 Format

A diagnostic has: `code`, `severity` (`error` or `warning`), `message`, `span`, optional `suggestion` (text, and optionally one text edit), and optional related spans (for example the opening tag for a closing-tag mismatch). Codes are stable strings of the form `TESSERA_JSX_<AREA>_<NAME>` (lexing, parsing, subset, type, startup) or `TESSERA_REACT_<NAME>` (React-style rule checks, [`compiler.md`](../design/compiler.md) section 4). A code is never reused for a different meaning.

Lexing and parsing codes: `TESSERA_JSX_LEX_*` (invalid character, unterminated string/comment/template, invalid escape, invalid UTF-8, lone CR) and `TESSERA_JSX_PARSE_*` (unexpected token, missing `;`, mismatched tags, unclosed element). The full list is generated from the source and tracked by the diagnostics golden tests (section 17), not copied here.

Async codes ([ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md)): `TESSERA_JSX_ASYNC_UNCONSUMED` (error) is a `fetch(...)` whose result is neither the receiver of `.then`/`.catch`/`.finally`, nor awaited, nor bound to a local one of those reads: a fire-and-forget request is the detached task the runtime forbids, and the lowering would drop it without a word. It is reported by the rules pass (`network.cpp`) in any component or hook, and the genui sandbox reads it as `GENUI_NETWORK_UNCONSUMED`. `TESSERA_JSX_ASYNC_UNHANDLED` (a failing step with no error route), `TESSERA_JSX_ASYNC_CHAIN` (a malformed chain), `TESSERA_JSX_ASYNC_DEPTH` (more than 8 steps or 8 slots) and `TESSERA_JSX_ASYNC_TYPE` (a step with no derivable type, or a warning for `?.` on a non-`optional<T>` result) are reported by the rules pass (`async_handler.cpp`, section 12.3). `TESSERA_JSX_SUBSET_ASYNC` also names the rejected promise spellings of section 12 (`new Promise`, `Promise.resolve`/`Promise.reject`, `for await`, `async function*`, a timer in a handler or continuation); the parser and `async_handler.cpp` report it. `TESSERA_JSX_ASYNC_JOIN` (a `Promise.all/race/allSettled` outside the allowed shape: a literal array of 2 to 8 async service calls or `fetch` body reads, one result type for a `race`, no bound void child) is reported by `async_join.cpp`. The analyzer half is covered by `tests/unit/analyzer_async_chain_tests.cpp`, one fixture per row of the ADR-124 decision 2 table.

**Stability rule.** A code's spelling and meaning are fixed once it ships: it is never reused for a different construct, and a reworded message is a golden diff rather than a new code. Adding a code, renaming one, or narrowing what one means requires, in one change: the code in [`diagnostic_registry.hpp`](../../src/compiler/analyzer/include/tessera/compiler/jsx/diagnostic_registry.hpp) (sorted single list of every stable code, including those a later pipeline stage owns), a minimal fixture in [`jsx_diagnostics_cases.hpp`](../../tests/unit/jsx_diagnostics_cases.hpp) that reports the code once with its exact byte span, resolved line:column and bounded one-line message (or an explicit skip entry naming the stage that owns the code), and the byte-compared golden [`diagnostics-registry.txt`](../../tests/golden/jsx/diagnostics-registry.txt). The registry test (`jsx_diagnostics_registry`) scans the analyzer and rules sources for emission sites and fails on an emitted code with no fixture, a fixture for a code nothing emits, a listed code with no fixture and no skip entry, or golden drift; its failure text says that adding or renaming a code requires updating the golden.

**Coverage.** A fixture names the entry point that owns its code: the lexer, one of the parser entry points (expression, JSX, type, module), or the Tier-1 rules, whose fixtures parse a small module and then run it through [`analyze_module`](../../src/compiler/rules/include/tessera/compiler/rules/analyze.hpp) so the span and the message are the rules stage's own output. A code that no stage emits yet is an explicit skip entry in [`jsx_diagnostics_cases.hpp`](../../tests/unit/jsx_diagnostics_cases.hpp) that names its owner and the reason; the test fails as soon as a skipped code starts being emitted, so the skip cannot hide a new emission site. The skips today are `TESSERA_JSX_CHILDREN_NOT_ALLOWED` (the intrinsic element-constraint evaluation in `src/schema/`; the code is only a `ConstraintRow` code string, no pass emits it), `TESSERA_JSX_SUBSET_ANIMATED_READ` and `TESSERA_REACT_SETTER_IN_RENDER` (later analyzer slices), `TESSERA_JSX_SUBSET_IMPORT_CYCLE` (project resolver), `TESSERA_JSX_TYPE_MISMATCH` (type/lowering). The test's summary line prints the live counts of registry codes, fixtures, skips and emitted codes.

### 13.2 Spans

A span records: project-relative file path with POSIX separators, byte offset and byte length in the
UTF-8 file, and 1-based start/end line and column, where a column counts Unicode code points from the
start of the line. [`ir-v1.md`](ir-v1.md) section 8 defines the same span fields. Byte offsets exist so that the designer's patch writer can edit text exactly
([ADR-037](../../decisions/ADR-037-self-contained-wasm-designer.md) item 6).

### 13.3 Error count

The front end reports all independent errors it can find in a file, in source order, up to the
diagnostics limit of section 15. Errors caused only by an
earlier error (for example a use of a name whose declaration failed) are not reported.

## 14. Error-tolerant parsing (live view)

The command-line compiler stops generating for a component that has errors. The designer needs to
keep showing the previous result while the developer types, so the parser has a recovery mode with
these rules ([ADR-037](../../decisions/ADR-037-self-contained-wasm-designer.md) item 3):

- **Recovery unit**: one top-level item. After a parse error inside a top-level item, the parser skips
  tokens until the start of the next top-level item (a line whose first token is `import`, `export`,
  `type`, `function`, or `const` at brace depth 0) and continues.
- **Per-component status**: each component is `Valid` or `Invalid`. An `Invalid` component produces no
  IR; the designer keeps the last IR that was valid for the same `ComponentId`.
- **Isolation**: an error in one component never changes the IR of another component in the same file.
- **Same diagnostics**: recovery mode reports the same codes and spans as the compiler for the same
  input; it only continues after the error. It never fabricates tokens or auto-corrects source.
- **Determinism**: the recovery result depends only on the file contents.
- **Incremental input**: the designer gives the front end the full text of a changed file. Incremental
  re-lexing is an optimization that must produce identical results (section 17).

Recovery mode is not used by production code generation.

## 15. Determinism and limits

- Output depends only on the input text, the project configuration and the manifests; no wall
  clock, random values, absolute paths, environment variables or locale.
- Identical input produces byte-identical AST dumps, IR and diagnostics.
- The front end allocates from bounded arenas and has configurable limits for: file size, token
  count, nesting depth of parentheses/JSX/expressions, number of diagnostics per file, and number of
  components per file. Exceeding a limit is an error with its own code
  (`TESSERA_JSX_LIMIT_*`), never a crash or a hang. Default values, decided by the project owner as
  starting points to be re-measured once the parser exists, and changeable in project configuration:

  | Limit | Default | Code |
  |---|---|---|
  | File size | 1 MiB | `TESSERA_JSX_LIMIT_FILE_SIZE` |
  | Tokens per file | 200000 | `TESSERA_JSX_LIMIT_TOKENS` |
  | Nesting depth (parentheses, JSX elements, expressions) | 128 | `TESSERA_JSX_LIMIT_DEPTH` |
  | Diagnostics per file (reporting stops after this many) | 100 | `TESSERA_JSX_LIMIT_DIAGNOSTICS` |
  | Components per file | 64 | `TESSERA_JSX_LIMIT_COMPONENTS` |

  The configuration keys are `ui.limits.maxFileBytes`, `maxTokens`, `maxNestingDepth`, `maxDiagnostics`
  and `maxComponents` ([`project-config-v1.md`](project-config-v1.md), section `ui`), in the order of the
  table.
- It is portable C++: no operating-system, threading or filesystem calls inside the parser. File
  reading happens in the caller so the same library links into the native CLI and the Wasm module.

## 16. Front-end output

### 16.1 AST contract

The parser outputs a normalized module AST: imports, type aliases, constants, and components with
their props, hook declarations, handler declarations, local constants, and one JSX tree. Every node
carries a span. The AST is internal: it is not serialized as a public format, and code generation
reads only the IR (AGENTS.md Non-negotiables item 4).

### 16.2 Generated typings

For editor support the build generates `.d.ts` files: framework typings for `"tessera"` (intrinsic
props, event objects, built-in hooks, and the type aliases `int` and `float`) and, per project, typings for components and for
`ui/elements.json` ([`custom-elements-v1.md`](custom-elements-v1.md)). Editors use them for completion
and hover; the front end does not read them to decide validity.

An **exported custom hook** gets a typing too: its declared parameters and its return type, so
completion and signature help work at the call site. The typing is generated from the declaration, not
from the expansion, because the expansion is per call site and the editor sees one function
([`custom-hooks-v1.md`](custom-hooks-v1.md) section 5).

## 17. Tests

- **Corpus**: one passing fixture for every grammar production and every accepted form in sections 4
  to 11; one rejection fixture for every row of section 12, each checked for code, span and message.
- **Diagnostics goldens**: the full diagnostic text for each rejection fixture is stored and compared.
  The code registry (section 13.1) additionally pins one minimal fixture per stable code — code,
  span, line:column and bounded message — and compares `tests/golden/jsx/diagnostics-registry.txt`
  byte for byte.
- **Determinism**: parse twice and in different directories; AST dumps, IR and diagnostics are
  byte-identical.
- **Fuzzing**: random and mutated inputs must never crash, hang or exceed the limits of section 15;
  they must produce either an AST or diagnostics.
- **Recovery mode**: for each rejection fixture, truncated and edited variants keep the other
  components valid and produce the same diagnostics as the compiler; incremental re-lexing equals a
  full parse.
- **Spans**: every node's span slices the source text to exactly its token range, including with
  CRLF files and non-ASCII text.
- **Subset parity with the designer**: for the corpus, the IR evaluator in the Wasm engine and
  generated C++ give the same scene snapshots
  ([ADR-037](../../decisions/ADR-037-self-contained-wasm-designer.md) item 4); handlers of section 9.2
  are covered, and native handlers are covered through their preview bodies.
- **Round trip for patches**: a source patch produced by the designer's style editing re-parses to the
  intended IR and leaves unrelated text unchanged.

## 18. Open questions (no decision yet)

Decided by the project owner and recorded in the sections named: no automatic semicolon insertion
(3.6), optional preview body (9.3), `int`/`float` types (5), cleanup mapping (7), no reading of animated
values (7), lowercase HTML tag aliases accepted (10.1, ADR-039) and no `export default` (4 and 12), parser limit defaults and
configuration keys (15), numeric semantics and the pure-function allowlist
([`ir-v1.md`](ir-v1.md) sections 4.1 and 4.2), the hook manifest and its two V1 hooks (7.1), props of
`Image`, `Path` and `Spacer` (11.1), the default theme `default` and the `useThemeState()` hook (7.1), the theme asset format
([`stylesheet-v1.md`](stylesheet-v1.md) section 9.1), the manifest location (7.1), accepted image formats and
limits ([`resources.md`](../design/resources.md) section 2.1).

Still open:

- None.


## 19. Tiers (ADR-140, issue #1796)

The compiled tier lowers TSX to IR and generated C++; the interpreted tier lowers the same TSX to IR and runs it in the evaluator. One parser, analyzer, rules pass and IR serve both; the unit's tier is `FrontEndOptions::tier` (`compiled` by default, `interpreted`) and is recorded as `Module::tier`. A source in the compiled subset runs unchanged in either tier. The compiled tier rejects every dynamic feature with an error naming the feature and "interpreted tier only"; the interpreted tier accepts it. Function values, JSX values and dynamic components reuse the existing `TESSERA_JSX_SUBSET_FUNCTION_VALUE` code as their tier diagnostic (ADR-140 section 3, #1797); the other dynamic features use `TESSERA_TIER_DYNAMIC_*`. Recursive components keep the compiled tier's `TESSERA_IR_CYCLE` validator error. The standard-library forms added by #1798 keep their existing compiled subset diagnostics (`TESSERA_JSX_SUBSET_ARRAY_METHOD`, `TESSERA_JSX_SUBSET_CLASS`, `TESSERA_IR_UNSUPPORTED`), documented in [`interpreter-stdlib-v1.md`](interpreter-stdlib-v1.md). The IR records the features a unit uses in the additive `dynamicFeatures` list ([`ir-v1.md`](ir-v1.md) section 1): sorted, unique, omitted when empty.

An interpreted unit runs under the evaluator budget contract by default (steps, value bytes and expression depth: [`ir-v1-expr.md`](ir-v1-expr.md) section 4.6); a host may lower the caps for its trust profile or opt out with `Evaluator::Budget::unlimited()`.

| Dynamic feature | Accepted in `interpreted` | IR | `compiled` code | `dynamicFeatures` |
|---|---|---|---|---|
| `unknown` value type | `unknown` as a type (a JSON tree at run time) | type `unknown` | `TESSERA_TIER_DYNAMIC_UNKNOWN` | `unknown` |
| Heterogeneous tuple | `[T1, T2, ...]` type (homogeneous `[T, T]` stays `T[]`) | type `tuple<T1,T2,...>` | `TESSERA_TIER_DYNAMIC_TUPLE` | `tuple` |
| `typeof` | `typeof expr` unary over any value | unary `typeof`; result `string` | `TESSERA_TIER_DYNAMIC_TYPEOF` | `typeof` |
| `Array.isArray` | `Array.isArray(expr)` predicate | call `isArray`; result `bool` | `TESSERA_TIER_DYNAMIC_ARRAY_IS_ARRAY` | `array-is-array` |
| User type guard | `function isX(v: T): v is U { return <predicate>; }` (module-scope helper, one parameter, one `return` pure expression) | `typeGuard`, binding `v` over the value and predicate | `TESSERA_TIER_DYNAMIC_TYPE_GUARD` | `type-guard` |
| Checked cast | `expr as T` where `T` is a declared alias/record, a tuple or `unknown` | `checkCast`; a value or a `CastFailure` value | `TESSERA_TIER_DYNAMIC_CAST` | `cast` |
| Function values and closures | Local helper functions, arrow and `function` expressions stored or passed as values, render props, callbacks through props, higher-order components, JSX elements and fragments as values | `lambda`, `invoke`, `element`; prop type `function` | `TESSERA_JSX_SUBSET_FUNCTION_VALUE` | `function-value` |
| Dynamic components | `<C />` where `C` is a local, prop, helper or computed component value; a function component declared inside a component body; `{...props}` spread on a dynamic component | `Component` with `componentExpr` / `spreadProps`; `componentRef` for a declared component used as a value | `TESSERA_JSX_SUBSET_FUNCTION_VALUE` | `dynamic-component` |
| Dynamic children | An expression child that evaluates to an element, text, null or a list at render time | `Dynamic` node with `dynamic`; `element` values build in their creating render's scope | `TESSERA_JSX_SUBSET_FUNCTION_VALUE` (for its function or JSX value) | `dynamic-element` |
| Recursive components | A component that reaches itself (directly or through other components) while rendering | component nodes with `dynamicFeatures` `recursive-component`; the scene walk bounds depth | `TESSERA_IR_CYCLE` | `recursive-component` |
| Standard library | Array (non-mutating ES2023 set plus `push`/`sort` on copies), String, Math, Number, `JSON.parse`/`stringify`, Object `entries`/`fromEntries`/`keys`/`values`, plain object literals, dynamic member/index reads, `?.[k]`, component `const` object/array destructuring and spread, arrow/function parameter object/array destructuring, inline-handler object parameter patterns ([`interpreter-stdlib-v1.md`](interpreter-stdlib-v1.md)) | canonical `Call` names (`arrayJoin`, `objectOf`, `indexGet`, ...); `Lambda` callbacks; `dateFromMillis`/`intlFormatNumber`/`intlFormatDate` host seams | existing subset diagnostics (see the note above) | `stdlib` |

Common subset stays common in both tiers: primitive assertions (`as int`, `as any`, `as CSSProperties`) are no-ops, `key in value` is `mapHas` (maps, and records/JSON objects in the evaluator), and `Record<string,T>`/`Map<string,T>` is `map<string,V>`. A failed checked cast is a value (`expected`, `reason`), never an exception or undefined behavior; the evaluator narrows with `typeof`, `in`, `Array.isArray`, guards and casts. Values are immutable or copy-on-write and reference-counted: no classes, prototypes, `this` binding, getters/setters, `eval`, `with`, `Proxy`, symbols or reference cycles. `any` remains `TESSERA_JSX_TYPE_ANY` in both tiers. The tier flag, diagnostics, IR list and evaluator are pinned by `tests/unit/interpreter_tier_tests.cpp`, `interpreter_tier_eval_tests.cpp`, `ir_dynamic_tests.cpp` and `ir_eval_dynamic_tests.cpp`; function values, closures, dynamic components and recursion budgets by `interpreter_function_tests.cpp`. The common-subset differential tests are unchanged.
