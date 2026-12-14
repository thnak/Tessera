// SPDX-License-Identifier: MIT

// `useAsyncEffect` through the front end (ADR-104 decision 2, issue #1524): the parser accepts
// `async () => {}` and `await` only there, the analyzer limits the body to inline statements and
// `await sleep(ms)`, and lowering marks the effect `async`, splits nothing yet (the `await` is an
// action) and declares the `AsyncEffectHost` requirement.

#include "hook_expansion_test_util.hpp"

namespace {

using namespace hook_expansion_test;

std::string component(const std::string& body) {
    return "import { useState, useEffect, useAsyncEffect } from \"tessera\";\n"
           "export function Loader() {\n"
           "  const [stage, setStage] = useState<int>(0);\n"
           "  const [delay, setDelay] = useState<int>(500);\n" +
           body + "  return <Text>{stage}</Text>;\n}\n";
}

// Every diagnostic code of the pipeline, in the order the stages report them.
std::string all_codes(const Pipeline& pipeline) {
    std::string out;
    for (const jsx::Diagnostic& diagnostic : pipeline.parsed.diagnostics) {
        out += std::string(diagnostic.code) + ";";
    }
    if (pipeline.sink != nullptr) {
        for (const jsx::Diagnostic& diagnostic : pipeline.sink->diagnostics()) {
            out += std::string(diagnostic.code) + ";";
        }
    }
    for (const jsx::Diagnostic& diagnostic : pipeline.analyzed.diagnostics) {
        out += std::string(diagnostic.code) + ";";
    }
    return out;
}

void expect_rejected(const std::string& body, const std::string& code, const std::string& what) {
    const Pipeline pipeline(component(body), false);
    check(!pipeline.ok(), what + ": the module is not ok");
    check(all_codes(pipeline).find(code) != std::string::npos,
          what + ": reports " + code + " but reported " + all_codes(pipeline));
}

const std::string kForm = "  useAsyncEffect(async () => {\n"
                          "    setStage(1);\n"
                          "    await sleep(delay);\n"
                          "    setStage(2);\n"
                          "  }, [delay]);\n";

void test_the_form_lowers_to_an_async_effect() {
    const Pipeline pipeline(component(kForm), false);
    check(pipeline.ok(), "the form is accepted: " + first_diagnostic(pipeline));
    const auto lowered = pipeline.lower();
    check(lowered.has_value(), "the form lowers");
    if (!lowered || lowered->components.empty()) {
        return;
    }
    const ir::Component& loader = lowered->components.front();
    check(loader.effects.size() == 1 && loader.effects[0].async, "one async effect");
    check(loader.effects[0].cleanup.empty(), "with no cleanup");
    check(loader.effects[0].deps.size() == 1 && loader.effects[0].deps[0] == "state::delay",
          "its dependency is the state the delay reads");
    const ir::Handler* body = nullptr;
    for (const ir::Handler& handler : loader.handlers) {
        if (handler.id == loader.effects[0].handler) {
            body = &handler;
        }
    }
    check(body != nullptr, "the effect has an inline handler");
    if (body != nullptr) {
        check(body->actions.size() == 3 && body->actions[0].kind == ir::ActionKind::Set &&
                  body->actions[1].kind == ir::ActionKind::Await &&
                  body->actions[2].kind == ir::ActionKind::Set,
              "a set, an await and a set");
        check(body->actions.size() == 3 && body->actions[1].method == "sleep" &&
                  body->actions[1].value != nullptr,
              "the await is a sleep with its delay");
    }
    check(loader.services.size() == 1 && loader.services[0].id == "svc::async_effect_host" &&
              loader.services[0].type == "tessera::appfw::AsyncEffectHost" &&
              loader.services[0].header == "tessera/appfw/async_effect_host.hpp" &&
              loader.services[0].registry_id == "tessera.async_effects",
          "the AsyncEffectHost requirement is declared");
    const std::string text = component_ir(*lowered);
    check(text.find("\"async\": true") != std::string::npos ||
              text.find("\"async\":true") != std::string::npos,
          "the effect is written async: " + text);
    check(text.find("\"kind\": \"await\"") != std::string::npos ||
              text.find("\"kind\":\"await\"") != std::string::npos,
          "and the await action is written");
}

void test_the_import_is_rewritten() {
    const Pipeline both(component("  useEffect(() => { setStage(0); }, []);\n" + kForm), false);
    check(both.ok(), "an import of both useEffect and useAsyncEffect: " + first_diagnostic(both));
    const Pipeline only("import { useState, useAsyncEffect } from \"tessera\";\n"
                        "export function Loader() {\n"
                        "  const [stage, setStage] = useState<int>(0);\n"
                        "  useAsyncEffect(async () => { setStage(1); }, []);\n"
                        "  return <Text>{stage}</Text>;\n}\n",
                        false);
    check(only.ok(), "a module that imports only useAsyncEffect: " + first_diagnostic(only));
}

void test_dependencies_are_still_required() {
    expect_rejected("  useAsyncEffect(async () => { await sleep(delay); setStage(2); }, []);\n",
                    "TESSERA_REACT_EFFECT_DEPS", "a read of delay missing from the array");
}

void test_await_is_rejected_everywhere_else() {
    expect_rejected("  const go = () => { await sleep(1); };\n", "TESSERA_JSX_SUBSET_ASYNC",
                    "await in an inline handler");
    expect_rejected("  const go = async (x) => { setStage(1); };\n", "TESSERA_JSX_SUBSET_ASYNC",
                    "an async handler with a parameter");
    expect_rejected("  useEffect(async () => { setStage(1); }, []);\n", "TESSERA_JSX_SUBSET_ASYNC",
                    "an async arrow as a plain useEffect callback");
    expect_rejected(
        "  useAsyncEffect(async () => { setTimeout(() => { await sleep(1); }, 5); }, []);\n",
        "TESSERA_JSX_SUBSET_ASYNC", "await in an arrow nested in the async effect");
    expect_rejected("  useAsyncEffect(async x => { setStage(1); }, []);\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "an async arrow with a parameter");
}

void test_the_body_is_constrained() {
    expect_rejected("  useAsyncEffect(async () => { await load(); }, []);\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "an await of something other than sleep");
    expect_rejected("  useAsyncEffect(async () => { if (stage === 0) { await sleep(1); } }, "
                    "[stage]);\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "an await inside an if branch");
    expect_rejected(
        "  useAsyncEffect(async () => { setStage(1); return () => setStage(0); }, []);\n",
        "TESSERA_REACT_EFFECT_RETURN", "an async effect with a cleanup");
    // Issue #1533: a jump or a bare early return in an async effect is named by the async code,
    // not by the effect-return one (it is not a cleanup form).
    expect_rejected("  useAsyncEffect(async () => { return; }, []);\n", "TESSERA_JSX_SUBSET_ASYNC",
                    "a bare early return in an async effect");
    expect_rejected(
        "  useAsyncEffect(async () => { for (const x of [stage]) { break; } }, [stage]);\n",
        "TESSERA_JSX_SUBSET_ASYNC", "a break in an async effect loop");
    expect_rejected("  useAsyncEffect(() => { setStage(1); }, []);\n", "TESSERA_REACT_HOOK_ARG",
                    "useAsyncEffect with a callback that is not async");
    // The annotation pairs with a `useEffect` call by name, so it cannot bind `useAsyncEffect`: a
    // native region is refused, as the position rule.
    expect_rejected("  // Note: bind::run\n"
                    "  useAsyncEffect(async () => { await sleep(1); }, []);\n",
                    "TESSERA_REACT_BIND_POSITION", "an async effect with a native region");
}

} // namespace

int main() {
    test_the_form_lowers_to_an_async_effect();
    test_the_import_is_rewritten();
    test_dependencies_are_still_required();
    test_await_is_rejected_everywhere_else();
    test_the_body_is_constrained();
    return failures == 0 ? 0 : 1;
}
