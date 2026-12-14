// SPDX-License-Identifier: MIT
//
// Custom-event dispatch recording (spec section 8); see event.hpp.

#include "tessera/element/event.hpp"

#include <utility>

namespace tessera::element {

void CustomEventDispatch::emit(std::string name, std::vector<PropertyValue> fields) {
    emitted_.push_back(EmittedEvent{std::move(name), std::move(fields)});
}

void CustomEventDispatch::capture_pointer(std::uint32_t pointer_id) {
    captures_.push_back(pointer_id);
}

void CustomEventDispatch::release_pointer(std::uint32_t pointer_id) {
    releases_.push_back(pointer_id);
}

void CustomEventDispatch::request_focus() {
    focus_requested_ = true;
}

void CustomEventDispatch::prevent_default() {
    default_prevented_ = true;
}

void CustomEventDispatch::stop_propagation() {
    propagation_stopped_ = true;
}

void CustomEventDispatch::reset() {
    emitted_.clear();
    captures_.clear();
    releases_.clear();
    focus_requested_ = false;
    default_prevented_ = false;
    propagation_stopped_ = false;
}

std::optional<PropertyValue> test_arg(const TestArgs& args, std::string_view name) {
    for (const auto& [key, value] : args) {
        if (key == name) {
            return value;
        }
    }
    return std::nullopt;
}

} // namespace tessera::element
