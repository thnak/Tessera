// SPDX-License-Identifier: MIT

#include "hook_expansion_internal.hpp"
#include "shim_ast_build.hpp"
#include "shim_i18n_key.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

std::size_t edit_distance(std::string_view a, std::string_view b) {
    std::vector<std::size_t> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) {
        row[j] = j;
    }
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::size_t diagonal = row[0];
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const std::size_t above = row[j];
            row[j] =
                std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diagonal = above;
        }
    }
    return row[b.size()];
}

constexpr int kMaxAliasDepth = 8;

const TypeNode* alias_target(const Module& module, std::string_view name) {
    for (const ModuleItem& item : module.items) {
        if (item.kind == ItemKind::TypeAlias && item.name == name && item.type) {
            return item.type.get();
        }
    }
    return nullptr;
}

// Appends the literals of `type`; false when any alternative is not a string literal.
bool collect_literals(const Module& module, const TypeNode& type, std::vector<std::string>& out,
                      int depth) {
    if (depth > kMaxAliasDepth) {
        return false;
    }
    switch (type.kind) {
    case TypeKind::StringLiteral:
        out.push_back(type.text);
        return true;
    case TypeKind::Union:
        return std::ranges::all_of(type.children, [&](const TypePtr& child) {
            return child && collect_literals(module, *child, out, depth + 1);
        });
    case TypeKind::Name: {
        const TypeNode* target = type.children.empty() ? alias_target(module, type.text) : nullptr;
        return target != nullptr && collect_literals(module, *target, out, depth + 1);
    }
    default:
        return false;
    }
}

const TypeNode* props_object(const Module& module, const ModuleItem& component) {
    const TypeNode* type = component.props_type.get();
    for (int depth = 0; type != nullptr && depth <= kMaxAliasDepth; ++depth) {
        if (type->kind == TypeKind::Object) {
            return type;
        }
        type = type->kind == TypeKind::Name && type->children.empty()
                   ? alias_target(module, type->text)
                   : nullptr;
    }
    return nullptr;
}

} // namespace

std::optional<std::string> catalog_id(std::string_view key, std::string_view default_ns,
                                      std::string_view ns_option, std::string& error) {
    std::string_view ns = ns_option.empty() ? default_ns : ns_option;
    std::string_view name = key;
    const std::size_t colon = key.find(':');
    if (colon != std::string_view::npos) {
        ns = key.substr(0, colon);
        name = key.substr(colon + 1);
        if (ns.empty() || name.empty() || name.find(':') != std::string_view::npos) {
            error = "the namespaced key `" + std::string(key) + "` is not `ns:key`";
            return std::nullopt;
        }
    }
    if (name.empty()) {
        error = "the key of `t` is empty";
        return std::nullopt;
    }
    return ns.empty() ? std::string(name) : std::string(ns) + "." + std::string(name);
}

std::optional<std::vector<std::string>> union_keys(const Module& module,
                                                   const ModuleItem& component, const Expr& key) {
    std::string field;
    if (key.kind == ExprKind::Identifier) {
        const bool bound =
            std::ranges::any_of(component.props_bindings, [&](const PropBinding& binding) {
                return binding.name == key.text;
            });
        if (!component.props_destructured || !bound) {
            return std::nullopt;
        }
        field = key.text;
    } else if (key.kind == ExprKind::Member && key.operands.size() == 1 && key.operands[0] &&
               key.operands[0]->kind == ExprKind::Identifier && !component.props_destructured &&
               !component.props_name.empty() && key.operands[0]->text == component.props_name) {
        field = key.text;
    } else {
        return std::nullopt;
    }
    const TypeNode* object = props_object(module, component);
    if (object == nullptr) {
        return std::nullopt;
    }
    for (const TypeMember& member : object->members) {
        if (member.name != field || !member.type) {
            continue;
        }
        std::vector<std::string> literals;
        if (!collect_literals(module, *member.type, literals, 0) || literals.empty()) {
            return std::nullopt;
        }
        // A union may repeat a literal through an alias; one branch each.
        std::vector<std::string> unique;
        for (std::string& literal : literals) {
            if (std::ranges::find(unique, literal) == unique.end()) {
                unique.push_back(std::move(literal));
            }
        }
        return unique;
    }
    return std::nullopt;
}

std::optional<KeyChoice> key_choice(const Module& module, const ModuleItem& component,
                                    const Expr& key) {
    if (auto literals = union_keys(module, component, key)) {
        KeyChoice choice;
        choice.selectors = *literals;
        choice.keys = std::move(*literals);
        choice.subject = &key;
        choice.typed = true;
        return choice;
    }
    if (key.kind == ExprKind::Template && key.operands.size() == 1 && key.operands[0] &&
        key.template_strings.size() == 2) {
        auto literals = union_keys(module, component, *key.operands[0]);
        if (!literals) {
            return std::nullopt;
        }
        KeyChoice choice;
        for (const std::string& literal : *literals) {
            choice.keys.push_back(key.template_strings[0] + literal + key.template_strings[1]);
        }
        choice.selectors = std::move(*literals);
        choice.subject = key.operands[0].get();
        choice.typed = true;
        return choice;
    }
    if (key.kind == ExprKind::Identifier) {
        const Expr* init = nullptr;
        for (const Statement& statement : component.body) {
            if (statement.kind == StatementKind::Const && statement.names.size() == 1 &&
                statement.names[0] == key.text && !statement.array_pattern) {
                init = statement.init.get();
            }
        }
        if (init == nullptr) {
            for (const ModuleItem& item : module.items) {
                if (item.kind == ItemKind::Const && item.name == key.text) {
                    init = item.init.get();
                }
            }
        }
        if (init != nullptr && init->kind == ExprKind::String) {
            KeyChoice choice;
            choice.keys.push_back(init->text);
            return choice;
        }
    }
    return std::nullopt;
}

ExprPtr default_text(std::string_view text, const Expr* values, const Span& span,
                     std::string& error) {
    std::vector<std::string> pieces(1);
    std::vector<ExprPtr> holes;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t open = text.find("{{", at);
        if (open == std::string_view::npos) {
            pieces.back().append(text.substr(at));
            break;
        }
        const std::size_t close = text.find("}}", open + 2);
        if (close == std::string_view::npos) {
            pieces.back().append(text.substr(at));
            break;
        }
        pieces.back().append(text.substr(at, open - at));
        std::string_view name = text.substr(open + 2, close - open - 2);
        while (!name.empty() && name.front() == ' ') {
            name.remove_prefix(1);
        }
        while (!name.empty() && name.back() == ' ') {
            name.remove_suffix(1);
        }
        const ObjectProperty* found = nullptr;
        if (values != nullptr) {
            for (const ObjectProperty& property : values->properties) {
                if (property.key == name && property.value) {
                    found = &property;
                }
            }
        }
        if (found == nullptr) {
            error = "the default value names `{{" + std::string(name) +
                    "}}`, which the values do not carry";
            return nullptr;
        }
        holes.push_back(internal::clone_expr(*found->value));
        pieces.emplace_back();
        at = close + 2;
    }
    if (holes.empty()) {
        return make_string(std::move(pieces.front()), span);
    }
    auto out = make_operator(ExprKind::Template, std::string(), std::move(holes), span);
    out->template_strings = std::move(pieces);
    return out;
}

std::string nearest_keys(const std::set<std::string>& catalog, std::string_view key) {
    std::vector<std::pair<std::size_t, std::string_view>> ranked;
    ranked.reserve(catalog.size());
    for (const std::string& candidate : catalog) {
        ranked.emplace_back(edit_distance(key, candidate), candidate);
    }
    const std::size_t shown = std::min<std::size_t>(3, ranked.size());
    std::partial_sort(ranked.begin(), ranked.begin() + static_cast<std::ptrdiff_t>(shown),
                      ranked.end());
    std::string out;
    for (std::size_t i = 0; i < shown; ++i) {
        out += (i == 0 ? "`" : ", `") + std::string(ranked[i].second) + "`";
    }
    return out;
}

} // namespace tessera::compiler::jsx::shim
