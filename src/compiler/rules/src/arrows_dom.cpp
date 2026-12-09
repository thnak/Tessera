// SPDX-License-Identifier: MIT

#include "expr_walk.hpp"

namespace tessera::compiler::rules {

bool is_ref_host_method(std::string_view name) noexcept {
    return name == "focus" || name == "blur" || name == "scrollIntoView";
}

} // namespace tessera::compiler::rules
