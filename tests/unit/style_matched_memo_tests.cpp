// SPDX-License-Identifier: MIT
//
// The matched-style memo (docs/design/performance-findings.md 3.4g): nodes that match the same
// rules under the same parent style share one resolve, and the shortcut must never change a result:
// a different parent, an appended sheet or a different rule set all produce what a sheet with no
// memo history produces.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/properties/matched_style_memo.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>
#include <vector>

namespace {

using tessera::ui::style::CompiledStyleSheet;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::MatchedStyleMemo;
using tessera::ui::style::Origin;
using tessera::ui::style::StyleNode;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "style_matched_memo: " << message << "\n";
    }
    return condition;
}

std::string value_of(const ComputedStyle& style, const char* name) {
    const auto value = style.find(name);
    return value != nullptr ? std::string(*value) : std::string("<none>");
}

StyleNode node(const char* tag, std::vector<std::string_view> classes, StyleNode* parent) {
    StyleNode result;
    result.set_tag(tag);
    for (const std::string_view name : classes) {
        result.add_class(name);
    }
    result.parent = parent;
    return result;
}

constexpr const char* kSheet = ".a { color: red; width: 10px } .b { width: 20px }";

} // namespace

int main() {
    bool ok = true;

    {
        CompiledStyleSheet sheet = tessera::ui::style::compile_stylesheet(kSheet);
        StyleNode root = node("div", {}, nullptr);
        const ComputedStyle root_style = sheet.compute(root, nullptr);
        StyleNode first = node("span", {"a"}, &root);
        StyleNode second = node("span", {"a"}, &root);
        StyleNode third = node("span", {"b"}, &root);
        const ComputedStyle one = sheet.compute(first, &root_style);
        const ComputedStyle two = sheet.compute(second, &root_style);
        const ComputedStyle other = sheet.compute(third, &root_style);
        ok &= expect(one.same_entries(two), "siblings matching the same rules share one style");
        ok &= expect(value_of(one, "width") == "10px" && value_of(one, "color") == "rgb(255, 0, 0)",
                     "the memoized style carries the matched declarations");
        ok &= expect(value_of(other, "width") == "20px", "a different rule set is not aliased");

        // A different parent changes what an inherited property resolves to.
        const ComputedStyle blue_parent = [&] {
            CompiledStyleSheet local =
                tessera::ui::style::compile_stylesheet("div { color: blue }");
            return local.compute(root, nullptr);
        }();
        StyleNode plain = node("em", {}, &root);
        const ComputedStyle under_root = sheet.compute(plain, &root_style);
        const ComputedStyle under_blue = sheet.compute(plain, &blue_parent);
        ok &= expect(value_of(under_blue, "color") == "rgb(0, 0, 255)",
                     "the parent style is part of the memo key");
        ok &= expect(value_of(under_root, "color") != "rgb(0, 0, 255)",
                     "the first parent's result is kept");

        // The sheet changes: the next compute must see the new cascade, not the remembered one.
        CompiledStyleSheet extra = tessera::ui::style::compile_stylesheet(".a { color: green }");
        sheet.append_sheet(extra);
        const ComputedStyle after = sheet.compute(first, &root_style);
        ok &= expect(value_of(after, "color") == "rgb(0, 128, 0)",
                     "appending a sheet drops the memo");
    }

    {
        // A typed value inherited across sheets rebases onto the child's tables (or the inline
        // tables): both implicit inheritance and an explicit `inherit`/invalid `var()` keep the
        // parent's meaning even when the two sheets interned different entries at the same index.
        CompiledStyleSheet parent_sheet =
            tessera::ui::style::compile_stylesheet("div { color: blue; }");
        StyleNode root = node("div", {}, nullptr);
        const ComputedStyle parent = parent_sheet.compute(root, nullptr);
        StyleNode plain = node("em", {}, &root);
        CompiledStyleSheet inherit_sheet =
            tessera::ui::style::compile_stylesheet("em { color: inherit; }");
        const ComputedStyle inherited = inherit_sheet.compute(plain, &parent);
        ok &= expect(value_of(inherited, "color") == "rgb(0, 0, 255)",
                     "explicit inherit rebases the parent's typed colour");
        CompiledStyleSheet fallback_sheet =
            tessera::ui::style::compile_stylesheet("em { color: var(--missing); }");
        const ComputedStyle fallback = fallback_sheet.compute(plain, &parent);
        ok &= expect(value_of(fallback, "color") == "rgb(0, 0, 255)",
                     "invalid var() inheriting the parent rebases its typed colour");
    }

    {
        // A copy of the sheet starts with no remembered results and computes the same style.
        CompiledStyleSheet sheet = tessera::ui::style::compile_stylesheet(kSheet);
        StyleNode root = node("div", {}, nullptr);
        StyleNode child = node("span", {"a"}, &root);
        const ComputedStyle root_style = sheet.compute(root, nullptr);
        const ComputedStyle before = sheet.compute(child, &root_style);
        CompiledStyleSheet copy = sheet;
        const ComputedStyle copied = copy.compute(child, &root_style);
        ok &= expect(value_of(copied, "width") == value_of(before, "width"),
                     "a copied sheet resolves the same");
    }

    {
        MatchedStyleMemo memo;
        ok &= expect(memo.find(nullptr, {}) == nullptr && memo.size() == 0, "an empty memo misses");
        MatchedStyleMemo copy = memo;
        ok &= expect(copy.size() == 0, "a copy is empty");
    }

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "style_matched_memo: ok\n";
    return 0;
}
