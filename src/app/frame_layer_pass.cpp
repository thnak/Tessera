// SPDX-License-Identifier: MIT

#include "frame_layer_pass.hpp"

namespace tessera::app::detail {

void frame_layer_pass_entry(void* user, const fg::FrameGraphPassContext& context) {
    auto* state = static_cast<FrameLayerPassState*>(user);
    if (state == nullptr || state->hook == nullptr || state->hook->record == nullptr ||
        state->device == nullptr || state->target == nullptr || context.commands == nullptr) {
        return;
    }
    const FrameLayerContext frame{*state->device,   *context.commands,  *state->target,
                                  state->presented, state->clear_color, state->partial,
                                  state->damage};
    state->hook->record(state->hook->user, frame);
}

std::expected<fg::PassId, fg::FrameGraphError> add_frame_layer_pass(fg::FrameGraph& builder,
                                                                    FrameLayerPassState& state,
                                                                    std::string_view name,
                                                                    fg::ResourceId paint_resource) {
    if (state.hook == nullptr || !state.hook->active()) {
        return fg::PassId{};
    }
    const fg::ResourceState state_after_write = state.hook->usage == FrameLayerUsage::TransferWrite
                                                    ? fg::ResourceState::TransferDst
                                                    : fg::ResourceState::ColorAttachment;
    const fg::ResourceAccess writes[]{fg::ResourceAccess{paint_resource, state_after_write}};
    fg::PassDesc pass;
    // `self_managed`: the hook opens and closes its own RHI render pass (or records transfer
    // commands) around the frame target, exactly like the paint and compose passes. `side_effect`:
    // the pass is observable outside the graph, so it is a compile root even with no reader.
    pass.kind = fg::PassKind::Graphics;
    pass.self_managed = true;
    pass.side_effect = true;
    pass.name = name;
    pass.writes = writes;
    pass.record = &frame_layer_pass_entry;
    pass.user = &state;
    return builder.add_pass(pass);
}

} // namespace tessera::app::detail
