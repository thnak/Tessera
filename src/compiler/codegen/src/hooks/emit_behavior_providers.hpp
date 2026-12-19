// SPDX-License-Identifier: MIT

// The code generator's behavior-provider table (docs/specs/behavior-hooks-v1.md section 3, issue
// #1559): the closed set of engine behaviors a generated base can attach, each with its own
// header and factory. A component that uses one behavior includes and links only that behavior's
// translation unit; the runtime registry stays for the name-based preview and tests.

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

// One engine behavior: its registry name, the header declaring it, and the namespace-qualified
// factory the generated base passes to `Instance::attach`.
struct BehaviorProvider {
    std::string_view name;
    std::string_view header;
    std::string_view factory;
};

// The provider `name` names, or null when no engine behavior has that registry name.
[[nodiscard]] const BehaviorProvider* find_behavior_provider(std::string_view name);

// Checks that every behavior the component declares names an engine behavior this generator can
// wire. Unknown names are TESSERA_BEHAVIOR_UNKNOWN, reported at generation time rather than
// silently leaving an `Instance` detached at run time.
[[nodiscard]] bool check_behavior_providers(const ir::Component& component, std::string& error);

// The engine headers the component's behaviors need, unique and sorted, in the `#include "..."`
// spelling (no quotes). Empty without behaviors.
[[nodiscard]] std::vector<std::string> behavior_headers(const ir::Component& component);

} // namespace tessera::compiler::codegen::internal
