// SPDX-License-Identifier: MIT

// Event-typed callback props (#1728, docs/specs/component-model-v1.md section 3): a prop declared
// `(e: PointerEvent) => void` lowers to the payload-record prop type, a parent binds it with an
// annotated arrow whose parameter carries that record, a child forwards it from its own event
// handler, and a callback prop is handed on to a child component reference. Every mismatch stays
// a named diagnostic.

#include "lowering_module_test_util.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;

lowering::ModuleLoweringResult lower_source(std::string_view text,
                                            std::unique_ptr<FileFixture>& keep) {
    keep = parse_file("ui/Pad.tsx", std::string(text));
    return lowering::lower_module(keep->module_source(), "event_callback");
}

constexpr std::string_view kGood =
    "import { useState } from \"tessera\";\n"
    "type PadProps = { onPaint: (e: PointerEvent) => void; onKey: (e: KeyEvent) => void };\n"
    "export function Pad({ onPaint, onKey }: PadProps) {\n"
    "  return (\n"
    "    <View>\n"
    "      <Button onPointerMove={(e) => onPaint(e)}>paint</Button>\n"
    "      <Button onKeyDown={onKey}>key</Button>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "export function Host() {\n"
    "  const [x, setX] = useState<float>(0);\n"
    "  const [pid, setPid] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Pad onPaint={(e: PointerEvent) => { setX(e.x); setPid(e.pointerId); }}\n"
    "           onKey={(e: KeyEvent) => setX(e.key === \"a\" ? 1 : 0)} />\n"
    "      <Text>{x}</Text>\n"
    "      <Text>{pid}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "type MidProps = { onPaint: (e: PointerEvent) => void };\n"
    "export function Mid({ onPaint }: MidProps) {\n"
    "  return <Pad onPaint={onPaint} />;\n"
    "}\n";

void test_accepts() {
    std::unique_ptr<FileFixture> keep;
    auto result = lower_source(kGood, keep);
    check(result.has_value(), "event callback props lower: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* pad = find_component(*result, "Pad");
    check(pad != nullptr, "Pad lowers");
    if (pad != nullptr) {
        std::string types;
        for (const ir::Prop& prop : pad->props) {
            types += prop.name + ":" + prop.type + ";";
        }
        check(types.find("onPaint:PointerEvent;") != std::string::npos &&
                  types.find("onKey:KeyEvent;") != std::string::npos,
              "the prop types are the payload records: " + types);
        check(pad->handlers.size() == 2, "one handler per forwarded event");
        if (pad->handlers.size() == 2) {
            const ir::Handler& paint = pad->handlers[0];
            check(paint.params.size() == 1 && paint.params[0].type == "PointerEvent" &&
                      paint.actions.size() == 1 &&
                      paint.actions[0].kind == ir::ActionKind::CallProp &&
                      paint.actions[0].target == "prop::onPaint" &&
                      paint.actions[0].value != nullptr,
                  "the pointer handler passes its payload to the callback prop");
            const ir::Handler& key = pad->handlers[1];
            check(key.params.size() == 1 && key.params[0].type == "KeyEvent" &&
                      key.actions.size() == 1 && key.actions[0].kind == ir::ActionKind::CallProp,
                  "the named callback prop is the key handler's payload");
        }
    }
    const ir::Component* host = find_component(*result, "Host");
    check(host != nullptr && host->handlers.size() == 2, "the parent has two handlers");
    if (host != nullptr && host->handlers.size() == 2) {
        check(host->handlers[0].params.size() == 1 &&
                  host->handlers[0].params[0].type == "PointerEvent",
              "the parent's annotated arrow carries the PointerEvent record");
        check(host->handlers[1].params.size() == 1 &&
                  host->handlers[1].params[0].type == "KeyEvent",
              "the parent's annotated arrow carries the KeyEvent record");
        check(host->handlers[0].actions.size() == 2,
              "the parent handler reads e.x and e.pointerId from the payload");
    }
    const ir::Component* mid = find_component(*result, "Mid");
    check(mid != nullptr && mid->handlers.size() == 1 && mid->handlers[0].params.size() == 1 &&
              mid->handlers[0].params[0].type == "PointerEvent" &&
              mid->handlers[0].actions[0].kind == ir::ActionKind::CallProp &&
              mid->handlers[0].actions[0].target == "prop::onPaint",
          "an event callback prop is handed on to a child component reference");
}

void expect_rejected(std::string_view source, std::string_view what,
                     std::string_view code = "TESSERA_IR_UNSUPPORTED") {
    std::unique_ptr<FileFixture> keep;
    const auto result = lower_source(source, keep);
    check(!result.has_value(), std::string(what) + " is rejected");
    if (!result) {
        check(first_code(result) == code,
              std::string(what) + " is " + std::string(code) + ", got " + first_code(result));
    }
}

void test_rejections() {
    const std::string pad = "type P = { onPaint: (e: PointerEvent) => void };\n"
                            "export function Pad({ onPaint }: P) { return <Button "
                            "onPointerMove={(e) => onPaint(e)}>x</Button>; }\n";
    expect_rejected(pad + "export function H() { return <Pad onPaint={(a, b) => {}} />; }\n",
                    "more unannotated parameters than the callee's prop has");
    {
        std::unique_ptr<FileFixture> inferred_keep;
        const auto inferred = lower_source(
            pad + "export function H() { return <Pad onPaint={(e) => {}} />; }\n", inferred_keep);
        const ir::Component* host = inferred ? find_component(*inferred, "H") : nullptr;
        check(host != nullptr && host->handlers.size() == 1 &&
                  host->handlers[0].params.size() == 1 &&
                  host->handlers[0].params[0].type == "PointerEvent",
              "an un-annotated parameter takes the callee's payload record");
    }
    expect_rejected(pad + "export function H() { return <Pad onPaint={(e: Item) => {}} />; }\n",
                    "a parameter that is neither a scalar nor a payload record");
    {
        // A scalar annotation lowers (the callee's prop types are unknown here); codegen rejects
        // it against the record-typed prop when the binding is emitted (emit_props).
        std::unique_ptr<FileFixture> scalar_keep;
        const auto scalar_result =
            lower_source(pad + "export function H() { return <Pad onPaint={(e: int) => {}} />; }\n",
                         scalar_keep);
        check(scalar_result.has_value(),
              "a scalar annotation still lowers here: " + first_message(scalar_result));
    }
    expect_rejected("type P = { onPaint: (e: PointerEvent) => void };\n"
                    "export function Pad({ onPaint }: P) { return <Button onPointerMove={() => "
                    "onPaint()}>x</Button>; }\n",
                    "an event callback called without its payload");
    expect_rejected("type P = { onPaint: (e: PointerEvent) => void };\n"
                    "export function Pad({ onPaint }: P) { return <Button onPointerMove={(e) => "
                    "onPaint(e.x)}>x</Button>; }\n",
                    "an event callback passed a field instead of the whole payload");
    expect_rejected("type P = { onPaint: (e: PointerEvent) => void };\n"
                    "export function Pad({ onPaint }: P) { return <Button onKeyDown={(e) => "
                    "onPaint(e)}>x</Button>; }\n",
                    "an event callback passed a payload of another record");
}

} // namespace

int main() {
    test_accepts();
    test_rejections();
    return finish("lowering_event_callback");
}
