// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace tessera::compiler::rules {

// One `useEffect` statement after the form and dependency checks.
struct EffectInfo {
    std::size_t statement = 0;                   // index into the component body
    const jsx::Expr* body = nullptr;             // the effect arrow
    const jsx::Expr* cleanup = nullptr;          // the cleanup arrow, or null
    std::string bind_id;                         // from `// Note: bind::id`, or empty
    const jsx::Expr* dependency_array = nullptr; // third argument of the call, or null
    // Issue #1524: the optional `onError` callback (fourth argument) of an async effect, or null.
    const jsx::Expr* on_error = nullptr;
    std::vector<std::string> dependencies; // names as written, in order
    std::vector<std::string> reads;        // required dependency names, first read first
    // The body (and its cleanup, if any) is made of setter and service calls only, so it needs no
    // `// Note: bind::<id>` region: lowering turns it into an inline handler (#1228, #1235).
    bool inline_body = false;
};

} // namespace tessera::compiler::rules
