// SPDX-License-Identifier: MIT
//
// The scene bridge of a custom element (issue #1432 slices 2-3, spec sections 5, 8, 9): the
// host-side table that gives one `element::ElementHost` a scene-node home, mirroring
// `ui::canvas::CanvasHost` (the external entry table keyed by node identity). `tessera_element`
// itself stays scene-free - this bridge is its own target (`tessera_element_scene`) linking the
// scene, so the dependency direction never cycles.
//
// Slice 3 adds input routing: at registration the bridge installs scene bindings for the event
// types the manifest declares input for, forwards each delivered scene event into
// `ElementHost::dispatch_event` with element-local coordinates and a `hit_test_part` refinement,
// maps the result back onto propagation, wires the dispatch recorder's capture/focus requests to
// the `InputRouter` when one is installed, and validates + delivers typed custom events to a
// host-installed sink. The binding table (one entry per `InputKind`, in install-priority order -
// the node's shared `kMaxEventBindings` cap means a rich manifest degrades) lives in
// `element_scene_input.cpp` and is documented in spec section 8.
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
// emergency route: `~ElementSceneHost` removes every installed input binding (touching the
// nodes, like `~CanvasHost`) and detaches every element (each `on_detach` runs once). A
// whole-scene teardown therefore destroys the host first, or detaches each node, then lets the
// tree die. The borrowed `InputRouter` (see `set_input_router`) follows the same rule: clear it
// - or destroy this host - before the router dies.
//
// Kind marking: registration stamps the node's kind to the builtin `CustomElement` (the JSX leaf
// spelling of spec section 4) and the node's focusable flag to the manifest's `focusable`, so
// pointer focus and Tab traversal can reach the element. The manifest id (`Gauge`, `acme.Gauge`)
// is NOT the kind name: kinds are the scene's tag vocabulary, and reusing them for manifest ids
// would pollute the bounded dynamic kind table. The id lives in the entry and in the element
// snapshot.
//
// Update facts are read from the node at call time: the logical size is the border-box extent
// (`bounds()` width/height - what the spec's §7.1 calls the node's logical bounds), visibility is
// `rendered()` (the programmatic gate and the stylesheet value together), and focus is the
// `:focus` pseudo-state bit the focus manager maintains. Scale and frame facts come from the
// caller's `FrameInfo`; the bridge never reads a clock.
//
// Input frame source (slice 3): each entry remembers the `FrameInfo` of its last successful
// route into `update` (register counts as an update). Forwarded events carry that frame - the
// bridge owns no clock, so an event arriving between updates sees the last update's facts.
// `frame_info(node)` reads it back.
//
// Semantics + test-command queries (slice 4): `semantics_for` answers the one hosted element's
// `ElementHost::semantics` (seeded manifest defaults; the `on_semantics` hook may throw, which
// disables the element - the bridge reports `false` because there is nothing honest left to
// query with). `test_command` routes the headless `custom` action's command - the protocol itself
// lives in appfw (spec section 11.5), this is the query it calls. `a11y_semantics_source` is the
// `std::function` the a11y builder wants; the bridge keeps the a11y layer free of the element
// dependency in both directions (the builder's source only ever sees `NodeSemantics` views that
// outlive the call, see `a11y_tree.hpp`).

#pragma once

#include "tessera/element/element_host.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/frame_info.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/boundary/error.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui {
class InputRouter;
struct Event;
} // namespace tessera::ui

namespace tessera::ui::paint {
class NodePaintHook;
class PaintSink;
} // namespace tessera::ui::paint

namespace tessera::rendering::rhi {
class Device;
class RenderTarget;
class Texture;
} // namespace tessera::rendering::rhi

namespace tessera::element {

// Slice-5 render error codes (spec section 12): mutating the bridge from inside `on_render`
// is a deterministic contract violation, not an element failure — the route refuses and counts,
// without disabling the element.
inline constexpr std::string_view kRenderReentrantCode = "TESSERA_ELEMENT_RENDER_REENTRANT";

class ElementSceneHost final : public ui::paint::NodePaintHook {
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
    //
    // On the fresh-attach path it also stamps the node's focusable flag from the manifest and
    // installs the slice-3 input bindings for the manifest's declared `input` kinds (best-effort
    // under the node's shared binding cap - see `input_installed`).
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    register_element(ui::Node& node, const ElementRegistry& registry,
                     const ElementManifest& manifest, const PropertyBag& props,
                     const FrameInfo& frame);

    // Forwards props + the node's current box/visibility/focus to the element (the host
    // schema-validates the bag) and remembers `frame` as the entry's input frame. No entry ->
    // `TESSERA_ELEMENT_SCENE_NO_ELEMENT`; a parked or disabled element answers with the
    // `ElementHost`'s own code, never a throw. Marks damaged only on success. Allocation-free
    // beyond the bag copy the host already makes.
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    update(ui::Node& node, const PropertyBag& props, const FrameInfo& frame);

    // Forwards `on_resize` iff the pixel extent (logical box x scale) changed since the entry's
    // last send; an unchanged extent is a success no-op. Zero extent is legal (§5). Parked/
    // disabled elements answer with the host's code (no entry -> `..._NO_ELEMENT`).
    [[nodiscard]] std::expected<void, ui::boundary::Error> resize(ui::Node& node, float scale);

    // Detaches the node's element exactly once and erases the entry, marking the box dirty.
    // Idempotent: a node with no element is a success no-op. MUST be called before the node is
    // destroyed (see the contract above). Removes exactly the input bindings this entry
    // installed (context-checked) and drops any queued capture/focus requests.
    [[nodiscard]] std::expected<void, ui::boundary::Error> detach(ui::Node& node);
    // Parks/unparks the node's element (suppressed updates while parked, the host half of
    // ADR-087). No entry -> `TESSERA_ELEMENT_SCENE_NO_ELEMENT`. While parked the element
    // receives no input either (the `ElementHost` suppresses `on_event`), though its bindings
    // stay installed.
    [[nodiscard]] std::expected<void, ui::boundary::Error> park(ui::Node& node);
    [[nodiscard]] std::expected<void, ui::boundary::Error> unpark(ui::Node& node);

    // --- Slice 4: semantics + test-command queries ------------------------------------
    //
    // The element's accessibility refinement for `node` (spec section 10): the SAME four
    // strings `ElementHost::semantics` produces (manifest-seeded, hook-refined; parked runs the
    // hook, disabled answers the seeds). `false` when the node hosts nothing (plain node, or
    // the entry was detached - the node is being torn down) AND when the hook threw: a throw
    // disabled the element, so the host's answer this build is unreliable - the honest answer
    // to `false` is "plain node", and the next build over the now-disabled element answers the
    // seeds. The a11y source below maps `false` to `nullopt`; there is no error code to carry
    // because `false` IS the miss. `builder` is untouched on `false`. Non-const because the
    // hook can disable its element (a real state change), exactly like `update`.
    [[nodiscard]] bool semantics_for(ui::Node& node, SemanticsBuilder& builder);

    // The headless `custom` action's routing half (spec section 11.5; the protocol lives in
    // appfw): no entry -> `TESSERA_ELEMENT_SCENE_NO_ELEMENT`; a parked element still runs the
    // command (slice-1 host contract: detach and test commands run while parked); a disabled
    // element answers `_DISABLED`; the element's bool (handled?) propagates. Release gating
    // (`on_test_command` compiled out of release) is slice 6's job, not the bridge's.
    [[nodiscard]] std::expected<bool, ui::boundary::Error>
    test_command(ui::Node& node, std::string_view name, const TestArgs& args);

    // The a11y builder's semantics source for this bridge (spec section 10): resolves a `NodeId`
    // to its hosted node (linear scan over the entry table; the a11y build is bounded by
    // `kMaxNodes` and queries per emitted node, so the scan stays cheap), then `semantics_for`.
    // The returned views borrow storage OWNED BY THIS HOST (a per-entry scratch the source
    // refreshes on every query - see `Entry::semantics_scratch_`), which is valid for the
    // duration of the `build_a11y_tree` call (the borrow-during-build contract in
    // `a11y_tree.hpp`) but NOT across calls: a caller that retains the views past the build
    // reads whatever the NEXT query over that entry wrote. That is the documented trade for a
    // `std::function` source that returns by value; `semantics_for` is the owning query.
    [[nodiscard]] ui::a11y::NodeSemanticsSource a11y_semantics_source();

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

    // --- Slice 3: input routing state -----------------------------------------------
    //
    // The borrowed router the recorder's capture/focus requests are wired to. Borrowed by
    // pointer (like `InputRouter::set_host_services`): the mounting code sets it once and must
    // clear it - or destroy this host - before the router dies. When null, capture/focus
    // requests are recorded per entry instead of applied (see `pending_captures` /
    // `pending_focus_requested`) and flush at the next forwarded event once a router is set.
    void set_input_router(ui::InputRouter* router) noexcept {
        input_router_ = router;
    }
    [[nodiscard]] ui::InputRouter* input_router() noexcept {
        return input_router_;
    }
    [[nodiscard]] const ui::InputRouter* input_router() const noexcept {
        return input_router_;
    }

    // Where validated custom events go (slice 6's generated JSX bindings call this shape).
    // Invoked synchronously inside the forwarding thunk, after `on_event` returns and after the
    // event's capture/focus requests were applied, in emission order; `event` is owned by the
    // recorder copy for the duration of the call. The sink must not destroy this host mid-call;
    // detaching the emitting node mid-delivery is safe: delivery stops, and the detach
    // completes at `complete_pending_detaches` after dispatch (never under the live binding
    // loop, never at thunk exit which is still inside it) - see spec section 8.
    using CustomEventSink =
        std::function<void(ElementSceneHost& host, ui::Node& node, const EmittedEvent& event)>;
    void set_custom_event_sink(CustomEventSink sink) {
        custom_event_sink_ = std::move(sink);
    }
    [[nodiscard]] bool has_custom_event_sink() const noexcept {
        return static_cast<bool>(custom_event_sink_);
    }

    // Where forwarded normalized input goes after `on_event` handled it (issue #1432's generic
    // JSX input bindings: `onPointer`, `onKey`, `onWheel`, `onText`). Invoked synchronously once
    // per forwarded event with the element-local `ElementEvent` the element saw; the event is
    // borrowed for the duration of the call. The sink may update component state; detaching this
    // node from inside is deferred like the custom-event sink.
    using InputEventSink =
        std::function<void(ElementSceneHost& host, ui::Node& node, const ElementEvent& event)>;
    void set_input_event_sink(InputEventSink sink) {
        input_event_sink_ = std::move(sink);
    }
    [[nodiscard]] bool has_input_event_sink() const noexcept {
        return static_cast<bool>(input_event_sink_);
    }

    // How many of the manifest's input bindings registration managed to install on this node
    // (0 for a plain node, at most 8). The forwarding table is per-type (the binding table
    // filters by exact event type) with eight priority rows - exactly the shared cap - so a
    // fully-declared manifest fills a clean node's table and a nearly-full one degrades from
    // the tail (spec §8 table). The primary contract (the element itself) is unaffected and
    // no user binding is ever evicted.
    [[nodiscard]] std::size_t input_installed(const ui::Node& node) const noexcept;
    // Custom events dropped for this node: schema-invalid emissions and valid emissions with
    // no sink installed. A drop never disables the element and never throws (see spec §8).
    // Zero for a plain node.
    [[nodiscard]] std::uint64_t dropped_events(const ui::Node& node) const noexcept;
    // Whether the element's last forwarded event called `prevent_default()`. Also written onto
    // the scene event's mutable `prevent_default` by the thunk (the codegen adapter pattern),
    // so the router's default actions (Tab traversal, wheel scroll) see it; this record is the
    // queryable outcome for direct scene dispatches. `false` for a plain node.
    [[nodiscard]] bool last_default_prevented(const ui::Node& node) const noexcept;
    // Capture/release requests still queued on this entry (no router installed when they were
    // made, or the router's bounded capture map refused them). They flush at the next forwarded
    // event once a router is set and the map has room.
    [[nodiscard]] std::size_t pending_captures(const ui::Node& node) const noexcept;
    [[nodiscard]] bool pending_focus_requested(const ui::Node& node) const noexcept;
    // The entry's input frame (last register/update `FrameInfo`); the default frame for a
    // plain node.
    [[nodiscard]] FrameInfo frame_info(const ui::Node& node) const noexcept;
    // Completes detaches deferred from inside a thunk (a sink detaching its node). Call after
    // dispatching input, outside any binding loop: unbinding inside one would invalidate the
    // table that loop walks. Until called, a deferred entry still resolves and `hosts()`
    // reports it; an input event dispatched before the call still reaches the element (the
    // detach takes effect at completion, not at request time).
    void complete_pending_detaches();

    // --- Slice 5: offscreen rendering --------------------------------------------
    //
    // The borrowed render device (spec sections 6-7). Borrowed by pointer, exactly like the
    // borrowed `InputRouter`: the mounting code sets it once (before the first registration
    // that renders) and must clear it - or destroy this host - before the device dies. Null
    // means "no renderer": `render_tick` renders nothing (entries keep their last texture,
    // if any) and paint composites only what already exists; target creation, and therefore
    // every first paint of an element, needs a device.
    void set_render_device(rendering::rhi::Device* device) noexcept {
        render_device_ = device;
    }
    [[nodiscard]] rendering::rhi::Device* render_device() noexcept {
        return render_device_;
    }
    [[nodiscard]] const rendering::rhi::Device* render_device() const noexcept {
        return render_device_;
    }

    // Renders every entry that needs it (spec §§6-7): called once per frame BEFORE the paint
    // pass that composites the result (the `ChartSurfaceHost::tick(dt, device)` slot - same
    // borrowed-device discipline). For each hosted, visible, unparked, non-disabled entry:
    // ensures the offscreen target (recreate on pixel-extent change, after clamping into
    // `maxPixelSize`, or after device loss), drives `ElementHost::render` on the bridge's own
    // command list (begin pass → `on_render` → end pass → `copy_target_to_buffer` → sync
    // `submit()` → readback → `Texture::write` for the composite), then marks the node
    // paint+render dirty through the one choke point (like the other routes) so THIS frame's
    // paint composites the fresh pixels.
    //
    // onDemand (default): renders an entry only when its render-needed flag is set -
    // register/update/resize set it, `request_render(node)` sets it, a successful render
    // consumes it. `continuous`: renders every call while the entry is visible and active,
    // and stops the moment it is hidden or parked (no self-wake: the caller owns the frame
    // loop, exactly like the chart tick; the bridge never requests frames itself).
    // No device → renders nothing. A node with no entry is not an error (renders nothing).
    // Paint-cache replays never reach the hook, so "render on hook invoke" would double-render:
    // this explicit tick is why the cache stays correct (see §7 below).
    void render_tick(rendering::rhi::Device& device);

    // Marks the entry's render-needed flag without touching props (spec §5.1 `onDemand` mode):
    // the element calls the context's `request_render()` after internal state changes and the
    // next `render_tick` re-renders. Idempotent and safe from inside `on_render` (the only
    // bridge/host call allowed there). No entry → `TESSERA_ELEMENT_SCENE_NO_ELEMENT`.
    [[nodiscard]] std::expected<void, ui::boundary::Error> request_render(ui::Node& node);

    // Whether the entry has a composite-ready upload texture (a successful render since the
    // last target loss). `false` for a plain node. Paint composites only when true; on error
    // the hook paints the deterministic placeholder instead (§12, below).
    [[nodiscard]] bool has_composite(const ui::Node& node) const noexcept;
    // Last offscreen readback (tightly packed RGBA8) and extent; borrowed until the next tick.
    // Empty/zero before the first successful render; spec §11.5's pixel oracle (issue #1137).
    [[nodiscard]] std::span<const std::uint8_t>
    rendered_pixels(const ui::Node& node) const noexcept;
    [[nodiscard]] rendering::rhi::Extent2D rendered_extent(const ui::Node& node) const noexcept;
    // Render fallbacks (target/render/device failure, spec §12) and target clamps (§7.1); zero
    // for a plain node.
    [[nodiscard]] std::uint64_t render_fallbacks(const ui::Node& node) const noexcept;
    [[nodiscard]] std::uint64_t render_clamps(const ui::Node& node) const noexcept;
    // How many times a bridge route was refused for running inside `on_render`
    // (`TESSERA_ELEMENT_RENDER_REENTRANT` — the contract-violation counter). Zero when clean.
    [[nodiscard]] std::uint64_t render_reentrants(const ui::Node& node) const noexcept;

    // `paint::NodePaintHook` (spec §7.1, pure composite): for a hosted node with a
    // composite-ready texture, emits ONE `TextureDraw` quad over the border box (mirroring
    // CanvasHost mode (b): rect = box, full uv, tint alpha = clamped node opacity). For a
    // hosted node whose entry is disabled-with-error, lost its device, or never rendered
    // (no device at first paint), emits the deterministic fallback: a 2x2 magenta/black
    // checker over the border box via `fill_rect` (existing sink op, no new PaintOp —
    // spec §12 "its appearance ... [is] not specified"; THIS slice specifies magenta/black).
    // Plain nodes, parked nodes, zero-size boxes and invisible nodes paint nothing — like
    // every other route, paint allocations stay with the caller's sink.
    void paint_node_content(const ui::Node& node, const rendering::rhi::Rect& border_box,
                            float opacity, ui::paint::PaintSink& sink) const override;

private:
    // Identity-stable forwarding context: one heap token per entry, so the binding context
    // pointer survives entry-vector growth (the CanvasHost surface-pointer pattern). The thunk
    // resolves the token back to its entry by node identity and re-checks the token pointer.
    // A token whose entry detached while a binding loop was in flight is retired to
    // `retired_forwarder_` (freed at the next thunk entry or host destruction) instead of
    // being freed under the loop - see spec section 8.
    struct InputForwarder {
        ElementSceneHost* bridge = nullptr;
        ui::Node* node = nullptr;
    };

    struct Entry {
        ui::Node* node = nullptr;
        std::unique_ptr<ElementHost> host;
        std::unique_ptr<InputForwarder> input_forwarder;
        rendering::rhi::Extent2D last_pixel_size{};
        bool has_pixel_size = false;
        FrameInfo frame{};
        // Slice-5 render state. `render_target`/`readback`/`upload_texture` are created lazily
        // on the first `render_tick` that needs them and live until detach (target kept while
        // parked or hidden — recreating costs a full render and a parked tree costs no passes).
        // The target is recreated (old one destroyed after its own `submit()` completed, so no
        // frame in flight can read it) on pixel-extent change and after device loss. `pixels`
        // is the last readback, `has_composite` whether the upload texture holds it.
        // `needs_render` is the onDemand flag (register/update/resize/request_render set it,
        // a successful render consumes it); `continuous` entries render every tick.
        std::unique_ptr<rendering::rhi::RenderTarget> render_target;
        rendering::rhi::Extent2D rendered_pixels{};
        std::unique_ptr<rendering::rhi::Buffer> readback;
        std::unique_ptr<rendering::rhi::Texture> upload_texture;
        std::vector<std::uint8_t> pixels;
        bool needs_render = true;
        bool has_composite = false;
        std::uint64_t fallbacks = 0;
        std::uint64_t clamps = 0;
        std::uint64_t reentrants = 0;
        // Which priority rows registration installed (bits over the input table in
        // element_scene_input.cpp), so detach removes exactly those - context-checked.
        std::uint32_t input_bound = 0;
        std::uint64_t dropped_events = 0;
        bool last_default_prevented = false;
        // Scratch the a11y source fills per query; the returned `NodeSemantics` views borrow
        // these strings (see `a11y_semantics_source`). One per entry, so a build never
        // invalidates views it is still copying for an earlier node.
        mutable SemanticsBuilder semantics_scratch;
        std::vector<std::uint32_t> pending_captures;
        std::vector<std::uint32_t> pending_releases;
        bool pending_focus = false;
    };

    [[nodiscard]] Entry* find(ui::Node& node) noexcept;
    [[nodiscard]] const Entry* find(const ui::Node& node) const noexcept;
    // The single choke point every route damages through (register, update, resize, detach),
    // mirroring `CanvasHost::damage`: paint+render dirty on the node, nothing else.
    static void damage(ui::Node& node) noexcept;

    // Installs/removes this entry's input bindings (element_scene_input.cpp). Install is
    // best-effort per type under the node's shared cap; removal is context-checked and runs on
    // every teardown route (detach, id-change re-attach, host destruction).
    void install_input_forwarding(Entry& entry);
    void remove_input_forwarding(Entry& entry) noexcept;
    // The scene binding thunk (element_scene_input.cpp): one handler for every forwarded row
    // (the binding table filters by exact event type, so each row binds its own type with this
    // shared context). Retires deferred tokens first, forwards into
    // `ElementHost::dispatch_event`, folds the result back onto the (mutable-field) event copy,
    // applies recorder requests, then delivers custom events.
    static void forward_input_event(void* context, const ui::Event& event);
    // RAII thunk-depth guard (element_scene_input.cpp): balances the in-flight thunk count.
    // Deferred detaches complete at `complete_pending_detaches` (outside any binding loop) or
    // at a later thunk entry for other nodes - never under a live loop (see spec §8).
    struct ThunkDepth {
        ElementSceneHost& host;
        explicit ThunkDepth(ElementSceneHost& bridge) noexcept
            : host(bridge) {
            ++host.thunk_depth_;
        }
        ~ThunkDepth();
        ThunkDepth(const ThunkDepth&) = delete;
        ThunkDepth& operator=(const ThunkDepth&) = delete;
    };
    // Frees tokens retired by mid-loop detaches: each thunk start and host destruction.
    void retire_forwarder_tokens() noexcept {
        retired_forwarders_.clear();
    }
    // Runs queued mid-thunk detaches: at `complete_pending_detaches` (outside any binding
    // loop) and at thunk entry for OTHER nodes' queues. Never completes the node whose own
    // binding loop is live (see `forward_input_event`).
    void complete_deferred_detaches();
    void complete_detaches_for(const ui::Node* except) noexcept;
    // Completes a detach by entry iterator (bindings off, element detached, entry erased) -
    // the immediate path of `detach` and the deferred path's worker.
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    detach_entry(std::vector<Entry>::iterator found);
    // Moves an entry's token to the retirement list (freed lazily, never under a live loop).
    void retire_token(Entry& entry);
    // Applies one recorded request set: immediately when a router is installed, queued on the
    // entry otherwise (and when the router's bounded map refuses a capture).
    void apply_requests(Entry& entry, const CustomEventDispatch& dispatch);
    // Retries the entry's queued requests against the installed router (start of each forwarded
    // event, before `on_event` runs). No-op without a router.
    void flush_pending_requests(Entry& entry);
    // Drains the host recorder's emitted events: schema-validate each against the manifest,
    // deliver valid ones to the sink in order, count the rest as dropped.
    void deliver_custom_events(Entry& entry);
    void forward_gesture(Entry& entry, const ui::Event& event);
    void finish_dispatch(Entry& entry, const ui::Event& event, EventResult result);

    std::vector<Entry> entries_;
    // Tokens of entries erased by an id-change re-attach while a binding loop was in flight:
    // freed lazily by `retire_forwarder_tokens` at the next thunk entry, never under a loop.
    std::vector<std::unique_ptr<InputForwarder>> retired_forwarders_;
    // Detaches requested while a thunk is in flight (a sink detaching its node) are deferred
    // while this count is non-zero and complete outside any binding loop (see
    // `complete_pending_detaches`), so no entry is erased under a live thunk frame or loop.
    // Queued by (node, host) identity - pointers into `entries_` would dangle on vector
    // growth, and a re-registered node must not be detached by yesterday's request.
    struct DeferredDetach {
        const ui::Node* node = nullptr;
        const ElementHost* host = nullptr;
    };
    int thunk_depth_ = 0;
    std::vector<DeferredDetach> deferred_detaches_;
    ui::InputRouter* input_router_ = nullptr;
    CustomEventSink custom_event_sink_;
    InputEventSink input_event_sink_;
    // The borrowed render device (slice 5): set once, cleared before the device dies.
    rendering::rhi::Device* render_device_ = nullptr;
    // Rejects bridge mutation from inside `on_render` (see `ElementHost::in_render`):
    // `update`, `resize` and `detach` count a reentrant and refuse with `kRenderReentrantCode`,
    // without disabling the element. `request_render` is the idempotent exception.
    [[nodiscard]] bool refuse_if_rendering(Entry& entry, std::string_view operation,
                                           ui::boundary::Error& error) const;
    // Renders one entry's offscreen target and uploads it for the composite (slice 5 worker).
    // Returns false when the entry must fall back (caller counts `fallbacks`).
    bool render_entry(Entry& entry, rendering::rhi::Device& device);
    // Drops the entry's render state (target, readback, texture) on detach/teardown.
    static void drop_render_state(Entry& entry) noexcept;
};

} // namespace tessera::element
