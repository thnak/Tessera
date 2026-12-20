// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The built-in hook inventory: one table of every hook name the compiler recognizes, with the
// layer that owns it. Core hooks and manifest hooks are canonical after source-to-source lowering;
// shim hooks are author-level spellings that a front-end rewrite turns into canonical code.
//
// `hooks-inventory.json` is embedded at build time. The hook manifest remains the authority for a
// library hook's parameters and provider; this table is the single list of names used by hook
// recognition (rules), the project allowlist and used-hook reporting (#1559).
namespace tessera::compiler::jsx {

enum class HookOrigin : std::uint8_t {
    Core,     // rules and lowering own the hook
    Manifest, // hooks-manifest.json declares it
    Shim,     // a front-end shim/DOM rewrite turns it into canonical code
};

struct BuiltinHook {
    std::string name;
    HookOrigin origin = HookOrigin::Core;
};

// The inventory in declaration order (alphabetical by name), parsed once.
[[nodiscard]] const std::vector<BuiltinHook>& builtin_hooks();

// True when `name` is any entry of the inventory.
[[nodiscard]] bool is_builtin_hook(std::string_view name);

// True when `name` is a core or manifest hook: a hook the rules and lowering see after every shim
// and custom-hook rewrite. Shim-only spellings are excluded.
[[nodiscard]] bool is_canonical_hook(std::string_view name);

} // namespace tessera::compiler::jsx
