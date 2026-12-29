// SPDX-License-Identifier: MIT

// Pure project helpers (ADR-128, docs/specs/pure-helpers-v1.md): a helper call lowers to the same
// IR as the expression the author would have written by hand, across files too, and every rejected
// form has its own diagnostic.

#include "hook_expansion_test_util.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <map>
#include <string>
#include <vector>

namespace {

using namespace hook_expansion_test;

// The IR of the first component, or the first diagnostic prefixed with `!`.
std::string ir_of(const std::string& source) {
    Pipeline pipeline(source, true);
    if (!pipeline.ok()) {
        return "!" + first_diagnostic(pipeline);
    }
    const lowering::ModuleLoweringResult lowered = pipeline.lower();
    if (!lowered) {
        return "!" + std::string(lowered.error().front().code) + " | " +
               lowered.error().front().message;
    }
    return component_ir(*lowered);
}

struct File {
    std::string path;
    std::string import_as; // the specifier the next files import it by
    std::string text;
};

struct Unit {
    explicit Unit(std::string source)
        : text(std::move(source)),
          parsed(jsx::parse_module(text)),
          map(text) {}

    std::string text;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    rules::AnalyzedModule analyzed;
};

// The files of a project, declarations first: each binds the helpers of the ones before it, as the
// driver does. The result is the IR of the first component, or `!` and a diagnostic.
std::string project_ir(const std::vector<File>& files) {
    std::vector<std::unique_ptr<Unit>> units;
    std::vector<lowering::ModuleSource> sources;
    for (const File& file : files) {
        auto unit = std::make_unique<Unit>(file.text);
        if (!unit->parsed.ok()) {
            return "!parse " + file.path;
        }
        for (std::size_t i = 0; i < units.size(); ++i) {
            jsx::import_helpers(*unit->parsed.root, *units[i]->parsed.root, files[i].import_as);
        }
        jsx::DiagnosticSink sink(unit->map, jsx::Limits{});
        const jsx::ExpansionMetrics metrics =
            jsx::expand_custom_hooks(*unit->parsed.root, unit->map, jsx::FrontEndOptions{}, sink);
        if (sink.has_errors()) {
            return "!" + std::string(sink.diagnostics().front().code) + " | " +
                   sink.diagnostics().front().message;
        }
        unit->analyzed = rules::analyze_module(*unit->parsed.root, unit->map, jsx::Limits{},
                                               nullptr, &metrics.call_sites);
        if (unit->analyzed.has_errors()) {
            return "!" + std::string(unit->analyzed.diagnostics.front().code);
        }
        sources.push_back(lowering::ModuleSource{file.path, unit->parsed.root.get(),
                                                 &unit->analyzed, &unit->map});
        units.push_back(std::move(unit));
    }
    const lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    if (!lowered) {
        return "!" + std::string(lowered.error().front().code) + " | " +
               lowered.error().front().message;
    }
    for (const ir::Component& component : lowered->components) {
        return component_ir_without_sources(component);
    }
    return "!no component";
}

std::string component(const std::string& expression) {
    return "export function A({ n, f, s }: { n: int; f: float; s: string }) {\n"
           "  return <Text aria-label={" +
           expression + "}>x</Text>;\n}\n";
}

void same(const std::string& helpers, const std::string& call, const std::string& by_hand,
          const std::string& name) {
    const std::string expected = ir_of(component(by_hand));
    const std::string actual = ir_of(helpers + component(call));
    check(!expected.starts_with("!"), name + ": the hand-written form lowers: " + expected);
    check(actual == expected, name + ": same IR as by hand: " + actual);
}

void test_the_call_lowers_like_the_hand_written_expression() {
    same("function yell(text: string): string { return text.toUpperCase() + \"!\"; }\n", "yell(s)",
         "s.toUpperCase() + \"!\"", "format");
    same("function plural(count: int, noun: string): string {\n"
         "  if (count === 1) { return noun; }\n  return noun + \"s\";\n}\n",
         "plural(n, s)", "n === 1 ? s : s + \"s\"", "early return");
    same("function sign(n: int): int {\n"
         "  if (n < 0) { return -1; } else if (n > 0) { return 1; } else { return 0; }\n}\n",
         "sign(n).toFixed(0)", "(n < 0 ? -1 : n > 0 ? 1 : 0).toFixed(0)", "if/else chain");
    same("function initials(a: string): string {\n"
         "  const head = a.slice(0, 1);\n  return head.toUpperCase() + head;\n}\n",
         "initials(s)", "s.slice(0, 1).toUpperCase() + s.slice(0, 1)", "const locals");
    same("const twice = (v: string): string => v + v;\n"
         "const wrap = (v: string): string => \"[\" + twice(v) + \"]\";\n",
         "wrap(s)", "\"[\" + (s + s) + \"]\"", "arrow helpers calling helpers");
    same("const UNIT = \"px\";\nfunction px(v: string): string { return v + UNIT; }\n", "px(s)",
         "s + \"px\"", "a constant of the helper's file");
    same("function half(value: float): float { return value / 2.0; }\n", "half(3).toFixed(1)",
         "(3.0 / 2.0).toFixed(1)", "an int literal in a float parameter");
    same("function half(value: float): float { return value / 2.0; }\n", "half(n).toFixed(1)",
         "(float(n) / 2.0).toFixed(1)", "an int in a float parameter converts");
    same("function has(words: string, w: string): bool { return words.includes(w); }\n",
         "has(s, \"a\") ? s : \"\"", "s.includes(\"a\") ? s : \"\"", "string method");
}

void test_the_helper_is_found_across_files() {
    const std::string page =
        "import { shout as yell } from \"../utils/format\";\n" + component("yell(s)");
    const std::string expected = ir_of(component("s + \"?!\""));
    const std::string one =
        project_ir({{"utils/format.ts", "../utils/format",
                     "const Q = \"?\";\nfunction mark(v: string): string { return v + Q; }\n"
                     "export function shout(v: string): string { return v + \"?!\"; }\n"},
                    {"ui/A.tsx", "./A", page}});
    check(one == expected, "an imported helper expands under its local name: " + one);

    const std::string chain =
        project_ir({{"utils/mark.ts", "./mark",
                     "export function mark(v: string): string { return v + \"?\"; }\n"},
                    {"utils/format.ts", "../utils/format",
                     "import { mark } from \"./mark\";\n"
                     "export function shout(v: string): string { return mark(v) + \"!\"; }\n"},
                    {"ui/A.tsx", "./A", page}});
    const std::string by_hand = ir_of(component("s + \"?\" + \"!\""));
    check(chain == by_hand, "a helper calls a helper of a third file: " + chain);

    const std::string hidden = project_ir({{"utils/format.ts", "../utils/format",
                                            "function shout(v: string): string { return v; }\n"},
                                           {"ui/A.tsx", "./A", page}});
    check(hidden.starts_with("!"), "a helper that is not exported cannot be imported: " + hidden);
}

void test_handlers_and_shadowing() {
    const std::string helper = "function next(v: int): int { return v + 1; }\n";
    const auto body = [](const std::string& argument) {
        return "export function A() {\n  const [n, setN] = useState<int>(0);\n"
               "  return <Button onClick={() => setN(" +
               argument + ")}>x</Button>;\n}\n";
    };
    const std::string expected = ir_of(body("n + 1"));
    const std::string actual = ir_of(helper + body("next(n)"));
    check(actual == expected, "a setter argument inlines: " + actual);

    const std::string shadowed = ir_of(helper + "export function A({ next }: { next: string }) {\n"
                                                "  return <Text aria-label={next}>x</Text>;\n}\n");
    check(!shadowed.starts_with("!"), "a prop shadows a helper of the same name: " + shadowed);

    const std::string captured =
        ir_of("function keep(all: string[], least: int): int {\n"
              "  return all.filter((x) => x.length > least).length;\n}\n"
              "export function A({ all, x }: { all: string[]; x: int }) {\n"
              "  return <Text aria-label={keep(all, x).toFixed(0)}>x</Text>;\n}\n");
    check(!captured.starts_with("!") && captured.find("x_") != std::string::npos,
          "a callback parameter does not capture an argument: " + captured);
}

void expect(const std::string& source, const std::string& code, const std::string& name) {
    const std::string result = ir_of(source);
    check(result.starts_with("!" + code), name + ": " + result);
}

void test_every_rejected_form_has_its_code() {
    const std::string use = component("s");
    const auto declared = [&](const std::string& helper, const std::string& code,
                              const std::string& name) { expect(helper + use, code, name); };
    const std::string form = "TESSERA_REACT_HELPER_FORM";
    declared("function f(a: number): string { return \"\"; }\n", "TESSERA_", "number");
    declared("function f(a: string) { return a; }\n", form, "no return type");
    declared("function f(a: () => void): string { return \"\"; }\n", form, "function parameter");
    declared("function f({ a }: { a: int }): int { return a; }\n", form, "destructured");
    declared("function f(a: string): string { for (const c of a) { return c; } return a; }\n", form,
             "a loop");
    declared("function f(a: int): int { let b = a; b += 1; return b; }\n", form, "let");
    declared("function f(a: int): int { if (a > 0) { return a; } }\n", form,
             "a path without return");
    declared("function f(a: string): View { return <View/>; }\n", form, "JSX");

    const std::string impure = "TESSERA_REACT_HELPER_IMPURE";
    declared("function f(a: int): int { const [b] = useState<int>(a); return b; }\n", "TESSERA_",
             "a hook");
    declared("function f(a: int): int { const b = useId(); return a; }\n", impure, "a hook call");
    declared("function f(a: int): int { a = 2; return a; }\n", impure, "a parameter write");
    declared("function f(a: string[]): int { a.push(\"\"); return 1; }\n", impure, "mutation");
    declared("function f(a: int): int { return a + props.n; }\n", impure, "a prop read");
    declared("function f(a: int): int { log(a); return a; }\n", impure, "a statement");

    const std::string call = "TESSERA_REACT_HELPER_CALL";
    declared("function f(a: int): int { return nothing(a); }\n", call, "an unknown call");
    const std::string one = "function g(a: int): int { return a; }\n";
    expect(one + component("g(n, n).toFixed(0)"), call, "arity");
    expect(one + component("g(s).toFixed(0)"), call, "a string for an int");
    expect(one + component("g(g).toFixed(0)"), call, "a helper as a value");
    expect(one + component("g(1.5).toFixed(0)"), call, "a fraction for an int");
    expect(one + "export function A() {\n  const [n, setN] = useState<int>(0);\n"
                 "  return <Button onClick={() => { g(n); setN(1); }}>x</Button>;\n}\n",
           call, "a dropped result");
    expect(one + "const X = g(1);\n" + use, call, "a module constant");
    expect("const h = (a) => a;\n" + component("h(s)"), form, "an untyped arrow that is called");

    declared("function f(a: int): int { return f(a); }\n", "TESSERA_REACT_HELPER_RECURSION",
             "direct recursion");
    declared("function f(a: int): int { return g(a); }\n"
             "function g(a: int): int { return f(a); }\n",
             "TESSERA_REACT_HELPER_RECURSION", "mutual recursion");
}

void test_the_caps() {
    const std::string size = "TESSERA_REACT_HELPER_SIZE";
    std::string deep;
    for (int i = 0; i < 9; ++i) {
        deep += "function h" + std::to_string(i) + "(a: int): int { return h" +
                std::to_string(i + 1) + "(a); }\n";
    }
    deep += "function h9(a: int): int { return a; }\n";
    expect(deep + component("s"), size, "a chain of ten helpers");

    // Each level doubles its argument twice over: the expansion would be exponential.
    const std::string grow = "function d(a: int): int { return a + a + a + a; }\n";
    expect(grow + component("d(d(d(d(d(n))))).toFixed(0)"), size, "a doubling expansion");
}

} // namespace

int main() {
    test_the_call_lowers_like_the_hand_written_expression();
    test_the_helper_is_found_across_files();
    test_handlers_and_shadowing();
    test_every_rejected_form_has_its_code();
    test_the_caps();
    return finish("helper expansion tests");
}
