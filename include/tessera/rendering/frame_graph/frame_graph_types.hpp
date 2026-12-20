// SPDX-License-Identifier: MIT
//
// Value types of the frame graph above the RHI (ADR-146, issue #1854). The graph knows passes,
// resources, states and lifetimes; it never names a GPU API object or a backend header.

#pragma once

#include "tessera/rendering/rhi/types.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace tessera::rendering::frame_graph {

namespace rhi = tessera::rendering::rhi;

inline constexpr std::uint32_t kInvalidFrameGraphIndex = ~0U;

// Capability bits a CompileDesc key carries: a plan compiled without the bit never schedules work
// that needs it.
inline constexpr std::uint32_t kCapabilityAsyncCompute = 1U << 0;
inline constexpr std::uint32_t kCapabilityMemoryAliasing = 1U << 1;

struct ResourceId {
    std::uint32_t index = kInvalidFrameGraphIndex;

    [[nodiscard]] constexpr bool valid() const noexcept {
        return index != kInvalidFrameGraphIndex;
    }
    constexpr bool operator==(const ResourceId&) const noexcept = default;
};

struct PassId {
    std::uint32_t index = kInvalidFrameGraphIndex;

    [[nodiscard]] constexpr bool valid() const noexcept {
        return index != kInvalidFrameGraphIndex;
    }
    constexpr bool operator==(const PassId&) const noexcept = default;
};

enum class ResourceKind : std::uint8_t {
    Texture,
    RenderTarget,
    Buffer,
    ExternalTexture,
    PresentTarget,
};

enum class ResourceLifetime : std::uint8_t {
    Transient,
    Persistent,
    Imported,
};

enum class PassKind : std::uint8_t {
    Graphics,
    Compute,
    Transfer,
    Present,
    Custom,
};

enum class Queue : std::uint8_t {
    Graphics,
    Compute,
    Transfer,
};

// Abstract usage states the graph derives transitions between; the RHI lowers them to native
// barriers. The list deliberately has no layout or API-specific value.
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

enum class FrameGraphErrorCode : std::uint8_t {
    None = 0,
    InvalidResourceDesc,
    InvalidPassDesc,
    UnknownResource,
    UnknownPass,
    DuplicateAccess,
    ConflictingAccess,
    InvalidDependency,
    MissingRecord,
    CapacityExceeded,
    DependencyCycle,
    UnsupportedQueue,
};

struct FrameGraphError {
    FrameGraphErrorCode code = FrameGraphErrorCode::None;
    PassId pass{};
    ResourceId resource{};
};

// Capacities reserved once by the builder, the plan and the workspace; declaring, compiling and
// recording a frame never allocates after construction.
struct FrameGraphLimits {
    std::size_t max_resources = 0;
    std::size_t max_passes = 0;
    std::size_t max_accesses = 0;
    std::size_t max_dependencies = 0;
    std::size_t max_edges = 0;
    std::size_t max_transitions = 0;
};

struct ResourceDesc {
    ResourceKind kind = ResourceKind::RenderTarget;
    ResourceLifetime lifetime = ResourceLifetime::Transient;
    rhi::Extent2D extent{};
    rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    std::uint32_t sample_count = 1;
    std::uint32_t byte_size = 0; // Buffers only.
    // State the resource is in before the first pass (Undefined for a fresh transient) and the
    // state the plan transitions it to after the last pass (Undefined = leave as used).
    ResourceState initial_state = ResourceState::Undefined;
    ResourceState final_state = ResourceState::Undefined;
    // Writing this resource is observable outside the graph (e.g. a persistent target kept across
    // frames or an imported image), so a pass that writes it is a compile root.
    bool side_effect = false;
};

struct ResourceAccess {
    ResourceId resource{};
    ResourceState state = ResourceState::ShaderRead;

    constexpr bool operator==(const ResourceAccess&) const noexcept = default;
};

// One abstract resource-state transition derived by the compiler. Backends lower it to native
// image/buffer barriers; the graph never names a layout or API primitive.
struct ResourceTransition {
    ResourceId resource{};
    ResourceState before = ResourceState::Undefined;
    ResourceState after = ResourceState::Undefined;

    constexpr bool operator==(const ResourceTransition&) const noexcept = default;
};

// Lifetime and planned storage of one transient resource over the ordered plan. `first_pass` and
// `last_pass` are inclusive indices into CompiledFrameGraph::passes(). `pool_slot` identifies the
// reusable bucket slot (two resources with the same descriptor and disjoint lifetimes share it);
// `alias_group` is a memory-aliasing group when the plan was compiled with
// kCapabilityMemoryAliasing, else kInvalidFrameGraphIndex.
struct TransientAllocation {
    ResourceId resource{};
    std::uint32_t first_pass = 0;
    std::uint32_t last_pass = 0;
    std::uint32_t pool_slot = 0;
    std::uint32_t alias_group = kInvalidFrameGraphIndex;
};

// One executor-managed render pass group: consecutive Graphics passes in
// CompiledFrameGraph::passes() sharing one color attachment and requiring no intervening
// transition. `first_pass` and `pass_count` index the compiled pass span; `attachment` is the color
// target the executor binds.
struct RenderPassGroup {
    std::uint32_t first_pass = 0;
    std::uint32_t pass_count = 0;
    ResourceId attachment{};

    constexpr bool operator==(const RenderPassGroup&) const noexcept = default;
};

// Called once per live pass by an executor; context is defined in frame_graph_executor.hpp.
struct FrameGraphPassContext;
using FrameGraphPassRecord = void (*)(void* user, const FrameGraphPassContext& context);

// A pass declaration. Spans are copied into the builder's reserved storage by add_pass, so the
// caller's temporary arrays need not outlive the call; `name` is borrowed and must outlive the
// graph.
struct PassDesc {
    PassKind kind = PassKind::Graphics;
    Queue queue = Queue::Graphics;
    std::string_view name;
    bool side_effect = false;
    // True when the pass callback records its own RHI render pass/commands (e.g. the batched 2D
    // renderer or a view-transition composer). The executor never wraps such a pass in a managed
    // RenderPassGroup even when it is a Graphics pass with one color attachment.
    bool self_managed = false;
    std::span<const ResourceAccess> reads{};
    std::span<const ResourceAccess> writes{};
    std::span<const PassId> depends_on{};
    FrameGraphPassRecord record = nullptr;
    void* user = nullptr;
};

struct PassView {
    PassKind kind = PassKind::Graphics;
    Queue queue = Queue::Graphics;
    std::string_view name;
    bool side_effect = false;
    bool self_managed = false;
    std::span<const ResourceAccess> reads{};
    std::span<const ResourceAccess> writes{};
    std::span<const PassId> depends_on{};
    FrameGraphPassRecord record = nullptr;
    void* user = nullptr;
};

// Cache key of a compiled plan: the shape only changes when one of these inputs changes. The
// caller owns the identity: a new graph shape or device/swapchain generation changes it.
struct CompileKey {
    rhi::Extent2D extent{};
    // Extent of the pass target when it differs from `extent` (offscreen, adaptive-scale or MSAA
    // configurations). Zero means "same as extent". Both are compared: a render-scale change
    // alters the declared target resources, so it must invalidate a cached plan.
    rhi::Extent2D target_extent{};
    rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    std::uint32_t sample_count = 1;
    std::uint32_t capabilities = 0;  // kCapability* bits
    std::uint32_t configuration = 0; // caller's configuration id
    std::uint32_t damage_class = 0;
    std::uint32_t generation = 0;

    constexpr bool operator==(const CompileKey& other) const noexcept {
        return extent.width == other.extent.width && extent.height == other.extent.height &&
               target_extent.width == other.target_extent.width &&
               target_extent.height == other.target_extent.height && format == other.format &&
               sample_count == other.sample_count && capabilities == other.capabilities &&
               configuration == other.configuration && damage_class == other.damage_class &&
               generation == other.generation;
    }
};

struct CompileDesc {
    CompileKey key{};
};

[[nodiscard]] constexpr bool valid_sample_count(std::uint32_t sample_count) {
    return rhi::is_supported_sample_count(sample_count);
}

} // namespace tessera::rendering::frame_graph
