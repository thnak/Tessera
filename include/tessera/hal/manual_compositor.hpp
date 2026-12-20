// SPDX-License-Identifier: MIT

// The deterministic fake `hal::Compositor` (ADR-146 section 4, landing 5, issue #1854). It owns no
// OS object: every create/update/present call is recorded in order, and the layer store exposes the
// same deterministic z-order the real backends must produce, so the seam, the window-side registry
// and their tests can be held to one contract on any host.
//
// Like `ManualPlatform`, this is the oracle the real compositors are compared against. Layers must
// outlive nothing: the platform (and therefore the compositor) outlives every window, so a layer's
// destructor always records its Destroy into a live compositor.

#pragma once

#include "tessera/hal/compositor_layer.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace tessera::hal {

enum class LayerCallKind : std::uint8_t {
    Create,
    Destroy,
    Resize,
    SetVisible,
    SetOpacity,
    SetTransform,
    SetZOrder,
    SetHitTest,
    Present,
    // A `present()` on a hidden layer: recorded so a test can prove the caller asked, but it is not
    // a presentation.
    PresentSkippedHidden,
    DeviceLost,
    Recreate,
};

// One recorded call. `integer` carries z-order, visibility and hit-test values; `first`/`second`
// carry an extent's height or a transform's second component. Unused fields stay zero, so the
// recorded stream is deterministic.
struct LayerCall {
    LayerCallKind kind = LayerCallKind::Create;
    LayerId layer{};
    std::int32_t integer = 0;
    float first = 0.0f;
    float second = 0.0f;
};

// A snapshot of one live layer. `desc` is the last applied description.
struct ManualLayerState {
    LayerId id{};
    CompositorLayerDesc desc{};
    std::uint64_t sequence = 0;
    std::uint32_t present_count = 0;
    std::uint32_t recreate_count = 0;
    bool needs_recreate = false;
};

class ManualCompositor final : public Compositor {
public:
    ManualCompositor();
    ~ManualCompositor() override;

    [[nodiscard]] std::expected<std::unique_ptr<CompositorLayer>, CompositorError>
    create_layer(Window& parent, const CompositorLayerDesc& desc) override;

    // --- recording ---
    [[nodiscard]] std::span<const LayerCall> calls() const noexcept;
    void clear_calls() noexcept;

    // --- the layer store ---
    // The live layers in the seam's deterministic order: `(z_order, creation_sequence)` ascending.
    [[nodiscard]] std::vector<LayerId> order() const;
    [[nodiscard]] std::vector<ManualLayerState> layers() const;
    [[nodiscard]] const ManualLayerState* find(LayerId id) const noexcept;
    [[nodiscard]] std::size_t layer_count() const noexcept;

    [[nodiscard]] std::uint32_t create_count() const noexcept {
        return create_count_;
    }
    [[nodiscard]] std::uint32_t destroy_count() const noexcept {
        return destroy_count_;
    }
    [[nodiscard]] std::uint32_t present_count() const noexcept {
        return present_count_;
    }
    [[nodiscard]] std::uint32_t recreate_count() const noexcept {
        return recreate_count_;
    }

    // A full table refuses creation with `OutOfLayers`; the default is a bounded 16.
    void set_max_layers(std::size_t max_layers) noexcept {
        max_layers_ = max_layers;
    }

private:
    friend class ManualCompositorLayer;

    struct Entry {
        ManualLayerState state{};
        // Address the fake hands out as the layer's native presentation handle; stable for the
        // entry's lifetime and never dereferenced.
        std::uint8_t token = 0;
    };

    void record(LayerCall call) noexcept;
    void on_destroy(const Entry& entry) noexcept;

    std::vector<std::unique_ptr<Entry>> entries_;
    std::vector<LayerCall> calls_;
    std::size_t max_layers_ = 16;
    std::uint64_t next_id_ = 1;
    std::uint64_t next_sequence_ = 1;
    std::uint32_t create_count_ = 0;
    std::uint32_t destroy_count_ = 0;
    std::uint32_t present_count_ = 0;
    std::uint32_t recreate_count_ = 0;
};

} // namespace tessera::hal
