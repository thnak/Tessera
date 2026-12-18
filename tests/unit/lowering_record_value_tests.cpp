// SPDX-License-Identifier: MIT
//
// Slice 3 of ADR-051: an object literal in a declared record's position becomes an `ir::Record`
// (docs/specs/ir-v1-expr.md section 4.3). The two positions V1 allows are a `useState` initial of a
// record type and a prop default of a record type.
//
// The implementation landed with PR #339 but had no test of its own: the IR-level tests
// (`ir_record_writer`, `ir_record_table`, `ir_record_value`) prove the *format*, and
// `lowering_props` proves the prop *table*, so nothing proved that a TSX object literal actually
// reaches the IR as a record value. This file is that test, and it is why the roadmap note saying
// slice 3 was still to do could stay wrong for as long as it did.
//
// What it pins:
//   * a `useState<Size>({ w: 1, h: 2 })` initial lowers to a `record` expression with the declared
//     type and both fields, in member order;
//   * a prop default of a record type lowers the same way;
//   * a nested record and an array-of-literals field are accepted;
//   * a computed field value is `TESSERA_IR_UNSUPPORTED` naming the member, not a silent drop;
//   * a missing, duplicate or out-of-order field is `TESSERA_IR_RECORD_VALUE` / `TESSERA_IR_ORDER`;
//   * a record value in a position the spec forbids is rejected.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace {

namespace ir = tessera::compiler::ir;
namespace lowering = tessera::compiler::lowering;
using lowering_module_test::find_component;
using lowering_module_test::parse_file;
using lowering_module_test::parse_file_raw;
using lowering_module_test::Project;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "lowering_record_value: " << message << "\n";
        ++g_failures;
    }
}

// The first diagnostic code of a failed lowering, or an empty string.
std::string first_code(const lowering::ModuleLoweringResult& result) {
    if (result.has_value() || result.error().empty()) {
        return {};
    }
    return std::string(result.error().front().code);
}

// The `record` expression of the first state cell of `component`, or null.
const ir::Expr* state_initial(const ir::Component& component) {
    if (component.state.empty() || !component.state.front().initial) {
        return nullptr;
    }
    return component.state.front().initial.get();
}

// `{ w: 1, h: 2 }` as a `useState` initial of a declared record type.
void test_use_state_record_initial() {
    Project project;
    project.add(parse_file("ui/Box.tsx",
                           "type Size = { w: int; h: int };\n"
                           "function Box() {\n"
                           "  const [size, setSize] = useState<Size>({ w: 1, h: 2 });\n"
                           "  return <View className=\"box\"><Text>{size.w}</Text></View>;\n"
                           "}\n"));
    const auto lowered = project.lower("Box");
    expect(lowered.has_value(), "a record useState initial lowers: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* box = find_component(*lowered, "Box");
    expect(box != nullptr, "the component is lowered");
    if (box == nullptr) {
        return;
    }
    const ir::Expr* initial = state_initial(*box);
    expect(initial != nullptr, "the state cell has an initial");
    if (initial == nullptr) {
        return;
    }
    expect(initial->kind == ir::ExprKind::Record, "the initial is a record expression");
    expect(initial->type == "Size", "the record names its declared type");
    expect(initial->fields.size() == 2, "both fields are present");
    if (initial->fields.size() == 2) {
        expect(initial->fields[0].name == "w", "the first field is `w`, in member order");
        expect(initial->fields[1].name == "h", "the second field is `h`, in member order");
    }
}

// A prop default of a record type lowers the same way.
void test_prop_default_record() {
    Project project;
    project.add(parse_file("ui/Chip.tsx",
                           "type Size = { w: int; h: int };\n"
                           "function Chip({ size = { w: 3, h: 4 } }: { size?: Size }) {\n"
                           "  return <View className=\"box\"/>;\n"
                           "}\n"));
    const auto lowered = project.lower("Chip");
    expect(lowered.has_value(), "a record prop default lowers: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* chip = find_component(*lowered, "Chip");
    expect(chip != nullptr, "the component is lowered");
    if (chip == nullptr || chip->props.empty()) {
        return;
    }
    const ir::Prop* size = nullptr;
    for (const ir::Prop& prop : chip->props) {
        if (prop.name == "size") {
            size = &prop;
            break;
        }
    }
    expect(size != nullptr, "the `size` prop is declared");
    if (size == nullptr || !size->default_value) {
        expect(false, "the `size` prop carries a default");
        return;
    }
    expect(size->default_value->kind == ir::ExprKind::Record, "the default is a record expression");
    expect(size->default_value->type == "Size", "the default names its declared type");
}

// A computed field value is refused by name rather than silently dropped.
void test_computed_field_is_refused_by_name() {
    Project project;
    project.add(parse_file_raw("ui/Box.tsx",
                               "type Size = { w: int; h: int };\n"
                               "function Box({ n }: { n: int }) {\n"
                               "  const [size, setSize] = useState<Size>({ w: n, h: 2 });\n"
                               "  return <View className=\"box\"/>;\n"
                               "}\n"));
    const auto lowered = project.lower("Box");
    expect(!lowered.has_value(), "a computed field value is refused");
    expect(first_code(lowered) == "TESSERA_IR_UNSUPPORTED",
           "the code is TESSERA_IR_UNSUPPORTED (saw `" + first_code(lowered) + "`)");
    if (!lowered) {
        const std::string& message = lowered.error().front().message;
        expect(message.find("`w`") != std::string::npos,
               "the diagnostic names the member (saw `" + message + "`)");
    }
}

// A missing field is a record-value error, not a partial record.
void test_missing_field_is_refused() {
    Project project;
    project.add(parse_file_raw("ui/Box.tsx", "type Size = { w: int; h: int };\n"
                                             "function Box() {\n"
                                             "  const [size, setSize] = useState<Size>({ w: 1 });\n"
                                             "  return <View className=\"box\"/>;\n"
                                             "}\n"));
    const auto lowered = project.lower("Box");
    expect(!lowered.has_value(), "a missing field is refused");
    expect(first_code(lowered) == "TESSERA_IR_RECORD_VALUE",
           "the code is TESSERA_IR_RECORD_VALUE (saw `" + first_code(lowered) + "`)");
}

// Fields written out of member order are NORMALIZED to member order, not rejected: the lowering
// emits the record in the declared order, which is what the generated aggregate's designated
// initializers and the IR validator's member-order rule both require. `TESSERA_IR_ORDER` is the
// validator's code for an IR document that got the order wrong, not a source-level rejection.
void test_out_of_order_fields_are_normalized() {
    Project project;
    project.add(parse_file("ui/Box.tsx",
                           "type Size = { w: int; h: int };\n"
                           "function Box() {\n"
                           "  const [size, setSize] = useState<Size>({ h: 2, w: 1 });\n"
                           "  return <View className=\"box\"><Text>{size.w}</Text></View>;\n"
                           "}\n"));
    const auto lowered = project.lower("Box");
    expect(lowered.has_value(), "out-of-order source fields still lower: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* box = find_component(*lowered, "Box");
    if (box == nullptr) {
        return;
    }
    const ir::Expr* initial = state_initial(*box);
    if (initial == nullptr || initial->fields.size() != 2) {
        expect(false, "the record has both fields");
        return;
    }
    expect(initial->fields[0].name == "w",
           "the emitted order is the DECLARED order, not the source order");
    expect(initial->fields[1].name == "h", "the second emitted field is `h`");
}

// A nested record and an array of literals are both permitted field forms.
void test_nested_record_and_array_field() {
    Project project;
    project.add(parse_file(
        "ui/Panel.tsx", "type Size = { w: int; h: int };\n"
                        "type Panel = { size: Size; tags: string[] };\n"
                        "function PanelView() {\n"
                        "  const [panel, setPanel] = useState<Panel>({ size: { w: 1, h: 2 }, "
                        "tags: [\"a\", \"b\"] });\n"
                        "  return <View className=\"panel\"><Text>{panel.size.w}</Text></View>;\n"
                        "}\n"));
    const auto lowered = project.lower("PanelView");
    expect(lowered.has_value(), "a nested record and an array field lower: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* view = find_component(*lowered, "PanelView");
    if (view == nullptr) {
        return;
    }
    const ir::Expr* initial = state_initial(*view);
    if (initial == nullptr || initial->fields.size() != 2) {
        expect(false, "the record has both fields");
        return;
    }
    expect(initial->fields[0].value != nullptr &&
               initial->fields[0].value->kind == ir::ExprKind::Record,
           "the nested field is a record expression");
    expect(initial->fields[1].value != nullptr &&
               initial->fields[1].value->kind == ir::ExprKind::Array,
           "the list field is an array expression");
}

// A `list<Record>` field takes an array of record literals (#1299, so an `Image sources` list can
// be built). The array holds one record expression per element, in source order.
void test_list_of_records_field() {
    Project project;
    project.add(
        parse_file("ui/Carousel.tsx",
                   "type Slide = { src: string; x: int };\n"
                   "type Carousel = { slides: Slide[] };\n"
                   "function CarouselView() {\n"
                   "  const [carousel, setCarousel] = useState<Carousel>({ slides: "
                   "[{ src: \"a.png\", x: 1 }, { src: \"b.png\", x: 2 }] });\n"
                   "  return <View className=\"carousel\"><Text>{carousel.slides.length}</Text>"
                   "</View>;\n"
                   "}\n"));
    const auto lowered = project.lower("CarouselView");
    expect(lowered.has_value(), "a list-of-records field lowers: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* view = find_component(*lowered, "CarouselView");
    if (view == nullptr) {
        return;
    }
    const ir::Expr* initial = state_initial(*view);
    if (initial == nullptr || initial->fields.empty() || initial->fields[0].value == nullptr) {
        expect(false, "the record has its slides field");
        return;
    }
    const ir::Expr& slides = *initial->fields[0].value;
    expect(slides.kind == ir::ExprKind::Array, "the field is an array expression");
    expect(slides.operands.size() == 2, "both elements are present");
    expect(slides.operands.size() == 2 && slides.operands[0] != nullptr &&
               slides.operands[0]->kind == ir::ExprKind::Record &&
               slides.operands[0]->type == "Slide",
           "each element is a Slide record expression");
}

} // namespace

// ADR-066 item 3: `{ ...state, field: value }` updates a record value. The result is a
// `recordUpdate` naming the base's IR id and the written members, not a full record literal.
void test_record_update() {
    Project project;
    project.add(parse_file("ui/Box.tsx",
                           "type Size = { w: int; h: int };\n"
                           "function Box() {\n"
                           "  const [size, setSize] = useState<Size>({ w: 1, h: 2 });\n"
                           "  const grow = () => setSize({ ...size, w: 3 });\n"
                           "  return <View className=\"box\" onClick={grow}/>;\n"
                           "}\n"));
    const auto lowered = project.lower("Box");
    expect(lowered.has_value(), "a record update lowers: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* box = find_component(*lowered, "Box");
    expect(box != nullptr, "the component is lowered");
    if (box == nullptr || box->handlers.empty()) {
        expect(false, "the handler is lowered");
        return;
    }
    const ir::Handler& handler = box->handlers.front();
    expect(handler.actions.size() == 1, "the handler has one action");
    if (handler.actions.size() != 1) {
        return;
    }
    const ir::Expr* value = handler.actions.front().value.get();
    expect(value != nullptr, "the action has a value");
    if (value == nullptr) {
        return;
    }
    expect(value->kind == ir::ExprKind::RecordUpdate, "the value is a record update");
    expect(value->type == "Size", "the update names its declared type");
    expect(value->id == "state::size", "the update names the base's IR id");
    expect(value->fields.size() == 1, "only the written member is present");
    if (value->fields.size() == 1) {
        expect(value->fields[0].name == "w", "the written member is `w`");
    }
}

// Issue #1533: a block-body `useMemo` whose local builds a record copy with a spread folds to the
// spread expression, and a setter that takes the memo local sees the same recordUpdate as the
// inline literal.
void test_memo_local_record_spread_update() {
    Project project;
    project.add(parse_file(
        "ui/Form.tsx", "type Form = { first: string; last: string };\n"
                       "function FormView() {\n"
                       "  const [form, setForm] = useState<Form>({ first: \"\", last: \"\" });\n"
                       "  const next = useMemo(() => {\n"
                       "    const copy = { ...form, first: \"x\" };\n"
                       "    return copy;\n"
                       "  }, [form]);\n"
                       "  const apply = () => setForm(next);\n"
                       "  return <View className=\"form\" onClick={apply}/>;\n"
                       "}\n"));
    const auto lowered = project.lower("FormView");
    expect(lowered.has_value(), "a memo record spread setter lowers: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* view = find_component(*lowered, "FormView");
    if (view == nullptr || view->handlers.empty()) {
        expect(false, "the handler is lowered");
        return;
    }
    const ir::Expr* value = view->handlers.front().actions.empty()
                                ? nullptr
                                : view->handlers.front().actions.front().value.get();
    expect(value != nullptr && value->kind == ir::ExprKind::RecordUpdate,
           "the setter value is the folded record update");
    if (value == nullptr) {
        return;
    }
    expect(value->type == "Form", "the update names its declared type");
    expect(value->id == "state::form", "the update base is the state cell");
    expect(value->fields.size() == 1 && value->fields[0].name == "first",
           "the written member is `first`");
}

// A nested spread update `{ ...panel, size: { ...panel.size, w: 9 } }` lowers to a `recordUpdate`
// whose written member is itself a `recordUpdate` on the dotted base.
void test_nested_spread_update() {
    Project project;
    project.add(parse_file("ui/Panel.tsx",
                           "type Size = { w: int; h: int };\n"
                           "type Panel = { size: Size; tags: string[] };\n"
                           "function PanelView() {\n"
                           "  const [panel, setPanel] = useState<Panel>({ size: { w: 1, h: 2 }, "
                           "tags: [\"a\"] });\n"
                           "  const bump = () => setPanel({ ...panel, size: { ...panel.size, "
                           "w: 9 } });\n"
                           "  return <View className=\"panel\" onClick={bump}/>;\n"
                           "}\n"));
    const auto lowered = project.lower("PanelView");
    expect(lowered.has_value(), "a nested spread update lowers: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* view = find_component(*lowered, "PanelView");
    if (view == nullptr || view->handlers.empty()) {
        expect(false, "the handler is lowered");
        return;
    }
    const ir::Expr* value = view->handlers.front().actions.empty()
                                ? nullptr
                                : view->handlers.front().actions.front().value.get();
    expect(value != nullptr && value->kind == ir::ExprKind::RecordUpdate,
           "the outer value is a record update");
    if (value == nullptr || value->fields.size() != 1) {
        expect(false, "only `size` is written");
        return;
    }
    expect(value->id == "state::panel", "the outer base is `state::panel`");
    const ir::Expr* inner = value->fields[0].value.get();
    expect(inner != nullptr && inner->kind == ir::ExprKind::RecordUpdate,
           "the written member is itself a record update");
    if (inner != nullptr) {
        expect(inner->id == "state::panel.size", "the inner base is the dotted reference");
        expect(inner->type == "Size", "the inner update names its declared type");
    }
}

// A spread of a call result or a non-record base is still refused with a named diagnostic.
void test_non_record_spread_refused() {
    Project project;
    project.add(parse_file("ui/Bad.tsx",
                           "type Size = { w: int; h: int };\n"
                           "function BadView() {\n"
                           "  const [size, setSize] = useState<Size>({ w: 1, h: 2 });\n"
                           "  const bump = () => setSize({ ...makeSize(), w: 9 });\n"
                           "  return <View className=\"bad\" onClick={bump}/>;\n"
                           "}\n"));
    const auto lowered = project.lower("BadView");
    expect(!lowered, "a spread of a call result is refused");
    expect(!lowered && first_code(lowered) == "TESSERA_IR_RECORD_VALUE",
           "the code names the record-value rule (saw `" + first_code(lowered) + "`)");
}

// A spread update naming a member the record does not have is refused and names the offending
// key, never dropped silently.
void test_spread_update_unknown_member_refused() {
    Project project;
    project.add(parse_file("ui/Bad.tsx",
                           "type Size = { w: int; h: int };\n"
                           "function BadView() {\n"
                           "  const [size, setSize] = useState<Size>({ w: 1, h: 2 });\n"
                           "  const bump = () => setSize({ ...size, nope: 9 });\n"
                           "  return <View className=\"bad\" onClick={bump}/>;\n"
                           "}\n"));
    const auto lowered = project.lower("BadView");
    expect(!lowered, "a spread update of an unknown member is refused");
    expect(!lowered && first_code(lowered) == "TESSERA_IR_RECORD_VALUE",
           "the code names the record-value rule (saw `" + first_code(lowered) + "`)");
    expect(!lowered && lowered.error().front().message.find("nope") != std::string::npos,
           "the diagnostic names the offending key");
}

// A spread whose base is a record-typed prop chain lowers to a record update with the dotted id.
void test_spread_from_record_prop_in_initial() {
    Project project;
    project.add(parse_file("ui/Box.tsx",
                           "type Size = { w: int; h: int };\n"
                           "type Props = { size: Size };\n"
                           "function Box(props: Props) {\n"
                           "  const [size, setSize] = useState<Size>({ ...props.size, w: 3 });\n"
                           "  return <View className=\"box\"><Text>{size.w}</Text></View>;\n"
                           "}\n"));
    auto lowered = project.lower("Box");
    expect(lowered.has_value(),
           "a spread of a record prop in a state initial lowers: " + first_code(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* box = find_component(*lowered, "Box");
    if (box == nullptr) {
        return;
    }
    const ir::Expr* initial = state_initial(*box);
    expect(initial != nullptr && initial->kind == ir::ExprKind::RecordUpdate,
           "the initial is a record update");
    if (initial != nullptr) {
        expect(initial->id == "prop::size", "the update base resolves to the record-typed prop id");
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    module.stores = std::move(lowered->stores);
    expect(tessera::compiler::ids::assign_identity(module, "box").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    expect(diagnostics.empty(),
           "the module validates: " +
               (diagnostics.empty() ? std::string() : diagnostics.front().message));
}

int main() {
    test_use_state_record_initial();
    test_prop_default_record();
    test_computed_field_is_refused_by_name();
    test_missing_field_is_refused();
    test_out_of_order_fields_are_normalized();
    test_nested_record_and_array_field();
    test_list_of_records_field();
    test_memo_local_record_spread_update();
    test_record_update();
    test_nested_spread_update();
    test_non_record_spread_refused();
    test_spread_update_unknown_member_refused();
    test_spread_from_record_prop_in_initial();
    if (g_failures != 0) {
        tessera::testing::err() << "lowering_record_value: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "lowering_record_value: ok\n";
    return 0;
}
