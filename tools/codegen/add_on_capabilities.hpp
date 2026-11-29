// SPDX-License-Identifier: MIT

#pragma once

#include "add_on_load.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Checks the `capabilities` of loaded add-ons (ADR-082 section 4,
// docs/specs/add-on-manifest-v1.md): each name must be a permission of docs/specs/permissions-v1.md
// section 3, and each must be accepted by the application's `tessera.json` `permissions`. This is a
// review and audit aid, not a sandbox: native add-on code runs with the application's full rights.
namespace tessera::compiler::codegen::cli::internal {

struct CapabilityFinding {
    bool is_error = true;
    std::string code;
    std::string text; // without the `tessera.json:1:1:` location prefix
};

// `accepted` is `ProjectIdentity::permissions`, the mask built from `tessera.json` `permissions`.
// Findings come in `add_ons` order, then declaration order. Pure: no file, no driver state.
[[nodiscard]] std::vector<CapabilityFinding>
check_add_on_capabilities(const std::vector<LoadedAddOn>& add_ons, std::uint64_t accepted);

// The contribution kinds of an add-on that can reach the platform and so imply a capability:
// `service`, `shader` and `native`, comma separated; empty when it contributes none of them.
[[nodiscard]] std::string capability_implying_kinds(const AddOnManifest& manifest);

} // namespace tessera::compiler::codegen::cli::internal
