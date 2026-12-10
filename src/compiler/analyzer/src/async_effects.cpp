// SPDX-License-Identifier: MIT

// See async_effects.hpp.

#include "async_effects.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace tessera::compiler::jsx::async_effect {

void rewrite_async_effects(Module& module, DiagnosticSink& sink) {
    constexpr std::string_view kAsync = "useAsyncEffect";
    constexpr std::string_view kEffect = "useEffect";
    bool rewrote = false;
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component && item.kind != ItemKind::Hook) {
            continue;
        }
        for (Statement& statement : item.body) {
            Expr* call = statement.init.get();
            if (call == nullptr || call->kind != ExprKind::Call || call->operands.empty() ||
                call->operands[0]->kind != ExprKind::Identifier ||
                call->operands[0]->text != kAsync) {
                continue;
            }
            const bool form = call->operands.size() == 3 && call->operands[1] &&
                              call->operands[1]->kind == ExprKind::Arrow &&
                              call->operands[1]->is_async && call->operands[1]->params.empty();
            if (!form) {
                sink.error("TESSERA_REACT_HOOK_ARG",
                           "`useAsyncEffect` takes a parameterless async arrow and a dependency "
                           "array, and returns nothing",
                           call->span, "write `useAsyncEffect(async () => { ... }, [deps]);`");
                item.valid = false;
                continue;
            }
            call->operands[0]->text = std::string(kEffect);
            rewrote = true;
        }
    }
    if (!rewrote) {
        return;
    }
    // The import binds the alias, not the hook the call became: rename it, or drop it when the
    // module already imports `useEffect`.
    const bool has_effect = std::ranges::any_of(module.items, [&](const ModuleItem& item) {
        return item.kind == ItemKind::Import &&
               std::ranges::any_of(item.names, [&](const ImportName& name) {
                   return name.name == kEffect && name.local() == kEffect;
               });
    });
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Import) {
            continue;
        }
        if (has_effect) {
            std::erase_if(item.names, [&](const ImportName& name) { return name.name == kAsync; });
            continue;
        }
        for (ImportName& name : item.names) {
            if (name.name == kAsync) {
                name.name = std::string(kEffect);
                name.local_name.clear();
            }
        }
    }
}

} // namespace tessera::compiler::jsx::async_effect
