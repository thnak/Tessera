# StatusDot

One of the tier-1 primitives of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is the smallest feedback primitive: a small
coloured dot that carries a state, with no text of its own. `CapsuleStatus` (`CapsuleStatus.tsx`)
already draws one as part of its own tree, but it is not a standalone component and cannot be reused
where a caller wants only the dot. Section 9 records what is implemented and the remaining gaps.

```text
component: StatusDot
family: Feedback and Status
tier: 1
status: draft
implementation: complete (packages/tessera-ui/StatusDot.tsx, status-dot.css)
verified_by: [library_status_dot]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `tone`, `pulse` | section 3 |
| Behavior | Draws one dot in the tone's token; `pulse` adds a reduced-motion-aware animation | FR1 to FR4 |
| Accessibility | Always decorative (`aria-hidden`); the caller's text states the state | AR1, AR2 |
| Theming | Two targets (`dot`, `pulse`); colours are theme tokens, never props | section 6 |
| Compatibility | A closed `tone` value is never removed in a minor release | AV1 |

## 2. Intent and ownership

A StatusDot is the visual state marker of a list row, a connection badge or a live region: "online",
"syncing", "failed". It is not a Badge (which is a labelled pill), not an Icon (which is a glyph) and
not the live region itself (which the caller owns).

- **Owns:** the dot's box (`sm` 6 px, `md` 8 px), its colour from the tone token, the optional pulse
  animation, and the accessibility contract.
- **Does not own:** the state it represents (the caller's data), the label text of a surrounding
  control, the live region that announces a change (a `status` region the caller renders), or the
  colour values (the theme's tokens).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `tone` | `neutral`, `accent`, `success`, `warning`, `danger` | `neutral` | The state the dot marks | Falls back to `neutral` with a dev diagnostic |
| `pulse` | boolean | false | A slow opacity pulse for an in-progress state | n/a |

There is deliberately no `label` prop: a `role="status"` dot needs a conditional `role`, which the
JSX subset does not accept (`role` is a literal, jsx-subset-v1 §10), and the caller's text is the
right place for the state anyway (AR3). A caller who needs an inline announcement puts the dot
inside its own `role="status"` element.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The dot MUST draw as a circle in the `tone`'s token (`neutral` → `--text-muted`, `accent`/`success`/`warning`/`danger` → their role token), with no border and no shadow. | The dot's whole meaning is its colour; a border would muddy it. |
| FR2 | The dot MUST be a fixed square box (`sm` 6 px, `md` 8 px), so a row lays out without measuring text. | A status marker must not change a row's height. |
| FR3 | With `pulse`, the dot MUST run a bounded opacity animation that respects `prefers-reduced-motion` (no animation, a static ring instead). | A blinking marker is distracting; motion is opt-in and can be turned off. |
| FR4 | The dot MUST NOT carry any text or icon of its own. | The caller renders the label beside it; the dot is a mark, not a label. |
| AV1 | A theme may change the tone colours, the dot size within 4–12 px, and the pulse's duration; it may not remove the tone distinction or the reduced-motion behaviour. | The look is themeable; the state distinction is not. |
| PR1 | Rendering a StatusDot MUST allocate no per-frame work: it is one `View` with a width, a height and a background colour. | A list of hundreds of rows may carry one per row. |

| State | Carried by | Painted by |
|---|---|---|
| rest | the `tone` class | `dot` |
| pulse | the `pulse` class (a keyframes animation) | `dot` |
| reduced motion | `prefers-reduced-motion` | `dot` (static) |

| Id | Rule |
|---|---|
| ORD1 | `pulse` never changes the accessible name: it only adds motion, and a reduced-motion user gets the static dot. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The dot is decorative: `role="presentation"` and `aria-hidden="true"`, so it is absent from the accessibility tree and the caller's text is what a screen reader reads. | 1.1.1 |
| AR2 | A caller that needs an inline announcement wraps the dot in its own `role="status"` element with the label; the dot still contributes no name. | 4.1.2 |
| AR3 | The tone MUST NOT be the only signal: the caller's text states it. A theme may not encode the only meaning in colour. | 1.4.1 |
| AR4 | The dot MUST remain visible in the high-contrast theme through its status token; a colour block that vanishes against the surface is not a marker. | 1.4.11 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `dot` | target | The circle; carries the tone and pulse classes. |
| `pulse` | target | The animation applied to the dot; a theme may retime or remove it. |

- **Attributes:** `aria-hidden="true"` and `role="presentation"` (decorative).
- **Variables:** `--status-dot-size` (default `var(--status-dot-size-md)`),
  `--status-dot-pulse-duration` (default `2s`).
- **Theme keys:** `base`, `tone:neutral`, `tone:accent`, `tone:success`, `tone:warning`,
  `tone:danger`, `state:pulse`.
- **Tokens read:** `--text-muted`, `--accent`, `--success`, `--warning`, `--danger`,
  `--status-dot-size-sm/md`.

## 7. Relationships

- **Composes:** nothing; it is a leaf primitive. `CapsuleStatus` may later delegate its dot to it.
- **Hooks:** none. The pulse is a CSS keyframe, not a behavior hook.
- **Families:** Feedback and Status. Used by list rows, connection badges, live regions and cards.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, FR4 | `library_status_dot` | rest | Wrong colour, box or child |
| FR3 | `library_status_dot` (the sheet carries the reduced-motion rule) | pulse, reduced | Animates under reduced motion |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no allocation probe | rest | Allocates per frame |
| ORD1 | Evidence gap: no precedence test | pulse | Name changes with motion |
| AR1 to AR4 | Evidence gap: no accessibility snapshot test | decorative | Not hidden, colour-only meaning |

## 9. Current state

`packages/tessera-ui/StatusDot.tsx` and `status-dot.css` implement the component: a decorative 8 px
dot in the tone token, an opt-in pulse with a reduced-motion rule, and no text. `library_status_dot`
re-lowers the TSX, assigns identity, validates, generates and checks that every class it can set has
a rule in the sheet. `CapsuleStatus.tsx` keeps its own private dot (`.tcaps-dot`); it does not
delegate yet.

Gaps against sections 3 to 6:

- **No named `status` mode.** A dot that is itself a named `status` region would need a conditional
  `role`, which the JSX subset rejects (`role` is a literal; lowering fails with "`role` accepts a
  literal only"). AR1/AR2 take the decorative route instead; a named dot is possible once a
  conditional `role` or a `role`-as-expression rule lands.
- **No gallery page or golden.** `library_status_dot` proves lowering, identity, validation, codegen
  and the sheet; there is no rendered page, theme golden or accessibility snapshot yet (section 8's
  AV1, PR1 and AR rows are evidence gaps).
- **No forced-colors rule.** The engine does not support `@media (forced-colors)`, so AR4 is
  satisfied by the theme's high-contrast token rather than a media query.

## 10. Decisions and open questions

- **DEC1:** StatusDot is a leaf primitive with no text, so a caller can put it beside any label
  without the dot's own layout interfering.
- **DEC2:** The dot sizes are fixed px boxes (6 and 8 px), not text-relative, so a status row does
  not shift when the text scale changes; the label beside it does the scaling.
- **DEC3:** `pulse` is opt-in and reduced-motion-aware; a status marker that always blinks would
  violate the motion guidance in every theme.
- **DEC4:** The dot is decorative and carries no name; the caller's text states the state, and a
  caller that needs an inline announcement wraps the dot in its own `status` element.
- **Open:** whether `CapsuleStatus` should delegate its dot to StatusDot once the component exists,
  or keep its private dot so the capsule's slot measurer keeps its exact size.
- **Open:** whether a named-dot mode is worth a `role`-as-expression rule later, so a dot can be a
  `status` region without a wrapper.
