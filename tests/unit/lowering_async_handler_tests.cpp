// SPDX-License-Identifier: MIT

// Async handlers and promise chains through the front end (ADR-124, issue #1571 slices 1 to 3): the
// parser accepts `async` arrows as handlers, the analyzer applies the chain rules, bounds and the
// error route, and lowering turns a chain into the `await`/`try` actions of a handler marked
// `async`, declares the `AsyncEffectHost` requirement and copies the manifest's `idempotent` flag.

#include "jsx_test_util.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <memory>
#include <string>
#include <utility>

namespace {

using namespace jsx_test;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;
namespace services = tessera::compiler::services;

services::ServicesManifest make_manifest() {
    services::ManifestService api;
    api.id = "demo.api";
    api.name = "Api";
    api.cpp_type = "demo::Api";
    api.header = "demo/api.hpp";
    const auto method = [](std::string name, std::vector<services::ManifestParam> params,
                           std::string returns, bool async, bool idempotent) {
        services::ManifestMethod m;
        m.name = std::move(name);
        m.params = std::move(params);
        m.returns = std::move(returns);
        m.async = async;
        m.idempotent = idempotent;
        return m;
    };
    api.methods.push_back(method("load", {{"id", "int"}}, "string", true, true));
    api.methods.push_back(method("count", {{"text", "string"}}, "int", true, true));
    api.methods.push_back(method("save", {{"id", "int"}}, "string", true, false));
    api.methods.push_back(method("ping", {}, "void", true, false));
    api.methods.push_back(method("back", {}, "void", false, false));
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(api));
    return manifest;
}

struct Compiled {
    explicit Compiled(const std::string& body, const std::string& view = "<View/>")
        : source("import { useState, useService, useAsyncEffect } from \"tessera\";\n"
                 "export function A() {\n"
                 "  const api = useService<Api>();\n"
                 "  const [s, setS] = useState<string>(\"\");\n"
                 "  const [n, setN] = useState<int>(0);\n"
                 "  const [id, setId] = useState<int>(1);\n" +
                 body + "  return " + view + ";\n}\n"),
          manifest(make_manifest()),
          parsed(jsx::parse_module(source, jsx::Limits{})),
          map(source) {
        if (parsed.root == nullptr) {
            return;
        }
        sink = std::make_unique<jsx::DiagnosticSink>(map, jsx::Limits{});
        const jsx::ExpansionMetrics metrics =
            jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, *sink);
        analyzed = rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr,
                                         &metrics.call_sites, &manifest);
    }

    [[nodiscard]] bool ok() const {
        return parsed.root != nullptr && !parsed.has_errors() && !analyzed.has_errors() &&
               (sink == nullptr || !sink->has_errors());
    }
    [[nodiscard]] std::string codes() const {
        std::string out;
        for (const jsx::Diagnostic& d : parsed.diagnostics) {
            out += std::string(d.code) + ";";
        }
        for (const jsx::Diagnostic& d : analyzed.diagnostics) {
            out += std::string(d.code) + ";";
        }
        return out;
    }
    [[nodiscard]] lowering::ModuleLoweringResult lower() const {
        const lowering::ModuleSource module_source{"ui/A.tsx", parsed.root.get(), &analyzed, &map};
        return lowering::lower_project(std::span<const lowering::ModuleSource>(&module_source, 1),
                                       "demo");
    }

    std::string source;
    services::ServicesManifest manifest;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    std::unique_ptr<jsx::DiagnosticSink> sink;
    rules::AnalyzedModule analyzed;
};

void expect_rejected(const std::string& body, const std::string& code, const std::string& what,
                     const std::string& view = "<View/>") {
    const Compiled compiled(body, view);
    check(!compiled.ok(), what + ": the component is rejected");
    check(compiled.codes().find(code) != std::string::npos,
          what + ": reports " + code + " but reported " + compiled.codes());
}

void expect_accepted(const std::string& body, const std::string& what,
                     const std::string& view = "<View/>") {
    const Compiled compiled(body, view);
    check(compiled.ok(), what + ": accepted, but reported " + compiled.codes());
}

const std::string kChainView =
    "<View onClick={() => api.load(id).then(name => api.count(name)).then(c => setN(c))"
    ".catch(e => setS(e.message)).finally(() => setN(0))}>"
    "<Text>{n}{s}</Text></View>";

const ir::Handler* async_handler(const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.async) {
            return &handler;
        }
    }
    return nullptr;
}

// Issue #1705: a ternary of two plain calls inside an async handler is accepted by the async
// gate (it is a handler statement like any other) and lowers to the handler's `If` action; an
// `await` in a ternary arm is not a handler statement and stays rejected by the async gate.
void test_a_ternary_in_an_async_handler() {
    expect_accepted("  const go = async () => { n > 0 ? setN(0) : setN(1); };\n",
                    "a ternary of setters in an async handler", "<View onClick={go}/>");
    expect_rejected("  const go = async () => { n > 0 ? await sleep(1) : setN(1); };\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "an await in a ternary arm",
                    "<View onClick={go}/>");
    const Compiled compiled("  const go = async () => { n > 0 ? setN(0) : setN(1); };\n",
                            "<View onClick={go}/>");
    const auto lowered = compiled.lower();
    check(lowered.has_value(), "the async ternary handler lowers");
    if (!lowered) {
        return;
    }
    // A ternary of plain calls holds no await step, so the handler is not marked async — the flag
    // means "this handler is a task" (hook_lookups), not "the arrow was spelled async".
    const ir::Handler* handler = lowered->components.front().handlers.empty()
                                     ? nullptr
                                     : &lowered->components.front().handlers.front();
    check(handler != nullptr && !handler->async && handler->actions.size() == 1 &&
              handler->actions[0].kind == ir::ActionKind::If,
          "the ternary is the `If` action of the handler");
}

void test_a_chain_lowers_to_a_try_over_awaits() {
    const Compiled compiled("", kChainView);
    check(compiled.ok(), "the chain is accepted: " + compiled.codes());
    const auto lowered = compiled.lower();
    check(lowered.has_value(),
          "the chain lowers" + (lowered ? std::string()
                                        : ": " + std::string(lowered.error().front().code) + " " +
                                              lowered.error().front().message));
    if (!lowered || lowered->components.empty()) {
        return;
    }
    const ir::Component& component = lowered->components.front();
    const ir::Handler* handler = async_handler(component);
    check(handler != nullptr, "the click handler is marked async");
    if (handler == nullptr) {
        return;
    }
    check(handler->actions.size() == 1 && handler->actions[0].kind == ir::ActionKind::Try,
          "a chain is one try action");
    const ir::Action& attempt = handler->actions[0];
    check(attempt.has_catch && attempt.result == "e", "the catch parameter is the caught error");
    check(attempt.then_actions.size() == 3, "two awaits and the last step's setter");
    if (attempt.then_actions.size() == 3) {
        const ir::Action& first = attempt.then_actions[0];
        const ir::Action& second = attempt.then_actions[1];
        check(first.kind == ir::ActionKind::Await && first.callee == "load" &&
                  first.result == "name" && first.result_type == "string" && first.idempotent,
              "the first await binds the first step's parameter and copies the flag");
        check(second.kind == ir::ActionKind::Await && second.callee == "count" &&
                  second.result == "c" && second.result_type == "int",
              "the returned call is the second await, bound to the next step's parameter");
        check(attempt.then_actions[2].kind == ir::ActionKind::Set, "the last step sets state");
    }
    check(attempt.catch_actions.size() == 1 && attempt.finally_actions.size() == 1,
          "the catch and finally bodies are the chain's");
    bool host = false;
    for (const ir::Service& service : component.services) {
        host = host || service.id == "svc::async_effect_host";
    }
    check(host, "the AsyncEffectHost requirement is declared");
    const std::string text = ir::to_text(ir::to_json(component));
    check(text.find("\"async\": true") != std::string::npos ||
              text.find("\"async\":true") != std::string::npos,
          "the handler is written async");
    check(text.find("idempotent") != std::string::npos, "the idempotent flag is written");
}

void test_an_async_handler_and_a_non_idempotent_flag() {
    const Compiled compiled(
        "  const run = async () => {\n"
        "    try { const r = await api.save(id); setS(r); } catch (e) { setS(e.message); }\n"
        "  };\n",
        "<View onClick={run}><Text>{s}</Text></View>");
    check(compiled.ok(), "the async handler is accepted: " + compiled.codes());
    const auto lowered = compiled.lower();
    check(lowered.has_value(), "the async handler lowers");
    if (!lowered || lowered->components.empty()) {
        return;
    }
    const ir::Handler* handler = async_handler(lowered->components.front());
    check(handler != nullptr && handler->actions.size() == 1, "one async handler, one try");
    if (handler != nullptr && handler->actions.size() == 1) {
        const ir::Action& first = handler->actions[0].then_actions.front();
        check(first.kind == ir::ActionKind::Await && !first.idempotent,
              "a method with no flag is non-idempotent");
    }
}

void test_an_async_effect_handler_is_not_marked() {
    const Compiled compiled(
        "  useAsyncEffect(async () => {\n"
        "    try { const r = await api.load(id); setS(r); } catch (e) { setS(\"x\"); }\n"
        "  }, [id]);\n");
    check(compiled.ok(), "the async effect is accepted: " + compiled.codes());
    const auto lowered = compiled.lower();
    check(lowered.has_value(), "the async effect lowers");
    if (lowered && !lowered->components.empty()) {
        check(async_handler(lowered->components.front()) == nullptr,
              "the effect, not its body handler, is the async unit");
    }
}

void test_accepted_forms() {
    expect_accepted("", "<View onClick={() => api.save(1).catch(e => setS(e.message))}/>");
    expect_accepted(
        "", "<View onClick={() => api.load(id).then(r => setS(r)).catch(() => setS(\"x\"))}/>");
    expect_accepted("  const go = async () => { setS(\"a\"); await sleep(5); setS(\"b\"); };\n",
                    "an async handler with no failing step", "<View onClick={go}/>");
    expect_accepted(
        "  const go = async () => { try { await api.ping(); } catch (e) { setS(e.message); } };\n",
        "an awaited void call inside try/catch", "<View onClick={go}/>");
    expect_accepted(
        "", "<View onClick={async () => { try { await api.ping(); } catch { setS(\"x\"); } }}/>");
}

void test_error_route_is_required() {
    expect_rejected("", "TESSERA_JSX_ASYNC_UNHANDLED", "a chain with no catch",
                    "<View onClick={() => api.load(id).then(r => setS(r))}/>");
    expect_rejected("  const go = async () => { const r = await api.load(id); setS(r); };\n",
                    "TESSERA_JSX_ASYNC_UNHANDLED", "an await outside a try/catch",
                    "<View onClick={go}/>");
    expect_rejected(
        "  const go = async () => { try { await api.ping(); } finally { setS(\"x\"); } };\n",
        "TESSERA_JSX_ASYNC_UNHANDLED", "a try with only a finally", "<View onClick={go}/>");
}

void test_chain_shape_rules() {
    expect_rejected(
        "", "TESSERA_JSX_ASYNC_CHAIN", "a second catch",
        "<View onClick={() => api.ping().catch(() => setS(\"a\")).catch(() => setS(\"b\"))}/>");
    expect_rejected("", "TESSERA_JSX_ASYNC_CHAIN", "finally not last",
                    "<View onClick={() => api.ping().catch(() => setS(\"a\")).finally(() => "
                    "setS(\"b\")).catch(() => setS(\"c\"))}/>");
    expect_rejected(
        "", "TESSERA_JSX_ASYNC_CHAIN", "a then after the catch",
        "<View onClick={() => api.ping().catch(() => setS(\"a\")).then(() => setS(\"b\"))}/>");
    expect_rejected(
        "", "TESSERA_JSX_ASYNC_CHAIN", "the two-argument then",
        "<View onClick={() => api.ping().then(() => setS(\"a\"), () => setS(\"b\"))}/>");
}

void test_step_typing() {
    expect_rejected(
        "", "TESSERA_JSX_ASYNC_TYPE", "a parameter after a step that returns nothing",
        "<View onClick={() => api.ping().then(r => setS(\"a\")).catch(() => setS(\"b\"))}/>");
    expect_rejected("", "TESSERA_JSX_ASYNC_TYPE", "a then body with no derivable type",
                    "<View onClick={() => api.load(id).then(r => r).catch(() => setS(\"b\"))}/>");
    expect_rejected("  const go = async () => { try { const r = await api.ping(); } catch (e) { "
                    "setS(\"x\"); } };\n",
                    "TESSERA_JSX_ASYNC_TYPE", "binding a void await", "<View onClick={go}/>");
}

void test_bounds() {
    std::string chain = "api.ping()";
    for (int i = 0; i < 8; ++i) {
        chain += ".then(() => setN(" + std::to_string(i) + "))";
    }
    chain += ".catch(() => setS(\"x\"))";
    expect_rejected("", "TESSERA_JSX_ASYNC_DEPTH", "nine steps",
                    "<View onClick={() => " + chain + "}/>");
    std::string ok_chain = "api.ping()";
    for (int i = 0; i < 7; ++i) {
        ok_chain += ".then(() => setN(" + std::to_string(i) + "))";
    }
    ok_chain += ".catch(() => setS(\"x\"))";
    expect_accepted("", "eight steps", "<View onClick={() => " + ok_chain + "}/>");
    std::string handlers;
    std::string view = "<View>";
    for (int i = 0; i < 9; ++i) {
        view += "<View onClick={() => api.ping().catch(() => setN(" + std::to_string(i) + "))}/>";
    }
    view += "</View>";
    expect_rejected(handlers, "TESSERA_JSX_ASYNC_DEPTH", "nine async call sites in one component",
                    view);
}

void test_misplaced_async() {
    expect_rejected("  const go = async ({ x }) => { setS(\"a\"); };\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "an async handler with a destructured parameter",
                    "<View onClick={go}/>");
    expect_rejected("", "TESSERA_JSX_SUBSET_ASYNC", "a chain on a state value",
                    "<View onClick={() => s.then(r => setS(r))}/>");
    expect_rejected("", "TESSERA_REACT_SERVICE_ASYNC", "a chain on a sync method",
                    "<View onClick={() => api.back().catch(() => setS(\"x\"))}/>");
    expect_rejected("  // Note: bind::go\n  const go = async () => { setS(\"a\"); };\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "an async handler with a native region",
                    "<View onClick={go}/>");
    expect_rejected(
        "  const go = async () => { try { await api.ping(); } catch (e) { await sleep(1); } };\n",
        "TESSERA_JSX_SUBSET_ASYNC", "an await in a catch body", "<View onClick={go}/>");
}

// Issue #1524: `const pending = api.load(id); ... await pending` binds a Task<T> local and
// awaits it later, in an async effect or handler, at top level or in a try body.
void test_task_locals_lower_to_create_and_await_task_actions() {
    const Compiled effect("  useAsyncEffect(async () => {\n"
                          "    const pending = api.load(id);\n"
                          "    await sleep(1);\n"
                          "    const name = await pending;\n"
                          "    setS(name);\n"
                          "  }, [id]);\n",
                          "<View><Text>{s}</Text></View>");
    check(effect.ok(), "a task local in an async effect is accepted: " + effect.codes());
    const auto lowered = effect.lower();
    check(lowered.has_value(), "the task-local effect lowers" +
                                   (lowered ? std::string()
                                            : ": " + std::string(lowered.error().front().code) +
                                                  " " + lowered.error().front().message));
    if (lowered && !lowered->components.empty()) {
        const ir::Component& component = lowered->components.front();
        const ir::Handler* body = nullptr;
        for (const ir::Handler& handler : component.handlers) {
            if (handler.id == component.effects[0].handler) {
                body = &handler;
            }
        }
        check(body != nullptr && body->actions.size() == 4, "four actions of the task-local body");
        if (body != nullptr && body->actions.size() == 4) {
            const ir::Action& create = body->actions[0];
            const ir::Action& awaited = body->actions[2];
            check(create.kind == ir::ActionKind::CreateTask && create.target == "svc::api" &&
                      create.callee == "load" && create.result == "pending" &&
                      create.result_type == "string" && create.args.size() == 1,
                  "the binding is a CreateTask with the method, argument and Task<string> type");
            check(awaited.kind == ir::ActionKind::Await && awaited.method == "task" &&
                      awaited.target == "pending" && awaited.result == "name" &&
                      awaited.result_type == "string" && awaited.idempotent,
                  "the await of the local is an await task action copying type and idempotence");
        }
        const std::string text = ir::to_text(ir::to_json(component));
        check(text.find("createTask") != std::string::npos &&
                  text.find("\"await\": \"task\"") != std::string::npos,
              "the task actions are written to JSON");
    }

    const Compiled handler("  const go = async () => {\n"
                           "    try {\n"
                           "      const task = api.save(id);\n"
                           "      const name = await task;\n"
                           "      setS(name);\n"
                           "    } catch (e) { setS(e.message); }\n"
                           "  };\n",
                           "<View onClick={go}><Text>{s}</Text></View>");
    check(handler.ok(),
          "a task local in an async handler try body is accepted: " + handler.codes());
    const auto handler_lowered = handler.lower();
    check(handler_lowered.has_value(), "the task-local handler lowers");
    if (handler_lowered && !handler_lowered->components.empty()) {
        const ir::Handler* body = async_handler(handler_lowered->components.front());
        check(body != nullptr && body->actions.size() == 1 &&
                  body->actions[0].kind == ir::ActionKind::Try,
              "the handler is one try");
        if (body != nullptr && body->actions.size() == 1) {
            const auto& then = body->actions[0].then_actions;
            check(then.size() == 3 && then[0].kind == ir::ActionKind::CreateTask &&
                      then[0].result == "task" && then[0].result_type == "string" &&
                      then[1].kind == ir::ActionKind::Await && then[1].method == "task" &&
                      then[1].target == "task" && then[1].result == "name" &&
                      then[2].kind == ir::ActionKind::Set,
                  "the try body creates, awaits and sets");
        }
    }

    const Compiled outer("  useAsyncEffect(async () => {\n"
                         "    const task = api.load(id);\n"
                         "    try { const name = await task; setS(name); }\n"
                         "    catch (e) { setS(e.message); }\n"
                         "  }, [id]);\n",
                         "<View><Text>{s}</Text></View>");
    check(outer.ok(), "a task created at top level may be awaited in a try body: " + outer.codes());
    const auto outer_lowered = outer.lower();
    check(outer_lowered.has_value(), "the outer task effect lowers");
    if (outer_lowered && !outer_lowered->components.empty()) {
        const ir::Component& component = outer_lowered->components.front();
        const ir::Handler* body = nullptr;
        for (const ir::Handler& candidate : component.handlers) {
            if (candidate.id == component.effects[0].handler) {
                body = &candidate;
            }
        }
        check(body != nullptr && body->actions.size() == 2 &&
                  body->actions[0].kind == ir::ActionKind::CreateTask &&
                  body->actions[1].kind == ir::ActionKind::Try &&
                  body->actions[1].then_actions.size() == 2 &&
                  body->actions[1].then_actions[0].method == "task" &&
                  body->actions[1].then_actions[0].target == "task",
              "the task is created before the try and awaited inside it");
    }
}

void test_task_locals_are_constrained() {
    expect_rejected("  useAsyncEffect(async () => { const task = api.load(id); setS(\"a\"); }, "
                    "[id]);\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "a task local that is never awaited");
    expect_rejected("  useAsyncEffect(async () => { const task = api.load(id); const a = await "
                    "task; const b = await task; setS(a); setS(b); }, [id]);\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "a task local awaited twice");
    expect_rejected("  useAsyncEffect(async () => { await missing; }, []);\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "an await of an undeclared task local");
    expect_rejected("  useAsyncEffect(async () => { const task = api.load(id); await task; "
                    "setS(task); }, [id]);\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "a task local read as a value");
    expect_rejected("  useAsyncEffect(async () => { const task = api.ping(); const r = await task; "
                    "setS(\"a\"); }, []);\n",
                    "TESSERA_JSX_ASYNC_TYPE", "binding a void task");
    expect_rejected("  const go = async () => { const task = api.load(id); const r = await task; "
                    "setS(r); };\n",
                    "TESSERA_JSX_ASYNC_UNHANDLED", "an async handler task with no error route",
                    "<View onClick={go}><Text>{s}</Text></View>");
    expect_rejected("  useAsyncEffect(async () => { if (n === 0) { const task = api.load(id); "
                    "await task; } }, [id, n]);\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "a task local inside an if");
    expect_rejected("  useEffect(() => { const task = api.load(id); setS(\"a\"); }, [id]);\n",
                    "TESSERA_REACT_SERVICE_ASYNC", "a task local in a sync effect");
}

} // namespace

int main() {
    test_a_ternary_in_an_async_handler();
    test_a_chain_lowers_to_a_try_over_awaits();
    test_an_async_handler_and_a_non_idempotent_flag();
    test_an_async_effect_handler_is_not_marked();
    test_accepted_forms();
    test_error_route_is_required();
    test_chain_shape_rules();
    test_step_typing();
    test_bounds();
    test_misplaced_async();
    test_task_locals_lower_to_create_and_await_task_actions();
    test_task_locals_are_constrained();
    return failures == 0 ? 0 : 1;
}
