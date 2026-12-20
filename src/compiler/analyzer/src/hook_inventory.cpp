// SPDX-License-Identifier: MIT

#include "tessera/compiler/jsx/hook_inventory.hpp"
#include "tessera/compiler/jsx/json.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

std::vector<BuiltinHook> parse_inventory() {
    const std::string_view text =
#include "hooks_inventory_text.inc"
        ;
    const std::optional<json::Value> document = json::parse(text);
    if (!document || document->as_object() == nullptr) {
        return {};
    }
    const json::Value* hooks = document->find("hooks");
    const json::Value::Array* entries = hooks != nullptr ? hooks->as_array() : nullptr;
    if (entries == nullptr) {
        return {};
    }
    std::vector<BuiltinHook> result;
    result.reserve(entries->size());
    for (const json::Value& entry : *entries) {
        const json::Value* name = entry.find("name");
        const json::Value* origin = entry.find("origin");
        if (name == nullptr || origin == nullptr) {
            return {};
        }
        const std::optional<std::string_view> name_text = name->as_string();
        const std::optional<std::string_view> origin_text = origin->as_string();
        if (!name_text || !origin_text) {
            return {};
        }
        HookOrigin parsed = HookOrigin::Core;
        if (*origin_text == "core") {
            parsed = HookOrigin::Core;
        } else if (*origin_text == "manifest") {
            parsed = HookOrigin::Manifest;
        } else if (*origin_text == "shim") {
            parsed = HookOrigin::Shim;
        } else {
            return {};
        }
        result.push_back(BuiltinHook{std::string(*name_text), parsed});
    }
    return result;
}

} // namespace

const std::vector<BuiltinHook>& builtin_hooks() {
    static const std::vector<BuiltinHook> hooks = parse_inventory();
    return hooks;
}

bool is_builtin_hook(std::string_view name) {
    for (const BuiltinHook& hook : builtin_hooks()) {
        if (hook.name == name) {
            return true;
        }
    }
    return false;
}

bool is_canonical_hook(std::string_view name) {
    for (const BuiltinHook& hook : builtin_hooks()) {
        if (hook.name == name) {
            return hook.origin != HookOrigin::Shim;
        }
    }
    return false;
}

} // namespace tessera::compiler::jsx
