# InfiniteScroll

A component spec in the [template](_template.md) format (ADR-064 item 4). An InfiniteScroll is a bounded vertical scroll that asks for the next page as the end of its content comes near. It is a stage-3 component of [component-library.md](../../design/component-library.md) section 8.

```text
component: InfiniteScroll
family: Table and List
tier: 5
status: current
implementation: complete, packages/tessera-ui/InfiniteScroll.tsx
verified_by: [library_behaviour_feedback, tests/golden/gallery/feedback_light.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `hasMore`, `loading`, `onLoadMore`, `threshold`, three labels, children | section 3 |
| Behavior | Asks once per content height when the end is near; a button asks again | FR1 to FR4 |
| Accessibility | Named `group`, `aria-busy`, a keyboard path to load | AR1 to AR3 |
| Themeability | `--tfeed-height` and the parts of section 6 | section 6 |
| Compatibility | A prop or part name is never removed in a minor release | section 10 |

## 2. Intent and ownership

A feed that pages in more content needs one owner for "is the end near", so callers do not each wire scroll geometry.

- **Owns:** the scroll, the end detection, the footer (spinner, button or end text).
- **Does not own:** the items, `hasMore`, `loading`, the data request or its errors: the caller does.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name of the group | n/a |
| `hasMore` | boolean | required | Whether another page exists | n/a |
| `loading` | boolean | false | A page is in flight | n/a |
| `onLoadMore` | `() => void` | required | Ask for the next page | n/a |
| `threshold` | number (px) | `200` | How near the end counts | n/a |
| `loadingLabel`, `loadMoreLabel` | text | `Loading`, `Load more` | Spinner and button names | n/a |
| `endLabel` | text | `""` | Shown when `hasMore` is false | Empty shows nothing |
| children | elements | required | The loaded items | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | It MUST call `onLoadMore` when at most `threshold` px of content remain below the viewport, `hasMore` is true and `loading` is false. | Loads before the reader reaches the end |
| FR2 | It MUST NOT call again by itself until the content height changes. | A failed load must not retry in a loop |
| FR3 | It MUST ask without a scroll when the first page does not fill the view. | Otherwise a short page never pages |
| FR4 | It MUST NOT ask when `hasMore` is false. | The list has ended |

| State | Carried by | Painted by |
|---|---|---|
| loading | `aria-busy` on the group | the `Spinner` in the footer |
| more available | a `button` | `.tfeed-more` with hover, active and focus-visible |
| ended | text | `.tfeed-end` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root is a `group` named by `label`, `aria-busy` while loading. | WCAG 4.1.2 |
| AR2 | Loading MUST be possible from the keyboard through the "Load more" button. | WCAG 2.1.1 |
| AR3 | The spinner is a `progressbar` named by `loadingLabel`. | WCAG 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tfeed` | target | The bordered box |
| `items` | target | Wraps the children |
| `tfeed-footer` | none (intentional) | Layout only |
| `tfeed-more` | target | The button |
| `tfeed-end` | target | The end text |

- **Variables:** `--tfeed-height` (320px).
- **Tokens read:** surface, border, radius, spacing, type and focus-ring roles.

## 7. Relationships

Composes `Spinner`; uses the `Scroll` intrinsic, `onScroll` and `onSizeChange` ([size-change-events-v1](../size-change-events-v1.md)).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4 | `library_behaviour_feedback` | filled, unfilled, failed, ended | a missing or repeated `load;` |
| AR1 to AR3 | `library_behaviour_feedback` | busy, idle, Enter on the button | role, name or call missing |

## 9. Current state

Implemented. Items are not virtualized: a very long feed should render a virtual list as the child. A gallery golden does not attach layout observers, so it shows the button rather than an automatic load.

## 10. Decisions and open questions

- DEC1: one request per content height, with a button for retry, instead of an error prop.
- DEC2: vertical only.
