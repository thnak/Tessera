# Markdown

A document renderer for CommonMark text, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Document; Heading; Paragraph; List; Code block; Blockquote; Table; Divider; Image).

```text
component: Markdown
family: Content
tier: 6
status: draft
implementation: complete (intrinsic Markdown, src/ui/markdown/, packages/tessera-ui/markdown.css)
verified_by: [markdown_parser, markdown_binding, lowering_markdown, codegen_markdown_runtime, library_controls_style]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `source`, `label`, `onLink` | section 3 |
| Behavior | Parses Markdown once per distinct source and renders headings, paragraphs, lists, code blocks, blockquotes, tables, dividers, links and images | FR1 to FR8 |
| Accessibility | Real headings, lists and table semantics; images need alt text | AR1, AR2 |
| Theming | Targets each block part; delegates looks to the library classes | section 6 |

## 2. Intent and ownership

Release notes, help and chat output arrive as Markdown at run time. The renderer parses the text
into a bounded document tree and maps each block to the matching library look, so styling follows
the theme.

- **Owns:** parsing and mapping blocks to scene nodes, link activation, bounded diagnostics, the
  memoized parsed document and rendered children.
- **Does not own:** sanitizing untrusted source beyond the supported block set (raw HTML is never
  interpreted), fetching or decoding images (the platform `Image` and remote-image binding take
  `https://` sources and asset paths, #1300), and syntax colouring.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `source` | text | required | Markdown text | Missing is `TESSERA_JSX_PROP_REQUIRED`; unsupported syntax renders as plain text |
| `label` | text | "Document" | Region name (`aria-label`) | Explicit `aria-label` wins when both are written |
| `onLink` | `(url: string) => void` | none | Called on a link press with the destination | A parameter other than one optional `string` is a codegen error |

The intrinsic is a leaf and accepts no children (`TESSERA_IR_UNSUPPORTED`). `className` is prefixed
with `tmd`; an authored `className="extra"` emits `tmd extra`.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Headings (ATX 1 to 6 and setext) MUST render with `role="heading"` and matching `aria-level`, with `thd thd-N` classes. | Structure. |
| FR2 | Lists MUST render as `list` with `listitem` children; ordered lists keep their start number and markers; a nested list is a child block of its item. | Structure. |
| FR3 | Fenced code MUST render the CodeBlock look (`tcbk`, header, language, rows, lines) and inline code the shared `tcode` span; blockquotes render the Blockquote look (`tbq`), thematic breaks the Divider look (`tdiv`). | One look per block; the inline code span path is shared with `Code`. |
| FR4 | Raw HTML MUST NOT be interpreted; angle-bracket text stays literal text. | No script surface. |
| FR5 | Paragraphs, headings and table cells MUST render emphasis (`tmd-em`), strong (`tmd-strong`), inline code, links (`tmd-link`, role `link`, `aria-href`, focusable Tab stop) and images (`Image` element, role presentation when alt is empty, otherwise `aria-label` alt). | Inline fidelity and accessibility. |
| FR6 | Pipe tables with a delimiter row MUST render `table`, `row`, `columnheader` and `cell` roles with start/center/end alignment classes; a malformed table stays a paragraph with a diagnostic. | Table structure. |
| FR7 | Links, images, escapes, soft breaks (space) and hard breaks (two trailing spaces or backslash-newline) MUST follow the documented CommonMark subset. | Predictable rendering. |
| FR8 | An unchanged `source` MUST NOT reparse or rebuild nodes; a changed source replaces the children atomically. Image URLs apply through the runtime `Image` source path and report load outcomes through `ImageLoadTracker`. | No per-frame allocation; images behave like other images. |

### 4.1 Parsed subset and fallback

Supported blocks: ATX and setext headings, paragraphs, fenced code (backtick or tilde, up to three
leading spaces, first info word as language), blockquotes (`>`), unordered (`-`, `+`, `*`) and
ordered (`1.`, `1)`) lists with nested blocks, thematic breaks (`***`, `---`, `___`), and pipe
tables. Supported inlines: backslash escapes of ASCII punctuation, soft and hard line breaks, code
spans with matching backtick runs, emphasis and strong with CommonMark delimiter-run flanking and
rule-of-three pairing, links `[label](dest "title")` with angle-bracket or balanced destinations,
images `![alt](dest "title")`, and literal text for everything else. Closing ATX hashes are
stripped. Unsupported or malformed constructs degrade to text where safe; the parser never throws.

### 4.2 Limits and diagnostics

| Limit | Constant | Value | Diagnostic code |
|---|---|---|---|
| Source bytes | `kMaxMarkdownSourceBytes` | 65536 | `input_too_large` (truncated at a UTF-8 boundary) |
| Blocks | `kMaxMarkdownBlocks` | 512 | `block_limit` |
| Block nesting | `kMaxMarkdownBlockNesting` | 8 | `nesting_limit` |
| Inline nodes | `kMaxMarkdownInlines` | 1024 | `inline_limit` |
| Inline nesting | `kMaxMarkdownInlineNesting` | 8 | `inline_nesting_limit` |
| Link/image URL bytes | `kMaxMarkdownLinkUrlBytes` | 2048 | `malformed_link` / `malformed_image` |
| Table columns | `kMaxMarkdownTableColumns` | 16 | `table_limit` |
| Table rows (including header) | `kMaxMarkdownTableRows` | 128 | `table_limit` |

Other diagnosis codes: `unclosed_fence` (the fenced body still renders), `malformed_link`,
`malformed_image`, `malformed_table`. Each diagnostic carries a 1-based line and column and a
deterministic message. `ParseResult::truncated` is true when a cap stopped work.

### 4.3 Cache and lifetime

`MarkdownBinding` owns the parsed `Document`, diagnostics, link targets, image load trackers, and the
rendered child nodes under its host. The source cache stores only a bounded source prefix
(`kMaxMarkdownSourceBytes`), original byte length, and a 64-bit FNV-1a content hash; a new source
with the same hash, length and prefix is a hit (no parse, allocation or node churn). On a changed
source the old children are detached before the new document renders; old nodes, trackers, link
targets, and old document strings are destroyed in reverse lifetime order after the new build, so
every child-borrowed `aria-*`, link URL and image URL stays valid while its node lives. Node ids for
Markdown built children come from the binding's own range (`1 << 60`, below overlay/capsule ranges).
Generated components own one `std::optional<MarkdownBinding>` member per Markdown node; a dynamic
`source` is hash/dirty-gated in `apply_state()` and re-applies only when the string changes.

| State | Carried by | Painted by |
|---|---|---|
| rest | `tmd` | block parts |

No precedence rules. Inline link spans set `role="link"`, `aria-href`, `focusable`, and `tab_index`
0; click dispatch invokes the `onLink` handler with the URL.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Block structure MUST appear in the accessibility tree as headings (`aria-level`), lists/listitems, tables with row/columnheader/cell, and blockquotes (`group` named "Quotation"). The host is a `region` named by `label`. | 1.3.1 |
| AR2 | An image without alt text MUST be treated as decorative (`role="presentation"`), not given a filename; a non-empty alt is its `aria-label`. | 1.1.1 |
| AR3 | List markers, code-block non-copy chrome and thematic breaks MUST be hidden from readers (`aria-hidden`/presentation). | 1.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Document | target | root `tmd`; host is `region`. |
| Heading | target | `thd thd-1`..`thd-6`; `thd-4/5/6` size restyled in `markdown.css`, 1-3 from `layout.css`. |
| Paragraph | target | `Text` node with `tmd-p` (wrapping paint); a mixed paragraph wrapping text and images is a `View.tmd-p.tmd-flow`. |
| List | target | `tmd-list tmd-list-ordered/unordered`; item `tmd-list-item`; marker `tmd-marker` (bullet U+2022 or `N.`); body `tmd-list-body`. |
| Code block | delegatesTo | CodeBlock look: `tcbk`, `tcbk-header`, `tcbk-language`, `tcbk-body tcbk-nonums`, `tcbk-row tcbk-plain`, `tcbk-line`; no Copy button (Markdown has no `onCopy`). |
| Blockquote | delegatesTo | Blockquote look: `tbq`, hidden `tbq-rule`, `tbq-body`, `tbq-quote`. |
| Table | delegatesTo | Table look: `ttbl`, `ttbl-row ttbl-row-head/body ...`, `ttbl-cell ttbl-hcell`, alignment `ttbl-cell-start/center/end`. |
| Divider | delegatesTo | `tdiv tdiv-horizontal`, hidden. |
| Image | delegatesTo | `Image` element, `tmd-image` class, runtime `apply_image_src`; alt empty -> presentation, else `aria-label`. |

- **Attributes:** `role`, `aria-label`, `aria-level`, `aria-href`, `aria-hidden` as above.
- **Variables:** none (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** `markdown.css` reads `--space-*`, `--font-size-*`, `--line-height-*`, `--font-sans`, `--on-surface(-muted)`, `--accent`; delegated styles read their own tokens.

## 7. Relationships

The library looks come from `Heading`/layout, `Text`, `CodeBlock`, `Code`, `Blockquote`, `Table`,
`Divider`, `Image` and `Link` classes; the runtime builds scene nodes directly from the parsed AST
rather than composing TSX components, so static Markdown parses once and has no per-frame work.
Family: Content.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR7, AR1 to AR3 | `markdown_parser`, `markdown_binding` | headings, paragraphs, emphasis/strong/code, links/images, lists, fences, quotes, rules, tables, escapes/breaks | Wrong AST/role/text/class/diagnostic |
| Limits and diagnostics | `markdown_parser` (caps, malformed links/images/tables, unclosed fence, raw HTML) | over-size, block/inline/nesting/table caps | Missing diagnostic, truncation or growth |
| FR8 cache/lifetime | `markdown_binding` | unchanged source hit, changed source replace, image load/error outcome, oversized hit | Reparse/rebuild on cache hit or stale node |
| Props, `onLink`, `label`, class prefix | `lowering_markdown` | literal/dynamic source, default/explicit label, dynamic class, setter/arrow handlers | Wrong IR/classes/diagnostic |
| Generated code and runtime | `codegen_markdown_runtime` (build-time TSX -> generated base) | dynamic source update, static document, `onLink`, image src | Link doesn't call handler or update doesn't rerender |
| Theming | `library_controls_style` (`markdown.css` selectors/tokens) | Instrument themes | Diagnostic, color literal or missing selector |

## 9. Current state

Implemented (issue #1615) as the runtime intrinsic `Markdown` and `MarkdownBinding`:

- `include/tessera/ui/markdown/{document,parser,markdown_binding}.hpp`,
  `src/ui/markdown/{parser,parser_inline,parser_blocks,markdown_binding,render_inlines,render_blocks}.cpp`,
  `packages/tessera-ui/markdown.css`.
- IR kind `Markdown`, schema row (props `source`, `label`; event `onLink` string payload), lowering
  `src/compiler/lowering/src/node_markdown.cpp`, codegen `src/compiler/codegen/src/nodes/emit_markdown.cpp`.

Mixed-type children: the parser and binding produce heterogeneous block children (heading,
paragraph, list, code block, image, table, etc.) at runtime; the TSX `.map` template remains one
element shape per template, so Markdown does not depend on a heterogeneous `.map`. A `Markdown`
inside a `.map` list template is rejected as deferred (`TESSERA_CODEGEN_UNSUPPORTED`) because one
binding member cannot back per-item renderings; conditional children inside a template and runtime
mixed children work as before.

The gallery page `--page markdown` renders one document with every block kind (`gallery_catalogue_runtime`,
`gallery_golden_markdown_light`/`_dark`). Strikethrough (`~~text~~`) is not parsed and shows literally.

Remaining gaps: no compile-time literal lowering
(the runtime binding covers static literals too); fenced blocks have no Copy button/syntax
highlighting; tables are a GFM extension beyond strict CommonMark; raw HTML is literal text by
design; a Markdown inside a list template awaits a per-item binding.

## 10. Decisions and open questions

- **DEC1:** Implemented as a native intrinsic plus `MarkdownBinding`, not a TSX template component:
  this provides the runtime heterogeneous children, bounded parsing and once-per-distinct-source
  memoization without changing the JSX subset's `.map` template shape.
- **DEC2:** The `onLink` payload is the bare `string` payload, lowered through a dedicated codegen
  link callback thunk rather than a scene `EventType`; `callback<string>` component props remain
  outside V1.
- **DEC3:** Raw HTML stays plain text; no sanitizer surface is exposed.
- **Open:** compile-time lowering of literal Markdown to static TSX/IR (could remove the runtime
  parse for owner-written constants); syntax colouring.
