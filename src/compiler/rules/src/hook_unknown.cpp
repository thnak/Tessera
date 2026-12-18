// SPDX-License-Identifier: MIT

// The hook names a component may not call: unsupported React APIs, shim hooks written where the
// rewrite does not reach, timing APIs, and anything else starting with `use` that is not a core or
// manifest hook (jsx-subset-v1.md section 7). Split from hooks.cpp so the hook-form checks and the
// project allowlist keep that unit under the source-size limit.

#include "reporter.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::rules {

void report_unknown_hook(Context& ctx, std::string_view name, jsx::Span span) {
    // `useContext` is ADR-066 item 5 (its own pass, context.cpp); `useMemo`/`useCallback` stay
    // unsupported: a `const` of a pure expression covers the memo case, and a callback is a
    // handler.
    const bool unsupported = name == "useMemo" || name == "useCallback";
    if (unsupported) {
        ctx.error("TESSERA_REACT_UNSUPPORTED_API",
                  "`" + std::string(name) + "` is not supported in V1", span,
                  "compute the value in a `const`; state updates are batched already. A memo body "
                  "may be `{ const a = ...; return expr; }` (no other statement, no markup)");
        return;
    }
    // ADR-104 (and useNow, #1611): the shim pass rewrites these sugar hooks, so one that reaches
    // the rules is written in a place the rewrite does not cover.
    if (name == "useTimeout" || name == "useInterval" || name == "useDebouncedValue" ||
        name == "useNow") {
        ctx.error("TESSERA_REACT_UNKNOWN_HOOK",
                  "`" + std::string(name) + "` is not a built-in hook", span,
                  "write it as a component-body statement (`useInterval(tick, ms);`, `const now = "
                  "useNow(ms);`), or start the timer in an effect: `useEffect(() => { "
                  "setInterval(tick, ms); }, [ms]);` (ADR-104, jsx-subset-v1-jsx.md section 12.1)");
        return;
    }
    // ADR-090: a per-frame hook is the `requestAnimationFrame` family, not a typo.
    if (name == "useAnimationFrame" || name == "useFrame" || name == "useTick") {
        ctx.error("TESSERA_REACT_TIMING_API",
                  "`" + std::string(name) +
                      "` is not available: Tessera has no per-frame callback (ADR-090)",
                  span,
                  "use a CSS `transition` or `@keyframes`, `useAnimatedValue`, or a custom native "
                  "element for per-frame drawing");
        return;
    }
    ctx.error("TESSERA_REACT_UNKNOWN_HOOK",
              "unknown hook `" + std::string(name) +
                  "`: only useState, useReducer, useEffect, useRef, useAnimatedValue, useId and "
                  "useLayoutEffect are available",
              span, "use a core hook, or write a native handler");
}

} // namespace tessera::compiler::rules
