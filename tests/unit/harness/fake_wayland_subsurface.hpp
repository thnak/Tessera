// SPDX-License-Identifier: MIT
//
// The `wl_subcompositor` half of the in-process fake compositor: it records the layer protocol a
// real client sends (creation, position, sync mode, stack placement, input/opaque regions and
// buffer/null-buffer commits), so the Wayland layer backing is tested deterministically with no
// panel and no session (ADR-146 section 7, issue #1854).
//
// libwayland-server runs on the fake compositor's own thread; every field below is read and
// written under one mutex. The test thread never touches a wl_resource, only the snapshots.

#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <wayland-server.h>

namespace fake_wayland {

// A region's accumulated rectangle count. Enough to tell the empty input region (zero rectangles)
// from a full one; the layer backend never subtracts.
struct FakeRegionState {
    std::int32_t rects = 0;
};

[[nodiscard]] inline std::int32_t fake_region_rects(wl_resource* region) noexcept {
    if (region == nullptr) {
        return 0;
    }
    auto* state = static_cast<FakeRegionState*>(wl_resource_get_user_data(region));
    return state != nullptr ? state->rects : 0;
}

enum class FakeLayerPlacement : std::uint8_t {
    None,
    BelowParent,
    AboveParent,
    AboveLayer,
    BelowLayer,
};

struct FakeLayerSnapshot {
    std::size_t index = 0;
    std::int32_t position_x = 0;
    std::int32_t position_y = 0;
    bool synchronous = true;
    std::uint64_t commits = 0;
    std::uint64_t attach_commits = 0;
    std::uint64_t null_buffer_commits = 0;
    bool has_input_region = false;
    bool input_region_empty = false;
    bool has_opaque_region = false;
    std::int32_t opaque_rects = 0;
    FakeLayerPlacement placement = FakeLayerPlacement::None;
    // The sibling index for AboveLayer/BelowLayer; nullopt-like SIZE_MAX otherwise.
    std::size_t placement_target = static_cast<std::size_t>(-1);
};

class FakeLayerRecorder {
public:
    FakeLayerRecorder() = default;
    FakeLayerRecorder(const FakeLayerRecorder&) = delete;
    FakeLayerRecorder& operator=(const FakeLayerRecorder&) = delete;
    ~FakeLayerRecorder() = default;

    // Advertises wl_subcompositor on the display. Call once, before any client connects.
    void advertise(wl_display* display) {
        if (display == nullptr) {
            return;
        }
        global_ = wl_global_create(display, &wl_subcompositor_interface, 1, this,
                                   &FakeLayerRecorder::bind);
    }

    // --- recorded by the fake compositor's wl_surface implementation -----------------------------
    void on_commit(wl_resource* surface, bool had_attach, bool attach_null) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        FakeLayer* layer = find_locked(surface);
        if (layer == nullptr) {
            return;
        }
        ++layer->commits;
        if (had_attach) {
            ++layer->attach_commits;
            if (attach_null) {
                ++layer->null_buffer_commits;
            }
        }
    }
    void on_input_region(wl_resource* surface, bool has_region, bool empty) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        FakeLayer* layer = find_locked(surface);
        if (layer == nullptr) {
            return;
        }
        layer->has_input_region = has_region;
        layer->input_region_empty = empty;
    }
    void on_opaque_region(wl_resource* surface, bool has_region, std::int32_t rects) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        FakeLayer* layer = find_locked(surface);
        if (layer == nullptr) {
            return;
        }
        layer->has_opaque_region = has_region;
        layer->opaque_rects = rects;
    }

    [[nodiscard]] std::vector<FakeLayerSnapshot> snapshot() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<FakeLayerSnapshot> out;
        out.reserve(layers_.size());
        for (std::size_t index = 0; index < layers_.size(); ++index) {
            const FakeLayer& layer = layers_[index];
            FakeLayerSnapshot snap;
            snap.index = index;
            snap.position_x = layer.x;
            snap.position_y = layer.y;
            snap.synchronous = layer.synchronous;
            snap.commits = layer.commits;
            snap.attach_commits = layer.attach_commits;
            snap.null_buffer_commits = layer.null_buffer_commits;
            snap.has_input_region = layer.has_input_region;
            snap.input_region_empty = layer.input_region_empty;
            snap.has_opaque_region = layer.has_opaque_region;
            snap.opaque_rects = layer.opaque_rects;
            snap.placement = layer.placement;
            if (layer.placement == FakeLayerPlacement::AboveLayer ||
                layer.placement == FakeLayerPlacement::BelowLayer) {
                snap.placement_target = index_of_locked(layer.placement_target);
            }
            out.push_back(snap);
        }
        return out;
    }

    [[nodiscard]] std::size_t layer_count() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return layers_.size();
    }

private:
    struct FakeLayer {
        wl_resource* surface = nullptr;
        wl_resource* parent = nullptr;
        std::int32_t x = 0;
        std::int32_t y = 0;
        bool synchronous = true;
        std::uint64_t commits = 0;
        std::uint64_t attach_commits = 0;
        std::uint64_t null_buffer_commits = 0;
        bool has_input_region = false;
        bool input_region_empty = false;
        bool has_opaque_region = false;
        std::int32_t opaque_rects = 0;
        FakeLayerPlacement placement = FakeLayerPlacement::None;
        wl_resource* placement_target = nullptr;
    };

    struct SubsurfaceData {
        FakeLayerRecorder* recorder = nullptr;
        wl_resource* surface = nullptr;
    };

    static void bind(wl_client* client, void* data, std::uint32_t version, std::uint32_t id) {
        auto* self = static_cast<FakeLayerRecorder*>(data);
        wl_resource* resource =
            wl_resource_create(client, &wl_subcompositor_interface, static_cast<int>(version), id);
        static const struct wl_subcompositor_interface kImpl = {
            &FakeLayerRecorder::destroy_subsurface, &FakeLayerRecorder::get_subsurface};
        wl_resource_set_implementation(resource, &kImpl, self, nullptr);
    }

    static void destroy_subsurface(wl_client*, wl_resource* resource) {
        // The standard destroy request removes the resource; the destroy callback below erases the
        // record. `wl_resource_destroy` is the documented path.
        wl_resource_destroy(resource);
    }

    static void get_subsurface(wl_client* client, wl_resource* subcompositor, std::uint32_t id,
                               wl_resource* surface, wl_resource* parent) {
        auto* self = static_cast<FakeLayerRecorder*>(wl_resource_get_user_data(subcompositor));
        if (self == nullptr || surface == nullptr) {
            return;
        }
        self->add(surface, parent);
        auto* data = new SubsurfaceData{self, surface};
        wl_resource* resource = wl_resource_create(client, &wl_subsurface_interface,
                                                   wl_resource_get_version(subcompositor), id);
        static const struct wl_subsurface_interface kImpl = {
            &FakeLayerRecorder::destroy_resource, &FakeLayerRecorder::set_position,
            &FakeLayerRecorder::place_above,      &FakeLayerRecorder::place_below,
            &FakeLayerRecorder::set_sync,         &FakeLayerRecorder::set_desync};
        wl_resource_set_implementation(resource, &kImpl, data, [](wl_resource* resource) {
            auto* gone = static_cast<SubsurfaceData*>(wl_resource_get_user_data(resource));
            if (gone != nullptr && gone->recorder != nullptr) {
                gone->recorder->remove(gone->surface);
            }
            delete gone;
        });
    }

    static void destroy_resource(wl_client*, wl_resource* resource) {
        wl_resource_destroy(resource);
    }

    static void set_position(wl_client*, wl_resource* resource, std::int32_t x, std::int32_t y) {
        auto* data = static_cast<SubsurfaceData*>(wl_resource_get_user_data(resource));
        if (data == nullptr || data->recorder == nullptr) {
            return;
        }
        std::lock_guard<std::mutex> lock(data->recorder->mutex_);
        FakeLayer* layer = data->recorder->find_locked(data->surface);
        if (layer != nullptr) {
            layer->x = x;
            layer->y = y;
        }
    }

    static void place_above(wl_client*, wl_resource* resource, wl_resource* sibling) {
        record_placement(resource, sibling, FakeLayerPlacement::AboveLayer,
                         FakeLayerPlacement::AboveParent);
    }
    static void place_below(wl_client*, wl_resource* resource, wl_resource* sibling) {
        record_placement(resource, sibling, FakeLayerPlacement::BelowLayer,
                         FakeLayerPlacement::BelowParent);
    }
    static void set_sync(wl_client*, wl_resource* resource) {
        set_synchronous(resource, true);
    }
    static void set_desync(wl_client*, wl_resource* resource) {
        set_synchronous(resource, false);
    }

    static void record_placement(wl_resource* resource, wl_resource* target,
                                 FakeLayerPlacement sibling_kind, FakeLayerPlacement parent_kind) {
        auto* data = static_cast<SubsurfaceData*>(wl_resource_get_user_data(resource));
        if (data == nullptr || data->recorder == nullptr) {
            return;
        }
        std::lock_guard<std::mutex> lock(data->recorder->mutex_);
        FakeLayer* layer = data->recorder->find_locked(data->surface);
        if (layer == nullptr) {
            return;
        }
        if (target == layer->parent) {
            layer->placement = parent_kind;
            layer->placement_target = nullptr;
        } else {
            layer->placement = sibling_kind;
            layer->placement_target = target;
        }
    }

    static void set_synchronous(wl_resource* resource, bool synchronous) {
        auto* data = static_cast<SubsurfaceData*>(wl_resource_get_user_data(resource));
        if (data == nullptr || data->recorder == nullptr) {
            return;
        }
        std::lock_guard<std::mutex> lock(data->recorder->mutex_);
        FakeLayer* layer = data->recorder->find_locked(data->surface);
        if (layer != nullptr) {
            layer->synchronous = synchronous;
        }
    }

    void add(wl_resource* surface, wl_resource* parent) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (find_locked(surface) != nullptr) {
            return;
        }
        layers_.push_back(FakeLayer{surface, parent});
    }

    void remove(wl_resource* surface) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = layers_.begin(); it != layers_.end(); ++it) {
            if (it->surface == surface) {
                layers_.erase(it);
                return;
            }
        }
    }

    [[nodiscard]] FakeLayer* find_locked(wl_resource* surface) noexcept {
        for (FakeLayer& layer : layers_) {
            if (layer.surface == surface) {
                return &layer;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::size_t index_of_locked(wl_resource* surface) const noexcept {
        for (std::size_t index = 0; index < layers_.size(); ++index) {
            if (layers_[index].surface == surface) {
                return index;
            }
        }
        return static_cast<std::size_t>(-1);
    }

    wl_global* global_ = nullptr;
    mutable std::mutex mutex_;
    std::vector<FakeLayer> layers_;
};

} // namespace fake_wayland
