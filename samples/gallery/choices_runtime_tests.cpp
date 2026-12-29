// SPDX-License-Identifier: MIT
//
// Headless interaction test of the string callbacks of the inputs and selectors, through the
// generated `ChoicesPage` in the window fixture: RadioOptions (#1166, #1175),
// Link under a LinkProvider, Typeahead's query, Tokenizer's free text, ListInput's row texts and a
// controlled PowerSearch. Every part is driven by a pointer and by the keyboard. No GPU.

#include "wavec_fixture.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;
using wavec::aria;
using wavec::check;
using wavec::has_class;
using Fixture = wavec::PageFixture<gallery::ChoicesPage>;

bool checked(const ui::Node* node) {
    return node != nullptr && aria(*node, "aria-checked") == "true";
}

// Whether any node under the root paints exactly `text`.
bool shows(Fixture& f, std::string_view text) {
    return f.find([&](const ui::Node& node) {
        return node.paint_data().has_value() && node.paint_data()->text == text;
    }) != nullptr;
}

void type(Fixture& f, std::string_view text) {
    for (const char c : text) {
        f.text(static_cast<std::uint32_t>(c));
    }
}

ui::Node* input(Fixture& f, std::string_view label) {
    return f.find([&](const ui::Node& node) {
        return node.element_kind() == "TextInput" && aria(node, "aria-label") == label;
    });
}

void test_radio_options(Fixture& f) {
    ui::Node* group = f.by_role("radiogroup", "Billing");
    ui::Node* monthly = group != nullptr ? f.by_role("radio", "Monthly", group) : nullptr;
    ui::Node* yearly = group != nullptr ? f.by_role("radio", "Yearly", group) : nullptr;
    check(checked(monthly) && !checked(yearly), "options: the string defaultValue selects Monthly");
    if (monthly == nullptr || yearly == nullptr) {
        return;
    }
    f.click(*monthly);
    check(shows(f, "Billing none"), "options: choosing the chosen option reports nothing");
    f.click(*yearly);
    check(checked(yearly) && shows(f, "Billing Yearly"), "options: a click reports the string");
    f.focus(*yearly);
    f.key(key::kArrowUp);
    check(checked(monthly) && f.focused() == monthly && shows(f, "Billing Monthly"),
          "options: an arrow roves, selects and reports the string");
    f.focus(*yearly);
    f.key(key::kSpace);
    check(checked(yearly) && shows(f, "Billing Yearly"), "options: Space selects");

    ui::Node* size = f.by_role("radiogroup", "Size");
    ui::Node* medium = size != nullptr ? f.by_role("radio", "Medium", size) : nullptr;
    ui::Node* large = size != nullptr ? f.by_role("radio", "Large", size) : nullptr;
    check(checked(medium) && !checked(large), "options: a controlled string value selects Medium");
    if (medium == nullptr || large == nullptr) {
        return;
    }
    f.click(*large);
    check(checked(large) && !checked(medium) && shows(f, "Size Large"),
          "options: the controlled owner takes the new value");
    f.focus(*large);
    f.key(key::kArrowUp);
    check(checked(medium) && shows(f, "Size Medium"), "options: and by keyboard");
}

void test_link_provider(Fixture& f) {
    ui::Node* guide = f.by_role("link", "Guide");
    ui::Node* pricing = f.by_role("link", "Pricing");
    ui::Node* help = f.by_role("link", "Help");
    ui::Node* outside = f.by_role("link", "Outside");
    check(guide != nullptr && pricing != nullptr && help != nullptr && outside != nullptr,
          "link: four links");
    if (guide == nullptr || pricing == nullptr || help == nullptr || outside == nullptr) {
        return;
    }
    f.click(*guide);
    check(shows(f, "Went to /guide"), "link: a click reaches onNavigate with the href");
    f.focus(*pricing);
    f.key(key::kEnter);
    check(shows(f, "Went to /pricing"), "link: Enter reaches it from inside another component");
    f.click(*help);
    check(shows(f, "Went to help handler"), "link: its own onFollow wins");
    f.click(*outside);
    f.focus(*outside);
    f.key(key::kEnter);
    check(shows(f, "Went to help handler"), "link: outside a provider a link does nothing");
}

void test_typeahead_query(Fixture& f) {
    ui::Node* city = input(f, "City");
    check(city != nullptr, "typeahead: the input");
    if (city == nullptr) {
        return;
    }
    f.click(*city);
    type(f, "Hu");
    check(shows(f, "Query Hu"), "typeahead: typing reports the query");
    f.key(key::kArrowDown);
    f.key(key::kEnter);
    check(city->paint_data().has_value() && city->paint_data()->text == "Hue",
          "typeahead: a keyboard choice fills the input");
    check(shows(f, "Query Hu"), "typeahead: a choice is not a query");
    ui::Node* clear = f.by_role("button", "Clear");
    check(clear != nullptr, "typeahead: the clear button");
    if (clear != nullptr) {
        f.click(*clear);
        check(shows(f, "Query "), "typeahead: clearing reports an empty query");
    }
}

void test_tokenizer_create(Fixture& f) {
    ui::Node* labels = input(f, "Labels");
    check(labels != nullptr, "tokenizer: the input");
    if (labels == nullptr) {
        return;
    }
    f.focus(*labels);
    f.key(key::kEnter);
    check(f.by_role("button", "Remove ") == nullptr, "tokenizer: Enter on empty text adds nothing");
    type(f, "urgent");
    check(shows(f, "Typing urgent"), "tokenizer: typing reports the query");
    f.key(key::kEnter);
    check(f.by_role("button", "Remove urgent") != nullptr && shows(f, "Typing "),
          "tokenizer: Enter creates a free-text token and empties the input");
    ui::Node* remove = f.by_role("button", "Remove urgent");
    if (remove != nullptr) {
        f.click(*remove);
        check(f.by_role("button", "Remove urgent") == nullptr, "tokenizer: a click removes it");
    }
    f.click(*labels);
    type(f, "ui");
    f.key(key::kEnter);
    check(f.by_role("button", "Remove ui") != nullptr, "tokenizer: a second token after a click");
}

void test_list_input(Fixture& f) {
    ui::Node* first = input(f, "Host 1");
    ui::Node* second = input(f, "Host 2");
    check(first != nullptr && second != nullptr, "list input: two rows");
    if (first == nullptr || second == nullptr) {
        return;
    }
    f.click(*second);
    f.key(key::kEnd);
    type(f, "x");
    check(shows(f, "Hosts  a.example b.examplex"),
          "list input: a clicked row reports its text under its index");
    f.focus(*first);
    f.key(key::kEnd);
    type(f, "y");
    check(shows(f, "Hosts  a.exampley b.examplex"),
          "list input: a keyboard-focused row reports under its own index");
}

void test_power_search(Fixture& f) {
    ui::Node* search = input(f, "Filters");
    check(search != nullptr, "power search: the input");
    if (search == nullptr) {
        return;
    }
    f.focus(*search);
    type(f, "me");
    f.key(key::kEnter);
    check(shows(f, "Filters  [status is open] [me]"),
          "power search: raw Enter hands the controlled caller the text");

    // Edit the typed filter by pointer: the draft callbacks carry field, operator and value.
    ui::Node* edit = f.by_role("button", "Edit status is open");
    check(edit != nullptr, "power search: the token can be edited");
    if (edit == nullptr) {
        return;
    }
    f.click(*edit);
    ui::Node* layer = f.layer(ui::OverlayLayer::Overlay);
    ui::Node* closed = f.by_role("button", "Value closed", layer);
    ui::Node* apply = f.by_role("button", "Apply", layer);
    check(closed != nullptr && apply != nullptr, "power search: the editor opens");
    if (closed == nullptr || apply == nullptr) {
        return;
    }
    f.click(*closed);
    f.click(*apply);
    check(shows(f, "Filters  [status is closed] [me]"),
          "power search: Save hands the caller the replaced record");

    // A new filter by keyboard.
    ui::Node* by_owner = f.by_role("button", "Filter by owner");
    check(by_owner != nullptr, "power search: a field button");
    if (by_owner == nullptr) {
        return;
    }
    f.focus(*by_owner);
    f.key(key::kEnter);
    ui::Node* value = input(f, "Filters filter value");
    check(value != nullptr, "power search: the editor's value input");
    if (value == nullptr) {
        return;
    }
    f.focus(*value);
    type(f, "ada");
    ui::Node* save = f.by_role("button", "Apply", f.layer(ui::OverlayLayer::Overlay));
    if (save != nullptr) {
        f.focus(*save);
        f.key(key::kEnter);
    }
    check(shows(f, "Filters  [status is closed] [me] [owner is ada]"),
          "power search: a new typed filter reaches the caller");
    ui::Node* remove = f.by_role("button", "Remove me");
    if (remove != nullptr) {
        f.click(*remove);
    }
    check(shows(f, "Filters  [status is closed] [owner is ada]"),
          "power search: remove by position");
}

} // namespace

int main() {
    Fixture f(1200.0f);
    if (!f.ok()) {
        std::cerr << "FAIL: the fixture builds\n";
        return 1;
    }
    test_radio_options(f);
    test_link_provider(f);
    test_typeahead_query(f);
    test_tokenizer_create(f);
    test_list_input(f);
    test_power_search(f);
    if (wavec::failures != 0) {
        std::cerr << wavec::failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "choices_runtime: ok\n";
    return 0;
}
