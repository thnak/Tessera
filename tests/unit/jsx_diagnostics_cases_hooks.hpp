// SPDX-License-Identifier: MIT

#pragma once

// The fixture of `TESSERA_REACT_HOOK_NOT_ALLOWED` (project-config-v1.md `ui.hooks`, issue #1559),
// kept beside jsx_diagnostics_cases.hpp, which is at its line limit. The `kHookPolicy` entry runs
// the rules with an allowlist that omits `useState`.

#include "jsx_diagnostics_cases.hpp"

namespace jsx_registry {

inline const std::vector<Case> kHookCases = {
    fixture("TESSERA_REACT_HOOK_NOT_ALLOWED", "react-hook-not-allowed", Entry::kHookPolicy,
            "function A() {\n"
            "  const [n, setN] = useState<int>(0);\n"
            "  return <View/>;\n"
            "}\n",
            35, 8, 2),
};

} // namespace jsx_registry
