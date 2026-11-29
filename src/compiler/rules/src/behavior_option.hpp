// SPDX-License-Identifier: MIT

#pragma once

#include "reporter.hpp"

namespace tessera::compiler::rules {

// Checks one written option of a behavior hook against its manifest field: a callback option is an
// arrow or a name taking no more parameters than the manifest payload, and a value option is never
// an arrow. Reports `TESSERA_REACT_HOOK_ARG` and returns false on a violation.
bool check_option_value(Context& ctx, const jsx::HookEntry& hook, const jsx::HookParam& field,
                        const jsx::ObjectProperty& property);

} // namespace tessera::compiler::rules
