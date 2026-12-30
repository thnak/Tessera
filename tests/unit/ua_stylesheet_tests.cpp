// SPDX-License-Identifier: MIT

// The user-agent stylesheet (issue #602, ADR-063): an unstyled control behaves the way a browser's
// does, and any author declaration beats it regardless of specificity or order.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/ua_stylesheet.hpp"

#include <array>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace style = tessera::ui::style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "ua_stylesheet: " << message << "\n";
    }
    return condition;
}

bool same_color(std::string_view left, std::string_view right) {
    const auto a = style::parse_color(left);
    const auto b = style::parse_color(right);
    return a.ok && b.ok && a.color.r == b.color.r && a.color.g == b.color.g &&
           a.color.b == b.color.b && a.color.a == b.color.a;
}

bool value_is(const style::ComputedStyle& computed, const char* property,
              std::string_view expected) {
    const auto value = computed.find(property);
    if (value != nullptr && (*value == expected || (std::string_view(property).ends_with("color") &&
                                                    same_color(*value, expected)))) {
        return true;
    }
    tessera::testing::err() << "ua_stylesheet: " << property << " is "
                            << (value == nullptr ? std::string("<unset>") : *value) << ", expected "
                            << expected << "\n";
    return false;
}

// UA first, then the author sheet (if any), the way the preview and the app host build their
// cascade.
style::ComputedStyle compute_for(std::string_view tag, std::string_view author,
                                 std::vector<style::AttributeView> attributes = {},
                                 bool component_host = false, std::string_view alias_tag = {},
                                 style::PseudoState state = style::PseudoState::None) {
    const style::PreparedStyleSheet authored = style::prepare_stylesheet(author);
    std::array<style::StylesheetSource, 2> sources{
        style::StylesheetSource{"user-agent", &style::ua_prepared_stylesheet(),
                                style::Origin::UserAgent, false},
        style::StylesheetSource{"author", &authored, style::Origin::Author, false}};
    const std::span<const style::StylesheetSource> used(sources.data(), author.empty() ? 1 : 2);
    const style::CompiledStyleSheet sheet(used);
    style::StyleNode root;
    root.set_tag("Root");
    style::StyleNode node;
    node.set_tag(tag); // a view: the callers pass string literals
    node.component_host = component_host;
    node.set_alias_tag(alias_tag);
    node.state = state;
    node.attributes() = std::move(attributes);
    node.parent = &root;
    root.children().push_back(&node);
    return sheet.compute(node, nullptr);
}

} // namespace

int main() {
    bool ok = true;

    ok &= expect(
        style::ua_prepared_stylesheet().diagnostics.empty(),
        "the user-agent sheet has diagnostics: every rule must be one the engine understands");

    // A bare Button centres its label on both axes, like a browser's <button> (issue #602).
    const style::ComputedStyle button = compute_for("Button", "");
    ok &= value_is(button, "display", "flex");
    ok &= value_is(button, "flex-direction", "row");
    ok &= value_is(button, "align-items", "center");
    ok &= value_is(button, "justify-content", "center");
    ok &= value_is(button, "text-align", "center");
    ok &= value_is(button, "padding-top", "2px");
    ok &= value_is(button, "padding-left", "7px");
    // The padding must not grow an authored width, as in a browser's button (border-box).
    ok &= value_is(button, "box-sizing", "border-box");

    // A browser's div is `display: block`; the engine's own default is a flex row (issue #606).
    const style::ComputedStyle view = compute_for("View", "");
    ok &= value_is(view, "display", "block");
    ok &= value_is(view, "text-align", "start");
    ok &= value_is(view, "padding-top", "0");

    // A `Scroll` is a browser's `overflow: auto` div: its children stack, and it scrolls (V-32).
    const style::ComputedStyle scroll = compute_for("Scroll", "");
    ok &= value_is(scroll, "display", "block");
    ok &= value_is(scroll, "overflow-x", "auto");
    ok &= value_is(scroll, "overflow-y", "auto");

    // Headings: bold, Chrome's size and margin per `aria-level` (issue #606).
    const style::ComputedStyle h1 =
        compute_for("Text", "", {{"role", "heading"}, {"aria-level", "1"}});
    ok &= value_is(h1, "font-weight", "700");
    ok &= value_is(h1, "font-size", "32px");
    ok &= value_is(h1, "margin-top", "0.67em");
    const style::ComputedStyle h6 =
        compute_for("Text", "", {{"role", "heading"}, {"aria-level", "6"}});
    ok &= value_is(h6, "font-size", "10.72px");
    // Plain text and an unleveled Text keep the engine defaults.
    const style::ComputedStyle text = compute_for("Text", "");
    ok &= expect(text.find("font-weight") == nullptr || *text.find("font-weight") != "700",
                 "a plain Text must not be bold");
    ok &= expect(text.find("margin-top") == nullptr || *text.find("margin-top") == "0",
                 "a plain Text must have no margin");

    // A component that is named like a built-in is the author's element: no UA default on its host.
    const style::ComputedStyle host = compute_for("Button", "", {}, true);
    ok &= expect(host.find("background-color") == nullptr ||
                     *host.find("background-color") != "#efefef",
                 "the user-agent sheet must not style a component host named Button");

    // A component host is `display: contents` by default (issue #1237, ADR-136), at user-agent
    // origin: flex sizing on the callee's root reaches the caller's parent. Any author
    // declaration on the host wins it back a box, and a non-host keeps its own display.
    ok &= value_is(compute_for("Card", "", {}, true), "display", "contents");
    ok &= value_is(compute_for("Card", "Card { display: flex; }", {}, true), "display", "flex");
    ok &= value_is(compute_for("View", "View { display: contents; }"), "display", "contents");
    ok &= expect(compute_for("Card", "").find("background-color") == nullptr ||
                     *compute_for("Card", "").find("background-color") != "#efefef",
                 "a contents host takes no built-in control look");

    // Controls do not inherit `line-height` (a browser resets it to `normal`).
    ok &= value_is(compute_for("Button", ""), "line-height", "normal");
    // The inline-block shrink is a marker the layout resolves per parent: a flex item stretches.
    ok &= value_is(compute_for("Button", ""), "align-self", "-tessera-inline");
    ok &= value_is(compute_for("TextInput", ""), "line-height", "normal");

    // A paragraph has Chrome's 1em margin; a span (plain Text) does not (issue #606).
    const style::ComputedStyle paragraph = compute_for("Text", "", {{"role", "paragraph"}});
    ok &= value_is(paragraph, "margin-top", "1em");

    // A link (an `a` with an `href`) is blue, underlined and has the pointer cursor; a real
    // `ul`/`ol` (matched through the tag the alias keeps) keeps Chrome's margin and 40px start
    // padding; the `role="list"` attribute alone does not, so a hand-written `<View role="list">`
    // and a `VirtualList`/`VirtualGrid` root stay bare (issue #1252).
    const style::ComputedStyle link =
        compute_for("Text", "", {{"role", "link"}, {"aria-href", "/a"}}, false, "a");
    ok &= value_is(link, "color", "#0000ee");
    ok &= value_is(link, "text-decoration-line", "underline");
    ok &= value_is(link, "cursor", "pointer");
    ok &= value_is(
        compute_for("Text", "", {{"aria-href", "/a"}}, false, "a", style::PseudoState::Active),
        "color", "#ff0000");
    // An `a` without `href`, and a hand-written `role="link"`, are plain text as in a browser.
    for (const style::ComputedStyle& plain :
         {compute_for("Text", "", {{"role", "link"}}, false, "a"),
          compute_for("Text", "", {{"role", "link"}})}) {
        ok &= expect(plain.find("color") == nullptr || *plain.find("color") != "#0000ee",
                     "no href, no link colour");
    }

    // A list inside a list has no vertical margin; `figure` is indented; monospace tags are 13px.
    ok &= value_is(compute_for("View", "", {}, false, "figure"), "margin-left", "40px");
    ok &= value_is(compute_for("Text", "", {}, false, "code"), "font-size", "13px");
    ok &= value_is(compute_for("Text", "", {}, false, "kbd"), "font-size", "13px");
    const style::ComputedStyle unordered = compute_for("View", "", {}, false, "ul");
    ok &= value_is(unordered, "padding-left", "40px");
    ok &= value_is(unordered, "margin-top", "1em");
    const style::ComputedStyle ordered = compute_for("View", "", {}, false, "ol");
    ok &= value_is(ordered, "padding-left", "40px");
    ok &= value_is(ordered, "margin-top", "1em");
    // A `role="list"` View that is not a browser list: no indent and no list margin.
    const style::ComputedStyle list = compute_for("View", "", {{"role", "list"}});
    ok &= value_is(list, "padding-left", "0");
    ok &= value_is(list, "margin-top", "0");
    // A virtual collection root carries `role="list"` (elements_data.hpp) but its element kind is
    // `VirtualList`/`VirtualGrid`, not `ul`/`ol`, so it must not take the indent either.
    const style::ComputedStyle virtual_list = compute_for("VirtualList", "", {{"role", "list"}});
    ok &= value_is(virtual_list, "padding-left", "0");
    ok &= value_is(virtual_list, "margin-top", "0");
    const style::ComputedStyle virtual_grid = compute_for("VirtualGrid", "", {{"role", "list"}});
    ok &= value_is(virtual_grid, "padding-left", "0");
    // `<menu>` is styled like `<ul>` in Chrome (issue #1210), matched through the tag the alias
    // keeps; a hand-written `<View role="menu">` (the library Menu's popup) stays bare.
    const style::ComputedStyle menu = compute_for("View", "", {{"role", "menu"}}, false, "menu");
    ok &= value_is(menu, "padding-left", "40px");
    ok &= value_is(menu, "margin-top", "1em");
    const style::ComputedStyle menu_popup = compute_for("View", "", {{"role", "menu"}});
    ok &= value_is(menu_popup, "padding-left", "0");
    ok &= value_is(menu_popup, "margin-top", "0");

    // Group A tags (issue #541) match through the tag the alias keeps: a block `pre`, the
    // `blockquote` indent and the `hr` rule. A plain Text or View is untouched.
    const style::ComputedStyle pre = compute_for("Text", "", {}, false, "pre");
    ok &= value_is(pre, "display", "block");
    ok &= value_is(pre, "margin-top", "1em");
    const style::ComputedStyle quote = compute_for("View", "", {}, false, "blockquote");
    ok &= value_is(quote, "margin-left", "40px");
    ok &= value_is(quote, "margin-top", "1em");
    const style::ComputedStyle rule = compute_for("View", "", {}, false, "hr");
    ok &= value_is(rule, "height", "0");
    ok &= value_is(rule, "border-top-width", "1px");
    ok &= value_is(rule, "border-top-color", "#9a9a9a");
    ok &= value_is(rule, "border-bottom-color", "#eeeeee");
    ok &= value_is(rule, "margin-top", "0.5em");
    ok &= expect(view.find("margin-left") == nullptr || *view.find("margin-left") == "0",
                 "a plain View keeps no blockquote margin");

    // Table tags (issue #543) match through the tag the alias keeps: the display values, Chrome's
    // spacing and cell padding, and a bold centred `th`.
    const style::ComputedStyle table = compute_for("View", "", {{"role", "table"}}, false, "table");
    ok &= value_is(table, "display", "table");
    ok &= value_is(table, "border-spacing", "2px");
    ok &= value_is(table, "align-self", "-tessera-inline");
    ok &= value_is(compute_for("View", "", {}, false, "thead"), "display", "table-header-group");
    ok &= value_is(compute_for("View", "", {}, false, "tbody"), "display", "table-row-group");
    ok &= value_is(compute_for("View", "", {}, false, "tfoot"), "display", "table-footer-group");
    ok &= value_is(compute_for("View", "", {}, false, "tr"), "display", "table-row");
    const style::ComputedStyle data_cell = compute_for("View", "", {}, false, "td");
    ok &= value_is(data_cell, "display", "table-cell");
    ok &= value_is(data_cell, "padding-top", "1px");
    const style::ComputedStyle header_cell = compute_for("View", "", {}, false, "th");
    ok &= value_is(header_cell, "font-weight", "700");
    ok &= value_is(header_cell, "text-align", "center");
    ok &= value_is(compute_for("View", "", {}, false, "caption"), "display", "table-caption");
    ok &= value_is(compute_for("View", "", {}, false, "col"), "display", "table-column");
    ok &= value_is(compute_for("View", "", {}, false, "colgroup"), "display", "table-column-group");

    // Controls have a size, a border and the browser's control font; without it a bare TextInput
    // is zero wide (the audit's finding).
    const style::ComputedStyle input = compute_for("TextInput", "");
    ok &= value_is(input, "min-width", "168px");
    ok &= value_is(input, "min-height", "16px");
    ok &= expect(input.find("box-sizing") == nullptr || *input.find("box-sizing") == "content-box",
                 "a text field is content-box like Chrome's (issue #973)");
    ok &= value_is(input, "border-top-width", "1px");
    ok &= value_is(input, "font-size", "13.3333px");
    ok &= value_is(compute_for("TextArea", ""), "min-width", "153px");
    // A field clips its own text, so a long value scrolls under the caret inside the box
    // instead of painting past the border; an author `overflow` still wins.
    ok &= value_is(input, "overflow-x", "hidden");
    ok &= value_is(input, "overflow-y", "hidden");
    ok &= value_is(compute_for("TextArea", ""), "overflow-x", "hidden");
    ok &= value_is(compute_for("TextInput", "TextInput { overflow: visible; }"), "overflow-x",
                   "visible");

    // States (issue #606): a disabled control is faded like Chrome's, and does not take the hover
    // colour; a keyboard-focused control gets the focus ring.
    ok &= value_is(compute_for("Button", "", {}, false, {}, style::PseudoState::Hover),
                   "background-color", "#e5e5e5");
    const style::ComputedStyle disabled = compute_for(
        "Button", "", {}, false, {}, style::PseudoState::Disabled | style::PseudoState::Hover);
    ok &= value_is(disabled, "background-color", "rgba(239, 239, 239, 0.3)");
    ok &= value_is(disabled, "color", "rgba(16, 16, 16, 0.3)");
    ok &= value_is(compute_for("TextInput", "", {}, false, {}, style::PseudoState::Disabled),
                   "color", "#545454");
    for (const char* field : {"TextInput", "TextArea"}) {
        const style::CompiledStyleSheet ua(std::array{style::StylesheetSource{
            "user-agent", &style::ua_prepared_stylesheet(), style::Origin::UserAgent, false}});
        style::StyleNode node;
        node.set_tag(field);
        node.state = style::PseudoState::Disabled;
        const auto placeholder =
            ua.compute_pseudo_element(node, "placeholder", ua.compute(node, nullptr));
        ok &= expect(placeholder.has_value(), "a field has a placeholder rule, disabled too") &&
              value_is(*placeholder, "color", "#757575");
    }
    const style::ComputedStyle focused =
        compute_for("TextInput", "", {}, false, {}, style::PseudoState::FocusVisible);
    ok &= value_is(focused, "outline-style", "solid");
    ok &= value_is(focused, "outline-width", "2px");
    ok &= value_is(focused, "outline-color", "#101010");
    ok &= value_is(focused, "outline-offset", "-2px");
    // Any focused element draws the ring, outside its box unless it is a button or a text field.
    const style::ComputedStyle focused_view =
        compute_for("View", "", {}, false, {}, style::PseudoState::FocusVisible);
    ok &= value_is(focused_view, "outline-style", "solid");
    ok &= expect(focused_view.find("outline-offset") == nullptr ||
                     *focused_view.find("outline-offset") == "0",
                 "a plain element's ring starts at its border box");
    ok &= expect(compute_for("TextInput", "").find("outline-style") == nullptr ||
                     *compute_for("TextInput", "").find("outline-style") == "none",
                 "no focus ring without :focus-visible");
    ok &= value_is(compute_for("Button", "", {}, false, {}, style::PseudoState::Active),
                   "border-top-color", "#8d8d8d");
    ok &= value_is(compute_for("TextInput", "", {}, false, {}, style::PseudoState::Hover),
                   "border-top-color", "#4f4f4f");
    ok &= value_is(input, "cursor", "text");
    ok &= value_is(compute_for("TextArea", "", {}, false, {}, style::PseudoState::Disabled),
                   "cursor", "default");

    // Every author declaration wins over the user-agent one, with the weakest possible selector,
    // and the user-agent defaults the author did not touch stay.
    const style::ComputedStyle overridden =
        compute_for("Button", "Button { display: block; align-items: flex-start; padding: 0px; }");
    ok &= value_is(overridden, "display", "block");
    ok &= value_is(overridden, "align-items", "flex-start");
    ok &= value_is(overridden, "padding-top", "0px");
    ok &= value_is(overridden, "justify-content", "center");
    ok &= value_is(overridden, "text-align", "center");

    return ok ? 0 : 1;
}
