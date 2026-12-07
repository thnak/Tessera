// SPDX-License-Identifier: MIT
//
// Item-key-aware locators for a scene with realized list items (issue #1241). A list item is
// identified by `(UiId, ItemKey)` (automation-ids-v1 section 1): every realized row of a `.map`
// template has nodes with the same `automation_id`, so `TestApp::find(id)` returns row 0 every
// time. These free functions take the item key too, so a test can address one row.
//
// They are free functions rather than `TestApp` members because `test_app.hpp` and
// `test_app.cpp` are at the 500-line budget; a caller passes the app's `root()`, and the walk is
// the same rendered-only preorder walk `TestApp::find` uses. An item's `item_key` is carried only
// on the item root; every node below it inherits the key down its subtree, which is the shape the
// automation snapshot's `(ui_id, item_key)` pair models.

#pragma once

#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::testing {

// The first rendered node (preorder) inside the item whose data key is `item_key` that carries
// `automation_id`, or nullptr. A node matches when the nearest enclosing item key (its own or an
// ancestor's) equals `item_key`.
[[nodiscard]] ui::Node* find_in_item(ui::Node& root, std::uint64_t automation_id,
                                     std::uint64_t item_key);
[[nodiscard]] const ui::Node* find_in_item(const ui::Node& root, std::uint64_t automation_id,
                                           std::uint64_t item_key);

// How many rendered nodes carry `automation_id` inside the item whose key is `item_key`.
[[nodiscard]] std::size_t count_in_item(const ui::Node& root, std::uint64_t automation_id,
                                        std::uint64_t item_key);

} // namespace tessera::testing
