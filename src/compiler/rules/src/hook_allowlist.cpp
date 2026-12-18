// SPDX-License-Identifier: MIT

// The project hook allowlist (`tessera.json` `ui.hooks`, project-config-v1.md, issue #1559): a
// known hook outside `ui.hooks.allowed` is `TESSERA_REACT_HOOK_NOT_ALLOWED`, an error when
// `ui.hooks.strict` is true (the default) and a warning when false; in both cases the hook still
// lowers normally.

#include "hook_allowlist.hpp"
#include "reporter.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::rules {
namespace {

// Every hook the rules recognize (core hooks plus the built-in manifest's environment and
// behavior entries). A shim hook is rewritten to one of these (or to a service read) before the
// rules run and is checked at its own call site through the rewritten record's span.
bool is_known_hook(const Context& ctx, std::string_view name) {
    return name == "useState" || name == "useReducer" || name == "useContext" ||
           name == "useService" || name == "useRef" || name == "useMergedRefs" ||
           name == "useAnimatedValue" || name == "useEffect" || name == "useLayoutEffect" ||
           name == "useMutation" || name == "useObservable" || name == "useId" ||
           name == "useStageClock" || ctx.manifest.find(name) != nullptr;
}

} // namespace

void check_hook_allowed(Context& ctx, std::string_view name, jsx::Span span) {
    if (ctx.hook_allowlist == nullptr || ctx.hook_allowlist->allowed == nullptr ||
        !is_known_hook(ctx, name)) {
        return;
    }
    for (const std::string& allowed : *ctx.hook_allowlist->allowed) {
        if (allowed == name) {
            return;
        }
    }
    const std::string message = "hook `" + std::string(name) + "` is not in `ui.hooks.allowed`";
    const std::string suggestion =
        "add `" + std::string(name) + "` to `ui.hooks.allowed`, or remove the call";
    if (ctx.hook_allowlist->strict) {
        ctx.error("TESSERA_REACT_HOOK_NOT_ALLOWED", message, span, suggestion);
    } else {
        ctx.warning("TESSERA_REACT_HOOK_NOT_ALLOWED", message, span, suggestion);
    }
}

} // namespace tessera::compiler::rules
