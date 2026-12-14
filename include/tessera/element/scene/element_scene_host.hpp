// SPDX-License-Identifier: MIT
//
// The scene bridge of a custom element (issue #1432 slice 2, spec sections 5, 9): the host-side
// table that gives one `element::ElementHost` a scene-node home, mirroring
// `ui::canvas::CanvasHost` (the external entry table keyed by node identity). `tessera_element`
// itself stays scene-free - this bridge is its own target (`tessera_element_scene`) linking the
// scene, so the dependency direction never cycles.
//
// Storage: the host owns one entry per hosted node; the node stores nothing (no new `NodeParts`
// slot, no change to the node memory budgets). An entry owns the element's `ElementHost` plus the
// last pixel extent the bridge sent, so `resize` only forwards a real change. Registration may
// allocate (the entry vector grows, the factory and `on_attach` run); the steady-state
// `update`/`resize` calls allocate nothing beyond what the caller's `PropertyBag` already owns.
//
// Lifetime - the contract, pinned by `custom_element_scene` tests: there is no automatic
// node-death hook (the scene journals carry node *ids*, which may repeat across scenes, and the
// node destructor notifies no per-node registry), so the mounting code owns teardown, exactly as
// with `CanvasHost`:
//
//   register_element / update / resize / detach(node) ...
//   ... and detach(node) BEFORE the node is destroyed or removed from the tree.
//
// "Exactly once" is structural, not a promise: `detach` detaches the element and erases the
// entry, so a second call finds nothing. Detaching after the node died is a caller bug the host
// cannot detect (the entry would hold a dangling pointer it must never dereference) - the
// documented contract is detach-first, and destroying the host while entries live is the safe
// emergency route: `~ElementSceneHost` detaches every element (each `on_detach` runs once)
// without touching any node. A whole-scene teardown therefore destroys the host first, or
// detaches each node, then lets the tree die.
//
// Kind marking: registration stamps the node's kind to the builtin `CustomElement` (the JSX leaf
// spelling of spec section 4). The manifest id (`Gauge`, `acme.Gauge`) is NOT the kind name: kinds
// are the scene's tag vocabulary, and reusing them for manifest ids would pollute the bounded
// dynamic kind table. The id lives in the entry and in the element snapshot.
//
// Update facts are read from the node at call time: the logical size is the border-box extent
// (`bounds()` width/height - what the spec's §7.1 calls the node's logical bounds), visibility is
// `rendered()` (the programmatic gate and the stylesheet value together), and focus is the
// `:focus` pseudo-state bit the focus manager maintains. Scale and frame facts come from the
// caller's `FrameInfo`; the bridge never reads a clock.

#pragma once

#include "tessera/element/element_host.hpp"
#include "tessera/element/frame_info.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/boundary/error.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <vector>

namespace tessera::element {

class ElementSceneHost final {
public:
    ElementSceneHost() = default;
    ElementSceneHost(const ElementSceneHost&) = delete;
    ElementSceneHost& operator=(const ElementSceneHost&) = delete;
    ~ElementSceneHost();

    // Attaches a fresh element instance to `node` and stamps its kind `CustomElement`. Takes the
    // registry by reference (the host borrows it for the attach lifetime, like every
    // `ElementHost`). A node already hosting an element keeps that element when the manifest id
    // matches (the call is then an `update`, §9 keyed identity); a different id detaches the old
    // instance exactly once before the new `on_attach` runs. On any failure (unknown id,
    // manifest invalid, factory/`on_attach` failure) the node hosts nothing and the error is
    // returned; a replaced instance is still detached exactly once. Marks the node paint+render
    // dirty on success (the one invalidation choke point, `damage`).
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    register_element(ui::Node& node, const ElementRegistry& registry,
                     const ElementManifest& manifest, const PropertyBag& props,
                     const FrameInfo& frame);

    // Forwards props + the node's current box/visibility/focus to the element (the host
    // schema-validates the bag). No entry -> `TESSERA_ELEMENT_SCENE_NO_ELEMENT`; a parked or
    // disabled element answers with the `ElementHost`'s own code, never a throw. Marks damaged
    // only on success. Allocation-free beyond the bag copy the host already makes.
    [[nodiscard]] std::expected<void, ui::boundary::Error> update(ui::Node& node,
                                                                  const PropertyBag& props,
                                                                  const FrameInfo& frame);

    // Forwards `on_resize` iff the pixel extent (logical box x scale) changed since the entry's
    // last send; an unchanged extent is a success no-op. Zero extent is legal (§5). Parked/
    // disabled elements answer with the host's code (no entry -> `..._NO_ELEMENT`).
    [[nodiscard]] std::expected<void, ui::boundary::Error> resize(ui::Node& node, float scale);

    // Detaches the node's element exactly once and erases the entry, marking the box dirty.
    // Idempotent: a node with no element is a success no-op. MUST be called before the node is
    // destroyed (see the contract above).
    [[nodiscard]] std::expected<void, ui::boundary::Error> detach(ui::Node& node);

    // Parks/unparks the node's element (suppressed updates while parked, the host half of
    // ADR-087). No entry -> `TESSERA_ELEMENT_SCENE_NO_ELEMENT`.
    [[nodiscard]] std::expected<void, ui::boundary::Error> park(ui::Node& node);
    [[nodiscard]] std::expected<void, ui::boundary::Error> unpark(ui::Node& node);

    [[nodiscard]] ElementHost* element_host(ui::Node& node) noexcept;
    [[nodiscard]] const ElementHost* element_host(const ui::Node& node) const noexcept;
    [[nodiscard]] CustomElement* element(ui::Node& node) noexcept;
    [[nodiscard]] const CustomElement* element(const ui::Node& node) const noexcept;
    [[nodiscard]] bool hosts(const ui::Node& node) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    // The host snapshot of the node's element, or a detached empty snapshot for a plain node.
    [[nodiscard]] CustomElementSnapshot snapshot(const ui::Node& node) const;

private:
    struct Entry {
        ui::Node* node = nullptr;
        std::unique_ptr<ElementHost> host;
        rendering::rhi::Extent2D last_pixel_size{};
        bool has_pixel_size = false;
    };

    [[nodiscard]] Entry* find(ui::Node& node) noexcept;
    [[nodiscard]] const Entry* find(const ui::Node& node) const noexcept;
    // The single choke point every route damages through (register, update, resize, detach),
    // mirroring `CanvasHost::damage`: paint+render dirty on the node, nothing else.
    static void damage(ui::Node& node) noexcept;

    std::vector<Entry> entries_;
};

} // namespace tessera::element
