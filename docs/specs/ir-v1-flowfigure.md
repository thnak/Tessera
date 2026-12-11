# Tessera IR v1: FlowFigure nodes

Status: normative, part of [`ir-v1.md`](ir-v1.md) (split out to keep that file under the documentation size limit; section numbering is unchanged).

## 3.9 FlowFigure nodes (additive, ADR-134)

A `FlowFigure` is a box root in the 2D tree that owns a data-only animated figure. Its children are
`FlowFigureItem` nodes. It is additive: a module without one writes the same bytes as before.

The root carries the ordinary box props (`className`, `style`, `id`, `aria-*`, as a Stage does) and
the figure props `width`, `height`, `hold` and `duration` (numbers). An item owns no scene node,
layout box or paint: `element` names one of the closed item kinds and `props` holds its literals.

| `element` | TSX tag | Props (literals only) |
|---|---|---|
| `Node` | `FlowNode` | `id` (string, required), `x`, `y`, `width`, `height` (numbers, required), `label` (string) |
| `Edge` | `FlowEdge` | `from`, `to` (strings, required), `route` (`straight` \| `orthogonal`, default `orthogonal`) |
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
