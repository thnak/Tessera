# Tessera IR v1: FlowFigure nodes

Status: normative, part of [`ir-v1.md`](ir-v1.md) (split out to keep that file under the documentation size limit; section numbering is unchanged).

## 3.9 FlowFigure nodes (additive, ADR-135)

A `FlowFigure` is a box root in the 2D tree that owns a data-only animated figure. Its children are
`FlowFigureItem` nodes. It is additive: a module without one writes the same bytes as before.

The root carries the ordinary box props (`className`, `style`, `id`, `aria-*`, as a Stage does) and
the figure props `width`, `height`, `hold` and `duration` (numbers). An item owns no scene node,
layout box or paint: `element` names one of the closed item kinds and `props` holds its literals.

| `element` | TSX tag | Props (literals only) |
|---|---|---|
| `Node` | `FlowNode` | `id` (string, required), `x`, `y`, `width`, `height` (numbers, required), `label` (string), `image` / `vector` (strings naming embedded assets painted into the box), `pattern` (string) with `patternSize` (number, the square tile cell in px), `gradient` (`linear`/`radial`) with `stops` (a string of comma-separated `offset:#rrggbb[aa]` entries, offsets in [0, 1], at most 32), `angle` (linear only), `cx`/`cy`/`rx`/`ry` (radial only) |
| `Edge` | `FlowEdge` | `id` (string; names the edge for a Step `via`), `from`, `to` (strings, required), `route` (`straight` \| `orthogonal` \| `curved` \| `smooth`, default `orthogonal`; `curved` is one cubic between the dominant-axis portals, `smooth` is a Catmull-Rom spline through `waypoints` when at least three are given and otherwise falls back as described under `waypoints`), `waypoints` (string of whitespace-separated `x,y` decimal points, at most 64; explicit waypoints win over portal routing; under `straight`/`orthogonal`/`curved` they stay polylines, under `smooth` three or more become a spline while one or two stay a polyline, and zero falls back to the orthogonal portals), `dashOn` / `dashOff` (numbers; both positive for dashed strokes) |
| `Task` | `FlowTask` | `label` (string), `start` (number) |
| `Step` | `FlowStep` | `at` (string, required), `hold`, `travel` (numbers), `via` (string) |
| `Cue` | `FlowCue` | `target`, `text` (strings), `begin`, `end` (numbers), `placement` (`above` \| `below` \| `left` \| `right`) |
| `Emphasis` | `FlowEmphasis` | `target` (string, required), `kind` (`ring` \| `highlight`), `begin`, `end` (numbers) |

Containment is closed:

- `Node`, `Edge`, `Task`, `Cue` and `Emphasis` are written directly inside a `FlowFigure`.
- `Step` is written only inside a `Task`; a `Task` is the only item with children.
- A `FlowFigure` cannot nest inside another, and its root is never a `FlowFigureItem`.
- Text runs, fragments, conditional or repeated children, expression props and spreads are rejected
  by the front end (`TESSERA_FLOWFIGURE_*`). Item props have no run-time evaluation site: the
  figure is data the build compiles.
- A `FlowFigureItem` carries no `style`, events, `text`, `key`, `condition`, `loop`, `fallback` or
  `itemTemplate` (`TESSERA_IR_FLOWFIGURE`).

`element` and the reference props (`id`, `from`, `to`, `at`, `target`, `via`) are strings; codegen
maps them to the numeric ids and timeline targets of the compiled figure. The TSX lowering and the
codegen emission are described in [`docs/design/flow-figure.md`](../design/flow-figure.md).

Codegen assigns numeric `FlowNodeId`s by `Node` declaration order starting at 1 and resolves every
`from`, `to`, `at` and `target` string to that id; an unknown string id is a hard codegen
(`TESSERA_CODEGEN_FLOWFIGURE`) error. Codegen likewise assigns numeric `FlowEdgeId`s by `Edge`
declaration order starting at 1 (independent of the node ids) and resolves a `Step`'s `via` string
through that map; an unknown `via` id is a hard codegen (`TESSERA_CODEGEN_FLOWFIGURE`) error. The
generated base compiles the figure once in `build()` and starts its `TimelinePlayer`. A `Step` with
no `via` is emitted without one, and the builder derives the unique edge between the two nodes.
