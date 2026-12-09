// SPDX-License-Identifier: MIT

// `useStorage` / `useStorageJson` rewrite (ADR-110). See dom_substitutes.hpp.

#include "dom_substitutes.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace tessera::compiler::jsx::dom {

namespace {

bool valid_storage_key(const std::string& key) {
    if (key.empty() || key.size() > 96) {
        return false;
    }
    return std::ranges::all_of(
        key, [](char c) { return static_cast<unsigned char>(c) >= 0x20 && c != 0x7F; });
}

} // namespace

void rewrite_storage(Module& module, DiagnosticSink& sink) {
    bool rewrote = false;
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component && item.kind != ItemKind::Hook) {
            continue;
        }
        for (Statement& statement : item.body) {
            Expr* call = statement.init.get();
            if (call == nullptr || call->kind != ExprKind::Call || call->operands.empty() ||
                call->operands[0]->kind != ExprKind::Identifier) {
                continue;
            }
            const std::string& name = call->operands[0]->text;
            const bool json = name == "useStorageJson";
            if (!json && name != "useStorage") {
                continue;
            }
            const bool shaped = statement.kind == StatementKind::Const && statement.array_pattern &&
                                statement.names.size() == 2 && call->operands.size() == 3 &&
                                call->operands[1]->kind == ExprKind::String &&
                                valid_storage_key(call->operands[1]->text);
            if (!shaped) {
                sink.error("TESSERA_REACT_HOOK_ARG",
                           "`" + name +
                               "` takes a literal storage key (1 to 96 printable characters) and a "
                               "default value",
                           call->span,
                           json ? "write `const [v, setV] = useStorageJson(\"app.count\", 0);`"
                                : "write `const [v, setV] = useStorage(\"app.name\", \"\");`");
                item.valid = false;
                continue;
            }
            statement.persist_key = call->operands[1]->text;
            statement.persist_json = json;
            // The key is the hook's, not `useState`'s: the state call keeps only the default.
            call->operands.erase(call->operands.begin() + 1);
            call->operands[0]->text = "useState";
            if (!json && call->type_args.empty()) {
                auto type = std::make_unique<TypeNode>();
                type->kind = TypeKind::Name;
                type->text = "string";
                type->span = call->span;
                call->type_args.push_back(std::move(type));
            }
            rewrote = true;
        }
    }
    if (!rewrote) {
        return;
    }
    const bool has_state = std::ranges::any_of(module.items, [&](const ModuleItem& item) {
        return item.kind == ItemKind::Import &&
               std::ranges::any_of(item.names, [&](const ImportName& name) {
                   return name.name == "useState" && name.local() == "useState";
               });
    });
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Import) {
            continue;
        }
        const auto is_alias = [](const ImportName& name) {
            return name.name == "useStorage" || name.name == "useStorageJson";
        };
        if (has_state) {
            std::erase_if(item.names, is_alias);
            continue;
        }
        bool renamed = false;
        for (ImportName& name : item.names) {
            if (is_alias(name)) {
                name.name = "useState";
                name.local_name.clear();
                renamed = true;
            }
        }
        if (renamed) {
            // Two aliases collapse into one `useState` import.
            bool seen = false;
            std::erase_if(item.names, [&](const ImportName& name) {
                if (name.name != "useState") {
                    return false;
                }
                const bool duplicate = seen;
                seen = true;
                return duplicate;
            });
        }
    }
}

} // namespace tessera::compiler::jsx::dom
