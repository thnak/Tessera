// SPDX-License-Identifier: MIT
//
// The react-hook-form codemod (ADR-107 follow-up, forms-and-validation-v1.md section 10.4):
// `codemod_forms` rewrites a TSX file into the explicit Form/Field code the shim lowers to. The
// decisive check is not the text but the round trip: the codemod's output, compiled WITHOUT any
// react-hook-form import, lowers to the same Form and Field IR as the original compiled through
// the shim. Comments and the unrelated code around the form survive byte for byte.

#include "shim_router_test_support.hpp"
#include "tessera/compiler/jsx/forms_codemod.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

using namespace shim_test;

constexpr std::string_view kSource = R"TSX(import { useForm, Controller } from "react-hook-form";
import { zodResolver } from "@hookform/resolvers/zod";
import { z } from "zod";
import { useState } from "tessera";

// Keep this comment: the codemod edits spans, it does not reprint the file.
const schema = z.object({
  name: z.string().min(2, "Too short"),
  age: z.number().int().min(18),
  q: z.string().optional(),
});

export function Nav({ id }: { id: string }) {
  const [saved, setSaved] = useState<string>("");
  const {
    register,
    handleSubmit,
    reset,
    control,
    formState: { errors, isDirty },
  } = useForm({
    resolver: zodResolver(schema),
    defaultValues: { name: "", age: 0 },
  });
  const onSubmit = (data) => {
    setSaved(data.name);
    reset();
  };
  return (
    <form className="signup" onSubmit={handleSubmit(onSubmit)}>
      <input {...register("name")} placeholder="Name" />
      {errors.name && <Text>{errors.name.message}</Text>}
      <input {...register("age", { valueAsNumber: true })} />
      <Controller name="q" control={control} render={({ field }) => <input {...field} />} />
      <Text>{isDirty ? "dirty" : "clean"}</Text>
      <button type="submit">Save</button>
    </form>
  );
}
)TSX";

struct Facts {
    std::vector<std::string> seeds;
    std::vector<std::string> fields; // name + validators
    bool ok = false;
};

std::string text_of(const ir::Expr* expr) {
    if (expr != nullptr && expr->kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&expr->literal)) {
            return *text;
        }
    }
    return {};
}

void gather(const ir::Node& node, Facts& facts) {
    if (node.kind == ir::NodeKind::Component && node.component == "comp::Form") {
        if (const auto found = node.props.find("initial"); found != node.props.end()) {
            for (const ir::ExprPtr& item : found->second->operands) {
                facts.seeds.push_back(text_of(item.get()));
            }
        }
    }
    if (node.kind == ir::NodeKind::Component && node.component == "comp::Field") {
        std::string line = text_of(node.props.at("name").get());
        if (const auto found = node.props.find("validators"); found != node.props.end()) {
            for (const ir::ExprPtr& item : found->second->operands) {
                line += "|" + text_of(item.get());
            }
        }
        facts.fields.push_back(line);
    }
    for (const ir::Node& child : node.children) {
        gather(child, facts);
    }
}

Facts facts_of(const std::string& source) {
    Facts facts;
    const ShimFile file(source);
    if (!file.parsed.ok() || !file.first_code().empty()) {
        tessera::testing::err() << "FAIL: the source does not compile: " << file.first_code()
                                << "\n";
        return facts;
    }
    const std::vector<lowering::ModuleSource> sources{file.module_source()};
    const auto result = lowering::lower_project(sources, "nav");
    if (!result) {
        tessera::testing::err() << "FAIL: " << first_message(result) << "\n";
        return facts;
    }
    if (const ir::Component* nav = find_component(*result, "Nav")) {
        gather(nav->root, facts);
        facts.ok = true;
    }
    return facts;
}

bool contains(const std::string& text, std::string_view piece) {
    return text.find(piece) != std::string::npos;
}

void test_the_codemod_output_is_the_explicit_form() {
    const jsx::FormsCodemodResult result = jsx::codemod_forms(kSource);
    check(result.ok(), "the codemod accepts the file");
    check(result.changed, "and rewrites it");
    const std::string& text = result.text;
    check(!contains(text, "react-hook-form") && !contains(text, "zod") &&
              !contains(text, "useForm") && !contains(text, "register("),
          "no react-hook-form or zod remains");
    check(contains(text, "// Keep this comment"), "comments survive");
    check(contains(text, "import { Field } from \"tessera-ui/Field\";") &&
              contains(text, "import { Form } from \"tessera-ui/Form\";"),
          "the library imports are added");
    check(contains(text, "<Form initial={[\"name=\", \"age=0\", \"q=\"]} validateOnSubmit"),
          "the Form carries the seeds");
    check(contains(text,
                   "<Field name=\"name\" validators={[\"minLength:2\", \"message:Too short\"]}"),
          "a field carries the zod rules");
    check(contains(text, "<View className=\"signup\">") && contains(text, "</View></Form>"),
          "the other form attributes move to a View");
    check(contains(text, "setTsrFormResetKey(tsrFormResetKey + 1)"), "reset() is the reset key");
    check(contains(text, "setSaved(tsrValue_name)") && contains(text, "const onSubmit = () =>"),
          "the handler reads the mirror and drops its parameter");
    check(!contains(text, "errors.name"), "the error block is gone");
    check(contains(text, "const [isDirty, setTsrForm_isDirty] = useState<boolean>(false);"),
          "the flag is a state of the same name");
}

void test_the_output_lowers_to_the_same_ir_as_the_shim() {
    const jsx::FormsCodemodResult result = jsx::codemod_forms(kSource);
    const Facts shim = facts_of(std::string(kSource));
    const Facts codemod = facts_of(result.text);
    check(shim.ok && codemod.ok, "both lower");
    check(!shim.fields.empty() && shim.seeds == codemod.seeds, "the same seeds");
    check(shim.fields == codemod.fields, "the same fields and rules");
}

// #1532: the component-driven calls rewrite to explicit state the compiler accepts again.
void test_component_driven_calls_round_trip() {
    const std::string source =
        "import { useForm, useWatch } from \"react-hook-form\";\n"
        "import { useState } from \"tessera\";\n"
        "import { Checkbox } from \"tessera-ui/Checkbox\";\n"
        "export function Nav({ id }: { id: string }) {\n"
        "  const [saved, setSaved] = useState<string>(\"\");\n"
        "  const { register, handleSubmit, reset, setValue, trigger, control } = useForm({ "
        "defaultValues: { name: \"\", agree: false } });\n"
        "  const agreed = useWatch({ control, name: \"agree\" });\n"
        "  const fill = () => { setValue(\"name\", id); trigger(); trigger(\"name\"); };\n"
        "  const clear = () => reset({ name: id });\n"
        "  return <form onSubmit={handleSubmit(() => setSaved(id))}>"
        "<button type=\"button\" onClick={fill}>Fill</button>"
        "<input {...register(\"name\")} /><input type=\"checkbox\" {...register(\"agree\")} />"
        "<button type=\"button\" onClick={clear}>Clear</button>"
        "<span>{agreed ? saved : \"\"}</span></form>;\n}\n";
    const jsx::FormsCodemodResult result = jsx::codemod_forms(source);
    check(result.ok() && result.changed, "the codemod accepts setValue, trigger and useWatch");
    const std::string& text = result.text;
    check(!contains(text, "react-hook-form") && !contains(text, "useWatch") &&
              !contains(text, "useForm") && !contains(text, "register("),
          "no react-hook-form remains");
    check(contains(text, "formValue={") && contains(text, "resetValues={") &&
              contains(text, "validateKey={") && contains(text, "triggerKey={"),
          "the calls become component props");
    const Facts shim = facts_of(source);
    const Facts codemod = facts_of(text);
    check(shim.ok && codemod.ok, "both lower");
    check(shim.fields == codemod.fields && shim.seeds == codemod.seeds, "the same fields");
}

void test_a_file_without_forms_is_untouched() {
    const std::string plain =
        "import { useState } from \"tessera\";\nexport function A() { return <View />; }\n";
    const jsx::FormsCodemodResult result = jsx::codemod_forms(plain);
    check(result.ok() && !result.changed && result.text == plain, "nothing to do, nothing written");
}

void test_an_unsupported_form_is_refused_and_not_rewritten() {
    const std::string source = "import { useForm } from \"react-hook-form\";\n"
                               "export function A() {\n  const { register, setError } = "
                               "useForm();\n  return <View />;\n}\n";
    const jsx::FormsCodemodResult result = jsx::codemod_forms(source);
    check(!result.ok(), "setError is refused");
    check(result.text == source && !result.changed, "and the file is left as it was");
    check(!result.diagnostics.empty() &&
              result.diagnostics.front().code == "TESSERA_FORMS_UNSUPPORTED",
          "with the shim's diagnostic");
}

} // namespace

int main() {
    test_the_codemod_output_is_the_explicit_form();
    test_the_output_lowers_to_the_same_ir_as_the_shim();
    test_component_driven_calls_round_trip();
    test_a_file_without_forms_is_untouched();
    test_an_unsupported_form_is_refused_and_not_rewritten();
    return finish("forms_codemod");
}
