// SPDX-License-Identifier: MIT
//
// Canvas surface (P18, docs/design/canvas-seam.md): the embedding-library-facing object a
// `Canvas` node paints through. Tessera owns the node, the layout box, the paint slot, the
// clip and the damage; the embedding library owns everything it draws. A surface is a borrowed
// draw callback plus a simulation clock step, never a scene node and never a GPU resource
// Tessera manages.
//
// Two draw modes exist (canvas-seam.md section 2). Mode (a), the only one this slice ships, is
// implemented by `draw`: the library emits vector/text/image commands into the frame's
// PaintSink, command by command, in the node's own paint slot. Mode (b) - the library owns a
// GPU texture and the host composites it with draw_texture - is a future mode behind the same
// surface/host pair; it is not offered here, so no surface can accidentally depend on Tessera's
// RHI texture lifetime rules.
//
// Lifetime, in one paragraph: a surface borrows its node, and its node borrows it back through
// the host's entry. Either side may be destroyed first only after `detach()` has run; the host
// calls `detach` on the surface exactly when the entry goes away, and `CanvasSurface::detach`
// itself forwards to the host so a surface destroyed while attached still unregisters. Destroy
// the host, or remove it from the frame pipeline/AppHost, before destroying the surface, then
// detach, then let the node go. The host's own detach-before-destroy rule (canvas_host.hpp)
// is the mirror image of this one; both must hold.

#pragma once

#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

#include <cstddef>

namespace tessera::ui {
class Node;
} // namespace tessera::ui

namespace tessera::ui::canvas {

class CanvasHost;

// What one paint of a surface is: the border box in the sink's current space (a transformed
// node paints in its own frame, exactly as NodePaintHook reports it), the effective opacity
// (the node's own opacity times every ancestor's), and the surface's simulation clock at the
// last advance. A draw must be a pure function of these plus the library's own state: the paint
// pass may record the emission into the per-node and subtree caches and replay it verbatim on
// later frames, so `draw` can be skipped entirely on a cache hit. A library that needs a frame
// it did not ask for must say so in `advance` (return true) or call `invalidate`, never paint
// differently on the second call.
struct CanvasDrawContext {
    rendering::rhi::Rect bounds{};
    float opacity = 1.0f;
    // Seconds on the surface's own simulation clock: the sum of every `advance` dt minus every
    // paused span, starting at 0. The host advances it only while the surface asks for ticks;
    // it is the same clock a deterministic test drives with a ManualClock.
    double now_seconds = 0.0;
};

// One foreign drawing surface inside a `Canvas` node. Derive it, or fill the callback; the
// default methods do nothing, so a surface that only draws (never advances) and a surface that
// only advances (draws nothing itself) are both legal.
class CanvasSurface {
public:
    // The draw callback of mode (a). `sink` is the frame's paint sink, already inside the
    // node's overflow clip and transform frame; commands outside `context.bounds` are clipped
    // by that clip when the node has one, and paint over when it does not - the same rule as
    // every other node payload. The callback must not call back into the scene (no attach,
    // detach, invalidate of another surface, or layout mutation): paint is a recording pass,
    // and re-entrant scene mutation mid-paint is undefined. It may read its own state freely.
    using DrawFn = void(paint::PaintSink& sink, const CanvasDrawContext& context);

    CanvasSurface() = default;
    CanvasSurface(const CanvasSurface&) = delete;
    CanvasSurface& operator=(const CanvasSurface&) = delete;
    virtual ~CanvasSurface();

    // Draws this surface's content into `sink`. The derived override is the library's draw;
    // the base (and a null callback) emits nothing, which is how an unregistered library
    // still leaves a correctly sized, correctly clipped empty box.
    virtual void draw(paint::PaintSink& sink, const CanvasDrawContext& context) const;

    // Advances the library's own simulation by `dt_seconds` (already clamped by the host to a
    // finite, non-negative value; 0 when the frame had no delta). Returns true while the
    // surface still owes a later frame - a Rive state machine mid-animation, a game loop - and
    // false when it has settled. The host marks the node paint+render dirty exactly when this
    // returns true, and only then: "no change, no dirty" is the contract a settled surface
    // relies on to cost nothing (canvas-seam.md section 4). The default never advances and
    // never dirties.
    virtual bool advance(double dt_seconds);

    // Installs the draw callback. The callback must plain-capture what it needs by reference
    // or value; the surface does not own the captures, and the callback must outlive the
    // surface. Passing nullptr restores the no-draw default.
    void set_draw(DrawFn* draw) noexcept {
        draw_ = draw;
    }

    // True while this surface wants the host to call `advance` every frame. A settled surface
    // answers false and is never ticked; `set_needs_tick(false)` on a running one stops the
    // clock at its current value (the next `advance` resumes from there, paused time is not
    // replayed).
    [[nodiscard]] bool needs_tick() const noexcept {
        return needs_tick_;
    }
    void set_needs_tick(bool needs) noexcept {
        needs_tick_ = needs;
    }

    // Requests a repaint of the attached node (paint+render dirty through the host, so damage
    // covers the box). A no-op while unattached or while a paint is recording this surface:
    // the recorded emission already is the current frame. Safe to call from an event handler
    // (input runs outside paint) and from the library's worker completion on the UI thread.
    void invalidate() noexcept;

    // Attaches this surface to a node. Forwards to the surface's host: a surface lives in
    // exactly one host at a time, and `CanvasHost::register_surface` is the same call with the
    // opacity the host multiplies into every draw. False when the surface is already attached
    // (to any node, in any host) or the node is already hosted. See canvas_host.hpp for the
    // full contract; this exists so `surface.attach(*node)` reads like the thing it does.
    [[nodiscard]] bool attach(CanvasHost& host, Node& node, float opacity = 1.0f);

    // Detaches from the host and clears the borrowed node. Marks the node dirty so the area
    // repaints without this surface. A no-op while unattached, so calling it twice (once
    // explicitly, once from the destructor) is safe - and required before the node dies.
    void detach() noexcept;

    // The node this surface paints into, or null while unattached. Borrowed for exactly as
    // long as the attachment lasts; never dereference it across a `detach`.
    [[nodiscard]] const Node* node() const noexcept {
        return node_;
    }
    [[nodiscard]] bool attached() const noexcept {
        return node_ != nullptr;
    }

    // The simulation clock in seconds (see CanvasDrawContext::now_seconds). Advances only
    // through `advance`, only while `needs_tick`.
    [[nodiscard]] double now_seconds() const noexcept {
        return now_;
    }

    // Paint/advance counters since attach, for diagnostics and tests. `paints` counts actual
    // `draw` calls (a cache replay does not call), `advances` counts host ticks delivered,
    // `invalidations` counts node dirties this surface caused.
    struct Stats {
        std::uint64_t paints = 0;
        std::uint64_t advances = 0;
        std::uint64_t invalidations = 0;
    };
    [[nodiscard]] const Stats& stats() const noexcept {
        return stats_;
    }

private:
    friend class CanvasHost;

    // Host-owned bookkeeping. The host writes these; the surface only reads them.
    CanvasHost* host_ = nullptr;
    Node* node_ = nullptr;
    float host_opacity_ = 1.0f;
    bool needs_tick_ = false;
    bool painting_ = false; // true while `draw` runs: invalidate() during paint is a no-op
    double now_ = 0.0;
    Stats stats_{};
    DrawFn* draw_ = nullptr;

    void note_paint() noexcept {
        ++stats_.paints;
    }
    void note_advance() noexcept {
        ++stats_.advances;
    }
    void note_invalidate() noexcept {
        ++stats_.invalidations;
    }
    void add_now(double dt) noexcept {
        now_ += dt;
    }
};

} // namespace tessera::ui::canvas
