// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/property_registry.hpp"

// The `container` shorthand the property registry delegates (stylesheet-v1 section 10, issue
// #1307).
namespace tessera::ui::style {

// `container: <container-name> [ / <container-type> ]`. The name is `none` or one or more custom
// identifiers; the type is `normal`, `size` or `inline-size`. Both longhands are always emitted, so
// an omitted type resets `container-type` to `normal`, as the CSS shorthand does. A malformed value
// (a stray slash, an unknown type, `none` mixed with names, a reserved word or non-identifier as a
// name) drops the whole declaration with a diagnostic instead of applying half of it.
[[nodiscard]] PropertyExpansionResult expand_container_shorthand(const Declaration& declaration);

} // namespace tessera::ui::style
