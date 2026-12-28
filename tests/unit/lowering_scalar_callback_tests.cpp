// SPDX-License-Identifier: MIT

// Scalar callback props (#1069, docs/specs/component-model-v1.md section 3): `(value: int) => void`
// lowers to the prop type `callback<int>`, a call takes a pure expression, a component reference
// binds it with an annotated arrow, and every mismatch is a named diagnostic.

#include "lowering_module_test_util.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;

lowering::ModuleLoweringResult lower_source(std::string_view text,
                                            std::unique_ptr<FileFixture>& keep) {
    keep = parse_file("ui/Range.tsx", std::string(text));
    return lowering::lower_module(keep->module_source(), "scalar");
}

constexpr std::string_view kGood =
    "import { useState } from \"tessera\";\n"
    "type StepProps = { value?: int; ratio?: float; onChange?: (value: int) => void;\n"
    "                   onRatio?: (r: float) => void; onFlag?: (on: bool) => void };\n"
    "export function Step({ value = 0, onChange, onRatio, onFlag }: StepProps) {\n"
    "  return (\n"
    "    <Button onClick={() => { onChange(clamp(value + 1, 0, 9)); onRatio(value);\n"
    "                              onFlag(value > 3); }}>go</Button>\n"
    "  );\n"
    "}\n"
    "type WrapProps = { onChange?: (value: int) => void };\n"
    "export function Wrap({ onChange }: WrapProps) {\n"
    "  return <Step onChange={onChange} />;\n"
    "}\n"
    "export function Host() {\n"
    "  const [count, setCount] = useState<int>(0);\n"
    "  return <Step value={count} onChange={(v: int) => setCount(v)} />;\n"
    "}\n";

void test_accepts() {
    std::unique_ptr<FileFixture> keep;
    auto result = lower_source(kGood, keep);
    check(result.has_value(), "scalar callbacks lower: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* step = find_component(*result, "Step");
    check(step != nullptr, "Step lowers");
    if (step != nullptr) {
        std::string types;
        for (const ir::Prop& prop : step->props) {
            types += prop.name + ":" + prop.type + ";";
        }
        check(types.find("onChange:callback<int>;") != std::string::npos &&
                  types.find("onRatio:callback<float>;") != std::string::npos &&
                  types.find("onFlag:callback<bool>;") != std::string::npos,
              "the prop types are callback<T>: " + types);
        check(!step->handlers.empty() && step->handlers[0].actions.size() == 3 &&
                  step->handlers[0].actions[0].kind == ir::ActionKind::CallProp &&
                  step->handlers[0].actions[0].value != nullptr,
              "each call is a callProp action with an argument expression");
    }
    const ir::Component* host = find_component(*result, "Host");
    check(host != nullptr && host->handlers.size() == 1 && host->handlers[0].params.size() == 1 &&
              host->handlers[0].params[0].type == "int",
          "the caller's typed arrow is a handler with one int parameter");
    const ir::Component* wrap = find_component(*result, "Wrap");
    check(wrap != nullptr && wrap->handlers.size() == 1 && wrap->handlers[0].params.size() == 1 &&
              wrap->handlers[0].actions[0].kind == ir::ActionKind::CallProp,
          "a scalar callback prop is handed on to a component reference");
}

// #1091: a string payload is a scalar callback like the others.
void test_string_payload() {
    std::unique_ptr<FileFixture> keep;
    const auto result =
        lower_source("type S = { onLogin: (user: string) => void };\n"
                     "export function Login({ onLogin }: S) { return <Button onClick={() => "
                     "onLogin(\"a\")}>x</Button>; }\n",
                     keep);
    check(result.has_value(), "a string callback lowers: " + first_message(result));
    if (result) {
        const ir::Component* login = find_component(*result, "Login");
        check(login != nullptr && !login->props.empty() &&
                  login->props[0].type == "callback<string>",
              "the prop type is callback<string>");
    }
}

void expect_rejected(std::string_view source, std::string_view what) {
    std::unique_ptr<FileFixture> keep;
    const auto result = lower_source(source, keep);
    check(!result.has_value(), std::string(what) + " is rejected");
    if (!result) {
        check(first_code(result) == "TESSERA_IR_UNSUPPORTED",
              std::string(what) + " is TESSERA_IR_UNSUPPORTED, got " + first_code(result));
    }
}

void test_rejections() {
    const std::string step = "type S = { onChange?: (value: int) => void };\n"
                             "export function Step({ onChange }: S) { return <Button onClick={() "
                             "=> onChange(1)}>x</Button>; }\n";
    expect_rejected(step + "export function H() { return <Step onChange={(v) => {}} />; }\n",
                    "an unannotated parameter on a component reference");
    expect_rejected(step + "export function H() { return <Step onChange={(v: Item) => {}} />; }\n",
                    "a parameter that is neither a scalar nor a payload record");
    expect_rejected("type S = { onChange?: (value: int) => void };\n"
                    "export function Step({ onChange }: S) { return <Button onClick={() => "
                    "onChange()}>x</Button>; }\n",
                    "a scalar callback called without its argument");
    expect_rejected(
        "type S = { onChange?: (value: int) => void };\n"
        "export function Step({ onChange }: S) { return <Button onClick={onChange}>x</Button>; }\n",
        "a scalar callback as the handler of an intrinsic event");
    // Issue #1705: the callback check walks the branches of a conditional call, so a scalar
    // callback called with no argument in an arm is rejected like a sequential call.
    expect_rejected(
        "type S = { onChange?: (value: int) => void };\n"
        "export function Step({ onChange }: S) { return <Button onClick={() => true ? onChange() "
        ": onChange(1)}>x</Button>; }\n",
        "a scalar callback called without its argument in a ternary arm");
}

} // namespace

int main() {
    test_accepts();
    test_string_payload();
    test_rejections();
    return finish("lowering_scalar_callback");
}
