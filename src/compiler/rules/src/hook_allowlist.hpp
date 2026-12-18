// SPDX-License-Identifier: MIT

// The project hook allowlist (`tessera.json` `ui.hooks`, project-config-v1.md, issue #1559).

#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <string_view>

namespace tessera::compiler::rules {

struct Context;

// Reports `TESSERA_REACT_HOOK_NOT_ALLOWED` when `name` is a known hook and the project's allowlist
// is active and omits it. Severity follows `ui.hooks.strict`; the hook still lowers normally.
void check_hook_allowed(Context& ctx, std::string_view name, jsx::Span span);

} // namespace tessera::compiler::rules
