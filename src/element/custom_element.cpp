// SPDX-License-Identifier: MIT
//
// Default base behaviors (spec sections 5, 10, 11.5); see custom_element.hpp.

#include "tessera/element/custom_element.hpp"

namespace tessera::element {

void CustomElement::on_semantics(SemanticsBuilder& builder) {
    if (manifest_ == nullptr) {
        return;
    }
    if (builder.role.empty()) {
        builder.role = manifest_->semantics.role;
    }
    if (builder.name.empty()) {
        builder.name = manifest_->semantics.name;
    }
    if (builder.value.empty()) {
        builder.value = manifest_->semantics.value;
    }
    if (builder.description.empty()) {
        builder.description = manifest_->semantics.description;
    }
}

CustomElementSnapshot CustomElement::snapshot() const {
    CustomElementSnapshot snap;
    if (manifest_ != nullptr) {
        snap.element_id = manifest_->id;
    }
    return snap;
}

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
bool CustomElement::on_test_command(std::string_view, const TestArgs&) {
    return false;
}
#endif

std::uint32_t CustomElement::hit_test_part(float, float) const {
    return 0;
}

EventResult CustomElement::on_gesture(const ElementGestureEvent&, CustomEventDispatch&) {
    return EventResult::Ignored;
}

} // namespace tessera::element
