# Tree

The tier-3 hierarchical list component of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 3,
written against the [template](_template.md).

```text
component: Tree
family: Table and List
tier: 3
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/Tree.tsx, TreeItem.tsx, TreeLeaf.tsx, tree.css)
verified_by: [library_behaviour_content]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `Tree`: `label`; `TreeItem`: `label`, `defaultExpanded`, `selected`, `disabled`, `onSelect`; `TreeLeaf`: `label`, `selected`, `disabled`, `onSelect` | section 3 |
| Behavior | Each branch owns its expansion; nesting is written statically, three levels tested | FR1 to FR6 |
| Accessibility | `list`/`listitem` with `button` rows and `aria-expanded` (no `tree` role in the engine) | AR1 to AR4 |
| Keyboard | One Tab stop; Up/Down/Home/End rove; Enter/Space activate | AR3 |
| Compatibility | Role may become `tree`/`treeitem` when the engine adds them (a SemVer-minor change by DEC1) | AV1 |

## 2. Intent and ownership

A Tree shows a file or settings hierarchy that is known at build time. Not a virtualized or lazy-loaded tree.

- **Owns:** expand and collapse per branch, row roles and names, roving focus group, indentation.
- **Does not own:** selection (caller sets `selected` and reads `onSelect`), data loading, drag and drop.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `Tree.label` | text | required | Accessible name of the tree | Compile error when missing |
| `TreeItem.label`, `TreeLeaf.label` | text | required | Row text and accessible name | Compile error when missing |
| `TreeItem.defaultExpanded` | boolean | false | Initial expansion | n/a |
| `selected` | boolean | false | Highlight, `aria-selected` | n/a |
| `disabled` | boolean | false | Row is inert and skipped by roving | n/a |
| `onSelect` | `() => void` | none | Called on every activation | n/a |

Children: `Tree` and `TreeItem` take `TreeItem`/`TreeLeaf` nodes. `TreeLeaf` takes none.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Activating a branch row MUST flip its expansion, then call `onSelect`. | One gesture, two effects. |
| FR2 | A collapsed branch's children MUST be `display: none` (no layout, events, focus, a11y). | Same as Details. |
| FR3 | A disabled row MUST NOT toggle or call `onSelect`, and its click MUST NOT reach an ancestor. | Inert. |
| FR4 | A leaf MUST carry no `aria-expanded`. | It has nothing to open. |
| FR5 | Nesting MUST indent each level by `--space-4`. | Depth is visible. |
| FR6 | The tree MUST be a single Tab stop. | Roving focus. |

| State | Carried by | Painted by |
|---|---|---|
| expanded | `aria-expanded="true"`, `ttree-open` | twisty "-", group shown |
| selected | `aria-selected`, `ttree-row-on` | raised surface, accent edge |
| disabled | `aria-disabled`, `ttree-disabled` | `--opacity-disabled` |

ORD1: disabled beats selected visually (`--opacity-disabled` applies). PR1: one node set per item, nothing per frame.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The container is a `list` named by `label`; each node a `listitem`; nested groups a `list`. | 1.3.1 |
| AR2 | Each row is a focusable `button` named by its label with `aria-expanded` on branches. | 4.1.2 |
| AR3 | `focusGroup="vertical"`: Up/Down move and wrap, Home/End jump, Enter/Space click. | 2.1.1 |
| AR4 | Focus ring on the row via `:focus-visible`; row height at least `--control-height-compact`. | 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttree` | target | Container |
| `ttree-node` | inherits | Item wrapper |
| `ttree-row` (+ `-on`) | target | Focusable row |
| `ttree-twisty`, `ttree-label` | target | Glyph box and text |
| `ttree-group` | target | Indented children |

- **Tokens read:** `--surface`, `--surface-sunken`, `--surface-raised`, `--surface-pressed`, `--accent`, `--focus-ring`, `--on-surface`, `--on-surface-muted`, `--space-1`, `--space-2`, `--space-4`, `--control-height-compact`, font tokens.

## 7. Relationships

Composes View and Text. Hook: `useState` in `TreeItem`. Same pattern as Details and Tabs.

## 8. Verification map

`library_behaviour_content` (`tests/unit/library_behaviour/content_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

## 9. Current state

Implemented. A branch reports collapsed or expanded to AT-SPI and UIA. Gaps: no `tree`/`treeitem` roles and no `aria-level`/`aria-posinset` in the engine, no Left/Right expand/collapse keys, no controlled expansion, no multi-select.

## 10. Decisions and open questions

- DEC1: `list`/`listitem` plus `button` rows now; switch roles when the engine's role list gains `tree`/`treeitem`.
- DEC2: separate `TreeLeaf` because a component cannot render its slot conditionally per variant and a leaf must not report `aria-expanded`.
- Open: add Left/Right via a focus-group extension?
