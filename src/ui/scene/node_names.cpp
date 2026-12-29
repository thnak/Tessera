// SPDX-License-Identifier: MIT
//
// The text overloads of `NodeNames`: they intern into the process-wide symbol and class-list
// tables, which node_identity.hpp deliberately does not include.

#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/ui/scene/node_identity.hpp"

#include <string_view>

namespace tessera::ui {

std::string_view NodeNames::element_id() const {
    return style::symbols().name(element_id_);
}

Dirty NodeNames::set_element_id(std::string_view id) {
    const style::Symbol next = style::symbols().intern(bounded_text(id, kMaxMetadataBytes));
    if (next == element_id_) {
        return Dirty::Clean;
    }
    element_id_ = next;
    return Dirty::Style;
}

std::string_view NodeNames::class_name() const {
    return style::class_lists().text(class_list_);
}

Dirty NodeNames::set_class_name(std::string_view class_name) {
    const style::ClassList next =
        style::class_lists().intern(bounded_text(class_name, kMaxClassListBytes));
    if (next == class_list_) {
        return Dirty::Clean;
    }
    class_list_ = next;
    return Dirty::Style;
}

} // namespace tessera::ui
