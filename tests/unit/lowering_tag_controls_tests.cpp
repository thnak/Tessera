// SPDX-License-Identifier: MIT

// Tags that lower onto library components (ADR-059 group E, issue #1041): `input type="checkbox"`,
// `"radio"` and `"range"`, `progress`, `meter` and `details`/`summary` resolve to the component the
// file imports under the library name, with their attributes rewritten onto its props. The stubs
// below declare the same props as packages/tessera-ui; the gallery build compiles the real ones.

#include "lowering_module_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;

constexpr std::string_view kLibrary =
    "import { Children } from \"tessera\";\n"
    "export type CheckboxProps = { label: string; checked?: boolean; onToggle: () => void;\n"
    "  defaultChecked?: boolean; controlled?: boolean; disabled?: boolean; children: Children };\n"
    "export function Checkbox({ label, checked = false, onToggle, defaultChecked = false,\n"
    "  controlled = false, disabled = false, children }:\n"
    "  CheckboxProps) { return <View role=\"checkbox\" tabIndex={0} aria-label={label}>{children}"
    "</View>; }\n"
    "export type RadioProps = { label: string; selected?: boolean; onSelect: () => void;\n"
    "  disabled?: boolean; children: Children };\n"
    "export function Radio({ label, selected = false, onSelect, disabled = false, children }:\n"
    "  RadioProps) { return <View role=\"radio\" tabIndex={0} "
    "aria-label={label}>{children}</View>; }\n"
    "export type RangeProps = { label: string; min?: int; max?: int; step?: int;\n"
    "  defaultValue?: int; value?: int; controlled?: boolean; disabled?: boolean;\n"
    "  onChange?: (value: int) => void; children: Children };\n"
    "export function Range({ label, min = 0, max = 100, step = 1, defaultValue = 0, value = 0,\n"
    "  controlled = false, disabled = false, onChange, children }: RangeProps) { return <View "
    "role=\"slider\" tabIndex={0} aria-label={label}>"
    "{children}</View>; }\n"
    "export type ProgressBarProps = { label: string; value?: int; max?: int; children: Children "
    "};\n"
    "export function ProgressBar({ label, value = 0, max = 100, children }: ProgressBarProps) {\n"
    "  return <View role=\"progressbar\" aria-label={label}>{children}</View>; }\n"
    "export type MeterProps = { label: string; value?: int; min?: int; max?: int; low?: int;\n"
    "  high?: int; optimum?: int; children: Children };\n"
    "export function Meter({ label, value = 0, min = 0, max = 100, low = 0, high = 100, optimum = "
    "50,\n"
    "  children }: MeterProps) { return <View role=\"meter\" aria-label={label}>{children}</View>; "
    "}\n"
    "export type DetailsProps = { summary: string; defaultOpen?: boolean; children: Children "
    "};\n"
    "export function Details({ summary, defaultOpen = false, children }: DetailsProps) {\n"
    "  return <View aria-label={summary}>{children}</View>; }\n"
    "export type FormProps = { initial?: string[]; validate: () => void; onSubmit: () => void;\n"
    "  children: Children };\n"
    "export function Form({ initial = [], validate, onSubmit, children }: FormProps) {\n"
    "  return <View className=\"form\">{children}</View>; }\n";

struct Lowered {
    Project project;
    lowering::ModuleLoweringResult result;
    const ir::Node* root = nullptr;
};

// `imports` is the import line of the page; `body` the JSX inside its root View.
std::unique_ptr<Lowered> lower_page(std::string_view imports, std::string_view body,
                                    std::string_view declarations = {}) {
    auto lowered = std::make_unique<Lowered>();
    lowered->project.add(parse_file("ui/lib.tsx", std::string(kLibrary)));
    lowered->project.add(parse_file(
        "ui/Page.tsx",
        "import { useState } from \"tessera\";\n" + std::string(imports) +
            "\nexport function Page() {\n  const [on, setOn] = useState<boolean>(false);\n" +
            std::string(declarations) + "\n  return <View>" + std::string(body) + "</View>;\n}\n"));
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

constexpr const char* kAllImports =
    "import { Checkbox, Radio, Range, ProgressBar, Meter, Details } from \"./lib\";";

void test_checkbox() {
    const auto page =
        lower_page(kAllImports, "<input type=\"checkbox\" checked={on} aria-label=\"Accept\" "
                                "disabled onChange={() => setOn(!on)} className=\"x\" />");
    check(page->result.has_value(), "a checkbox input lowers: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 1) {
        return;
    }
    const ir::Node& node = page->root->children[0];
    check_eq(node.component, "comp::Checkbox", "the input is the imported Checkbox");
    check_eq(prop(node, "label"), "{\"kind\":\"literal\",\"value\":\"Accept\"}",
             "aria-label is the label prop");
    check(node.props.count("checked") == 1, "checked stays checked");
    check_eq(prop(node, "disabled"), "{\"kind\":\"literal\",\"value\":true}", "disabled flag");
    check(node.events.count("onToggle") == 1 && node.events.count("onChange") == 0,
          "onChange is onToggle");
    check(node.props.count("type") == 0, "type is dropped");
    check(node.props.count("className") == 1, "className is kept");
    check_eq(prop(node, "controlled"), "{\"kind\":\"literal\",\"value\":true}",
             "a written checked injects controlled");
    const auto free_box =
        lower_page(kAllImports, "<input type=\"checkbox\" defaultChecked aria-label=\"Free\" />");
    check(free_box->result.has_value(),
          "an uncontrolled checkbox lowers: " + first_message(free_box->result));
    if (free_box->root == nullptr || free_box->root->children.size() != 1) {
        return;
    }
    const ir::Node& free_node = free_box->root->children[0];
    check(free_node.props.count("defaultChecked") == 1, "defaultChecked is kept");
    check_eq(prop(free_node, "controlled"), "<absent>", "no checked, no controlled");
}

void test_radio() {
    const auto page = lower_page(
        kAllImports,
        "<input type=\"radio\" checked={on} aria-label=\"One\" onChange={() => setOn(true)} />");
    check(page->result.has_value(), "a radio input lowers: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 1) {
        return;
    }
    const ir::Node& node = page->root->children[0];
    check_eq(node.component, "comp::Radio", "the input is the imported Radio");
    check(node.props.count("selected") == 1 && node.props.count("checked") == 0,
          "checked is selected");
    check(node.events.count("onSelect") == 1, "onChange is onSelect");
}

void test_range() {
    const auto page = lower_page(kAllImports, "<input type=\"range\" min={0} max={10} step={2} "
                                              "defaultValue={4} aria-label=\"Volume\" />");
    check(page->result.has_value(), "a range input lowers: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 1) {
        return;
    }
    const ir::Node& node = page->root->children[0];
    check_eq(node.component, "comp::Range", "the input is the imported Range");
    check_eq(prop(node, "max"), "{\"kind\":\"literal\",\"value\":10}", "max");
    check_eq(prop(node, "defaultValue"), "{\"kind\":\"literal\",\"value\":4}", "defaultValue");
    check_eq(prop(node, "label"), "{\"kind\":\"literal\",\"value\":\"Volume\"}", "label");
}

// #1072: `value` writes the controlled range; the arrow of `onChange` takes the int value without
// an annotation, and an uncontrolled range stays uncontrolled.
void test_controlled_range() {
    const auto page =
        lower_page("import { Range } from \"./lib\";",
                   "<input type=\"range\" value={on ? 3 : 4} aria-label=\"Volume\" disabled "
                   "onChange={(v) => setOn(v > 3)} />"
                   "<input type=\"range\" defaultValue={2} aria-label=\"Free\" "
                   "onChange={(v: int) => setOn(v > 1)} />");
    check(page->result.has_value(), "a controlled range lowers: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 2) {
        return;
    }
    const ir::Node& controlled = page->root->children[0];
    check_eq(controlled.component, "comp::Range", "the controlled input is Range");
    check(controlled.props.count("value") == 1, "value stays value");
    check_eq(prop(controlled, "controlled"), "{\"kind\":\"literal\",\"value\":true}",
             "a written value injects controlled");
    check(controlled.events.count("onChange") == 1, "onChange stays onChange");
    const ir::Node& free_range = page->root->children[1];
    check_eq(prop(free_range, "controlled"), "<absent>", "no value, no controlled");
    check(free_range.events.count("onChange") == 1, "an annotated arrow is accepted too");
}

void test_range_alias_diagnostics() {
    const auto two = lower_page(
        "import { Range } from \"./lib\";",
        "<input type=\"range\" value={3} aria-label=\"x\" onChange={(a, b) => setOn(true)} />");
    check_eq(first_code(two->result), "TESSERA_IR_UNSUPPORTED", "two parameters are rejected");
    const auto named = lower_page("import { Range } from \"./lib\";",
                                  "<input type=\"range\" name=\"n\" aria-label=\"x\" />");
    check_eq(first_code(named->result), "TESSERA_JSX_SUBSET_HTML_ATTR", "name is still rejected");
}

void test_progress_and_meter() {
    const auto page = lower_page(
        kAllImports,
        "<progress value={30} max={80} aria-label=\"Upload\" />"
        "<meter value={5} min={0} max={10} low={3} high={8} optimum={9} aria-label=\"Disk\" />");
    check(page->result.has_value(), "progress and meter lower: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 2) {
        return;
    }
    check_eq(page->root->children[0].component, "comp::ProgressBar", "progress is ProgressBar");
    check_eq(prop(page->root->children[0], "value"), "{\"kind\":\"literal\",\"value\":30}",
             "value");
    check_eq(page->root->children[1].component, "comp::Meter", "meter is Meter");
    check_eq(prop(page->root->children[1], "optimum"), "{\"kind\":\"literal\",\"value\":9}",
             "optimum");
}

void test_details() {
    const auto page =
        lower_page(kAllImports, "<details open><summary>More</summary><Text>Body</Text></details>");
    check(page->result.has_value(), "details lowers: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 1) {
        return;
    }
    const ir::Node& node = page->root->children[0];
    check_eq(node.component, "comp::Details", "details is Details");
    check_eq(prop(node, "summary"), "{\"kind\":\"literal\",\"value\":\"More\"}", "summary text");
    check_eq(prop(node, "defaultOpen"), "{\"kind\":\"literal\",\"value\":true}",
             "open is defaultOpen");
    check(node.children.size() == 1, "the summary is not slot content");
}

// #1134: `<form>` is the library Form; its `onSubmit` is the callback prop and a `type="submit"` /
// `"reset"` button carries the `form::` click action instead of an `onClick` handler.
void test_form_and_submit_reset_buttons() {
    const auto page = lower_page(
        "import { Form } from \"./lib\";",
        "<form onSubmit={() => setOn(true)} className=\"f\"><button type=\"submit\">Go</button>"
        "<button type=\"reset\">Clear</button><button type=\"button\">Plain</button></form>");
    check(page->result.has_value(), "a form lowers: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 1) {
        return;
    }
    const ir::Node& form = page->root->children[0];
    check_eq(form.component, "comp::Form", "the form is the imported Form");
    check(form.events.count("onSubmit") == 1, "onSubmit is the callback prop");
    check(form.props.count("className") == 1, "className is kept");
    if (form.children.size() != 3) {
        check(false, "the three buttons are the form's slot content");
        return;
    }
    check_eq(form.children[0].events.at("onClick"), "form::submit", "type=submit clicks the form");
    check_eq(form.children[1].events.at("onClick"), "form::reset", "type=reset resets the form");
    check(form.children[2].events.empty(), "type=button binds nothing");
    for (const ir::Node& button : form.children) {
        check(button.props.count("type") == 0, "type is not a Button prop");
    }
}

void test_form_diagnostics() {
    const auto unimported = lower_page("", "<form onSubmit={() => setOn(true)}></form>");
    check_eq(first_code(unimported->result), "TESSERA_IR_UNRESOLVED", "the Form import is named");
    const auto action = lower_page("import { Form } from \"./lib\";",
                                   "<form action=\"/x\" onSubmit={() => setOn(true)}></form>");
    check_eq(first_code(action->result), "TESSERA_JSX_SUBSET_HTML_ATTR", "action is rejected");
    const auto both =
        lower_page("", "<button type=\"submit\" onClick={() => setOn(true)}>Go</button>");
    check_eq(first_code(both->result), "TESSERA_IR_UNSUPPORTED", "submit and onClick conflict");
    const auto reversed =
        lower_page("", "<button onClick={() => setOn(true)} type=\"reset\">Go</button>");
    check_eq(first_code(reversed->result), "TESSERA_IR_UNSUPPORTED", "the order does not matter");
    const auto unknown = lower_page("", "<button type=\"link\">Go</button>");
    check_eq(first_code(unknown->result), "TESSERA_JSX_SUBSET_HTML_ATTR", "an unknown type");
    const auto dynamic = lower_page("", "<button type={on ? \"submit\" : \"button\"}>Go</button>");
    check_eq(first_code(dynamic->result), "TESSERA_JSX_SUBSET_HTML_ATTR", "type is a literal");
}

// #1140 item 3: the React idiom `onSubmit={(e) => { e.preventDefault(); ... }}`. A form never
// navigates, so `preventDefault()` is a no-op: the handler slot accepts an unannotated parameter
// whose only uses are that call, and the lowered handler carries no parameter (the `Form`
// `onSubmit` callback prop is payload-free, `() => void`). Every other read of the parameter
// keeps the existing rejection.
void check_form_submit_accepted() {
    const auto page = lower_page("import { Form } from \"./lib\";",
                                 "<form onSubmit={(e) => { e.preventDefault(); setOn(true); }}>"
                                 "</form>");
    check(page->result.has_value(),
          "the React submit idiom lowers onto Form: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 1) {
        return;
    }
    const ir::Node& form = page->root->children[0];
    const auto event = form.events.find("onSubmit");
    check(event != form.events.end(), "onSubmit is still the callback prop event");
    if (event == form.events.end()) {
        return;
    }
    const ir::Component* owner = find_component(*page->result, "Page");
    check(owner != nullptr, "the page component is lowered");
    if (owner == nullptr) {
        return;
    }
    for (const ir::Handler& handler : owner->handlers) {
        if (handler.id == event->second) {
            check(
                handler.params.empty(),
                "the preventDefault-only parameter is dropped: the Form callback is payload-free");
            return;
        }
    }
    check(false, "onSubmit names a handler of the page");
}

void test_form_submit_prevent_default() {
    check_form_submit_accepted();
    const auto annotated = lower_page("import { Form } from \"./lib\";",
                                      "<form onSubmit={(e: PointerEvent) => { e.preventDefault(); "
                                      "setOn(true); }}></form>");
    check(!annotated->result.has_value(),
          "an annotated event parameter on a form submit is still rejected");
    check_eq(first_code(annotated->result), "TESSERA_IR_UNSUPPORTED",
             "an annotated parameter keeps the callback-prop diagnostic");
    const auto other_use =
        lower_page("import { Form } from \"./lib\";",
                   "<form onSubmit={(e) => { setOn(e.value !== \"\"); }}></form>");
    check(!other_use->result.has_value(), "reading the submit parameter is still rejected");
    const auto stop = lower_page("import { Form } from \"./lib\";",
                                 "<form onSubmit={(e) => { e.stopPropagation(); setOn(true); }}>"
                                 "</form>");
    check(!stop->result.has_value(), "stopPropagation on a form submit is still rejected");
    const auto two = lower_page("import { Form } from \"./lib\";",
                                "<form onSubmit={(e, x) => { e.preventDefault(); setOn(true); }}>"
                                "</form>");
    check(!two->result.has_value(), "a second parameter is still rejected");
    // Any other payload-free callback prop keeps the strict shape: only the form `onSubmit` of a
    // lowercase `<form>` tag gains the idiom (a component reference named Form is the same tag,
    // but a Checkbox callback is not a submit).
    const auto checkbox =
        lower_page(kAllImports, "<input type=\"checkbox\" aria-label=\"x\" "
                                "onChange={(e) => { e.preventDefault(); setOn(true); }} />");
    check(!checkbox->result.has_value(),
          "a payload-free library callback other than form onSubmit keeps the rejection");
}

// A declared handler annotated with React's `FormEvent` follows the same idiom (#1533), whether it
// is a `function` declaration or a `const` arrow.
void test_declared_form_event_handler() {
    for (const char* declared :
         {"function submit(e: FormEvent) { e.preventDefault(); setOn(true); }",
          "const submit = (e: React.FormEvent<HTMLFormElement>) => { e.preventDefault(); "
          "setOn(true); };"}) {
        const auto page = lower_page("import { Form } from \"./lib\";",
                                     "<form onSubmit={submit}></form>", declared);
        check(page->result.has_value(),
              "a FormEvent handler lowers onto Form: " + first_message(page->result));
    }
    const auto read =
        lower_page("import { Form } from \"./lib\";", "<form onSubmit={submit}></form>",
                   "function submit(e: FormEvent) { setOn(e.value !== \"\"); }");
    check(!read->result.has_value(), "reading a form submit event is rejected");
}

void test_text_input_is_unchanged() {
    const auto page = lower_page(kAllImports, "<input placeholder=\"Name\" />");
    check(page->result.has_value(), "a text input still lowers: " + first_message(page->result));
    if (page->root != nullptr && page->root->children.size() == 1) {
        check(page->root->children[0].component.empty(), "a text input is not a component");
    }
}

void test_missing_import_is_named() {
    const auto page =
        lower_page("", "<input type=\"checkbox\" aria-label=\"x\" onChange={() => setOn(!on)} />");
    check(!page->result.has_value(), "a checkbox without the import fails");
    check_eq(first_code(page->result), "TESSERA_IR_UNRESOLVED", "the code");
    check(!page->result && page->result.error().front().suggestion.find("tessera-ui/Checkbox") !=
                               std::string::npos,
          "the suggestion names the import");
}

void test_rejected_attributes() {
    const auto name =
        lower_page(kAllImports, "<input type=\"checkbox\" name=\"n\" aria-label=\"x\" />");
    check_eq(first_code(name->result), "TESSERA_JSX_SUBSET_HTML_ATTR", "name is rejected");
    const auto checkbox_value =
        lower_page(kAllImports, "<input type=\"checkbox\" value={3} aria-label=\"x\" />");
    check_eq(first_code(checkbox_value->result), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "value is still rejected on a checkbox");
    const auto unknown = lower_page(kAllImports, "<progress value={1} low={2} />");
    check_eq(first_code(unknown->result), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "an attribute the component lacks is rejected");
}

void test_details_shape() {
    const auto stray = lower_page(kAllImports, "<summary>Alone</summary>");
    check_eq(first_code(stray->result), "TESSERA_IR_UNSUPPORTED", "a stray summary is rejected");
    const auto none = lower_page(kAllImports, "<details><Text>Body</Text></details>");
    check_eq(first_code(none->result), "TESSERA_IR_UNSUPPORTED", "details needs a summary");
    const auto rich = lower_page(kAllImports, "<details><summary><b>Bold</b></summary></details>");
    check_eq(first_code(rich->result), "TESSERA_IR_UNSUPPORTED",
             "a summary holds static text only");
}

// #1210 (ADR-059 group E, ADR-081): `<menu>` is the browser's list of commands — a `View` with
// `role="menu"` (as in `ul`/`li`), not the library `Menu` button, which owns a trigger. An inline
// popup is the library `Menu` or `Popover` component over `<Overlay>`; a `<menu>` never opens one.
void test_menu_alias() {
    const auto page = lower_page(
        kAllImports, "<menu aria-label=\"File\"><View role=\"menuitem\" tabIndex={0}>Open</View>"
                     "<View role=\"menuitem\" tabIndex={0}>Save</View></menu>");
    check(page->result.has_value(), "a menu lowers: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 1) {
        return;
    }
    const ir::Node& node = page->root->children[0];
    check(node.component.empty(), "a menu is a View, not a component");
    check_eq(prop(node, "role"), "{\"kind\":\"literal\",\"value\":\"menu\"}",
             "a menu injects role menu");
    check_eq(prop(node, "aria-label"), "{\"kind\":\"literal\",\"value\":\"File\"}",
             "aria-label is kept");
    check(node.children.size() == 2, "the menu items are its children");
    if (node.children.size() == 2) {
        check_eq(prop(node.children[0], "role"), "{\"kind\":\"literal\",\"value\":\"menuitem\"}",
                 "a menuitem row keeps its role");
    }
    const auto bad = lower_page(kAllImports, "<menu type=\"context\">x</menu>");
    check_eq(first_code(bad->result), "TESSERA_IR_UNKNOWN_PROP",
             "the browser menu type is rejected");
}

// #1210: there is no `<popover>` element — `popover` is an attribute — and the trigger attributes
// (`popovertarget`, `popovertargetaction`) and the panel attributes (`popover`, `showPopover`,
// `hidePopover`, `togglePopover`) name browser top-layer behavior Tessera does not have, so every
// form is `TESSERA_JSX_SUBSET_HTML_ATTR` naming the overlay alternative, on any element.
void test_popover_family_rejected() {
    const auto element = lower_page(kAllImports, "<popover>Panel</popover>");
    check_eq(first_code(element->result), "TESSERA_JSX_SUBSET_HTML_TAG",
             "a popover element is rejected");
    check(element->result.error().front().suggestion.find("Popover") != std::string::npos,
          "the suggestion names the library Popover");
    for (const char* body :
         {"<View popover><Text>x</Text></View>", "<View popover=\"auto\"><Text>x</Text></View>",
          "<button type=\"button\" popovertarget=\"p\">Open</button>",
          "<button type=\"button\" popovertargetaction=\"show\">Open</button>",
          "<View showPopover><Text>x</Text></View>", "<View hidePopover><Text>x</Text></View>",
          "<View togglePopover><Text>x</Text></View>"}) {
        const auto page = lower_page(kAllImports, body);
        check_eq(first_code(page->result), "TESSERA_JSX_SUBSET_HTML_ATTR",
                 std::string("the popover family is rejected: ") + body);
        check(page->result.error().front().suggestion.find("Popover") != std::string::npos,
              std::string("the suggestion names the library Popover: ") + body);
    }
}

} // namespace

int main() {
    test_checkbox();
    test_radio();
    test_range();
    test_controlled_range();
    test_range_alias_diagnostics();
    test_progress_and_meter();
    test_details();
    test_text_input_is_unchanged();
    test_missing_import_is_named();
    test_rejected_attributes();
    test_details_shape();
    test_form_and_submit_reset_buttons();
    test_form_diagnostics();
    test_form_submit_prevent_default();
    test_declared_form_event_handler();
    test_menu_alias();
    test_popover_family_rejected();
    return finish("lowering tag controls tests");
}
