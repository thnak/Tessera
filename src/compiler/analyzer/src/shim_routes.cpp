// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_outlet_context.hpp"
#include "shim_routes.hpp"

#include <algorithm>
#include <optional>
#include <string>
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

    // The `effect` props of the component last rewritten, as (table pattern, effect).
    [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& effects() const {
        return effects_;
    }

    // True when the component now reads the pattern observable.
    bool rewrite(JsxNode& node) {
        used_ = false;
        effects_.clear();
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

    // The static string of a `path` attribute, empty when it is not one.
    static std::string static_path(const JsxAttribute* path) {
        if (path == nullptr) {
            return {};
        }
        if (path->kind == JsxAttrKind::String) {
            return path->string_value;
        }
        return path->expr && path->expr->kind == ExprKind::String ? path->expr->text
                                                                  : std::string();
    }

    // The full table pattern of a route written with `path` under `prefix` ("" at the top), or
    // empty when the form has none: a path is absolute, or relative to the parent route, as
    // react-router allows. At the top there is no parent route (the app root's `Routes` is the
    // outermost), so a relative path resolves against `/`; a `.` or `..` segment does not.
    static std::string full_pattern(const std::string& prefix, const std::string& path) {
        if (path.empty() || path == "*" || path.find('*') != std::string::npos) {
            return {};
        }
        if (path.front() == '/') {
            const bool under = prefix.empty() || path == prefix ||
                               path.starts_with(prefix == "/" ? "/" : prefix + "/");
            return under ? path : std::string();
        }
        if (prefix.empty()) {
            return path.front() == '.' ? std::string() : "/" + path;
        }
        return (prefix == "/" ? std::string() : prefix) + "/" + path;
    }

    // `<Route index element={<X />} />`, `<Route path="p" element={<X />} />`, or the layout form
    // `<Route path="p" element={<L />}>nested routes</Route>` (`path` optional on a layout), under
    // the table pattern `prefix`. Every table pattern the route can show is appended to `covered`.
    // Null after reporting.
    JsxPtr route_branch(JsxNode& route, const std::string& prefix, bool nested,
                        std::vector<std::string>& covered) {
        const JsxAttribute* path = nullptr;
        const JsxAttribute* index = nullptr;
        JsxAttribute* element = nullptr;
        std::optional<std::string> effect;
        for (JsxAttribute& attribute : route.attributes) {
            if (attribute.name == "path") {
                path = &attribute;
            } else if (attribute.name == "element") {
                element = &attribute;
            } else if (attribute.name == "index" && attribute.kind == JsxAttrKind::Flag) {
                index = &attribute;
            } else if (attribute.name == "effect") {
                effect = static_string(attribute);
                if (!effect ||
                    (*effect != "none" && *effect != "crossfade" && *effect != "circle-reveal" &&
                     *effect != "wipe" && *effect != "slide")) {
                    sink_.error(kForm,
                                "`effect` of `Route` is \"none\", \"crossfade\", "
                                "\"circle-reveal\", \"wipe\" or \"slide\"",
                                attribute.span, "write effect=\"slide\"");
                    return nullptr;
                }
            } else {
                sink_.error(kForm, "`" + attribute.name + "` of `Route` has no equivalent",
                            attribute.span,
                            "only path, element, effect and the index flag are read; the match is "
                            "the controller's, not a prop");
                return nullptr;
            }
        }
        const bool has_children = std::ranges::any_of(route.children, [](const JsxPtr& child) {
            return child && child->kind != JsxKind::Text;
        });
        const std::string written = static_path(path);
        if (path != nullptr && written.empty()) {
            sink_.error(kForm, "`Route` takes `path` as a static string", route.tag_span,
                        "write path=\"/orders/:id\" (or a relative \"orders/:id\" inside a "
                        "parent Route), the pattern the app root's RouteTable declares");
            return nullptr;
        }
        std::string full;
        if (index != nullptr) {
            if (!nested || path != nullptr || has_children) {
                sink_.error(kForm,
                            "an index `Route` is a childless route with no path, inside "
                            "a parent `Route`",
                            route.tag_span, "write <Route index element={<X />} /> in a layout");
                return nullptr;
            }
            full = prefix.empty() ? "/" : prefix;
        } else if (path != nullptr) {
            full = full_pattern(prefix, written);
            if (full.empty()) {
                sink_.error(kForm,
                            nested ? "a nested `Route` path is relative to its parent, or "
                                     "absolute and under it"
                                   : "`Route` takes `path` as a static pattern without a wildcard "
                                     "or a `.`/`..` segment",
                            route.tag_span,
                            "write path=\"/orders/:id\", the pattern the app root's RouteTable "
                            "declares; there is no catch-all, an unknown path is refused by the "
                            "controller");
                return nullptr;
            }
        } else if (!has_children) {
            sink_.error(kForm, "`Route` needs a `path`, an `index` flag or nested routes",
                        route.tag_span, "write path=\"/orders/:id\"");
            return nullptr;
        } else {
            full = prefix; // a pathless layout shares its parent's pattern
        }
        if (element == nullptr || element->kind != JsxAttrKind::Expression || !element->expr ||
            element->expr->kind != ExprKind::Jsx || !element->expr->jsx) {
            sink_.error(kForm, "`Route` takes `element` as a JSX element", route.tag_span,
                        "write element={<Orders />}");
            return nullptr;
        }
        if (effect) {
            if (path == nullptr && index == nullptr) {
                sink_.error(kForm,
                            "a pathless `Route` has no screen of its own to take an `effect`",
                            route.tag_span, "put `effect` on the routes inside it");
                return nullptr;
            }
            effects_.emplace_back(full, *effect);
        }
        std::vector<std::string> mine;
        if (path != nullptr || index != nullptr) {
            mine.push_back(full);
        }
        if (has_children && !nest(route, full, *element->expr->jsx, mine)) {
            return nullptr;
        }
        covered.insert(covered.end(), mine.begin(), mine.end());
        return guard(route, mine, std::move(element->expr));
    }

    // The nested routes of a layout `route` become children of its element, where the layout's
    // `<Outlet />` (the `{children}` slot) shows the one that matches.
    bool nest(JsxNode& route, const std::string& full, JsxNode& layout,
              std::vector<std::string>& covered) {
        const bool occupied = std::ranges::any_of(layout.children, [](const JsxPtr& child) {
            return child && child->kind != JsxKind::Text;
        });
        if (occupied) {
            sink_.error(kForm,
                        "the element of a layout `Route` takes its children from the "
                        "nested routes",
                        route.tag_span, "remove the children of the element");
            return false;
        }
        layout.children.clear();
        // The matching branch is a bare conditional directly in slot content (#1171): the layout's
        // `<Outlet />` (`{children}`) shows whichever one holds. A layout whose Slot has a dynamic
        // sibling is reported by codegen (#1180).
        bool ok = true;
        for (JsxPtr& child : route.children) {
            if (child && child->kind == JsxKind::Text) {
                continue;
            }
            if (!child || child->kind != JsxKind::Element || child->tag != locals_.route) {
                sink_.error(kForm, "a `Route` holds only `Route` elements",
                            child ? child->span : route.span,
                            "move the element into a route's element prop");
                ok = false;
                continue;
            }
            if (JsxPtr branch = route_branch(*child, full, true, covered)) {
                layout.height = std::max(layout.height, branch->height + 1);
                layout.children.push_back(std::move(branch));
            } else {
                ok = false;
            }
        }
        layout.self_closing = false;
        return ok;
    }

    // `{(pattern === "/a" || pattern === "/a/:id") && <Element />}`
    JsxPtr guard(const JsxNode& route, const std::vector<std::string>& patterns, ExprPtr element) {
        const Span span = route.tag_span;
        ExprPtr test;
        std::vector<std::string> seen;
        for (const std::string& pattern : patterns) {
            if (std::ranges::find(seen, pattern) != seen.end()) {
                continue;
            }
            seen.push_back(pattern);
            std::vector<ExprPtr> same;
            same.push_back(make_identifier(std::string(kRoutePattern), span));
            same.push_back(make_string(pattern, span));
            ExprPtr equal = make_operator(ExprKind::Binary, "===", std::move(same), span);
            if (!test) {
                test = std::move(equal);
                continue;
            }
            std::vector<ExprPtr> either;
            either.push_back(std::move(test));
            either.push_back(std::move(equal));
            test = make_operator(ExprKind::Binary, "||", std::move(either), span);
        }
        std::vector<ExprPtr> guarded;
        guarded.push_back(std::move(test));
        guarded.push_back(std::move(element));
        auto branch = std::make_unique<JsxNode>();
        branch->kind = JsxKind::ExprContainer;
        branch->span = route.span;
        branch->expr = make_operator(ExprKind::Binary, "&&", std::move(guarded), span);
        return branch;
    }

    // The static string of an attribute, absent when it is not one.
    static std::optional<std::string> static_string(const JsxAttribute& attribute) {
        if (attribute.kind == JsxAttrKind::String) {
            return attribute.string_value;
        }
        if (attribute.kind == JsxAttrKind::Expression && attribute.expr &&
            attribute.expr->kind == ExprKind::String) {
            return attribute.expr->text;
        }
        return std::nullopt;
    }

    // Only `className` is accepted, as a static string: it is the class of the wrapper `View` a
    // lone `Routes` becomes (issue #1237). A spliced `Routes` is a `Fragment`, so there is no box
    // to carry it. Every other attribute stays rejected and reports at its own span.
    bool check_attributes(JsxNode& node, bool spliced) {
        bool ok = true;
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.name != "className") {
                sink_.error(kForm, "`Routes` takes no attributes", attribute.span,
                            "the location is the controller's, not a prop");
                ok = false;
                continue;
            }
            if (spliced) {
                sink_.error(kForm,
                            "a spliced `Routes` takes no `className`: it lowers to a "
                            "`Fragment`, which has no box",
                            attribute.span,
                            "wrap it: <View className=\"...\"><Routes>...</Routes></View>, or "
                            "make `Routes` the component root");
                ok = false;
                continue;
            }
            const std::optional<std::string> value = static_string(attribute);
            if (!value) {
                sink_.error(kForm, "`className` of `Routes` is a static string", attribute.span,
                            "write className=\"routes\"");
                ok = false;
                continue;
            }
            if (attribute.kind == JsxAttrKind::Expression) {
                // `className={"x"}` becomes the string form the wrapper `View` carries.
                attribute.kind = JsxAttrKind::String;
                attribute.string_value = *value;
                attribute.expr.reset();
            }
        }
        return ok;
    }

    void convert(JsxNode& node, bool spliced) {
        if (!check_attributes(node, spliced)) {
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
            std::vector<std::string> covered;
            if (JsxPtr branch = route_branch(*child, std::string(), false, covered)) {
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
    std::vector<std::pair<std::string, std::string>> effects_;
};

} // namespace

namespace {

// `<Outlet />` -> `{children}`: the layout component's slot, filled by the nested routes the
// enclosing `Route` hands its element. `root` is true for the component's returned element.
void convert_outlets(JsxNode& node, const Module& module, const std::string& outlet,
                     bool has_children_prop, DiagnosticSink& sink, bool root,
                     const ModuleItem& layout, std::set<std::string>& types) {
    if (node.kind == JsxKind::Element && node.tag == outlet) {
        const Span at = node.tag_span;
        const bool has_context =
            !node.attributes.empty() && node.attributes.front().name == "context";
        if ((!node.attributes.empty() && !has_context) ||
            (!has_context && !node.children.empty())) {
            sink.error(kForm, "`Outlet` takes no props but `context`, and no children", at,
                       "write <Outlet /> or <Outlet context={ctx} />");
            return;
        }
        if (root || !has_children_prop) {
            sink.error(kForm,
                       root ? "`Outlet` sits inside an element of the layout"
                            : "`Outlet` needs the layout component to declare `children: Children`",
                       at,
                       root ? "wrap it: <View><Outlet /></View>"
                            : "write function Layout({ children }: { children: Children }) and "
                              "keep <Outlet /> in its body");
            return;
        }
        if (has_context) {
            // The provider wraps the same `{children}` slot (decision 11).
            wrap_outlet_context(node, module, layout, sink, types);
            return;
        }
        node.kind = JsxKind::ExprContainer;
        node.tag.clear();
        node.self_closing = false;
        node.expr = make_identifier("children", at);
        return;
    }
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.expr && attribute.expr->jsx) {
            convert_outlets(*attribute.expr->jsx, module, outlet, has_children_prop, sink, false,
                            layout, types);
        }
    }
    for (JsxPtr& child : node.children) {
        if (child) {
            convert_outlets(*child, module, outlet, has_children_prop, sink, false, layout, types);
        }
    }
    if (node.expr && node.expr->jsx) {
        convert_outlets(*node.expr->jsx, module, outlet, has_children_prop, sink, false, layout,
                        types);
    }
}

} // namespace

void rewrite_outlets(Module& module, DiagnosticSink& sink, const std::string& outlet,
                     std::set<std::string>& context_types) {
    if (outlet.empty()) {
        return;
    }
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component || !item.returned) {
            continue;
        }
        const bool has_children =
            item.props_destructured &&
            std::ranges::any_of(item.props_bindings, [](const PropBinding& binding) {
                return binding.name == "children";
            });
        convert_outlets(*item.returned, module, outlet, has_children, sink, true, item,
                        context_types);
    }
}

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
        for (const auto& [pattern, effect] : rewriter.effects()) {
            std::vector<ExprPtr> args;
            args.push_back(make_string(pattern, span));
            args.push_back(make_string(effect, span));
            item.body.push_back(
                make_effect(make_method_call(std::string(kRoutesService), "set_route_effect",
                                             std::move(args), span),
                            nullptr, {}, span));
        }
    }
}

} // namespace tessera::compiler::jsx::shim
