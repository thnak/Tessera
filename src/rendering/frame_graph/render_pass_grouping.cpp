// SPDX-License-Identifier: MIT
//
// Render-pass grouping (ADR-146, issue #1854): consecutive Graphics passes that write the same
// single color attachment and need no intervening transition merge into one executor-managed
// render pass. Kept beside the compiler so compiled_frame_graph.cpp stays within the file limit.

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"

#include <cstdint>

namespace tessera::rendering::frame_graph {

void CompiledFrameGraph::derive_render_passes() noexcept {
    render_passes_.clear();
    for (std::size_t index = 0; index < passes_.size(); ++index) {
        CompiledPass& pass = passes_[index];
        pass.render_pass = kInvalidFrameGraphIndex;
        if (pass.kind != PassKind::Graphics || pass.self_managed) {
            continue;
        }
        ResourceId attachment{};
        bool has_color = false;
        bool eligible = true;
        for (std::uint32_t i = 0; i < pass.write_count; ++i) {
            const ResourceAccess& write = writes_[pass.write_offset + i];
            if (write.state == ResourceState::ColorAttachment) {
                if (has_color) {
                    eligible = false;
                    break;
                }
                has_color = true;
                attachment = write.resource;
            } else if (write.state == ResourceState::DepthAttachment) {
                eligible = false;
                break;
            }
        }
        if (!eligible || !has_color) {
            continue;
        }
        const ResourceKind kind = resources_[attachment.index].kind;
        if (kind != ResourceKind::RenderTarget && kind != ResourceKind::PresentTarget) {
            continue;
        }
        if (!render_passes_.empty()) {
            RenderPassGroup& open = render_passes_.back();
            if (open.first_pass + open.pass_count == index && open.attachment == attachment &&
                pass.transition_count == 0) {
                pass.render_pass = static_cast<std::uint32_t>(render_passes_.size() - 1);
                ++open.pass_count;
                continue;
            }
        }
        pass.render_pass = static_cast<std::uint32_t>(render_passes_.size());
        render_passes_.push_back(RenderPassGroup{static_cast<std::uint32_t>(index), 1, attachment});
    }
}

} // namespace tessera::rendering::frame_graph
