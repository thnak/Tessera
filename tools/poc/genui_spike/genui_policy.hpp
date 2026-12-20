// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/node.hpp"

#include <optional>
#include <string>

namespace tessera::genui_spike {

// The first external URL an attribute of this subtree carries (ADR-122 decision 3: no external URL
// attribute unless the host grants it). Only attributes are read: a Text may show a URL as text.
[[nodiscard]] std::optional<std::string> external_url_in(const compiler::ir::Node& node);

} // namespace tessera::genui_spike
