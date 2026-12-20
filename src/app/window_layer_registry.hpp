// SPDX-License-Identifier: MIT

// The window's OS-compositor layer stack (ADR-146 section 4, landing 5, issue #1854).
//
// The window owns layer lifetime and this is that ownership: a `hal::CompositorLayer` lives in the
// registry only, so erasing the entry destroys the OS object. The stack is also where the frame
// decision meets layers: a dirty visible layer is its own frame cause (`wants_frame`). The driver
// chooses a layer-only frame when the UI target has nothing to present, and presents the dirty
// layers in the seam's deterministic `(z_order, creation sequence)` order; when the UI target also
// presents, the layers come after it. A layer never requests a UI repaint or enters the UI damage
// plan. A settled stack presents nothing, so the idle rule is unchanged. Header-only and
// allocation-quiet after registration: the ordering scratch buffer is reused, so a frame with
// dirty layers does not allocate.

#pragma once

#include "tessera/hal/compositor_layer.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numeric>
#include <utility>
#include <vector>

namespace tessera::app::detail {

class WindowLayerRegistry {
private:
    struct Entry {
        std::unique_ptr<hal::CompositorLayer> layer;
        std::uint64_t sequence = 0;
        bool dirty = false;
    };

    struct CompositorLayerKey {
        std::int32_t z_order = hal::kLayerZUiTarget;
        std::uint64_t sequence = 0;
    };

public:
    WindowLayerRegistry() = default;
    WindowLayerRegistry(const WindowLayerRegistry&) = delete;
    WindowLayerRegistry& operator=(const WindowLayerRegistry&) = delete;

    // Takes ownership of `layer`; returns its id. A new layer starts dirty because its first
    // content has not reached the screen. A null layer is refused.
    [[nodiscard]] hal::LayerId add(std::unique_ptr<hal::CompositorLayer> layer) {
        if (layer == nullptr) {
            return hal::kInvalidLayerId;
        }
        const hal::LayerId id = layer->id();
        layers_.push_back(Entry{std::move(layer), next_sequence_++, true});
        return id;
    }

    // Destroys the layer's OS object through the unique_ptr. False when the id is unknown.
    bool remove(hal::LayerId id) {
        const auto it = find_entry(id);
        if (it == layers_.end()) {
            return false;
        }
        layers_.erase(it);
        return true;
    }

    [[nodiscard]] hal::CompositorLayer* find(hal::LayerId id) noexcept {
        const auto it = find_entry(id);
        return it != layers_.end() ? it->layer.get() : nullptr;
    }

    // Records that the layer's content changed. A hidden layer cannot show a change, so the mark is
    // dropped and no frame is requested; the app marks it again when it becomes visible. True only
    // when the mark was applied to a known, visible layer.
    bool mark_dirty(hal::LayerId id) {
        const auto it = find_entry(id);
        if (it == layers_.end() || !it->layer->desc().visible) {
            return false;
        }
        it->dirty = true;
        return true;
    }

    // True when at least one visible layer has content to present. The driver turns that into a
    // layer-only frame when the UI target has nothing to present, or into the layer pass of a UI
    // frame. It never requests a UI repaint.
    [[nodiscard]] bool wants_frame() const noexcept {
        for (const Entry& entry : layers_) {
            if (entry.dirty && entry.layer->desc().visible) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] std::size_t dirty_count() const noexcept {
        std::size_t count = 0;
        for (const Entry& entry : layers_) {
            count += entry.dirty && entry.layer->desc().visible ? 1U : 0U;
        }
        return count;
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return layers_.size();
    }

    // Presents every dirty visible layer in `(z_order, creation sequence)` order and returns how
    // many presented. A hidden layer's stale mark is cleared without a present. No allocation after
    // the scratch buffer reaches the stack size.
    std::size_t present_dirty() {
        order_.clear();
        for (std::size_t i = 0; i < layers_.size(); ++i) {
            Entry& entry = layers_[i];
            if (!entry.dirty) {
                continue;
            }
            if (!entry.layer->desc().visible) {
                entry.dirty = false;
                continue;
            }
            order_.push_back(i);
        }
        std::sort(order_.begin(), order_.end(), [this](std::size_t a, std::size_t b) {
            const CompositorLayerKey first = key(layers_[a]);
            const CompositorLayerKey second = key(layers_[b]);
            if (first.z_order != second.z_order) {
                return first.z_order < second.z_order;
            }
            return first.sequence < second.sequence;
        });
        std::size_t presented = 0;
        for (const std::size_t index : order_) {
            Entry& entry = layers_[index];
            entry.dirty = false;
            entry.layer->present();
            ++presented;
        }
        return presented;
    }

    // Forwards a device loss to every layer and asks for one frame, which recreates each layer's
    // target lazily in its next present. Never blocks and never touches the device.
    void device_lost() noexcept {
        for (Entry& entry : layers_) {
            entry.layer->device_lost();
            entry.dirty = true;
        }
    }

    // The live layers in deterministic order. Test and diagnostics helper.
    [[nodiscard]] std::vector<hal::LayerId> order() const {
        std::vector<std::size_t> indices(layers_.size());
        std::iota(indices.begin(), indices.end(), std::size_t{0});
        std::sort(indices.begin(), indices.end(), [this](std::size_t a, std::size_t b) {
            const CompositorLayerKey first = key(layers_[a]);
            const CompositorLayerKey second = key(layers_[b]);
            if (first.z_order != second.z_order) {
                return first.z_order < second.z_order;
            }
            return first.sequence < second.sequence;
        });
        std::vector<hal::LayerId> ids;
        ids.reserve(indices.size());
        for (const std::size_t index : indices) {
            ids.push_back(layers_[index].layer->id());
        }
        return ids;
    }

private:
    [[nodiscard]] CompositorLayerKey key(const Entry& entry) const noexcept {
        return CompositorLayerKey{entry.layer->desc().z_order, entry.sequence};
    }

    [[nodiscard]] std::vector<Entry>::iterator find_entry(hal::LayerId id) noexcept {
        return std::find_if(layers_.begin(), layers_.end(),
                            [id](const Entry& entry) { return entry.layer->id() == id; });
    }

    std::vector<Entry> layers_;
    std::vector<std::size_t> order_; // reused present-order scratch
    std::uint64_t next_sequence_ = 1;
};

// The window-owned layer state, kept in one member so `WindowHost::Impl`'s header stays small.
struct WindowLayersState {
    WindowLayerRegistry registry;
    // One `TESSERA_COMPOSITOR_LAYER_UNSUPPORTED` diagnostic per window, not per attempt.
    bool unsupported_reported = false;
};

} // namespace tessera::app::detail
