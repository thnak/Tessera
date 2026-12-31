// SPDX-License-Identifier: MIT

// Test cases of the ADR-124 analyzer half, included by jsx_rules_tests.cpp so the rules test
// keeps the `limits.hpp` include reach budget (a separate executable would add a translation unit).

// ADR-124 slice 1: the analyzer half of promise-style handlers (issue #1571). One accepted form and
// the rejected forms of every row of ADR-124 decision 2, through parse and the Tier-1 rules only
// (no lowering): the chain shape, the error route, step typing, the bounds, the join shape and the
// optional-chaining nullability warning. `lowering_async_handler` and `lowering_async_join` cover
// what the accepted forms lower to.

#pragma once

#include "jsx_test_util.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <memory>
#include <string>
#include <utility>

namespace async_chain_cases {
namespace {

using namespace jsx_test;
namespace jsx = tessera::compiler::jsx;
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
    api.methods.push_back(method("find", {{"id", "int"}}, "optional<Item>", true, true));
    api.methods.push_back(method("tick", {}, "int", true, true));
    api.methods.push_back(method("back", {}, "void", false, false));
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(api));
    return manifest;
}

struct Analyzed {
    explicit Analyzed(const std::string& body, const std::string& view = "<View/>")
        : source("import { useState, useService, useMemo, useEffect, useAsyncEffect } from "
                 "\"tessera\";\n"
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

    [[nodiscard]] bool parsed_ok() const {
        return parsed.root != nullptr && !parsed.has_errors();
    }
    [[nodiscard]] bool ok() const {
        return parsed_ok() && !analyzed.has_errors() && (sink == nullptr || !sink->has_errors());
    }
    [[nodiscard]] std::string codes() const {
        std::string out;
        for (const jsx::Diagnostic& d : parsed.diagnostics) {
            out += (d.severity == jsx::Severity::Warning ? "warning[" : "error[") +
                   std::string(d.code) + "];";
        }
        for (const jsx::Diagnostic& d : analyzed.diagnostics) {
            out += (d.severity == jsx::Severity::Warning ? "warning[" : "error[") +
                   std::string(d.code) + "];";
        }
        if (sink != nullptr) {
            for (const jsx::Diagnostic& d : sink->diagnostics()) {
                out += (d.severity == jsx::Severity::Warning ? "warning[" : "error[") +
                       std::string(d.code) + "];";
            }
        }
        return out;
    }
    [[nodiscard]] bool has(std::string_view code, jsx::Severity severity) const {
        const auto match = [&](const std::vector<jsx::Diagnostic>& list) {
            for (const jsx::Diagnostic& d : list) {
                if (d.code == code && d.severity == severity) {
                    return true;
                }
            }
            return false;
        };
        if (match(parsed.diagnostics) || match(analyzed.diagnostics)) {
            return true;
        }
        return sink != nullptr && match(sink->diagnostics());
    }

    std::string source;
    services::ServicesManifest manifest;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    std::unique_ptr<jsx::DiagnosticSink> sink;
    rules::AnalyzedModule analyzed;
};

void accept(const std::string& body, const std::string& what, const std::string& view = "<View/>") {
    const Analyzed analyzed(body, view);
    check(analyzed.ok(), what + ": accepted, but reported " + analyzed.codes());
}

void reject(const std::string& body, const std::string& code, const std::string& what,
            const std::string& view = "<View/>") {
    const Analyzed analyzed(body, view);
    check(!analyzed.ok(), what + ": the component is rejected");
    check(analyzed.has(code, jsx::Severity::Error),
          what + ": reports " + code + " but reported " + analyzed.codes());
}

void warn(const std::string& body, const std::string& code, const std::string& what,
          const std::string& view = "<View/>") {
    const Analyzed analyzed(body, view);
    check(analyzed.ok(), what + ": a warning must not reject the component: " + analyzed.codes());
    check(analyzed.has(code, jsx::Severity::Warning),
          what + ": warns " + code + " but reported " + analyzed.codes());
}

// Decision 2, row `svc.m(a).then(...)`, and the rows for `.catch`, `.finally` and `try/catch`.
void test_accepted_chain_and_handler_forms() {
    accept("", "a service chain with a catch and a finally",
           "<View onClick={() => api.load(id).then(r => api.count(r)).then(c => setN(c))"
           ".catch(e => setS(e.message)).finally(() => setN(0))}/>");
    accept("", "a chain that ends in a setter step",
           "<View onClick={() => api.find(id).then(item => setS(item?.name ?? \"\"))"
           ".catch(() => setS(\"none\"))}/>");
    accept("  const go = async () => {\n"
           "    try { const r = await api.load(id); setS(r); }\n"
           "    catch (e) { setS(e.message); }\n"
           "    finally { setN(0); }\n"
           "  };\n",
           "an async handler with try/catch/finally and one await", "<View onClick={go}/>");
    accept("  const go = async () => { setS(\"a\"); await sleep(5); setS(\"b\"); };\n",
           "an async handler with an await sleep step", "<View onClick={go}/>");
    accept("", "an inline async handler",
           "<View onClick={async () => { try { await api.ping(); } catch (e) { setS(\"x\"); } }"
           "}/>");
}

// ADR-124 slice 5: a service chain is a step of a `useAsyncEffect` body, with the handler's rules.
void test_effect_chains() {
    accept("  useAsyncEffect(async () => {\n"
           "    setS(\"a\");\n"
           "    api.load(id).then(r => api.count(r)).then(c => setN(c)).catch(() => setN(0));\n"
           "  }, [id]);\n",
           "a chain in an async effect");
    reject("  useAsyncEffect(async () => { api.load(id).then(r => setS(r)); }, [id]);\n",
           "TESSERA_JSX_ASYNC_UNHANDLED", "a chain in an effect with no error route");
    reject("  useAsyncEffect(async () => { api.ping().catch(setS); }, []);\n",
           "TESSERA_JSX_ASYNC_CHAIN", "a malformed chain in an effect");
}

// ADR-075: the accepted `fetch` form and what it refuses (the base URL is checked only when the
// manifest carries the project's bases, `test_fetch_bases`).
void test_fetch_forms() {
    accept("", "an async handler with an event parameter",
           "<View onClick={async (e) => { try { await api.ping(); setN(1); } "
           "catch (x) { setS(x.message); } }}/>");
    reject("", "TESSERA_JSX_SUBSET_ASYNC", "preventDefault in an async handler",
           "<View onClick={async (e) => { e.preventDefault(); try { await api.ping(); } "
           "catch (x) { setS(x.message); } }}/>");
    reject("", "TESSERA_JSX_SUBSET_ASYNC", "stopPropagation before a chain",
           "<View onClick={e => { e.stopPropagation(); api.ping().catch(() => setS(\"x\")); }}/>");
    accept("", "a typed fetch chain",
           "<View onClick={() => fetch(\"https://a.example/items\").then(r => r.json<string[]>())"
           ".then(x => setS(x[0])).catch(e => setS(e.message))}/>");
    accept("  useAsyncEffect(async () => {\n"
           "    fetch(\"https://a.example/x\", { method: \"POST\", body: s, headers: "
           "{ \"Accept\": \"text/plain\" } })\n"
           "      .then(r => r.text()).then(t => setS(t)).catch(() => setS(\"x\"));\n"
           "  }, [s]);\n",
           "a fetch chain with an init in an effect");
    const auto one = [](const std::string& fetch, const std::string& read) {
        return "<View onClick={() => " + fetch + ".then(" + read + ").catch(() => setS(\"x\"))}/>";
    };
    const std::string url = "fetch(\"https://a.example\")";
    reject("", "TESSERA_JSX_FETCH_FORM", "json() without its type", one(url, "r => r.json()"));
    reject("", "TESSERA_JSX_FETCH_FORM", "a first step that is not a body read",
           one(url, "r => setS(\"a\")"));
    reject("", "TESSERA_JSX_FETCH_FORM", "a URL from state", one("fetch(s)", "r => r.text()"));
    reject("", "TESSERA_JSX_FETCH_FORM", "a template substituting state",
           one("fetch(`https://a.example/${s}`)", "r => r.text()"));
    reject("", "TESSERA_JSX_FETCH_FORM", "an unsupported option",
           one("fetch(\"https://a.example\", { mode: \"cors\" })", "r => r.text()"));
    reject("", "TESSERA_JSX_FETCH_FORM", "a body on a GET",
           one("fetch(\"https://a.example\", { body: s })", "r => r.text()"));
    reject("", "TESSERA_JSX_ASYNC_UNHANDLED", "a fetch chain with no error route",
           "<View onClick={() => fetch(\"https://a.example\").then(r => r.text())}/>");
    // `await fetch`: the call with its body read, in an async handler or effect.
    const auto handler = [](const std::string& step) {
        return "<View onClick={async () => { try { " + step +
               " } catch (e) { setS(e.message); } }}/>";
    };
    accept("", "an awaited fetch bound to a local",
           handler("const t = await " + url + ".then(r => r.text()); setS(t);"));
    accept("", "an awaited fetch as a statement",
           handler("await " + url + ".then(r => r.text());"));
    accept("  useAsyncEffect(async () => {\n"
           "    const t = await fetch(\"https://a.example\").then(r => r.text());\n"
           "    setS(t);\n"
           "  }, []);\n",
           "an awaited fetch in an effect");
    reject("", "TESSERA_JSX_FETCH_FORM", "an await of a fetch with no body read",
           handler("await " + url + ";"));
    reject("", "TESSERA_JSX_FETCH_FORM", "an await of a fetch with a second step",
           handler("await " + url + ".then(r => r.text()).then(t => setS(t));"));
    reject("", "TESSERA_JSX_FETCH_FORM", "an awaited fetch with a URL from state",
           handler("await fetch(s).then(r => r.text());"));
    const std::string member = url + ".then(r => r.text())";
    accept("", "a join of two fetch calls",
           handler("const [a, b] = await Promise.all([" + member + ", " + member + "]); setS(a);"));
    accept("", "a join of a fetch and a service call, chained",
           "<View onClick={() => Promise.all([" + member +
               ", api.load(id)]).then(([a, b]) => setS(a)).catch(() => setS(\"x\"))}/>");
    accept("", "a race of fetch calls",
           handler("const t = await Promise.race([" + member + ", " + member + "]); setS(t);"));
    reject("", "TESSERA_JSX_ASYNC_JOIN", "a join member that is a bare fetch",
           handler("await Promise.all([" + url + ", " + member + "]);"));
    reject("", "TESSERA_JSX_FETCH_FORM", "a join member with a URL from state",
           handler("await Promise.all([fetch(s).then(r => r.text()), " + member + "]);"));
    reject("  useAsyncEffect(async () => {\n"
           "    try { await Promise.all([fetch(s).then(r => r.text()), " +
               member +
               "]); } catch (e) { setS(\"x\"); }\n"
               "  }, [s]);\n",
           "TESSERA_JSX_FETCH_FORM", "a join of an effect is checked too");
    reject("", "TESSERA_JSX_ASYNC_UNHANDLED", "an awaited fetch with no error route",
           "<View onClick={async () => { await " + url + ".then(r => r.text()); }}/>");
}

// A declared base admits itself and what continues it at a path or query boundary.
void test_fetch_bases() {
    const auto codes = [](const std::string& url) {
        Analyzed analyzed("", "<View onClick={() => fetch(" + url +
                                  ").then(r => r.text()).catch(() => setS(\"x\"))}/>");
        analyzed.manifest.fetch_bases = {"https://a.example/api"};
        const rules::AnalyzedModule module =
            rules::analyze_module(*analyzed.parsed.root, analyzed.map, jsx::Limits{}, nullptr,
                                  nullptr, &analyzed.manifest);
        return module.has_errors();
    };
    check(!codes("\"https://a.example/api\""), "the base itself");
    check(!codes("\"https://a.example/api/items?x=1\""), "a path under the base");
    check(codes("\"https://a.example/apix\""), "a longer path segment is not under the base");
    check(codes("\"https://a.example.evil/api\""), "another host");
    check(codes("`https://a.example/api${n}`"), "a substitution cannot extend the base");
}

// Decision 2, row `Promise.all/race/allSettled` and decision 3.2: the tuple, the race type and the
// no-error-route rule of `allSettled`.
void test_accepted_join_forms() {
    accept("  const go = async () => {\n"
           "    try { const [a, b] = await Promise.all([api.load(id), api.count(\"x\")]);\n"
           "      setS(a); setN(b); } catch (e) { setS(e.message); }\n"
           "  };\n",
           "an awaited Promise.all bound to its tuple", "<View onClick={go}/>");
    accept("  const go = async () => {\n"
           "    try { const first = await Promise.race([api.tick(), api.count(\"x\")]);\n"
           "      setN(first); } catch (e) { setS(e.message); }\n"
           "  };\n",
           "an awaited Promise.race of one result type", "<View onClick={go}/>");
    accept("  const go = async () => {\n"
           "    const [a, b] = await Promise.allSettled([api.load(id), api.count(\"x\")]);\n"
           "    setS(a.value); setN(b.value);\n"
           "  };\n",
           "an allSettled needs no error route", "<View onClick={go}/>");
    accept("", "a join as the base of a chain",
           "<View onClick={() => Promise.all([api.load(id), api.load(id)])"
           ".then(([a, b]) => setS(a + b)).catch(() => setS(\"x\"))}/>");
}

// Decision 2, optional-chaining row and decision 3.1: `?.` on a possible-null result is accepted;
// `?.` on a non-nullable step result is a warning, not an error.
void test_optional_chaining_nullability() {
    accept("", "optional chaining on an optional result",
           "<View onClick={() => api.find(id).then(item => setS(item?.name ?? \"\"))"
           ".catch(() => setS(\"none\"))}/>");
    warn("", "TESSERA_JSX_ASYNC_TYPE", "`?.` on a non-nullable result",
         "<View onClick={() => api.load(id).then(name => setN(name?.length))"
         ".catch(() => setS(\"x\"))}/>");
    warn("  const go = async () => {\n"
         "    try { const name = await api.load(id); setN(name?.length); }\n"
         "    catch (e) { setS(\"x\"); }\n"
         "  };\n",
         "TESSERA_JSX_ASYNC_TYPE", "`?.` on a non-nullable awaited result", "<View onClick={go}/>");
    accept("  const go = async () => {\n"
           "    try { const item = await api.find(id); setS(item?.name ?? \"\"); }\n"
           "    catch (e) { setS(\"x\"); }\n"
           "  };\n",
           "`?.` on an optional awaited result is not a warning", "<View onClick={go}/>");
}

// Decision 2, row `.catch` / `.finally`, and decision 5.2: malformed chains.
void test_chain_shape_rejections() {
    reject("", "TESSERA_JSX_ASYNC_CHAIN", "a second catch",
           "<View onClick={() => api.ping().catch(() => setS(\"a\")).catch(() => setS(\"b\"))}/>");
    reject("", "TESSERA_JSX_ASYNC_CHAIN", "a finally that is not last",
           "<View onClick={() => api.ping().catch(() => setS(\"a\")).finally(() => setS(\"b\"))"
           ".catch(() => setS(\"c\"))}/>");
    reject("", "TESSERA_JSX_ASYNC_CHAIN", "a then after the catch",
           "<View onClick={() => api.ping().catch(() => setS(\"a\")).then(() => setS(\"b\"))}/>");
    reject("", "TESSERA_JSX_ASYNC_CHAIN", "the two-argument then",
           "<View onClick={() => api.ping().then(() => setS(\"a\"), () => setS(\"b\"))}/>");
    reject("", "TESSERA_JSX_ASYNC_CHAIN", "a callback that is not an arrow",
           "<View onClick={() => api.ping().catch(setS)}/>");
    reject("", "TESSERA_JSX_ASYNC_UNHANDLED", "a chain with no error route",
           "<View onClick={() => api.load(id).then(r => setS(r))}/>");
}

// Decision 2, rows for `try` in a handler and `await` in catch/finally.
void test_try_and_await_rejections() {
    reject("  const go = async () => { try { setS(\"a\"); } catch (e) { setS(\"b\"); } };\n",
           "TESSERA_JSX_SUBSET_STATEMENT", "a try with no await or chain inside",
           "<View onClick={go}/>");
    reject("  const go = async () => { try { await api.ping(); } catch (e) { await sleep(1); } "
           "};\n",
           "TESSERA_JSX_SUBSET_ASYNC", "an await in a catch body", "<View onClick={go}/>");
    reject("  const go = async () => { try { await api.ping(); } finally { await sleep(1); } "
           "};\n",
           "TESSERA_JSX_SUBSET_ASYNC", "an await in a finally body", "<View onClick={go}/>");
    reject("", "TESSERA_JSX_SUBSET_ASYNC", "a chain inside a finally callback",
           "<View onClick={() => api.ping().catch(() => setS(\"a\"))"
           ".finally(() => api.load(id).then(() => setS(\"b\")))}/>");
    reject("  const go = async () => { for (const x of [id]) { await sleep(1); setN(x); } };\n",
           "TESSERA_JSX_SUBSET_ASYNC", "an await in a loop body", "<View onClick={go}/>");
}

// Decision 2, rows for `async` placement, `new Promise`/`Promise.resolve`, `setTimeout`, and
// top-level `await`/`for await`/`async function*`.
void test_rejected_constructs() {
    reject("  const go = async ({ x }) => { setS(\"a\"); };\n", "TESSERA_JSX_SUBSET_ASYNC",
           "an async handler with a destructured parameter", "<View onClick={go}/>");
    reject("  const go = useMemo(async () => { setS(\"a\"); }, []);\n", "TESSERA_JSX_SUBSET_ASYNC",
           "an async useMemo body", "<View onClick={go}/>");
    reject("  const go = async () => { new Promise(() => {}); };\n", "TESSERA_JSX_SUBSET_ASYNC",
           "`new Promise` in a handler", "<View onClick={go}/>");
    reject("  const go = async () => { Promise.resolve(1); };\n", "TESSERA_JSX_SUBSET_ASYNC",
           "`Promise.resolve` in a handler", "<View onClick={go}/>");
    reject("  const go = async () => { Promise.reject(\"x\"); };\n", "TESSERA_JSX_SUBSET_ASYNC",
           "`Promise.reject` in a handler", "<View onClick={go}/>");
    reject("", "TESSERA_JSX_SUBSET_ASYNC", "`Promise.resolve` in a sync handler",
           "<View onClick={() => { Promise.resolve(1); }}/>");
    reject("  const go = () => { setTimeout(() => setS(\"a\"), 10); };\n",
           "TESSERA_JSX_SUBSET_ASYNC", "`setTimeout` in a sync handler", "<View onClick={go}/>");
    reject("", "TESSERA_JSX_SUBSET_ASYNC", "`setTimeout` in a chain continuation",
           "<View onClick={() => api.ping().catch(() => setTimeout(() => setS(\"a\"), 10))}/>");
    reject("  await api.load(id);\n", "TESSERA_JSX_SUBSET_ASYNC", "top-level await");
    reject("  const go = async () => { for await (const x of [id]) { setN(x); } };\n",
           "TESSERA_JSX_SUBSET_ASYNC", "`for await`", "<View onClick={go}/>");
    reject("  useEffect(() => { void run(); async function* run() { setS(\"a\"); } }, []);\n",
           "TESSERA_JSX_SUBSET_ASYNC", "an async generator", "<View/>");
    reject("", "TESSERA_JSX_SUBSET_ASYNC", "a chain on a non-service value",
           "<View onClick={() => s.then(r => setS(r))}/>");
}

// Decision 2, row `Promise.all/race/allSettled`, and decision 6: the join shape.
void test_join_rejections() {
    reject("  const go = async () => { try { await Promise.all(calls); } catch (e) { setS(\"x\"); "
           "} };\n",
           "TESSERA_JSX_ASYNC_JOIN", "a non-literal join list", "<View onClick={go}/>");
    reject("  const go = async () => { try { await Promise.all([api.load(id)]); } catch (e) { "
           "setS(\"x\"); } };\n",
           "TESSERA_JSX_ASYNC_JOIN", "a join of one call", "<View onClick={go}/>");
    reject("  const go = async () => { try { await Promise.all([api.load(id), setS(\"a\")]); } "
           "catch (e) { setS(\"x\"); } };\n",
           "TESSERA_JSX_ASYNC_JOIN", "a join child that is not a service call",
           "<View onClick={go}/>");
    reject("  const go = async () => { try { const x = await Promise.race([api.load(id), "
           "api.tick()]); setS(x); } catch (e) { setS(\"x\"); } };\n",
           "TESSERA_JSX_ASYNC_JOIN", "a race over different result types", "<View onClick={go}/>");
    reject("  const go = async () => { try { const x = await Promise.all([api.ping(), "
           "api.back()]); setS(\"a\"); } catch (e) { setS(\"x\"); } };\n",
           "TESSERA_JSX_ASYNC_JOIN", "a bound void child", "<View onClick={go}/>");
}

void test_bounds() {
    std::string chain = "api.tick()";
    for (int i = 0; i < 8; ++i) {
        chain += ".then(() => setN(" + std::to_string(i) + "))";
    }
    chain += ".catch(() => setS(\"x\"))";
    reject("", "TESSERA_JSX_ASYNC_DEPTH", "nine steps", "<View onClick={() => " + chain + "}/>");

    std::string ok_chain = "api.tick()";
    for (int i = 0; i < 7; ++i) {
        ok_chain += ".then(() => setN(" + std::to_string(i) + "))";
    }
    ok_chain += ".catch(() => setS(\"x\"))";
    accept("", "eight steps", "<View onClick={() => " + ok_chain + "}/>");

    std::string view = "<View>";
    for (int i = 0; i < 9; ++i) {
        view += "<View onClick={() => api.ping().catch(() => setN(" + std::to_string(i) + "))}/>";
    }
    view += "</View>";
    reject("", "TESSERA_JSX_ASYNC_DEPTH", "nine async call sites in one component", view);
}

} // namespace

inline void run() {
    test_accepted_chain_and_handler_forms();
    test_accepted_join_forms();
    test_effect_chains();
    test_fetch_forms();
    test_fetch_bases();
    test_optional_chaining_nullability();
    test_chain_shape_rejections();
    test_try_and_await_rejections();
    test_rejected_constructs();
    test_join_rejections();
    test_bounds();
}

} // namespace async_chain_cases
