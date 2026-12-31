// SPDX-License-Identifier: MIT
//
// The react-hook-form / zod shim (ADR-107 follow-up, docs/specs/forms-and-validation-v1.md section
// 10.4): `useForm`, `register`, `Controller`, `handleSubmit`, `formState`, `reset` and a zod schema
// lower to the library `Form` and `Field` and ordinary states, so the IR gets no new kind. The
// cases read the lowered IR: the Form's seeds and state props, each Field's rule list (the zod
// schema read as data), and the diagnostics of every form the shim refuses.

#include "shim_router_test_support.hpp"

#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

using namespace shim_test;

constexpr std::string_view kImports = "import { useForm, Controller } from \"react-hook-form\";\n"
                                      "import { zodResolver } from \"@hookform/resolvers/zod\";\n"
                                      "import { z } from \"zod\";\n"
                                      "import { useState } from \"tessera\";\n";

// A signed-up page: the schema, the hook and one form; `inputs` is the form's body.
std::string page(std::string_view schema, std::string_view options, std::string_view body,
                 std::string_view extra = {}, std::string_view handler = "() => setSaved(\"ok\")") {
    return std::string(kImports) +
           (schema.empty() ? std::string() : "const schema = " + std::string(schema) + ";\n") +
           "export function Nav({ id }: { id: string }) {\n"
           "  const [saved, setSaved] = useState<string>(\"\");\n"
           "  const { register, handleSubmit, reset, control, formState: { errors, isDirty, "
           "submitCount } } = useForm(" +
           std::string(options) +
           ");\n"
           "  const onSubmit = " +
           std::string(handler) + ";\n" + std::string(extra) +
           "  return <form onSubmit={handleSubmit(onSubmit)}>" + std::string(body) +
           "</form>;\n}\n";
}

void collect(const ir::Node& node, std::string_view component, std::vector<const ir::Node*>& out) {
    if (node.kind == ir::NodeKind::Component && node.component == component) {
        out.push_back(&node);
    }
    for (const ir::Node& child : node.children) {
        collect(child, component, out);
    }
}

std::vector<const ir::Node*> nodes_of(const ir::Component& component, std::string_view id) {
    std::vector<const ir::Node*> out;
    collect(component.root, id, out);
    return out;
}

const ir::Expr* prop(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::string text_of(const ir::Expr* expr) {
    if (expr != nullptr && expr->kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&expr->literal)) {
            return *text;
        }
    }
    return {};
}

std::vector<std::string> list_of(const ir::Expr* expr) {
    std::vector<std::string> out;
    if (expr != nullptr && expr->kind == ir::ExprKind::Array) {
        for (const ir::ExprPtr& item : expr->operands) {
            out.push_back(text_of(item.get()));
        }
    }
    return out;
}

bool has_state(const ir::Component& component, std::string_view id) {
    for (const ir::State& state : component.state) {
        if (state.id == id) {
            return true;
        }
    }
    return false;
}

const std::string kBasicSchema =
    "z.object({ name: z.string().min(2, \"Too short\"), email: z.string().email(), "
    "age: z.number().int().min(18).max(120), role: z.enum([\"a\", \"b\"]), "
    "nick: z.string().max(5).optional(), pw: z.string().min(8), again: z.string() })"
    ".refine((d) => d.pw === d.again, { path: [\"again\"], message: \"Differ\" })";

const std::string kBasicBody =
    "<input {...register(\"name\")} /><input {...register(\"email\")} />"
    "<input {...register(\"age\", { valueAsNumber: true })} /><input {...register(\"role\")} />"
    "<input {...register(\"nick\")} /><input {...register(\"pw\")} /><input "
    "{...register(\"again\")} />"
    "<button type=\"submit\">Save</button>";

// The page reads the destructured flags: a write-only state is removed by the dead-hooks pass
// (#1559), and these cases are about the states the shim creates.
const std::string kFlagsRead = "<span>{isDirty ? \"dirty\" : \"clean\"}</span><span>{submitCount > "
                               "0 ? \"sent\" : \"\"}</span>";

void test_the_form_and_its_fields_lower() {
    Lowered lowered(page(kBasicSchema,
                         "{ resolver: zodResolver(schema), defaultValues: { name: \"\", age: 0 } }",
                         kBasicBody + kFlagsRead));
    check(lowered.nav != nullptr, "the page lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    const auto forms = nodes_of(*lowered.nav, "comp::Form");
    check(forms.size() == 1, "one Form instance");
    if (forms.size() != 1) {
        return;
    }
    const std::vector<std::string> seeds = list_of(prop(*forms[0], "initial"));
    check(seeds.size() == 7 && seeds[0] == "name=" && seeds[1] == "email=" && seeds[2] == "age=0",
          "the registered fields seed the form in order, from defaultValues");
    check(forms[0]->events.count("onSubmit") == 1, "the handler is the Form's onSubmit");
    check(forms[0]->events.count("onDirty") == 1 && forms[0]->events.count("onSubmitCount") == 1,
          "the used formState flags are callback props");
    check(forms[0]->events.count("onValid") == 0, "an unused flag adds no callback");
    check(prop(*forms[0], "resetKey") != nullptr, "reset is the resetKey prop");
    const ir::Expr* validate = prop(*forms[0], "validateOnSubmit");
    check(validate != nullptr && validate->kind == ir::ExprKind::Literal,
          "react-hook-form's validate-on-submit semantics are on");
    const auto fields = nodes_of(*lowered.nav, "comp::Field");
    check(fields.size() == 7, "one Field per registered input");
    if (fields.size() != 7) {
        return;
    }
    check(text_of(prop(*fields[0], "name")) == "name", "the first Field is name");
    const std::vector<std::string> name_rules = list_of(prop(*fields[0], "validators"));
    check(name_rules == std::vector<std::string>{"minLength:2", "message:Too short"},
          "z.string().min(2, msg) is minLength plus its message");
    const std::vector<std::string> email = list_of(prop(*fields[1], "validators"));
    check(email.size() == 2 && email[0] == "pattern:?*@?*.?*", "email is the glob");
    const std::vector<std::string> age = list_of(prop(*fields[2], "validators"));
    check(age == std::vector<std::string>{"numMin:18", "numMax:120"}, "an int range is two bounds");
    check(list_of(prop(*fields[3], "validators")) == std::vector<std::string>{"oneOf:a|b"},
          "z.enum is oneOf");
    const std::vector<std::string> nick = list_of(prop(*fields[4], "validators"));
    check(nick == std::vector<std::string>{"maxLength:5", "optional"},
          "optional marks the rules to skip an empty value");
    const std::vector<std::string> again = list_of(prop(*fields[6], "validators"));
    check(again == std::vector<std::string>{"equalTo:pw", "message:Differ"},
          "the refine lands on the field its path names");
    check(has_state(*lowered.nav, "state::isDirty") &&
              has_state(*lowered.nav, "state::submitCount"),
          "the destructured flags are states of the same names");
}

void test_register_options_are_rules() {
    Lowered lowered(
        page("", "{ defaultValues: { a: \"\" } }",
             "<input {...register(\"a\", { required: \"Needed\", minLength: { value: 3, "
             "message: \"Short\" }, maxLength: 9 })} />"));
    check(lowered.nav != nullptr, "the page lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    const auto fields = nodes_of(*lowered.nav, "comp::Field");
    check(fields.size() == 1, "one Field");
    if (fields.size() == 1) {
        check(list_of(prop(*fields[0], "validators")) ==
                  std::vector<std::string>{"required", "message:Needed", "minLength:3",
                                           "message:Short", "maxLength:9"},
              "register's rules are the validators");
        check(prop(*fields[0], "required") != nullptr, "required marks the Field");
    }
}

void test_controller_becomes_a_field() {
    Lowered lowered(page("z.object({ q: z.string().min(1) })", "{ resolver: zodResolver(schema) }",
                         "<Controller name=\"q\" control={control} render={({ field }) => "
                         "<input {...field} placeholder=\"search\" />} />"));
    check(lowered.nav != nullptr, "the page lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    const auto fields = nodes_of(*lowered.nav, "comp::Field");
    check(fields.size() == 1 && text_of(prop(*fields[0], "name")) == "q",
          "a Controller is a Field of its name");
    if (fields.size() == 1) {
        check(list_of(prop(*fields[0], "validators")) == std::vector<std::string>{"required"},
              "the schema's min(1) is required");
        check(!fields[0]->children.empty(), "the widget is its child");
    }
}

void test_the_handler_reads_state_mirrors() {
    // `saved` is rendered, so the handler that writes it (and the mirror it reads) stays live.
    Lowered lowered(page("z.object({ name: z.string() })", "{ defaultValues: { name: \"x\" } }",
                         "<input {...register(\"name\")} /><span>{saved}</span>", {},
                         "(data) => setSaved(data.name)"));
    check(lowered.nav != nullptr, "the page lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(has_state(*lowered.nav, "state::tsrValue_name"),
          "data.name is a state mirror kept by the Field's onValidate");
    const auto fields = nodes_of(*lowered.nav, "comp::Field");
    check(fields.size() == 1 && fields[0]->events.count("onValidate") == 1,
          "the Field reports its value");
}

void test_unsupported_forms_are_refused_by_name() {
    const std::string input = "<input {...register(\"a\")} />";
    expect_code("setError",
                std::string(kImports) +
                    "export function Nav({ id }: { id: string }) {\n"
                    "  const { register, setError } = useForm();\n  return <View />;\n}\n",
                "TESSERA_FORMS_UNSUPPORTED");
    expect_code(
        "a formState member",
        std::string(kImports) +
            "export function Nav({ id }: { id: string }) {\n"
            "  const { formState: { touchedFields } } = useForm();\n  return <View />;\n}\n",
        "TESSERA_FORMS_UNSUPPORTED");
    expect_code("a useForm option", page("", "{ shouldUnregister: true }", input),
                "TESSERA_FORMS_UNSUPPORTED");
    expect_code("reset with a whole record",
                page("", "{}", input, "  const again = () => reset(saved);\n"),
                "TESSERA_FORMS_UNSUPPORTED");
    expect_code("reset of an unknown field",
                page("", "{}", input, "  const again = () => reset({ nope: \"b\" });\n"),
                "TESSERA_FORMS_UNSUPPORTED");
    expect_code("data as a whole", page("", "{}", input, {}, "(data) => setSaved(data)"),
                "TESSERA_FORMS_UNSUPPORTED");
    expect_code("a radio", page("", "{}", "<input type=\"radio\" {...register(\"a\")} />"),
                "TESSERA_FORMS_UNSUPPORTED");
    expect_code("a checkbox with its own value",
                page("", "{}", "<input type=\"checkbox\" checked={true} {...register(\"a\")} />"),
                "TESSERA_FORMS_UNSUPPORTED");
    expect_code("a duplicate field", page("", "{}", input + input), "TESSERA_FORMS_UNSUPPORTED");
    expect_code("errors in an attribute",
                page("", "{}", "<View className={errors.a ? \"bad\" : \"ok\"} />" + input),
                "TESSERA_FORMS_UNSUPPORTED");
    expect_code("useFieldArray",
                std::string("import { useFieldArray } from \"react-hook-form\";\n") +
                    "export function Nav({ id }: { id: string }) {\n  return <View />;\n}\n",
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("a resolver without a schema", page("", "{ resolver: zodResolver(other) }", input),
                "TESSERA_FORMS_UNSUPPORTED");
}

void test_the_error_block_is_folded_into_the_field() {
    Lowered lowered(
        page("z.object({ a: z.string().min(1) })", "{ resolver: zodResolver(schema) }",
             "<input {...register(\"a\")} />{errors.a && <Text>{errors.a.message}</Text>}"));
    check(lowered.nav != nullptr, "the page lowers with the error block");
}

void test_fractional_numbers_keep_their_bounds() {
    Lowered lowered(
        page("z.object({ price: z.number().min(0.5).lt(10), rate: z.number(), "
             "count: z.number().int().min(1.5) })",
             "{ resolver: zodResolver(schema) }",
             "<input type=\"number\" {...register(\"price\")} /><input {...register(\"rate\")} />"
             "<input {...register(\"count\")} />"));
    check(lowered.nav != nullptr, "the page lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    const auto fields = nodes_of(*lowered.nav, "comp::Field");
    check(fields.size() == 3, "three Fields");
    if (fields.size() != 3) {
        return;
    }
    check(list_of(prop(*fields[0], "validators")) ==
              std::vector<std::string>{"decMin:0.5", "decLt:10"},
          "a float range keeps its fraction and its open bound");
    check(list_of(prop(*fields[1], "validators")) == std::vector<std::string>{"decimal"},
          "a bare z.number() takes any decimal");
    check(list_of(prop(*fields[2], "validators")) == std::vector<std::string>{"numMin:2"},
          "a fractional int bound rounds inward");
}

// The page of the component-driven calls: `setValue`, `trigger`, `reset(values)`, `useWatch`,
// a checkbox (a select needs the package registry; `samples/forms-rhf` drives one).
std::string driven_page() {
    return "import { useForm, useWatch } from \"react-hook-form\";\n"
           "import { useState } from \"tessera\";\n"
           "import { Checkbox } from \"tessera-ui/Checkbox\";\n"
           "export function Nav({ id }: { id: string }) {\n"
           "  const [saved, setSaved] = useState<string>(\"\");\n"
           "  const { register, handleSubmit, reset, setValue, trigger, control } = useForm({ "
           "defaultValues: { name: \"\", agree: false } });\n"
           "  const agreed = useWatch({ control, name: \"agree\" });\n"
           "  const fill = () => { setValue(\"name\", id); trigger(); trigger(\"name\"); };\n"
           "  const clear = () => reset({ name: id });\n"
           "  return <form onSubmit={handleSubmit((data) => setSaved(data.name))}>"
           "<input {...register(\"name\")} />"
           "<input type=\"checkbox\" {...register(\"agree\", { required: true })} />"
           "<button type=\"button\" onClick={fill}>Fill</button>"
           "<button type=\"button\" onClick={clear}>Clear</button>"
           "<span>{agreed ? saved : \"\"}</span></form>;\n}\n";
}

void test_component_driven_calls_lower_to_props_and_state() {
    Lowered lowered(driven_page());
    check(lowered.nav != nullptr, "the page lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    const auto forms = nodes_of(*lowered.nav, "comp::Form");
    check(forms.size() == 1 && prop(*forms[0], "resetKey") != nullptr &&
              prop(*forms[0], "resetValues") != nullptr &&
              prop(*forms[0], "validateKey") != nullptr,
          "reset(values) and trigger() are Form props");
    const auto fields = nodes_of(*lowered.nav, "comp::Field");
    check(fields.size() == 2, "two Fields");
    if (fields.size() != 2) {
        return;
    }
    check(prop(*fields[0], "formValue") != nullptr && prop(*fields[0], "triggerKey") != nullptr,
          "setValue and trigger(name) reach the Field");
    check(prop(*fields[1], "formValue") != nullptr, "a checkbox writes through formValue");
    check(list_of(prop(*fields[1], "validators")) == std::vector<std::string>{"oneOf:true"},
          "required on a checkbox means checked");
    check(has_state(*lowered.nav, "state::tsrTrigger_name") &&
              has_state(*lowered.nav, "state::tsrFormResetValues"),
          "their states exist");
}

void test_dropped_schema_constraints_are_warned() {
    const ShimFile file(
        page("z.object({ a: z.string().trim().min(1), b: z.number().int().step(2) })",
             "{ resolver: zodResolver(schema) }",
             "<input {...register(\"a\")} /><input {...register(\"b\")} />"));
    int warnings = 0;
    for (const jsx::Diagnostic& diagnostic : file.sink.diagnostics()) {
        warnings += diagnostic.severity == jsx::Severity::Warning &&
                    diagnostic.code == "TESSERA_FORMS_SCHEMA";
    }
    check(warnings == 2, "a transform and an unknown method are each reported once");
    check(file.first_code().empty(), "a dropped constraint is not an error");
}

} // namespace

int main() {
    test_the_form_and_its_fields_lower();
    test_register_options_are_rules();
    test_controller_becomes_a_field();
    test_the_handler_reads_state_mirrors();
    test_unsupported_forms_are_refused_by_name();
    test_the_error_block_is_folded_into_the_field();
    test_fractional_numbers_keep_their_bounds();
    test_component_driven_calls_lower_to_props_and_state();
    test_dropped_schema_constraints_are_warned();
    return finish("shim_forms");
}
