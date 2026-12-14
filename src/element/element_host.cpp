// SPDX-License-Identifier: MIT
//
// Lifecycle driver (spec sections 5, 9, 12); see element_host.hpp. Every virtual call is wrapped:
// a throw becomes a `TESSERA_ELEMENT_EXCEPTION` `Error` and the element is disabled (or, during
// attach, discarded); `on_detach` runs exactly once per attach.

#include "tessera/element/element_host.hpp"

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

} // namespace

ElementHost::~ElementHost() {
    if (instance_ != nullptr) {
        try {
            instance_->on_detach();
        } catch (...) {
            // A destructor cannot report; the failure is swallowed (detach() is the reporting path).
        }
    }
}

std::expected<void, ui::boundary::Error>
ElementHost::gate_live(std::string_view operation) const {
    if (state_ == ElementState::Disabled) {
        return std::unexpected(
            make_error("TESSERA_ELEMENT_DISABLED",
                       std::string(operation) + ": element `" +
                           (manifest_ != nullptr ? manifest_->id : std::string()) +
                           "` is disabled after an earlier failure"));
    }
    if (instance_ == nullptr) {
        return std::unexpected(make_error(
            "TESSERA_ELEMENT_NOT_ATTACHED",
            std::string(operation) + ": no element is attached (call attach first)"));
    }
    return {};
}

void ElementHost::disable(ui::boundary::Error error) {
    error_ = std::move(error);
    state_ = ElementState::Disabled;
}

std::expected<void, ui::boundary::Error> ElementHost::attach(const ElementManifest& manifest,
                                                            CustomElementContext& context) {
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
        return std::unexpected(make_error("TESSERA_ELEMENT_UNKNOWN_ID",
                                          "attach: no factory registered for element id `" +
                                              manifest.id + "`"));
    }
    std::unique_ptr<CustomElement> instance;
    try {
        instance = factory();
    } catch (const std::exception& exception) {
        return std::unexpected(make_error("TESSERA_ELEMENT_EXCEPTION",
                                          "attach: factory for `" + manifest.id +
                                              "` threw: " + exception_text(exception.what())));
    } catch (...) {
        return std::unexpected(make_error(
            "TESSERA_ELEMENT_EXCEPTION",
            "attach: factory for `" + manifest.id + "` threw an unknown exception"));
    }
    if (instance == nullptr) {
        return std::unexpected(make_error("TESSERA_ELEMENT_FACTORY_FAILED",
                                          "attach: factory for `" + manifest.id +
                                              "` returned null"));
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
                                                            float scale, bool visible, bool focused,
                                                            FrameInfo frame) {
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
                           "update: element `" + manifest_->id + "` threw: " +
                               exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "update: element `" + manifest_->id +
                               "` threw an unknown exception"));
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
                           "resize: element `" + manifest_->id + "` threw: " +
                               exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "resize: element `" + manifest_->id +
                               "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    if (!result) {
        disable(result.error());
        return std::unexpected(*error_);
    }
    return {};
}

std::expected<EventResult, ui::boundary::Error>
ElementHost::dispatch_event(const ElementEvent& event) {
    if (auto gated = gate_live("event"); !gated) {
        return std::unexpected(gated.error());
    }
    dispatch_.reset();
    if (state_ == ElementState::Parked) {
        return EventResult::Ignored; // suppressed while parked
    }
    EventResult result = EventResult::Ignored;
    try {
        result = instance_->on_event(event, dispatch_);
    } catch (const std::exception& exception) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "event: element `" + manifest_->id + "` threw: " +
                               exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "event: element `" + manifest_->id +
                               "` threw an unknown exception"));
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
                           "hit_test_part: element `" + manifest_->id + "` threw: " +
                               exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "hit_test_part: element `" + manifest_->id +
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
    bool handled = false;
    try {
        handled = instance_->on_test_command(name, args);
    } catch (const std::exception& exception) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "test_command: element `" + manifest_->id + "` threw: " +
                               exception_text(exception.what())));
        return std::unexpected(*error_);
    } catch (...) {
        disable(make_error("TESSERA_ELEMENT_EXCEPTION",
                           "test_command: element `" + manifest_->id +
                               "` threw an unknown exception"));
        return std::unexpected(*error_);
    }
    return handled;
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
        thrown = make_error("TESSERA_ELEMENT_EXCEPTION",
                            "detach: element `" +
                                (detached_manifest != nullptr ? detached_manifest->id
                                                              : std::string()) +
                                "` threw in on_detach: " + exception_text(exception.what()));
    } catch (...) {
        thrown = make_error("TESSERA_ELEMENT_EXCEPTION",
                            "detach: element `" +
                                (detached_manifest != nullptr ? detached_manifest->id
                                                              : std::string()) +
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
