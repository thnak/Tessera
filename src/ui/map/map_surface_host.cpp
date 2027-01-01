// SPDX-License-Identifier: MIT

#include "tessera/ui/dirty.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/map/map_surface_host.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_find.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <optional>
#include <utility>

namespace tessera::ui::map {
namespace {

namespace rhi = tessera::rendering::rhi;

constexpr Dirty kRepaint = Dirty::Paint | Dirty::Render;
constexpr EventType kTypes[] = {EventType::PointerDown, EventType::PointerMove,
                                EventType::PointerUp,   EventType::PointerCancel,
                                EventType::Wheel,       EventType::KeyDown};
// The side of the largest map texture, so a runaway box cannot ask for one.
constexpr long kMaxSide = 4096;

std::optional<MapKey> map_key(std::uint32_t code) {
    switch (code) {
    case key::kArrowLeft:
        return MapKey::PanLeft;
    case key::kArrowRight:
        return MapKey::PanRight;
    case key::kArrowUp:
        return MapKey::PanUp;
    case key::kArrowDown:
        return MapKey::PanDown;
    case key::kHome:
        return MapKey::Reset;
    case key::kEnter:
        return MapKey::ActivateMarker;
    // '+' shares the '=' key; both codes zoom in.
    case '+':
    case '=':
        return MapKey::ZoomIn;
    case '-':
        return MapKey::ZoomOut;
    case ']':
        return MapKey::NextMarker;
    case '[':
        return MapKey::PreviousMarker;
    default:
        return std::nullopt;
    }
}

} // namespace

MapSurfaceHost::~MapSurfaceHost() {
    sync_nodes();
    for (const auto& entry : entries_) {
        unbind(*entry);
    }
}

bool MapSurfaceHost::attach(Node& root, std::string_view element_id, MapView& view) {
    Node* node = find_node_by_element_id(root, element_id);
    if (node == nullptr) {
        return false;
    }
    sync_nodes();
    const bool taken = std::ranges::any_of(entries_, [&](const auto& e) {
        return e->view == &view || (e->node != nullptr && e->serial == node->serial());
    });
    if (taken) {
        return false;
    }
    auto entry = std::make_unique<Entry>();
    entry->root = &root;
    entry->node = node;
    entry->serial = node->serial();
    entry->element_id = element_id;
    entry->view = &view;
    bind(*entry);
    publish(*entry);
    node->mark_dirty(kRepaint);
    entries_.push_back(std::move(entry));
    return true;
}

void MapSurfaceHost::detach(const MapView& view) {
    sync_nodes();
    std::erase_if(entries_, [&](const auto& e) {
        if (e->view != &view) {
            return false;
        }
        unbind(*e);
        if (e->node != nullptr) {
            e->node->mark_dirty(kRepaint);
        }
        return true;
    });
}

void MapSurfaceHost::bind(Entry& entry) {
    // The binding table is shared with the generated handlers; a full one leaves the map without
    // that input but still drawn.
    for (const EventType type : kTypes) {
        (void)entry.node->bind_event(type, &MapSurfaceHost::on_event, &entry);
    }
}

void MapSurfaceHost::unbind(Entry& entry) noexcept {
    if (entry.node == nullptr) {
        return;
    }
    for (const EventType type : kTypes) {
        (void)entry.node->unbind_event(type, &entry);
    }
}

void MapSurfaceHost::on_event(void* context, const Event& event) {
    Entry& entry = *static_cast<Entry*>(context);
    MapView& view = *entry.view;
    // The node's box space, scaled to the view's pixels (they match after the first tick).
    const double sx = event.box_width > 0 ? view.viewport().width / event.box_width : 1.0;
    const double sy = event.box_height > 0 ? view.viewport().height / event.box_height : 1.0;
    const ScreenPoint at{event.x * sx, event.y * sy};
    switch (event.type) {
    case EventType::PointerDown:
        if (event.button == PointerButton::Left || event.pointer_kind != PointerKind::Mouse) {
            view.pointer_down(at);
        }
        break;
    case EventType::PointerMove:
        view.pointer_move(at);
        break;
    case EventType::PointerUp:
        view.pointer_up(at);
        break;
    case EventType::PointerCancel:
        view.pointer_cancel();
        break;
    case EventType::Wheel:
        // Wheel deltas are notches with the web sign: positive scrolls down, so it zooms out.
        if (event.scroll_y != 0.0f) {
            view.wheel(at, -event.scroll_y);
            event.prevent_default = true; // the page does not scroll under the map
        }
        break;
    case EventType::KeyDown:
        if (event.modifiers == Modifier::None || event.modifiers == Modifier::Shift) {
            if (const std::optional<MapKey> key = map_key(event.key); key && view.key(*key)) {
                event.prevent_default = true;
            }
        }
        break;
    default:
        break;
    }
}

std::size_t MapSurfaceHost::sync_nodes() const {
    const std::uint64_t epoch = scene_identity_epoch();
    if (epoch == epoch_) {
        return 0;
    }
    epoch_ = epoch;
    std::size_t rebound = 0;
    for (const auto& entry : entries_) {
        // The stored pointer may dangle: it is only replaced, never read.
        Node* node =
            entry->node != nullptr ? find_node_by_serial(*entry->root, entry->serial) : nullptr;
        if (node != nullptr) {
            entry->node = node;
            continue;
        }
        entry->node = find_node_by_element_id(*entry->root, entry->element_id);
        if (entry->node == nullptr) {
            continue;
        }
        entry->serial = entry->node->serial();
        const_cast<MapSurfaceHost*>(this)->bind(*entry);
        publish(*entry);
        entry->node->mark_dirty(kRepaint);
        ++rebound;
    }
    return rebound;
}

void MapSurfaceHost::publish(Entry& entry) const {
    const MapAccessibility a11y = entry.view->accessibility();
    entry.label = a11y.label;
    entry.value = a11y.value;
    entry.live = a11y.live;
    if (!entry.label.empty()) {
        (void)entry.node->set_aria("aria-label", entry.label);
    }
    (void)entry.node->set_aria("aria-valuetext", entry.value);
    if (!entry.live.empty()) {
        (void)entry.node->set_aria("aria-live", "polite");
        (void)entry.node->set_aria("aria-description", entry.live);
    }
}

MapHostTick MapSurfaceHost::tick(double dt_seconds) {
    MapHostTick result;
    result.rebound = sync_nodes();
    for (const auto& owned : entries_) {
        Entry& entry = *owned;
        if (entry.node == nullptr || !entry.node->rendered()) {
            continue;
        }
        MapView& view = *entry.view;
        const rhi::Rect box = entry.node->world_bounds();
        const long w = std::clamp(std::lround(box.width), 0L, kMaxSide);
        const long h = std::clamp(std::lround(box.height), 0L, kMaxSide);
        if (w == 0 || h == 0) {
            continue;
        }
        if (static_cast<long>(view.viewport().width) != w ||
            static_cast<long>(view.viewport().height) != h) {
            view.resize(static_cast<double>(w), static_cast<double>(h));
        }
        if (dt_seconds > 0.0) {
            (void)view.advance(dt_seconds * 1000.0);
        }
        view.sync_tiles();
        if (view.animating()) {
            ++result.animating;
        }
        if (!view.needs_redraw() && !entry.stale && entry.texture != nullptr) {
            continue;
        }
        if (device_->status() != rhi::DeviceStatus::Ready) {
            continue;
        }
        entry.stale = true;
        try {
            (void)view.render(entry.image);
            if (entry.texture == nullptr ||
                entry.texture->extent().width != static_cast<std::uint32_t>(entry.image.width) ||
                entry.texture->extent().height != static_cast<std::uint32_t>(entry.image.height)) {
                rhi::TextureDesc desc{{static_cast<std::uint32_t>(entry.image.width),
                                       static_cast<std::uint32_t>(entry.image.height)}};
                desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
                desc.filter = rhi::Filter::Linear;
                entry.texture = device_->create_texture(desc);
            }
            if (entry.texture == nullptr) {
                continue;
            }
            entry.texture->write(entry.image.rgba.data(), entry.image.rgba.size());
        } catch (const std::exception&) {
            continue; // stale stays set: the next tick tries again
        }
        entry.stale = false;
        publish(entry);
        entry.node->mark_dirty(kRepaint);
        ++result.rendered;
    }
    return result;
}

bool MapSurfaceHost::animating() const noexcept {
    sync_nodes();
    return std::ranges::any_of(entries_, [](const auto& e) {
        return e->node != nullptr && e->node->rendered() &&
               (e->view->animating() || e->view->needs_redraw());
    });
}

void MapSurfaceHost::set_reduced_motion(bool enabled) {
    for (const auto& entry : entries_) {
        entry->view->set_reduced_motion(enabled);
    }
}

bool MapSurfaceHost::advance(double dt_seconds) {
    (void)tick(dt_seconds);
    return animating();
}

void MapSurfaceHost::paint_node_content(const Node& node, const rhi::Rect& border_box,
                                        float opacity, paint::PaintSink& sink) const {
    for (const auto& entry : entries_) {
        // By serial: a stale entry's pointer is never read here.
        if (entry->serial == node.serial() && entry->texture != nullptr && node.visible()) {
            paint::TextureDraw draw;
            draw.rect = border_box;
            draw.texture = entry->texture.get();
            draw.tint = {1.0f, 1.0f, 1.0f, std::clamp(opacity, 0.0f, 1.0f)};
            sink.draw_texture(draw);
            return;
        }
    }
}

void MapSurfaceHost::on_device_lost() {
    for (const auto& entry : entries_) {
        entry->texture.reset();
        entry->stale = true;
    }
}

void MapSurfaceHost::set_device(rhi::Device& device) {
    on_device_lost();
    device_ = &device;
}

} // namespace tessera::ui::map
