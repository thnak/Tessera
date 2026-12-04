// SPDX-License-Identifier: MIT

// ADR-087 amendment 1, slice 4d: which `.map` lists lower to `windowing` and why a list does not.
// Every top-level list starts as `auto`; the parent's `windowing` attribute and the project-wide
// eligibility pass (stateful rows, sibling-sensitive selectors) decide the rest.

#include "lowering_module_test_util.hpp"

namespace {

using namespace lowering_module_test;

constexpr std::string_view kRows =
    "function Plain(props: P) { return <Text>{props.label}</Text>; }\n"
    "function Counter(props: P) {\n"
    "  const [n, setN] = useState(0);\n"
    "  return <Text>{props.label}</Text>;\n"
    "}\n"
    "function Wrap(props: P) { return <Counter label={props.label} />; }\n";

struct Lowered {
    std::unique_ptr<FileFixture> fixture;
    std::optional<lowering::LoweredModule> module;
};

Lowered lower(const std::string& body, std::string_view css = {}) {
    Lowered out;
    out.fixture = parse_file("ui/App.tsx", std::string(kRows) + body);
    const auto source = out.fixture->module_source();
    const lowering::StylesheetFile sheet{"ui/app.css", css};
    auto result =
        lowering::lower_project(std::span<const lowering::ModuleSource>(&source, 1), "m", {},
                                css.empty() ? std::span<const lowering::StylesheetFile>()
                                            : std::span<const lowering::StylesheetFile>(&sheet, 1));
    check(result.has_value(), "the fixture lowers");
    if (result) {
        out.module = std::move(*result);
    }
    return out;
}

// The one list of `App`: its parent's first child.
const ir::Node* list_of(const Lowered& lowered) {
    if (!lowered.module) {
        return nullptr;
    }
    const ir::Component* app = find_component(*lowered.module, "App");
    if (app == nullptr || app->root.children.empty() || !app->root.children.back().loop) {
        return nullptr;
    }
    return &app->root.children.back();
}

std::string windowing_of(const Lowered& lowered) {
    const ir::Node* list = list_of(lowered);
    check(list != nullptr, "App has a list as its last child");
    return list != nullptr ? list->loop->windowing : std::string("<none>");
}

std::size_t ineligible_notes(const Lowered& lowered) {
    std::size_t count = 0;
    if (lowered.module) {
        for (const auto& warning : lowered.module->warnings) {
            count += warning.diagnostic.code == "TESSERA_WINDOWING_INELIGIBLE" ? 1 : 0;
        }
    }
    return count;
}

std::string list_app(std::string_view row, std::string_view parent_attribute = {}) {
    return "function App(props: P) {\n  return <View " + std::string(parent_attribute) +
           ">\n    <Text>head</Text>\n    {props.rows.map((r) => " + std::string(row) +
           ")}\n  </View>;\n}\n";
}

void test_default_and_attribute() {
    const std::string row = "<View key={r.id}><Text>{r.label}</Text></View>";
    check_eq(windowing_of(lower(list_app(row))), "auto", "a plain list is a windowing candidate");
    check_eq(windowing_of(lower(list_app(row, "windowing=\"auto\""))), "auto",
             "auto is the default");
    check_eq(windowing_of(lower(list_app(row, "windowing=\"on\""))), "on", "on is kept");
    check_eq(windowing_of(lower(list_app(row, "windowing=\"off\""))), "", "off keeps every row");
    check_eq(std::to_string(ineligible_notes(lower(list_app(row, "windowing=\"off\"")))), "0",
             "an author's off is not a finding");

    const auto bad = parse_file_raw("ui/Bad.tsx", list_app(row, "windowing=\"maybe\""));
    const auto source = bad->module_source();
    check(!lowering::lower_module(source, "m").has_value(),
          "an unknown windowing value is rejected");
}

void test_only_top_level_lists() {
    const auto lowered =
        lower("function App(props: P) {\n"
              "  return <View>{props.groups.map((g) => <View key={g.id}>"
              "{g.rows.map((r) => <Text key={r.id}>{r.label}</Text>)}</View>)}</View>;\n"
              "}\n");
    const ir::Node* outer = list_of(lowered);
    check(outer != nullptr && outer->loop->windowing == "auto", "the outer list is a candidate");
    check(outer != nullptr && !outer->children.empty() && outer->children[0].loop &&
              outer->children[0].loop->windowing.empty(),
          "a list inside a row is not");
}

void test_stateful_rows() {
    const auto stateful = lower(list_app("<Counter key={r.id} label={r.label} />"));
    check_eq(windowing_of(stateful), "", "a row with a stateful component is not windowed");
    check_eq(std::to_string(ineligible_notes(stateful)), "1", "and says why");
    check(!stateful.module->warnings.empty() &&
              stateful.module->warnings.front().diagnostic.message.find("Counter") !=
                  std::string::npos,
          "the note names the component");

    check_eq(windowing_of(lower(list_app("<Wrap key={r.id} label={r.label} />"))), "",
             "state reached through another component counts");
    check_eq(windowing_of(lower(list_app("<Plain key={r.id} label={r.label} />"))), "auto",
             "a stateless component row is fine");
    check_eq(
        windowing_of(lower(list_app("<Counter key={r.id} label={r.label} />", "windowing=\"on\""))),
        "on", "on accepts the state loss");
    check_eq(windowing_of(lower(list_app("<View key={r.id}><TextInput /></View>"))), "",
             "a text field in a row loses its editing state");
}

void test_sibling_selectors() {
    const std::string row = "<View key={r.id} className=\"row\"><Text>{r.label}</Text></View>";
    check_eq(windowing_of(lower(list_app(row), ".row:nth-child(even) { color: red; }")), "",
             "nth-child over the row's class");
    check_eq(windowing_of(lower(list_app(row), ".row + .row { margin: 0; }")), "",
             "an adjacent-sibling selector over the row's class");
    check_eq(windowing_of(lower(list_app(row), ".row ~ .other { margin: 0; }")), "",
             "a general-sibling selector beside the row");
    check_eq(windowing_of(lower(list_app(row), ".list:has(.row) { color: red; }")), "",
             ":has over the rows");
    check_eq(windowing_of(lower(list_app(row), ".list:has(.row.selected) { color: red; }")), "auto",
             ":has needing a class the rows never carry cannot see them");
    check_eq(windowing_of(lower(list_app(row), ".row:not(:first-child) { margin: 1px; }")), "",
             "a structural pseudo inside :not");
    check_eq(windowing_of(
                 lower(list_app(row), "@media (min-width: 600px) { .row:last-child { x: y; } }")),
             "", "inside a media block");
    check_eq(windowing_of(lower(list_app(row, "windowing=\"on\""), ".row:first-child { x: y; }")),
             "", "on does not override a selector hazard");

    check_eq(windowing_of(lower(list_app(row), ".other:nth-child(2) { x: y; } .row { x: y; }")),
             "auto", "a structural selector over another class cannot match the row");
    check_eq(windowing_of(lower(list_app(row), ".row .label:first-child { x: y; }")), "auto",
             "a structural selector inside the row does not depend on the window");
    check_eq(windowing_of(lower(list_app(row), "/* .row:nth-child(2) {} */ .row { x: y; }")),
             "auto", "a comment is not a rule");
    check_eq(windowing_of(lower(list_app(row), "@keyframes spin { from { x: y; } 50% { x: z; } }")),
             "auto", "keyframe selectors are not selectors");
    const std::string dynamic = "<View key={r.id} className={r.cls}><Text>{r.label}</Text></View>";
    check_eq(windowing_of(lower(list_app(dynamic), ".row:nth-child(2) { x: y; }")), "",
             "a dynamic class may be any class");
    check_eq(std::to_string(ineligible_notes(lower(list_app(row), ".row:nth-child(2) { x: y; }"))),
             "1", "the selector finding is one note");
}

} // namespace

int main() {
    test_default_and_attribute();
    test_only_top_level_lists();
    test_stateful_rows();
    test_sibling_selectors();
    return finish("lowering windowing tests");
}
