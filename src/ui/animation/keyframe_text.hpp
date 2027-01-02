// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/var/property_registration.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::animation {

// The effective @property registration for `property`, or null (a later registration wins).
[[nodiscard]] const style::PropertyRegistration*
find_keyframe_registration(const std::vector<style::PropertyRegistration>* registrations,
                           std::string_view property);

// Formats a numeric value to four decimals, trimming trailing zeroes.
void format_keyframe_number_into(std::string& out, double value);

// Samples `z-index`: both endpoints must be integers (`auto` is not, and stays discrete).
// Writes the integer nearest the blend, halves towards +infinity (CSS Values 4 section 9), into
// `out` and returns it in `value`.
[[nodiscard]] bool interpolate_z_index_into(std::string& out, std::string_view from,
                                            std::string_view to, double t, float& value);

// Writes a text-interpolated keyframe value into `out` in place (reusing its buffer).
std::string& interpolate_keyframe_value_into(std::string& out, std::string_view property,
                                             std::string_view from, std::string_view to, double t,
                                             const style::PropertyRegistration* registration);

} // namespace tessera::ui::animation
