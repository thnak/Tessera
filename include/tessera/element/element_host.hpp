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

#pragma once

#include "tessera/element/context.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/boundary/error.hpp"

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
    [[nodiscard]] const CustomEventDispatch& dispatch() const {
        return dispatch_;
    }

    // Element-local picking refinement (0 = the element itself).
    [[nodiscard]] std::expected<std::uint32_t, ui::boundary::Error> hit_test_part(float local_x,
                                                                                  float local_y);

    [[nodiscard]] std::expected<bool, ui::boundary::Error> test_command(std::string_view name,
                                                                        const TestArgs& args);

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
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    gate_live(std::string_view operation) const;
    void disable(ui::boundary::Error error);

    const ElementRegistry& registry_;
    const ElementManifest* manifest_ = nullptr;
    std::unique_ptr<CustomElement> instance_;
    ElementState state_ = ElementState::Detached;
    std::optional<ui::boundary::Error> error_;
    CustomEventDispatch dispatch_;
    std::string last_event_;
    std::uint32_t last_part_ = 0;
    PropertyBag stamped_props_;
};

} // namespace tessera::element
