// SPDX-License-Identifier: MIT

// `useReducer` lowering (ADR-066 item 4): one state cell whose dispatch table maps each action
// `type` literal to the handler its case became, and `dispatch({ type: "x" })` as a `Dispatch`
// action naming the cell and the literal.
//
// This uses the module-level API rather than the single-component one because a reducer state is a
// *record*, and the record type table is what gives it an IR type and a generated struct; the
// single-component entry point has no table, so it can only report the type as unknown.

#include "lowering_module_test_util.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_module_test;

// The corpus fixture's module, with the component body and cases a test states. `returned` is what
// the component returns; the default is a bare element.
std::string
module_with(std::string_view cases, std::string_view body, std::string_view returned = "<View/>",
            std::string_view types =
                "type CounterState = { count: int };\n"
                "type CounterAction = { type: \"increment\" } | { type: \"reset\" };\n") {
    return std::string(types) +
           "function reduce(state: CounterState, action: CounterAction): CounterState {\n"
           "  switch (action.type) {\n" +
           std::string(cases) +
           "  }\n"
           "}\n"
           "function A() {\n" +
           std::string(body) + "  return " + std::string(returned) + ";\n}\n";
}

constexpr std::string_view kCases = "    case \"increment\":\n"
                                    "      return { count: state.count + 1 };\n"
                                    "    case \"reset\":\n"
                                    "      return { count: 0 };\n";

// A lowered one-file project, or nothing with the first error in `out_error`.
std::optional<lowering::LoweredModule> lower_module(const std::string& source,
                                                    std::string& out_error) {
    Project project;
    project.add(parse_file_raw("ui/Counter.tsx", source));
    lowering::ModuleLoweringResult lowered = project.lower("counter");
    if (!lowered) {
        out_error = lowered.error().empty() ? std::string()
                                            : std::string(lowered.error().front().code) + " | " +
                                                  std::string(lowered.error().front().message);
        return std::nullopt;
    }
    return std::move(*lowered);
}

// The `A` component of a lowered module, or null.
const ir::Component* component_of(const lowering::LoweredModule& module) {
    return find_component(module, "A");
}

void test_state_cell_and_handlers() {
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(
        module_with(kCases, "  const [state, dispatch] = useReducer(reduce, { count: 0 });\n"),
        error);
    check(lowered.has_value(), "the reducer lowers: " + error);
    if (!lowered) {
        return;
    }
    const ir::Component* component = component_of(*lowered);
    check(component != nullptr, "the component is lowered");
    if (component == nullptr) {
        return;
    }
    check(component->state.size() == 1, "one state cell");
    if (component->state.size() == 1) {
        const ir::State& cell = component->state.front();
        check_eq(cell.id, "state::state", "the cell's id");
        check_eq(cell.type, "CounterState", "the cell's type is the state record");
        check(cell.initial != nullptr && cell.initial->kind == ir::ExprKind::Record,
              "the initial value is a record");
    }
    check(component->handlers.size() == 2, "one handler per case");
}

void test_dispatch_table_keys() {
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(
        module_with(kCases, "  const [state, dispatch] = useReducer(reduce, { count: 0 });\n"),
        error);
    check(lowered.has_value(), "the reducer lowers: " + error);
    if (!lowered) {
        return;
    }
    const ir::Component* component = component_of(*lowered);
    if (component == nullptr || component->state.size() != 1) {
        check(false, "one state cell to read a dispatch table from");
        return;
    }
    const std::vector<ir::DispatchCase>& table = component->state.front().dispatch;
    check(table.size() == 2, "one dispatch entry per case");
    if (table.size() == 2) {
        check_eq(table[0].action, "increment", "the first case's key");
        check_eq(table[1].action, "reset", "the second case's key");
        check(table[0].handler != table[1].handler, "each case gets its own handler");
    }
}

// A case body reads the cell it writes, so `{ count: state.count + 1 }` is a record whose one
// computed field names the reducer's parameter, a local of the action that holds the pending state.
void test_case_body_reads_the_cell() {
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(
        module_with(kCases, "  const [state, dispatch] = useReducer(reduce, { count: 0 });\n"),
        error);
    check(lowered.has_value(), "the reducer lowers: " + error);
    if (!lowered) {
        return;
    }
    const ir::Component* component = component_of(*lowered);
    if (component == nullptr || component->handlers.empty()) {
        check(false, "a handler to read a case body from");
        return;
    }
    const ir::Handler& first = component->handlers.front();
    check(first.actions.size() == 1, "the first case is one action");
    if (first.actions.size() != 1) {
        return;
    }
    const ir::Action& action = first.actions.front();
    check(action.kind == ir::ActionKind::Set, "the action sets the state cell");
    check_eq(action.target, "state::state", "the action targets the cell");
    check(action.value != nullptr && action.value->kind == ir::ExprKind::Record,
          "the value is a record");
    if (action.value == nullptr || action.value->kind != ir::ExprKind::Record ||
        action.value->fields.empty() || !action.value->fields.front().value) {
        return;
    }
    const ir::Expr& field = *action.value->fields.front().value;
    check(field.kind == ir::ExprKind::Binary, "the field is a computed value");
    if (field.kind != ir::ExprKind::Binary || field.operands.size() != 2 || !field.operands[0] ||
        field.operands[0]->kind != ir::ExprKind::Ref) {
        check(false, "the computed value's left operand is a ref");
        return;
    }
    check_eq(action.item, "state",
             "the case reads the pending state through the reducer's parameter");
    check_eq(field.operands[0]->id, "state.count", "the ref names the parameter's field");
}

void test_dispatch_call_lowers_to_the_action() {
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(
        module_with(kCases, "  const [state, dispatch] = useReducer(reduce, { count: 0 });\n",
                    "(<View onClick={() => dispatch({ type: \"increment\" })}/>)"),
        error);
    check(lowered.has_value(), "a dispatch handler lowers: " + error);
    if (!lowered) {
        return;
    }
    const ir::Component* component = component_of(*lowered);
    if (component == nullptr) {
        check(false, "the component is lowered");
        return;
    }
    check(component->handlers.size() == 3, "the arrow becomes a third handler");
    if (component->handlers.size() != 3) {
        return;
    }
    const ir::Handler& arrow = component->handlers.back();
    check(arrow.actions.size() == 1, "the arrow has one action");
    if (arrow.actions.size() != 1) {
        return;
    }
    const ir::Action& action = arrow.actions.front();
    check(action.kind == ir::ActionKind::Dispatch, "the action is a dispatch");
    check_eq(action.target, "state::state", "the dispatch names the cell");
    check_eq(action.action, "increment", "the dispatch names the type literal");
}

// The first computed ref of a handler's set record (`{ count: s.count + 1 }`), or null.
const ir::Expr* first_computed_ref(const ir::Component& component, std::size_t handler_index) {
    if (handler_index >= component.handlers.size()) {
        return nullptr;
    }
    const ir::Handler& handler = component.handlers[handler_index];
    if (handler.actions.size() != 1 || !handler.actions.front().value ||
        handler.actions.front().value->kind != ir::ExprKind::Record ||
        handler.actions.front().value->fields.empty()) {
        return nullptr;
    }
    const ir::Expr& field = *handler.actions.front().value->fields.front().value;
    if (!field.operands.empty() && field.operands[0] &&
        field.operands[0]->kind == ir::ExprKind::Ref) {
        return field.operands[0].get();
    }
    return &field;
}

void test_parameter_spelling_is_bound_by_identity() {
    // Helper parameter `s`, component binding `state`: the case body reads `s.count`, which must
    // land on the cell's field by identity, or lowering produced an unresolved name.
    const std::string source =
        "type CounterState = { count: int };\n"
        "type CounterAction = { type: \"increment\" } | { type: \"reset\" };\n"
        "function reduce(s: CounterState, action: CounterAction): CounterState {\n"
        "  switch (action.type) {\n"
        "    case \"increment\":\n"
        "      return { count: s.count + 1 };\n"
        "    case \"reset\":\n"
        "      return { count: 0 };\n"
        "  }\n"
        "}\n"
        "function A() {\n"
        "  const [state, dispatch] = useReducer(reduce, { count: 0 });\n"
        "  return <View/>;\n"
        "}\n";
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(source, error);
    check(lowered.has_value(), "a mismatched parameter spelling lowers: " + error);
    if (!lowered) {
        return;
    }
    const ir::Component* component = component_of(*lowered);
    if (component == nullptr || component->handlers.empty()) {
        check(false, "the case handler is lowered");
        return;
    }
    const ir::Expr* ref = first_computed_ref(*component, 0);
    check(ref != nullptr, "the case field is a computed ref");
    if (ref != nullptr) {
        check_eq(ref->id, "s.count", "the ref names the reducer parameter's field");
    }
}

void test_two_reducers_bind_their_own_parameters() {
    // Both helpers mismatch their bindings (`state` vs `sa`, `state` vs `sb` with different record
    // fields). Each case body must read its OWN cell; a shared resolver would conflate them.
    const std::string source = "type SA = { a: int };\n"
                               "type AA = { type: \"inc\" } | { type: \"noop\" };\n"
                               "function reduceA(saParam: SA, action: AA): SA {\n"
                               "  switch (action.type) {\n"
                               "    case \"inc\":\n"
                               "      return { a: saParam.a + 1 };\n"
                               "    case \"noop\":\n"
                               "      return { a: saParam.a };\n"
                               "  }\n"
                               "}\n"
                               "type SB = { b: int };\n"
                               "type AB = { type: \"inc\" } | { type: \"noop\" };\n"
                               "function reduceB(sbParam: SB, action: AB): SB {\n"
                               "  switch (action.type) {\n"
                               "    case \"inc\":\n"
                               "      return { b: sbParam.b + 1 };\n"
                               "    case \"noop\":\n"
                               "      return { b: sbParam.b };\n"
                               "  }\n"
                               "}\n"
                               "function A() {\n"
                               "  const [sa, dispatchA] = useReducer(reduceA, { a: 0 });\n"
                               "  const [sb, dispatchB] = useReducer(reduceB, { b: 0 });\n"
                               "  return <View/>;\n"
                               "}\n";
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(source, error);
    check(lowered.has_value(), "two mismatched reducers lower: " + error);
    if (!lowered) {
        return;
    }
    const ir::Component* component = component_of(*lowered);
    if (component == nullptr || component->handlers.size() < 4) {
        check(false, "four case handlers are lowered");
        return;
    }
    const ir::Expr* ref_a = first_computed_ref(*component, 0);
    const ir::Expr* ref_b = first_computed_ref(*component, 2);
    check(ref_a != nullptr, "reducer A's first case reads a ref");
    check(ref_b != nullptr, "reducer B's first case reads a ref");
    if (ref_a != nullptr) {
        check_eq(ref_a->id, "saParam.a", "reducer A's case reads its own parameter");
        check_eq(component->handlers[0].actions.front().target, "state::sa", "and sets its cell");
    }
    if (ref_b != nullptr) {
        check_eq(ref_b->id, "sbParam.b", "reducer B's case reads its own parameter");
        check_eq(component->handlers[2].actions.front().target, "state::sb", "and sets its cell");
    }
}

void test_parameter_shadows_a_same_named_state_cell() {
    // The collision that silently produced wrong code: a `useState` binding `form` and a helper
    // whose parameter is also `form`. The case body must read the reducer cell, never
    // `state::form`.
    const std::string source =
        "type FormState = { count: int };\n"
        "type CounterState = { count: int };\n"
        "type CounterAction = { type: \"increment\" } | { type: \"reset\" };\n"
        "function reduce(form: CounterState, action: CounterAction): CounterState {\n"
        "  switch (action.type) {\n"
        "    case \"increment\":\n"
        "      return { count: form.count + 1 };\n"
        "    case \"reset\":\n"
        "      return { count: 0 };\n"
        "  }\n"
        "}\n"
        "function A() {\n"
        "  const [form, setForm] = useState<FormState>({ count: 100 });\n"
        "  const [state, dispatch] = useReducer(reduce, { count: 0 });\n"
        "  return <View/>;\n"
        "}\n";
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(source, error);
    check(lowered.has_value(), "the collision fixture lowers: " + error);
    if (!lowered) {
        return;
    }
    const ir::Component* component = component_of(*lowered);
    if (component == nullptr || component->handlers.empty()) {
        check(false, "the case handler is lowered");
        return;
    }
    const ir::Expr* ref = first_computed_ref(*component, 0);
    check(ref != nullptr, "the case field is a computed ref");
    if (ref != nullptr) {
        check_eq(ref->id, "form.count",
                 "the case reads the reducer's parameter, not the colliding useState cell");
    }
}

void test_spread_case_with_computed_field() {
    // `{...state, count: state.count + 1}` in a case body is a record update whose field is
    // computed from the cell it updates; it previously failed on the literal path.
    const std::string source =
        "type CounterState = { count: int; label: string };\n"
        "type CounterAction = { type: \"increment\" } | { type: \"reset\" };\n"
        "function reduce(state: CounterState, action: CounterAction): CounterState {\n"
        "  switch (action.type) {\n"
        "    case \"increment\":\n"
        "      return { ...state, count: state.count + 1 };\n"
        "    case \"reset\":\n"
        "      return { count: 0, label: \"start\" };\n"
        "  }\n"
        "}\n"
        "function A() {\n"
        "  const [state, dispatch] = useReducer(reduce, { count: 0, label: \"start\" });\n"
        "  return <View/>;\n"
        "}\n";
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(source, error);
    check(lowered.has_value(), "a spread case with a computed field lowers: " + error);
    if (!lowered) {
        return;
    }
    const ir::Component* component = component_of(*lowered);
    if (component == nullptr || component->handlers.empty()) {
        check(false, "the spread case handler is lowered");
        return;
    }
    const ir::Action& action = component->handlers.front().actions.front();
    check(action.value != nullptr && action.value->kind == ir::ExprKind::RecordUpdate,
          "the case value is a record update");
    if (action.value == nullptr || action.value->kind != ir::ExprKind::RecordUpdate) {
        return;
    }
    check_eq(action.value->id, "state", "the update names the reducer's parameter as its base");
    check(action.value->fields.size() == 1, "only the written member is present");
    if (action.value->fields.size() == 1 && action.value->fields[0].value) {
        const ir::Expr& field = *action.value->fields[0].value;
        check(field.kind == ir::ExprKind::Binary && !field.operands.empty() && field.operands[0] &&
                  field.operands[0]->kind == ir::ExprKind::Ref,
              "the computed field reads a ref");
        if (field.kind == ir::ExprKind::Binary && !field.operands.empty() && field.operands[0] &&
            field.operands[0]->kind == ir::ExprKind::Ref) {
            check_eq(field.operands[0]->id, "state.count",
                     "the computed field reads the parameter's count");
        }
    }
}

void test_a_payload_dispatch_is_refused() {
    // The dispatch table is keyed by the `type` literal, so a payload has nowhere to go.
    std::string error;
    const std::optional<lowering::LoweredModule> lowered = lower_module(
        module_with(kCases, "  const [state, dispatch] = useReducer(reduce, { count: 0 });\n",
                    "(<View onClick={() => dispatch({ type: \"increment\", by: 2 })}/>)"),
        error);
    check(!lowered.has_value(), "a payload dispatch produces no IR");
    check(error.find("TESSERA_REACT_REDUCER_FORM") != std::string::npos,
          "the code is the form error (saw `" + error + "`)");
}

} // namespace

int main() {
    test_state_cell_and_handlers();
    test_dispatch_table_keys();
    test_case_body_reads_the_cell();
    test_dispatch_call_lowers_to_the_action();
    test_parameter_spelling_is_bound_by_identity();
    test_two_reducers_bind_their_own_parameters();
    test_parameter_shadows_a_same_named_state_cell();
    test_spread_case_with_computed_field();
    test_a_payload_dispatch_is_refused();
    return finish("lowering reducer tests");
}
