// SPDX-License-Identifier: MIT
//
// Canvas surface (P18, docs/design/canvas-seam.md): the embedding-library-facing object a
// `Canvas` node paints through. Tessera owns the node, the layout box, the paint slot, the
// clip and the damage; the embedding library owns everything it draws. A surface is a borrowed
// draw callback plus a simulation clock step, never a scene node and never a GPU resource
// Tessera manages.
//
// Two draw modes exist (canvas-seam.md section 2). Mode (a) is implemented by `draw`: the
// library emits vector/text/image commands into the frame's PaintSink, command by command, in
// the node's own paint slot. Mode (b) (`texture_frame`, issue #1720) is the library-owned
// texture: the library renders off-frame into its own GPU texture and the host composites it
// with one `PaintSink::draw_texture` in the same slot. The modes are alternatives per paint -
// a non-null texture wins over `draw` (a surface picks its mode for its lifetime, not per
// frame), and a null texture (mode (a), or device loss in mode (b)) leaves `draw` to run.
// Mode (b) makes a surface depend on the same RHI texture lifetime rules charts already
// live by - canvassed in `texture_frame` below - which is why it shipped second, not first.
//
// Lifetime, in one paragraph: a surface borrows its node, and its node borrows it back through
// the host's entry. Either side may be destroyed first only after `detach()` has run; the host
// calls `detach` on the surface exactly when the entry goes away, and `CanvasSurface::detach`
// itself forwards to the host so a surface destroyed while attached still unregisters. Destroy
// the host, or remove it from the frame pipeline/AppHost, before destroying the surface, then
// detach, then let the node go. The host's own detach-before-destroy rule (canvas_host.hpp)
// is the mirror image of this one; both must hold.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/canvas/canvas_texture_frame.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::ui {
class Node;
struct Event;
void canvas_forward_pointer(void* context, const Event& event);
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

// One pointer delivery to a surface (issue #1704): what a freehand stroke needs - where the
// pointer is in the node's own border-box space, which pointer it is, and what kind of device
// drove it. `x`/`y` are node-local logical px in the bound node's box space (the same mapping a
// generated binding receives): under the router's implicit per-pointer capture they may be
// negative or past the box edge while a drag continues outside; the owner clamps. `width`/
// `height` are the node's border-box extent (0 before the first layout; guard the division as a
// generated handler does). `phase` says which contact transition this is; `PointerCancel` is the
// platform-aborted contact (the stroke must be discarded, not committed as a tap), now a real
// scene event the host forwards. The record is a plain snapshot: no scene pointer, no allocation.
struct CanvasPointerEvent {
    enum class Phase : std::uint8_t { Down, Move, Up, Cancel };

    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    std::uint32_t pointer_id = 0;
    PointerKind pointer_kind = PointerKind::Mouse;
    PointerButton button = PointerButton::None;
    float pressure = 0.0f;
    double timestamp_s = 0.0;
    bool is_primary = false;
    Modifier modifiers = Modifier::None;
    Phase phase = Phase::Move;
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

    // The pointer callback, in the same borrowed-this shape as `draw`: the surface is the
    // receiver (it can reach its node through `node()` and its own state directly), the event is
    // a snapshot. It runs during input dispatch - outside paint - so `invalidate()` from a
    // handler is legal and is how a stroke repaints. It must not attach/detach surfaces or mutate
    // the scene mid-dispatch: that is the owner's hazard, the softer sibling of draw's
    // no-scene-mutation rule (the router is already walking this node's path).
    using PointerFn = void(CanvasSurface& surface, const CanvasPointerEvent& event);

    // The texture callback of mode (b), in the same borrowed-this shape as `PointerFn`:
    // `TextureFn` is a free function taking the surface as its receiver (non-const, like
    // PointerFn - the base `texture_frame` is const like `draw`, and the callback runs
    // through a const_cast because the host owns the non-const surface; the callback must
    // treat the receiver as read-only during paint, exactly as a `draw` override does).
    // (DrawFn is the exception: its sink argument makes the surface-shaped receiver
    // redundant, so it takes the sink and the context, not the surface.) Precedence mirrors
    // `draw`: a derived `texture_frame` override wins; only when the surface does not
    // override it does the callback installed by `set_texture_fn` run.
    using TextureFn = CanvasTextureFrame(CanvasSurface& surface, const CanvasDrawContext& context);

    CanvasSurface() = default;
    CanvasSurface(const CanvasSurface&) = delete;
    CanvasSurface& operator=(const CanvasSurface&) = delete;
    virtual ~CanvasSurface();

    // Draws this surface's content into `sink`. The derived override is the library's draw;
    // the base (and a null callback) emits nothing, which is how an unregistered library
    // still leaves a correctly sized, correctly clipped empty box. `draw` runs only when
    // `texture_frame` yields no texture this paint (mode-(b) precedence, section 2): a
    // surface that presents a texture never also draws, and a mode-(a) surface that never
    // presents one behaves exactly as it always has.
    virtual void draw(paint::PaintSink& sink, const CanvasDrawContext& context) const;

    // The texture this paint composites (mode (b), issue #1720). The default frame carries
    // no texture - the mode-(a) surface's answer - so a surface that does not override (and
    // installs no `TextureFn`) is byte-identical to before mode (b) existed. Precedence
    // mirrors `draw`: a derived override wins; only when the surface does not override does
    // the `TextureFn` callback installed by `set_texture_fn` run (the same virtual-over-
    // callback rule `draw`/`on_pointer` live by).
    //
    // The contract, point by point (the host half is canvas_host.hpp; the design is
    // canvas-seam.md sections 2/6):
    // - Cheap getter, NOT a render: the texels were produced off-frame (advance, an event
    //   handler, a drained worker completion). Returning the current texture+uv is the
    //   whole job; a size mismatch is handled by the host stretching as usual, and the
    //   re-render at the new size is scheduled from `on_bounds_changed` (below), never
    //   requested from inside paint - `invalidate()` mid-paint is a no-op by definition, so
    //   an owner that re-renders here and asks for a repaint is asking for nothing.
    // - `context` is the same CanvasDrawContext `draw` receives (border box in sink space,
    //   effective opacity, simulation clock): the sink space IS the texture's space - the
    //   host emits the box as the quad rect unchanged, and a sink scales by the window's
    //   device scale exactly as it does for every other paint command; no conversion lives
    //   here. Tint alpha is host-derived from the context opacity, so the owner cannot
    //   smuggle its own alpha through this call.
    // - The returned texture is BORROWED: the host emits it into the recording sink under
    //   the #1112 rule (the paint cache records the pointer, replay samples the CURRENT
    //   texels). The owner must therefore keep the texture alive until the next
    //   `invalidate()` after replacing it, and replacement without `invalidate()` is the
    //   documented stale/unsafe-replay hazard charts already live by - never a silent
    //   update. Destroying/recreating the texture mid-paint is forbidden outright (the
    //   pointer for this frame is already emitted; the new one is picked up by the next
    //   invalidate).
    // - Device loss is owner-side (the chart precedent): the host never touches device
    //   objects. After a loss the owner returns null (the host then draws nothing for the
    //   slot - background only, the same no-op an empty mode-(a) draw is) or, after
    //   recreating the texture on the new device, its new texture; `invalidate()` after
    //   recreation is what makes the composite resume. The host offers no restore helper
    //   for mode (b): canvas surfaces are already host-registered, and recreation is a
    //   device-round-trip the library owns (recreate, re-render, invalidate), so a host
    //   query would only restate the null rule.
    virtual CanvasTextureFrame texture_frame(const CanvasDrawContext& context) const;

    // Size feedback for resize (mode (b), issue #1720): called by the host, before
    // `texture_frame`, on every paint where the border box differs from the last box this
    // surface was painted at (first paint included), and never on a cache-hit paint (the
    // paint hook does not run there, so a settled surface whose box changed is dirtied by
    // layout and repaints - and learns its new size here - on the next frame). Inside paint,
    // so the `draw` mutation rules apply: no scene mutation, no attach/detach, no
    // invalidating another surface; re-rendering the owned texture synchronously is the
    // owner's business (the frame this paint records is the one `texture_frame` returns
    // right after), but `invalidate()` here is a no-op - schedule the follow-up repaint
    // from `advance`/an event instead. The base is a no-op; a mode-(a) surface never needs
    // it (its `draw` already receives the bounds).
    virtual void on_bounds_changed(const CanvasDrawContext& context);

    // Advances the library's own simulation by `dt_seconds` (already clamped by the host to a
    // finite, non-negative value; 0 when the frame had no delta). Returns true while the
    // surface still owes a later frame - a Rive state machine mid-animation, a game loop - and
    // false when it has settled. The host marks the node paint+render dirty exactly when this
    // returns true, and only then: "no change, no dirty" is the contract a settled surface
    // relies on to cost nothing (canvas-seam.md section 4). The default never advances and
    // never dirties.
    virtual bool advance(double dt_seconds);

    // One pointer delivery, forwarded by the host from the node's PointerDown/PointerMove/
    // PointerUp/PointerCancel bindings (issue #1704). The default is a no-op (a surface that only
    // draws). Precedence mirrors `draw`: a derived override wins; only when the surface does not
    // override does the `PointerFn` callback installed by `set_pointer_handler` run. Delivery
    // requires attachment (the host installs the bindings at registration); moves arrive outside
    // the box under the router's implicit capture, `Cancel` ends a contact the platform aborted.
    // A second simultaneous pointer gets its own down/move/up/cancel here - `pointer_id`
    // distinguishes them and multipoint policy is the owner's.
    virtual void on_pointer(const CanvasPointerEvent& event);

    // Installs the draw callback. The callback must plain-capture what it needs by reference
    // or value; the surface does not own the captures, and the callback must outlive the
    // surface. Passing nullptr restores the no-draw default.
    void set_draw(DrawFn* draw) noexcept {
        draw_ = draw;
    }

    // Installs the pointer callback (the `set_draw` mirror). Same lifetime rule: the callback
    // must not capture the surface by reference past its death. Passing nullptr restores the
    // no-op default. Whether the host's forwarding bindings could be installed at all (the bound
    // node's binding table is shared with TSX-generated bindings and capped) is queryable through
    // `CanvasHost::pointer_input_installed`; a surface with no handler set still receives the
    // forwarded events (and counts them in `Stats::pointer_events`) so the degradation is visible.
    void set_pointer_handler(PointerFn* handler) noexcept {
        pointer_handler_ = handler;
    }

    // Installs the texture callback (the `set_pointer_handler` mirror): a free function
    // taking the surface as receiver. Same lifetime rule as `set_draw` - the callback must
    // outlive the surface and must not capture it by reference past its death. Passing
    // nullptr restores the no-texture default (mode (a) alone).
    void set_texture_fn(TextureFn* fn) noexcept {
        texture_fn_ = fn;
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
    // paint calls (a mode-(b) texture composite counts as a paint exactly like a `draw`;
    // a cache replay does not call), `advances` counts host ticks delivered, `invalidations`
    // counts node dirties this surface caused, `pointer_events` counts forwarded pointer
    // deliveries (issue #1704), whether or not a handler consumed them.
    struct Stats {
        std::uint64_t paints = 0;
        std::uint64_t advances = 0;
        std::uint64_t invalidations = 0;
        std::uint64_t pointer_events = 0;
    };
    [[nodiscard]] const Stats& stats() const noexcept {
        return stats_;
    }

private:
    friend class CanvasHost;
    // The host's pointer-forwarding thunk (canvas_host_input.cpp) counts each delivery before
    // `on_pointer` runs; a friend, like the host itself, rather than a public mutator.
    friend void ui::canvas_forward_pointer(void* context, const ui::Event& event);

    // Host-owned bookkeeping. The host writes these; the surface only reads them.
    CanvasHost* host_ = nullptr;
    Node* node_ = nullptr;
    float host_opacity_ = 1.0f;
    bool needs_tick_ = false;
    bool painting_ = false; // true while the host paints: invalidate() then is a no-op
    double now_ = 0.0;
    Stats stats_{};
    DrawFn* draw_ = nullptr;
    PointerFn* pointer_handler_ = nullptr;
    TextureFn* texture_fn_ = nullptr;
    // The border box the host last painted this surface at (mode (b) resize feedback): the
    // host compares each paint's box against it and fires `on_bounds_changed` on a change.
    // Written only by the host, only on an actual paint (never on a cache replay).
    rendering::rhi::Rect last_bounds_{};
    bool has_bounds_ = false;

    void note_paint() noexcept {
        ++stats_.paints;
    }
    void note_advance() noexcept {
        ++stats_.advances;
    }
    void note_invalidate() noexcept {
        ++stats_.invalidations;
    }
    void note_pointer() noexcept {
        ++stats_.pointer_events;
    }
    void add_now(double dt) noexcept {
        now_ += dt;
    }
};

} // namespace tessera::ui::canvas
