// SPDX-License-Identifier: MIT

// Named and indexed slots through the front end (ADR-131, docs/specs/ir-v1-slots.md): the React
// spellings lower to `element`/`list<element>` props, `{name}` and `{list[i]}` to named and
// indexed `Slot` nodes, JSX attribute values to slot content with a presence prop, and an own slot
// passed on to a forwarded Slot. The lowered fixture validates and generates; every rejected form
// reports `TESSERA_IR_SLOT`.

#include "lowering_module_test_util.hpp"
#include "slots_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

const ir::Prop* prop(const ir::Component& component, std::string_view name) {
    for (const ir::Prop& entry : component.props) {
        if (entry.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

const ir::Node* find_slot(const ir::Node& node, std::string_view name) {
    if (node.kind == ir::NodeKind::Slot && node.name == name) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_slot(child, name)) {
            return found;
        }
    }
    return nullptr;
}

const ir::Node* find_instance(const ir::Node& node, std::string_view component) {
    if (node.kind == ir::NodeKind::Component && node.component == component) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_instance(child, component)) {
            return found;
        }
    }
    return nullptr;
}

std::size_t count_slot(const ir::Node& instance, std::string_view name) {
    std::size_t count = 0;
    for (const ir::Node& child : instance.children) {
        count += child.slot == name ? 1 : 0;
    }
    return count;
}

// A ref id, a bool literal or `!` of a ref, which is every presence form a test needs.
std::string short_text(const ir::Expr* expr) {
    if (expr == nullptr) {
        return "<none>";
    }
    if (expr->kind == ir::ExprKind::Ref) {
        return expr->id;
    }
    if (expr->kind == ir::ExprKind::Unary && !expr->operands.empty()) {
        return expr->op + short_text(expr->operands[0].get());
    }
    if (const bool* flag = std::get_if<bool>(&expr->literal);
        expr->kind == ir::ExprKind::Literal && flag != nullptr) {
        return *flag ? "true" : "false";
    }
    return "<expr>";
}

std::string presence(const ir::Node& instance, const std::string& name) {
    const auto found = instance.props.find(name);
    return found == instance.props.end() ? std::string("<none>") : short_text(found->second.get());
}

void test_fixture() {
    Project project;
    project.add(parse_file("ui/Shell.tsx", slots_fixture::kShell));
    project.add(parse_file("ui/Switcher.tsx", slots_fixture::kSwitcher));
    project.add(parse_file("ui/Wrap.tsx", slots_fixture::kWrap));
    project.add(parse_file("ui/Page.tsx", slots_fixture::kPage));
    auto result = project.lower("slots");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* shell = find_component(*result, "Shell");
    const ir::Component* switcher = find_component(*result, "Switcher");
    const ir::Component* wrap = find_component(*result, "Wrap");
    const ir::Component* page = find_component(*result, "Page");
    check(shell && switcher && wrap && page, "all four components lower");
    if (!shell || !switcher || !wrap || !page) {
        return;
    }
    check(prop(*shell, "header") && prop(*shell, "header")->type == "element" &&
              prop(*shell, "footer") && prop(*shell, "footer")->type == "element",
          "ReactNode and React.ReactNode are named slots");
    check(prop(*switcher, "panels") && prop(*switcher, "panels")->type == "list<element>",
          "ReactNode[] is an indexed slot");
    check(prop(*wrap, "children") && prop(*wrap, "children")->type == "children",
          "children?: ReactNode is the children slot");
    check(find_slot(shell->root, "header") && find_slot(shell->root, "footer") &&
              find_slot(shell->root, ""),
          "{header}, {footer} and {children} are Slots");
    const ir::Node* indexed = find_slot(switcher->root, "panels");
    check(indexed && indexed->slot_index && short_text(indexed->slot_index.get()) == "prop::active",
          "{panels[active]} is an indexed Slot");
    const ir::Node* forward = find_slot(wrap->root, "title");
    check(forward && forward->slot == "header", "header={title} forwards the own slot");
    const ir::Node* inner = find_instance(wrap->root, "comp::Shell");
    check(inner && presence(*inner, "header") == "prop::title", "the forward passes presence");

    const ir::Node* filled = find_instance(page->root, "comp::Shell");
    check(filled && count_slot(*filled, "header") == 1 && count_slot(*filled, "footer") == 2 &&
              count_slot(*filled, "") == 1,
          "named content is slot children of the instance");
    if (filled) {
        check(presence(*filled, "header") == "state::showHeader", "&& content's presence");
        check(presence(*filled, "footer") == "true", "a two-branch ternary is always present");
        check(filled->children[0].condition != nullptr, "the && branch keeps its condition");
    }
    const ir::Node* list = find_instance(page->root, "comp::Switcher");
    check(list && count_slot(*list, "panels") == 3 && list->props.count("panels") == 0,
          "an element array is three entries and no value prop");

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "slots-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the fixture validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    check(codegen::generate(module, {}, std::nullopt).has_value(), "the fixture generates");
}

// One file with `Card` (the callee) and `App` (the caller).
std::optional<lowering::LoweredModule> lower_one(std::string_view source) {
    const auto fixture = parse_file("ui/App.tsx", std::string(source));
    auto result = lowering::lower_module(fixture->module_source(), "m");
    if (!result) {
        check(false, "lowers: " + first_message(result));
        return std::nullopt;
    }
    return std::move(*result);
}

constexpr std::string_view kCard = "type P = { title?: JSX.Element; side?: React.ReactElement | "
                                   "null; children?: React.ReactNode };\n"
                                   "function Card({ title, side, children }: P) {\n"
                                   "  return <View>{title}{side}{children}</View>;\n"
                                   "}\n";

void test_caller_forms() {
    const auto fragment =
        lower_one(std::string(kCard) + "function App({ on }: { on: bool }) {\n"
                                       "  return <Card title={<><Text>a</Text><Text>b</Text></>}\n"
                                       "    side={on ? null : <Text>s</Text>} />;\n"
                                       "}\n");
    if (fragment) {
        const ir::Component* card = find_component(*fragment, "Card");
        check(card && prop(*card, "side") && prop(*card, "side")->type == "element",
              "JSX.Element, React.ReactElement | null are named slots");
        const ir::Component* app = find_component(*fragment, "App");
        const ir::Node* node = app ? find_instance(app->root, "comp::Card") : nullptr;
        check(node && count_slot(*node, "title") == 2, "a fragment is two entries of one slot");
        check(node && presence(*node, "side") == "!prop::on", "c ? null : X is present when !c");
    }
    const auto absent = lower_one(
        std::string(kCard) + "function App() { return <Card title={null} side={false} />; }\n");
    if (absent) {
        const ir::Component* app = find_component(*absent, "App");
        const ir::Node* node = app ? find_instance(app->root, "comp::Card") : nullptr;
        check(node && node->children.empty() && node->props.empty(),
              "null and false pass no content and no presence");
    }
    const auto forwarded =
        lower_one(std::string(kCard) + "function App({ children }: { children: Children }) {\n"
                                       "  return <Card><View>{children}</View></Card>;\n"
                                       "}\n");
    check(forwarded.has_value(), "a Slot nested in slot content forwards");
}

void test_rejections() {
    const auto reject = [](std::string_view what, std::string_view source) {
        const auto fixture = parse_file("ui/App.tsx", std::string(source));
        const auto result = lowering::lower_module(fixture->module_source(), "m");
        check(!result.has_value(), std::string(what) + " is rejected");
        check_eq(first_code(result), std::string("TESSERA_IR_SLOT"), std::string(what) + " code");
    };
    reject("a default on a slot prop",
           "function C({ header = 1 }: { header?: ReactNode }) { return <View />; }\n");
    reject("an element list placed whole",
           "function C({ items }: { items: ReactNode[] }) { return <View>{items}</View>; }\n");
    reject("a named slot placed twice",
           "function C({ h }: { h?: ReactNode }) { return <View>{h}{h}</View>; }\n");
    reject("a named slot in a loop template",
           "function C({ h }: { h?: ReactNode }) {\n"
           "  const [rows, setRows] = useState<int[]>([]);\n"
           "  return <View>{rows.map((r) => <View key={r}>{h}</View>)}</View>;\n"
           "}\n");
    reject("a fragment entry of an element list",
           "function C({ items, at }: { items: ReactNode[]; at: int }) {\n"
           "  return <View>{items[at]}</View>;\n"
           "}\n"
           "function App() { return <C at={0} items={[<Text>a</Text>, <></>]} />; }\n");
    reject(
        "an indexed slot forwarded whole",
        "function C({ items, at }: { items: ReactNode[]; at: int }) {\n"
        "  return <View>{items[at]}</View>;\n"
        "}\n"
        "function D({ items }: { items: ReactNode[] }) { return <C at={0} items={items} />; }\n");
    reject("a literal for a slot prop",
           "function C({ h }: { h?: ReactNode }) { return <View>{h}</View>; }\n"
           "function App() { return <C h=\"text\" />; }\n");
    reject("JSX for a non-slot prop",
           "function C({ label }: { label: string }) { return <Text>{label}</Text>; }\n"
           "function App() { return <C label={<Text>x</Text>} />; }\n");
}

} // namespace

int main() {
    test_fixture();
    test_caller_forms();
    test_rejections();
    return finish("lowering named slots tests");
}
