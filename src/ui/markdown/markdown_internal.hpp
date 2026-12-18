// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/markdown/document.hpp"
#include "tessera/ui/markdown/parser.hpp"
#include "tessera/ui/paint/image_load.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {
struct Event;
}

namespace tessera::ui::markdown::detail {

// One clickable link span context: the owning binding's notify callback plus the destination URL.
// The context pointer is stored in the span node's event binding and lives in the binding's target
// table until the old document's nodes are destroyed on a rebuild.
struct LinkTarget {
    void* owner = nullptr;
    void (*notify)(void*, const std::string& url) = nullptr;
    std::string url;
};

void markdown_link_click_handler(void* context, const ui::Event& event);

// State shared by the block and inline renderers for one build. It borrows the binding's storage.
struct RenderContext {
    ui::Node* host = nullptr;
    Document* document = nullptr;
    std::vector<std::unique_ptr<LinkTarget>>* link_targets = nullptr;
    std::vector<std::unique_ptr<paint::ImageLoadTracker>>* image_trackers = nullptr;
    void* link_owner = nullptr;
    void (*link_notify)(void*, const std::string& url) = nullptr;
    std::size_t* image_load_count = nullptr;
    std::size_t* image_error_count = nullptr;
    int block_depth = 0;
};

// Runtime-created node id range, below the overlay host (`1 << 62`) and live capsule (`1 << 61`)
// bands and above generated ids. One counter per process keeps ids unique across every binding.
[[nodiscard]] ui::NodeId next_markdown_node_id() noexcept;

// Renders the current Document under context.host. Emits blocks in source order and replaces no
// children (the binding detached the previous build first).
void render_document(RenderContext& context);

// Inline-run rendering entry used by paragraph, heading and table-cell renderers.
void render_inlines_into(RenderContext& context, ui::Node& parent,
                         const std::vector<Inline>& inlines, std::string_view text_class,
                         bool mark_paragraph);

} // namespace tessera::ui::markdown::detail
