// SPDX-License-Identifier: MIT
//
// Terse builders for the layout parity corpus. A node's id is 0 until `finish_ids` numbers the tree
// in pre-order (never by evaluation order of a nested call, which differs between compilers), so a
// case whose ids must survive edits passes explicit ids.

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace tessera::layout_parity {

using Props = std::initializer_list<std::pair<const char*, const char*>>;

[[nodiscard]] inline ui::style::ComputedStyle make_style(Props values) {
    ui::style::ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

[[nodiscard]] inline ui::layout::LayoutInput
box(Props values, std::vector<ui::layout::LayoutInput> children = {}, std::uint64_t id = 0) {
    ui::layout::LayoutInput result;
    result.id = id;
    result.style = make_style(values);
    result.children = std::move(children);
    return result;
}

[[nodiscard]] inline ui::layout::LayoutInput text(Props values, std::string content,
                                                  bool wrap = false, std::uint64_t id = 0) {
    ui::layout::LayoutInput result;
    result.id = id;
    result.style = make_style(values);
    result.set_text(std::move(content));
    result.set_text_wrap(wrap);
    return result;
}

// A fixed-size flex item.
[[nodiscard]] inline ui::layout::LayoutInput sized(const char* width, const char* height) {
    return box({{"width", width}, {"height", height}});
}

// Numbers every node whose id is 0 in pre-order, starting at 1, skipping ids already in use by an
// explicit one. Returns `root` for chaining.
ui::layout::LayoutInput finish_ids(ui::layout::LayoutInput root);

} // namespace tessera::layout_parity
