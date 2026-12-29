// SPDX-License-Identifier: MIT

// ADR-058 typing rule 1 (#547): `Partial`, `Required`, `Pick`, `Omit` and the intersection of
// records are absorbed at compile time. Each becomes the one object type of the resulting members,
// so every later pass (rules, lowering, codegen) sees only the `type X = { ... }` it already knows
// and the IR does not change. The records are resolved within the file: a name that is not a record
// declared here is reported with the fix instead of being half-expanded.

#include "parser_internal.hpp"
#include "parser_string_types.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

using Report = std::function<void(std::string_view, std::string, Span, std::string)>;

TypePtr clone_type(const TypeNode& source) {
    auto copy = std::make_unique<TypeNode>();
    copy->kind = source.kind;
    copy->span = source.span;
    copy->height = source.height;
    copy->text = source.text;
    copy->param_names = source.param_names;
    for (const TypePtr& child : source.children) {
        copy->children.push_back(child ? clone_type(*child) : nullptr);
    }
    for (const TypeMember& member : source.members) {
        copy->members.push_back(TypeMember{member.name, member.optional, member.span,
                                           member.type ? clone_type(*member.type) : nullptr});
    }
    return copy;
}

bool is_utility(std::string_view name) {
    return name == "Partial" || name == "Required" || name == "Pick" || name == "Omit";
}

constexpr std::size_t kMaxGenericExpandDepth = 8;
constexpr std::size_t kMaxGenericExpansions = 256;

bool is_string_literal_union(const TypeNode& type) {
    if (type.kind == TypeKind::StringLiteral) {
        return true;
    }
    if (type.kind != TypeKind::Union || type.children.empty()) {
        return false;
    }
    for (const TypePtr& child : type.children) {
        if (!child || child->kind != TypeKind::StringLiteral) {
            return false;
        }
    }
    return true;
}

TypePtr string_key_node(Span span) {
    auto key = std::make_unique<TypeNode>();
    key->kind = TypeKind::Name;
    key->span = span;
    key->text = "string";
    return key;
}

class Expander {
public:
    Expander(Module& module, const NamespaceTable& imported, Report report)
        : module_(module),
          imported_(imported),
          report_(std::move(report)) {}

    void run() {
        for (ModuleItem& item : module_.items) {
            if (item.kind == ItemKind::TypeAlias && item.type) {
                aliases_[item.name] = &item;
            }
        }
        for (ModuleItem& item : module_.items) {
            expand_item(item);
        }
    }

private:
    void expand_alias(ModuleItem& item) {
        if (done_.contains(&item) || !visiting_.insert(&item).second) {
            return; // done, or a cycle: the lowering reports a cycle where the developer wrote it
        }
        // Concrete parts of a generic body expand now; forms that still name a parameter wait
        // for an application to substitute the argument (issue #1884).
        active_params_.clear();
        for (const TypeParam& param : item.type_params) {
            active_params_.push_back(param.name);
        }
        expand(item.type);
        active_params_.clear();
        visiting_.erase(&item);
        done_.insert(&item);
    }

    // The object type `type` stands for, after expansion: an inline object, or an alias that is
    // one.
    const TypeNode* object_of(const TypeNode& type) {
        if (type.kind == TypeKind::Object) {
            return &type;
        }
        if (type.kind == TypeKind::Name && type.children.empty()) {
            const auto found = aliases_.find(type.text);
            if (found != aliases_.end()) {
                expand_alias(*found->second);
                const TypeNode* body = found->second->type.get();
                return body != nullptr && body->kind == TypeKind::Object ? body : nullptr;
            }
        }
        return nullptr;
    }

    void expand_item(ModuleItem& item) {
        if (item.kind == ItemKind::TypeAlias && item.type) {
            expand_alias(item);
            return;
        }
        if (item.kind == ItemKind::Const) {
            expand(item.type);
            walk_expr(item.init.get());
            return;
        }
        if (item.kind == ItemKind::Hook) {
            for (CustomHookParam& param : item.hook_params) {
                expand(param.type);
            }
            expand(item.type);
            for (Statement& statement : item.body) {
                expand(statement.type);
                walk_expr(statement.init.get());
            }
            walk_expr(item.hook_return.get());
            return;
        }
        if (item.kind != ItemKind::Component) {
            return;
        }
        expand(item.props_type);
        expand(item.type);
        for (Statement& statement : item.body) {
            expand(statement.type);
            walk_expr(statement.init.get());
        }
        walk_jsx(item.returned.get());
    }

    void walk_expr(Expr* expr) {
        if (expr == nullptr) {
            return;
        }
        for (TypePtr& type : expr->type_args) {
            expand(type);
        }
        for (TypePtr& type : expr->param_types) {
            expand(type);
        }
        expand(expr->return_type);
        expand(expr->type_annotation);
        for (ExprPtr& operand : expr->operands) {
            walk_expr(operand.get());
        }
        for (ObjectProperty& property : expr->properties) {
            walk_expr(property.value.get());
        }
        walk_expr(expr->spread_base.get());
        std::ranges::for_each(expr->spread_parts, [this](ExprPtr& part) { walk_expr(part.get()); });
        for (ExprPtr& key : expr->computed_keys) {
            walk_expr(key.get());
        }
        walk_jsx(expr->jsx.get());
    }

    void walk_jsx(JsxNode* node) {
        if (node == nullptr) {
            return;
        }
        for (JsxAttribute& attribute : node->attributes) {
            walk_expr(attribute.expr.get());
        }
        for (JsxPtr& child : node->children) {
            walk_jsx(child.get());
        }
        walk_expr(node->expr.get());
    }

    // A `Record`/`Map` key: a string-literal union (a named one was substituted already) or
    // `string`, normalized to `string`; anything else is the map-key diagnostic.
    void normalize_map_key(TypeNode& type) {
        if (type.children.size() != 2 || !type.children[0]) {
            return;
        }
        TypeNode& key = *type.children[0];
        if (key.kind == TypeKind::Name) {
            if (key.text == "string" && key.children.empty()) {
                return;
            }
            if (!key.children.empty() || is_non_string_record_key(key.text)) {
                return; // already reported by the parser
            }
            report_("TESSERA_JSX_TYPE_MAP",
                    "`" + type.text + "` keys must be `string` or a string-literal union", key.span,
                    "write `" + type.text + "<string, T>` or a union of string literals");
            return;
        }
        if (is_string_literal_union(key)) {
            type.children[0] = string_key_node(key.span);
        }
    }

    // Issue #1884: a generic alias application (`Column<Capture>`) is replaced by its body with
    // the arguments substituted, then expanded like any written type. Recursive or deeply nested
    // applications are bounded by named caps and reported as a depth limit.
    bool references_active_param(const TypeNode& type) const {
        if (type.kind == TypeKind::Name && type.children.empty() &&
            std::ranges::find(active_params_, std::string_view(type.text)) !=
                active_params_.end()) {
            return true;
        }
        if (std::ranges::any_of(type.children, [this](const TypePtr& child) {
                return child && references_active_param(*child);
            })) {
            return true;
        }
        return std::ranges::any_of(type.members, [this](const TypeMember& member) {
            return member.type && references_active_param(*member.type);
        });
    }

    bool expand_generic_application(TypePtr& type) {
        if (type->kind != TypeKind::Name ||
            (type->children.empty() &&
             std::ranges::find(active_params_, std::string_view(type->text)) !=
                 active_params_.end())) {
            return false;
        }
        const auto found = aliases_.find(type->text);
        if (found == aliases_.end() || found->second == nullptr) {
            return false;
        }
        const ModuleItem& alias = *found->second;
        if (alias.type_params.empty()) {
            if (!type->children.empty()) {
                report_("TESSERA_JSX_SUBSET_TYPES",
                        "type alias `" + type->text + "` takes no type arguments", type->span,
                        "write `" + type->text + "`, or declare it generic: `type " + type->text +
                            "<T> = ...`");
                return true;
            }
            // #1533: `type Nav = (href: string) => void` reads as the function type wherever it
            // is written (a prop, a record member, a context).
            const TypeNode* target = alias.type.get();
            for (std::size_t depth = 0; depth < kMaxGenericExpandDepth && target != nullptr &&
                                        target->kind == TypeKind::Name && target->children.empty();
                 ++depth) {
                const auto next = aliases_.find(target->text);
                target = next == aliases_.end() ? nullptr : next->second->type.get();
            }
            if (target != nullptr && target->kind == TypeKind::Function) {
                type = clone_type(*target);
                return true;
            }
            return false;
        }
        if (!type->children.empty() &&
            std::ranges::any_of(type->children, [this](const TypePtr& child) {
                return child && references_active_param(*child);
            })) {
            return false; // an instantiation that still contains a parameter
        }
        if (type->children.size() != alias.type_params.size() || !alias.type) {
            report_("TESSERA_JSX_SUBSET_TYPES",
                    "type alias `" + type->text + "` takes " +
                        std::to_string(alias.type_params.size()) + " type argument(s)",
                    type->span,
                    "write `" + type->text + "<...>` with one argument per declared parameter");
            return true;
        }
        if (generic_depth_ >= kMaxGenericExpandDepth ||
            generic_expansions_ >= kMaxGenericExpansions) {
            report_("TESSERA_JSX_LIMIT_DEPTH",
                    "generic type alias expansion is cyclic or deeper than " +
                        std::to_string(kMaxGenericExpandDepth) + " levels",
                    type->span, "write the concrete type, or split the alias chain");
            return true;
        }
        ++generic_depth_;
        ++generic_expansions_;
        const Span call_span = type->span;
        TypePtr substituted =
            substitute_type_params(*alias.type, alias.type_params, type->children, call_span);
        if (substituted == nullptr) {
            --generic_depth_;
            report_("TESSERA_JSX_SUBSET_TYPES",
                    "type alias `" + type->text + "` could not be instantiated", call_span,
                    "pass one concrete type argument per declared parameter");
            return true;
        }
        expand(substituted);
        --generic_depth_;
        type = std::move(substituted);
        return true;
    }

    void expand(TypePtr& type) {
        if (!type) {
            return;
        }
        for (TypePtr& child : type->children) {
            expand(child);
        }
        for (TypeMember& member : type->members) {
            expand(member.type);
        }
        if (type->kind == TypeKind::Name && expand_generic_application(type)) {
            return;
        }
        if (type->kind == TypeKind::Name &&
            (type->text == "Record" || type->text == "Map" || type->text == "ReadonlyMap")) {
            normalize_map_key(*type);
        }
        if (references_active_param(*type)) {
            return; // keep parameter-dependent forms for the application's substitution
        }
        if (type->kind == TypeKind::Union) {
            flatten_literal_union(*type);
        } else if (type->kind == TypeKind::Name && type->children.empty()) {
            substitute_string_type(type);
        } else if (type->kind == TypeKind::Intersection) {
            expand_intersection(type);
        } else if (type->kind == TypeKind::Name && is_utility(type->text) &&
                   !type->children.empty()) {
            expand_utility(type);
        }
    }

    // A name no alias here declares may be imported: the driver parses again with what the
    // declaring file exports.
    void substitute_string_type(TypePtr& type) {
        if (TypePtr text = string_type_of(type->text, type->span, aliases_, imported_)) {
            type = std::move(text);
        } else if (!aliases_.contains(type->text)) {
            module_.unresolved_namespace_reads.insert(type->text);
        }
    }

    void expand_intersection(TypePtr& type) {
        // Issue #1884: `keyof Row & string` (both normalized to `string`) is an intersection of
        // key types, not records. A conjunction of `string` and string-literal unions is the
        // string key type the subset's maps and records use.
        const bool all_key_types = !type->children.empty() &&
                                   std::ranges::all_of(type->children, [](const TypePtr& child) {
                                       if (!child) {
                                           return false;
                                       }
                                       if (child->kind == TypeKind::Name &&
                                           child->children.empty() && child->text == "string") {
                                           return true;
                                       }
                                       return is_string_literal_union(*child);
                                   });
        if (all_key_types) {
            type = string_key_node(type->span);
            return;
        }
        auto merged = std::make_unique<TypeNode>();
        merged->kind = TypeKind::Object;
        merged->span = type->span;
        merged->height = type->height;
        for (const TypePtr& child : type->children) {
            const TypeNode* body = child ? object_of(*child) : nullptr;
            if (body == nullptr) {
                report_("TESSERA_JSX_TYPE_INTERSECTION",
                        "only record types declared in this file can be intersected",
                        child ? child->span : type->span, "write one `type` with all the members");
                return;
            }
            for (const TypeMember& member : body->members) {
                const bool taken = std::ranges::any_of(
                    merged->members, [&](const TypeMember& m) { return m.name == member.name; });
                if (taken) {
                    report_("TESSERA_JSX_TYPE_INTERSECTION",
                            "member `" + member.name +
                                "` is declared by more than one intersected type",
                            member.span, "keep one declaration of `" + member.name + "`");
                    return;
                }
                merged->members.push_back(TypeMember{member.name, member.optional, member.span,
                                                     clone_type(*member.type)});
            }
        }
        type = std::move(merged);
    }

    // `"a" | "b"` or `"a"` as the key list of Pick/Omit.
    static bool collect_keys(const TypeNode& type, std::vector<std::string>& keys) {
        if (type.kind == TypeKind::StringLiteral) {
            keys.push_back(type.text);
            return true;
        }
        if (type.kind != TypeKind::Union) {
            return false;
        }
        return std::ranges::all_of(type.children, [&](const TypePtr& child) {
            return child && child->kind == TypeKind::StringLiteral &&
                   (keys.push_back(child->text), true);
        });
    }

    void expand_utility(TypePtr& type) {
        const std::string& name = type->text;
        const bool keyed = name == "Pick" || name == "Omit";
        if (type->children.size() != (keyed ? 2U : 1U)) {
            report_("TESSERA_JSX_TYPE_UTILITY",
                    "`" + name + "` takes " + (keyed ? "a record and its keys" : "one record"),
                    type->span,
                    keyed ? "write `" + name + "<Item, \"a\" | \"b\">`"
                          : "write `" + name + "<Item>`");
            return;
        }
        const TypeNode* body = type->children[0] ? object_of(*type->children[0]) : nullptr;
        if (body == nullptr) {
            report_("TESSERA_JSX_TYPE_UTILITY",
                    "`" + name + "` needs a record type declared in this file", type->span,
                    "declare `type Item = { ... }` in this file, or write the members out");
            return;
        }
        std::vector<std::string> keys;
        if (keyed) {
            if (!type->children[1] || !collect_keys(*type->children[1], keys)) {
                report_("TESSERA_JSX_TYPE_UTILITY",
                        "the keys of `" + name + "` must be string literals",
                        type->children[1] ? type->children[1]->span : type->span,
                        "write the keys as `\"a\" | \"b\"`");
                return;
            }
            for (const std::string& key : keys) {
                const bool known = std::ranges::any_of(
                    body->members, [&](const TypeMember& m) { return m.name == key; });
                if (!known) {
                    report_("TESSERA_JSX_TYPE_UTILITY",
                            "`" + key + "` is not a member of the record", type->children[1]->span,
                            "name a member of the record");
                    return;
                }
            }
        }
        auto result = std::make_unique<TypeNode>();
        result->kind = TypeKind::Object;
        result->span = type->span;
        result->height = type->height;
        for (const TypeMember& member : body->members) {
            const bool listed = std::ranges::find(keys, member.name) != keys.end();
            if ((name == "Pick" && !listed) || (name == "Omit" && listed)) {
                continue;
            }
            TypeMember copy{member.name, member.optional, member.span, clone_type(*member.type)};
            if (name == "Partial") {
                copy.optional = true;
            } else if (name == "Required") {
                copy.optional = false;
            }
            result->members.push_back(std::move(copy));
        }
        type = std::move(result);
    }

    Module& module_;
    const NamespaceTable& imported_;
    Report report_;
    std::vector<std::string_view> active_params_;
    std::unordered_map<std::string, ModuleItem*> aliases_;
    std::unordered_set<const ModuleItem*> done_;
    std::unordered_set<const ModuleItem*> visiting_;
    std::size_t generic_depth_ = 0;
    std::size_t generic_expansions_ = 0;
};

} // namespace

void Parser::expand_type_forms(Module& module) {
    Expander(module, value_namespaces_,
             [this](std::string_view code, std::string message, Span span, std::string fix) {
                 report(code, std::move(message), span, std::move(fix));
             })
        .run();
}

} // namespace tessera::compiler::jsx
