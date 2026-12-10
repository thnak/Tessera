# The roles of a Yoga node (patch 16)

Status: slice 1 landed (roles), slice 2 (hot and cold groups) below. Context: [node-cache-line-groups.md](node-cache-line-groups.md)
(the 64-byte rule), [PATCHES.md](../../third_party/yoga/PATCHES.md) patch 16, [ADR-096](../../decisions/ADR-096-yoga-maintained-fork.md).

## 1. Why roles first

`facebook::yoga::Node` was one 416-byte class whose members were touched by name from `CalculateLayout.cpp`, `Node.cpp`,
`CleanChildren.cpp` and `YGNode*.cpp`, and two value classes (`Style` 144 B, `LayoutResults` 168 B) that mixed many
concerns. Before moving any byte for speed, the node is split by **role**: one primary type per header, one
responsibility each, a name that says it, at most 64 bytes, reached through accessors so no call site names a raw field.
Where a role lives (a member, or a line of the arena slot) is then decided in one place.

## 2. The role table

| Role (header) | Bytes | Holds | Written by | Read by |
|---|---|---|---|---|
| `NodeTreeLinks` (`node/role`) | 32 | owner, child vector | insert, remove, replace, clone, splice | every walk; dirty propagation climbs `owner` |
| `NodeDirtyState` | 2 | hasNewLayout, isDirty, styleChanged, childListChanged, descendantTouched, noAbsoluteBelow, alwaysFormsContainingBlock, isReferenceBaseline, sawInexactCall | style/child edits, the layout, the box walk | the clean-children scan, the layout's visit test, the box walk |
| `NodeLayoutResult` | 28 | position (4), dimensions (2), generation | the node's own layout | the embedder, the parent's flex loop |
| `NodeLayoutBox` | 60 | measured size, margin, border, padding results, resolved direction, overflow flag | the node's own layout | the embedder, the parent |
| `NodeFlexState` | 12 | computed flex basis, its generation, flex line index | the parent's flex-basis and line steps | line building, flexing, baseline |
| `NodeMeasureCache` | 60 | last layout call, two inline measurements | the layout when it stores a result | the cache lookup |
| `NodeMeasureStamp` | 8 | config version, last owner direction, fill count | the layout when it stores a result | every entry to the layout |
| `NodeMeasureOverflow` | 8 | pointer to the other 14 measurements (lazy) | the cache writer | the cache lookup |
| `NodeCallbacks` | 24 | measure, baseline, dirtied functions | the embedder | leaf measurement, baseline, dirty marking |
| `NodeContext` | 24 | context pointer, config, node type, display:contents child count | creation, `setConfig`, child edits | config reads (errata, scale, version), child iteration |
| `NodeResolvedSize` | 16 | the style dimensions after min==max folding | `processDimensions` | size resolution of each child |
| `NodeStyleFlex` | 12 | direction, flex-direction, justify, align x3, position type, wrap, overflow, display, box sizing, flex, grow, shrink, basis | `YGNodeStyleSet*` | every visit |
| `NodeStyleSize` | 14 | dimensions, min, max, aspect ratio | `YGNodeStyleSet*` | every visit |
| `NodeStyleBox` | 54 | margin, padding, border (9 handles each) | `YGNodeStyleSet*` | every visit that resolves edges |
| `NodeStyleInsets` | 24 | position insets, gaps | `YGNodeStyleSet*` | relative position, gap resolution |
| `StyleValuePool` | 40 | indexed (fractional or large) values behind the style handles | `YGNodeStyleSet*` | only a handle that is indexed |

No role is above a line, so nothing needed a sub-role. `Style` is the façade over the five style roles and
`LayoutResults` over the layout roles; both keep their method names, and the layout code reads `computedFlexBasis()`,
`generationCount()`, `cachedLayout()` and so on instead of fields. `Node::resetLayout()` replaces `getLayout() = {}` and
`setLayout({})`: it forgets every result and the inexact-call mark but keeps the flex line index, as before.

Gate: `tests/unit/yoga_node_roles_tests.cpp` checks every role with `TESSERA_CACHE_LINE_GROUP` and round-trips every field
through the public accessors, a clone and a reset.

Slice 1 is a pure refactor: in this slice the roles are members of `Node`, so the node is 424 bytes (the 416 plus 8
bytes of padding between roles). Behaviour is byte-identical (all Yoga tests, the randomized clean-children
equivalence, the retained layout tests and goldens pass).
