// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/source_map.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::rules {

// One `const save = useMutation(api.method, { onSuccess, onError, invalidates })` call in its
// accepted form (ADR-115, issue #1525). The analyzer records what the call wrote; lowering turns it
// into an IR `mutations` entry. The service and method are resolved against the project's services
// manifest by `check_mutation_services`, after `check_services` declared the bindings.
struct MutationInfo {
    std::size_t statement = 0;             // index into the component body
    std::string name;                      // `save`
    std::string service_binding;           // the `useService` binding (`api`)
    std::string method;                    // `saveItem`
    const jsx::Expr* on_success = nullptr; // a parameterless arrow, or null
    const jsx::Expr* on_error = nullptr;
    std::vector<std::string> invalidates; // resource binding names, in written order
    // The service method's declared parameters (`ui/services.json`), name and IR type, in call
    // order: a `mutate` call's arguments are keyed by these names.
    std::vector<std::pair<std::string, std::string>> params;
    jsx::Span span;
};

} // namespace tessera::compiler::rules
