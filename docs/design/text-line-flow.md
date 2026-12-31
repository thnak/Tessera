# Line-breaking properties

Status: implemented in part (issue #1310). This note explains `overflow-wrap`, `word-break`,
`text-indent`, `text-wrap`, `line-clamp` and `hyphens`; [`text.md`](text.md) section 6 owns the wrap
itself and [`stylesheet-property-status-v1.md`](../specs/stylesheet-property-status-v1.md) records the
status of every property.

All of it lives in the greedy wrap (`src/ui/text/text_wrap.cpp`) and its line units
(`text_wrap_segments.cpp`). The computed values are read once per shared style by
`parse_text_flow` in `text_measure.cpp` into `TextStyle`; the four layout-affecting fields travel as
`TextStyle::flow_key()` plus `text_indent` in every cache key and in the layout digest, so a change
re-measures and re-wraps.

## 1. overflow-wrap and word-break

Tessera has always split a word that is wider than its line, where CSS `normal` lets it overflow.
Rather than change every existing text, the **initial value of `overflow-wrap` is `break-word`**
(a deliberate deviation, recorded in the property list) and `overflow-wrap: normal` is the opt-out:
the unit stays whole and overflows on a line of its own. `anywhere` and `break-word` wrap alike; they
differ in the min-content width that stops a flex row item from shrinking
([`layout.md`](layout.md)): `break-word` (the initial value) keeps the longest word whole there,
`anywhere` does not. `word-break: break-word` is `anywhere`.

A run counts as fitting when it is at most 1/64 px wider than its line (`kTextFitSlack`): paint
wraps a text again at the width of the box layout gave it, and that width is the widest line after
box arithmetic, which can be a few ulps short. Without the slack a label such as `Xóa hết` painted
as `Xó / a / hết` (issue #1910).

`word-break: break-all` turns every code point of a line unit into a unit of its own, so the greedy
fill breaks between any two. Each code point is measured alone, so the line width is the sum of the
advances and no kerning crosses a break. `keep-all` computes as `normal`: forbidding the CJK
opportunities needs a custom break table, not a different segment size.

## 2. text-indent

One length (`px`, `em`, `rem`; negative values hang the first line) added to the list-marker box of
`list-style-position: inside` and applied to the first line of the text only. It is its own
`TextStyle` field, so the layout input's marker indent cannot overwrite it. Percentages need the
containing block width, which a text style does not have: they are rejected with a diagnostic and
`@supports` is false. `hanging` and `each-line` are not supported.

## 3. text-wrap

* `nowrap` is the wrap half of `white-space`: `normal` becomes `nowrap` and `pre-wrap`/`break-spaces`
  become `pre`, at the computed-value step. There is no separate longhand, so `text-wrap: wrap` cannot
  undo `white-space: nowrap`.
* `balance` re-wraps a text of two to six lines (Blink's limit) at the narrowest width that keeps
  the greedy line count, found by ten bisection steps over the same wrap. The box keeps the greedy
  width; only the lines inside it even out. A text with a hard newline is left alone (the CSS rule is
  per paragraph).
* `pretty` and `stable` compute as `wrap`.

## 4. line-clamp

`line-clamp: <integer>` keeps the first N lines, so the clamp is a layout fact: the text takes N line
boxes of height. The last kept line of a text that continues is marked `TextLine::clamped`, and paint
ends it with the `text-overflow: ellipsis` fit even when it fits, so `…` always shows that text was
cut. The property is not inherited and applies to the element that carries the text, like
`text-overflow`. `-webkit-line-clamp`, `auto` and the block-ellipsis string are not supported, and a
rich text with inline spans is clamped but its last line gets no ellipsis (that path paints by span).

## 5. Not done

`hyphens: auto` needs a hyphenation dictionary and a soft-hyphen break opportunity; the property is
registered and validated and `manual` is what the UAX #14 hyphen already does (parsed only).
`text-justify`, `line-break`, `font-stretch` selection, `font-variation-settings`,
`font-family` fallback selection and `writing-mode` (vertical layout is out of scope, `text.md`
section 12) are unchanged.
