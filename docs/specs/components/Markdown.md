# Markdown

A document renderer for CommonMark text, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Document; Heading; Paragraph; List; Code block; Blockquote; Table; Divider; Image).

```text
component: Markdown
family: Content
tier: 6
status: draft
implementation: none (blocked, see section 9)
verified_by: [none]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `source`, `label`, `onLink` | section 3 |
| Behavior | Parses Markdown and renders headings, paragraphs, lists, code blocks, blockquotes, tables, dividers and images | FR1 to FR4 |
| Accessibility | Real headings, lists and table semantics; images need alt text | AR1, AR2 |
| Theming | Targets each block part | section 6 |

## 2. Intent and ownership

Release notes, help and chat output arrive as Markdown. The renderer maps each block to the matching library component so styling follows the theme.

- **Owns:** parsing and mapping blocks to components, link activation.
- **Does not own:** sanitizing untrusted source beyond the block set (no raw HTML), fetching images (the platform `Image`, which takes `https://` sources since #1300), and syntax colouring.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `source` | text | required | Markdown text | Unsupported syntax renders as plain paragraphs |
| `label` | text | "Document" | Region name | none |
| `onLink` | (url: string) => void | none | Called on a link press | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Headings 1 to 6 MUST render with `role="heading"` and matching `aria-level`. | Structure. |
| FR2 | Lists MUST render as `list` with `listitem` children; ordered lists keep their numbers. | Structure. |
| FR3 | Fenced code MUST render through `CodeBlock`, blockquotes through `Blockquote`, rules through `Divider`. | One look per block. |
| FR4 | Raw HTML MUST NOT be interpreted. | No script surface. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tmd` | block parts |

No precedence rules.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Block structure MUST appear in the accessibility tree as headings, lists, tables and blockquotes. | 1.3.1 |
| AR2 | An image without alt text MUST be treated as decorative, not given a filename. | 1.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Document | target | root `tmd` |
| Heading | delegatesTo | `Heading` |
| Paragraph | delegatesTo | `Text` |
| List | target | `tmd-list` |
| Code block | delegatesTo | `CodeBlock` |
| Blockquote | delegatesTo | `Blockquote` |
| Table | delegatesTo | `Table` |
| Divider | delegatesTo | `Divider` |
| Image | delegatesTo | `Image` (asset or `https://` `src`, also a runtime value, #1300) |

- **Attributes:** to be set with the implementation.
- **Variables:** none yet (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** those of the delegated components.

## 7. Relationships

Would compose `Heading`, `Text`, `CodeBlock`, `Blockquote`, `Table`, `Divider`, `Image`, `Link`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1, AR2 | Evidence gap: not implemented | n/a | n/a |

## 9. Current state

**Blocked.** Missing capabilities: (1) a runtime Markdown parser producing a node tree, with (2) a dynamic, heterogeneous child list: the subset allows `.map` over a list of one JSX element shape only (`jsx-subset-v1-jsx.md` 10.5), so mixed blocks (heading, list, code) from data cannot be expressed. (Runtime-sourced and network `Image` sources landed with #1300.) A compile-time Markdown-to-TSX lowering of a literal `source` (an owner-written constant) is possible later but is a compiler feature (new lowering pass), not a component. The rich-text/post-V1 `RichTextView` shares the same need.

## 10. Decisions and open questions

- **DEC1:** Not implemented until the heterogeneous-list or compile-time Markdown lowering decision is made (owner).
- **Open:** compile-time lowering of literal Markdown versus a native C++ widget fed by a parser.
