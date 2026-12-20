// SPDX-License-Identifier: MIT

// The project hook allowlist (`tessera.json` `ui.hooks`, project-config-v1.md, issue #1559): a
// known hook outside `ui.hooks.allowed` is `TESSERA_REACT_HOOK_NOT_ALLOWED`, an error when
// `ui.hooks.strict` is true (the default) and a warning when false; in both cases the hook still
// lowers normally.

#include "hook_allowlist.hpp"
#include "reporter.hpp"
#include "tessera/compiler/jsx/hook_inventory.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::rules {
namespace {

// Every hook the rules recognize at the allowlist check (the canonical inventory entries plus a
// caller-supplied manifest's environment and behavior entries). Shim spellings are not canonical:
// they were rewritten before the rules run and are checked through the rewritten record's span.
bool is_known_hook(const Context& ctx, std::string_view name) {
    return jsx::is_canonical_hook(name) || ctx.manifest.find(name) != nullptr;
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
