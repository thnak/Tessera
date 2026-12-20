// SPDX-License-Identifier: MIT

#include "tessera/hal/manual_compositor.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::hal {

namespace {

[[nodiscard]] float clamp_opacity(float opacity) noexcept {
    return std::clamp(opacity, 0.0f, 1.0f);
}

[[nodiscard]] bool finite_transform(const LayerTransform& transform) noexcept {
    return std::isfinite(transform.offset_x_px) && std::isfinite(transform.offset_y_px) &&
           std::isfinite(transform.scale_x) && std::isfinite(transform.scale_y);
}

} // namespace

class ManualCompositorLayer final : public CompositorLayer {
public:
    ManualCompositorLayer(ManualCompositor& compositor, ManualCompositor::Entry& entry) noexcept
        : compositor_(compositor),
          entry_(entry) {}

    ~ManualCompositorLayer() override {
        compositor_.on_destroy(entry_);
    }

    [[nodiscard]] LayerId id() const noexcept override {
        return entry_.state.id;
    }
    [[nodiscard]] const CompositorLayerDesc& desc() const noexcept override {
        return entry_.state.desc;
    }
    [[nodiscard]] NativeWindowHandle present_handle() const noexcept override {
        if (entry_.state.needs_recreate) {
            return NativeWindowHandle{};
        }
        return NativeWindowHandle{nullptr, &entry_.token};
    }

    [[nodiscard]] bool set_extent(LayerExtent extent) override {
        if (!extent.valid()) {
            return false;
        }
        entry_.state.desc.extent = extent;
        compositor_.record(LayerCall{LayerCallKind::Resize, id(),
                                     static_cast<std::int32_t>(extent.width),
                                     static_cast<float>(extent.height), 0.0f});
        return true;
    }

    [[nodiscard]] bool set_opacity(float opacity) override {
        if (!std::isfinite(opacity)) {
            return false;
        }
        const float clamped = clamp_opacity(opacity);
        entry_.state.desc.opacity = clamped;
        compositor_.record(LayerCall{LayerCallKind::SetOpacity, id(), 0, clamped, 0.0f});
        return true;
    }

    [[nodiscard]] bool set_transform(const LayerTransform& transform) override {
        if (!finite_transform(transform)) {
            return false;
        }
        entry_.state.desc.transform = transform;
        compositor_.record(LayerCall{LayerCallKind::SetTransform, id(), 0, transform.offset_x_px,
                                     transform.offset_y_px});
        return true;
    }

    void set_visible(bool visible) override {
        entry_.state.desc.visible = visible;
        compositor_.record(LayerCall{LayerCallKind::SetVisible, id(), visible ? 1 : 0, 0.0f, 0.0f});
    }

    void set_z_order(std::int32_t z_order) override {
        entry_.state.desc.z_order = z_order;
        compositor_.record(LayerCall{LayerCallKind::SetZOrder, id(), z_order, 0.0f, 0.0f});
    }

    void set_hit_test_policy(LayerHitTestPolicy policy) override {
        entry_.state.desc.hit_test = policy;
        compositor_.record(LayerCall{LayerCallKind::SetHitTest, id(),
                                     static_cast<std::int32_t>(policy), 0.0f, 0.0f});
    }

    void present() override {
        if (entry_.state.needs_recreate) {
            entry_.state.needs_recreate = false;
            ++entry_.state.recreate_count;
            ++compositor_.recreate_count_;
            compositor_.record(LayerCall{LayerCallKind::Recreate, id(), 0, 0.0f, 0.0f});
        }
        if (!entry_.state.desc.visible) {
            compositor_.record(LayerCall{LayerCallKind::PresentSkippedHidden, id(), 0, 0.0f, 0.0f});
            return;
        }
        ++entry_.state.present_count;
        ++compositor_.present_count_;
        compositor_.record(LayerCall{LayerCallKind::Present, id(), 0, 0.0f, 0.0f});
    }

    void device_lost() noexcept override {
        entry_.state.needs_recreate = true;
        compositor_.record(LayerCall{LayerCallKind::DeviceLost, id(), 0, 0.0f, 0.0f});
    }

private:
    ManualCompositor& compositor_;
    ManualCompositor::Entry& entry_;
};

ManualCompositor::ManualCompositor() = default;
ManualCompositor::~ManualCompositor() = default;

std::expected<std::unique_ptr<CompositorLayer>, CompositorError>
ManualCompositor::create_layer(Window& /*parent*/, const CompositorLayerDesc& desc) {
    if (!desc.extent.valid()) {
        return std::unexpected(CompositorError::InvalidExtent);
    }
    if (entries_.size() >= max_layers_) {
        return std::unexpected(CompositorError::OutOfLayers);
    }
    auto entry = std::make_unique<Entry>();
    entry->state.id = LayerId{next_id_++};
    entry->state.desc = desc;
    entry->state.desc.opacity = clamp_opacity(desc.opacity);
    entry->state.sequence = next_sequence_++;
    auto* raw = entry.get();
    entries_.push_back(std::move(entry));
    ++create_count_;
    record(LayerCall{LayerCallKind::Create, raw->state.id,
                     static_cast<std::int32_t>(desc.extent.width),
                     static_cast<float>(desc.extent.height), static_cast<float>(desc.z_order)});
    return std::unique_ptr<CompositorLayer>(new ManualCompositorLayer(*this, *raw));
}

void ManualCompositor::record(LayerCall call) noexcept {
    calls_.push_back(call);
}

void ManualCompositor::on_destroy(const Entry& entry) noexcept {
    record(LayerCall{LayerCallKind::Destroy, entry.state.id, 0, 0.0f, 0.0f});
    ++destroy_count_;
    const auto it = std::find_if(
        entries_.begin(), entries_.end(),
        [&entry](const std::unique_ptr<Entry>& candidate) { return candidate.get() == &entry; });
    if (it != entries_.end()) {
        entries_.erase(it);
    }
}

std::span<const LayerCall> ManualCompositor::calls() const noexcept {
    return calls_;
}

void ManualCompositor::clear_calls() noexcept {
    calls_.clear();
}

std::vector<LayerId> ManualCompositor::order() const {
    std::vector<const Entry*> sorted;
    sorted.reserve(entries_.size());
    for (const auto& entry : entries_) {
        sorted.push_back(entry.get());
    }
    std::sort(sorted.begin(), sorted.end(), [](const Entry* a, const Entry* b) {
        if (a->state.desc.z_order != b->state.desc.z_order) {
            return a->state.desc.z_order < b->state.desc.z_order;
        }
        return a->state.sequence < b->state.sequence;
    });
    std::vector<LayerId> ids;
    ids.reserve(sorted.size());
    for (const Entry* entry : sorted) {
        ids.push_back(entry->state.id);
    }
    return ids;
}

std::vector<ManualLayerState> ManualCompositor::layers() const {
    std::vector<ManualLayerState> states;
    states.reserve(entries_.size());
    for (const auto& entry : entries_) {
        states.push_back(entry->state);
    }
    return states;
}

const ManualLayerState* ManualCompositor::find(LayerId id) const noexcept {
    for (const auto& entry : entries_) {
        if (entry->state.id == id) {
            return &entry->state;
        }
    }
    return nullptr;
}

std::size_t ManualCompositor::layer_count() const noexcept {
    return entries_.size();
}

} // namespace tessera::hal
