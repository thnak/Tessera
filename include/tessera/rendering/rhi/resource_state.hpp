// SPDX-License-Identifier: MIT
//
// Abstract resource states for the frame graph's transition seam (RHI 1.31, ADR-146, issue #1854).
// The graph derives these states and their order; backends lower them to native barriers. No
// backend layout or API enum appears here.

#pragma once

#include <cstdint>
#include <stdexcept>

namespace tessera::rendering::rhi {

class Buffer;
class ExternalTexture;
class RenderTarget;
class Texture;

// One abstract usage state of a resource. The values mirror the frame graph's states; the RHI owns
// the lowering, never the pass ordering or lifetimes.
enum class ResourceState : std::uint8_t {
    Undefined,
    ShaderRead,
    ColorAttachment,
    DepthAttachment,
    TransferSrc,
    TransferDst,
    StorageRead,
    StorageWrite,
    Present,
};

// One batched state transition for one resource. Exactly one of `target`, `texture`, `buffer` or
// `external` is non-null. An external texture (RHI 1.37) can only become `ShaderRead`: the entry
// declares that the list samples it (`CommandList::use_external_texture`). `before` is the state
// the caller last left the resource in (Undefined for a fresh resource); `after` is the required
// state and must not be Undefined. A transition with before == after is a legal no-op.
struct ResourceStateTransition {
    const RenderTarget* target = nullptr;
    const Texture* texture = nullptr;
    const Buffer* buffer = nullptr;
    ResourceState before = ResourceState::Undefined;
    ResourceState after = ResourceState::Undefined;
    const ExternalTexture* external = nullptr;
};

// Validates one transition's shape and states. `target_presentable` is whether a RenderTarget
// transition's resource is a presentable (swapchain) image; Present states are legal only then.
// Throws std::invalid_argument on a violation, matching the RHI's validation convention.
inline void validate_resource_state_transition(const ResourceStateTransition& transition,
                                               bool target_presentable) {
    const int resources =
        (transition.target != nullptr ? 1 : 0) + (transition.texture != nullptr ? 1 : 0) +
        (transition.buffer != nullptr ? 1 : 0) + (transition.external != nullptr ? 1 : 0);
    if (resources != 1) {
        throw std::invalid_argument(
            "transition_resources: a transition must name exactly one resource");
    }
    const auto valid_state = [](ResourceState state) {
        switch (state) {
        case ResourceState::Undefined:
        case ResourceState::ShaderRead:
        case ResourceState::ColorAttachment:
        case ResourceState::DepthAttachment:
        case ResourceState::TransferSrc:
        case ResourceState::TransferDst:
        case ResourceState::StorageRead:
        case ResourceState::StorageWrite:
        case ResourceState::Present:
            return true;
        }
        return false;
    };
    if (!valid_state(transition.before) || !valid_state(transition.after)) {
        throw std::invalid_argument("transition_resources: an unknown resource state");
    }
    if (transition.after == ResourceState::Undefined) {
        throw std::invalid_argument("transition_resources: the after state must be defined");
    }
    if (transition.external != nullptr && ((transition.before != ResourceState::Undefined &&
                                            transition.before != ResourceState::ShaderRead) ||
                                           transition.after != ResourceState::ShaderRead)) {
        throw std::invalid_argument("transition_resources: an external texture is sampled only");
    }
    const auto attachment_or_present = [](ResourceState state) {
        return state == ResourceState::ColorAttachment || state == ResourceState::DepthAttachment ||
               state == ResourceState::Present;
    };
    if (transition.texture != nullptr &&
        (attachment_or_present(transition.before) || attachment_or_present(transition.after))) {
        throw std::invalid_argument(
            "transition_resources: a Texture has no attachment or present state");
    }
    if (transition.buffer != nullptr &&
        (attachment_or_present(transition.before) || attachment_or_present(transition.after))) {
        throw std::invalid_argument(
            "transition_resources: a Buffer has no attachment or present state");
    }
    if (transition.target != nullptr && !target_presentable &&
        (transition.before == ResourceState::Present ||
         transition.after == ResourceState::Present)) {
        throw std::invalid_argument(
            "transition_resources: a Present state needs a presentable target");
    }
}

} // namespace tessera::rendering::rhi
