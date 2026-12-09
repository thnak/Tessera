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
    check(has_call(*lowered.nav, "set_block"), "the effect holds the guard");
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
    expect_code("a function condition that reads the locations",
                with("  const blocker = useBlocker((tx) => dirty && tx.x);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a block-bodied function condition",
                with("  const blocker = useBlocker(() => { return dirty; });\n"),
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
    expect_code("getAll", with("<Text>{params.getAll(\"q\")}</Text>"), "TESSERA_SHIM_FORM");
    expect_code("a five-key set",
                with("<View onClick={() => setParams({ a: \"1\", b: \"2\", c: \"3\", d: \"4\", "
                     "e: \"5\" })} />"),
                "TESSERA_SHIM_FORM");
    expect_code("an unknown option",
                with("<View onClick={() => setParams({ a: \"1\" }, { state: id })} />"),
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

void test_a_compound_or_function_condition_is_the_effect_condition() {
    Lowered compound(app(imports(kBlockerImport),
                         "  const [dirty, setDirty] = useState<bool>(false);\n"
                         "  const [saved, setSaved] = useState<bool>(false);\n"
                         "  const blocker = useBlocker(dirty && !saved);\n",
                         "<Text>{blocker.state === \"blocked\" ? \"Leave?\" : \"Edit\"}</Text>"));
    check(compound.nav != nullptr && compound.nav->effects.size() == 1 &&
              has_call(*compound.nav, "set_block"),
          "a compound condition lowers to one keyed effect");
    Lowered function(app(imports(kBlockerImport),
                         "  const [dirty, setDirty] = useState<bool>(false);\n"
                         "  const blocker = useBlocker(() => dirty);\n",
                         "<Text>{blocker.state}</Text>"));
    check(compound.nav != nullptr && compound.nav->effects.size() == 1 &&
              compound.nav->effects[0].deps.size() == 2,
          "the effect depends on every name of the compound condition");
    check(function.nav != nullptr && function.nav->effects.size() == 1 &&
              function.nav->effects[0].deps.size() == 1,
          "a function condition that ignores its locations is its body");
}

void test_two_blockers_are_two_keyed_holds() {
    Lowered lowered(app(imports(kBlockerImport),
                        "  const [a, setA] = useState<bool>(false);\n"
                        "  const [b, setB] = useState<bool>(false);\n"
                        "  const first = useBlocker(a);\n"
                        "  const second = useBlocker(b);\n",
                        "<Text>{first.state + second.state}</Text>"));
    check(lowered.nav != nullptr && lowered.nav->effects.size() == 2,
          "each blocker has its own keyed effect, so they hold and release independently");
    check(lowered.nav != nullptr && lowered.nav->services.size() == 1,
          "one router requirement serves both");
}

void test_search_params_has_and_multi_key_set() {
    Lowered lowered(
        app(imports(kParamsImport), "  const [params, setParams] = useSearchParams();\n",
            "<View onClick={() => setParams({ page: \"1\", q: \"\" }, { replace: true })}>"
            "<Text>{params.has(\"q\") ? \"filtered\" : \"all\"}</Text></View>"));
    check(lowered.nav != nullptr, "has() and a two-key set lower");
    if (lowered.nav != nullptr) {
        check(lowered.nav->observables.size() == 1 && lowered.nav->observables[0].key == "q",
              "has(\"q\") reads the q observable");
        check(has_call(*lowered.nav, "set_query2"), "two keys are one set_query2 call");
    }
}

void test_typed_search_params() {
    Lowered lowered(app(imports(kParamsImport),
                        "  const [params, setParams] = useSearchParams<{ page: int; q: string; "
                        "open: bool }>();\n",
                        "<View onClick={() => setParams({ page: params.get(\"page\") + 1 })}>"
                        "<Text>{params.get(\"q\")}</Text>"
                        "<Text>{params.get(\"open\") ? \"o\" : \"c\"}</Text></View>"));
    check(lowered.nav != nullptr, "a typed useSearchParams lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    bool int_read = false;
    bool string_read = false;
    for (const ir::Observable& observable : lowered.nav->observables) {
        int_read = int_read || (observable.member == "query_int" && observable.key == "page" &&
                                observable.type == "int");
        string_read = string_read || (observable.member == "query" && observable.key == "q");
    }
    check(int_read, "an int key reads the integer observable");
    check(string_read, "a string key reads the string observable");
    check(has_call(*lowered.nav, "set_query"), "the typed set is a set_query call");
    expect_code("a key that is not declared",
                app(imports(kParamsImport),
                    "  const [params] = useSearchParams<{ page: int }>();\n",
                    "<Text>{params.get(\"other\")}</Text>"),
                "TESSERA_SHIM_FORM");
    expect_code("a type outside int, string and bool",
                app(imports(kParamsImport),
                    "  const [params] = useSearchParams<{ page: float }>();\n", "<View />"),
                "TESSERA_SHIM_FORM");
}

void test_search_params_defaults() {
    Lowered lowered(app(imports(kParamsImport),
                        "  const [params] = useSearchParams({ page: 1, sort: \"name\" });\n",
                        "<Text>{params.get(\"sort\")}</Text>"));
    check(lowered.nav != nullptr, "a default object lowers");
    expect_code("a computed default",
                app(imports(kParamsImport), "  const [params] = useSearchParams({ page: id });\n",
                    "<View />"),
                "TESSERA_SHIM_FORM");
}

void test_use_params_type_argument() {
    constexpr std::string_view kParams = "import { useParams } from \"react-router-dom\";";
    Lowered literal(app(imports(kParams), "  const { slug } = useParams<\"slug\" | \"id\">();\n",
                        "<Text>{slug}</Text>"));
    check(literal.nav != nullptr, "a literal-union type argument lowers");
    Lowered record(app(imports(kParams), "  const { slug } = useParams<{ slug: string }>();\n",
                       "<Text>{slug}</Text>"));
    check(record.nav != nullptr, "a record type argument lowers");
    expect_code("a param the type does not declare",
                app(imports(kParams), "  const { slug } = useParams<\"id\">();\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code("a non-string param type",
                app(imports(kParams), "  const { id } = useParams<{ id: int }>();\n", "<View />"),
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
    test_a_compound_or_function_condition_is_the_effect_condition();
    test_two_blockers_are_two_keyed_holds();
    test_search_params_has_and_multi_key_set();
    test_typed_search_params();
    test_search_params_defaults();
    test_use_params_type_argument();
    test_use_search_params_reads_and_writes_the_query();
    test_a_repeated_key_is_one_read_and_the_setter_is_optional();
    test_rejected_search_params_forms();
    test_navigate_is_a_navigate_on_mount_component();
    test_navigate_without_replace_pushes();
    test_rejected_navigate_forms();
    test_the_names_are_covered_by_the_table();
    return finish("shim_router_guards");
}