// SPDX-License-Identifier: MIT

#include "expr_walk.hpp"

namespace tessera::compiler::rules {

bool is_ref_host_method(std::string_view name) noexcept {
    // `scrollTo`/`scrollBy` (issue #1617) join `scrollIntoView` (ADR-110): the arguments ride the
    // action's `args` list like a service call's, so they lower as pure expressions.
    return name == "focus" || name == "blur" || name == "scrollIntoView" || name == "scrollTo" ||
           name == "scrollBy";
}

} // namespace tessera::compiler::rules
