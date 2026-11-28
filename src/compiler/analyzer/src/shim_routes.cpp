// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_routes.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";

class RoutesRewriter {
public:
    RoutesRewriter(DiagnosticSink& sink, const RouteLocals& locals)
        : sink_(sink),
          locals_(locals) {}

    // True when the component now reads the pattern observable.
    bool rewrite(JsxNode& node) {
        used_ = false;
        walk(node, false);
        return used_;
    }

private:
    // `spliced`: the node is a direct child of an element, where a fragment is legal. A root, or an
    // element inside an expression, has to stay one element (jsx-subset-v1.md section 10.1).
    void walk(JsxNode& node, bool spliced) {
        if (node.kind == JsxKind::Element && node.tag == locals_.route) {
            sink_.error(kForm, "`Route` is written only as a direct child of `Routes`",
                        node.tag_span, "wrap the routes in <Routes>");
            return;
        }
        if (node.kind == JsxKind::Element && node.tag == locals_.routes) {
            convert(node, spliced);
            return;
        }
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.expr && attribute.expr->jsx) {
                walk(*attribute.expr->jsx, false);
            }
        }
        for (JsxPtr& child : node.children) {
            if (child) {
                walk(*child, true);
            }
        }
        if (node.expr && node.expr->jsx) {
            walk(*node.expr->jsx, false);
        }
    }

    // The accepted `<Route path="/p" element={<X />} />`, or null after reporting.
    JsxPtr route_branch(JsxNode& route) {
        const JsxAttribute* path = nullptr;
        JsxAttribute* element = nullptr;
        for (JsxAttribute& attribute : route.attributes) {
            if (attribute.name == "path") {
                path = &attribute;
            } else if (attribute.name == "element") {
                element = &attribute;
            } else {
                sink_.error(kForm, "`" + attribute.name + "` of `Route` has no equivalent",
                            attribute.span,
                            "only path and element are read; index, caseSensitive and children "
                            "belong to the nested forms that wait for `Outlet`");
                return nullptr;
            }
        }
        const std::string pattern = path == nullptr                     ? std::string()
                                    : path->kind == JsxAttrKind::String ? path->string_value
                                    : (path->expr && path->expr->kind == ExprKind::String)
                                        ? path->expr->text
                                        : std::string();
        if (pattern.empty() || pattern.front() != '/' || pattern == "*") {
            sink_.error(kForm, "`Route` takes `path` as a static absolute pattern", route.tag_span,
                        "write path=\"/orders/:id\", the pattern the app root's RouteTable "
                        "declares; there is no catch-all, an unknown path is refused by the "
                        "controller");
            return nullptr;
        }
        if (element == nullptr || element->kind != JsxAttrKind::Expression || !element->expr ||
            element->expr->kind != ExprKind::Jsx) {
            sink_.error(kForm, "`Route` takes `element` as a JSX element", route.tag_span,
                        "write element={<Orders />}");
            return nullptr;
        }
        if (!route.children.empty()) {
            sink_.error(kForm, "a nested `Route` has no equivalent yet", route.tag_span,
                        "declare the nested screen as its own absolute path");
            return nullptr;
        }
        const Span span = route.tag_span;
        std::vector<ExprPtr> same;
        same.push_back(make_identifier(std::string(kRoutePattern), span));
        same.push_back(make_string(pattern, span));
        std::vector<ExprPtr> guarded;
        guarded.push_back(make_operator(ExprKind::Binary, "===", std::move(same), span));
        guarded.push_back(std::move(element->expr));
        auto branch = std::make_unique<JsxNode>();
        branch->kind = JsxKind::ExprContainer;
        branch->span = route.span;
        branch->expr = make_operator(ExprKind::Binary, "&&", std::move(guarded), span);
        return branch;
    }

    void convert(JsxNode& node, bool spliced) {
        if (!node.attributes.empty()) {
            sink_.error(kForm, "`Routes` takes no attributes", node.attributes[0].span,
                        "the location is the controller's, not a prop");
            return;
        }
        std::vector<JsxPtr> branches;
        bool ok = true;
        for (JsxPtr& child : node.children) {
            if (child && child->kind == JsxKind::Text) {
                continue; // inter-element whitespace
            }
            if (!child || child->kind != JsxKind::Element || child->tag != locals_.route) {
                sink_.error(kForm, "`Routes` holds only `Route` elements",
                            child ? child->span : node.span,
                            "move the element into a route's element prop");
                ok = false;
                continue;
            }
            if (JsxPtr branch = route_branch(*child)) {
                branches.push_back(std::move(branch));
            } else {
                ok = false;
            }
        }
        if (!ok) {
            return;
        }
        if (spliced) {
            node.kind = JsxKind::Fragment;
            node.tag.clear();
        } else {
            node.tag = "View"; // the one wrapper element a lone `Routes` needs
        }
        node.self_closing = false;
        node.height = 2;
        node.children = std::move(branches);
        used_ = true;
    }

    DiagnosticSink& sink_;
    const RouteLocals& locals_;
    bool used_ = false;
};

} // namespace

void rewrite_routes(Module& module, DiagnosticSink& sink, const RouteLocals& locals) {
    if (locals.routes.empty() && locals.route.empty()) {
        return;
    }
    RoutesRewriter rewriter(sink, locals);
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component || !item.returned) {
            continue;
        }
        if (!rewriter.rewrite(*item.returned)) {
            continue;
        }
        const Span span = item.returned->span;
        std::vector<Statement> reads;
        reads.push_back(make_router_service_binding(std::string(kRoutesService), span));
        reads.push_back(make_observable_read(std::string(kRoutePattern),
                                             std::string(kRoutesService), "pattern", span));
        item.body.insert(item.body.begin(), std::make_move_iterator(reads.begin()),
                         std::make_move_iterator(reads.end()));
    }
}

} // namespace tessera::compiler::jsx::shim
