# BannerCalendar

A month calendar with a banner picture and a caption for each month. It is [Calendar](Calendar.md)'s grid
(same props, date key and keyboard) with a banner stage above it; the pictures are the owner's `Image`s.

```text
component: BannerCalendar (BannerSlide, CalendarRow, CalendarDay)
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{BannerCalendar,BannerSlide}.tsx, banner-calendar.css (plus calendar.css parts)
verified_by: [library_date_creative (pending registration), banner_calendar_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, Calendar's value/range/first-day props, `bannerCaptions`, `onMonthChange`, children (the slides) | section 3 |
| Pictures | Twelve `BannerSlide`s around literal-`src` `Image`s, assets from `assets.images` | FR1, FR2 |
| Behavior | Calendar's FR1 to FR7 plus caption and month report | FR3 to FR6 |
| Motion | The new banner fades and rises in; reduced motion turns it off | FR7 |
| Accessibility | `group` > `grid`; captions are text; pictures carry their own `alt` | AR1 to AR3 |

## 2. Intent and ownership

- **Owns:** the shown month, the uncontrolled selection, the stage and caption, the swap animation class.
- **Does not own:** the pictures (the owner's `Image`s, because an `Image` source is a compile-time literal),
  the clock, locale (names and first weekday are props), range selection.

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label`, `value`, `defaultValue`, `controlled`, `today`, `viewDate`, `min`, `max`, `firstDay`, `weekdays`, `monthNames`, `prevLabel`, `nextLabel`, `disabled`, `onChange`, `onPick` | as [Calendar](Calendar.md) section 3 | same | Same contract |
| `bannerCaptions` | string list | empty | Twelve captions, January first, each unique; fewer or none draws none |
| `onMonthChange` | `(yyyymm: int) => void` | none | Fires when the user changes the month (buttons, PageUp, PageDown) with the new `yyyymm` |
| children | `BannerSlide`s | none | The banner pictures (stage content) |

`BannerSlide` props: `month` (1 to 12), `view` (the `yyyymm` the calendar reports), children (an `Image`).

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The grid, header, selection and range MUST behave as Calendar's FR1 to FR7. | One contract for both |
| FR2 | A `BannerSlide` MUST be displayed only while `view` is its `month` (the others `display: none`). | One banner painted, and decoded, at a time |
| FR3 | The caption of the shown month MUST be drawn under the picture when `bannerCaptions` has it. | Per-month text |
| FR4 | `onMonthChange` MUST fire once per user month change with the new `yyyymm`, never for the initial month. | The owner seeds the slides with the same `viewDate` |
| FR5 | The grid MUST compose `CalendarRow` and `CalendarDay` through their public props only. | Calendar can change |
| FR6 | The shown month MUST NOT follow a later change of `value` or `viewDate`. | As Calendar FR7 |
| FR7 | A month change MUST swap the stage between two classes that name two animations, so it restarts each month; under `prefers-reduced-motion: reduce` it MUST NOT animate. | Motion honours the user |

| State | Carried by | Painted by |
|---|---|---|
| selected, today, disabled, outside | as Calendar | accent fill, ring, dim, empty |
| stage swap | `tbnc-stage-a` / `tbnc-stage-b` by month parity | fade and rise (vertical, direction-neutral) |



## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label` with Calendar's grid, row, gridcell and day-button roles and names. | 1.3.1, 4.1.2 |
| AR2 | The pictures MUST carry the owner's `alt` (decorative `""` when the caption says the same); the caption is real text. | 1.1.1 |
| AR3 | Keyboard and the polite month status MUST be Calendar's (AR3, AR4 there). | 2.1.1, 4.1.3 |
| AR4 | Motion MUST be removed under reduced motion and MUST NOT carry information. | 2.3.3 |

## 6. Anatomy, parts and theming

`tbnc`, `tbnc-stage` (`-a`/`-b`), `tbnc-slide`, `tbnc-caption`, `tbnc-body`; the header, weekday and day parts are
Calendar's `tcal-*`, so calendar.css must be in the same sheet list. Tokens: surface, surface-raised,
surface-sunken, border, radius-lg, space-1 to 4, control-height, motion-slow, motion-easing-decelerate, font tokens.

Tokens only; no literal colors, sizes or durations. Light, dark and density come from the tokens. Layout
uses logical properties and direction-neutral motion, so a right-to-left document mirrors it.

## 7. Relationships

Composes `CalendarRow`, `CalendarDay` and `BannerSlide`; hooks `useState`. Image assets are declared in the
project's `assets.images` ([jsx-subset-v1-jsx.md](../jsx-subset-v1-jsx.md) section 11.1, [ADR-092](../../../decisions/ADR-092-structured-image-sources.md)).

## 8. Verification map

| Rule | Test |
|---|---|
| Lowering, validation, codegen | `library_date_creative` |
| Date math | `calendar_math` (shared formulas with Calendar) |
| FR2 to FR7, AR1 to AR4 | Evidence gap: gallery headless test pending registration (_registration/DateCreative.txt) |

## 9. Current state and limits

Implemented, pending verification. Limits:

- **No `bannerSrc` prop.** An `Image` `src` must be a string literal inside `assets.images` and a dynamic source is
  `TESSERA_CODEGEN_UNSUPPORTED`, so a component cannot load `bannerSrc[month - 1]`. The owner writes twelve
  `BannerSlide`s; the calendar tells it the month. Revisit when network or dynamic image sources land (#1300).
- Banner files must be PNG, JPEG or WebP (not SVG). `fit` is `contain` only, so size the pictures at the stage's aspect.
- Hidden slides stay in the tree with their `Image`s; that they are neither painted nor decoded while `display: none` is expected, not measured. The slot cannot be gated with `&&`.
- The transition is the incoming banner fading in; the outgoing one is hidden at once (no true crossfade, which would paint two images).
- The `tbnc-*` and Calendar's `tcal-*` parts duplicate the header markup of Calendar (the subset has no shared hook); a Calendar header change must be mirrored.
- `bannerCaptions` entries must be unique (they are list keys). Dates are `yyyymmdd` ints; no typed input, one date only.
- The `@keyframes` restart on a class swap depends on the animation runtime treating a changed `animation-name` as a new start (unverified at runtime).

## 10. Decisions and open questions

- **DEC1:** Children, not a string list, for the pictures (the subset forbids a dynamic `Image` source).
- **DEC2:** `onMonthChange` carries `yyyymm` so the slides need one int.
- **Open:** a dynamic `Image` source would let `bannerSrc` replace the slides.
