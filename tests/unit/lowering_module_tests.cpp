// SPDX-License-Identifier: MIT

// Slice 9 positive coverage: module-level lowering of one or more files, component references with
// props/callback props/children, components inside conditionals and loops, recursion, and
// cross-file imports resolved by `lower_project`.

#include "lowering_module_test_util.hpp"

namespace {

using namespace lowering_module_test;

constexpr std::string_view kCard = "export function Card(props: P) {\n"
                                   "  return <View><Text>{props.title}</Text></View>;\n"
                                   "}\n";

void test_single_module_components_and_order() {
    const auto fixture =
        parse_file("ui/App.tsx", std::string(kCard) + "function App() {\n"
                                                      "  return <Card title=\"x\" count={1} />;\n"
                                                      "}\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "factory");
    check(result.has_value(), "the module lowers");
    if (!result) {
        return;
    }
    check_eq(result->name, "factory", "the module name is passed through");
    check(result->components.size() == 2, "two components");
    if (result->components.size() != 2) {
        return;
    }
    check_eq(result->components[0].name, "App", "components are sorted by name in one file");
    check_eq(result->components[1].name, "Card", "components are sorted by name in one file");
    check_eq(result->components[0].id, "comp::App", "the component id");
    const ir::Node& root = result->components[0].root;
    check_eq(std::string(ir::node_kind_name(root.kind)), "Component", "the reference node kind");
    check_eq(root.component, "comp::Card", "the referenced component id");
    check_eq(root.id, "node::1", "the reference node id");
    check_eq(expr_text(root.props.at("title").get()), "{\"kind\":\"literal\",\"value\":\"x\"}",
             "a literal prop");
    check_eq(expr_text(root.props.at("count").get()), "{\"kind\":\"literal\",\"value\":1}",
             "a numeric prop");
    const ir::Node& card_root = result->components[1].root;
    check_eq(std::string(ir::node_kind_name(card_root.kind)), "View",
             "the declared component root");
}

void test_children_forwarding() {
    const auto fixture = parse_file("ui/App.tsx", "function Card(props: P) { return <View />; }\n"
                                                  "function App() {\n"
                                                  "  return <Card><Text>hi</Text>tail</Card>;\n"
                                                  "}\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "m");
    check(result.has_value(), "children forward to the reference");
    if (!result) {
        return;
    }
    const ir::Component* app = find_component(*result, "App");
    check(app != nullptr, "App is present");
    if (app == nullptr) {
        return;
    }
    const ir::Node& root = app->root;
    check_eq(root.component, "comp::Card", "the reference");
    check(root.children.size() == 2, "the element child and the trailing text run");
    if (root.children.size() != 2) {
        return;
    }
    check_eq(std::string(ir::node_kind_name(root.children[0].kind)), "Text", "the element child");
    check_eq(expr_text(root.children[0].text.get()), "{\"kind\":\"literal\",\"value\":\"hi\"}",
             "the element child text");
    check_eq(std::string(ir::node_kind_name(root.children[1].kind)), "Text",
             "text runs become synthetic Text children of the caller tree");
    check_eq(expr_text(root.children[1].text.get()), "{\"kind\":\"literal\",\"value\":\"tail\"}",
             "the synthetic text");
}

void test_component_inside_conditional_and_loop() {
    const auto fixture = parse_file(
        "ui/App.tsx", "function Row(props: P) { return <Text>{props.label}</Text>; }\n"
                      "function App(props: P) {\n"
                      "  const [flag, setFlag] = useState(true);\n"
                      "  return <View>\n"
                      "    {flag && <Row label=\"a\" />}\n"
                      "    {props.rows.map((row) => <Row key={row.id} label={row.label} />)}\n"
                      "  </View>;\n"
                      "}\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "m");
    check(result.has_value(), "component references compose with slices 7/8");
    if (!result) {
        return;
    }
    const ir::Component* app = find_component(*result, "App");
    if (app == nullptr) {
        check(false, "App is present");
        return;
    }
    const ir::Node& root = app->root;
    check(root.children.size() == 2, "two control children");
    if (root.children.size() != 2) {
        return;
    }
    const ir::Node& guarded = root.children[0];
    check_eq(std::string(ir::node_kind_name(guarded.kind)), "Component", "the guarded reference");
    check_eq(guarded.component, "comp::Row", "the guarded reference target");
    check_eq(expr_text(guarded.condition.get()), "{\"kind\":\"ref\",\"id\":\"state::flag\"}",
             "the guard condition");
    const ir::Node& looped = root.children[1];
    check_eq(std::string(ir::node_kind_name(looped.kind)), "Component", "the loop reference");
    check(looped.loop.has_value(), "the reference carries the loop");
    if (looped.loop.has_value()) {
        check_eq(looped.loop->item, "row", "the loop item");
        check_eq(expr_text(looped.loop->source.get()), "{\"kind\":\"ref\",\"id\":\"prop::rows\"}",
                 "the loop source");
    }
}

// ADR-087 slice 6: `mount` on a conditional component reference, and `<Activity mode>`
// (React 19.2).
void test_mount_and_activity() {
    const auto fixture =
        parse_file("ui/App.tsx",
                   "function Row(props: P) { return <Text>{props.label}</Text>; }\n"
                   "function App(props: P) {\n"
                   "  const [flag, setFlag] = useState(true);\n"
                   "  return <View>\n"
                   "    {flag && <Row label=\"a\" mount=\"eager\" />}\n"
                   "    {flag && <Row label=\"b\" mount=\"idle\" />}\n"
                   "    {flag && <Row label=\"c\" mount=\"lazy\" />}\n"
                   "    {flag && <Row label=\"d\" />}\n"
                   "    <Activity mode={props.mode}><Row label=\"e\" /><Text>f</Text></Activity>\n"
                   "  </View>;\n"
                   "}\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "m");
    check(result.has_value(), "mount and Activity lower");
    if (!result) {
        return;
    }
    const ir::Component* app = find_component(*result, "App");
    if (app == nullptr || app->root.children.size() != 6) {
        check(false, "App has six children");
        return;
    }
    const auto& kids = app->root.children;
    check_eq(kids[0].mount, "eager", "mount=eager is kept");
    check_eq(kids[1].mount, "idle", "mount=idle is kept");
    check_eq(kids[2].mount, "", "mount=lazy is the default and is stored as empty");
    check_eq(kids[3].mount, "", "no mount is the default");
    const std::string visible =
        "{\"kind\":\"binary\",\"op\":\"==\",\"left\":{\"kind\":\"ref\",\"id\":\"prop::mode\"},"
        "\"right\":{\"kind\":\"literal\",\"value\":\"visible\"}}";
    check_eq(expr_text(kids[4].condition.get()), visible,
             "an Activity child shows while mode is \"visible\"");
    check_eq(expr_text(kids[5].condition.get()), visible,
             "every Activity child gets the condition");

    const auto bad = parse_file_raw(
        "ui/Bad.tsx", "function Row(props: P) { return <Text>x</Text>; }\n"
                      "function App() { return <View><Row mount=\"soon\" /></View>; }\n");
    const auto bad_source = bad->module_source();
    check(!lowering::lower_module(bad_source, "m").has_value(), "an unknown mount is rejected");
}

void test_recursive_and_mutually_recursive_components() {
    const auto fixture =
        parse_file("ui/Tree.tsx", "function Node(props: P) {\n"
                                  "  return <View>{props.depth > 0 ? <Node depth={props.depth - "
                                  "1} /> : null}</View>;\n"
                                  "}\n"
                                  "function A(props: P) { return <B />; }\n"
                                  "function B(props: P) { return <A />; }\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "m");
    check(result.has_value(),
          "a recursive component reference lowers (references are not inlined)");
    if (!result) {
        return;
    }
    const ir::Component* node = find_component(*result, "Node");
    const ir::Component* a = find_component(*result, "A");
    const ir::Component* b = find_component(*result, "B");
    check(node != nullptr && a != nullptr && b != nullptr, "all three components are present");
    if (node == nullptr || a == nullptr || b == nullptr) {
        return;
    }
    check(node->root.children.size() == 1, "the recursive reference is a conditional child");
    if (node->root.children.size() == 1) {
        const ir::Node& recursive = node->root.children[0];
        check_eq(recursive.component, "comp::Node", "the recursive reference targets itself");
        check(recursive.condition != nullptr, "the recursive reference is conditional");
    }
    check_eq(a->root.component, "comp::B", "A references B");
    check_eq(b->root.component, "comp::A", "B references A");
}

void test_component_props_events_ref_and_automation_id() {
    const auto fixture = parse_file(
        "ui/App.tsx",
        "function Card(props: P) { return <View />; }\n"
        "function App() {\n"
        "  const [count, setCount] = useState<int>(0);\n"
        "  const r = useRef<Card>(null);\n"
        "  // Note: bind::on_pick\n"
        "  const pick = (): void => { setCount(1); };\n"
        "  return <Card ref={r} automationId=\"7\" className=\"card\" id=\"c\" role=\"button\" "
        "aria-label=\"pick\" {...{ disabled: true }} onPick={pick} onTap={() => setCount(2)} />;\n"
        "}\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "m");
    check(result.has_value(), "component props, events and refs lower");
    if (!result) {
        return;
    }
    const ir::Component* app = find_component(*result, "App");
    if (app == nullptr) {
        check(false, "App is present");
        return;
    }
    const ir::Node& root = app->root;
    check_eq(root.automation_id, "7", "automationId is a node field");
    check_eq(expr_text(root.props.at("className").get()),
             "{\"kind\":\"literal\",\"value\":\"card\"}", "className is a component prop");
    check_eq(expr_text(root.props.at("id").get()), "{\"kind\":\"literal\",\"value\":\"c\"}",
             "id is a component prop");
    check_eq(expr_text(root.props.at("aria-label").get()),
             "{\"kind\":\"literal\",\"value\":\"pick\"}", "aria-* keeps its hyphens");
    check_eq(expr_text(root.props.at("disabled").get()), "{\"kind\":\"literal\",\"value\":true}",
             "an object-literal spread prop");
    check_eq(root.events.at("onPick"), "bind::on_pick", "a declared handler callback prop");
    check_eq(root.events.at("onTap"), "handler::1", "an inline zero-parameter callback prop");
    check(app->handlers.size() == 1, "one inline handler record");
    check(app->refs.size() == 1, "one ref");
    if (app->refs.size() == 1) {
        check_eq(app->refs[0].target, root.id, "the ref targets the component node");
    }
}

// Issue #1884: `{...record}` spreads a statically known record into attributes. A loop item takes
// its record type from the list source, the props parameter spreads its declared props, and a
// prop member chain walks the record table. The expanded fields lower as ordinary attributes.
void test_spread_record_attributes() {
    {
        const auto fixture = parse_file(
            "ui/App.tsx",
            "type Row = { label: string; disabled?: bool };\n"
            "function Card(props: P) { return <View />; }\n"
            "type Props = { rows: Row[] };\n"
            "function App({ rows }: Props) {\n"
            "  return <View>{rows.map((row) => <Card key={row.label} {...row} />)}</View>;\n"
            "}\n");
        const auto result = lowering::lower_module(fixture->module_source(), "m");
        check(result.has_value(), "a loop item record spread lowers: " + first_message(result));
        if (result) {
            const ir::Component* app = find_component(*result, "App");
            check(app != nullptr && app->root.children.size() == 1, "the loop template is present");
            if (app != nullptr && app->root.children.size() == 1) {
                const ir::Node& card = app->root.children[0];
                check(card.loop.has_value() && expr_text(card.loop->source.get()) ==
                                                   "{\"kind\":\"ref\",\"id\":\"prop::rows\"}",
                      "the loop source is the list prop");
                check_eq(expr_text(card.props.at("label").get()),
                         "{\"kind\":\"ref\",\"id\":\"row.label\"}",
                         "the spread field reads the loop item member");
                check_eq(expr_text(card.props.at("disabled").get()),
                         "{\"kind\":\"ref\",\"id\":\"row.disabled\"}",
                         "the optional field spreads too");
                check_eq(expr_text(card.key.get()), "{\"kind\":\"ref\",\"id\":\"row.label\"}",
                         "the written key stays");
            }
        }
    }
    {
        const auto fixture = parse_file(
            "ui/App.tsx",
            "type Row = { id: string };\n"
            "type Props = { rows: Row[] };\n"
            "function App({ rows }: Props) {\n"
            "  return <View>{rows.map((row) => <View key={row.id} {...row} />)}</View>;\n"
            "}\n");
        const auto result = lowering::lower_module(fixture->module_source(), "m");
        check(result.has_value(), "an intrinsic record spread lowers: " + first_message(result));
        if (result) {
            const ir::Component* app = find_component(*result, "App");
            check(app != nullptr && app->root.children.size() == 1, "the intrinsic template");
            if (app != nullptr && app->root.children.size() == 1) {
                const ir::Node& view = app->root.children[0];
                check_eq(expr_text(view.props.at("id").get()),
                         "{\"kind\":\"ref\",\"id\":\"row.id\"}",
                         "the intrinsic prop comes from the record field");
            }
        }
    }
    {
        const auto fixture = parse_file(
            "ui/App.tsx", "type CardProps = { title: string; count: int };\n"
                          "function Card(props: P) { return <View />; }\n"
                          "function App(props: CardProps) { return <Card {...props} />; }\n");
        const auto result = lowering::lower_module(fixture->module_source(), "m");
        check(result.has_value(), "a props parameter spread lowers: " + first_message(result));
        if (result) {
            const ir::Component* app = find_component(*result, "App");
            check(app != nullptr, "App is present");
            if (app != nullptr) {
                check_eq(expr_text(app->root.props.at("title").get()),
                         "{\"kind\":\"ref\",\"id\":\"prop::title\"}",
                         "a declared prop spreads by name");
                check_eq(expr_text(app->root.props.at("count").get()),
                         "{\"kind\":\"ref\",\"id\":\"prop::count\"}",
                         "the second declared prop spreads");
            }
        }
    }
    {
        const auto fixture = parse_file(
            "ui/App.tsx", "type Row = { label: string };\n"
                          "type AppProps = { row: Row };\n"
                          "function Card(props: P) { return <View />; }\n"
                          "function App(props: AppProps) { return <Card {...props.row} />; }\n");
        const auto result = lowering::lower_module(fixture->module_source(), "m");
        check(result.has_value(), "a props member record spread lowers: " + first_message(result));
        if (result) {
            const ir::Component* app = find_component(*result, "App");
            check(app != nullptr, "App is present");
            if (app != nullptr) {
                check_eq(expr_text(app->root.props.at("label").get()),
                         "{\"kind\":\"ref\",\"id\":\"prop::row.label\"}",
                         "the spread field walks the record prop");
            }
        }
    }
}

void test_component_as_error_boundary_fallback() {
    const auto fixture = parse_file(
        "ui/App.tsx", "function Card(props: P) { return <View />; }\n"
                      "function App() {\n"
                      "  return <ErrorBoundary fallback={<Card />}><View /></ErrorBoundary>;\n"
                      "}\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "m");
    check(result.has_value(), "a component reference is a valid fallback element");
    if (!result) {
        return;
    }
    const ir::Component* app = find_component(*result, "App");
    if (app == nullptr) {
        check(false, "App is present");
        return;
    }
    check(app->root.fallback != nullptr, "the fallback exists");
    if (app->root.fallback != nullptr) {
        check_eq(std::string(ir::node_kind_name(app->root.fallback->kind)), "Component",
                 "the fallback is a component reference");
        check_eq(app->root.fallback->component, "comp::Card", "the fallback target");
    }
}

void test_project_imports_and_ordering() {
    auto card = parse_file(
        "ui/Card.tsx", "export type Row = { id: int };\n"
                       "export function Card(props: P) { return <Text>{props.label}</Text>; }\n");
    auto app =
        parse_file("ui/App.tsx", "import { Card } from \"./Card\";\n"
                                 "import { Row } from \"./Card\";\n"
                                 "export function App() { return <Card label=\"hi\" />; }\n");
    auto shell = parse_file("ui/shell/Main.tsx", "import { App } from \"../App\";\n"
                                                 "export function Main() { return <App />; }\n");
    Project project;
    project.add(std::move(shell));
    project.add(std::move(app));
    project.add(std::move(card));
    const auto result = project.lower("factory");
    check(result.has_value(), "a multi-file project lowers");
    if (!result) {
        return;
    }
    check(result->components.size() == 3, "three components");
    if (result->components.size() != 3) {
        return;
    }
    // ir-v1 section 11: source path, then name. "ui/App.tsx" < "ui/Card.tsx" < "ui/shell/Main.tsx".
    check_eq(result->components[0].name, "App", "the first component is App");
    check_eq(result->components[1].name, "Card", "the second component is Card");
    check_eq(result->components[2].name, "Main", "the third component is Main");
    check_eq(result->components[0].root.component, "comp::Card", "the imported reference");
    check_eq(result->components[2].root.component, "comp::App", "the parent-directory import");
}

// Section 3.4 / react-compat Q14: a component's `{children}` lowers to one Slot node, and the
// caller's child nodes become the Component node's children. One child, several children, a nested
// component and an empty list are all covered here.
void test_children_slot_lowering() {
    const auto fixture = parse_file(
        "ui/App.tsx", "function Card({ children }: CardProps) {\n"
                      "  return <View className=\"card\"><Text>head</Text>{children}</View>;\n"
                      "}\n"
                      "function Row() { return <Text>row</Text>; }\n"
                      "function App() {\n"
                      "  return <Card><Text>one</Text><View><Row /></View></Card>;\n"
                      "}\n"
                      "function Alone() { return <Card />; }\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "m");
    check(result.has_value(), "component children lower into the slot");
    if (!result) {
        check(false, std::string("lowering error: ") + first_message(result));
        return;
    }
    const ir::Component* card = find_component(*result, "Card");
    const ir::Component* app = find_component(*result, "App");
    const ir::Component* alone = find_component(*result, "Alone");
    check(card != nullptr && app != nullptr && alone != nullptr, "all components are present");
    if (card == nullptr || app == nullptr || alone == nullptr) {
        return;
    }

    // The declaration: one `children` prop of the slot type.
    check(card->props.size() == 1, "Card declares one prop");
    if (card->props.size() == 1) {
        check_eq(card->props[0].name, "children", "the slot prop name");
        check_eq(card->props[0].type, "children", "the slot prop type");
        check(!card->props[0].default_value, "the slot prop has no default");
    }

    // The callee places the slot once, in source order.
    check(card->root.children.size() == 2, "Card root has the text and the slot");
    if (card->root.children.size() == 2) {
        check_eq(std::string(ir::node_kind_name(card->root.children[0].kind)), "Text",
                 "the static child");
        check_eq(std::string(ir::node_kind_name(card->root.children[1].kind)), "Slot",
                 "`{children}` is the Slot node");
        check_eq(card->root.children[1].id, "node::3", "the Slot takes its pre-order id");
        check(!card->root.children[1].source.file.empty(), "the Slot keeps its source span");
    }

    // The caller's children become the Component node's children, in the caller's pre-order.
    check(app->root.children.size() == 2, "App passes two children");
    if (app->root.children.size() == 2) {
        check_eq(std::string(ir::node_kind_name(app->root.children[0].kind)), "Text",
                 "the first child stays in the caller tree");
        check_eq(std::string(ir::node_kind_name(app->root.children[1].kind)), "View",
                 "the second child is the wrapper");
        if (app->root.children[1].children.size() == 1) {
            const ir::Node& nested = app->root.children[1].children[0];
            check_eq(std::string(ir::node_kind_name(nested.kind)), "Component",
                     "a nested component lowers inside slot content");
            check_eq(nested.component, "comp::Row", "the nested reference target");
        } else {
            check(false, "the wrapper holds the nested component");
        }
    }

    // An empty child list is a valid instantiation.
    check_eq(std::string(ir::node_kind_name(alone->root.kind)), "Component",
             "the empty instantiation is a reference node");
    check(alone->root.children.empty(), "no children means no slot content");

    // The writer exposes the new kind.
    check(describe_component(*card).find("\"kind\": \"Slot\"") != std::string::npos,
          "the Slot is written by the IR writer");
}

void test_module_source_preconditions() {
    const auto fixture = parse_file("ui/App.tsx", "function App() { return <View />; }\n");
    lowering::ModuleSource broken = fixture->module_source();
    broken.analysis = nullptr;
    const auto result = lowering::lower_module(broken, "m");
    check(!result.has_value(), "a source without its analysis is rejected");
    check_eq(first_code(result), "TESSERA_IR_MALFORMED", "the code");
}

} // namespace

int main() {
    test_single_module_components_and_order();
    test_children_forwarding();
    test_children_slot_lowering();
    test_component_inside_conditional_and_loop();
    test_mount_and_activity();
    test_recursive_and_mutually_recursive_components();
    test_component_props_events_ref_and_automation_id();
    test_spread_record_attributes();
    test_component_as_error_boundary_fallback();
    test_project_imports_and_ordering();
    test_module_source_preconditions();
    return finish("lowering module tests");
}
