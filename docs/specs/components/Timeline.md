# Timeline

Vertical list of events with a marker, time, title and body. Written against the [template](_template.md).

```text
component: Timeline
family: Table and List
tier: 3
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/Timeline.tsx, TimelineItem.tsx, timeline.css)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | see section 3 | FR1 to FR4 |
| Behavior | Presentational; the caller owns all state | FR1 |
| Accessibility | Named `list` of `listitem`s, not focusable | AR1 to AR3 |
| Theming | Theme tokens only, no colour literals | section 6 |
| Compatibility | A closed value is never removed in a minor release | AV1 |

## 2. Intent and ownership

A Timeline lists events in order with a marker, a time, a title and a body (activity feed, history). It is not a Table and not a log viewer.

- **Owns:** the layout of its parts, the marker and line look per state or tone, the accessible name.
- **Does not own:** the data, the current position, time formatting (the caller passes text), or any navigation.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| Timeline `label` | string, required | n/a | Accessible name of the list | n/a |
| Timeline `children` | `TimelineItem`s | n/a | The events | n/a |
| TimelineItem `title` | string, required | n/a | Headline | n/a |
| TimelineItem `time` | string | `""` | Caller-formatted time, omitted when empty | n/a |
| TimelineItem `body` | string | `""` | Detail text, omitted when empty | n/a |
| TimelineItem `tone` | `neutral`, `accent`, `success`, `warning`, `danger` | `neutral` | Marker colour | Neutral-less default dot |
| TimelineItem `last` | boolean | false | Hides the line below the final event | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Timeline MUST render its items in order, top to bottom, with no state. | Caller owns data. |
| FR2 | Empty `time` and `body` MUST NOT render a node. | No blank gaps. |
| FR3 | The line MUST be hidden on a `last` item. | No dangling line. |
| FR4 | The marker colour MUST come from the tone token only. | Theming. |

| State | Carried by | Painted by |
|---|---|---|
| neutral, accent, success, warning, danger | `ttl-marker-<tone>` class | `ttl-marker` |

| Id | Rule |
|---|---|
| AV1 | A theme may change colours, marker size and spacing; it may not remove the state or tone distinction. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The list is `role="list"` named by `label`; items are `listitem`s read in order. | 4.1.2 |
| AR2 | Tone MUST NOT be the only signal; the title or body states the meaning. | 1.4.1 |
| AR3 | Marker and line are `aria-hidden`; nothing is focusable. | 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttl` | target | The list |
| `ttl-item` | target | One event row |
| `ttl-rail`, `ttl-marker`, `ttl-line` | target | Decorative marker column |
| `ttl-content`, `ttl-time`, `ttl-title`, `ttl-body` | target | The text |

- **Attributes:** `role=list`, `role=listitem`, `aria-label` on the list, `aria-hidden` on rail parts.
- **Variables:** none.
- **Theme keys:** `base`, `tone:neutral|accent|success|warning|danger`.
- **Tokens read:** `--accent`, `--on-accent`, `--danger`, `--on-danger`, `--success`, `--warning`, `--border`, `--border-strong`, `--surface`, `--on-surface`, `--on-surface-muted`, `--space-*`, `--radius-lg`, font and control-height tokens.

## 7. Relationships

Composes `TimelineItem` (TimelineItem.tsx) in the Children slot; uses `Text` and `View` only. No hooks. A component cannot forward its children into another component's slot (ir-v1.md section 3.4), so the container and the item are separate files like `Tabs`/`Tab`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 to AR3 | Evidence gap: the headless test and gallery page are registered by the integrator (see `_registration/Timeline.txt`) | all | Wrong role, name or state |

## 9. Current state

Implemented in packages/tessera-ui/Timeline.tsx, TimelineItem.tsx, timeline.css; not yet built or verified.

Gaps: body is a plain string (no rich content); no gallery page or golden yet.

## 10. Decisions and open questions

- **DEC1:** string props with literal defaults (`state`, `tone`, `orientation`) feed class names through a template, like `Badge`; an unknown value paints with no state colour.
- **DEC2:** `last` is an explicit prop because the engine's selector support for `:last-child` is not relied on.
- **Open:** a rich-content slot (`children`) for the item body, once a component may take an optional slot.
