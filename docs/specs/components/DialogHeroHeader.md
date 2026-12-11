# DialogHeroHeader

A component spec in the [template](_template.md) format (ADR-064 item 4). A lab component: a media band with a centred title and description for the top of a [Dialog](Dialog.md) or [Drawer](Drawer.md) body. It is plain content, not an overlay. The catalogue lists no anatomy for it, so the parts below are Tessera's own.

```text
component: DialogHeroHeader
family: Overlay
tier: 2
status: draft
implementation: partial, packages/tessera-ui/DialogHeroHeader.tsx, dialogheroheader.css (lab)
verified_by: [library_overlay_family]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `title`, `description`, `tone`, `headingLevel`, Children media | section 3 |
| Behavior | Static layout; draws nothing for the text when `title` is empty | FR1, FR2 |
| Dismissal | n/a | n/a |
| Accessibility | A heading at `headingLevel` | AR1 |
| Theming | `dialogheroheader.css`, tokens only | section 6 |
| Compatibility | Lab: may change in a minor release | AV1 |

## 2. Intent and ownership

Onboarding and confirmation dialogs lead with an illustration. Putting it in a component keeps the heading semantics right.

- **Owns:** the band, its tone and the heading.
- **Does not own:** the dialog around it, the media content (the caller).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `title` | string | required | Heading text; empty hides title and description | n/a |
| `description` | string | empty | Supporting text | n/a |
| `tone` | `plain`, `accent` | `plain` | Band background | Unknown class, no background |
| `headingLevel` | int 1..6 | 3 | `aria-level` of the title (below the Dialog's level 2) | n/a |
| Children | media |  | Illustration or image | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The title MUST be a `heading` at `headingLevel`. | Document outline |
| FR2 | An empty `title` MUST NOT draw the title or the description. | Avoid an empty heading |

| State | Carried by | Painted by |
|---|---|---|
| plain / accent | `tdhh-<tone>` | band background |

None: no two inputs disagree. AV1: lab status, parts may change.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The title is a `heading` with `aria-level`. | 1.3.1 |
| AR2 | Decorative media SHOULD be `alt=""`; informative media needs its alt text. | 1.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tdhh`, `tdhh-plain`, `tdhh-accent` | target | The band |
| `tdhh-media` | target | Children slot |
| `tdhh-text`, `tdhh-title`, `tdhh-description` | target | Text block |

- **Tokens read:** surface-sunken, accent, on-accent, on-surface(-muted), radius-lg, space-1..4, font and weight tokens.

## 7. Relationships

Composes `View`, `Text`. Used inside [Dialog](Dialog.md) or [Drawer](Drawer.md).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `library_overlay_family`; bleed: `gallery_wavec_runtime` `test_dialog` (flushed Dialog: band flush with body at the content edge) | tones | Heading role or conditional missing; bleed lost |
| AR1, AR2 | `library_overlay_family` (role literal) | n/a | n/a |

## 9. Current state

Implemented (lowers, validates, generates). Bleed: give the Dialog `flush` (`<Dialog flush>`); the body then runs to the box edges and this band's own `--space-4` padding still insets the media. Without `flush` the Dialog's `--space-5` body inset applies as before. In a Drawer the band keeps the drawer's body inset (no flush option there).

## 10. Decisions and open questions

- DEC1: kept out of Dialog's props (a slot per Dialog is the body); composed instead.
- Open: promotion from lab to core.
