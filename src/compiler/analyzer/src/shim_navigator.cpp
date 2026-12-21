// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_navigator.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kService = "tesseraRouterNavigator";

struct Policy {
    std::string effect = "crossfade";
    double duration_ms = 320.0;
    std::string easing;
    bool shared_elements = true;
    Span span;
};

bool declared_by_module(const Module& module) {
    for (const ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component && item.name == "Navigator") {
            return true;
        }
        if (item.kind == ItemKind::Import) {
            for (const ImportName& name : item.names) {
                if (name.local() == "Navigator") {
                    return true;
                }
            }
        }
    }
    return false;
}

ExprPtr make_number(double value, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Number;
    expr->span = span;
    expr->number = value;
    expr->text = std::to_string(static_cast<long long>(std::llround(value)));
    return expr;
}

// A string attribute: `a="x"` or `a={"x"}`.
const std::string* string_of(const JsxAttribute& attribute) {
    if (attribute.kind == JsxAttrKind::String) {
        return &attribute.string_value;
    }
    if (attribute.kind == JsxAttrKind::Expression && attribute.expr &&
        attribute.expr->kind == ExprKind::String) {
        return &attribute.expr->text;
    }
    return nullptr;
}

bool read_policy(const JsxNode& node, DiagnosticSink& sink, Policy& policy) {
    bool ok = true;
    policy.span = node.tag_span;
    for (const JsxAttribute& attribute : node.attributes) {
        const Span at = attribute.span;
        if (attribute.name == "effect") {
            const std::string* value = string_of(attribute);
            const bool known = value != nullptr &&
                               (*value == "none" || *value == "crossfade" ||
                                *value == "circle-reveal" || *value == "wipe" || *value == "slide");
            if (!known) {
                sink.error(kForm,
                           "`effect` of `Navigator` is \"none\", \"crossfade\", \"circle-reveal\", "
                           "\"wipe\" or \"slide\"",
                           at, "write effect=\"slide\"");
                ok = false;
            } else {
                policy.effect = *value;
            }
        } else if (attribute.name == "duration") {
            const std::string* token = string_of(attribute);
            if (token != nullptr && *token == "fast") {
                policy.duration_ms = 120.0;
            } else if (token != nullptr && *token == "normal") {
                policy.duration_ms = 200.0;
            } else if (token != nullptr && *token == "slow") {
                policy.duration_ms = 320.0;
            } else if (attribute.kind == JsxAttrKind::Expression && attribute.expr &&
                       attribute.expr->kind == ExprKind::Number &&
                       std::isfinite(attribute.expr->number) && attribute.expr->number >= 0.0) {
                policy.duration_ms = attribute.expr->number;
            } else {
                sink.error(kForm,
                           "`duration` of `Navigator` is a number of milliseconds or \"fast\", "
                           "\"normal\", \"slow\"",
                           at, "write duration={250} or duration=\"normal\"");
                ok = false;
            }
        } else if (attribute.name == "easing") {
            const std::string* value = string_of(attribute);
            if (value == nullptr || value->empty()) {
                sink.error(kForm, "`easing` of `Navigator` is a CSS easing string", at,
                           "write easing=\"ease-in-out\"");
                ok = false;
            } else {
                policy.easing = *value;
            }
        } else if (attribute.name == "sharedElements") {
            if (attribute.kind == JsxAttrKind::Flag) {
                policy.shared_elements = true;
            } else if (attribute.kind == JsxAttrKind::Expression && attribute.expr &&
                       attribute.expr->kind == ExprKind::Boolean) {
                policy.shared_elements = attribute.expr->boolean;
            } else {
                sink.error(kForm, "`sharedElements` of `Navigator` is a flag or a boolean literal",
                           at, "write sharedElements={false}");
                ok = false;
            }
        } else {
            sink.error(kForm, "`" + attribute.name + "` is not a prop of `Navigator`", at,
                       "the props are effect, duration, easing and sharedElements");
            ok = false;
        }
    }
    return ok;
}

struct Rewrite {
    DiagnosticSink& sink;
    std::vector<Policy> found;
    int count = 0;

    bool operator()(Expr&) const {
        return true;
    }

    bool operator()(JsxNode& node) {
        if (node.kind != JsxKind::Element || node.tag != "Navigator") {
            return true;
        }
        ++count;
        Policy policy;
        if (count > 1) {
            sink.error(kForm,
                       "a component holds one `Navigator`: one window has one transition policy",
                       node.tag_span, "move the second `Navigator` out or merge the two");
        } else if (read_policy(node, sink, policy)) {
            found.push_back(std::move(policy));
        }
        node.kind = JsxKind::Fragment;
        node.tag.clear();
        node.attributes.clear();
        return true;
    }
};

} // namespace

void rewrite_navigator(Module& module, DiagnosticSink& sink) {
    if (declared_by_module(module)) {
        return;
    }
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component) {
            continue;
        }
        Rewrite rewrite{sink, {}, 0};
        walk_item(item, rewrite);
        for (const Policy& policy : rewrite.found) {
            const Span span = policy.span;
            item.body.push_back(make_router_service_binding(std::string(kService), span));
            std::vector<ExprPtr> args;
            args.push_back(make_string(policy.effect, span));
            args.push_back(make_number(policy.duration_ms, span));
            args.push_back(make_string(policy.easing, span));
            args.push_back(make_boolean(policy.shared_elements, span));
            item.body.push_back(make_effect(
                make_method_call(std::string(kService), "set_transition", std::move(args), span),
                nullptr, {}, span));
        }
    }
}

} // namespace tessera::compiler::jsx::shim
