// SPDX-License-Identifier: MIT

// See shim_outlet_context.hpp.

#include "hook_expansion_internal.hpp"
#include "shim_ast_build.hpp"
#include "shim_outlet_context.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string_view>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";

// The scalar V1 value types a context default has a zero for; the rules pass accepts the same
// primitive spellings (context.cpp). A color is transparent and a length is 0 dp.
ExprPtr zero_of(std::string_view type, const Span& span) {
    if (type == "string") {
        return make_string(std::string(), span);
    }
    if (type == "color") {
        return make_string("#00000000", span); // transparent: the absence of a color
    }
    auto literal = std::make_unique<Expr>();
    literal->span = span;
    if (type == "bool") {
        literal->kind = ExprKind::Boolean;
        literal->boolean = false;
        return literal;
    }
    if (type == "int" || type == "float" || type == "double" || type == "length") {
        literal->kind = ExprKind::Number;
        literal->text = "0";
        literal->number = 0.0;
        return literal;
    }
    return nullptr;
}

// `T` as a name with no arguments, or nullptr.
const TypeNode* plain_name(const TypePtr& type) {
    return type && type->kind == TypeKind::Name && type->children.empty() ? type.get() : nullptr;
}

// The record alias `type T = { ... }` of the module, or nullptr.
const TypeNode* record_alias(const Module& module, const std::string& name) {
    for (const ModuleItem& item : module.items) {
        if (item.kind == ItemKind::TypeAlias && item.name == name && item.type &&
            item.type->kind == TypeKind::Object) {
            return item.type.get();
        }
    }
    return nullptr;
}

// The imported record alias `name` resolves to (issue #1187 item 1), or nullptr. The lookup
// accepts both spellings a caller can hold: the written local name (`R` in `useOutletContext<R>()`)
// and the canonical declaring name the synthesized context set carries (`Row`, after
// `canonical_outlet_name` mapped the read). The binding's canonical name is the declaring record's,
// which is also the name the project's record table keys the type by.
const ImportedOutletType* imported_record(const Module& module, const std::string& name) {
    for (const ImportedOutletType& candidate : module.imported_outlet_types) {
        if (candidate.local == name || candidate.canonical == name) {
            return &candidate;
        }
    }
    return nullptr;
}

// The zero value of `type`: a scalar's, or a record of its scalar members' zeros. Reports and
// returns nullptr for anything else, because an unknown default would be a made-up value. A record
// declared in another file (issue #1187 item 1) supplies its cloned shape the same way, so the
// zero the reader synthesizes is the declaring record's, member for member.
ExprPtr default_for(const Module& module, const std::string& type, DiagnosticSink& sink,
                    const Span& span) {
    if (ExprPtr scalar = zero_of(type, span)) {
        return scalar;
    }
    const TypeNode* record = record_alias(module, type);
    std::string record_name = type;
    if (record == nullptr) {
        if (const ImportedOutletType* imported = imported_record(module, type);
            imported != nullptr && imported->body) {
            record = imported->body.get();
            record_name = imported->canonical;
        }
    }
    if (record == nullptr) {
        sink.error(kForm,
                   "`useOutletContext<" + type + ">` needs `" + type +
                       "` declared in this module or imported from a file that declares it",
                   span,
                   "declare `type " + type +
                       " = { ... };` here, or import it from the file that declares it");
        return nullptr;
    }
    auto object = std::make_unique<Expr>();
    object->kind = ExprKind::Object;
    object->span = span;
    object->height = 2;
    for (const TypeMember& member : record->members) {
        if (member.optional) {
            continue; // an absent optional member is its own default
        }
        const TypeNode* member_type = plain_name(member.type);
        ExprPtr zero = member_type != nullptr ? zero_of(member_type->text, span) : nullptr;
        if (zero == nullptr) {
            sink.error(kForm,
                       "`" + record_name + "." + member.name +
                           "` has no default for the outlet context",
                       span,
                       "an outlet context record holds bool, int, float, string, color and length "
                       "members, or optional members of any type");
            return nullptr;
        }
        ObjectProperty property;
        property.key = member.name;
        property.key_span = span;
        property.value = std::move(zero);
        object->properties.push_back(std::move(property));
    }
    return object;
}

const Statement* find_local(const ModuleItem& layout, const std::string& name) {
    for (const Statement& statement : layout.body) {
        if (statement.kind == StatementKind::Const && statement.names.size() == 1 &&
            statement.names.front() == name && !statement.array_pattern &&
            statement.object_pattern.empty()) {
            return &statement;
        }
    }
    return nullptr;
}

// The name a written type maps to in the synthesized context and the IR: an imported alias
// canonicalizes to the declaring record's name (issue #1187 item 1), so `Row as R` reads the same
// `OutletContext_Row` the layout provides and the environment's `type` is the record the project's
// table keys. A local (or undeclared) name is its own canonical form.
std::string canonical_outlet_name(const Module& module, const std::string& written) {
    if (const ImportedOutletType* imported = imported_record(module, written);
        imported != nullptr) {
        return imported->canonical;
    }
    return written;
}

} // namespace

std::string outlet_context_name(const std::string& type) {
    return "OutletContext_" + type;
}

bool wrap_outlet_context(JsxNode& outlet, const Module& module, const ModuleItem& layout,
                         DiagnosticSink& sink, std::set<std::string>& types) {
    JsxAttribute& attribute = outlet.attributes.front();
    const Span at = attribute.span;
    if (outlet.attributes.size() != 1 || attribute.name != "context" ||
        attribute.kind != JsxAttrKind::Expression || !attribute.expr ||
        attribute.expr->kind != ExprKind::Identifier || !outlet.children.empty()) {
        sink.error(kForm, "`Outlet` takes one prop, `context={name}`, and no children", at,
                   "write const ctx: Row = { ... }; and <Outlet context={ctx} />");
        return false;
    }
    const Statement* local = find_local(layout, attribute.expr->text);
    const TypeNode* type = local == nullptr ? nullptr : plain_name(local->type);
    if (type == nullptr) {
        sink.error(
            kForm, "`Outlet context` names a typed const of the layout", at,
            "declare `const " + attribute.expr->text +
                ": Row = { ... };` in the layout; its type names the context the screens read");
        return false;
    }
    auto value = std::make_unique<JsxAttribute>();
    value->name = "value";
    value->name_span = attribute.name_span;
    value->kind = JsxAttrKind::Expression;
    value->span = attribute.span;
    // The provider value must be the record literal itself (the lowering takes no local here), so
    // the const's initializer is copied; the const stays for any other read of it.
    if (local->init == nullptr) {
        sink.error(kForm, "`Outlet context` names a const with an initializer", at,
                   "write `const ctx: Row = { ... };`");
        return false;
    }
    value->expr = internal::clone_expr(*local->init);

    auto slot = std::make_unique<JsxNode>();
    slot->kind = JsxKind::ExprContainer;
    slot->span = outlet.span;
    slot->expr = make_identifier("children", outlet.tag_span);

    const std::string canonical = canonical_outlet_name(module, type->text);
    const std::string name = outlet_context_name(canonical);
    types.insert(canonical);
    outlet.tag = name + ".Provider";
    outlet.attributes.clear();
    outlet.attributes.push_back(std::move(*value));
    outlet.children.push_back(std::move(slot));
    outlet.self_closing = false;
    outlet.height = 2;
    return true;
}

void rewrite_outlet_reads(Module& module, DiagnosticSink& sink, const std::string& use_local,
                          std::set<std::string>& types) {
    if (use_local.empty()) {
        return;
    }
    const auto is_read = [&](const Statement& statement) {
        return statement.init && statement.init->kind == ExprKind::Call &&
               !statement.init->operands.empty() && statement.init->operands[0] &&
               statement.init->operands[0]->kind == ExprKind::Identifier &&
               statement.init->operands[0]->text == use_local;
    };
    for (ModuleItem& item : module.items) {
        const bool hook = item.kind == ItemKind::Hook;
        if (item.kind != ItemKind::Component && !hook) {
            continue;
        }
        for (Statement& statement : item.body) {
            if (!is_read(statement)) {
                continue;
            }
            Expr& call = *statement.init;
            if (hook) {
                sink.error(kForm, "`useOutletContext` is not accepted inside a custom hook",
                           statement.span,
                           "read it in the screen component and pass the value to the hook");
                continue;
            }
            const TypeNode* type =
                call.type_args.size() == 1 ? plain_name(call.type_args[0]) : nullptr;
            const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                               statement.object_pattern.empty() && statement.names.size() == 1 &&
                               call.operands.size() == 1 && type != nullptr;
            if (!plain) {
                sink.error(kForm, "`useOutletContext` is not written in its accepted form",
                           statement.span,
                           "write `const ctx = useOutletContext<Row>();` and read ctx.field");
                continue;
            }
            const std::string canonical = canonical_outlet_name(module, type->text);
            types.insert(canonical);
            call.operands[0]->text = "useContext";
            call.operands.push_back(make_identifier(outlet_context_name(canonical), call.span));
            call.type_args.clear();
        }
    }
}

void synthesize_outlet_contexts(Module& module, DiagnosticSink& sink,
                                const std::set<std::string>& types) {
    for (const std::string& type : types) {
        const Span span = module.items.empty() ? Span{} : module.items.front().span;
        ExprPtr zero = default_for(module, type, sink, span);
        if (zero == nullptr) {
            continue;
        }
        auto call = make_call("createContext", span);
        auto type_arg = std::make_unique<TypeNode>();
        type_arg->kind = TypeKind::Name;
        type_arg->span = span;
        type_arg->text = type;
        call->type_args.push_back(std::move(type_arg));
        call->operands.push_back(std::move(zero));
        call->height = 4;
        ModuleItem item;
        item.kind = ItemKind::Const;
        item.span = span;
        item.name = outlet_context_name(type);
        item.name_span = span;
        item.init = std::move(call);
        module.items.push_back(std::move(item));
    }
}

} // namespace tessera::compiler::jsx::shim
