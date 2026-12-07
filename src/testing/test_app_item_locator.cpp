// SPDX-License-Identifier: MIT
//
// The item-key-aware walk behind `include/tessera/testing/item_locator.hpp` (issue #1241).

#include "tessera/testing/item_locator.hpp"

#include <optional>

namespace tessera::testing {
namespace {

namespace ui = tessera::ui;

// How deep the walk recurses before it stops, matching the automation snapshot's cap so the two
// walks give the same answer on a pathological tree.
constexpr std::size_t kMaxDepth = 256;

const ui::Node* find_walk(const ui::Node& node, std::uint64_t automation_id, std::uint64_t item_key,
                          std::optional<std::uint64_t> enclosing, std::size_t depth) {
    if (depth > kMaxDepth || !node.rendered()) {
        return nullptr;
    }
    if (const std::optional<std::uint64_t> own = node.item_key(); own.has_value()) {
        enclosing = own;
    }
    if (enclosing == item_key && node.automation_id() == automation_id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found =
                find_walk(*child, automation_id, item_key, enclosing, depth + 1);
            found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

void count_walk(const ui::Node& node, std::uint64_t automation_id, std::uint64_t item_key,
                std::optional<std::uint64_t> enclosing, std::size_t depth, std::size_t& count) {
    if (depth > kMaxDepth || !node.rendered()) {
        return;
    }
    if (const std::optional<std::uint64_t> own = node.item_key(); own.has_value()) {
        enclosing = own;
    }
    if (enclosing == item_key && node.automation_id() == automation_id) {
        ++count;
    }
    for (const auto& child : node.children()) {
        count_walk(*child, automation_id, item_key, enclosing, depth + 1, count);
    }
}

} // namespace

const ui::Node* find_in_item(const ui::Node& root, std::uint64_t automation_id,
                             std::uint64_t item_key) {
    return find_walk(root, automation_id, item_key, std::nullopt, 0);
}

ui::Node* find_in_item(ui::Node& root, std::uint64_t automation_id, std::uint64_t item_key) {
    return const_cast<ui::Node*>(
        find_in_item(static_cast<const ui::Node&>(root), automation_id, item_key));
}

std::size_t count_in_item(const ui::Node& root, std::uint64_t automation_id,
                          std::uint64_t item_key) {
    std::size_t count = 0;
    count_walk(root, automation_id, item_key, std::nullopt, 0, count);
    return count;
}

} // namespace tessera::testing
