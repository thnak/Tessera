// SPDX-License-Identifier: MIT
//
// The guard half of the react-router shim (docs/specs/router-shim-v1.md sections 4.4 to 4.6,
// ADR-105, issues #1528 and #1529): `useBlocker`, `useSearchParams` and `<Navigate>`. One test per
// accepted form and one per rejected form.

#include "shim_router_test_support.hpp"

#include <string>
#include <string_view>

namespace {

using namespace shim_test;

constexpr std::string_view kTessera = "import { useState } from \"tessera\";\n";
constexpr std::string_view kBlockerImport = "import { useBlocker } from \"react-router-dom\";";
constexpr std::string_view kParamsImport = "import { useSearchParams } from \"react-router-dom\";";
constexpr std::string_view kNavigateImport = "import { Navigate } from \"react-router-dom\";";

std::string imports(std::string_view shim) {
    return std::string(shim) + "\n" + std::string(kTessera);
}

bool has_call(const ir::Component& component, std::string_view method) {
    for (const ir::Handler& handler : component.handlers) {
        for (const ir::Action& action : handler.actions) {
            if (action.kind == ir::ActionKind::CallService && action.method == method) {
                return true;
            }
        }
    }
    return false;
}

void test_use_blocker_lowers_to_a_guard_effect() {
    Lowered lowered(
        app(imports(kBlockerImport),
            "  const [dirty, setDirty] = useState<bool>(false);\n"
            "  const blocker = useBlocker(dirty);\n",
            "<View onClick={() => blocker.proceed()} onPointerDown={() => blocker.reset()}>"
            "<Text>{blocker.state === \"blocked\" ? \"Leave?\" : \"Edit\"}</Text></View>"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.router",
          "the built-in router service is the one requirement");
    check(lowered.nav->effects.size() == 1, "one guard effect");
    if (lowered.nav->effects.size() == 1) {
        const ir::Effect& effect = lowered.nav->effects[0];
        check(effect.deps.size() == 1 && effect.deps[0] == "state::dirty",
              "the effect re-runs when the condition changes");
        check(!effect.cleanup.empty(), "unmount releases the guard");
    }
    check(has_call(*lowered.nav, "block"), "the effect and its cleanup call block");
    check(has_call(*lowered.nav, "proceed"), "blocker.proceed() is the proceed call");
    check(has_call(*lowered.nav, "reset_block"), "blocker.reset() is the reset_block call");
    check(first_observable(lowered) == "block_state",
          "blocker.state reads the block_state observable");
}

void test_rejected_blocker_forms() {
    const auto with = [](std::string_view call, std::string_view root = "<View />") {
        return app(imports(kBlockerImport),
                   "  const [dirty, setDirty] = useState<bool>(false);\n" + std::string(call),
                   root);
    };
    expect_code("a function condition", with("  const blocker = useBlocker(() => true);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a compound condition", with("  const blocker = useBlocker(dirty && true);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("no argument", with("  const blocker = useBlocker();\n"), "TESSERA_SHIM_FORM");
    expect_code("a destructured result", with("  const { state } = useBlocker(dirty);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("the blocker object as a value",
                with("  const blocker = useBlocker(dirty);\n",
                     "<View onClick={() => setDirty(blocker)} />"),
                "TESSERA_SHIM_FORM");
    expect_code("blocker.location",
                with("  const blocker = useBlocker(dirty);\n", "<Text>{blocker.location}</Text>"),
                "TESSERA_SHIM_FORM");
    expect_code(
        "useBlocker in a custom hook",
        imports(kBlockerImport) +
            "\nfunction useGuard(d: bool) {\n  const b = useBlocker(d);\n  return { b };\n}\n"
            "export function Nav() { return <View />; }\n",
        "TESSERA_SHIM_FORM");
}

void test_use_search_params_reads_and_writes_the_query() {
    Lowered lowered(app(imports(kParamsImport),
                        "  const [searchParams, setSearchParams] = useSearchParams();\n"
                        "  const page = searchParams.get(\"page\");\n",
                        "<View onClick={() => setSearchParams({ page: \"2\" })}>"
                        "<Text>{page + searchParams.get(\"q\")}</Text></View>"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.router",
          "the built-in router service is the one requirement");
    check(lowered.nav->observables.size() == 2, "one keyed read per distinct literal key");
    if (lowered.nav->observables.size() == 2) {
        const ir::Observable& page = lowered.nav->observables[0];
        const ir::Observable& q = lowered.nav->observables[1];
        check(page.member == "query" && page.keyed && page.key == "page" && page.type == "string",
              "page reads query(\"page\")");
        check(q.keyed && q.key == "q", "q reads query(\"q\")");
    }
    check(has_call(*lowered.nav, "set_query"), "setSearchParams is a set_query call");
}

void test_a_repeated_key_is_one_read_and_the_setter_is_optional() {
    Lowered lowered(app(imports(kParamsImport), "  const [params] = useSearchParams();\n",
                        "<Text>{params.get(\"q\") + params.get(\"q\")}</Text>"));
    check(lowered.nav != nullptr && lowered.nav->observables.size() == 1,
          "the same key is read once");
}

void test_rejected_search_params_forms() {
    const auto with = [](std::string_view root,
                         std::string_view decl =
                             "  const [params, setParams] = useSearchParams();\n") {
        return app(imports(kParamsImport), decl, root);
    };
    expect_code("a computed key", with("<Text>{params.get(id)}</Text>"), "TESSERA_SHIM_FORM");
    expect_code("has()", with("<Text>{params.has(\"q\")}</Text>"), "TESSERA_SHIM_FORM");
    expect_code("a multi-key set",
                with("<View onClick={() => setParams({ a: \"1\", b: \"2\" })} />"),
                "TESSERA_SHIM_FORM");
    expect_code("an updater function", with("<View onClick={() => setParams((p) => p)} />"),
                "TESSERA_SHIM_FORM");
    expect_code("the setter as a value", with("<View onClick={setParams} />"), "TESSERA_SHIM_FORM");
    expect_code("a type argument",
                with("<View />", "  const [params] = useSearchParams<string>();\n"),
                "TESSERA_SHIM_FORM");
    expect_code("an object result", with("<View />", "  const { get } = useSearchParams();\n"),
                "TESSERA_SHIM_FORM");
}

void test_navigate_is_a_navigate_on_mount_component() {
    Lowered lowered(app(imports(kNavigateImport), "  const [ok, setOk] = useState<bool>(false);\n",
                        "<View>{!ok && <Navigate to=\"/login\" replace />}</View>"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.result.has_value()) {
        const ir::Component* mount = find_component(*lowered.result, "TesseraNavigateReplace");
        check(mount != nullptr, "the synthesized navigate component is lowered");
        if (mount != nullptr) {
            check(mount->effects.size() == 1 && mount->effects[0].deps.size() == 1 &&
                      mount->effects[0].deps[0] == "prop::to",
                  "it navigates when it mounts, and again if the target changes");
            check(has_call(*mount, "replace"), "replace maps to the replace call");
        }
    }
}

void test_navigate_without_replace_pushes() {
    Lowered lowered(app(imports(kNavigateImport), "", "<Navigate to={\"/a/\" + id} />"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.result.has_value()) {
        const ir::Component* mount = find_component(*lowered.result, "TesseraNavigatePush");
        check(mount != nullptr && has_call(*mount, "push"), "no replace flag is a push");
        check(find_component(*lowered.result, "TesseraNavigateReplace") == nullptr,
              "only the spelling used is synthesized");
    }
}

void test_rejected_navigate_forms() {
    const auto with = [](std::string_view element) {
        return app(imports(kNavigateImport), "", element);
    };
    expect_code("no target", with("<Navigate replace />"), "TESSERA_SHIM_FORM");
    expect_code("state", with("<Navigate to=\"/a\" state={id} />"), "TESSERA_SHIM_FORM");
    expect_code("a computed replace", with("<Navigate to=\"/a\" replace={id} />"),
                "TESSERA_SHIM_FORM");
}

void test_the_names_are_covered_by_the_table() {
    expect_code("useBlocker import", app(imports(kBlockerImport), "", "<View />"), "");
    expect_code("useSearchParams import", app(imports(kParamsImport), "", "<View />"), "");
    expect_code("Navigate import", app(imports(kNavigateImport), "", "<View />"), "");
}

} // namespace

int main() {
    test_use_blocker_lowers_to_a_guard_effect();
    test_rejected_blocker_forms();
    test_use_search_params_reads_and_writes_the_query();
    test_a_repeated_key_is_one_read_and_the_setter_is_optional();
    test_rejected_search_params_forms();
    test_navigate_is_a_navigate_on_mount_component();
    test_navigate_without_replace_pushes();
    test_rejected_navigate_forms();
    test_the_names_are_covered_by_the_table();
    return finish("shim_router_guards");
}
