// SPDX-License-Identifier: MIT

// The shim pass (docs/specs/router-shim-v1.md section 4): import checks against the coverage
// tables, and the `useNavigate` rewrite.
//   const navigate = useNavigate();      ->  const navigate = useService<RouterService>();
//   navigate("/orders")                  ->  navigate.push("/orders")
//   navigate(path, { replace: true })    ->  navigate.replace(path)
//   navigate(-1)                         ->  navigate.back()
//   <Link to="/orders">x</Link>          ->  <a href="/orders">x</a>     (also NavLink)
//   const { pathname } = useLocation();  ->  shim_location.cpp
// Zustand: shim_store.cpp; forms: shim_forms.cpp. The output is subset code, adding no IR kind.

#include "hook_expansion_internal.hpp"
#include "shim_blocker.hpp"
#include "shim_forms.hpp"
#include "shim_i18n.hpp"
#include "shim_location.hpp"
#include "shim_navigate.hpp"
#include "shim_navlink.hpp"
#include "shim_outlet_context.hpp"
#include "shim_outlet_hook.hpp"
#include "shim_query.hpp"
#include "shim_routes.hpp"
#include "shim_search_params.hpp"
#include "shim_store.hpp"
#include "shim_table.hpp"
#include "shim_timers.hpp"
#include "shim_unify.hpp"
#include "svg_rewrite.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>

namespace tessera::compiler::jsx {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kUnsupported = "TESSERA_SHIM_UNSUPPORTED";
constexpr std::string_view kRouterService = "RouterService";

class ShimPass {
public:
    ShimPass(Module& module, DiagnosticSink& sink, const std::set<std::string>* catalog,
             std::set<std::string>* used, std::map<std::string, std::string>* defaulted)
        : module_(module),
          sink_(sink),
          catalog_(catalog),
          used_(used),
          defaulted_(defaulted) {}

    void run() {
        run_passes();
        shim::unify_router_bindings(module_);
    }

private:
    void run_passes() {
        shim::rewrite_svg(module_, sink_);
        check_imports();
        shim::rewrite_i18n(module_, sink_, i18n_, catalog_, used_, defaulted_);
        shim::rewrite_location(module_, sink_, location_local_);
        shim::rewrite_params(module_, sink_, params_local_);
        shim::rewrite_blocker(module_, sink_, blocker_local_);
        shim::rewrite_timer_hooks(module_, sink_);
        shim::rewrite_query_hooks(module_, sink_);
        shim::rewrite_forms(module_, sink_, forms_);
        shim::rewrite_search_params(module_, sink_, search_params_local_);
        shim::rewrite_navigate_elements(module_, sink_, navigate_element_local_);
        std::set<std::string> outlet_types;
        shim::rewrite_outlets(module_, sink_, outlet_local_, outlet_types);
        shim::rewrite_outlet_hook(module_, sink_, outlet_hook_local_);
        shim::rewrite_outlet_reads(module_, sink_, outlet_context_local_, outlet_types);
        shim::synthesize_outlet_contexts(module_, sink_, outlet_types);
        shim::rewrite_routes(module_, sink_, route_locals_);
        if (!create_local_.empty()) {
            shim::extract_stores(module_, create_local_, sink_);
        }
        shim::rewrite_store_hooks(module_, sink_);
        drop_store_imports();
        if (navigate_local_.empty() && link_locals_.empty()) {
            return;
        }
        for (ModuleItem& item : module_.items) {
            if (item.kind == ItemKind::Component) {
                rewrite_component(item);
            } else if (item.kind == ItemKind::Hook) {
                reject_in_hook(item);
            }
        }
    }

    // An imported store hook is rewritten away, so its import binds nothing the lowering could
    // resolve (issue #1113); the names go, and an import left empty goes with them.
    void drop_store_imports() {
        if (module_.imported_stores.empty()) {
            return;
        }
        for (ModuleItem& item : module_.items) {
            if (item.kind != ItemKind::Import || item.side_effect) {
                continue;
            }
            std::erase_if(item.names, [&](const ImportName& name) {
                return std::ranges::any_of(
                    module_.imported_stores, [&](const ImportedStore& store) {
                        return store.hook == name.local() && store.decl->hook == name.name;
                    });
            });
        }
        std::erase_if(module_.items, [](const ModuleItem& item) {
            return item.kind == ItemKind::Import && !item.side_effect && item.names.empty();
        });
    }

    void check_imports() {
        for (const ModuleItem& item : module_.items) {
            if (item.kind != ItemKind::Import || !is_shim_package(item.source)) {
                continue;
            }
            for (const ImportName& name : item.names) {
                check_name(item.source, name);
            }
        }
        std::erase_if(module_.items, [](const ModuleItem& item) {
            return item.kind == ItemKind::Import && is_shim_package(item.source);
        });
    }

    void check_name(const std::string& package, const ImportName& name) {
        const shim::Row* row = shim::find_row(package, name.name);
        const std::string where = "`" + excerpt(name.name) + "` of `" + excerpt(package) + "`";
        if (row == nullptr) {
            sink_.error(kUnsupported, where + " is not in the shim's coverage table", name.span,
                        std::string(shim::unlisted_hint(package)));
            return;
        }
        switch (row->status) {
        case shim::Status::Supported:
            if (package == "react-router-dom" || package == "react-router") {
                if (row->name == shim::kNavigateHook) {
                    navigate_local_ = std::string(name.local());
                } else if (row->name == "Routes") {
                    route_locals_.routes = std::string(name.local());
                } else if (row->name == "Route") {
                    route_locals_.route = std::string(name.local());
                } else if (row->name == "useLocation") {
                    location_local_ = std::string(name.local());
                } else if (row->name == "Outlet") {
                    outlet_local_ = std::string(name.local());
                } else if (row->name == "useOutlet") {
                    outlet_hook_local_ = std::string(name.local());
                } else if (row->name == "useOutletContext") {
                    outlet_context_local_ = std::string(name.local());
                } else if (row->name == "useParams") {
                    params_local_ = std::string(name.local());
                } else if (row->name == "useBlocker") {
                    blocker_local_ = std::string(name.local());
                } else if (row->name == "useSearchParams") {
                    search_params_local_ = std::string(name.local());
                } else if (row->name == "Navigate") {
                    navigate_element_local_ = std::string(name.local());
                } else if (row->name == "Link" || row->name == "NavLink") {
                    link_locals_[std::string(name.local())] = std::string(row->name);
                }
            } else if (package == "zustand" && row->name == shim::kCreate) {
                create_local_ = std::string(name.local());
            }
            shim::note_forms_import(forms_, package, row->name, name.local());
            if (package == shim::kReactI18nextPackage && row->name == shim::kUseTranslation) {
                i18n_.use_translation = std::string(name.local());
            } else if (package == shim::kI18nextPackage && row->name == shim::kTranslate) {
                i18n_.t = std::string(name.local());
            } else if (package == shim::kI18nextPackage && row->name == shim::kChangeLanguage) {
                i18n_.change_language = std::string(name.local());
            }
            break;
        case shim::Status::Unsupported:
            sink_.error(kUnsupported, where + " is outside the shim", name.span,
                        std::string(row->hint));
            break;
        }
    }

    [[nodiscard]] bool is_navigate_hook_call(const Expr& expr) const {
        return expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
               expr.operands[0]->kind == ExprKind::Identifier &&
               expr.operands[0]->text == navigate_local_;
    }

    void reject_in_hook(const ModuleItem& item) {
        for (const Statement& statement : item.body) {
            if (statement.init && is_navigate_hook_call(*statement.init)) {
                sink_.error(kForm, "`useNavigate` is not accepted inside a custom hook",
                            statement.span,
                            "call `useNavigate` in the component and pass a callback to the hook");
            }
        }
    }

    void rewrite_component(ModuleItem& item) {
        navigate_names_.clear();
        for (Statement& statement : item.body) {
            if (!statement.init || !is_navigate_hook_call(*statement.init)) {
                continue;
            }
            Expr& call = *statement.init;
            const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                               statement.object_pattern.empty() && statement.names.size() == 1 &&
                               call.operands.size() == 1 && call.type_args.empty();
            if (!plain) {
                sink_.error(kForm, "`useNavigate` is not written in its accepted form",
                            statement.span, "write `const navigate = useNavigate();`");
                continue;
            }
            call.operands[0]->text = "useService";
            auto type = std::make_unique<TypeNode>();
            type->kind = TypeKind::Name;
            type->span = call.operands[0]->span;
            type->text = std::string(kRouterService);
            call.type_args.push_back(std::move(type));
            navigate_names_.insert(statement.names.front());
        }
        for (Statement& statement : item.body) {
            if (statement.init) {
                rewrite_expr(*statement.init);
            }
            std::erase_if(statement.memo_deps, [this](const DependencyName& dependency) {
                return navigate_names_.count(dependency.name) != 0;
            });
        }
        uses_nav_path_ = false;
        if (item.returned) {
            rewrite_jsx(*item.returned);
        }
        if (uses_nav_path_) {
            const Span span = item.returned->span;
            std::vector<Statement> bindings = shim::navlink_bindings(span);
            item.body.insert(item.body.begin(), std::make_move_iterator(bindings.begin()),
                             std::make_move_iterator(bindings.end()));
        }
    }

    // `<Link to="/p">` and `<NavLink to="/p">` become the `a href` of ADR-059 group B, so the
    // internal path goes through `LinkRouter` (one behaviour for both spellings). Only what the
    // anchor can honor is accepted; a router-only attribute is reported, never dropped.
    void rewrite_link(JsxNode& node, const std::string& imported) {
        static constexpr std::string_view kRouterOnly[] = {
            "replace",       "state", "relative", "reloadDocument", "preventScrollReset",
            "viewTransition"};
        const bool nav = imported == "NavLink";
        JsxAttribute* to = nullptr;
        bool ok = true;
        for (JsxAttribute& attribute : node.attributes) {
            const bool router_only =
                std::ranges::find(kRouterOnly, attribute.name) != std::end(kRouterOnly);
            // A NavLink's `end` and function className/style are the active state, rewritten by
            // shim_navlink.cpp; on a Link, and for `caseSensitive`, they have no meaning.
            const bool active_state =
                attribute.name == "caseSensitive" || (!nav && attribute.name == "end");
            const bool callback_value =
                !nav && attribute.kind == JsxAttrKind::Expression && attribute.expr &&
                attribute.expr->kind == ExprKind::Arrow &&
                (attribute.name == "className" || attribute.name == "style");
            if (attribute.name == "to") {
                to = &attribute;
            } else if (router_only) {
                sink_.error(kForm,
                            "`" + attribute.name + "` of `" + imported + "` has no equivalent",
                            attribute.span,
                            "an internal link is a push; use navigate(path, { replace: true }) "
                            "from a handler for replace");
                ok = false;
            } else if (active_state || callback_value) {
                sink_.error(
                    kForm, "`" + attribute.name + "` of `" + imported + "` has no equivalent",
                    attribute.span,
                    nav ? "the match compares the published pathname as written; `caseSensitive` "
                          "has no switch"
                        : "only a NavLink has an active state");
                ok = false;
            }
        }
        const bool literal = to != nullptr && (to->kind == JsxAttrKind::String ||
                                               (to->kind == JsxAttrKind::Expression && to->expr &&
                                                to->expr->kind == ExprKind::String));
        if (!literal) {
            sink_.error(kForm, "`" + imported + "` takes `to` as a static string path",
                        node.tag_span,
                        "write to=\"/path\"; a computed path is a View with onClick={() => "
                        "navigate(...)}");
            ok = false;
        }
        if (!ok) {
            return;
        }
        if (to->kind == JsxAttrKind::Expression) {
            to->string_value = to->expr->text;
            to->expr.reset();
            to->kind = JsxAttrKind::String;
        }
        if (nav) {
            // A failed rewrite leaves the element a NavLink, as every other rejected form does.
            if (!shim::rewrite_navlink_state(node, sink_, to->string_value)) {
                return;
            }
            uses_nav_path_ = true;
            to = nullptr; // the rewrite may have reallocated the attributes
            for (JsxAttribute& attribute : node.attributes) {
                if (attribute.name == "to") {
                    to = &attribute;
                }
            }
        }
        to->name = "href";
        node.tag = "a";
    }

    void rewrite_jsx(JsxNode& node) {
        if (node.kind == JsxKind::Element) {
            const auto link = link_locals_.find(node.tag);
            if (link != link_locals_.end()) {
                rewrite_link(node, link->second);
            }
        }
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.expr) {
                rewrite_expr(*attribute.expr);
            }
        }
        for (JsxPtr& child : node.children) {
            if (child) {
                rewrite_jsx(*child);
            }
        }
        if (node.expr) {
            rewrite_expr(*node.expr);
        }
    }

    void rewrite_expr(Expr& expr) {
        for (ExprPtr& operand : expr.operands) {
            if (operand) {
                rewrite_expr(*operand);
            }
        }
        for (ObjectProperty& property : expr.properties) {
            if (property.value) {
                rewrite_expr(*property.value);
            }
        }
        if (expr.spread_base) {
            rewrite_expr(*expr.spread_base);
        }
        if (expr.jsx) {
            rewrite_jsx(*expr.jsx);
        }
        if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Identifier) {
            if (navigate_names_.count(expr.operands[0]->text) != 0) {
                rewrite_navigate_call(expr);
            } else if (expr.operands[0]->text == "useEffect" ||
                       expr.operands[0]->text == "useLayoutEffect") {
                drop_navigate_dependency(expr);
            }
        }
    }

    // `navigate` is stable in react-router and lint rules ask for it in a dependency list; here it
    // is a service binding, not a value, so it is dropped from the list. The body still decides
    // the exact-match check of the remaining names.
    void drop_navigate_dependency(Expr& effect) {
        if (effect.operands.size() < 3 || !effect.operands.back() ||
            effect.operands.back()->kind != ExprKind::Array) {
            return;
        }
        auto& elements = effect.operands.back()->operands;
        std::erase_if(elements, [this](const ExprPtr& element) {
            return element && element->kind == ExprKind::Identifier &&
                   navigate_names_.count(element->text) != 0;
        });
    }

    // `navigate(-1)`: a unary minus applied to the literal 1.
    [[nodiscard]] static bool is_minus_one(const Expr& arg) {
        return arg.kind == ExprKind::Unary && arg.text == "-" && arg.operands.size() == 1 &&
               arg.operands[0] && arg.operands[0]->kind == ExprKind::Number &&
               arg.operands[0]->number == 1.0;
    }

    // `{ replace: true }`/`{ replace: false }`; anything else is out of the table. Returns the
    // method name, or empty after reporting.
    [[nodiscard]] std::string_view options_method(const Expr& options) {
        if (options.kind == ExprKind::Object && options.properties.size() == 1 &&
            options.properties[0].key == "replace" && options.properties[0].value &&
            options.properties[0].value->kind == ExprKind::Boolean) {
            return options.properties[0].value->boolean ? "replace" : "push";
        }
        sink_.error(kForm, "`navigate` accepts only the `replace` option, as a boolean literal",
                    options.span,
                    "write `navigate(path, { replace: true })`; state, relative and "
                    "viewTransition have no equivalent");
        return {};
    }

    void rewrite_navigate_call(Expr& call) {
        const std::size_t argc = call.operands.size() - 1;
        std::string_view method = "push";
        bool keep_argument = true;
        if (argc == 0 || argc > 2) {
            sink_.error(kForm, "`navigate` takes a path and an optional options object", call.span,
                        "write `navigate(\"/path\")` or `navigate(-1)`");
            return;
        }
        const Expr& first = *call.operands[1];
        if (is_minus_one(first) && argc == 1) {
            method = "back";
            keep_argument = false;
        } else if (first.kind == ExprKind::Number || first.kind == ExprKind::Unary) {
            sink_.error(kForm, "`navigate(n)` with a number is supported only as `navigate(-1)`",
                        first.span, "use `navigate(-1)`, or navigate to a path");
            return;
        } else if (first.kind == ExprKind::Object) {
            sink_.error(kForm, "`navigate` takes a path string, not a location object", first.span,
                        "write `navigate(\"/orders/\" + id)`");
            return;
        } else if (argc == 2) {
            method = options_method(*call.operands[2]);
            if (method.empty()) {
                return;
            }
        }
        auto member = std::make_unique<Expr>();
        member->kind = ExprKind::Member;
        member->span = call.operands[0]->span;
        member->text = std::string(method);
        member->height = call.operands[0]->height + 1;
        member->operands.push_back(std::move(call.operands[0]));
        ExprPtr path = keep_argument ? std::move(call.operands[1]) : nullptr;
        call.operands.clear();
        call.operands.push_back(std::move(member));
        if (path) {
            call.operands.push_back(std::move(path));
        }
    }

    Module& module_;
    DiagnosticSink& sink_;
    std::string navigate_local_;
    shim::FormsLocals forms_;
    std::string location_local_;
    std::string params_local_;
    std::string blocker_local_;
    std::string search_params_local_;
    std::string navigate_element_local_;
    std::string outlet_local_;
    std::string outlet_context_local_;
    std::string outlet_hook_local_;
    std::string create_local_;
    shim::RouteLocals route_locals_;
    bool uses_nav_path_ = false; // the component being rewritten holds a NavLink
    const std::set<std::string>* catalog_;
    std::set<std::string>* used_;
    std::map<std::string, std::string>* defaulted_;
    shim::I18nLocals i18n_;
    std::set<std::string> navigate_names_;
    std::map<std::string, std::string> link_locals_; // local name -> Link or NavLink
};

} // namespace

void import_stores(Module& importer, const Module& declaring, std::string_view import_source) {
    for (const ModuleItem& item : importer.items) {
        if (item.kind != ItemKind::Import || item.side_effect || item.source != import_source) {
            continue;
        }
        for (const ImportName& name : item.names) {
            for (const StoreDecl& store : declaring.stores) {
                if (store.hook == name.name) {
                    importer.imported_stores.push_back(
                        ImportedStore{&store, std::string(name.local())});
                }
            }
        }
    }
}

void import_outlet_types(Module& importer, const Module& declaring,
                         std::string_view import_source) {
    for (const ModuleItem& item : importer.items) {
        if (item.kind != ItemKind::Import || item.side_effect || item.source != import_source) {
            continue;
        }
        for (const ImportName& name : item.names) {
            for (const ModuleItem& candidate : declaring.items) {
                if (candidate.kind != ItemKind::TypeAlias || candidate.name != name.name ||
                    !candidate.type || candidate.type->kind != TypeKind::Object) {
                    continue;
                }
                // One entry per imported name: a second import of the same source (or the same
                // name) must not duplicate the binding the shim looks up.
                bool bound = false;
                for (const ImportedOutletType& existing : importer.imported_outlet_types) {
                    if (existing.local == name.local()) {
                        bound = true;
                        break;
                    }
                }
                if (!bound) {
                    importer.imported_outlet_types.push_back(ImportedOutletType{
                        std::string(name.local()), candidate.name,
                        internal::clone_type(*candidate.type)});
                }
                break; // the first declaration of the name wins, as the lowering's table does
            }
        }
    }
}

bool is_shim_package(std::string_view specifier) noexcept {
    return shim::is_known_package(specifier);
}

void expand_shims(Module& module, DiagnosticSink& sink, const std::set<std::string>* catalog,
                  std::set<std::string>* used, std::map<std::string, std::string>* defaulted) {
    ShimPass(module, sink, catalog, used, defaulted).run();
}

} // namespace tessera::compiler::jsx
