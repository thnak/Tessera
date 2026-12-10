// SPDX-License-Identifier: MIT

// `Promise.all` / `race` / `allSettled` through the front end (ADR-124 slice 6, issue #1571): the
// parser accepts `const [a, b] = await Promise.all([...])` and `.then(([a, b]) => ...)`, the
// analyzer applies the join shape rules (`TESSERA_JSX_ASYNC_JOIN`), the tuple typing and the error
// route, and lowering turns a join into one `join` action over awaited calls with the destructured
// names bound.

#include "jsx_test_util.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"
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

const ir::Handler* async_handler(const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.async) {
            return &handler;
        }
    }
    return nullptr;
}

const ir::Action* find_join(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::Join) {
            return &action;
        }
        if (action.kind == ir::ActionKind::Try) {
            if (const ir::Action* nested = find_join(action.then_actions)) {
                return nested;
            }
        }
    }
    return nullptr;
}

// Lowers `compiled` into `module`, validates it and returns the first async handler's join (or
// null).
const ir::Action* lowered_join(const Compiled& compiled, ir::IrModule& module,
                               const std::string& what) {
    check(compiled.ok(), what + ": accepted, but reported " + compiled.codes());
    auto lowered = compiled.lower();
    check(lowered.has_value(), what + ": lowers");
    if (!lowered) {
        return nullptr;
    }
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    const auto diagnostics = ir::validate(module);
    // The fixture has no `componentId`, which the project pipeline assigns; nothing else may be
    // reported.
    std::string reported;
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.code != "TESSERA_IR_MISSING_ID") {
            reported += diagnostic.code + " " + diagnostic.message + "; ";
        }
    }
    check(reported.empty(), what + ": the IR validates: " + reported);
    const ir::Handler* handler =
        module.components.empty() ? nullptr : async_handler(module.components.front());
    check(handler != nullptr, what + ": the handler is async");
    return handler != nullptr ? find_join(handler->actions) : nullptr;
}

const std::string kAllHandler =
    "  const go = async () => {\n"
    "    try {\n"
    "      const [a, b] = await Promise.all([api.load(id), api.count(\"x\")]);\n"
    "      setS(a);\n"
    "      setN(b);\n"
    "    } catch (e) { setS(e.message); }\n"
    "  };\n";

void test_all_in_an_async_handler_lowers_to_a_join() {
    ir::IrModule keep;
    const Compiled compiled(kAllHandler, "<View onClick={go}/>");
    const ir::Action* join = lowered_join(compiled, keep, "all in a handler");
    check(join != nullptr, "a join action is produced");
    if (join == nullptr) {
        return;
    }
    check(join->method == "all" && join->then_actions.size() == 2, "an all of two children");
    if (join->then_actions.size() == 2) {
        const ir::Action& first = join->then_actions[0];
        const ir::Action& second = join->then_actions[1];
        check(first.kind == ir::ActionKind::Await && first.callee == "load" &&
                  first.result == "a" && first.result_type == "string" && first.idempotent,
              "the first child is the awaited load bound to a");
        check(second.callee == "count" && second.result == "b" && second.result_type == "int",
              "the second child is the awaited count bound to b");
    }
    check(join->idempotent, "every child is idempotent, so the join is");
    const std::string text = ir::to_text(ir::to_json(keep.components.front()));
    check(text.find("\"join\": \"all\"") != std::string::npos, "the join is written");
}

void test_all_in_a_then_binds_the_parameters() {
    ir::IrModule keep;
    const Compiled compiled(
        "", "<View onClick={() => Promise.all([api.load(id), api.count(\"x\")])"
            ".then(([a, b]) => { setS(a); setN(b); }).catch(e => setS(e.message))}/>");
    const ir::Action* join = lowered_join(compiled, keep, "all in a then");
    check(join != nullptr && join->then_actions.size() == 2 &&
              join->then_actions[0].result == "a" && join->then_actions[1].result == "b",
          "the then's array parameter names the children");
}

void test_race_and_all_settled() {
    ir::IrModule race_keep;
    const Compiled race(
        "  const go = async () => {\n"
        "    try { const r = await Promise.race([api.load(1), api.load(2)]); setS(r); }\n"
        "    catch (e) { setS(\"x\"); }\n"
        "  };\n",
        "<View onClick={go}/>");
    const ir::Action* race_join = lowered_join(race, race_keep, "race");
    check(race_join != nullptr && race_join->method == "race" && race_join->result == "r" &&
              race_join->result_type == "string" && race_join->then_actions[0].result.empty(),
          "a race binds the winner on the join, not on a child");
    ir::IrModule settled_keep;
    const Compiled settled(
        "  const go = async () => {\n"
        "    const [a, b] = await Promise.allSettled([api.load(1), api.count(\"x\")]);\n"
        "    setS(a.ok ? a.value : a.error);\n"
        "    setN(b.ok ? b.value : 0);\n"
        "  };\n",
        "<View onClick={go}/>");
    const ir::Action* settled_join = lowered_join(settled, settled_keep, "allSettled");
    check(settled_join != nullptr && settled_join->method == "allSettled" &&
              settled_join->then_actions[0].result == "a" &&
              settled_join->then_actions[1].result_type == "int",
          "allSettled binds each child; the child's result type stays the value type");
}

void test_accepted_forms() {
    expect_accepted(
        "  const go = async () => { try { await Promise.all([api.ping(), api.ping()]); } "
        "catch (e) { setS(e.message); } };\n",
        "an all over void calls, unbound", "<View onClick={go}/>");
    expect_accepted(
        "  const go = async () => { await Promise.allSettled([api.load(1), api.load(2)]); "
        "setS(\"x\"); };\n",
        "an allSettled needs no error route", "<View onClick={go}/>");
    expect_accepted(
        "", "<View onClick={() => Promise.race([api.load(1), api.load(2)]).then(r => setS(r))"
            ".catch(() => setS(\"x\"))}/>");
    expect_accepted("", "<View onClick={() => Promise.allSettled([api.load(1), api.count(\"x\")])"
                        ".then(([a, b]) => setS(a.error))}/>");
}

void test_join_shape_rules() {
    const std::string go_open = "  const go = async () => { try { ";
    const std::string go_close = " } catch (e) { setS(e.message); } };\n";
    const auto in_handler = [&](const std::string& statement) {
        return go_open + statement + go_close;
    };
    const std::string view = "<View onClick={go}/>";
    expect_rejected(in_handler("await Promise.all(items);"), "TESSERA_JSX_ASYNC_JOIN",
                    "a non-literal list", view);
    expect_rejected(in_handler("await Promise.all([api.load(1)]);"), "TESSERA_JSX_ASYNC_JOIN",
                    "a join of one call", view);
    expect_rejected(
        in_handler("await Promise.all([api.ping(), api.ping(), api.ping(), api.ping(), api.ping(), "
                   "api.ping(), api.ping(), api.ping(), api.ping()]);"),
        "TESSERA_JSX_ASYNC_JOIN", "nine children", view);
    expect_rejected(in_handler("await Promise.all([api.load(1), s]);"), "TESSERA_JSX_ASYNC_JOIN",
                    "a member that is not a call", view);
    expect_rejected(in_handler("await Promise.all([api.load(1), api.back()]);"),
                    "TESSERA_JSX_ASYNC_JOIN", "a sync method member", view);
    expect_rejected(in_handler("const r = await Promise.race([api.load(1), api.count(\"x\")]);"),
                    "TESSERA_JSX_ASYNC_JOIN", "a race over two result types", view);
    expect_rejected(in_handler("const [a, b] = await Promise.all([api.ping(), api.ping()]);"),
                    "TESSERA_JSX_ASYNC_JOIN", "binding void children", view);
    expect_rejected(in_handler("const r = await Promise.race([api.ping(), api.ping()]);"),
                    "TESSERA_JSX_ASYNC_JOIN", "a race over void calls", view);
}

void test_tuple_typing_and_error_route() {
    const std::string view = "<View onClick={go}/>";
    expect_rejected("  const go = async () => { try { const [a] = await Promise.all([api.load(1), "
                    "api.load(2)]); } catch (e) { setS(\"x\"); } };\n",
                    "TESSERA_JSX_ASYNC_TYPE", "too few names", view);
    expect_rejected("  const go = async () => { try { const r = await Promise.all([api.load(1), "
                    "api.load(2)]); } catch (e) { setS(\"x\"); } };\n",
                    "TESSERA_JSX_ASYNC_TYPE", "a tuple bound to one name", view);
    expect_rejected(
        "  const go = async () => { try { const [a, b] = await Promise.race([api.load(1), "
        "api.load(2)]); } catch (e) { setS(\"x\"); } };\n",
        "TESSERA_JSX_ASYNC_TYPE", "a race destructured", view);
    expect_rejected(
        "", "TESSERA_JSX_ASYNC_TYPE", "a then that does not destructure the tuple",
        "<View onClick={() => Promise.all([api.load(1), api.load(2)]).then(r => setS(\"x\"))"
        ".catch(() => setS(\"y\"))}/>");
    expect_rejected("", "TESSERA_JSX_ASYNC_TYPE", "an array parameter after a single call",
                    "<View onClick={() => api.load(1).then(([a, b]) => setS(\"x\")).catch(() => "
                    "setS(\"y\"))}/>");
    expect_rejected(
        "  const go = async () => { await Promise.all([api.load(1), api.load(2)]); };\n",
        "TESSERA_JSX_ASYNC_UNHANDLED", "an all outside a try with a catch", view);
    expect_rejected("", "TESSERA_JSX_ASYNC_UNHANDLED", "an all chain with no catch",
                    "<View onClick={() => Promise.all([api.load(1), api.load(2)])"
                    ".then(([a, b]) => setS(a))}/>");
}

void test_array_destructuring_is_only_for_a_join() {
    expect_rejected("  const go = async () => { const [a, b] = [1, 2]; setN(a); };\n",
                    "TESSERA_JSX_SUBSET_ASYNC", "an array pattern over a literal",
                    "<View onClick={go}/>");
    expect_rejected("", "TESSERA_JSX_SUBSET_STATEMENT", "an array pattern in a plain handler",
                    "<View onClick={() => { const [a, b] = [1, 2]; setN(a); }}/>");
}

} // namespace

int main() {
    test_all_in_an_async_handler_lowers_to_a_join();
    test_all_in_a_then_binds_the_parameters();
    test_race_and_all_settled();
    test_accepted_forms();
    test_join_shape_rules();
    test_tuple_typing_and_error_route();
    test_array_destructuring_is_only_for_a_join();
    return failures == 0 ? 0 : 1;
}
