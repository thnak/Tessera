// SPDX-License-Identifier: MIT
//
// Selector matching on symbols (ADR-086 slice 3) agrees with a plain string comparison: a grid of
// views (tag, alias tag, id, classes) against compound selectors, checked through `matches` and
// through the indexed `SelectorIndex::match`, plus a view with more classes than the inline list
// holds and a selector whose names no view carries.
//
// Deterministic: no clock, no GPU, no font.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::style::matches;
using tessera::ui::style::parse_selector_list;
using tessera::ui::style::SelectorIndex;
using tessera::ui::style::SelectorMatch;
using tessera::ui::style::StyleNode;

int failures = 0;

void expect(bool condition, const std::string& what) {
    if (!condition) {
        tessera::testing::err() << "symbol_match: " << what << '\n';
        ++failures;
    }
}

struct ViewSpec {
    std::string tag;
    std::string alias;
    std::string id;
    std::vector<std::string> classes;
};

// A selector and the names it asks for, written out so the oracle compares text, not symbols.
struct SelectorSpec {
    std::string text;
    std::string tag;
    std::string id;
    std::vector<std::string> classes;
};

StyleNode make_view(const ViewSpec& spec) {
    StyleNode node;
    node.set_tag(spec.tag);
    node.set_alias_tag(spec.alias);
    node.set_id(spec.id);
    for (const std::string& name : spec.classes) {
        node.add_class(name);
    }
    return node;
}

bool oracle(const SelectorSpec& selector, const ViewSpec& view) {
    if (!selector.tag.empty() && selector.tag != view.tag && selector.tag != view.alias) {
        return false;
    }
    if (!selector.id.empty() && selector.id != view.id) {
        return false;
    }
    return std::all_of(
        selector.classes.begin(), selector.classes.end(), [&](const std::string& name) {
            return std::find(view.classes.begin(), view.classes.end(), name) != view.classes.end();
        });
}

} // namespace

int main() {
    const std::vector<ViewSpec> views = {
        {"", "", "", {}},
        {"div", "", "", {}},
        {"div", "", "a", {"x"}},
        {"span", "", "b", {"x", "y"}},
        {"Text", "h1", "", {"y"}},
        {"Text", "h2", "a", {"x", "y", "z"}},
        {"Card", "", "", {"card", "x"}},
        // More classes than the inline list holds: the list spills and must still match.
        {"div", "", "", {"c0", "c1", "c2", "c3", "c4", "c5", "c6", "c7", "c8", "c9", "x"}},
    };
    const std::vector<SelectorSpec> selectors = {
        {"*", "", "", {}},
        {"div", "div", "", {}},
        {"h1", "h1", "", {}},
        {"Text", "Text", "", {}},
        {".x", "", "", {"x"}},
        {".x.y", "", "", {"x", "y"}},
        {".c9", "", "", {"c9"}},
        {"div.x", "div", "", {"x"}},
        {"#a", "", "a", {}},
        {"span#b.y", "span", "b", {"y"}},
        {"Text#a.z", "Text", "a", {"z"}},
        {"#nobody", "", "nobody", {}},
        {".never", "", "", {"never"}},
        {"Absent.never#none", "Absent", "none", {"never"}},
    };

    SelectorIndex index;
    for (std::size_t s = 0; s < selectors.size(); ++s) {
        const auto parsed = parse_selector_list(selectors[s].text);
        expect(parsed.ok, "parses: " + selectors[s].text);
        index.add(parsed.list, s);
    }

    std::vector<SelectorMatch> indexed;
    for (std::size_t v = 0; v < views.size(); ++v) {
        const StyleNode node = make_view(views[v]);
        index.match(node, indexed);
        for (std::size_t s = 0; s < selectors.size(); ++s) {
            const auto parsed = parse_selector_list(selectors[s].text);
            const bool expected = oracle(selectors[s], views[v]);
            const std::string label = selectors[s].text + " on view " + std::to_string(v);
            expect(matches(parsed.list, node) == expected, "matches: " + label);
            const bool via_index =
                std::any_of(indexed.begin(), indexed.end(),
                            [&](const SelectorMatch& m) { return m.value == s; });
            expect(via_index == expected, "index: " + label);
        }
    }

    if (failures == 0) {
        tessera::testing::out() << "symbol_match: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
