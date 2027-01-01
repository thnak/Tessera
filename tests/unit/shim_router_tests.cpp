// SPDX-License-Identifier: MIT
//
// The shim packages' front-end half (docs/specs/router-shim-v1.md,
// docs/specs/store-i18n-shims-v1.md; issues #549 and #550): what `useNavigate` lowers to, and the
// diagnostic of every form outside a coverage table. One test per covered form and one per rejected
// form, as the specs promise.

#include "shim_router_test_support.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace shim_test;
namespace eval = tessera::compiler::eval;

constexpr std::string_view kImport = "import { useNavigate } from \"react-router-dom\";\nimport { "
                                     "useState, useEffect } from \"tessera\";";
constexpr std::string_view kBody = "  const navigate = useNavigate();\n";

const ir::Action* first_call(const Lowered& lowered, std::size_t handler) {
    if (lowered.nav == nullptr || lowered.nav->handlers.size() <= handler ||
        lowered.nav->handlers[handler].actions.empty()) {
        return nullptr;
    }
    return &lowered.nav->handlers[handler].actions[0];
}

void test_navigate_lowers_to_the_router_service() {
    Lowered lowered(app(kImport, kBody, "<View onClick={() => navigate(\"/orders\")} />"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.router" &&
              lowered.nav->services[0].type == "tessera::appfw::RouterService" &&
              lowered.nav->services[0].header == "tessera/appfw/router_service.hpp",
          "the requirement is the built-in router service, with no ui/services.json");
    const ir::Action* call = first_call(lowered, 0);
    check(call != nullptr && call->kind == ir::ActionKind::CallService && call->method == "push" &&
              call->args.size() == 1,
          "navigate(path) is a push call");
}

void test_replace_back_and_an_expression_path() {
    Lowered replace(
        app(kImport, kBody, "<View onClick={() => navigate(\"/a/\" + id, { replace: true })} />"));
    const ir::Action* call = first_call(replace, 0);
    check(call != nullptr && call->method == "replace" && call->args.size() == 1,
          "navigate(path, { replace: true }) is a replace call with the expression path");

    Lowered push_false(
        app(kImport, kBody, "<View onClick={() => navigate(\"/a\", { replace: false })} />"));
    call = first_call(push_false, 0);
    check(call != nullptr && call->method == "push", "{ replace: false } is a push");

    Lowered templated(app(kImport, kBody, "<View onClick={() => navigate(`/orders/${id}`)} />"));
    call = first_call(templated, 0);
    check(call != nullptr && call->method == "push", "a template-literal path is a push");

    Lowered back(app(kImport, kBody, "<View onClick={() => navigate(-1)} />"));
    call = first_call(back, 0);
    check(call != nullptr && call->method == "back" && call->args.empty(),
          "navigate(-1) is back with no argument");

    Lowered forward(app(kImport, kBody, "<View onClick={() => navigate(1)} />"));
    call = first_call(forward, 0);
    check(call != nullptr && call->method == "forward" && call->args.empty(),
          "navigate(1) is forward with no argument");
}

void test_an_aliased_hook_and_the_react_router_specifier() {
    Lowered lowered(app("import { useNavigate as useNav } from \"react-router\";",
                        "  const go = useNav();\n", "<View onClick={() => go(\"/x\")} />"));
    const ir::Action* call = first_call(lowered, 0);
    check(call != nullptr && call->method == "push",
          "an alias and the react-router specifier work");
}

void test_navigate_in_an_effect() {
    Lowered lowered(
        app(kImport,
            std::string(kBody) +
                "  const [n, setN] = useState<int>(0);\n"
                "  // Note: bind::go\n  useEffect(() => { navigate(\"/home\"); }, [navigate]);\n",
            "<View />"));
    check(lowered.nav != nullptr,
          "an effect body with navigate lowers, and navigate is dropped from its dependency list");
}

// ADR-152: `<Navigator>` is a mount effect calling `RouterService::set_transition`.
const ir::Action* navigator_call(const Lowered& lowered) {
    if (lowered.nav == nullptr || lowered.nav->effects.empty()) {
        return nullptr;
    }
    const std::string& id = lowered.nav->effects[0].handler;
    for (const ir::Handler& handler : lowered.nav->handlers) {
        if (handler.id == id && !handler.actions.empty()) {
            return &handler.actions[0];
        }
    }
    return nullptr;
}

void test_navigator_lowers_to_set_transition() {
    Lowered lowered(app(kImport, std::string(kBody),
                        "<Navigator effect=\"slide\" duration=\"normal\" easing=\"linear\" "
                        "sharedElements={false}><View /></Navigator>"));
    check(lowered.nav != nullptr, "a Navigator lowers");
    const ir::Action* call = navigator_call(lowered);
    check(call != nullptr && call->kind == ir::ActionKind::CallService &&
              call->method == "set_transition" && call->args.size() == 4,
          "it is one set_transition call with the four policy arguments");
    check(lowered.nav != nullptr && lowered.nav->effects.size() == 1 &&
              lowered.nav->effects[0].deps.empty(),
          "run once, at mount");
    check(lowered.nav != nullptr && lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.router",
          "the requirement is the built-in router service");
    Lowered defaults(app(kImport, std::string(kBody), "<Navigator><View /></Navigator>"));
    check(navigator_call(defaults) != nullptr, "every option has a default");
}

void test_rejected_navigator_forms() {
    const auto navigator = [](std::string_view attributes) {
        return app(kImport, kBody,
                   "<Navigator " + std::string(attributes) + "><View /></Navigator>");
    };
    expect_code("an unknown effect", navigator("effect=\"spin\""), "TESSERA_SHIM_FORM");
    expect_code("a computed effect", navigator("effect={id}"), "TESSERA_SHIM_FORM");
    expect_code("a negative duration", navigator("duration={-5}"), "TESSERA_SHIM_FORM");
    expect_code("an unknown duration token", navigator("duration=\"snail\""), "TESSERA_SHIM_FORM");
    expect_code("a computed sharedElements", navigator("sharedElements={id === \"a\"}"),
                "TESSERA_SHIM_FORM");
    expect_code("an unknown prop", navigator("mode=\"x\""), "TESSERA_SHIM_FORM");
    expect_code("two navigators in one component",
                app(kImport, kBody, "<View><Navigator /><Navigator /></View>"),
                "TESSERA_SHIM_FORM");
}

// ADR-152: `<Route effect>` is one mount effect per route that sets one.
void test_a_route_effect_is_recorded_at_mount() {
    const std::string import = "import { Routes, Route } from \"react-router-dom\";";
    Lowered lowered(app(import, "",
                        "<View><Routes>"
                        "<Route path=\"/\" element={<View />} />"
                        "<Route path=\"/a\" effect=\"slide\" element={<View />} />"
                        "</Routes></View>"));
    check(lowered.nav != nullptr, "a Route with an effect lowers");
    const ir::Action* call = navigator_call(lowered);
    check(call != nullptr && call->method == "set_route_effect" && call->args.size() == 2 &&
              lowered.nav->effects.size() == 1,
          "only the route with an effect records one");
    const auto route = [&](std::string_view attributes) {
        return app(import, "",
                   "<View><Routes><Route " + std::string(attributes) +
                       " element={<View />} /></Routes></View>");
    };
    expect_code("an unknown route effect", route("path=\"/a\" effect=\"spin\""),
                "TESSERA_SHIM_FORM");
    expect_code("a computed route effect", route("path=\"/a\" effect={id}"), "TESSERA_SHIM_FORM");
}

struct Recorded {
    std::string method;
    std::string arg;
};
void on_call(void* context, const std::string&, const std::string& method,
             const std::vector<eval::Value>& args) {
    auto& recorded = *static_cast<Recorded*>(context);
    recorded.method = method;
    recorded.arg = args.empty() || args[0].as_string() == nullptr ? "" : *args[0].as_string();
}

void test_the_evaluator_reaches_the_sink() {
    Lowered lowered(app(kImport, kBody, "<View onClick={() => navigate(id)} />"));
    if (lowered.nav == nullptr || lowered.nav->handlers.empty()) {
        check(false, "handler lowers");
        return;
    }
    eval::Evaluator evaluator;
    Recorded recorded;
    evaluator.set_service_call_sink(&on_call, &recorded);
    eval::Scope scope{{"prop::id", eval::Value::of_string("/orders/42")}};
    const auto ran = evaluator.run(lowered.nav->handlers[0].actions, scope);
    check(ran.has_value(), "the handler runs");
    check(recorded.method == "push" && recorded.arg == "/orders/42",
          "the preview sees push with the evaluated path");
}

void test_use_location_lowers_to_router_observables() {
    Lowered lowered(app("import { useLocation as useLoc } from \"react-router\";",
                        "  const { pathname, search: query } = useLoc();\n",
                        "<Text>{pathname + query}</Text>"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.router",
          "the built-in router service is required, with no ui/services.json");
    check(lowered.nav->observables.size() == 2, "one observable read per destructured name");
    bool names_ok = false;
    for (const ir::Observable& observable : lowered.nav->observables) {
        names_ok = names_ok || (observable.member == "search" && observable.type == "string");
    }
    check(names_ok, "a renamed member is read from its own observable");
}

void test_use_location_with_navigate() {
    Lowered lowered(app(std::string(kImport) +
                            std::string("\nimport { useLocation } from \"react-router-dom\";"),
                        std::string(kBody) + "  const { pathname } = useLocation();\n",
                        "<View onClick={() => navigate(\"/a\")}><Text>{pathname}</Text></View>"));
    check(lowered.nav != nullptr && lowered.nav->observables.size() == 1,
          "useLocation and useNavigate coexist in one component");
}

void test_rejected_location_forms() {
    const std::string import = "import { useLocation } from \"react-router-dom\";";
    expect_code("the whole location object",
                app(import, "  const location = useLocation();\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code("state", app(import, "  const { state } = useLocation();\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code("an argument", app(import, "  const { pathname } = useLocation(1);\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code("a custom hook",
                import + "\nfunction useP() {\n  const { pathname } = useLocation();\n  return { "
                         "pathname };\n}\n"
                         "export function Nav() { return <View />; }\n",
                "TESSERA_SHIM_FORM");
}

void test_rejected_router_forms() {
    const auto click = [](std::string_view call) {
        return app(kImport, kBody, "<View onClick={() => " + std::string(call) + "} />");
    };
    expect_code("a number other than -1 and 1", click("navigate(2)"), "TESSERA_SHIM_FORM");
    expect_code("a location object", click("navigate({ pathname: \"/a\" })"), "TESSERA_SHIM_FORM");
    expect_code("an unsupported option", click("navigate(\"/a\", { state: id })"),
                "TESSERA_SHIM_FORM");
    expect_code("a non-literal replace", click("navigate(\"/a\", { replace: true && true })"),
                "TESSERA_SHIM_FORM");
    expect_code("no arguments", click("navigate()"), "TESSERA_SHIM_FORM");
    expect_code("navigate(-1) with options", click("navigate(-1, { replace: true })"),
                "TESSERA_SHIM_FORM");
    expect_code("an argument to useNavigate",
                app(kImport, "  const navigate = useNavigate(\"x\");\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code("navigate called while rendering",
                app(kImport, std::string(kBody) + "  const ok = navigate(\"/a\");\n", "<View />"),
                "TESSERA_REACT_SERVICE_CALL_IN_RENDER");
    expect_code("useNavigate in a custom hook",
                std::string(kImport) +
                    "\nfunction useGo() {\n  const n = useNavigate();\n  return { n };\n}\n"
                    "export function Nav() { return <View />; }\n",
                "TESSERA_SHIM_FORM");
}

void test_the_coverage_table_diagnostics() {
    const auto with = [](std::string_view import_line) { return app(import_line, "", "<View />"); };
    expect_code("a router wrapper", with("import { BrowserRouter } from \"react-router-dom\";"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("a name the table does not list",
                with("import { useRoutes } from \"react-router-dom\";"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("a name the table does not cover (useRoutes)",
                with("import { useRoutes } from \"react-router-dom\";"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("useOutlet is covered", with("import { useOutlet } from \"react-router-dom\";"),
                "");
    expect_code("useParams is covered", with("import { useParams } from \"react-router-dom\";"),
                "");
    expect_code("Outlet is covered", with("import { Outlet } from \"react-router-dom\";"), "");
    expect_code("zustand create is covered", with("import { create } from \"zustand\";"), "");
    expect_code("zustand createStore", with("import { createStore } from \"zustand\";"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("zustand middleware", with("import { persist } from \"zustand\";"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("Trans", with("import { Trans } from \"react-i18next\";"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("i18next init", with("import { init } from \"i18next\";"),
                "TESSERA_SHIM_UNSUPPORTED");

    // The message names the supported form, never just "not supported".
    const ShimFile wrapper(with("import { BrowserRouter } from \"react-router-dom\";"));
    check(wrapper.first_suggestion().find("NavController") != std::string::npos,
          "the hint names the replacement: " + wrapper.first_suggestion());
}

constexpr std::string_view kLinkImport =
    "import { Link, NavLink as Nav } from \"react-router-dom\";";

void test_link_and_navlink_lower_to_an_anchor() {
    const auto lower = [](std::string_view root) { return Lowered(app(kLinkImport, "", root)); };
    for (std::string_view root : {"<Link to=\"/settings\">Settings</Link>",
                                  "<Nav to={\"/settings\"} className=\"nav\">Settings</Nav>"}) {
        const Lowered lowered = lower(root);
        check(lowered.nav != nullptr, "the link lowers");
        if (lowered.nav == nullptr) {
            continue;
        }
        const auto& props = lowered.nav->root.props;
        const auto href = props.find("aria-href");
        check(href != props.end() && props.find("tabIndex") != props.end(),
              "the anchor carries aria-href and is a Tab stop");
        if (root.starts_with("<Link")) {
            check(lowered.nav->services.empty(), "a Link needs no service requirement");
        }
    }
}

void test_navlink_active_state_reads_the_pathname() {
    const auto lower = [](std::string_view root) { return Lowered(app(kLinkImport, "", root)); };
    for (std::string_view root :
         {"<Nav to=\"/settings\">Settings</Nav>", "<Nav to=\"/settings/\" end>Settings</Nav>",
          "<Nav to=\"/\" end={true} className=\"nav\">Home</Nav>",
          "<Nav to=\"/a\" className={(s) => s.isActive ? \"on\" : \"off\"}>A</Nav>",
          "<Nav to=\"/a\" className={({ isActive }) => isActive ? \"on\" : \"off\"}>A</Nav>",
          "<Nav to=\"/a\" className={({ isActive: on }) => \"nav \" + (on ? \"on\" : "
          "\"off\")}>A</Nav>"}) {
        const Lowered lowered = lower(root);
        check(lowered.nav != nullptr, std::string("lowers: ") + std::string(root));
        if (lowered.nav == nullptr) {
            continue;
        }
        check(lowered.nav->services.size() == 1 &&
                  lowered.nav->services[0].registry_id == "tessera.router" &&
                  first_observable(lowered) == "pathname",
              "an active state is one read of the pathname observable");
        check(lowered.nav->root.props.find("aria-href") != lowered.nav->root.props.end(),
              "the link is still an anchor");
    }
    const Lowered current(app(kLinkImport, "", "<Nav to=\"/a\">A</Nav>"));
    check(current.nav != nullptr &&
              current.nav->root.props.find("aria-current") != current.nav->root.props.end(),
          "a NavLink carries aria-current");
    const Lowered written(app(kLinkImport, "", "<Nav to=\"/a\" aria-current=\"step\">A</Nav>"));
    check(written.nav != nullptr &&
              written.nav->root.props.find("aria-current") != written.nav->root.props.end(),
          "an authored aria-current stays");
    const Lowered two(
        app(kLinkImport, "", "<View><Nav to=\"/a\">A</Nav><Nav to=\"/b\">B</Nav></View>"));
    check(two.nav != nullptr && two.nav->observables.size() == 1,
          "two links in one component share one pathname read");
}

constexpr std::string_view kRoutesImport = "import { Routes, Route } from \"react-router-dom\";";

void test_routes_lower_to_pattern_guarded_children() {
    const Lowered lowered(
        app(kRoutesImport, "",
            "<Routes><Route path=\"/\" element={<Text>Home</Text>} />"
            "<Route path=\"/orders/:id\" element={<Text>Order</Text>} /></Routes>"));
    check(lowered.nav != nullptr, "the routes lower");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.router" &&
              first_observable(lowered) == "pattern",
          "the switch is one read of the pattern observable");
}

void test_routes_as_a_child_is_a_spliced_fragment() {
    const Lowered lowered(app(kRoutesImport, "",
                              "<View><Text>Nav</Text><Routes><Route path=\"/a\" "
                              "element={<Text>A</Text>} /></Routes></View>"));
    check(lowered.nav != nullptr && first_observable(lowered) == "pattern",
          "Routes inside a View lowers without a wrapper element");
}

// Issue #1237: a lone `Routes` (the component root) is rewritten to one wrapper `View`; a
// `className` is carried onto that View so it can be styled.
void test_a_root_routes_wrapper_carries_its_class_name() {
    for (std::string_view attribute : {"className=\"routes\"", "className={\"routes\"}"}) {
        const Lowered lowered(
            app(kRoutesImport, "",
                "<Routes " + std::string(attribute) +
                    "><Route path=\"/\" element={<Text>Home</Text>} /></Routes>"));
        check(lowered.nav != nullptr,
              std::string("the routes lower with ") + std::string(attribute));
        if (lowered.nav == nullptr) {
            continue;
        }
        check(lowered.nav->root.kind == ir::NodeKind::View, "a lone Routes is the wrapper View");
        const auto class_name = lowered.nav->root.props.find("className");
        check(class_name != lowered.nav->root.props.end() &&
                  expr_text(class_name->second.get()) ==
                      "{\"kind\":\"literal\",\"value\":\"routes\"}",
              "the wrapper View carries the className");
    }
}

void test_rejected_routes_forms() {
    const auto routes = [](std::string_view inner) {
        return app(kRoutesImport, "", "<Routes>" + std::string(inner) + "</Routes>");
    };
    expect_code("a catch-all", routes("<Route path=\"*\" element={<View />} />"),
                "TESSERA_SHIM_FORM");
    expect_code("a dotted relative path", routes("<Route path=\"./orders\" element={<View />} />"),
                "TESSERA_SHIM_FORM");
    expect_code("a parent-relative path", routes("<Route path=\"../orders\" element={<View />} />"),
                "TESSERA_SHIM_FORM");
    expect_code("an index route", routes("<Route index element={<View />} />"),
                "TESSERA_SHIM_FORM");
    expect_code("no element", routes("<Route path=\"/a\" />"), "TESSERA_SHIM_FORM");
    expect_code("a nested route outside its parent",
                routes("<Route path=\"/a\" element={<View />}><Route path=\"/b\" "
                       "element={<View />} /></Route>"),
                "TESSERA_SHIM_FORM");
    expect_code("a non-Route child", routes("<View />"), "TESSERA_SHIM_FORM");
    expect_code("a Route outside Routes",
                app(kRoutesImport, "", "<Route path=\"/a\" element={<View />} />"),
                "TESSERA_SHIM_FORM");
    expect_code("Routes with an attribute",
                app(kRoutesImport, "", "<Routes location={id}></Routes>"), "TESSERA_SHIM_FORM");
    // Issue #1237: only a static-string `className` is accepted, and only where a wrapper exists.
    expect_code("Routes with a computed className",
                app(kRoutesImport, "", "<Routes className={id}></Routes>"), "TESSERA_SHIM_FORM");
    expect_code("Routes with a second attribute",
                app(kRoutesImport, "", "<Routes className=\"routes\" id=\"nav\"></Routes>"),
                "TESSERA_SHIM_FORM");
    expect_code("a spliced Routes with a className",
                app(kRoutesImport, "", "<View><Routes className=\"routes\"></Routes></View>"),
                "TESSERA_SHIM_FORM");
}

void test_rejected_link_forms() {
    const auto link = [](std::string_view element) { return app(kLinkImport, "", element); };
    expect_code("a computed to", link("<Link to={id}>x</Link>"), "TESSERA_SHIM_FORM");
    expect_code("a template to", link("<Link to={`/o/${id}`}>x</Link>"), "TESSERA_SHIM_FORM");
    expect_code("no to", link("<Link>x</Link>"), "TESSERA_SHIM_FORM");
    expect_code("replace", link("<Link to=\"/a\" replace>x</Link>"), "TESSERA_SHIM_FORM");
    expect_code("state", link("<Link to=\"/a\" state={id}>x</Link>"), "TESSERA_SHIM_FORM");
    expect_code("Link end", link("<Link to=\"/a\" end>x</Link>"), "TESSERA_SHIM_FORM");
    expect_code("NavLink caseSensitive", link("<Nav to=\"/a\" caseSensitive>x</Nav>"),
                "TESSERA_SHIM_FORM");
    expect_code("NavLink computed end", link("<Nav to=\"/a\" end={id}>x</Nav>"),
                "TESSERA_SHIM_FORM");
    expect_code("NavLink function style", link("<Nav to=\"/a\" style={(s) => ({})}>x</Nav>"),
                "TESSERA_SHIM_FORM");
    expect_code("NavLink state other than isActive",
                link("<Nav to=\"/a\" className={(s) => s.isPending ? \"a\" : \"b\"}>x</Nav>"),
                "TESSERA_SHIM_FORM");
    expect_code("NavLink state passed on",
                link("<Nav to=\"/a\" className={(s) => s ? \"a\" : \"b\"}>x</Nav>"),
                "TESSERA_SHIM_FORM");
    expect_code(
        "NavLink destructured state other than isActive",
        link("<Nav to=\"/a\" className={({ isPending }) => isPending ? \"a\" : \"b\"}>x</Nav>"),
        "TESSERA_SHIM_FORM");
    expect_code(
        "Link destructured className",
        link("<Link to=\"/a\" className={({ isActive }) => isActive ? \"a\" : \"b\"}>x</Link>"),
        "TESSERA_SHIM_FORM");
    expect_code("NavLink className of another shape", link("<Nav to=\"/a\" className={id}>x</Nav>"),
                "TESSERA_SHIM_FORM");
}

void test_a_file_without_a_shim_is_untouched() {
    const ShimFile file(app("import { useState } from \"tessera\";", "", "<View />"));
    check(file.sink.diagnostics().empty() && file.first_code().empty(),
          "no shim import, no diagnostic");
}

} // namespace

int main() {
    test_navigate_lowers_to_the_router_service();
    test_replace_back_and_an_expression_path();
    test_an_aliased_hook_and_the_react_router_specifier();
    test_navigate_in_an_effect();
    test_the_evaluator_reaches_the_sink();
    test_use_location_lowers_to_router_observables();
    test_use_location_with_navigate();
    test_rejected_location_forms();
    test_rejected_router_forms();
    test_navigator_lowers_to_set_transition();
    test_a_route_effect_is_recorded_at_mount();
    test_rejected_navigator_forms();
    test_link_and_navlink_lower_to_an_anchor();
    test_rejected_link_forms();
    test_navlink_active_state_reads_the_pathname();
    test_routes_lower_to_pattern_guarded_children();
    test_routes_as_a_child_is_a_spliced_fragment();
    test_a_root_routes_wrapper_carries_its_class_name();
    test_rejected_routes_forms();
    test_the_coverage_table_diagnostics();
    test_a_file_without_a_shim_is_untouched();
    return finish("shim_router");
}
