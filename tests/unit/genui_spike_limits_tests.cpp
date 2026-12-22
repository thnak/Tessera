// SPDX-License-Identifier: MIT
//
// Untrusted input (ADR-122 decision 3, issue #1566): the sandbox entry point is handed text a model
// wrote, so it must never crash, hang or run out of memory, and must always answer with either a
// scene or one diagnostic. The corpus below is malformed TSX, oversized and deeply nested sources,
// denied imports and URLs, recursive components, and handlers that grow a value without bound; the
// mutation loop at the end feeds thousands of damaged copies of the three fixtures through the same
// entry point. Deterministic: the mutations come from a fixed LCG, and the time limit uses a fake
// clock.

#include "genui_spike_support.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace genui_test;
namespace eval = tessera::compiler::eval;

std::string repeat(std::string_view piece, std::size_t count) {
    std::string out;
    out.reserve(piece.size() * count);
    for (std::size_t i = 0; i < count; ++i) {
        out += piece;
    }
    return out;
}

std::string wrap(std::string_view body) {
    return "export function A() {\n  return " + std::string(body) + ";\n}\n";
}

// The outcome of one source through the whole entry point: a diagnostic code, or "ok".
std::string outcome(std::string_view source, const gs::CompileOptions& options = {}) {
    Sandbox box = make(source, options);
    return box.ok() ? "ok" : box.error.code;
}

void expect_code(std::string_view name, std::string_view source, std::string_view code,
                 const gs::CompileOptions& options = {}) {
    const std::string got = outcome(source, options);
    check(got == code, std::string(name) + ": expected " + std::string(code) + ", got " + got);
}

void expect_diagnostic(std::string_view name, std::string_view source,
                       const gs::CompileOptions& options = {}) {
    const std::string got = outcome(source, options);
    check(got != "ok" && got.starts_with("GENUI_"),
          std::string(name) + ": expected a GENUI_ diagnostic, got " + got);
}

void test_size_and_shape_limits() {
    expect_code("megabyte of text", repeat("a", 70 * 1024), "GENUI_LIMIT_SOURCE_BYTES");
    expect_diagnostic("empty source", "");
    expect_diagnostic("whitespace only", "  \n\t\n");
    expect_diagnostic("comment only", "// nothing here\n");
    expect_diagnostic("unterminated element", "export function A() { return <View>");
    expect_diagnostic("unterminated string",
                      "export function A() { return <Text>{\"abc}</Text>; }");
    expect_diagnostic("stray closing tag", wrap("</View>"));
    expect_diagnostic("NUL bytes",
                      std::string("export function A() { return <View/>;\0\0 }\n", 40));
    std::string noise;
    std::uint32_t state = 12345;
    for (int i = 0; i < 4096; ++i) {
        state = state * 1664525u + 1013904223u;
        noise += static_cast<char>(state >> 24);
    }
    expect_diagnostic("binary noise", noise);
    expect_diagnostic("invalid UTF-8", wrap("<Text>\xC3\x28\xFF\xFE</Text>"));
}

void test_nesting_and_token_limits() {
    const std::string deep = wrap(repeat("<View>", 300) + repeat("</View>", 300));
    expect_code("300 nested elements", deep, "GENUI_PARSE");
    check(make(deep).error.detail.find("LIMIT") != std::string::npos,
          "the nesting diagnostic names the parser limit");
    expect_diagnostic("5000 nested parentheses",
                      wrap(repeat("(", 5000) + "<View/>" + repeat(")", 5000)));
    expect_diagnostic("20000-term operator chain", "export function A() { return <Text>{1" +
                                                       repeat(" + 1", 20000) + "}</Text>; }");
    expect_diagnostic(
        "30000 array elements",
        "import { useState } from \"tessera\";\nexport function A() { const [x, setX] = "
        "useState<int[]>([" +
            repeat("1,", 30000) + "1]); return <View/>; }");
    expect_diagnostic(
        "100 components", repeat("export function C0() { return <View/>; }\n", 1) + [] {
            std::string out;
            for (int i = 1; i < 100; ++i) {
                out += "function C" + std::to_string(i) + "() { return <View/>; }\n";
            }
            return out;
        }());
}

void test_policy_denials() {
    expect_code("fs import", "import { readFile } from \"fs\";\n" + wrap("<View/>"),
                "GENUI_IMPORT_DENIED");
    expect_diagnostic("default import of a module", "import fs from \"fs\";\n" + wrap("<View/>"));
    expect_code("relative import", "import { X } from \"./x\";\n" + wrap("<View/>"),
                "GENUI_IMPORT_DENIED");
    expect_code("parent import", "import { X } from \"../../etc/passwd\";\n" + wrap("<View/>"),
                "GENUI_IMPORT_DENIED");
    expect_code("css import", "import \"./a.css\";\n" + wrap("<View/>"), "GENUI_IMPORT_DENIED");
    expect_code("node: scheme", "import { spawn } from \"node:child_process\";\n" + wrap("<View/>"),
                "GENUI_IMPORT_DENIED");
    expect_code("external image",
                wrap("<Image src=\"https://example.com/a.png\" aria-label=\"x\" />"),
                "GENUI_URL_DENIED");
    expect_code("protocol-relative url",
                wrap("<Image src=\"//example.com/a.png\" aria-label=\"x\" />"), "GENUI_URL_DENIED");
    gs::CompileOptions narrow;
    narrow.policy.components = {"Card"};
    expect_code("component off the allow list",
                "import { Button } from \"tessera-ui/Button\";\n" +
                    wrap("<Button label=\"x\" onPress={() => {}}><Text>x</Text></Button>"),
                "GENUI_COMPONENT_DENIED", narrow);
    expect_code("allowed component",
                "import { Card } from \"tessera-ui/Card\";\n" +
                    wrap("<Card title=\"t\"><Text>x</Text></Card>"),
                "ok", narrow);
    gs::CompileOptions no_package;
    no_package.policy.allow_package = false;
    expect_code("package disabled",
                "import { Card } from \"tessera-ui/Card\";\n" +
                    wrap("<Card title=\"t\"><Text>x</Text></Card>"),
                "GENUI_IMPORT_DENIED", no_package);
    // Ambient authority the language does not have: each is a diagnostic, never a call.
    expect_diagnostic("fetch", wrap("<Text>{fetch(\"x\")}</Text>"));
    // An unused local used to be dropped by the lowering without a word; a network request has to
    // be explicit, so the sandbox reports it (the analyzer's TESSERA_JSX_ASYNC_UNCONSUMED,
    // genui_spike_effects_tests).
    expect_code("unused fetch local",
                "export function A() { const r = fetch(\"x\"); return <View/>; }",
                "GENUI_NETWORK_UNCONSUMED");
    expect_diagnostic("window", "export function A() { window.alert(\"x\"); return <View/>; }");
    expect_diagnostic("eval", wrap("<Text>{eval(\"1\")}</Text>"));
    expect_diagnostic("require", wrap("<Text>{require(\"fs\")}</Text>"));
    expect_diagnostic(
        "dynamic import",
        "export async function A() { const x = await import(\"fs\"); return <View/>; }");
    expect_diagnostic("Date", "export function A() { const d = new Date(); return <View/>; }");
    expect_diagnostic("Math.random",
                      "export function A() { return <Text>{Math.random()}</Text>; }");
    expect_diagnostic("dangerouslySetInnerHTML",
                      wrap("<div dangerouslySetInnerHTML={{ __html: \"<b>x</b>\" }} />"));
}

void test_huge_but_legal_sources_answer() {
    // A 50 KiB string literal is legal text: the answer is a scene or a diagnostic, never a hang.
    const std::string got = outcome(wrap("<Text>" + repeat("lorem ipsum ", 4200) + "</Text>"));
    check(got == "ok" || got.starts_with("GENUI_"), "a 50 KiB text node answers: " + got);
    // A list of 5000 rows is a legal map: the scene cap turns it into a diagnostic.
    const std::string rows = "import { useState } from \"tessera\";\nexport function A() { const "
                             "[xs, setXs] = useState<int[]>([" +
                             [] {
                                 std::string out;
                                 for (int i = 0; i < 5000; ++i) {
                                     out += std::to_string(i) + ",";
                                 }
                                 return out + "0";
                             }() +
                             "]); return <View>{xs.map((x) => <Text key={x}>{x}</Text>)}</View>; }";
    const std::string many = outcome(rows);
    check(many == "GENUI_LIMIT_NODES" || many == "GENUI_BUILD",
          "5000 rows hit the scene cap: " + many);
}

void test_recursive_components_end_in_a_diagnostic() {
    expect_diagnostic("self recursion", "export function A() { return <View><A /></View>; }");
    expect_diagnostic("mutual recursion", "function B() { return <View><A /></View>; }\nexport "
                                          "function A() { return <View><B /></View>; }");
}

// The handler budget: a handler that can read its own result grows a value exponentially in a few
// lines, and a nested loop is as long as its lists. The evaluator has no bound by default (every
// existing caller is unchanged); the sandbox installs one.
void test_a_growing_handler_hits_the_budget() {
    const std::string grow = "import { useState } from \"tessera\";\nexport function A() {\n  "
                             "const [s, setS] = useState<string>(\"ab\");\n"
                             "  return <View aria-label=\"Grow\" onClick={() => {\n" +
                             repeat("    setS((v) => v + v);\n", 40) +
                             "  }}><Text>{s.length}</Text></View>;\n}\n";
    Sandbox box = make(grow);
    check(box.ok(), "the growing source compiles: " + box.error.code + " " + box.error.detail);
    if (!box.ok()) {
        return;
    }
    const gs::ClickResult clicked = box.instance->click("Grow");
    check(clicked.error && clicked.error->code == "GENUI_HANDLER",
          "forty doublings stop at the value budget");
    const auto* s = cell(*box.instance, "state::s");
    check(s != nullptr && s->as_string() != nullptr && s->as_string()->size() == 2,
          "the failed handler left the state as it was");

    const std::string nested = "import { useState } from \"tessera\";\nexport function A() {\n  "
                               "const [xs, setXs] = useState<int[]>([" +
                               [] {
                                   std::string out;
                                   for (int i = 0; i < 200; ++i) {
                                       out += std::to_string(i) + ",";
                                   }
                                   return out + "0";
                               }() +
                               "]);\n  const [n, setN] = useState<int>(0);\n"
                               "  return <View aria-label=\"Spin\" onClick={() => {\n"
                               "    for (const a of xs) {\n      for (const b of xs) {\n        "
                               "setN((v) => v + 1);\n      }\n    }\n"
                               "  }}><Text>{n}</Text></View>;\n}\n";
    Sandbox spin = make(nested);
    check(spin.ok(), "the nested loop compiles: " + spin.error.code + " " + spin.error.detail);
    if (spin.ok()) {
        const gs::ClickResult run = spin.instance->click("Spin");
        check(run.error && run.error->code == "GENUI_HANDLER",
              "40000 loop steps stop at the step budget");
    }
}

// The same budget on a bare Evaluator: the ADR-140 section 5 contract is on by default for
// interpreted units, and `Budget::unlimited()` is the explicit opt-out.
void test_the_evaluator_budget_is_a_contract_by_default() {
    auto unit = gs::compile("import { useState } from \"tessera\";\nexport function A() {\n  const "
                            "[s, setS] = useState<string>(\"ab\");\n"
                            "  return <View aria-label=\"Grow\" onClick={() => {\n" +
                                repeat("    setS((v) => v + v);\n", 16) +
                                "  }}><Text>{s.length}</Text></View>;\n}\n",
                            gs::repository_package(), {});
    check(unit.has_value(), "the doubling source compiles");
    if (!unit) {
        return;
    }
    const auto& handlers = (*unit)->selected().handlers;
    check(!handlers.empty(), "the component has a handler");
    if (handlers.empty()) {
        return;
    }
    check(gs::SandboxLimits{}.max_handler_depth == 128,
          "the sandbox limit carries the contract's depth default");

    // Sixteen doublings from two bytes reach 128 KiB, past the default 64 KiB cap, so a bare
    // Evaluator refuses part-way and keeps the last value that fit.
    eval::Evaluator free_run;
    eval::Scope scope{{"state::s", eval::Value::of_string("ab")}};
    const auto stopped = free_run.run(handlers.front().actions, scope);
    check(!stopped && stopped.error().code == "TESSERA_IR_EVAL_BUDGET",
          "the default contract refuses the growing handler");
    check(scope["state::s"].as_string() != nullptr &&
              scope["state::s"].as_string()->size() <= eval::Evaluator::kDefaultMaxValueBytes,
          "the value that broke the budget was never stored");

    eval::Evaluator unlimited;
    unlimited.set_budget(eval::Evaluator::Budget::unlimited());
    eval::Scope again{{"state::s", eval::Value::of_string("ab")}};
    check(unlimited.run(handlers.front().actions, again).has_value(),
          "Budget::unlimited() opt-out runs all sixteen doublings");
    check(again["state::s"].as_string()->size() == 2u << 16,
          "the opt-out route stores the full 128 KiB");

    eval::Evaluator limited;
    limited.set_budget({.max_value_bytes = 1024, .max_steps = 0});
    eval::Scope capped{{"state::s", eval::Value::of_string("ab")}};
    const auto small = limited.run(handlers.front().actions, capped);
    check(!small && small.error().code == "TESSERA_IR_EVAL_BUDGET",
          "a 1 KiB budget stops it with its own code");
    check(capped["state::s"].as_string()->size() <= 1024,
          "the value that broke the 1 KiB budget was never stored");
}

// The contract's depth limit is wired through SandboxLimits into the instance's evaluator.
void test_a_depth_budget_refuses_a_handler_expression() {
    gs::Instance::Options shallow;
    shallow.limits.max_handler_depth = 1;
    Sandbox box = make(gs::fixture("form"), {}, shallow);
    check(box.ok(), "the form evaluates with a shallow handler budget: " + box.error.code + " " +
                        box.error.detail);
    if (!box.ok()) {
        return;
    }
    const gs::ClickResult clicked = box.instance->click("More seats");
    check(clicked.error && clicked.error->code == "GENUI_HANDLER",
          "the handler's nested conditional exceeds the depth budget");
    const auto* seats = cell(*box.instance, "state::seats");
    check(seats != nullptr && seats->as_int() != nullptr && *seats->as_int() == 1,
          "the refused handler left the seat count at its initial value");
}

// Each expression below stays under the per-expression step budget, which restarts at every node,
// so only a total over the build stops the tree from blocking the UI thread.
void test_a_build_has_a_total_step_cap() {
    const std::string rows = repeat("1,", 399) + "1";
    const std::string node = "<View style={{ width: rows.filter((x) => x > 0).length }} />\n";
    const auto source = [&](std::size_t nodes) {
        return "import { useState } from \"tessera\";\nexport function A() {\n"
               "  const [rows, setRows] = useState<int[]>([" +
               rows + "]);\n  return <View>\n" + repeat(node, nodes) + "</View>;\n}\n";
    };
    Sandbox one = make(source(1));
    check(one.ok(), "one such node builds: " + one.error.code + " " + one.error.detail);
    Sandbox many = make(source(300));
    check(!many.ok() && many.error.code == "GENUI_LIMIT_BUILD_STEPS",
          "300 of them stop at the build cap, got " + (many.ok() ? "ok" : many.error.code));

    // A state initializer runs in its own evaluator and counts all the same.
    std::string cells = "import { useState } from \"tessera\";\n"
                        "function Cell({ rows }: { rows: int[] }) {\n"
                        "  const [n, setN] = useState<int>(rows.filter((x) => x > 0).length);\n"
                        "  return <Text>{n}</Text>;\n}\nexport function A() {\n"
                        "  const [rows, setRows] = useState<int[]>([" +
                        rows + "]);\n  return <View>\n" + repeat("<Cell rows={rows} />\n", 300) +
                        "</View>;\n}\n";
    gs::CompileOptions options;
    options.component = "A";
    Sandbox seeded = make(cells, options);
    check(!seeded.ok() && seeded.error.code == "GENUI_LIMIT_BUILD_STEPS",
          "300 costly initializers stop at the build cap, got " +
              (seeded.ok() ? "ok" : seeded.error.code + " " + seeded.error.detail));

    // The cap must not be near what real sources need.
    for (const char* name : {"card", "form", "dashboard"}) {
        Sandbox box = make(gs::fixture(name));
        check(box.ok() && box.instance->build_steps() > 0 &&
                  box.instance->build_steps() * 20 < gs::SandboxLimits{}.max_build_steps,
              std::string(name) + " needs under a twentieth of the cap, used " +
                  std::to_string(box.ok() ? box.instance->build_steps() : 0));
    }
}

void test_the_time_limit_uses_the_injected_clock() {
    std::uint64_t ticks = 0;
    gs::CompileOptions options;
    options.limits.max_stage_ns = 1000;
    options.clock = [&ticks] { return ticks += 600; }; // every reading is 600 ns later
    expect_code("a compile past its time limit", gs::fixture("card"), "GENUI_LIMIT_TIME", options);
    gs::CompileOptions fast;
    fast.limits.max_stage_ns = 1000000;
    fast.clock = [&ticks] { return ticks += 1; };
    expect_code("a compile within its time limit", gs::fixture("card"), "ok", fast);
}

// Damaged copies of real sources: delete, duplicate, flip, truncate and splice at LCG-chosen
// places. The check is that every one of them answers; a few thousand of them take a second or two.
void test_mutated_sources_always_answer() {
    std::uint32_t state = 0xC0FFEE;
    const auto next = [&state] {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    };
    std::size_t scenes = 0;
    std::size_t diagnostics = 0;
    for (const char* name : {"card", "form", "dashboard"}) {
        const std::string original = gs::fixture(name);
        check(!original.empty(), std::string(name) + " fixture readable");
        for (int round = 0; round < 300; ++round) {
            std::string text = original;
            const int edits = 1 + static_cast<int>(next() % 4);
            for (int edit = 0; edit < edits && !text.empty(); ++edit) {
                const std::size_t at = next() % text.size();
                const std::size_t len = 1 + next() % 24;
                switch (next() % 6) {
                case 0:
                    text.erase(at, len);
                    break;
                case 1:
                    text.insert(at, text.substr(next() % text.size(), len));
                    break;
                case 2:
                    text[at] = static_cast<char>(next() % 128);
                    break;
                case 3:
                    text.resize(at);
                    break;
                case 4:
                    text.insert(at, "<{()}>\"`'");
                    break;
                default:
                    text.insert(at, repeat("(", 1 + next() % 200));
                    break;
                }
            }
            Sandbox box = make(text);
            if (box.ok()) {
                ++scenes;
                // A scene that built must also survive a click on every labelled control.
                (void)box.instance->click("Toggle details");
                (void)box.instance->click("More seats");
            } else {
                ++diagnostics;
                check(box.error.code.starts_with("GENUI_") && !box.error.detail.empty(),
                      "a rejected mutation carries a code and a detail");
            }
        }
    }
    check(scenes + diagnostics == 900, "all 900 mutations answered");
    check(diagnostics > 100, "most damage is caught: " + std::to_string(diagnostics) +
                                 " diagnostics, " + std::to_string(scenes) + " scenes");
}

} // namespace

int main() {
    test_size_and_shape_limits();
    test_nesting_and_token_limits();
    test_policy_denials();
    test_huge_but_legal_sources_answer();
    test_recursive_components_end_in_a_diagnostic();
    test_a_growing_handler_hits_the_budget();
    test_the_evaluator_budget_is_a_contract_by_default();
    test_a_depth_budget_refuses_a_handler_expression();
    test_a_build_has_a_total_step_cap();
    test_the_time_limit_uses_the_injected_clock();
    test_mutated_sources_always_answer();
    return finish("genui_spike_limits_tests");
}
