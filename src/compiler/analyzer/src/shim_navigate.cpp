// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_navigate.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kPush = "TesseraNavigatePush";
constexpr std::string_view kReplace = "TesseraNavigateReplace";

// `replace`, `replace={true}` or `replace={false}`; nullopt (after reporting) for anything else.
std::optional<bool> replace_of(const JsxAttribute& attribute, DiagnosticSink& sink) {
    if (attribute.kind == JsxAttrKind::Flag) {
        return true;
    }
    if (attribute.kind == JsxAttrKind::Expression && attribute.expr &&
        attribute.expr->kind == ExprKind::Boolean) {
        return attribute.expr->boolean;
    }
    sink.error(
        kForm, "`replace` of `Navigate` is a flag or a boolean literal", attribute.span,
        "write <Navigate to=\"/p\" replace />; a computed flag is an if around two elements");
    return std::nullopt;
}

struct Rewrite {
    const std::string& local;
    DiagnosticSink& sink;
    std::set<std::string> used;

    bool operator()(Expr&) const {
        return true;
    }

    bool operator()(JsxNode& node) {
        if (node.kind != JsxKind::Element || node.tag != local) {
            return true;
        }
        bool ok = true;
        bool replace = false;
        bool has_to = false;
        for (const JsxAttribute& attribute : node.attributes) {
            if (attribute.name == "to" && attribute.kind != JsxAttrKind::Flag &&
                attribute.kind != JsxAttrKind::Spread) {
                has_to = true;
            } else if (attribute.name == "replace") {
                const std::optional<bool> value = replace_of(attribute, sink);
                ok = ok && value.has_value();
                replace = value.value_or(false);
            } else {
                sink.error(kForm, "`" + attribute.name + "` of `Navigate` has no equivalent",
                           attribute.span,
                           "only to and replace are accepted; state and relative have no form");
                ok = false;
            }
        }
        if (!has_to) {
            sink.error(kForm, "`Navigate` needs a `to` path", node.tag_span,
                       "write <Navigate to=\"/path\" />");
            ok = false;
        }
        if (!ok) {
            return true;
        }
        std::erase_if(node.attributes,
                      [](const JsxAttribute& attribute) { return attribute.name == "replace"; });
        node.tag = std::string(replace ? kReplace : kPush);
        used.insert(node.tag);
        return true;
    }
};

ModuleItem synthesize(const std::string& name, bool replace, const Span& span) {
    ModuleItem item;
    item.kind = ItemKind::Component;
    item.span = span;
    item.name = name;
    item.name_span = span;
    item.has_props = true;
    item.props_destructured = true;
    PropBinding binding;
    binding.name = "to";
    binding.span = span;
    item.props_bindings.push_back(std::move(binding));
    auto props = std::make_unique<TypeNode>();
    props->kind = TypeKind::Object;
    props->span = span;
    props->height = 2;
    TypeMember member;
    member.name = "to";
    member.span = span;
    member.type = std::make_unique<TypeNode>();
    member.type->kind = TypeKind::Name;
    member.type->span = span;
    member.type->text = "string";
    props->members.push_back(std::move(member));
    item.props_type = std::move(props);

    item.body.push_back(make_router_service_binding("router", span));
    std::vector<ExprPtr> args;
    args.push_back(make_identifier("to", span));
    item.body.push_back(
        make_effect(make_method_call("router", replace ? "replace" : "push", std::move(args), span),
                    nullptr, {"to"}, span));
    // A component returns exactly one element, so the mount point is an element with no box.
    auto hidden = std::make_unique<Expr>();
    hidden->kind = ExprKind::Object;
    hidden->span = span;
    hidden->height = 2;
    ObjectProperty display;
    display.key = "display";
    display.key_span = span;
    display.value = make_string("none", span);
    hidden->properties.push_back(std::move(display));
    JsxAttribute style;
    style.name = "style";
    style.name_span = span;
    style.span = span;
    style.kind = JsxAttrKind::Expression;
    style.expr = std::move(hidden);
    auto view = std::make_unique<JsxNode>();
    view->kind = JsxKind::Element;
    view->span = span;
    view->tag = "View";
    view->tag_span = span;
    view->self_closing = true;
    view->height = 3;
    view->attributes.push_back(std::move(style));
    item.returned = std::move(view);
    return item;
}

} // namespace

void rewrite_navigate_elements(Module& module, DiagnosticSink& sink, const std::string& local) {
    if (local.empty()) {
        return;
    }
    Rewrite rewrite{local, sink, {}};
    Span span;
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            walk_item(item, rewrite);
            span = item.span;
        }
    }
    for (const std::string& name : rewrite.used) {
        module.items.push_back(synthesize(name, name == kReplace, span));
    }
}

} // namespace tessera::compiler::jsx::shim
