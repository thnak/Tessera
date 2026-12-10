// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/stage/builder.hpp"

#include <string>
#include <string_view>

namespace tessera::stage {

// Empty when `v` is a valid value for `spec`, otherwise why not. Pure; shared by the builder walk.
[[nodiscard]] std::string prop_value_problem(const PropSpec& spec, const PropValue& v);

[[nodiscard]] bool blank(std::string_view s) noexcept;

// Frame expressions (builder_frame.cpp). A copy of the tree in which every clock driven prop holds
// its value at the zero clock, so the rest of the build sees static values.
[[nodiscard]] ElementNode with_initial_values(const ElementNode& node);
// Empty when the frame programs of `p` fit the prop; otherwise "target:", "shape:" or "program:"
// followed by the reason.
[[nodiscard]] std::string frame_prop_problem(const ElementSpec& spec, const PropSpec& ps,
                                             const ElementProp& p);
// Fills `out` for a clock driven prop of the object `h`; false when the prop is not drivable.
[[nodiscard]] bool make_frame_binding(const ElementSpec& spec, const PropSpec& ps,
                                      const ElementProp& p, Handle h, const std::string& path,
                                      FrameBinding& out);

} // namespace tessera::stage
