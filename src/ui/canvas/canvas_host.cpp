// SPDX-License-Identifier: MIT

#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::canvas {
namespace {

constexpr Dirty kRepaint = Dirty::Paint | Dirty::Render;

// A frame delta the host cannot reason about (negative, NaN, infinite) advances nothing: the
// simulation clock is monotonic and a bad dt must never rewind it or poison it with NaN.
double sane_dt(double dt) noexcept {
    return std::isfinite(dt) && dt > 0.0 ? dt : 0.0;
}

} // namespace

CanvasHost::~CanvasHost() {
    // Detach every surface first: each surface's back-pointer to this host must not outlive
    // the host, and each node keeps its last paint (dirty so the area repaints without us).
    // The forwarding bindings go too: their context is the surface, which must never be called
    // through a node this host no longer owns.
    for (Entry& entry : entries_) {
        remove_pointer_forwarding(entry);
        entry.surface->host_ = nullptr;
        entry.surface->node_ = nullptr;
        entry.node->mark_dirty(kRepaint);
    }
    entries_.clear();
}

bool CanvasHost::register_surface(CanvasSurface& surface, Node& node, float opacity) {
    if (surface.attached()) {
        return false; // one host, one node: a second registration would orphan the first
    }
    if (find(node) != nullptr) {
        return false;
    }
    Entry entry;
    entry.node = &node;
    entry.surface = &surface;
    entry.opacity = opacity;
    entries_.push_back(entry);
    surface.host_ = this;
    surface.node_ = &node;
    surface.host_opacity_ = opacity;
    // Pointer forwarding (issue #1704): Down/Move/Up/Cancel bindings whose context is the
    // surface. Best-effort under the node's shared binding cap - paint is the primary contract,
    // so a shortfall degrades delivery (queryable via pointer_input_installed) but never the
    // registration, and a user binding is never evicted to make room.
    install_pointer_forwarding(entries_.back());
    damage(entry);
    return true;
}

bool CanvasHost::register_surface_by_id(CanvasSurface& surface, Node& root,
                                        std::string_view element_id, float opacity) {
    if (element_id.empty()) {
        return false;
    }
    if (root.element_id() == element_id) {
        return register_surface(surface, root, opacity);
    }
    for (const auto& child : root.children()) {
        if (register_surface_by_id(surface, *child, element_id, opacity)) {
            return true;
        }
    }
    return false;
}

void CanvasHost::detach(const Node& node) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& e) { return e.node == &node; });
    if (found == entries_.end()) {
        return;
    }
    CanvasSurface* const surface = found->surface;
    remove_pointer_forwarding(*found);
    surface->host_ = nullptr;
    surface->node_ = nullptr;
    found->node->mark_dirty(kRepaint);
    entries_.erase(found);
}

void CanvasHost::detach_surface(const CanvasSurface& surface) noexcept {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&surface](const Entry& e) { return e.surface == &surface; });
    if (found == entries_.end()) {
        return;
    }
    // The surface is going away (or leaving us): it must not keep a node pointer into a host
    // entry that is about to vanish, and its own invalidation count records the damage.
    remove_pointer_forwarding(*found);
    const_cast<CanvasSurface&>(surface).host_ = nullptr;
    const_cast<CanvasSurface&>(surface).node_ = nullptr;
    const_cast<CanvasSurface&>(surface).note_invalidate();
    found->node->mark_dirty(kRepaint);
    entries_.erase(found);
}

bool CanvasHost::hosts(const Node& node) const noexcept {
    return find(node) != nullptr;
}

CanvasSurface* CanvasHost::surface(const Node& node) noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->surface : nullptr;
}

const CanvasSurface* CanvasHost::surface(const Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->surface : nullptr;
}

bool CanvasHost::animating() const noexcept {
    return std::ranges::any_of(entries_, [](const Entry& e) { return e.surface->needs_tick(); });
}

void CanvasHost::set_reduced_motion(bool enabled) {
    reduced_motion_ = enabled;
}

bool CanvasHost::advance(double dt_seconds) {
    const CanvasHostTick result = tick(dt_seconds);
    return result.animating > 0;
}

CanvasHostTick CanvasHost::tick(double dt) {
    CanvasHostTick result;
    const double step = sane_dt(dt);
    for (Entry& entry : entries_) {
        CanvasSurface& surface = *entry.surface;
        if (!surface.needs_tick()) {
            continue; // a settled surface is never advanced and never dirtied (section 4)
        }
        surface.note_advance();
        surface.add_now(step);
        const bool owes_frame = surface.advance(step);
        ++result.advanced;
        if (owes_frame) {
            ++result.animating;
            damage(entry);
            ++result.damaged;
        }
    }
    return result;
}

void CanvasHost::paint_node_content(const Node& node, const rendering::rhi::Rect& border_box,
                                    float opacity, paint::PaintSink& sink) const {
    if (!node.visible() || border_box.width <= 0.0f || border_box.height <= 0.0f) {
        return;
    }
    const Entry* entry = find(node);
    if (entry == nullptr) {
        return;
    }
    CanvasSurface& surface = *entry->surface;
    surface.painting_ = true;
    surface.note_paint();
    const CanvasDrawContext context{border_box, opacity * entry->opacity, surface.now_seconds()};
    surface.draw(sink, context);
    surface.painting_ = false;
}

const CanvasHost::Entry* CanvasHost::find(const Node& node) const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

CanvasHost::Entry* CanvasHost::find(const Node& node) noexcept {
    for (Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

void CanvasHost::damage(const Entry& entry) const {
    entry.node->mark_dirty(kRepaint);
    entry.surface->note_invalidate();
}

void CanvasHost::damage_surface(const CanvasSurface& surface) const {
    for (const Entry& entry : entries_) {
        if (entry.surface == &surface) {
            damage(entry);
            return;
        }
    }
}

} // namespace tessera::ui::canvas
