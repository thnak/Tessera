// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/module.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Which state is secret because a secure text field fills it (decisions/ADR-164). Serialized state,
// tree dumps and service traces leave these values out.
namespace tessera::compiler::ir {

// A secret the program itself writes somewhere durable: kept (it is the app's write), reported.
struct SecretWarning {
    std::string code;
    std::string message;
};

struct SecretReport {
    // "<service type>.<method>" to one bit per argument that carries a secret.
    std::map<std::string, std::uint64_t, std::less<>> arguments;
    // The `useStorage` keys of secret cells, which a state snapshot leaves out.
    std::set<std::string, std::less<>> storage_keys;
    std::vector<SecretWarning> warnings;

    [[nodiscard]] std::uint64_t secret_arguments(std::string_view type,
                                                 std::string_view method) const;
};

// Sets `State::secret`, `AnimatedValue::secret` and `Node::secret_text` on `module` (derived
// annotations, never serialized) and returns the rest. Idempotent.
SecretReport annotate_secrets(const IrModule& module);

} // namespace tessera::compiler::ir
