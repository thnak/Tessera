// SPDX-License-Identifier: MIT

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"

#include <cstddef>
#include <cstdlib>
#include <new>
#include <string>
#include <string_view>
#include <vector>

// Allocation accounting for the reuse assertion below (security review finding P3). A replaced
// global `operator new` is the accepted deterministic pattern in this repo - see
// tests/unit/node_size_tests.cpp - because it needs no wall clock and no profiler.
namespace {

std::size_t g_allocations = 0;

} // namespace

void* operator new(std::size_t size) {
    ++g_allocations;
    if (void* pointer = std::malloc(size)) {
        return pointer;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    ++g_allocations;
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer) noexcept {
    std::free(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept {
    std::free(pointer);
}

// The nothrow forms are replaced too: libstdc++'s std::stable_sort takes its scratch buffer from
// `new (std::nothrow)`. Left to the default, that buffer comes from the sanitizer's allocator and
// is released by the malloc/free delete above, an alloc-dealloc mismatch under ASan (issue #1891).
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}

namespace {

using tessera::ui::style::matches;
using tessera::ui::style::parse_selector_list;
using tessera::ui::style::PseudoState;
using tessera::ui::style::selector_supported;
using tessera::ui::style::SelectorIndex;
using tessera::ui::style::SelectorMatch;
using tessera::ui::style::specificity;
using tessera::ui::style::StyleNode;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "selector_match: " << message << "\n";
    }
    return condition;
}

void attach(StyleNode& parent, StyleNode& child) {
    child.parent = &parent;
    parent.children().push_back(&child);
}

bool matches_text(std::string_view text, const StyleNode& node) {
    const auto parsed = parse_selector_list(text);
    return parsed.ok && matches(parsed.list, node);
}

bool has_value(const std::vector<SelectorMatch>& matches, std::size_t value) {
    for (const SelectorMatch& match : matches) {
        if (match.value == value) {
            return true;
        }
    }
    return false;
}

const SelectorMatch* find_match(const std::vector<SelectorMatch>& matches, std::size_t value) {
    for (const SelectorMatch& match : matches) {
        if (match.value == value) {
            return &match;
        }
    }
    return nullptr;
}

} // namespace

int main() {
    StyleNode root;
    root.set_tag("root");
    root.set_id("app");

    StyleNode button;
    button.set_tag("button");
    button.set_id("save");
    button.set_classes({"primary", "big"});
    button.attributes() = std::vector<tessera::ui::style::AttributeView>{{"type", "button"},
                                                                         {"class", "primary big"}};
    button.state = PseudoState::Hover | PseudoState::Focus | PseudoState::FocusVisible;

    StyleNode card;
    card.set_tag("div");
    card.set_id("main");
    card.set_classes({"card"});
    card.attributes() =
        std::vector<tessera::ui::style::AttributeView>{{"data-role", "tab"},
                                                       {"lang", "en-US"},
                                                       {"href", "https://example.com/file.pdf"},
                                                       {"title", "hello world"}};

    StyleNode title;
    title.set_tag("span");
    title.set_classes({"title"});

    StyleNode input;
    input.set_tag("input");
    input.set_classes({"field"});
    input.attributes() = std::vector<tessera::ui::style::AttributeView>{{"disabled", ""}};
    input.state = PseudoState::Disabled | PseudoState::Required;

    StyleNode empty;
    empty.set_tag("i");

    StyleNode text;
    text.set_tag("p");
    text.has_text = true;

    attach(root, button);
    attach(root, card);
    attach(root, input);
    attach(root, empty);
    attach(root, text);
    attach(card, title);

    if (!expect(matches_text(".card", card), "class match") ||
        !expect(matches_text("button#save.primary", button), "type id class") ||
        !expect(!matches_text(".card", button), "class mismatch") ||
        !expect(matches_text("*", input), "universal")) {
        return 1;
    }

    if (!expect(matches_text(".card .title", title), "descendant") ||
        !expect(matches_text(".card > .title", title), "child") ||
        !expect(!matches_text(".card > button", button), "child mismatch") ||
        !expect(matches_text(".card + .field", input), "adjacent sibling") ||
        !expect(matches_text(".card ~ .field", input), "general sibling") ||
        !expect(!matches_text(".field ~ .card", card), "reverse general sibling")) {
        return 2;
    }

    if (!expect(matches_text("[disabled]", input), "attribute exists") ||
        !expect(!matches_text("[disabled]", button), "attribute missing") ||
        !expect(matches_text("[data-role=\"tab\"]", card), "attribute equals") ||
        !expect(matches_text("[lang|=en]", card), "attribute dash") ||
        !expect(matches_text("[class~=\"big\"]", button), "attribute includes") ||
        !expect(matches_text("[href^=\"https\"]", card), "attribute prefix") ||
        !expect(matches_text("[href$=\".pdf\"]", card), "attribute suffix") ||
        !expect(matches_text("[title*=\"hello\"]", card), "attribute substring") ||
        !expect(matches_text("[type=\"BUTTON\" i]", button), "attribute insensitive")) {
        return 3;
    }

    // ADR-139: `:entering` and `:exiting` match the presence-controlled node and its descendants.
    {
        StyleNode presence;
        presence.set_tag("div");
        presence.state = PseudoState::Exiting;
        attach(presence, title);
        if (!expect(matches_text("div:exiting", presence), "exiting on the root") ||
            !expect(matches_text("span:exiting", title), "exiting reaches a descendant") ||
            !expect(!matches_text("span:entering", title), "entering does not match exiting") ||
            !expect(selector_supported("div:entering"), "@supports selector(:entering)") ||
            !expect(selector_supported("div:exiting"), "@supports selector(:exiting)")) {
            return 4;
        }
        title.parent = &card; // restore the shared fixture tree
    }

    if (!expect(matches_text("button:hover", button), "hover") ||
        !expect(!matches_text("button:active", button), "active false") ||
        !expect(matches_text("button:focus", button), "focus") ||
        !expect(matches_text("button:focus-visible", button), "focus-visible") ||
        !expect(matches_text("input:disabled", input), "disabled") ||
        !expect(!matches_text("input:enabled", input), "enabled false") ||
        !expect(matches_text("button:enabled", button), "enabled") ||
        !expect(matches_text("input:required", input), "required") ||
        !expect(matches_text("button:optional", button), "optional") ||
        !expect(!matches_text("button:visited", button), "visited false")) {
        return 4;
    }

    if (!expect(matches_text(":root", root), "root") ||
        !expect(!matches_text("div:root", card), "non-root") ||
        !expect(matches_text("i:empty", empty), "empty") ||
        !expect(!matches_text("p:empty", text), "text is not empty") ||
        !expect(!matches_text("div:empty", card), "children are not empty") ||
        !expect(matches_text("button:first-child", button), "first-child") ||
        !expect(!matches_text("div:first-child", card), "first-child false") ||
        !expect(matches_text("p:last-child", text), "last-child") ||
        !expect(matches_text("span:only-child", title), "only-child") ||
        !expect(!matches_text("div:only-child", card), "only-child false")) {
        return 5;
    }

    if (!expect(matches_text("div:first-of-type", card), "first-of-type") ||
        !expect(matches_text("div:last-of-type", card), "last-of-type") ||
        !expect(matches_text("span:first-of-type", title), "span first-of-type") ||
        !expect(!matches_text("span:last-of-type", button), "last-of-type false") ||
        !expect(matches_text("div:nth-child(2)", card), "nth-child") ||
        !expect(matches_text("div:nth-child(2n)", card), "nth-child formula") ||
        !expect(!matches_text("div:nth-child(3)", card), "nth-child mismatch") ||
        !expect(matches_text("div:nth-last-child(4)", card), "nth-last-child") ||
        !expect(matches_text("div:nth-child(-n+3)", card), "nth negative") ||
        !expect(matches_text("input:nth-child(odd)", input), "nth odd")) {
        return 6;
    }

    if (!expect(matches_text(":not(.card)", button), "not") ||
        !expect(!matches_text(":not(.card)", card), "not false") ||
        !expect(matches_text(":is(.card, #save)", card), "is") ||
        !expect(matches_text(":where(.card)", card), "where") ||
        // `:has()` is matched (issue #622): the card contains the title, so it matches.
        !expect(matches_text("div:has(.title)", card), "has")) {
        return 7;
    }

    SelectorIndex index;
    index.add(parse_selector_list(".card").list, 10);
    index.add(parse_selector_list("#save").list, 20);
    index.add(parse_selector_list("button").list, 30);
    index.add(parse_selector_list(".card .title").list, 40);
    index.add(parse_selector_list("[disabled]").list, 50);
    index.add(parse_selector_list("*").list, 60);
    if (!expect(index.size() == 6, "index size")) {
        return 8;
    }

    auto found = index.match(button);
    if (!expect(has_value(found, 20) && has_value(found, 30) && has_value(found, 60),
                "button index candidates") ||
        !expect(!has_value(found, 10), "button class filter")) {
        return 9;
    }

    found = index.match(card);
    if (!expect(has_value(found, 10) && has_value(found, 60), "card index candidates") ||
        !expect(!has_value(found, 20), "card id filter")) {
        return 10;
    }

    found = index.match(title);
    if (!expect(has_value(found, 40) && has_value(found, 60), "title index candidates")) {
        return 11;
    }
    const SelectorMatch* title_match = find_match(found, 40);
    if (!expect(title_match != nullptr && title_match->specificity.classes == 2,
                "indexed specificity")) {
        return 12;
    }

    found = index.match(input);
    if (!expect(has_value(found, 50) && has_value(found, 60), "input index candidates") ||
        !expect(!has_value(found, 30), "input tag filter")) {
        return 13;
    }

    SelectorIndex list_index;
    list_index.add(parse_selector_list(".card, #save").list, 70);
    found = list_index.match(button);
    const SelectorMatch* list_match = find_match(found, 70);
    if (!expect(list_match != nullptr && list_match->specificity.ids == 1,
                "list index button specificity")) {
        return 14;
    }
    found = list_index.match(card);
    list_match = find_match(found, 70);
    if (!expect(list_match != nullptr && list_match->specificity.classes == 1,
                "list index card specificity")) {
        return 15;
    }

    list_index.clear();
    if (!expect(list_index.size() == 0 && list_index.match(card).empty(), "index clear")) {
        return 16;
    }

    // Security review finding P3: `match` used to allocate a `candidates` vector, a `seen`
    // `vector<bool>` sized to the whole index, and a result vector on every call, and it deduped
    // with a linear scan. A style pass calls it once per node, so a 12 000-node tree paid tens of
    // thousands of allocations per pass. The buffer-taking overload must reuse its scratch: after
    // one warm-up call, matching the same node again allocates nothing.
    {
        SelectorIndex reuse_index;
        for (int i = 0; i < 200; ++i) {
            reuse_index.add(parse_selector_list(".card").list, static_cast<std::size_t>(i));
        }
        reuse_index.add(parse_selector_list("#save").list, 500);
        reuse_index.add(parse_selector_list("button").list, 501);

        std::vector<SelectorMatch> out;
        // Warm up: the first call sizes the scratch buffers.
        reuse_index.match(card, out);
        const std::size_t warm_size = out.size();
        const std::size_t warm_capacity = out.capacity();

        const std::size_t allocations_before = g_allocations;
        for (int i = 0; i < 100; ++i) {
            reuse_index.match(card, out);
        }
        const std::size_t allocations_after = g_allocations;
        if (!expect(allocations_after == allocations_before,
                    "a repeated match into a caller buffer allocates nothing")) {
            return 17;
        }
        if (!expect(out.size() == warm_size && out.capacity() == warm_capacity,
                    "the reused buffer keeps its size and capacity")) {
            return 18;
        }
        // The result is still correct: 200 `.card` rules collapse to one entry per rule handle,
        // and the id rule does not match a node without an id.
        if (!expect(out.size() == 200, "every .card rule handle is reported once")) {
            return 19;
        }
    }

    // A selector with thousands of descendant compounds must not overflow the matcher's stack
    // (issue #1510). The parser rejects it, so `matches` never recurses per compound; the
    // assertion is that the call RETURNS AT ALL with a false answer.
    {
        std::string many_compounds;
        for (int i = 0; i < 10000; ++i) {
            many_compounds += i == 0 ? ".a" : " .a";
        }
        const auto parsed = parse_selector_list(many_compounds);
        if (!expect(!parsed.ok, "a selector past the compound cap is refused by the parser")) {
            return 20;
        }
        if (!expect(!matches(parsed.list, card), "a refused selector matches nothing")) {
            return 21;
        }
    }

    // A stylesheet blob (or any hand-built ComplexSelector) bypasses the parser, so `matches` must
    // refuse a past-cap selector itself rather than recurse once per compound. This returns at all
    // only because the matcher checks the cap; without it the call recursed until the stack
    // overflowed.
    {
        using tessera::ui::style::Combinator;
        using tessera::ui::style::ComplexSelector;
        using tessera::ui::style::CompoundSelector;
        using tessera::ui::style::symbols;
        CompoundSelector compound;
        compound.classes.push_back(symbols().intern("card"));
        ComplexSelector oversized;
        constexpr std::size_t kCompounds = 100000;
        for (std::size_t i = 0; i < kCompounds; ++i) {
            oversized.compounds.push_back(compound);
            if (i + 1 < kCompounds) {
                oversized.combinators.push_back(Combinator::Descendant);
            }
        }
        if (!expect(!matches(oversized, card),
                    "the matcher refuses a past-cap selector it is handed directly")) {
            return 22;
        }
    }

    // `:host` / `:host(<sel>)` / `::slotted(<sel>)` across an isolation boundary (ADR-141 section
    // 3, issue #1806): parsing, specificity, support queries and host-scoped matching.
    {
        StyleNode boundary;
        boundary.set_tag("div");
        boundary.set_classes({"unit"});
        boundary.boundary_root = true;
        boundary.inside_boundary = true;
        StyleNode child;
        child.set_tag("span");
        child.set_classes({"label"});
        child.parent = &boundary;
        child.inside_boundary = true;
        StyleNode slotted;
        slotted.set_tag("span");
        slotted.set_classes({"slot"});
        slotted.parent = &boundary;
        slotted.inside_boundary = true;
        slotted.slotted = true;
        boundary.children().push_back(&child);
        boundary.children().push_back(&slotted);

        const auto host = parse_selector_list(":host");
        const auto host_sel = parse_selector_list(":host(.unit)");
        const auto host_child = parse_selector_list(":host .label");
        const auto slotted_sel = parse_selector_list("::slotted(.slot)");
        const auto slotted_wrong = parse_selector_list("::slotted(.label)");
        if (!expect(host.ok && host_sel.ok && host_child.ok && slotted_sel.ok && slotted_wrong.ok,
                    "host and slotted selectors parse") ||
            !expect(!parse_selector_list(":host(.a .b)").ok &&
                        !parse_selector_list("::slotted(> .a)").ok &&
                        !parse_selector_list("::slotted()").ok,
                    "host and slotted arguments must be a single compound selector") ||
            !expect(matches(host.list, boundary, &boundary), ":host matches the boundary root") ||
            !expect(!matches(host.list, child, &boundary), ":host does not match a descendant") ||
            !expect(matches(host_sel.list, boundary, &boundary) &&
                        !matches(parse_selector_list(":host(.absent)").list, boundary, &boundary),
                    ":host(<sel>) matches only when the root matches the argument") ||
            !expect(matches(host_child.list, child, &boundary),
                    ":host composes with a descendant selector") ||
            !expect(
                !matches(host.list, boundary, nullptr) && matches(host.list, boundary),
                ":host needs an explicit host context; the default is the nearest boundary root") ||
            !expect(matches(slotted_sel.list, slotted, &boundary) &&
                        !matches(slotted_wrong.list, slotted, &boundary) &&
                        !matches(slotted_sel.list, child, &boundary) &&
                        !matches(slotted_sel.list, slotted, nullptr),
                    "::slotted(<sel>) matches marked content with the boundary host context") ||
            !expect(specificity(host.list) == specificity(parse_selector_list(":hover").list) &&
                        specificity(host_sel.list) ==
                            specificity(parse_selector_list(".a.b").list) &&
                        specificity(slotted_sel.list) ==
                            specificity(parse_selector_list("span.a").list),
                    ":host / :host(sel) / ::slotted(sel) specificity") ||
            !expect(selector_supported(":host") && selector_supported(":host(.unit)") &&
                        selector_supported("::slotted(.slot)"),
                    "@supports selector() knows host and slotted")) {
            return 23;
        }
    }

    tessera::testing::out() << "selector_match: ok\n";
    return 0;
}
