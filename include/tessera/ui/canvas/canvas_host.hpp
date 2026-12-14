// SPDX-License-Identifier: MIT
//
// Frame-loop host of CanvasSurface (P18, docs/design/canvas-seam.md): the object an app
// registers its foreign surfaces with so it does not call draw/advance/invalidate by hand.
//
//   tick(dt)    once per frame, BEFORE FramePipeline::finish_frame: advances every surface
//               that asked for ticks and marks a node's box paint+render dirty exactly when
//               the surface reports it still owes a frame (advance() returned true) - so a
//               settled surface costs nothing and wakes nothing, the "no change, no dirty"
//               rule of canvas-seam.md section 4. Also the frame::TickHost advance() the
//               pipeline calls, so `add_tick_host(&canvas_host)` is the whole wiring.
//   paint       there is exactly one route: this host is a paint::NodePaintHook, so each
//               surface draws in its node's own paint slot (after background/borders, inside
//               the overflow clip, before children), recorded into the paint and subtree
//               caches like any other payload. Mode (b) (issue #1720) rides the same slot:
//               a surface whose `texture_frame` yields a texture composites it with one
//               `PaintSink::draw_texture` over the border box INSTEAD of `draw` (texture
//               wins; a null texture - mode (a) or device loss - falls back to `draw`). The
//               recorded quad borrows the texture pointer (the #1112 rule charts live by):
//               the owner keeps the texture alive until the next invalidate after replacing
//               it, and a settled surface's cache replay never re-asks `texture_frame`.
//               There is deliberately no overlay route: a
//               foreign surface is scene content, and an overlay paint (which draws above
//               later siblings and overlays) would put it in the wrong layer of the page -
//               the chart host's overlay route exists for a texture quads hack, not as a
//               second semantics to keep in sync (canvas-seam.md section 3).
//
// The host borrows nodes and surfaces. Registration may allocate (the entry vector grows);
// the steady state - tick a settled surface, paint a clean node from cache - allocates
// nothing. Unregister with `detach` before the node leaves the tree or is destroyed, and
// remove this host from every pipeline/AppHost hook list before the host dies; the surfaces'
// own destructors detach themselves, so destroying a surface while attached is safe but
// destroying its node while attached is not.

#pragma once

#include "tessera/ui/canvas/canvas_surface.hpp"
#include "tessera/ui/frame/tick_host.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace tessera::ui::canvas {

struct CanvasHostTick {
    std::size_t advanced = 0;  // surfaces whose advance() ran
    std::size_t damaged = 0;   // nodes marked paint+render dirty by a still-animating surface
    std::size_t animating = 0; // surfaces still owing a frame: the loop needs a next tick
};

// Hosts CanvasSurface objects inside `Canvas` nodes for the frame loop. One host per app is
// the norm (register it once with FramePipeline::add_tick_host and
// FramePipeline::add_node_paint_hook, or the AppHost equivalents); a second host is legal
// and independent - entries are matched by node object identity within this host, because
// caller-chosen NodeIds may repeat across distinct nodes.
class CanvasHost final : public paint::NodePaintHook, public frame::TickHost {
public:
    CanvasHost() = default;
    CanvasHost(const CanvasHost&) = delete;
    CanvasHost& operator=(const CanvasHost&) = delete;
    ~CanvasHost() override;

    // Registers `surface` to paint inside `node`, multiplying every draw's effective opacity
    // by `opacity` on top of the node's own (group) opacity. Marks the node paint+render
    // dirty so the first paint happens. False when the node is already hosted by this host or
    // the surface is already attached anywhere; the surface stays unattached in that case.
    bool register_surface(CanvasSurface& surface, Node& node, float opacity = 1.0f);
    // Finds the node whose element id (TSX `id`) is `element_id` under `root` and registers
    // into it, so a component that only reserves a `<Canvas id>` box needs no node pointer
    // (the ChartSurfaceHost::attach_by_id shape). False when no node has the id (or an empty
    // one) or the registration itself fails.
    bool register_surface_by_id(CanvasSurface& surface, Node& root, std::string_view element_id,
                                float opacity = 1.0f);

    // Removes the node's surface (and marks its box dirty so the area repaints without it).
    // No-op when the node is not hosted here. The surface is told it is detached; its node
    // pointer is cleared before the entry is erased.
    void detach(const Node& node);
    // Removes `surface` wherever it is hosted by this host. No-op when it is not.
    void detach_surface(const CanvasSurface& surface) noexcept;

    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] bool hosts(const Node& node) const noexcept;
    [[nodiscard]] CanvasSurface* surface(const Node& node) noexcept;
    [[nodiscard]] const CanvasSurface* surface(const Node& node) const noexcept;

    // How many of the four host forwarding bindings (PointerDown/Move/Up/Cancel, issue #1704)
    // registration managed to install on the node's binding table for this surface, 0..4. The
    // table is shared with TSX-generated bindings under `kMaxEventBindings`, so a node that
    // already binds four generated pointer handlers (or any four events) degrades: paint - the
    // primary contract - is unaffected, the missing phases simply never forward. Registration
    // never evicts a user binding to make room. Detach removes exactly the installed contexts.
    [[nodiscard]] std::size_t pointer_input_installed(const CanvasSurface& surface) const noexcept;

    // True while any surface that asked for ticks still owes a frame: request a frame for the
    // next tick, and none when false, so a settled page wakes nothing.
    [[nodiscard]] bool animating() const noexcept;

    // frame::TickHost: a reduced-motion change is forwarded as a hint only - the host stores
    // it and surfaces may read it through `reduced_motion()`; it never advances time by
    // itself and never dirties a node. Repeating the same value forwards nothing.
    void set_reduced_motion(bool enabled) override;
    [[nodiscard]] bool reduced_motion() const noexcept {
        return reduced_motion_;
    }
    // frame::TickHost::advance: the same work as tick(dt), returning whether any surface
    // still owes a frame. Idempotent per dt value is NOT promised - the pipeline calls it
    // once per frame, and tests call tick() directly instead.
    [[nodiscard]] bool advance(double dt_seconds) override;

    // Advances every ticking surface by `dt` (clamped to a finite non-negative value; 0 when
    // the caller has no delta) and dirties exactly the nodes whose surface reports it is
    // still animating. A surface that does not tick is never advanced. Call once per frame,
    // before finish_frame, or use advance() through the pipeline - not both.
    CanvasHostTick tick(double dt);

    // NodePaintHook: draws the surface attached to `node` into `border_box`; no-op for any
    // other node, an invisible node, a zero-size box, and a surface with no draw callback.
    // Runs inside the node's overflow clip (paint pass), so clipping is the node's, not the
    // host's; the emission is recorded into the paint caches, which is why a content change
    // must dirty the node (tick, invalidate, or detach do it). Mode (b): when the surface's
    // `texture_frame(context)` yields a texture, one `draw_texture` quad over `border_box`
    // replaces `draw` for this paint (the frame's uv, tint alpha folded from `opacity`);
    // on the first paint and whenever the box then differs from the last painted box,
    // `on_bounds_changed(context)` fires before the texture is asked (resize feedback -
    // a cache-hit paint runs neither, by construction). There is deliberately no
    // `restore_textures` helper: device loss is owner-side (recreate, invalidate), the host
    // never touches device objects, and a null texture is the loss signal (see
    // canvas_surface.hpp).
    void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box, float opacity,
                            paint::PaintSink& sink) const override;

private:
    friend class CanvasSurface;

    struct Entry {
        Node* node = nullptr;
        CanvasSurface* surface = nullptr;
        float opacity = 1.0f;
        // Which of the four forwarding bindings registration installed on `node` (Down, Move,
        // Up, Cancel), so detach removes exactly those - context-checked - and nothing else.
        std::uint8_t pointer_bound = 0;
    };

    [[nodiscard]] const Entry* find(const Node& node) const noexcept;
    [[nodiscard]] Entry* find(const Node& node) noexcept;
    // Marks `entry.node` paint+render dirty and counts the surface's invalidation. The one
    // place the dirty bits are set, so every route (tick, invalidate, detach, register)
    // damages identically.
    void damage(const Entry& entry) const;
    // The surface-facing damage route (CanvasSurface::invalidate).
    void damage_surface(const CanvasSurface& surface) const;
    // Pointer forwarding (canvas_host_input.cpp): installs the four Down/Move/Up/Cancel bindings
    // for a fresh entry (best-effort under the node's shared binding cap, recorded per entry)
    // and removes exactly the installed ones (context-checked) on every teardown route.
    void install_pointer_forwarding(Entry& entry);
    void remove_pointer_forwarding(Entry& entry) noexcept;

    std::vector<Entry> entries_;
    bool reduced_motion_ = false;
};

} // namespace tessera::ui::canvas
