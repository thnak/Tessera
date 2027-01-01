// SPDX-License-Identifier: MIT
//
// The CSS both halves of the static stylesheet table test read: the build-time tool flattens it
// into constexpr tables, and the test prepares the same text at run time and compares the two. It
// covers every kind of item and every field the tables hold: tags, ids, classes, attributes (with
// the case flag), pseudo-classes with and without arguments and nested lists, pseudo-elements,
// `::part()`, all four combinators, `@layer`, `@media` (legacy and range forms, a negation),
// `@container`, `@supports`, `@scope ... to`, `@keyframes`, `!important`, custom properties,
// shorthands, colours, and declarations the engine reports as unsupported.

#pragma once

namespace static_style_corpus {

inline constexpr const char* kCss = R"css(
@layer base, components;
@layer base {
  :root { --accent: #336699; --gap: 8px; }
  html { color: #333333; font-size: 16px; }
}
.card { width: 120px; padding: 4px 8px; opacity: 0.75; background: linear-gradient(#ff0000, #0000ff);
  box-shadow: 0 1px 2px rgba(0, 0, 0, 0.2); transition: opacity 0.2s ease; transform: rotate(45deg); }
.card.primary > .title + .sub ~ .x { color: var(--accent, #123456); margin: calc(1px + 2px); }
#hero.big:hover, button[type="submit" i]:not(.off):nth-child(2n+1) { opacity: 0.5 !important; }
a[href^='http'], [data-x~=y], [lang|=en], [title*=ab] { text-decoration: underline; cursor: pointer; }
.row::part(label) { font-weight: 600; }
.input::placeholder { color: #aabbcc; }
:is(h1, h2) .t { font-size: 24px; }
:where(.a, .b):has(> .c) { display: flex; flex-direction: column; gap: var(--gap); }
@media (min-width: 600px) and (max-width: 900px) { .card { width: 200px; } }
@media (width >= 600px) { .card { width: 300px; } }
@media (600px <= width <= 900px) { .card { width: 250px; } }
@media (prefers-color-scheme: dark) { .card { color: white; } }
@media not all and (orientation: portrait) { .card { color: red; } }
@container card (min-width: 300px) { .card .inner { display: grid; } }
@container (height > 100px) and (width <= 640px) { .card .inner { display: block; } }
@supports (display: grid) { .g { display: grid; grid-template-columns: 1fr 2fr; } }
@scope (.panel) to (.nested) { .item { color: green; } }
@scope (.solo) { .item { color: olive; } }
@layer components { .btn { color: navy; border: 1px solid #cccccc; border-radius: 4px; } }
@keyframes pulse { from { opacity: 0; } 50% { opacity: 0.5; } to { opacity: 1; } }
.anim { animation: pulse 1s ease-in-out infinite; }
@starting-style { .anim { opacity: 0; } }
.unknown { not-a-property: 1; color: red; }
@page { margin: 1px; }
@property --angle { syntax: "<angle>"; inherits: false; initial-value: 45deg; }
@property --any { syntax: "*"; inherits: true; }
@font-feature-values "Corpus Serif", Other { @stylistic { fancy: 1; } @styleset { pair: 2 4; } }
@media (min-width: 600px) { @font-feature-values Wide { @swash { swirly: 3; } } }
)css";

} // namespace static_style_corpus
