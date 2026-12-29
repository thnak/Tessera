// SPDX-License-Identifier: MIT

#pragma once

// The fixtures of the `TESSERA_REACT_HELPER_*` codes of ADR-128 (pure project helpers), kept beside
// jsx_diagnostics_cases.hpp, which is at its line limit. The registry test merges both tables.

#include "jsx_diagnostics_cases.hpp"

namespace jsx_registry {

inline const std::vector<Case> kHelperCases = {
    fixture("TESSERA_REACT_HELPER_FORM", "react-helper-form", Entry::kExpansion,
            "function half(value: int) {\n"
            "  return value;\n"
            "}\n",
            9, 4, 1),
    fixture("TESSERA_REACT_HELPER_IMPURE", "react-helper-impure", Entry::kExpansion,
            "function title(text: string): string {\n"
            "  return text + document;\n"
            "}\n",
            55, 8, 2),
    fixture("TESSERA_REACT_HELPER_CALL", "react-helper-call", Entry::kExpansion,
            "function twice(value: int): int {\n"
            "  return value + value;\n"
            "}\n"
            "function A() {\n"
            "  return <View style={{ width: twice() }}/>;\n"
            "}\n",
            106, 7, 5),
    fixture("TESSERA_REACT_HELPER_RECURSION", "react-helper-recursion", Entry::kExpansion,
            "function down(n: int): int {\n"
            "  return n < 1 ? 0 : down(n - 1);\n"
            "}\n",
            50, 4, 2),
    fixture("TESSERA_REACT_HELPER_SIZE", "react-helper-size", Entry::kExpansion,
            "function four(a: int): int {\n"
            "  return a + a + a + a;\n"
            "}\n"
            "function A({ n }: P) {\n"
            "  return <View style={{ width: four(four(four(four(four(n))))) }}/>;\n"
            "}\n",
            109, 31, 5),
};

} // namespace jsx_registry
