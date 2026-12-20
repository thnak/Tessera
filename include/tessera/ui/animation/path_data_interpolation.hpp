// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/path_data_value.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Typed `d` interpolation (issue #1322). CSS Masking 1 section 6.4 interpolates two path values
// only when their command lists match; this module parses once at prepare, blends the absolute
// points and formats the result, and never falls back to a discrete 50 % flip.
namespace tessera::ui::animation {

// The structured diagnostic code a rejected `d` pair reports. A pair whose command kinds or count
// differ is not a morph: the sampler holds the `from` value and counts the rejection, instead of
// switching at 50 %.
inline constexpr std::string_view kPathMorphDiagnosticCode = "TESSERA_SVG_PATH_MORPH";

// Process-wide count of rejected `d` pairs since startup (diagnostics and tests). Never reset;
// compare deltas.
[[nodiscard]] std::uint64_t path_data_morph_rejections() noexcept;

// True when the two values share a command list and can interpolate. `close` contributes its kind
// only; a count or kind mismatch is not a morph.
[[nodiscard]] bool path_data_morph_compatible(const style::PathDataValue& from,
                                              const style::PathDataValue& to) noexcept;

// The blended value at progress `t`, or nullopt when the command lists differ (or `t` is not
// finite). A rejection is counted through `path_data_morph_rejections`.
[[nodiscard]] std::optional<style::PathDataValue>
interpolate_path_data_typed(const style::PathDataValue& from, const style::PathDataValue& to,
                            double t);

// The canonical `d` text of a value: absolute commands, shortest trimmed `%.4f` coordinates.
void format_path_data_typed_into(std::string& out, const style::PathDataValue& value);

} // namespace tessera::ui::animation
