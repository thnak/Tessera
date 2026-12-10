# Layout

**Blocked: named slots.** The page-region layout (Layout container, Header, Panel, Content area, Footer) from the [Layout catalogue row](../../design/component-catalogue/layout.md). A V1 component has one Children slot, so four caller-supplied regions cannot be expressed. This spec fixes the contract so the build is mechanical once the capability lands.

```text
---
component: Layout
family: Layout
tier: 6
status: draft
implementation: none (blocked on named slots / element-typed props, [component-model-v1.md](../component-model-v1.md) section 1 "Reserved: named slots"; no issue number found)
verified_by: [none]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `header`, `panel`, `footer` (element slots), `children` (content), `panelEdge`, `panelSize` | section 3 |
| Behavior | Header on top, footer at the bottom, a side panel and a growing content area | FR1 to FR4 |
| Accessibility | Landmarks: `banner`, `complementary`, `main`, `contentinfo` | AR1 |
| Theming | Five targets | section 6 |
| Compatibility | Slots are optional; an absent one is not drawn | FR4 |

## 2. Intent and ownership

Layout is the tier 6 composite that arranges an app region: header, optional panel, content and footer. It needs more than one caller-filled slot, which the IR reserves but does not enable (`TESSERA_IR_SLOT` for a named Slot).

- **Owns:** the region arrangement, the content area growing, and the landmark roles.
- **Does not own:** what each region contains, panel resizing (compose [Resizable](Resizable.md)), or page routing.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `header`, `panel`, `footer` | element slots (blocked) | absent | Region content | n/a |
| `children` | nodes | empty | The content area | n/a |
| `panelEdge` | `start`, `end` | `start` | Side of the panel | Unknown acts as `start` |
| `panelSize` | int px | `240` | Panel width | Clamped by the caller |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The content area MUST grow (`flex-grow: 1`) and scroll independently of header and footer. | Header and footer stay in view. |
| FR2 | The panel MUST keep its width and sit on `panelEdge`. | Predictable app chrome. |
| FR3 | Header and footer MUST size to their content. | They are chrome, not content. |
| FR4 | An absent slot MUST NOT draw its part. | No empty bands. |
| AV1 | A theme may add surfaces and dividers; the region order is fixed. | Structure is the contract. |

| State | Carried by | Painted by |
|---|---|---|
| rest | class `tlay-<panelEdge>` | `container` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Regions map to landmarks: `banner` (Header), `complementary` (Panel), `main` (Content), `contentinfo` (Footer), each named by the caller. | 1.3.1, 2.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Layout container | target | `tlay` |
| Header | target | `tlay-header` |
| Panel | target | `tlay-panel` |
| Content area | target | `tlay-content` |
| Footer | target | `tlay-footer` |

- **Attributes:** none.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--surface`, `--border`, `--border-width`, space tokens.

## 7. Relationships

- **Composes:** Resizable (optional panel). **Families:** Layout; with Section, Sidebar, AppBar.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 | Evidence gap: not implemented (blocked) | n/a | n/a |

## 9. Current state

Not built. **Missing capability:** named slots (an `element`-typed prop lowering to a named IR `Slot`). Interim: callers compose `Stack`, `Section` and `Sidebar` by hand.

## 10. Decisions and open questions

- **DEC1:** do not fake regions with string props; the contract needs real element slots.
- **Open:** the issue that enables named slots (none found).
