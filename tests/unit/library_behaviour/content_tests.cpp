// SPDX-License-Identifier: MIT
//
// Behaviour of the disclosure, hierarchy and data-display components (component-library.md section
// 4): Accordion, Tree, ValidationSummary, FieldSet, Table, Timeline, Descriptions, ChartLegend and
// ChartAxisX.

#include "ContentPage.hpp"
#include "activation.hpp"

namespace {

using namespace library_behaviour;
using Content = Fixture<libbehaviour::ContentPage>;

Content make() {
    return Content{"accordion.css", "tree.css",         "validationsummary.css",
                   "fieldset.css",  "table.css",        "timeline.css",
                   "descriptions.css", "chart.css"};
}

void test_accordion() {
    Content f = make();
    check(f.by("group", "Questions") != nullptr, "Accordion: a named group");
    check(!f.by("group", "Questions")->focusable(), "Accordion: the group is not a Tab stop");
    check_eq(aria(f.by("button", "Shipping"), "aria-expanded"), "true", "defaultOpen starts open");
    check(f.by("region", "Shipping") != nullptr, "AccordionItem: the open panel is a region");
    check(f.by("region", "Returns") == nullptr, "AccordionItem: a closed panel is not shown");
    ui::Node* warranty = f.by("button", "Warranty");
    check(warranty != nullptr && warranty->parent() != nullptr &&
              warranty->parent()->role() == "heading" &&
              aria(warranty->parent(), "aria-level") == "4",
          "AccordionItem: the trigger sits in a heading of level");

    (void)f.calls();
    f.click(f.by("button", "Shipping"));
    check_eq(aria(f.by("button", "Shipping"), "aria-expanded"), "false", "click closes");
    check(f.by("region", "Shipping") == nullptr, "the closed panel leaves");
    f.focus(f.by("button", "Shipping"));
    f.press(key::kEnter);
    check_eq(aria(f.by("button", "Shipping"), "aria-expanded"), "true", "Enter opens");
    f.press(key::kSpace);
    check_eq(aria(f.by("button", "Shipping"), "aria-expanded"), "false", "Space closes");
    check_eq(f.calls(), "shipping;shipping;shipping;", "onToggle runs on every activation");

    expect_disabled(f, "button", "Returns");
    check_eq(aria(f.by("button", "Returns"), "aria-expanded"), "false", "disabled never flips");

    // Controlled: the page owns the state and flips it from onToggle.
    f.click(f.by("button", "Warranty"));
    check_eq(aria(f.by("button", "Warranty"), "aria-expanded"), "true", "controlled opens");
    f.click(f.by("button", "Warranty"));
    check_eq(aria(f.by("button", "Warranty"), "aria-expanded"), "false", "controlled closes");
    check_eq(f.calls(), "warranty;warranty;", "controlled: onToggle once per click");

    f.focus(f.by("button", "Shipping"));
    check_eq(f.tab_walk(2), "Returns,Warranty", "Accordion: each trigger is a Tab stop");
}

void test_tree() {
    Content f = make();
    check(f.by("list", "Files") != nullptr, "Tree: a list named by label");
    ui::Node* sources = f.by("button", "Sources");
    check_eq(aria(sources, "aria-expanded"), "false", "TreeItem: starts collapsed");
    check(f.by("button", "Main") == nullptr, "Tree: collapsed children are not shown");
    check_eq(aria(f.by("button", "Readme"), "aria-expanded"), "<absent>",
             "TreeLeaf: no aria-expanded");

    // A single Tab stop; arrows rove over shown, enabled rows.
    f.focus(sources);
    f.press(key::kArrowDown);
    check_eq(f.at(), "Docs", "Tree: Down skips the disabled branch and the collapsed children");
    f.press(key::kArrowDown);
    check_eq(f.at(), "Readme", "Tree: Down reaches the leaf");
    f.press(key::kArrowDown);
    check_eq(f.at(), "Sources", "Tree: Down wraps");
    f.press(key::kEnd);
    check_eq(f.at(), "Readme", "Tree: End");
    f.press(key::kHome);
    check_eq(f.at(), "Sources", "Tree: Home");
    f.tab();
    check_eq(f.at(), "Name is required", "Tree: one Tab stop");

    (void)f.calls();
    f.click(f.by("button", "Sources"));
    check_eq(f.calls(), "sources;", "TreeItem: a click selects");
    check_eq(aria(f.by("button", "Sources"), "aria-expanded"), "true", "and expands");
    check_eq(aria(f.by("button", "Main"), "aria-selected"), "true", "TreeLeaf: selected");
    expect_activation(f, "button", "Main", "main;");
    expect_disabled(f, "button", "Frozen");
    f.focus(f.by("button", "Sources"));
    f.press(key::kEnter);
    check_eq(aria(f.by("button", "Sources"), "aria-expanded"), "false", "Enter collapses");
    f.press(key::kSpace);
    check_eq(aria(f.by("button", "Sources"), "aria-expanded"), "true", "Space expands");

    expect_disabled(f, "button", "Vault");
    check_eq(aria(f.by("button", "Vault"), "aria-expanded"), "false", "disabled never expands");
    (void)f.calls();
    f.click(f.by("button", "Docs"));
    check_eq(aria(f.by("button", "Docs"), "aria-expanded"), "true",
             "TreeItem without onSelect still expands");
    f.click(f.by("button", "Guide"));
    check_eq(f.calls(), "", "rows without onSelect call nothing");
    expect_activation(f, "button", "Readme", "readme;");
}

void test_validation_summary() {
    Content f = make();
    check(f.count_role("alert") == 2, "ValidationSummary: empty errors render no alert");
    ui::Node* alert = f.by("alert", "Fix these");
    check_eq(aria(alert, "aria-live"), "assertive", "ValidationSummary: assertive by default");
    check_eq(aria(f.by("alert", "Heads up"), "aria-live"), "polite", "polite");
    check(f.by("list", "Fix these") != nullptr, "the errors are a named list");
    expect_activation(f, "link", "Name is required", "error0;");
    expect_activation(f, "link", "Email is invalid", "error1;");
    f.focus(f.by("link", "Name is required"));
    f.tab();
    check_eq(f.at(), "Email is invalid", "ValidationSummary: links are Tab stops in order");
    (void)f.calls();
    f.click(f.by("link", "Name is short"));
    check_eq(f.calls(), "", "a summary without onSelect does nothing");
}

void test_static() {
    Content f = make();
    ui::Node* address = f.by("group", "Address");
    check_eq(aria(address, "aria-disabled"), "false", "FieldSet: enabled");
    check_eq(text_of(address), "Address|Where to send it|fields", "FieldSet: legend, description");
    ui::Node* locked = f.by("group", "Locked address");
    check_eq(aria(locked, "aria-disabled"), "true", "FieldSet: disabled");
    check_eq(text_of(locked), "Locked address|locked fields",
             "FieldSet: an empty description draws nothing");
    check(!address->focusable() && !locked->focusable(), "FieldSet: takes no focus");

    ui::Node* table = f.by("table", "Prices");
    check(table != nullptr, "Table: a table named by caption");
    check(f.count_role("row") == 3, "TableRow: three rows");
    check(f.count_role("columnheader") == 2, "TableHeadCell: column headers");
    check(f.count_role("cell") == 4, "TableCell: cells");
    const auto rows = f.all([](const ui::Node& n) { return n.role() == "row"; });
    check(rows.size() == 3 && aria(rows[1], "aria-selected") == "true" &&
              aria(rows[2], "aria-selected") == "false" && has_class(*rows[2], "ttbl-row-alt"),
          "TableRow: selected and striped states");
    std::vector<ui::Node*> stops;
    if (table != nullptr) {
        collect(*table, [](const ui::Node& n) { return n.focusable(); }, stops);
    }
    check(stops.empty(), "Table: nothing is focusable");

    ui::Node* history = f.by("list", "History");
    check_eq(text_of(history), "09:00|Created|By Ana|Closed",
             "Timeline: items in order, empty time and body draw no node");
    const auto rails = f.all([](const ui::Node& n) { return has_class(n, "ttl-rail"); });
    check(rails.size() == 2 && aria(rails.front(), "aria-hidden") == "true",
          "TimelineItem: the rail is hidden");

    ui::Node* order = f.by("list", "Order");
    check_eq(text_of(order), "Number|42|Status|Paid", "Descriptions: term before detail");

    ui::Node* legend = f.by("group", "Legend");
    check_eq(text_of(legend), "Revenue|Cost", "ChartLegend: a named group of series labels");
    const auto swatches = f.all([](const ui::Node& n) { return has_class(n, "tchart-swatch"); });
    check(swatches.size() == 2 && aria(swatches.front(), "aria-hidden") == "true" &&
              has_class(*swatches.back(), "tchart-s2"),
          "LegendItem: the swatch is hidden and follows the series");
    ui::Node* axis = f.by_class("tchart-axis-x");
    check(axis != nullptr && aria(axis, "aria-hidden") == "true" && text_of(axis) == "Jan|Jun|Dec",
          "ChartAxisX: hidden, start, middle and end labels");
}

} // namespace

int main() {
    test_accordion();
    test_tree();
    test_validation_summary();
    test_static();
    return library_behaviour::failures == 0 ? 0 : 1;
}
