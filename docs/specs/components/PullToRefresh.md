# PullToRefresh

A component spec in the [template](_template.md) format (ADR-064 item 4). A PullToRefresh is a vertical scroll that refreshes when a finger pulls it down from the top. It is a stage-3 component of [component-library.md](../../design/component-library.md) section 8.

```text
component: PullToRefresh
family: Table and List
tier: 5
status: current
implementation: complete, packages/tessera-ui/PullToRefresh.tsx
verified_by: [library_behaviour_feedback, tests/golden/gallery/feedback_light.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `onRefresh`, `refreshing`, `threshold`, four labels, children | section 3 |
| Behavior | Touch or pen pull from offset 0; release past the threshold refreshes | FR1 to FR4 |
| Accessibility | A "Refresh" button does the same without a gesture | AR1 to AR3 |
| Themeability | `--tptr-height` and the parts of section 6 | section 6 |
| Compatibility | A prop or part name is never removed in a minor release | section 10 |

## 2. Intent and ownership

The pull gesture has thresholds and conflicts with scrolling that every screen would otherwise repeat.

- **Owns:** the gesture, the pull distance and indicator, the button.
- **Does not own:** `refreshing` and the data request: the caller does.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name of the group | n/a |
| `onRefresh` | `() => void` | required | Ask for fresh data | n/a |
| `refreshing` | boolean | false | A refresh is running; holds the indicator open | n/a |
| `threshold` | number (px) | `64` | Pull distance that refreshes | n/a |
| `pullLabel`, `releaseLabel`, `refreshingLabel`, `refreshLabel` | text | English defaults | Indicator, spinner and button text | n/a |
| children | elements | required | The content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A touch or pen drag starting at scroll offset 0 MUST move the content down by half the travel, at most twice the threshold. | Resistance reads as a pull |
| FR2 | Releasing at or past the threshold MUST call `onRefresh` once; releasing short or a cancel MUST NOT. | Accidental pulls are undone |
| FR3 | A mouse drag, or a drag away from the top, MUST NOT pull. | Those scroll or select |
| FR4 | While `refreshing`, neither the gesture nor the button starts another refresh. | One request at a time |

| State | Carried by | Painted by |
|---|---|---|
| pulling | indicator height and text | `.tptr-dragging` (no easing) |
| refreshing | `aria-busy`, `aria-disabled` on the button | `Spinner`, `.tptr-disabled` |
| rest | indicator height 0 | eased unless reduced motion |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root is a `group` named by `label`, `aria-busy` while refreshing. | WCAG 4.1.2 |
| AR2 | The "Refresh" button MUST refresh from keyboard, mouse and assistive technology. | WCAG 2.1.1, 2.5.7 |
| AR3 | The indicator is a polite `status`. | WCAG 4.1.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tptr` | target | The bordered box |
| `tptr-bar` | target | The row of the button |
| `tptr-button` | target | The button |
| `tptr-indicator` | target | The pull area |
| `items` | target | Wraps the children |

- **Variables:** `--tptr-height` (320px).
- **Tokens read:** surface, border, radius, spacing, type, motion, opacity and focus-ring roles.

## 7. Relationships

Composes `Spinner`; uses the `Scroll` intrinsic with `onDrag` and `onSwipe` (a fast flick is claimed as a swipe).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4 | `library_behaviour_feedback` | short, mouse, long pull, refreshing, scrolled | an unexpected or missing `refresh;` |
| AR1 to AR3 | `library_behaviour_feedback` | busy, Enter on the button | role or state missing |

## 9. Current state

Implemented. The gesture is tested through the headless gesture pipeline; it has not been tried on a touch device. Gestures need the input pump's gesture recognition.

## 10. Decisions and open questions

- DEC1: the button is always visible, so the action never depends on a gesture.
- DEC2: a mouse never pulls.
