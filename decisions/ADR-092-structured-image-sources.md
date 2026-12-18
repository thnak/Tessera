# ADR-092: Structured image sources for `<picture>`

- Status: Implemented
- Date: 2026-12-05
- Area: media
- Issues: #1299
- Evidence: [node_image_sources.cpp](../src/compiler/lowering/src/node_image_sources.cpp), [validate_image_sources.cpp](../src/compiler/ir/src/validate_image_sources.cpp) and [image_source_tests.cpp](../tests/unit/image_source_tests.cpp) implement structured `<picture>` sources.
- Related: [ADR-051](ADR-051-ir-record-types-and-record-values.md) (IR record values),
  [ADR-059](ADR-059-html-tags-supported-not-rejected.md) (HTML tag support),
  [`ir-v1.md`](../docs/specs/ir-v1.md) sections 3 and 4.3,
  [`html-aliases.md`](../docs/specs/jsx-intrinsics-v1/html-aliases.md) section 5.1, issue #1299.

## Context

`<picture>` selects the **first** `<source>` whose `media` matches and then chooses a file within it;
the `<img>` is the last fallback. The runtime now models this exactly: `ImageSourceCandidate` carries
a `group` index and `ResponseSources` a per-group `sizes`, and `select_image_source` takes the
density winner of the first group that matches (the priority-group work, #1347). What is missing is a
way for the **compiler** to build that grouped list from `<source media type srcSet sizes>`.

Two shapes of `<picture>` already lower without any new IR:

- a single media-less `<source srcSet sizes>` over an `<img src>` folds onto the `<img>`'s
  `srcSet`/`sizes` (#1350);
- that folded `srcSet` is one priority group.

The remaining shapes — a source with a `media` condition, a `type`, or several sources (one group
each) — cannot be expressed by the flat `srcSet` string. The issue proposes
`Image sources={[{ media, type, candidates: [{ src, x, w }] }]}`, an array of record values, and the
IR now accepts a record-value array in that one node prop (#1352). Two ways to give that prop a
**type and a codegen target** remain, and they differ in what they do to the IR and the generated
app.

## Decision

**`Image.sources` is the single existing exception; the prop is not a general record prop.** The
record shape is fixed and built into the front end and codegen rather than injected into the
module's `types` table:

- The prop carries a JSON **array of group objects**, each `{ media?: string, type?: string, sizes?:
  string, candidates: [{ src: string, x?: number, w?: number }] }`. It is a stable IR shape checked by
  the validator directly (the `Image.sources` allowance #1352 opened), **not** a declared record
  type and **not** a built-in inserted into `types`.
- Lowering produces it from the `<picture>` rewrite; codegen translates it into
  `paint::ResponseSources` (candidate `group` = the array index, `group_sizes[g]` = the group's
  `sizes`), exactly as a `srcSet` already lower to a `ResponseSources`.
- `type` is carried in the IR for a later build-time capability filter; it does not reach the
  runtime today (a source with a `type` the target cannot decode is dropped at build once a target
  concept exists, decision 2 of #1299).

The reason this is not a declared record: [ADR-051](ADR-051-ir-record-types-and-record-values.md)
says a payload record is framework data and **has no aggregate form**, and every declared record is
a project type in `types` that codegen emits as a `struct` and the unused-type rule warns about. A
`types` entry the front end synthesizes would pollute the IR JSON of every `<picture>` module, warn
`TESSERA_IR_UNUSED_TYPE` unless specially exempted, and emit a struct the app never uses — into the
wasm, against the download budget. A dedicated keyed IR field avoids all three.

## Consequences

- The IR gains one optional node field (`sources`), additive and `irVersion` stays `1`; a module
  without `<picture>` writes the bytes it wrote before.
- The validator checks the shape in one place (element keys, required `candidates`, a candidate's
  `src` and at most one of `x`/`w`, the group cap `kMaxImageSourceGroups` and the candidate cap
  `kMaxImageSources`), mirroring what `parse_srcset` already enforces for the flat form.
- Codegen has one emitter for image sources — the `ResponseSources` writer that already exists —
  extended to walk groups instead of one list. No new struct, no `types` entry, no dead code.
- `image_source.hpp` is unchanged: the runtime already had the model (#1347).
- The `<picture>` rewrite becomes the only producer; a hand-written `Image sources` (not written by
  the rewrite) is still accepted by the validator and codegen, which keeps the IR honest and lets a
  test build one directly.

## Alternatives considered

- **Inject built-in `ImageSource`/`ImageSourceGroup` records into `module.types`.** Rejected: it
  contradicts ADR-051's payload-record rule, adds entries to every `<picture>` module's IR JSON,
  trips the unused-type warning unless exempted, and emits unused structs into the wasm.
- **Keep only the flat `srcSet` and drop `media`/several sources.** Rejected: a `<picture>` whose
  whole point is a breakpoint-selected source would keep silently painting the `<img>` fallback.
- **Encode groups inside the `srcSet` string.** Rejected: `srcSet` is HTML's grammar; overloading it
  with group delimiters makes the string unparseable by any standard tool and hides the structure
  from the validator.
