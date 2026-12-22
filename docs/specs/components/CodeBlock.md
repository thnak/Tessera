# CodeBlock

The multi-line code listing, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Header Bar; Header Title; Line Numbers; Code Body; Highlighted Lines; Copy Button). The inline sibling is [Code](Code.md).

```text
component: CodeBlock
family: Content
tier: 4
status: draft
implementation: partial (packages/tessera-ui/CodeBlock.tsx, codeblock.css; no syntax colouring)
verified_by: [library_content]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `lines`, `onCopy`, `title`, `language`, `showLineNumbers`, `highlightFrom`, `highlightTo`, `copyLabel`, `copied`, `failed` | section 3 |
| Behavior | Header bar, one mono row per line, optional gutter and highlighted range, copy button | FR1 to FR5 |
| Accessibility | `region` named by title or label; gutter hidden from readers | AR1 to AR3 |
| Theming | Targets `header`, `title`, `body`, `num`, `line`, `highlight` | section 6 |

## 2. Intent and ownership

Documentation and settings screens show code and config. The block adds what inline `Code` cannot: many lines, a gutter, a highlighted range and a copy action.

- **Owns:** the panel, header, gutter, highlighted rows and the copy button's placement.
- **Does not own:** splitting the source into lines (the subset has no string split; the owner passes `lines`), the clipboard write (the owner runs `useClipboard` and flips `copied`/`failed`, as `CopyButton`), and syntax colouring (no highlighter in v1).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Name when there is no title | Compile error when missing |
| `lines` | string list | required | One entry per line; "" is a blank line | none |
| `onCopy` | () => void | required | Called when Copy is pressed | none |
| `title`, `language` | text | "" | Header texts | Empty hides the text |
| `showLineNumbers` | bool | true | Gutter on/off | none |
| `highlightFrom`, `highlightTo` | int, int | 0, 0 | Inclusive 1-based range; `highlightFrom` 0 means none | A reversed range highlights nothing |
| `copyLabel`, `copied`, `failed` | text, bool, bool | "Copy code", false, false | `CopyButton` contract | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Each entry of `lines` MUST be one row, in order, in the mono face, never wrapped. | Code alignment. |
| FR2 | The gutter MUST number rows from 1 and MUST be hidden with `showLineNumbers=false`. | Optional gutter. |
| FR3 | A row inside the highlighted range MUST carry `tcbk-hl` (background and inline-start bar). | Highlight without colour alone. |
| FR4 | The Copy button MUST call `onCopy` and MUST NOT write the clipboard itself. | `useClipboard` writes on attach (see CopyButton). |
| FR5 | A blank line MUST keep its row height. | Layout stays true to the source. |
| AV1 | A theme may add syntax colours later without changing the part names. | Forward compatibility. |
| PR1 | Rows are a keyed list; a long file SHOULD move to a virtualized list (see section 9). | `.map` is not virtualized. |

| State | Carried by | Painted by |
|---|---|---|
| plain / highlighted | `tcbk-plain` / `tcbk-hl` | row surface |
| numbers on / off | `tcbk-nums` / `tcbk-nonums` | gutter display |

ORD1: with a reversed or zero range no row is highlighted.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The panel MUST be a `region` named by the title or label; the body a `group` with the same name. | 1.3.1 |
| AR2 | Gutter numbers MUST be `aria-hidden`. | 1.3.1 |
| AR3 | A highlight MUST be conveyed by more than colour (the inline-start bar). | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Header Bar | target | `tcbk-header` |
| Header Title | target | `tcbk-title` (and `tcbk-language`) |
| Line Numbers | target | `tcbk-num` |
| Code Body | target | `tcbk-body`, rows `tcbk-row`, text `tcbk-line` |
| Highlighted Lines | target | `tcbk-hl` |
| Copy Button | delegatesTo | `CopyButton` |

- **Attributes:** `role="region"`, `role="group"`.
- **Variables:** none yet (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** `--surface-sunken`, `--border`, `--accent`, `--accent-subtle`, `--on-surface(-muted)`, `--font-mono`, space and radius tokens.

## 7. Relationships

Composes `CopyButton` (which composes `Icon`), `View`, `Text`. The caller pairs it with `useClipboard` ([spec](../use-clipboard-v1.md)). Family: Content.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR5, AR1 | `library_content` (lowers with CopyButton; the `lines` list prop) | plain, highlighted | Lowering error |
| AR2, AR3, AV1, PR1 | Evidence gap: no headless or golden test | all | Gutter read aloud |

## 9. Current state

Implemented without syntax colouring. Shown on the gallery Content page (goldens `content_light` and `content_dark`). Gaps: no highlighter (post-V1), no virtualization for very long files, no horizontal scroll golden.

## 10. Decisions and open questions

- **DEC1:** `lines` is a list because the subset has no string split.
- **DEC2:** Highlight is a single range (the subset has no per-line membership test on a list prop).
- **Open:** a Code-spec section for the block variant; [Code](Code.md) still says the block is out of v1.
