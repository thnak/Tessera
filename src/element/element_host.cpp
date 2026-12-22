// SPDX-License-Identifier: MIT
//
// Lifecycle driver (spec sections 5, 6, 9, 12); see element_host.hpp. Every virtual call is
// wrapped: a throw becomes a `TESSERA_ELEMENT_EXCEPTION` `Error` and the element is disabled
// (or, during attach, discarded); `on_detach` runs exactly once per attach. Trace spans
// (section 11.5, slice 4): each driven call records its `element.*` span on the borrowed
// diagnostics recorder (when the caller attached one) and bumps the matching `ui::perf` counter
// - the RAII `TraceSpan` is declared before the gate checks so even a refused call leaves its
// span. Slice 5 drives `on_render` from `ElementHost::render` (the `element.render` span and
// counter land here with it).

#include "tessera/diagnostics/trace.hpp"
#include "tessera/element/element_host.hpp"
#include "tessera/ui/perf_counters.hpp"

#include <exception>
#include <utility>

namespace tessera::element {
namespace {

ui::boundary::Error make_error(std::string code, std::string message) {
    ui::boundary::Error error;
    error.code = std::move(code);
    error.message = std::move(message);
    error.kind = ui::boundary::ErrorClass::Recoverable;
    return error;
}

std::string exception_text(const char* what) {
    return what != nullptr && what[0] != '\0' ? what : "unknown exception";
}

// One `element.*` span (spec section 11.5): a `TraceSpan` window on the host's borrowed recorder
// when one is attached, plus the unconditional `ui::perf` counter. With tracing compiled out the
// span records nothing and `frame`/`tick` are dropped by the no-op recorder - call sites stay
// identical. `frame` is the driving call's frame index where the call carries one (update); the
// recorder has no args map, so no uiId/componentId/nodeId rides the event.
class ElementSpan {
public:
    ElementSpan(diagnostics::TraceRecorder* recorder, std::string_view name,
                ui::perf::Counter counter, std::uint64_t frame = 0) {
        // emplace, not a ternary: the span is not copyable and MSVC copies the optional there.
        if (recorder != nullptr) {
            span_.emplace(*recorder, name, diagnostics::TraceCategory::Frame, frame, 0);
        }
        (void)counter;
        ui::perf::bump(counter);
    }

private:
    std::optional<diagnostics::TraceSpan> span_;
};

} // namespace

ElementHost::~ElementHost() {
    if (instance_ != nullptr) {
        try {
            instance_->on_detach();
        } catch (...) {
            // A destructor cannot report; the failure is swallowed (detach() is the reporting
            // path).
        }
    }
}

std::expected<void, ui::boundary::Error> ElementHost::gate_live(std::string_view operation) const {
    if (state_ == ElementState::Disabled) {
        return std::unexpected(make_error(
            "TESSERA_ELEMENT_DISABLED", std::string(operation) + ": element `" +
                                            (manifest_ != nullptr ? manifest_->id : std::string()) +
                                            "` is disabled after an earlier failure"));
    }
    if (instance_ == nullptr) {
        return std::unexpected(
            make_error("TESSERA_ELEMENT_NOT_ATTACHED",
                       std::string(operation) + ": no element is attached (call attach first)"));
    }
    return {};
}

void ElementHost::seed_semantics(SemanticsBuilder& builder) const noexcept {
    if (manifest_ == nullptr) {
        return;
    }
    builder.role = manifest_->semantics.role;
    builder.name = manifest_->semantics.name;
    builder.value = manifest_->semantics.value;
    builder.description = manifest_->semantics.description;
}

void ElementHost::disable(ui::boundary::Error error) {
    error_ = std::move(error);
    state_ = ElementState::Disabled;
}

std::expected<void, ui::boundary::Error> ElementHost::attach(const ElementManifest& manifest,
                                                             CustomElementContext& context) {
    const ElementSpan span(trace_recorder_, "element.attach", ui::perf::Counter::ElementAttach,
                           context.frame().frame_index);
    if (instance_ != nullptr || state_ == ElementState::Disabled) {
        return std::unexpected(make_error(
            "TESSERA_ELEMENT_ALREADY_ATTACHED",
            "attach: an element is already attached (detach it first); element `" +
                (manifest_->id.empty() ? std::string("<none>") : manifest_->id) + "` is live"));
    }
    if (auto valid = validate_manifest(manifest); !valid) {
        return valid;
    }
    const ElementFactory factory = registry_.find(manifest.id);
    if (factory == nullptr) {
        return std::unexpected(
            make_error("TESSERA_ELEMENT_UNKNOWN_ID",
                       "attach: no factory registered for element id `" + manifest.id + "`"));
    }
    std::unique_ptr<CustomElement> instance;
    try {
        instance = factory();
    } catch (const std::exception& exception) {
        return std::unexpected(make_error("TESSERA_ELEMENT_EXCEPTION",
                                          "attach: factory for `" + manifest.id +
                                              "` threw: " + exception_text(exception.what())));
    } catch (...) {
        return std::unexpected(
            make_error("TESSERA_ELEMENT_EXCEPTION",
                       "attach: factory for `" + manifest.id + "` threw an unknown exception"));
    }
    if (instance == nullptr) {
        return std::unexpected(
            make_error("TESSERA_ELEMENT_FACTORY_FAILED",
                       "attach: factory for `" + manifest.id + "` returned null"));
    }
    instance->set_manifest(&manifest);
    auto result = instance->on_attach(context);
    if (!result) {
        return std::unexpected(std::move(result.error()));
    }
    manifest_ = &manifest;
    instance_ = std::move(instance);
    state_ = ElementState::Attached;
    error_.reset();
    last_event_.clear();
    last_part_ = 0;
    stamped_props_ = PropertyBag{};
    return {};
}

std::expected<void, ui::boundary::Error> ElementHost::update(const PropertyBag& props,
                                                             rendering::rhi::Extent2D logical_size,
                                                             float scale, bool visible,
                                                             bool focused, FrameInfo frame) {
    const ElementSpan span(trace_recorder_, "element.update", ui::perf::Counter::ElementUpdate,
                           frame.frame_index);
    if (auto gated = gate_live("update"); !gated) {
        return gated;
    }
    if (state_ == ElementState::Parked) {
        return {}; // suppressed while parked (host half of ADR-087)
    }
    stamped_props_ = props;
    if (auto valid = stamped_props_.validate(*manifest_); !valid) {
        return valid;
    }
    stamped_props_.complete_with_defaults(*manifest_);
    CustomElementUpdate payload;
    payload.props = &stamped_props_;
    payload.logical_size = logical_size;
    payload.scale = scale;
    payload.visible = visible;
    payload.focused = focused;
    payload.frame = frame;
    std::expected<void, ui::boundary::Error> result;
    try {
        result = instance_->on_update(payload);
    } catch (const std::exception& exception) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "update: element `" + manifest_->id +
                               "` threw: " + exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "update: element `" + manifest_->id + "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    if (!result) {
        disable(result.error());
        return std::unexpected(*error_);
    }
    return {};
}

std::expected<void, ui::boundary::Error> ElementHost::resize(rendering::rhi::Extent2D pixel_size) {
    if (auto gated = gate_live("resize"); !gated) {
        return gated;
    }
    if (state_ == ElementState::Parked) {
        return {}; // suppressed while parked
    }
    std::expected<void, ui::boundary::Error> result;
    try {
        result = instance_->on_resize(pixel_size);
    } catch (const std::exception& exception) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "resize: element `" + manifest_->id +
                               "` threw: " + exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "resize: element `" + manifest_->id + "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    if (!result) {
        disable(result.error());
        return std::unexpected(*error_);
    }
    return {};
}

template<typename Deliver>
std::expected<EventResult, ui::boundary::Error>
ElementHost::deliver_input(std::uint64_t frame_index, Deliver&& deliver) {
    const ElementSpan span(trace_recorder_, "element.event", ui::perf::Counter::ElementEvent,
                           frame_index);
    if (auto gated = gate_live("event"); !gated) {
        return std::unexpected(gated.error());
    }
    dispatch_.reset();
    if (state_ == ElementState::Parked) {
        return EventResult::Ignored; // suppressed while parked
    }
    EventResult result = EventResult::Ignored;
    try {
        result = deliver(*instance_);
    } catch (const std::exception& exception) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "event: element `" + manifest_->id +
                               "` threw: " + exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "event: element `" + manifest_->id + "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    if (!dispatch_.emitted().empty()) {
        last_event_ = dispatch_.emitted().back().name;
    }
    if (dispatch_.propagation_stopped()) {
        return EventResult::HandledAndStop;
    }
    return result;
}

std::expected<EventResult, ui::boundary::Error>
ElementHost::dispatch_event(const ElementEvent& event) {
    return deliver_input(event.frame.frame_index, [&](CustomElement& element) {
        return element.on_event(event, dispatch_);
    });
}

std::expected<EventResult, ui::boundary::Error>
ElementHost::dispatch_gesture(const ElementGestureEvent& event) {
    return deliver_input(event.frame.frame_index, [&](CustomElement& element) {
        return element.on_gesture(event, dispatch_);
    });
}

std::expected<std::uint32_t, ui::boundary::Error> ElementHost::hit_test_part(float local_x,
                                                                             float local_y) {
    if (auto gated = gate_live("hit_test_part"); !gated) {
        return std::unexpected(gated.error());
    }
    std::uint32_t part = 0;
    try {
        part = instance_->hit_test_part(local_x, local_y);
    } catch (const std::exception& exception) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "hit_test_part: element `" + manifest_->id +
                               "` threw: " + exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION", "hit_test_part: element `" + manifest_->id +
                                                            "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    last_part_ = part;
    return part;
}

std::expected<bool, ui::boundary::Error> ElementHost::test_command(std::string_view name,
                                                                   const TestArgs& args) {
    if (auto gated = gate_live("test_command"); !gated) {
        return std::unexpected(gated.error());
    }
#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    bool handled = false;
    try {
        handled = instance_->on_test_command(name, args);
    } catch (const std::exception& exception) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "test_command: element `" + manifest_->id +
                               "` threw: " + exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION", "test_command: element `" + manifest_->id +
                                                            "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    return handled;
#else
    (void)name;
    (void)args;
    return std::unexpected(make_error("TESSERA_ELEMENT_TEST_HOOKS_DISABLED",
                                      "test_command: test hooks are compiled out of this build "
                                      "(TESSERA_ENABLE_ELEMENT_TEST_HOOKS)"));
#endif
}

std::expected<void, ui::boundary::Error> ElementHost::semantics(SemanticsBuilder& builder) {
    if (state_ == ElementState::Disabled) {
        // The instance already failed once; its manifest is the last trustworthy answer (spec
        // section 10, slice 4 decision). The hook is not called again - a second virtual call
        // into broken code may throw again for no gain. `manifest_` still borrows the manifest
        // here (only detach clears it), so the seeds are the manifest defaults.
        seed_semantics(builder);
        return {};
    }
    if (auto gated = gate_live("semantics"); !gated) {
        return gated; // Detached: `TESSERA_ELEMENT_NOT_ATTACHED`, builder untouched
    }
    seed_semantics(builder);
    // Parked still runs the hook: a parked element is a rendered node whose semantics snapshot
    // must stay current (update/resize/event are the suppressed calls, section 9 park half).
    try {
        instance_->on_semantics(builder);
    } catch (const std::exception& exception) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "semantics: element `" + manifest_->id +
                               "` threw: " + exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION", "semantics: element `" + manifest_->id +
                                                            "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    return {};
}

std::expected<void, ui::boundary::Error> ElementHost::render(CustomElementRenderContext& context) {
    const ElementSpan span(trace_recorder_, "element.render", ui::perf::Counter::ElementRender,
                           context.frame().frame_index);
    if (auto gated = gate_live("render"); !gated) {
        return gated;
    }
    if (state_ == ElementState::Parked) {
        return {}; // suppressed while parked (the hook never fires either)
    }
    if (context.commands() == nullptr) {
        return std::unexpected(
            make_error("TESSERA_ELEMENT_RENDER_NO_COMMANDS",
                       "render: element `" + manifest_->id + "` got no command list"));
    }
    std::expected<void, ui::boundary::Error> result;
    ++render_depth_;
    try {
        result = instance_->on_render(context);
    } catch (const std::exception& exception) {
        --render_depth_;
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "render: element `" + manifest_->id +
                               "` threw: " + exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        --render_depth_;
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "render: element `" + manifest_->id + "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    --render_depth_;
    if (!result) {
        disable(result.error());
        return std::unexpected(*error_);
    }
    return {};
}

CustomElementSnapshot ElementHost::snapshot() const {
    CustomElementSnapshot snap;
    if (manifest_ != nullptr) {
        snap.element_id = manifest_->id;
    }
    snap.state = state_;
    snap.part_id = last_part_;
    snap.last_event = last_event_;
    if (error_) {
        snap.error = error_->message;
    }
    if (instance_ != nullptr) {
        try {
            CustomElementSnapshot inner = instance_->snapshot();
            if (snap.element_id.empty()) {
                snap.element_id = inner.element_id;
            }
            snap.fields = std::move(inner.fields);
            if (!inner.last_event.empty()) {
                snap.last_event = inner.last_event;
            }
        } catch (...) {
            // A throwing snapshot reports the host state only; it never escapes.
        }
    }
    return snap;
}

std::expected<void, ui::boundary::Error> ElementHost::park() {
    if (auto gated = gate_live("park"); !gated) {
        return gated;
    }
    state_ = ElementState::Parked;
    return {};
}

std::expected<void, ui::boundary::Error> ElementHost::unpark() {
    if (auto gated = gate_live("unpark"); !gated) {
        return gated;
    }
    if (state_ == ElementState::Parked) {
        state_ = ElementState::Attached;
    }
    return {};
}

std::expected<void, ui::boundary::Error> ElementHost::detach() {
    const ElementSpan span(trace_recorder_, "element.detach", ui::perf::Counter::ElementDetach);
    if (instance_ == nullptr) {
        manifest_ = nullptr;
        state_ = ElementState::Detached;
        error_.reset();
        return {};
    }
    std::unique_ptr<CustomElement> instance = std::move(instance_);
    const ElementManifest* detached_manifest = manifest_;
    manifest_ = nullptr;
    instance->set_manifest(nullptr);
    std::optional<ui::boundary::Error> thrown;
    try {
        instance->on_detach();
    } catch (const std::exception& exception) {
        thrown =
            make_error("TESSERA_ELEMENT_EXCEPTION",
                       "detach: element `" +
                           (detached_manifest != nullptr ? detached_manifest->id : std::string()) +
                           "` threw in on_detach: " + exception_text(exception.what()));
    } catch (...) {
        thrown =
            make_error("TESSERA_ELEMENT_EXCEPTION",
                       "detach: element `" +
                           (detached_manifest != nullptr ? detached_manifest->id : std::string()) +
                           "` threw an unknown exception in on_detach");
    }
    state_ = ElementState::Detached;
    error_.reset();
    last_event_.clear();
    last_part_ = 0;
    stamped_props_ = PropertyBag{};
    if (thrown) {
        return std::unexpected(*thrown);
    }
    return {};
}

} // namespace tessera::element
