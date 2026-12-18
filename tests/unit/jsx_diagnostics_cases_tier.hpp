// SPDX-License-Identifier: MIT

#pragma once

// ADR-140 section 1 (#1796): the compiled-tier diagnostics of the interpreted tier's dynamic
// features, kept beside jsx_diagnostics_cases.hpp, which is at its line limit. The interpreter
// tests exercise the same sources in the interpreted tier, where they parse and run.

#include "jsx_diagnostics_cases.hpp"

namespace jsx_registry {

inline const std::vector<Case> kTierCases = {
    fixture("TESSERA_TIER_DYNAMIC_ARRAY_IS_ARRAY", "tier-array-is-array", Entry::kExpression,
            "Array.isArray(x)", 0, 16),
    fixture("TESSERA_TIER_DYNAMIC_CAST", "tier-cast", Entry::kRules,
            "type Box = { n: int };\nconst b = 1 as Box;", 33, 8, 2),
    fixture("TESSERA_TIER_DYNAMIC_TUPLE", "tier-tuple", Entry::kType, "[int, string]", 0, 13),
    fixture("TESSERA_TIER_DYNAMIC_TYPE_GUARD", "tier-type-guard", Entry::kModule,
            "function isDog(v: int): v is Dog { return true; }", 24, 8),
    fixture("TESSERA_TIER_DYNAMIC_TYPEOF", "tier-typeof", Entry::kExpression, "typeof a", 0, 6),
    fixture("TESSERA_TIER_DYNAMIC_UNKNOWN", "tier-unknown", Entry::kType, "unknown", 0, 7),
};

} // namespace jsx_registry
