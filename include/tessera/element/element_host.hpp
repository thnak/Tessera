// SPDX-License-Identifier: MIT
//
// The lifecycle driver of one element instance (spec sections 5, 9, 12): creates the instance
// through the registry, validates props against the manifest, enforces call order, and turns any
// throw at a virtual-call boundary into an `Error` plus a disabled element. The host borrows the
// manifest (the caller keeps it alive for the attach lifetime) and owns the instance.
//
// State machine: Detached --attach--> Attached --park--> Parked --unpark--> Attached;
// any failed virtual call --> Disabled (instance kept only so `detach` can run `on_detach` once);
// `--detach-->` Detached from every state, idempotent. Codes: `TESSERA_ELEMENT_*` for ordering
// (`_NOT_ATTACHED`, `_ALREADY_ATTACHED`, `_DISABLED`, `_UNKNOWN_ID`, `_FACTORY_FAILED`,
// `_EXCEPTION`) and `TESSERA_ELEMENT_PROP_*` from `PropertyBag::validate`.
//
// Park (ADR-087 is scene-level; this is the host half): while parked, update/resize/event are
// suppressed (success no-ops / `Ignored`); detach and test commands still run.
// `on_test_command` is compiled in for slice 1; release gating is the generated-registry slice's
// concern (spec section 11.5). Event dispatch records into a per-call `CustomEventDispatch` the
// host owns; `dispatch()` exposes the last call's record. The scene bridge (slice 3) reads that
// record after each dispatch to wire capture/focus and deliver schema-validated custom events.
//
// Semantics (slice 4): `semantics(builder)` seeds `builder` from the manifest defaults (role,
// name, value, description), then runs `on_semantics` so the element refines or clears them. From
// Attached and Parked it runs the hook (parked elements still report, like a parked tree still has
// a semantics snapshot); from Disabled - the element already failed - it returns the seeded
// defaults WITHOUT calling the hook (the last trustworthy answer of a broken element is its
// manifest, and a second virtual call into broken code could only throw again); from Detached it
// returns `TESSERA_ELEMENT_NOT_ATTACHED` (nothing is borrowed, nothing is seeded). A throwing hook
// disables the element and returns the `_EXCEPTION` code, like every other virtual boundary.
//
// Tracing (slice 4): the host is the one place every element lifecycle call passes through, so it
// records the spec's five spans (`element.attach`, `.update`, `.event`, `.render`, `.detach`)
// there - as `TraceSpan` RAII windows on the diagnostics `TraceRecorder` and as matching
// `ui::perf` counters - when the caller attached a recorder via `set_trace_recorder`. The CPU
// host drives attach/update/event([[nodiscard]]) and detach; `on_render` does not exist yet (the
// render slice owns it, and the span name and counter are reserved for it here). Span arguments
// carry no `uiId`/`componentId`/`nodeId` (the recorder has no args map); the frame index rides
// the recorded `frame` argument instead. With no recorder attached the host only bumps the
// counters, which cost one relaxed atomic each.

#pragma once

#include "tessera/element/context.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/boundary/error.hpp"

namespace tessera::diagnostics {
class TraceRecorder;
} // namespace tessera::diagnostics

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string_view>

namespace tessera::element {

class ElementHost {
public:
    explicit ElementHost(const ElementRegistry& registry)
        : registry_(registry) {}

    ElementHost(const ElementHost&) = delete;
    ElementHost& operator=(const ElementHost&) = delete;

    ~ElementHost();

    // Create via the registry and `on_attach`. On any failure the host holds no instance.
    // Create via the registry and `on_attach`. On any failure the host holds no instance. The
    // manifest is validated before the factory runs (section 12 hostile-input rule).
    [[nodiscard]] std::expected<void, ui::boundary::Error> attach(const ElementManifest& manifest,
                                                                  CustomElementContext& context);

    // Schema-validate `props` (defaults materialized), then `on_update`. Suppressed while parked.
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    update(const PropertyBag& props, rendering::rhi::Extent2D logical_size, float scale,
           bool visible, bool focused, FrameInfo frame);

    // Pixel target changed. Suppressed while parked.
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    resize(rendering::rhi::Extent2D pixel_size);

    // Drive `on_event` with a fresh recorder; `Ignored` while parked.
    [[nodiscard]] std::expected<EventResult, ui::boundary::Error>
    dispatch_event(const ElementEvent& event);
    // `dispatch_event` for a pinch or rotate: drives `on_gesture` with the same recorder, park
    // suppression and exception handling.
    [[nodiscard]] std::expected<EventResult, ui::boundary::Error>
    dispatch_gesture(const ElementGestureEvent& event);
    [[nodiscard]] const CustomEventDispatch& dispatch() const {
        return dispatch_;
    }

    // Element-local picking refinement (0 = the element itself).
    [[nodiscard]] std::expected<std::uint32_t, ui::boundary::Error> hit_test_part(float local_x,
                                                                                  float local_y);

    [[nodiscard]] std::expected<bool, ui::boundary::Error> test_command(std::string_view name,
                                                                        const TestArgs& args);

    // The element's accessibility refinement (spec section 10, slice 4): `builder` is seeded from
    // the manifest defaults, then the attached element's `on_semantics` refines or clears it
    // (Attached and Parked -> the hook runs; Disabled -> seeded defaults only, the hook is NOT
    // called; Detached -> `TESSERA_ELEMENT_NOT_ATTACHED`, builder untouched). A throwing hook
    // disables the element and returns `TESSERA_ELEMENT_EXCEPTION`, like the other virtuals.
    [[nodiscard]] std::expected<void, ui::boundary::Error> semantics(SemanticsBuilder& builder);

    // The borrowed diagnostics recorder for the `element.*` trace spans (spec section 11.5): the
    // caller attaches the recorder it already answers `trace` requests from, and clears it - or
    // destroys the host - before the recorder dies. Null recorder -> spans record nothing; the
    // matching `ui::perf` counters bump either way (see the file comment).
    void set_trace_recorder(diagnostics::TraceRecorder* recorder) noexcept {
        trace_recorder_ = recorder;
    }
    [[nodiscard]] diagnostics::TraceRecorder* trace_recorder() noexcept {
        return trace_recorder_;
    }
    [[nodiscard]] const diagnostics::TraceRecorder* trace_recorder() const noexcept {
        return trace_recorder_;
    }

    // Render the element into an already-open offscreen pass (section 6, slice 5 as built):
    // `context` carries the pass's `commands` plus the logical viewport, pixel size, frame and an
    // idempotent `request_render` the bridge wires. The host opens and closes nothing: the bridge
    // owns the target, the pass, the submission, the readback and the upload texture. Suppressed
    // while parked (like update/resize/event); Detached/Disabled refuse with the gate code.
    // Reentrancy: `on_render` runs with the host's render guard held, so `update`, `resize` and
    // `detach` from inside it refuse with `TESSERA_ELEMENT_RENDER_REENTRANT` (counted on the
    // bridge, never a throw, never disabling); `request_render` on the context stays safe
    // (idempotent flag). A throw or an `Error` return disables the element with
    // `TESSERA_ELEMENT_EXCEPTION`/the returned code, like every other virtual boundary.
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    render(CustomElementRenderContext& context);

    // The render reentrancy guard (see `render`): true while `on_render` is in flight on this
    // host. The bridge refuses mutating routes while held.
    [[nodiscard]] bool in_render() const noexcept {
        return render_depth_ > 0;
    }

    // Host-authoritative snapshot (state/error/part) over the element's own fields; safe in every
    // state, including after detach (last state, empty fields) and while disabled.
    [[nodiscard]] CustomElementSnapshot snapshot() const;

    [[nodiscard]] std::expected<void, ui::boundary::Error> park();
    [[nodiscard]] std::expected<void, ui::boundary::Error> unpark();

    // `on_detach` exactly once; a throw becomes the returned `Error` and detach still completes.
    // Idempotent: a second call is a success no-op.
    [[nodiscard]] std::expected<void, ui::boundary::Error> detach();

    [[nodiscard]] ElementState state() const {
        return state_;
    }
    [[nodiscard]] bool is_attached() const {
        return instance_ != nullptr;
    }
    [[nodiscard]] bool is_disabled() const {
        return state_ == ElementState::Disabled;
    }
    [[nodiscard]] const ElementManifest* manifest() const {
        return manifest_;
    }
    [[nodiscard]] const std::optional<ui::boundary::Error>& error() const {
        return error_;
    }
    [[nodiscard]] CustomElement* instance() {
        return instance_.get();
    }
    [[nodiscard]] const CustomElement* instance() const {
        return instance_.get();
    }

private:
    template<typename Deliver>
    [[nodiscard]] std::expected<EventResult, ui::boundary::Error>
    deliver_input(std::uint64_t frame_index, Deliver&& deliver);
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    gate_live(std::string_view operation) const;
    void disable(ui::boundary::Error error);
    // Seeds `builder` from the borrowed manifest (the disabled/detached defaults source and the
    // first step of every live `semantics` call). A null manifest (never attached, or detached
    // through `detach()` which clears it) seeds nothing.
    void seed_semantics(SemanticsBuilder& builder) const noexcept;

    const ElementRegistry& registry_;
    const ElementManifest* manifest_ = nullptr;
    std::unique_ptr<CustomElement> instance_;
    ElementState state_ = ElementState::Detached;
    std::optional<ui::boundary::Error> error_;
    CustomEventDispatch dispatch_;
    std::string last_event_;
    std::uint32_t last_part_ = 0;
    PropertyBag stamped_props_;
    // The borrowed span recorder (null = spans record nothing). Cleared by the caller before the
    // recorder dies, exactly like the scene bridge's borrowed `InputRouter`.
    diagnostics::TraceRecorder* trace_recorder_ = nullptr;
    // Reentrancy depth of `on_render` (see `render`): the bridge's mutating routes check it.
    int render_depth_ = 0;
};

} // namespace tessera::element
