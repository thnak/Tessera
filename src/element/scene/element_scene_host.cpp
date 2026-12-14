// SPDX-License-Identifier: MIT
//
// Scene bridge of the custom-element core (issue #1432 slice 2); see element_scene_host.hpp for
// the storage, lifetime and update-facts contracts. Every route damages through `damage` (the
// one paint-invalidation choke point, mirroring CanvasHost) and never throws: element failures
// arrive as the ElementHost's `Error` values.

#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_interaction_api.hpp"
#include "tessera/ui/scene/node_metadata_api.hpp"
#include "tessera/ui/style/pseudo_state.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace tessera::element {
namespace {

ui::boundary::Error scene_error(std::string code, const char* operation) {
    ui::boundary::Error error;
    error.code = std::move(code);
    error.message = std::string(operation) + ": node hosts no custom element";
    error.kind = ui::boundary::ErrorClass::Recoverable;
    return error;
}

[[nodiscard]] ui::boundary::Error no_element(const char* operation) {
    return scene_error("TESSERA_ELEMENT_SCENE_NO_ELEMENT", operation);
}

// The logical extent of a node box: the border-box size, non-finite/negative clamped to zero
// (a layout box a test or a damaged frame wrote can hold anything; the element must not).
rendering::rhi::Extent2D logical_extent(const ui::Node& node) noexcept {
    const auto sane = [](float value) noexcept -> float {
        return std::isfinite(value) && value > 0.0f ? value : 0.0f;
    };
    const auto round_up = [](float value) noexcept -> std::uint32_t {
        return static_cast<std::uint32_t>(std::ceil(value));
    };
    return {round_up(sane(node.bounds().width)), round_up(sane(node.bounds().height))};
}

rendering::rhi::Extent2D pixel_extent(rendering::rhi::Extent2D logical, float scale) noexcept {
    const float factor = std::isfinite(scale) && scale > 0.0f ? scale : 1.0f;
    const auto scale_one = [factor](std::uint32_t extent) noexcept -> std::uint32_t {
        const double scaled = static_cast<double>(extent) * static_cast<double>(factor);
        return static_cast<std::uint32_t>(std::ceil(scaled));
    };
    return {scale_one(logical.width), scale_one(logical.height)};
}

[[nodiscard]] bool focused(const ui::Node& node) noexcept {
    return ui::style::has_state(node.pseudo_state(), ui::style::PseudoState::Focus);
}

} // namespace

ElementSceneHost::~ElementSceneHost() {
    // The safe emergency route (see the header contract): detach every element - each
    // `ElementHost` destructor runs `on_detach` once - without touching any node, so a host
    // destroyed before its tree leaves the nodes plain, never dangling.
    entries_.clear();
}

std::expected<void, ui::boundary::Error>
ElementSceneHost::register_element(ui::Node& node, const ElementRegistry& registry,
                                   const ElementManifest& manifest, const PropertyBag& props,
                                   const FrameInfo& frame) {
    if (Entry* existing = find(node)) {
        if (existing->host->manifest() != nullptr &&
            existing->host->manifest()->id == manifest.id) {
            return update(node, props, frame); // §9: same id + new props is an update
        }
        // §9: a different id never reuses the instance. Detach the old one exactly once; a
        // detach error is reported but the re-attach still proceeds (the old entry is gone).
        ElementHost* const old_host = existing->host.get();
        auto detached = old_host->detach();
        const std::size_t at = static_cast<std::size_t>(existing - entries_.data());
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(at));
        if (!detached) {
            return std::unexpected(detached.error());
        }
    }
    auto host = std::make_unique<ElementHost>(registry);
    CustomElementContext context(manifest, frame);
    if (auto attached = host->attach(manifest, context); !attached) {
        return attached;
    }
    Entry entry;
    entry.node = &node;
    entry.host = std::move(host);
    entries_.push_back(std::move(entry));
    node.set_element_kind(ui::ElementKind::CustomElement);
    damage(node);
    return update(node, props, frame);
}

std::expected<void, ui::boundary::Error> ElementSceneHost::update(ui::Node& node,
                                                                  const PropertyBag& props,
                                                                  const FrameInfo& frame) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("update"));
    }
    auto result = entry->host->update(props, logical_extent(node), frame.scale, node.rendered(),
                                      focused(node), frame);
    if (result) {
        damage(node);
    }
    return result;
}

std::expected<void, ui::boundary::Error> ElementSceneHost::resize(ui::Node& node, float scale) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("resize"));
    }
    const rendering::rhi::Extent2D pixels = pixel_extent(logical_extent(node), scale);
    if (entry->has_pixel_size && entry->last_pixel_size.width == pixels.width &&
        entry->last_pixel_size.height == pixels.height) {
        return {}; // unchanged extent: nothing to forward
    }
    auto result = entry->host->resize(pixels);
    if (result) {
        entry->last_pixel_size = pixels;
        entry->has_pixel_size = true;
        damage(node);
    }
    return result;
}

std::expected<void, ui::boundary::Error> ElementSceneHost::detach(ui::Node& node) {
    const auto found =
        std::find_if(entries_.begin(), entries_.end(),
                     [&node](const Entry& entry) { return entry.node == &node; });
    if (found == entries_.end()) {
        return {}; // idempotent: nothing hosted, nothing to detach
    }
    auto result = found->host->detach();
    damage(node);
    entries_.erase(found);
    return result;
}

std::expected<void, ui::boundary::Error> ElementSceneHost::park(ui::Node& node) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("park"));
    }
    return entry->host->park();
}

std::expected<void, ui::boundary::Error> ElementSceneHost::unpark(ui::Node& node) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("unpark"));
    }
    return entry->host->unpark();
}

ElementHost* ElementSceneHost::element_host(ui::Node& node) noexcept {
    Entry* entry = find(node);
    return entry != nullptr ? entry->host.get() : nullptr;
}

const ElementHost* ElementSceneHost::element_host(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->host.get() : nullptr;
}

CustomElement* ElementSceneHost::element(ui::Node& node) noexcept {
    ElementHost* host = element_host(node);
    return host != nullptr ? host->instance() : nullptr;
}

const CustomElement* ElementSceneHost::element(const ui::Node& node) const noexcept {
    const ElementHost* host = element_host(node);
    return host != nullptr ? host->instance() : nullptr;
}

bool ElementSceneHost::hosts(const ui::Node& node) const noexcept {
    return find(node) != nullptr;
}

CustomElementSnapshot ElementSceneHost::snapshot(const ui::Node& node) const {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->host->snapshot() : CustomElementSnapshot{};
}

ElementSceneHost::Entry* ElementSceneHost::find(ui::Node& node) noexcept {
    for (Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

const ElementSceneHost::Entry* ElementSceneHost::find(const ui::Node& node) const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

void ElementSceneHost::damage(ui::Node& node) noexcept {
    node.mark_dirty(ui::Dirty::Paint | ui::Dirty::Render);
}

} // namespace tessera::element
