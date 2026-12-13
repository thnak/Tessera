// SPDX-License-Identifier: MIT

// Native `name`/`required`/`pattern` on a bare `<input>` (issue #1140 item 1, forms-and-validation
// section 5.3): a `<label>` + `<input name>` pair inside a `<form>` lowers onto a synthesized
// library `Field` -- the same Component IR the explicit `<Field name required>` + input produces --
// so the codegen form binding consumes it unchanged. Every shape the binding cannot take keeps its
// named rejection; nothing is silently accepted and ignored.

#include "lowering_module_test_util.hpp"

#include <string>
#include <string_view>
#include <variant>

namespace {

using namespace lowering_module_test;

// The wrapped pair: the label text is the run before the input, and the input's `type` stays.
constexpr std::string_view kWrappedPage =
    "import { Form } from \"tessera-ui/Form\";\n"
    "import { useState } from \"tessera\";\n"
    "export function Page() {\n"
    "  const [on, setOn] = useState<boolean>(false);\n"
    "  return (\n"
    "    <form onSubmit={() => setOn(true)}>\n"
    "      <label>Email<input name=\"email\" required /></label>\n"
    "      <button type=\"submit\">Go</button>\n"
    "    </form>\n"
    "  );\n"
    "}\n";

// The sibling pair: the label is the immediately preceding sibling.
constexpr std::string_view kSiblingPage =
    "import { Form } from \"tessera-ui/Form\";\n"
    "import { useState } from \"tessera\";\n"
    "export function Page() {\n"
    "  const [on, setOn] = useState<boolean>(false);\n"
    "  return (\n"
    "    <form onSubmit={() => setOn(true)}>\n"
    "      <label>Email</label>\n"
    "      <input name=\"email\" required placeholder=\"you@example.com\" />\n"
    "      <button type=\"submit\">Go</button>\n"
    "    </form>\n"
    "  );\n"
    "}\n";

std::string string_prop(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return {};
    }
    const auto* text = std::get_if<std::string>(&found->second->literal);
    return text == nullptr ? std::string() : *text;
}

bool bool_prop(const ir::Node& node, const char* name, bool expected) {
    const auto found = node.props.find(name);
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return false;
    }
    const auto* flag = std::get_if<bool>(&found->second->literal);
    return flag != nullptr && *flag == expected;
}

// The validators prop as a string list, or empty when absent or not a literal list.
std::string validators_text(const ir::Node& node) {
    const auto found = node.props.find("validators");
    if (found == node.props.end() || !found->second || found->second->kind != ir::ExprKind::Array) {
        return {};
    }
    std::string joined;
    for (const ir::ExprPtr& item : found->second->operands) {
        if (item == nullptr || item->kind != ir::ExprKind::Literal) {
            return {};
        }
        const auto* text = std::get_if<std::string>(&item->literal);
        if (text == nullptr) {
            return {};
        }
        if (!joined.empty()) {
            joined += "|";
        }
        joined += *text;
    }
    return joined;
}

bool has_prop(const ir::Node& node, const char* name) {
    return node.props.find(name) != node.props.end();
}

// One page through the module lowering, keeping the fixture alive for the result.
struct Lowered {
    std::unique_ptr<lowering_module_test::FileFixture> fixture;
    lowering::ModuleLoweringResult result;
};

Lowered lower_text(std::string_view text) {
    Lowered lowered;
    lowered.fixture = parse_file("ui/Page.tsx", std::string(text));
    lowered.result = lowering::lower_module(lowered.fixture->module_source(), "demo");
    return lowered;
}

// The page returns the `<form>` itself, so the form node is the component root.
const ir::Node* form_root(const lowering::LoweredModule& module) {
    const ir::Component* page = find_component(module, "Page");
    return page == nullptr ? nullptr : &page->root;
}

void check_synthesized_field(const ir::Node& form, std::string_view where) {
    check_eq(form.component, "comp::Form", std::string(where) + ": the form is the library Form");
    check(form.children.size() == 2, std::string(where) + ": the Field and the button remain");
    if (form.children.size() != 2) {
        return;
    }
    const ir::Node& field = form.children[0];
    check(field.kind == ir::NodeKind::Component, std::string(where) + ": the pair is a Component");
    check_eq(field.component, "comp::Field",
             std::string(where) + ": the pair lowers onto the library Field");
    check_eq(string_prop(field, "name"), "email", std::string(where) + ": name rides the Field");
    check_eq(string_prop(field, "label"), "Email",
             std::string(where) + ": the label text rides the Field");
    check(bool_prop(field, "required", true), std::string(where) + ": required rides the Field");
    check(field.children.size() == 1, std::string(where) + ": the input is the slot widget");
    if (field.children.size() == 1) {
        const ir::Node& widget = field.children[0];
        check(widget.kind == ir::NodeKind::TextInput,
              std::string(where) + ": the widget is the input itself");
        check(!has_prop(widget, "name") && !has_prop(widget, "required") &&
                  !has_prop(widget, "pattern"),
              std::string(where) + ": the form attributes leave the widget");
    }
    check_eq(form.children[1].events.at("onClick"), "form::submit",
             std::string(where) + ": the submit button still clicks the form");
}

void test_wrapped_label_input_pair() {
    Lowered lowered = lower_text(kWrappedPage);
    check(lowered.result.has_value(),
          "the wrapped label+input pair lowers: " + first_message(lowered.result));
    if (!lowered.result || form_root(*lowered.result) == nullptr) {
        return;
    }
    check(find_component(*lowered.result, "Field") != nullptr,
          "the synthesized Field declaration joins the module");
    check(find_component(*lowered.result, "FieldLabel") != nullptr &&
              find_component(*lowered.result, "FieldStatus") != nullptr,
          "the Field's own parts join the module too");
    check_synthesized_field(*form_root(*lowered.result), "wrapped");
}

void test_sibling_label_input_pair() {
    Lowered lowered = lower_text(kSiblingPage);
    check(lowered.result.has_value(),
          "the sibling label+input pair lowers: " + first_message(lowered.result));
    if (!lowered.result || form_root(*lowered.result) == nullptr) {
        return;
    }
    check(find_component(*lowered.result, "Field") != nullptr,
          "the sibling pair synthesizes the library Field");
    check_synthesized_field(*form_root(*lowered.result), "sibling");
    const ir::Node& form = *form_root(*lowered.result);
    if (form.children.size() == 2 && form.children[0].children.size() == 1) {
        const ir::Node& widget = form.children[0].children[0];
        check_eq(string_prop(widget, "placeholder"), "you@example.com",
                 "sibling: the widget keeps its own attributes");
    }
}

void test_pattern_becomes_a_glob_validator() {
    Lowered lowered =
        lower_text("import { Form } from \"tessera-ui/Form\";\n"
                   "import { useState } from \"tessera\";\n"
                   "export function Page() {\n"
                   "  const [on, setOn] = useState<boolean>(false);\n"
                   "  return (<form onSubmit={() => setOn(true)}>"
                   "<label>Email<input name=\"email\" required pattern=\".*@.+\" /></label>"
                   "</form>);\n"
                   "}\n");
    check(lowered.result.has_value(), "a glob pattern lowers: " + first_message(lowered.result));
    if (!lowered.result || form_root(*lowered.result) == nullptr) {
        return;
    }
    const ir::Node& form = *form_root(*lowered.result);
    if (form.children.size() != 1) {
        check(false, "the pattern pair synthesizes one Field");
        return;
    }
    check_eq(validators_text(form.children[0]), "pattern:*@?*",
             "a glob pattern becomes the pattern: validator");
}

void test_regex_pattern_shape_is_rejected_by_name() {
    Lowered lowered =
        lower_text("import { Form } from \"tessera-ui/Form\";\n"
                   "import { useState } from \"tessera\";\n"
                   "export function Page() {\n"
                   "  const [on, setOn] = useState<boolean>(false);\n"
                   "  return (<form onSubmit={() => setOn(true)}>"
                   "<label>Code<input name=\"code\" pattern=\"^AB-[0-9]{2}$\" /></label>"
                   "</form>);\n"
                   "}\n");
    check_eq(first_code(lowered.result), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "a regex pattern the glob cannot say is rejected");
    check(first_message(lowered.result).find("pattern") != std::string::npos,
          "the rejection names the pattern attribute");
}

void test_name_without_a_label_pair_is_rejected() {
    Lowered lowered = lower_text("import { Form } from \"tessera-ui/Form\";\n"
                                 "import { useState } from \"tessera\";\n"
                                 "export function Page() {\n"
                                 "  const [on, setOn] = useState<boolean>(false);\n"
                                 "  return (<form onSubmit={() => setOn(true)}>"
                                 "<input name=\"email\" required /></form>);\n"
                                 "}\n");
    check_eq(first_code(lowered.result), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "name beside no label is rejected");
    check(first_message(lowered.result).find("label") != std::string::npos,
          "the rejection names the missing label pair");
}

void test_required_and_pattern_without_name_are_rejected() {
    Lowered lowered = lower_text("import { Form } from \"tessera-ui/Form\";\n"
                                 "import { useState } from \"tessera\";\n"
                                 "export function Page() {\n"
                                 "  const [on, setOn] = useState<boolean>(false);\n"
                                 "  return (<form onSubmit={() => setOn(true)}>"
                                 "<label>Email<input required /></label></form>);\n"
                                 "}\n");
    check_eq(first_code(lowered.result), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "required without name is rejected");
    check(first_message(lowered.result).find("`name`") != std::string::npos,
          "the rejection names the missing name");

    Lowered patterned = lower_text("import { Form } from \"tessera-ui/Form\";\n"
                                   "import { useState } from \"tessera\";\n"
                                   "export function Page() {\n"
                                   "  const [on, setOn] = useState<boolean>(false);\n"
                                   "  return (<form onSubmit={() => setOn(true)}>"
                                   "<label>Email<input pattern=\".*@.+\" /></label></form>);\n"
                                   "}\n");
    check_eq(first_code(patterned.result), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "pattern without name is rejected");
}

void test_input_outside_a_form_is_rejected() {
    Lowered lowered = lower_text(
        "import { useState } from \"tessera\";\n"
        "export function Page() {\n"
        "  const [on, setOn] = useState<boolean>(false);\n"
        "  return (<View><label>Email<input name=\"email\" required /></label></View>);\n"
        "}\n");
    check_eq(first_code(lowered.result), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "the pair outside a form is rejected");
    check(first_message(lowered.result).find("form") != std::string::npos,
          "the rejection names the missing form");
}

void test_a_missing_field_import_is_named() {
    // The synthesized Field needs the bundled library declaration; a project that stages its own
    // tessera-ui sources compiles its own Field there, so nothing is injected for it.
    Lowered lowered = lower_text(
        "import { useState } from \"tessera\";\n"
        "export function Page() {\n"
        "  const [on, setOn] = useState<boolean>(false);\n"
        "  return (<View><input name=\"email\" required placeholder=\"Email\" /></View>);\n"
        "}\n");
    check_eq(first_code(lowered.result), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "an unpaired name is still rejected without the pair");
}

void test_checkbox_input_name_keeps_its_rejection() {
    Lowered lowered = lower_text("import { Form } from \"tessera-ui/Form\";\n"
                                 "import { useState } from \"tessera\";\n"
                                 "export function Page() {\n"
                                 "  const [on, setOn] = useState<boolean>(false);\n"
                                 "  return (<form onSubmit={() => setOn(true)}>"
                                 "<label>Agree<input type=\"checkbox\" name=\"agree\" required "
                                 "aria-label=\"Agree\" /></label>"
                                 "</form>);\n"
                                 "}\n");
    check_eq(first_code(lowered.result), "TESSERA_IR_UNRESOLVED",
             "a checkbox input keeps the library-component path (and its import check)");
}

} // namespace

int main() {
    test_wrapped_label_input_pair();
    test_sibling_label_input_pair();
    test_pattern_becomes_a_glob_validator();
    test_regex_pattern_shape_is_rejected_by_name();
    test_name_without_a_label_pair_is_rejected();
    test_required_and_pattern_without_name_are_rejected();
    test_input_outside_a_form_is_rejected();
    test_a_missing_field_import_is_named();
    test_checkbox_input_name_keeps_its_rejection();
    return finish("lowering native field tests");
}
