// SPDX-License-Identifier: MIT

#include "parser_string_types.hpp"

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

constexpr std::size_t kMaxAliasChain = 16; // also what stops `type A = B; type B = A`

// The strings a type allows; `any` for `string` itself.
struct Strings {
    bool any = false;
    std::vector<std::string> values;
};

std::optional<Strings> strings_of(const TypeNode& type, const TypeAliases& aliases,
                                  const NamespaceTable& imported, std::size_t depth);

std::optional<Strings> strings_named(std::string_view name, const TypeAliases& aliases,
                                     const NamespaceTable& imported, std::size_t depth) {
    if (name == "string") {
        return Strings{true, {}};
    }
    if (const auto alias = aliases.find(std::string(name)); alias != aliases.end()) {
        const ModuleItem& item = *alias->second;
        if (depth >= kMaxAliasChain || !item.type_params.empty() || !item.type) {
            return std::nullopt;
        }
        return strings_of(*item.type, aliases, imported, depth + 1);
    }
    const auto space = imported.find(std::string(name));
    if (space == imported.end()) {
        return std::nullopt;
    }
    Strings out{space->second.empty(), {}};
    for (const NamespaceMember& member : space->second) {
        if (member.kind != ExprKind::String) {
            return std::nullopt;
        }
        out.values.push_back(member.text);
    }
    return out;
}

std::optional<Strings> strings_of(const TypeNode& type, const TypeAliases& aliases,
                                  const NamespaceTable& imported, std::size_t depth) {
    if (type.kind == TypeKind::StringLiteral) {
        return Strings{false, {type.text}};
    }
    if (type.kind == TypeKind::Name && type.children.empty()) {
        return strings_named(type.text, aliases, imported, depth);
    }
    if (type.kind != TypeKind::Union || type.children.empty()) {
        return std::nullopt;
    }
    Strings out;
    for (const TypePtr& child : type.children) {
        const std::optional<Strings> part =
            child ? strings_of(*child, aliases, imported, depth) : std::nullopt;
        if (!part) {
            return std::nullopt;
        }
        out.any = out.any || part->any;
        out.values.insert(out.values.end(), part->values.begin(), part->values.end());
    }
    return out;
}

std::unique_ptr<TypeNode> leaf(TypeKind kind, std::string text, Span span) {
    auto node = std::make_unique<TypeNode>();
    node->kind = kind;
    node->span = span;
    node->text = std::move(text);
    return node;
}

} // namespace

TypePtr string_type_of(std::string_view name, Span span, const TypeAliases& aliases,
                       const NamespaceTable& imported) {
    if (name == "string") {
        return nullptr; // already what it names
    }
    std::optional<Strings> strings = strings_named(name, aliases, imported, 0);
    if (!strings) {
        return nullptr;
    }
    if (strings->any) {
        return leaf(TypeKind::Name, "string", span);
    }
    if (strings->values.size() == 1) {
        return leaf(TypeKind::StringLiteral, std::move(strings->values.front()), span);
    }
    auto type = leaf(TypeKind::Union, {}, span);
    type->height = 2;
    for (std::string& value : strings->values) {
        type->children.push_back(leaf(TypeKind::StringLiteral, std::move(value), span));
    }
    return type;
}

void flatten_literal_union(TypeNode& type) {
    const auto literals = [](const TypePtr& child) {
        return child && (child->kind == TypeKind::StringLiteral ||
                         (child->kind == TypeKind::Union &&
                          std::ranges::all_of(child->children, [](const TypePtr& part) {
                              return part && part->kind == TypeKind::StringLiteral;
                          })));
    };
    if (!std::ranges::all_of(type.children, literals)) {
        return;
    }
    std::vector<TypePtr> flat;
    for (TypePtr& child : type.children) {
        if (child->kind == TypeKind::Union) {
            std::ranges::move(child->children, std::back_inserter(flat));
        } else {
            flat.push_back(std::move(child));
        }
    }
    type.children = std::move(flat);
}

void export_string_types(Module& module, const NamespaceTable& imported) {
    TypeAliases aliases;
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::TypeAlias && item.type) {
            aliases[item.name] = &item;
        }
    }
    for (const ModuleItem& item : module.items) {
        if (item.kind != ItemKind::TypeAlias || !item.exported) {
            continue;
        }
        const std::optional<Strings> strings = strings_named(item.name, aliases, imported, 0);
        if (!strings || std::ranges::any_of(module.namespaces, [&](const ValueNamespace& space) {
                return space.name == item.name; // a string `enum`, listed already
            })) {
            continue;
        }
        ValueNamespace space{item.name, true, {}};
        if (!strings->any) {
            for (const std::string& value : strings->values) {
                space.members.push_back(NamespaceMember{value, ExprKind::String, value, 0.0});
            }
        }
        module.namespaces.push_back(std::move(space));
    }
}

} // namespace tessera::compiler::jsx
