// SPDX-License-Identifier: MIT

// ADR-097 slice 1: the windowing decision (ADR-087 amendment 1) is the first optimize pass. The
// public lowering entry points are unchanged, so a project lowers to the same marks and the same
// warnings as before; the pass adds remarks and obeys the compiler.* switches.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ir/optimize/pipeline.hpp"

namespace {

using namespace lowering_module_test;
namespace opt = tessera::compiler::ir::optimize;

constexpr std::string_view kRows =
    "function Plain(props: P) { return <Text>{props.label}</Text>; }\n"
    "function Counter(props: P) {\n"
    "  const [n, setN] = useState(0);\n"
    "  return <View><Text>{props.label}</Text><Text>{n}</Text></View>;\n"
    "}\n";

std::string app(std::string_view row, std::string_view parent_attribute = {}) {
    return std::string(kRows) + "function App(props: P) {\n  return <View " +
           std::string(parent_attribute) + ">\n    <Text>head</Text>\n    {props.rows.map((r) => " +
           std::string(row) + ")}\n  </View>;\n}\n";
}

struct Run {
    std::unique_ptr<FileFixture> fixture;
    std::optional<lowering::LoweredModule> module;
    opt::PipelineReport report;
};

// `explicit_config` null uses the overload every existing caller uses.
Run lower(const std::string& body, std::string_view css = {},
          const opt::PipelineConfig* explicit_config = nullptr) {
    Run run;
    run.fixture = parse_file("ui/App.tsx", body);
    const auto source = run.fixture->module_source();
    const lowering::StylesheetFile sheet{"ui/app.css", css};
    const std::span<const lowering::StylesheetFile> sheets =
        css.empty() ? std::span<const lowering::StylesheetFile>()
                    : std::span<const lowering::StylesheetFile>(&sheet, 1);
    const std::span<const lowering::ModuleSource> sources(&source, 1);
    auto result =
        explicit_config == nullptr
            ? lowering::lower_project(sources, "m", {}, sheets)
            : lowering::lower_project(sources, "m", {}, sheets, *explicit_config, &run.report);
    check(result.has_value(), "the fixture lowers");
    if (result) {
        run.module = std::move(*result);
    }
    return run;
}

const ir::Node* list_of(const Run& run) {
    if (!run.module) {
        return nullptr;
    }
    const ir::Component* component = find_component(*run.module, "App");
    if (component == nullptr || component->root.children.empty() ||
        !component->root.children.back().loop) {
        return nullptr;
    }
    return &component->root.children.back();
}

std::string windowing_of(const Run& run) {
    const ir::Node* list = list_of(run);
    check(list != nullptr, "App has a list as its last child");
    return list != nullptr ? list->loop->windowing : std::string("<none>");
}

std::string warnings_text(const Run& run) {
    std::string text;
    if (run.module) {
        for (const lowering::LoweringWarning& warning : run.module->warnings) {
            const jsx::Diagnostic& d = warning.diagnostic;
            text += warning.file + "|" + std::string(d.code) + "|" + d.message + "|" +
                    d.suggestion + "|" + std::to_string(d.span.span.offset) + "+" +
                    std::to_string(d.span.span.length) + "|" + std::to_string(d.span.start.line) +
                    ":" + std::to_string(d.span.start.column) + "-" +
                    std::to_string(d.span.end.line) + ":" + std::to_string(d.span.end.column) +
                    "|" + d.file + "\n";
        }
    }
    return text;
}

const opt::Remark* remark_of(const Run& run, opt::RemarkKind kind) {
    for (const opt::Remark& remark : run.report.remarks) {
        if (remark.kind == kind) {
            return &remark;
        }
    }
    return nullptr;
}

const opt::PipelineConfig kDefaults;

constexpr std::string_view kRow =
    "<View key={r.id} className=\"row\"><Text>{r.label}</Text></View>";

// The overload every caller uses and the explicit default settings give identical marks and
// warnings, byte for byte, on each input of the windowing tests.
void test_same_as_the_default_entry() {
    struct Input {
        std::string body;
        std::string css;
    };
    const std::vector<Input> inputs = {
        {app(kRow), {}},
        {app("<Counter key={r.id} label={r.label} />"), {}},
        {app("<Counter key={r.id} label={r.label} />", "windowing=\"on\""), {}},
        {app(kRow, "windowing=\"off\""), {}},
        {app(kRow), ".row:nth-child(even) { color: red; }"},
        {app(kRow), ".other:nth-child(2) { x: y; }"},
        {app("<View key={r.id}><TextInput /></View>"), {}},
    };
    const opt::PipelineConfig config;
    for (const Input& input : inputs) {
        const Run before = lower(input.body, input.css);
        const Run after = lower(input.body, input.css, &config);
        check_eq(windowing_of(after), windowing_of(before), "the same windowing mark");
        check_eq(warnings_text(after), warnings_text(before), "the same warnings");
    }
}

void test_the_warning_text_is_unchanged() {
    const Run stateful = lower(app("<Counter key={r.id} label={r.label} />"), {}, &kDefaults);
    check_eq(windowing_of(stateful), "", "a stateful row is not windowed");
    check(stateful.module && stateful.module->warnings.size() == 1, "one warning");
    if (stateful.module && stateful.module->warnings.size() == 1) {
        const lowering::LoweringWarning& warning = stateful.module->warnings.front();
        check_eq(std::string(warning.diagnostic.code), "TESSERA_WINDOWING_INELIGIBLE", "the code");
        check_eq(warning.diagnostic.message,
                 "this list is not windowed: its rows contain `<Counter>`, which keeps state, "
                 "which a row that leaves the window would lose",
                 "the message, word for word");
        check_eq(warning.diagnostic.suggestion,
                 "write windowing=\"on\" on the parent to accept that, or windowing=\"off\" to "
                 "keep every row",
                 "the suggestion");
        check(warning.diagnostic.severity == jsx::Severity::Warning, "a warning");
        check_eq(warning.file, "ui/App.tsx", "in the file of the list");
    }
}

void test_remarks() {
    const opt::PipelineConfig config;
    const Run plain = lower(app(kRow), {}, &config);
    const opt::Remark* applied = remark_of(plain, opt::RemarkKind::Applied);
    check(applied != nullptr && applied->pass == "windowing" &&
              applied->code == "TESSERA_OPT_WINDOWING" && !applied->warning,
          "a windowed list reports an applied remark");
    check(remark_of(plain, opt::RemarkKind::Missed) == nullptr, "and no missed one");
    check(applied != nullptr && applied->span.file == "ui/App.tsx" && applied->span.line > 1,
          "at the list");

    const Run stateful = lower(app("<Counter key={r.id} label={r.label} />"), {}, &config);
    const opt::Remark* missed = remark_of(stateful, opt::RemarkKind::Missed);
    check(missed != nullptr && missed->warning && missed->code == "TESSERA_WINDOWING_INELIGIBLE",
          "a list that is not windowed reports a missed remark that is also the warning");
    check(missed != nullptr && stateful.module && !stateful.module->warnings.empty() &&
              stateful.module->warnings.front().diagnostic.message ==
                  missed->message + ": " + missed->reason,
          "with the reason of the warning");
    check(remark_of(stateful, opt::RemarkKind::Applied) == nullptr, "and no applied one");

    const Run selector = lower(app(kRow), ".row:nth-child(even) { color: red; }", &config);
    const opt::Remark* sibling = remark_of(selector, opt::RemarkKind::Missed);
    check(sibling != nullptr && sibling->reason.find("nth-child(even)") != std::string::npos,
          "the sibling-sensitive selector is the reason");

    const Run off = lower(app(kRow, "windowing=\"off\""), {}, &config);
    check(off.report.remarks.empty(),
          "an author's windowing=\"off\" is not a decision of the pass");
}

void test_switches() {
    opt::PipelineConfig off;
    off.passes = {{"windowing", false}};
    const std::string stateful = app("<Counter key={r.id} label={r.label} />");

    const Run plain = lower(app(kRow), {}, &off);
    check_eq(windowing_of(plain), "", "with the pass off no list is windowed");
    check(plain.report.remarks.empty(), "and it claims no rewrite");

    const Run warned = lower(stateful, {}, &off);
    const Run on = lower(stateful, {}, &kDefaults);
    check_eq(warnings_text(warned), warnings_text(on),
             "a pass that is off still reports its warnings: they do not depend on the switch");

    opt::PipelineConfig none;
    none.optimize = false;
    check_eq(windowing_of(lower(app(kRow), {}, &none)), "",
             "optimize off is the same as every pass off");

    opt::PipelineConfig forced_on;
    forced_on.passes = {{"windowing", false}};
    check_eq(windowing_of(lower(app("<Counter key={r.id} label={r.label} />", "windowing=\"on\""),
                                {}, &forced_on)),
             "", "off also overrides windowing=\"on\"");
}

void test_dump_after() {
    opt::PipelineConfig config;
    config.dump_ir_after = "windowing";
    const Run run = lower(app(kRow), {}, &config);
    check(run.report.dumps.size() == 1 && run.report.dumps.front().pass == "windowing" &&
              run.report.dumps.front().json.find("\"windowing\"") != std::string::npos,
          "the IR after the pass is kept, with the decided mark");
}

} // namespace

int main() {
    test_same_as_the_default_entry();
    test_the_warning_text_is_unchanged();
    test_remarks();
    test_switches();
    test_dump_after();
    return finish("optimize windowing tests");
}
