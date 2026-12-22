# Layout

The page-region layout (Layout container, Header, Panel, Content area, Footer) from the [Layout catalogue row](../../design/component-catalogue/layout.md). Its regions are named slots ([ADR-131](../../../decisions/ADR-131-named-and-indexed-slots.md)): the caller passes each as JSX, `<Layout header={<Toolbar />} panel={<Nav />}>...</Layout>`.

```text
---
component: Layout
family: Layout
tier: 6
status: draft
implementation: packages/tessera-ui/Layout.tsx, packages/tessera-ui/page-layout.css
verified_by: [library_slots]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `header`, `panel`, `footer` (named slots), `children` (content), `panelEdge`, `panelSize`, region labels | section 3 |
| Behavior | Header on top, footer at the bottom, a side panel and a growing content area | FR1 to FR4 |
| Accessibility | Landmarks: `banner`, `complementary`, `main`, `contentinfo` | AR1 |
| Theming | Seven targets | section 6 |
| Compatibility | Slots are optional; an absent one is not drawn | FR4 |

## 2. Intent and ownership

Layout is the tier 6 composite that arranges an app region: header, optional panel, content and footer.

- **Owns:** the region arrangement, the content area growing, and the landmark roles.
- **Does not own:** what each region contains, panel resizing (compose [Resizable](Resizable.md) inside `panel`), or page routing.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `header`, `panel`, `footer` | `ReactNode` (named slots) | absent | Region content: JSX, `cond && <X />`, a ternary or `null` | A string is a compile error (`TESSERA_IR_SLOT`); wrap it in `Text` |
| `children` | nodes | empty | The content area | n/a |
| `panelEdge` | `start`, `end` | `start` | Side of the panel | Unknown acts as `start` |
| `panelSize` | int px | `240` | Panel width | Clamped by the caller |
| `headerLabel`, `panelLabel`, `contentLabel`, `footerLabel` | text | `""` | Landmark names (AR1) | n/a |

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
| rest | class `tlay-start` or `tlay-end` on `tlay-body` | `container` |

FR4 reads each slot's presence (`{header && ...}`): a region whose prop the caller left out, or set to `null`, `false` or a false condition, has no node at all.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Regions map to landmarks: `banner` (Header), `complementary` (Panel), `main` (Content), `contentinfo` (Footer), each named by the caller. | 1.3.1, 2.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Layout container | target | `tlay` |
| Header | target | `tlay-header` |
| Body | target | `tlay-body` with `tlay-start` or `tlay-end` |
| Panel | target | `tlay-panel` |
| Content area | target | `tlay-content` |
| Footer | target | `tlay-footer` |

- **Attributes:** none.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--surface`, `--on-surface`, `--border`, `--border-width`, `--font-sans`, space tokens.

## 7. Relationships

- **Composes:** Resizable (optional, inside the panel). **Families:** Layout; with Section, Sidebar, AppBar.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR4, AR1 | `library_slots` (three named Slots; each landmark region except `main` is conditional on its presence) | static | a region drawn without content |
| FR1 to FR3 | `library_slots` (every class is styled by `page-layout.css` with theme tokens) | static | unstyled part |
| Runtime FR1 to FR4 | Shown on the gallery Layout page (goldens `layout_light` and `layout_dark`); no runtime check | n/a | n/a |

## 9. Current state

Built on named slots (ADR-131). The slot machinery has its own runtime proof (`codegen_slots_runtime`: a named slot's wrapper appears and disappears with the caller's content). Not yet covered: a headless landmark check.

## 10. Decisions and open questions

- **DEC1:** real element slots, never string props, for the regions.
- **DEC2:** landmark names are props with an empty default; an unnamed landmark is still a landmark.
