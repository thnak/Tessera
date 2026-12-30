// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <vector>

// Scrolling of a running app (a session with a host): what a rebuild would otherwise lose, and the
// content size of the virtual lists such a session builds whole.
namespace tessera::compiler::codegen::cli {

struct KeptScroll {
    std::uint64_t automation_id = 0;
    float x = 0.0F;
    float y = 0.0F;
};

// The containers under `root` that are scrolled away from their start.
[[nodiscard]] std::vector<KeptScroll> scroll_offsets(const ui::Node& root);
// A whole-built list scrolls its rows; layout sizes only a `Scroll` element's content itself.
void size_whole_lists(ui::Node& root);
// Puts the offsets back on the nodes with the same ids, clamped to their new content.
void restore_scroll_offsets(ui::Node& root, const std::vector<KeptScroll>& kept);

} // namespace tessera::compiler::codegen::cli
