// SPDX-License-Identifier: MIT

#include "tessera/ui/style/stylesheet/static_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/ua_stylesheet.hpp"

#include <array>
#include <cstdint>

namespace tessera::ui::style {

std::string_view ua_stylesheet_text() noexcept {
    // `Button`: a browser's `<button>` centres its content on both axes, keeps `text-align: center`
    // and `padding: 1px 6px` inside a 2px border (laid out as a 1px painted border and
    // `padding: 2px 7px`, the same box), and is `box-sizing: border-box` (Chrome's UA sheet), so
    // an authored `width`/`height` stays the size of the box and the padding does not grow it.
    // Without this a bare Button drew its label at the box's top-left (issue #602). A flex row with
    // both axes centred is the same layout as the browser's anonymous inner box.
    //
    // `View`: a browser's `div`/`section`/... is `display: block`, children stacked and stretched
    // to the width. The engine's own default for a box is a flex *row*, which put the children of
    // an unstyled `div` side by side (issue #606 audit). `block` is the adapter's column flex
    // container with stretch, the same placement.
    //
    // `Scroll` is a browser's `overflow: auto` div: the same block flow, and the same `min-height:
    // auto` of zero as a flex item, so it shrinks to its parent and scrolls. The `axis` prop
    // decides which way it scrolls.
    //
    // `h1`-`h6` (issue #606): bold, and the size and margins of Chrome's UA sheet per level
    // (`2em`/`0.67em` for h1 down to `0.67em`/`2.33em` for h6), written as Chrome writes them: `em`
    // is the element's own font size, which the cascade resolves first (issue #608). The level is
    // the `aria-level` the alias injects, which the style tree exposes
    // as an attribute. A browser collapses the margin
    // between two stacked blocks; a flex column does not, so two adjacent headings sit further
    // apart than in a browser (a named exception, docs/reference/ua-audit.md).
    //
    // `TextInput`/`TextArea` stay `content-box` like Chrome's text fields (only buttons, selects
    // and checkboxes are border-box there), so an authored `height: 36px` plus a 1px border is a
    // 38px field in both (issue #973); the minimums are the border-box 176x22 / 161x38 less padding
    // and border. They also clip their own text (`overflow: hidden`): a field's glyphs paint
    // inside its box, so a single-line value longer than the field scrolls under the caret
    // (text-editing-v1 section 7) instead of spilling past the border; an author `overflow`
    // still wins by the cascade.
    //
    // Controls: a browser's `button`/`input`/`textarea` do not inherit `line-height` (Chrome's
    // sheet sets `font: -webkit-small-control`, which resets it to `normal`), so a page with
    // `line-height: 1.5` on the body still has 20px buttons (found by the showcase parity check).
    //
    // `pre`, `blockquote`, `hr` (issue #541): Chrome's `pre` is a block with a 1em vertical margin
    // (the monospace face and `white-space: pre` are the alias's own defaults, not the sheet's);
    // `blockquote` has `margin: 1em 40px`; `hr` is a zero-height box whose 1px `inset` border is
    // drawn as a dark top and a light bottom edge, with a 0.5em vertical margin. They match through
    // the tag the alias keeps (`alias_tag`), because none of them has a role.
    //
    // `ul`/`ol` (issue #606): Chrome's `margin: 1em 0` and 40px start padding, matched through the
    // tag the alias keeps (`alias_tag`) like `pre` below, not through `role="list"`. A hand-written
    // `<View role="list">` or a `VirtualList`/`VirtualGrid` root carries the role for accessibility
    // but is not a browser list, so it must stay bare (issue #1252): the role alone does not mean
    // the element has a list indent. The marker is the inherited `list-style-type` (issue #541),
    // Chrome's `disc`/`circle`/`square` by nesting depth and `decimal` for `ol`; the painter draws
    // it for a `role="listitem"` child.
    //
    // `menu` (#1210): Chrome styles `<menu>` exactly like `<ul>` (`margin: 1em 0`, 40px start
    // padding, `list-style-type: disc`), matched through the tag the alias keeps like `ul`. The
    // alias injects `role="menu"` for accessibility, but a hand-written `<View role="menu">` (the
    // library Menu's popup) is not a browser list and keeps no indent — the same rule as `ul`.
    //
    // Tables (issue #543, docs/design/table-layout.md): the tags select by the tag the alias keeps,
    // like `pre`. `table` is `display: table`, `box-sizing: border-box` and `border-spacing: 2px`
    // as in Chrome, and shrinks to its content in a block parent (the inline marker, as for
    // `Button`). `td`/`th` have Chrome's 1px padding and take the row's `vertical-align`, which
    // the row groups and rows set to `middle` (the table itself does too, standing in for the
    // implicit `tbody` a browser inserts around bare rows); `th` is bold and centred.
    //
    // States (issue #606, measured with scripts/ua_audit/states.mjs): Chrome fades a disabled
    // control to 30% of its face, border and text (the disabled rules come after hover/active so a
    // disabled control does not react), and draws the `:focus-visible` ring as a 2px #101010
    // outline on any focused element. On a button or text field the pixels of that ring lie over
    // the border and inside it, hence the negative offset. A link is an `a` with an `href`, as in a
    // browser: an `a` without one is plain text.
    //
    // `figure`, nested lists and monospace tags: Chrome's `figure { margin: 1em 40px }`, no
    // vertical margin on a list inside a list, and 13px (0.8125em) for `code`, `kbd` and `pre`.
    return "View { display: block; }\n"
           "Scroll { display: block; overflow-x: auto; overflow-y: auto; }\n"
           "Text[role=\"heading\"] { display: block; font-weight: 700; }\n"
           "Text[aria-level=\"1\"] { font-size: 2em; margin: 0.67em 0; }\n"
           "Text[aria-level=\"2\"] { font-size: 1.5em; margin: 0.83em 0; }\n"
           "Text[aria-level=\"3\"] { font-size: 1.17em; margin: 1em 0; }\n"
           "Text[aria-level=\"4\"] { font-size: 1em; margin: 1.33em 0; }\n"
           "Text[aria-level=\"5\"] { font-size: 0.83em; margin: 1.67em 0; }\n"
           "Text[aria-level=\"6\"] { font-size: 0.67em; margin: 2.33em 0; }\n"
           "Text[role=\"paragraph\"] { display: block; margin: 1em 0; }\n"
           "a[aria-href] { color: #0000ee; text-decoration: underline; cursor: pointer; }\n"
           "a[aria-href]:active { color: #ff0000; }\n"
           "ul, ol, menu { margin: 1em 0; padding-left: 40px; }\n"
           ":is(ul, ol, menu) :is(ul, ol, menu) { margin-top: 0; margin-bottom: 0; }\n"
           "figure { margin: 1em 40px; }\n"
           "code, kbd, pre { font-size: 0.8125em; }\n"
           "ul, menu { list-style-type: disc; }\n"
           "ol { list-style-type: decimal; }\n"
           "ul ul, ol ul { list-style-type: circle; }\n"
           "ul ul ul, ol ul ul, ul ol ul, ol ol ul { list-style-type: square; }\n"
           "pre { display: block; margin: 1em 0; }\n"
           "blockquote { margin: 1em 40px; }\n"
           "hr { height: 0; margin: 0.5em 0; border-top-width: 1px; border-top-style: solid; "
           "border-top-color: #9a9a9a; border-bottom-width: 1px; border-bottom-style: solid; "
           "border-bottom-color: #eeeeee; }\n"
           "table { display: table; box-sizing: border-box; border-spacing: 2px; "
           "align-self: -tessera-inline; vertical-align: middle; }\n"
           "thead { display: table-header-group; vertical-align: middle; }\n"
           "tbody { display: table-row-group; vertical-align: middle; }\n"
           "tfoot { display: table-footer-group; vertical-align: middle; }\n"
           "tr { display: table-row; vertical-align: inherit; }\n"
           "td, th { display: table-cell; padding: 1px; vertical-align: inherit; }\n"
           "th { font-weight: 700; text-align: center; }\n"
           "caption { display: table-caption; text-align: center; }\n"
           "colgroup { display: table-column-group; }\n"
           "col { display: table-column; }\n"
           "Button, TextInput, TextArea { line-height: normal; }\n"
           "Button { display: flex; flex-direction: row; align-items: center; "
           "justify-content: center; text-align: center; padding: 2px 7px; "
           "box-sizing: border-box; align-self: -tessera-inline; font-size: 13.3333px; color: "
           "#000000; "
           "background-color: #efefef; border: 1px solid #767676; border-radius: 2px; }\n"
           "Button:hover { background-color: #e5e5e5; border-color: #4f4f4f; }\n"
           "Button:active { background-color: #f5f5f5; border-color: #8d8d8d; }\n"
           "Button:disabled { color: rgba(16, 16, 16, 0.3); "
           "background-color: rgba(239, 239, 239, 0.3); border-color: rgba(118, 118, 118, 0.3); }\n"
           ":focus-visible { outline: 2px solid #101010; }\n"
           "Button:focus-visible, TextInput:focus-visible, TextArea:focus-visible "
           "{ outline-offset: -2px; }\n"
           "TextInput:hover, TextArea:hover { border-color: #4f4f4f; }\n"
           // Chrome's placeholder is this grey whatever the field's text colour is, disabled or
           // not.
           "TextInput::placeholder, TextArea::placeholder { color: #757575; }\n"
           "TextInput:disabled, TextArea:disabled { color: #545454; "
           "background-color: rgba(239, 239, 239, 0.3); border-color: rgba(118, 118, 118, 0.3); "
           "cursor: default; }\n"
           "TextInput { min-width: 168px; "
           "min-height: 16px; padding: 2px 3px; font-size: 13.3333px; color: #000000; cursor: "
           "text; "
           "background-color: #ffffff; overflow: hidden; "
           "border: 1px solid #767676; border-radius: 2px; }\n"
           "TextArea { min-width: 153px; "
           "min-height: 32px; padding: 2px 3px; font-size: 13.3333px; color: #000000; cursor: "
           "text; "
           "background-color: #ffffff; overflow: hidden; "
           "border: 1px solid #767676; border-radius: 2px; }\n";
}

namespace {
namespace ua_table {
// The sheet's typed table (ADR-120), generated from the text above, so no launch parses it.
#include "ua_stylesheet_table.inc"
} // namespace ua_table
} // namespace

const PreparedStyleSheet& ua_prepared_stylesheet() {
    static const PreparedStyleSheet prepared =
        materialize_static_stylesheet(ua_table::kUaSheetView);
    return prepared;
}

} // namespace tessera::ui::style
