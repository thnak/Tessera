// SPDX-License-Identifier: MIT

// The value-shaped form tags (issues #1132, #1133; html-aliases.md section 3.8): `<select>` and
// `input type="date"|"time"|"file"` lower onto the string-valued library adapters, `<option>`
// children become list props, and `e.target.value` is the callback's string.

#include "lowering_module_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;

constexpr std::string_view kLibrary =
    "export type HtmlSelectProps = { label: string; options?: string[]; values?: string[];\n"
    "  optionDisabled?: boolean[]; value?: string; defaultValue?: string; controlled?: boolean;\n"
    "  disabled?: boolean; onChange?: (value: string) => void };\n"
    "export function HtmlSelect({ label }: HtmlSelectProps) { return <Text>{label}</Text>; }\n"
    "export type HtmlDateInputProps = { label: string; value?: string; controlled?: boolean;\n"
    "  onChange?: (value: string) => void };\n"
    "export function HtmlDateInput({ label }: HtmlDateInputProps) { return <Text>{label}</Text>; "
    "}\n"
    "export type HtmlFileInputProps = { label: string; value?: string; onBrowse?: () => void };\n"
    "export function HtmlFileInput({ label }: HtmlFileInputProps) { return <Text>{label}</Text>; "
    "}\n";

constexpr const char* kImport =
    "import { HtmlSelect, HtmlDateInput, HtmlFileInput } from \"./lib\";";

struct Lowered {
    Project project;
    lowering::ModuleLoweringResult result;
    const ir::Node* root = nullptr;
};

std::unique_ptr<Lowered> lower_page(std::string_view body, std::string_view imports = kImport) {
    auto lowered = std::make_unique<Lowered>();
    lowered->project.add(parse_file("ui/lib.tsx", std::string(kLibrary)));
    lowered->project.add(parse_file_expanded(
        "ui/Page.tsx",
        "import { useState } from \"tessera\";\n" + std::string(imports) +
            "\nexport function Page() {\n  const [v, setV] = useState<string>(\"a\");\n"
            "  const [on, setOn] = useState<boolean>(false);\n"
            "  const [names, setNames] = useState<string[]>([\"x\", \"y\"]);\n"
            "  return <View>" +
            std::string(body) + "</View>;\n}\n"));
    lowered->result = lowered->project.lower("app");
    if (lowered->result) {
        if (const ir::Component* page = find_component(*lowered->result, "Page")) {
            lowered->root = &page->root;
        }
    }
    return lowered;
}

std::string prop(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    return found == node.props.end() || !found->second ? "<absent>"
                                                       : expr_text(found->second.get());
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

const ir::Node* only_child(const Lowered& page, const std::string& what) {
    check(page.result.has_value(), what + " lowers: " + first_message(page.result));
    if (page.root == nullptr || page.root->children.size() != 1) {
        return nullptr;
    }
    return &page.root->children[0];
}

void test_select_static() {
    const auto page =
        lower_page("<select aria-label=\"F\" value={v} onChange={(e) => setV(e.target.value)}>"
                   "<option value=\"a\">Apple</option><option>Pear</option></select>");
    const ir::Node* node = only_child(*page, "a static select");
    if (node == nullptr) {
        return;
    }
    check_eq(node->component, "comp::HtmlSelect", "select is the adapter");
    check(contains(prop(*node, "values"), "\"a\"") && contains(prop(*node, "values"), "\"Pear\""),
          "values: the attribute, else the label: " + prop(*node, "values"));
    check(contains(prop(*node, "options"), "\"Apple\""), "labels: " + prop(*node, "options"));
    check(node->props.count("optionDisabled") == 0, "no disabled list without a disabled option");
    check(node->props.count("controlled") == 1, "a written value is controlled");
    check(node->events.count("onChange") == 1, "onChange is a callback");
    check(node->children.empty(), "the options are props, not children");
}

void test_select_dynamic() {
    const auto page =
        lower_page("<select aria-label=\"F\" defaultValue=\"x\" onChange={setV}>"
                   "{names.map((n) => <option key={n} value={n} disabled={on}>{n}!</option>)}"
                   "{on && <option value=\"z\">Z</option>}</select>");
    const ir::Node* node = only_child(*page, "a mapped and conditional select");
    if (node == nullptr) {
        return;
    }
    check(contains(prop(*node, "values"), "listConcat"), "the parts concatenate");
    check(contains(prop(*node, "options"), "listMap"), "a mapped label is a map");
    check(contains(prop(*node, "values"), "listFilter"), "a conditional option is a filter");
    check(node->props.count("optionDisabled") == 1, "the disabled list exists");
    check(node->props.count("controlled") == 0, "defaultValue is uncontrolled");
    check(node->events.count("onChange") == 1, "a setter is a callback");
}

void test_handlers_and_inputs() {
    const auto date =
        lower_page("<input type=\"date\" aria-label=\"D\" value={v} "
                   "onChange={(e: React.ChangeEvent) => setV(e.currentTarget.value)} />");
    if (const ir::Node* node = only_child(*date, "a date input")) {
        check_eq(node->component, "comp::HtmlDateInput", "date is the adapter");
        check(node->props.count("controlled") == 1, "date value is controlled");
        check(node->events.count("onChange") == 1, "date onChange is a callback");
    }
    const auto file = lower_page("<input type=\"file\" aria-label=\"P\" value={v} "
                                 "onClick={() => setOn(true)} />");
    if (const ir::Node* node = only_child(*file, "a file input")) {
        check_eq(node->component, "comp::HtmlFileInput", "file is the adapter");
        check(node->events.count("onBrowse") == 1, "onClick opens the app's picker");
    }
}

// The code of the first diagnostic the front end's rewrite reports for `body`.
std::string rewrite_code(std::string_view body) {
    const std::string source =
        "export function Page() { return <View>" + std::string(body) + "</View>; }\n";
    jsx::ModuleParseResult parsed = jsx::parse_module(source);
    const jsx::SourceMap map(source);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (parsed.root != nullptr) {
        (void)jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    }
    const auto diagnostics = std::move(sink).take();
    return diagnostics.empty() ? std::string() : std::string(diagnostics.front().code);
}

void test_diagnostics() {
    struct Case {
        const char* body;
        const char* code;
    };
    constexpr Case kRewrite[] = {
        {"<select aria-label=\"F\"><optgroup /></select>", "TESSERA_JSX_SUBSET_HTML_TAG"},
        {"<select aria-label=\"F\"><Text>A</Text></select>", "TESSERA_JSX_SUBSET_HTML_TAG"},
        {"<select aria-label=\"F\">{names}</select>", "TESSERA_JSX_SUBSET_HTML_TAG"},
        {"<select aria-label=\"F\"><option selected>A</option></select>",
         "TESSERA_JSX_SUBSET_HTML_ATTR"},
        {"<select aria-label=\"F\" onChange={(e) => go(e.target.id)}><option>A</option></select>",
         "TESSERA_JSX_SUBSET_HTML_ATTR"},
        {"<input type=\"file\" onChange={(e) => go(e.target.files)} />",
         "TESSERA_JSX_SUBSET_HTML_ATTR"},
    };
    for (const Case& entry : kRewrite) {
        check_eq(rewrite_code(entry.body), entry.code, std::string("rejected: ") + entry.body);
    }
    constexpr Case kLowering[] = {
        {"<select><option>A</option></select>", "TESSERA_IR_UNSUPPORTED"},
        {"<select aria-label=\"F\" multiple><option>A</option></select>",
         "TESSERA_JSX_SUBSET_HTML_ATTR"},
        {"<input type=\"file\" aria-label=\"P\" accept=\".png\" />",
         "TESSERA_JSX_SUBSET_HTML_ATTR"},
        {"<input type=\"date\" aria-label=\"D\" name=\"d\" />", "TESSERA_JSX_SUBSET_HTML_ATTR"},
        {"<option>A</option>", "TESSERA_IR_UNSUPPORTED"},
    };
    for (const Case& entry : kLowering) {
        const auto page = lower_page(entry.body);
        check_eq(first_code(page->result), entry.code, std::string("rejected: ") + entry.body);
    }
    const auto unimported = lower_page("<select aria-label=\"F\"><option>A</option></select>", "");
    check(!unimported->result &&
              contains(unimported->result.error().front().suggestion, "tessera-ui/HtmlSelect"),
          "the missing import is named");
}

// ADR-165 decision 1: `initial` as an object literal becomes the `name=value` seed list (the
// generated app and the preview cover the values); anything but literal data is refused.
void test_form_initial_object_literal() {
    check_eq(rewrite_code("<form initial={{ email: 'a', age: -1, on: true }} />"), "",
             "literal values are accepted");
    for (const char* bad :
         {"<form initial={{ friends: ['jared'] }} />", "<form initial={{ a: draft }} />",
          "<form initial={{ ...base }} />", "<form initial={{ 'a=b': 'x' }} />"}) {
        check_eq(rewrite_code(bad), "TESSERA_SHIM_FORM",
                 std::string("a seed that is not literal data is refused: ") + bad);
    }
}

} // namespace

int main() {
    test_form_initial_object_literal();
    test_select_static();
    test_select_dynamic();
    test_handlers_and_inputs();
    test_diagnostics();
    return finish("lowering form value tags tests");
}
