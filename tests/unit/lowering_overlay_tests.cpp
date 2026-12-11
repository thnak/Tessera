// SPDX-License-Identifier: MIT

// ADR-081 (docs/design/overlay-lowering.md, issues #1048 and #1059): the front end of the
// declarative `<Overlay open anchor layer side align gap focus onDismiss>` element. It lowers to
// the additive IR `Overlay` node (props literals plus `open`, the anchor as a `ref::` id literal,
// `onDismiss` as an event), adds the built-in OverlayService requirement, and is rejected where the
// host cannot give it a content root. The IR is checked by the validator and against a golden JSON.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <sstream>

namespace {

using namespace lowering_module_test;

constexpr std::string_view kMenu =
    "export function Menu() {\n"
    "  const [open, setOpen] = useState<bool>(false);\n"
    "  const triggerRef = useRef<Button>(null);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button ref={triggerRef} onClick={() => setOpen(true)}><Text>Open</Text></Button>\n"
    "      <Overlay open={open} anchor={triggerRef} layer=\"overlay\" side=\"bottom\" "
    "align=\"start\"\n"
    "               gap={4} focus=\"content\" id=\"menu\" onDismiss={() => setOpen(false)}>\n"
    "        <View><Text>Panel</Text></View>\n"
    "      </Overlay>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

ir::IrModule into_module(lowering::LoweredModule&& lowered) {
    ir::IrModule module;
    module.name = std::move(lowered.name);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    module.stylesheets = std::move(lowered.stylesheets);
    module.types = std::move(lowered.types);
    return module;
}

std::string validation_codes(ir::IrModule& module) {
    check(tessera::compiler::ids::assign_identity(module, "overlay").has_value(),
          "identity assignment succeeds");
    std::string out;
    for (const auto& diagnostic : ir::validate(module)) {
        out += diagnostic.code + ";";
    }
    return out;
}

std::optional<ir::IrModule> lower_menu() {
    Project project;
    project.add(parse_file("ui/Menu.tsx", std::string(kMenu)));
    auto result = project.lower("overlay");
    check(result.has_value(), "the overlay project lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    return into_module(std::move(*result));
}

const ir::Node* find_overlay(const ir::Node& node) {
    if (node.kind == ir::NodeKind::Overlay) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_overlay(child)) {
            return found;
        }
    }
    return nullptr;
}

ir::Node* find_overlay_mut(ir::Node& node) {
    return const_cast<ir::Node*>(find_overlay(node));
}

const ir::Expr* prop(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::string literal_text(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return "<none>";
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return *text;
    }
    if (const auto* whole = std::get_if<std::int64_t>(&expr->literal)) {
        return std::to_string(*whole);
    }
    return "<other>";
}

void test_lowering() {
    auto module = lower_menu();
    if (!module) {
        return;
    }
    check_eq(validation_codes(*module), "", "the lowered module validates");
    const ir::Component& menu = module->components.front();
    const ir::Node* overlay = find_overlay(menu.root);
    check(overlay != nullptr, "the Overlay node is present");
    if (overlay == nullptr) {
        return;
    }
    check_eq(std::string(ir::node_kind_name(overlay->kind)), "Overlay", "the node kind name");
    check(overlay->children.size() == 1 && overlay->children.front().kind == ir::NodeKind::View,
          "one child subtree");
    check(overlay->style.empty() && !overlay->condition && !overlay->loop && !overlay->fallback,
          "an Overlay carries no style, condition, loop or fallback");
    const ir::Expr* open = prop(*overlay, "open");
    check(open != nullptr && open->kind == ir::ExprKind::Ref && open->id == "state::open",
          "open is the expression of the state cell");
    check_eq(literal_text(prop(*overlay, "anchor")), "ref::triggerRef",
             "the anchor is the ref id literal");
    check_eq(literal_text(prop(*overlay, "layer")), "overlay", "layer token");
    check_eq(literal_text(prop(*overlay, "side")), "bottom", "side token");
    check_eq(literal_text(prop(*overlay, "align")), "start", "align token");
    check_eq(literal_text(prop(*overlay, "gap")), "4", "gap");
    check_eq(literal_text(prop(*overlay, "focus")), "content", "focus token");
    check_eq(literal_text(prop(*overlay, "id")), "menu", "the content root id");
    check(overlay->events.size() == 1 && overlay->events.count("onDismiss") == 1,
          "onDismiss is the one event");
    check(menu.refs.size() == 1 && !menu.refs.front().target.empty(),
          "the anchor ref is attached to the trigger");
    check(menu.services.size() == 1 &&
              menu.services.front().type == "tessera::appfw::OverlayService" &&
              menu.services.front().registry_id == "tessera.overlay",
          "the lowering adds the built-in OverlayService requirement");
}

void test_no_overlay_writes_no_service() {
    const auto fixture = parse_file(
        "ui/Plain.tsx", "export function Plain() { return <View><Text>x</Text></View>; }\n");
    const auto source = fixture->module_source();
    const auto result = lowering::lower_module(source, "m");
    check(result.has_value(), "a plain component lowers");
    if (result) {
        check(result->components[0].services.empty(), "no Overlay, no service requirement");
    }
}

// The first diagnostic code of a component body that must not lower or validate; empty when it is
// accepted. `hooks` are statements before the return.
std::string first_error(const std::string& hooks, const std::string& body) {
    const std::string text =
        "export function A() {\n  const [open, setOpen] = useState<bool>(false);\n" + hooks +
        "  return " + body + ";\n}\n";
    const auto fixture = parse_file_raw("ui/A.tsx", text);
    if (!fixture->parsed.ok()) {
        return "parse:" + (fixture->parsed.diagnostics.empty()
                               ? std::string()
                               : std::string(fixture->parsed.diagnostics.front().code));
    }
    if (fixture->analyzed.has_errors()) {
        return "analysis:" + std::string(fixture->analyzed.diagnostics.front().code);
    }
    const auto source = fixture->module_source();
    auto lowered = lowering::lower_module(source, "m");
    if (!lowered) {
        return std::string(lowered.error().front().code);
    }
    ir::IrModule module = into_module(std::move(*lowered));
    const std::string codes = validation_codes(module);
    return codes.empty() ? std::string() : codes.substr(0, codes.find(';'));
}

void expect(const std::string& hooks, const std::string& body, const std::string& code,
            const std::string& why) {
    check_eq(first_error(hooks, body), code, why);
}

void test_rejections() {
    const std::string ref = "  const r = useRef<Button>(null);\n";
    const std::string trigger = "<Button ref={r}><Text>t</Text></Button>";
    const auto view = [&](const std::string& overlay) {
        return "<View>" + trigger + overlay + "</View>";
    };
    expect(ref, view("<Overlay open={open} anchor={r}><View /></Overlay>"), "",
           "the plain anchored form is accepted");
    expect("", "<View><Overlay open={open}><View /></Overlay></View>", "",
           "an overlay with no anchor is accepted (a window anchor)");
    expect("", "<View><Overlay open={open}><View /><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "an Overlay takes exactly one child");
    expect("", "<View><Overlay open={open}></Overlay></View>", "TESSERA_IR_UNSUPPORTED",
           "an Overlay needs its child");
    expect("", "<View><Overlay open={open}>{open && <View />}</Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "the child is not conditional");
    expect("", "<View><Overlay><View /></Overlay></View>", "TESSERA_IR_OVERLAY",
           "open is required");
    expect("", "<Overlay open={open}><View /></Overlay>", "TESSERA_IR_UNSUPPORTED",
           "an Overlay cannot be the component root");
    expect("  const [xs, setXs] = useState<string[]>([\"a\"]);\n",
           "<View>{xs.map((x) => <Overlay key={x} open={open}><View /></Overlay>)}</View>",
           "TESSERA_IR_UNSUPPORTED", "an Overlay is not inside a list template");
    expect(ref, view("<Overlay open={open} anchor={open}><View /></Overlay>"),
           "TESSERA_IR_UNRESOLVED", "the anchor names a useRef, not another value");
    expect(ref, view("<Overlay open={open} anchor={r.current}><View /></Overlay>"),
           "TESSERA_IR_UNSUPPORTED", "the anchor is the bare ref name");
    expect(ref, view("<Overlay open={open} anchor={nope}><View /></Overlay>"),
           "TESSERA_IR_UNRESOLVED", "the anchor ref must be declared");
    expect(ref, "<View><Overlay open={open} anchor={r}><View /></Overlay></View>",
           "TESSERA_IR_UNRESOLVED", "the anchor ref must be attached in this component");
    expect("", "<View><Overlay open={open} layer=\"dialog\"><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "layer is a closed token");
    expect("", "<View><Overlay open={open} side=\"left\"><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "side is a closed token");
    expect("", "<View><Overlay open={open} align=\"middle\"><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "align is a closed token");
    expect("", "<View><Overlay open={open} focus=\"auto\"><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "focus is a closed token");
    expect("", "<View><Overlay open={open} gap={-1}><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "gap is not negative");
    expect("", "<View><Overlay open={open} className=\"x\"><View /></Overlay></View>",
           "TESSERA_IR_UNKNOWN_PROP", "an Overlay accepts no className");
    expect(ref, "<View><Overlay open={open} ref={r}><View /></Overlay></View>",
           "TESSERA_IR_UNKNOWN_PROP", "an Overlay accepts no ref (it draws nothing)");
    expect("",
           "<View><Overlay open={open} onClick={() => setOpen(false)}><View /></Overlay></View>",
           "TESSERA_IR_UNKNOWN_PROP", "an Overlay has no onClick");
    expect("",
           "<View><Overlay open={open} onDismiss={() => setOpen(false)}><View /></Overlay></View>",
           "", "onDismiss takes a setter arrow");
}

// ADR-100: `side`, `align`, `gap` and the dismissal flags are expressions, so a Popover can take
// its placement and a Dialog its dismiss flags as props. A literal still gets the closed-token
// check.
constexpr std::string_view kReactive =
    "export function Pop({ side, gap, modal }: { side: string, gap: float, modal: bool }) {\n"
    "  const [open, setOpen] = useState<bool>(false);\n"
    "  const triggerRef = useRef<Button>(null);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button ref={triggerRef} onClick={() => setOpen(true)}><Text>Open</Text></Button>\n"
    "      <Overlay open={open} anchor={triggerRef} side={side} align={modal ? \"center\" : "
    "\"start\"}\n"
    "               gap={gap} dismissOnEscape={!modal} dismissOnOutside={!modal} "
    "persistent={modal}\n"
    "               onDismiss={() => setOpen(false)}>\n"
    "        <View><Text>Panel</Text></View>\n"
    "      </Overlay>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

void test_reactive_options() {
    Project project;
    project.add(parse_file("ui/Pop.tsx", std::string(kReactive)));
    auto lowered = project.lower("overlay");
    check(lowered.has_value(), "reactive options lower: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    ir::IrModule module = into_module(std::move(*lowered));
    check_eq(validation_codes(module), "", "the module validates");
    const ir::Node* overlay = find_overlay(module.components.front().root);
    check(overlay != nullptr, "the Overlay node is present");
    if (overlay == nullptr) {
        return;
    }
    for (const char* name :
         {"side", "align", "gap", "dismissOnEscape", "dismissOnOutside", "persistent"}) {
        const ir::Expr* value = prop(*overlay, name);
        check(value != nullptr && value->kind != ir::ExprKind::Literal,
              std::string("`") + name + "` stays an expression in the IR");
    }
    const auto generated = tessera::compiler::codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the reactive overlay generates");
    if (!generated) {
        return;
    }
    std::string text;
    for (const auto& file : *generated) {
        text += file.text;
    }
    const auto has = [&](std::string_view needle, std::string_view why) {
        check(text.find(needle) != std::string::npos,
              std::string(why) + ": " + std::string(needle));
    };
    has("_binding_->set_side(tessera::ui::overlay_side_from_token(", "side is mapped");
    has("_binding_->set_align(tessera::ui::overlay_align_from_token(", "align is mapped");
    has("_binding_->set_gap(static_cast<float>(", "gap is handed over");
    has("_binding_->set_dismiss_on_escape(static_cast<bool>(", "escape flag");
    has("_binding_->set_dismiss_on_outside(static_cast<bool>(", "outside flag");
    has("_binding_->set_persistent(static_cast<bool>(", "persistent flag");
    const auto setter = text.find("set_persistent(static_cast<bool>(");
    const auto update = text.find("_binding_->update(");
    check(setter != std::string::npos && update != std::string::npos && setter < update,
          "the options are handed over before the open edge");
    check(text.find("base.dismiss_on_escape") == std::string::npos &&
              text.find("placement.side") == std::string::npos,
          "an expression writes nothing into the static base spec");
}

// Issue #1327: `anchorPoint={{ x, y }}` is one TSX prop over the two IR props `anchorPointX` /
// `anchorPointY`; codegen hands them to `OverlayBinding::set_anchor_point` on every update,
// written after the ref anchor so the point wins when both are present.
constexpr std::string_view kAnchorPoint =
    "export function Pop({ menuX, menuY }: { menuX: float, menuY: float }) {\n"
    "  const [open, setOpen] = useState<bool>(false);\n"
    "  const triggerRef = useRef<Button>(null);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button ref={triggerRef} onClick={() => setOpen(true)}><Text>Open</Text></Button>\n"
    "      <Overlay open={open} anchor={triggerRef} anchorPoint={{ x: menuX, y: menuY }}\n"
    "               onDismiss={() => setOpen(false)}>\n"
    "        <View><Text>Panel</Text></View>\n"
    "      </Overlay>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

void test_anchor_point() {
    Project project;
    project.add(parse_file("ui/Pop.tsx", std::string(kAnchorPoint)));
    auto lowered = project.lower("overlay");
    check(lowered.has_value(), "anchorPoint lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    ir::IrModule module = into_module(std::move(*lowered));
    check_eq(validation_codes(module), "", "the anchorPoint module validates");
    const ir::Node* overlay = find_overlay(module.components.front().root);
    check(overlay != nullptr, "the Overlay node is present");
    if (overlay == nullptr) {
        return;
    }
    const ir::Expr* point_x = prop(*overlay, "anchorPointX");
    const ir::Expr* point_y = prop(*overlay, "anchorPointY");
    check(point_x != nullptr && point_x->kind != ir::ExprKind::Literal,
          "`anchorPointX` stays an expression in the IR");
    check(point_y != nullptr && point_y->kind != ir::ExprKind::Literal,
          "`anchorPointY` stays an expression in the IR");
    check(prop(*overlay, "anchorPoint") == nullptr, "no single `anchorPoint` prop remains");

    const auto generated = tessera::compiler::codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the anchorPoint overlay generates");
    if (!generated) {
        return;
    }
    std::string text;
    for (const auto& file : *generated) {
        text += file.text;
    }
    const auto anchor_line = text.find("_binding_->set_anchor_point(static_cast<float>(");
    check(anchor_line != std::string::npos, "the point is handed to the binding");
    const auto ref_line = text.find("_binding_->set_anchor(");
    check(ref_line != std::string::npos && ref_line < anchor_line,
          "the point is written after the ref anchor, so it wins");
}

void test_reactive_rejections() {
    // A literal keeps its closed set, and the literal-only props stay literal.
    expect("", "<View><Overlay open={open} side=\"left\"><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "a literal side is still a closed token");
    expect("", "<View><Overlay open={open} dismissOnEscape=\"yes\"><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "a string flag is refused");
    expect("",
           "<View><Overlay open={open} layer={open ? \"modal\" : \"overlay\"}><View "
           "/></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "layer stays a literal");
    expect("", "<View><Overlay open={open} dismissOnEscape={open}><View /></Overlay></View>", "",
           "a state cell is a valid flag");
    // Issue #1327: `anchorPoint` is an object literal of exactly `x` and `y`, lowered to the two
    // numeric props; a half-written or non-numeric point is refused at lowering.
    expect("  const point = { x: 1, y: 2 };\n",
           "<View><Overlay open={open} anchorPoint={{ x: 10, y: 20 }}><View /></Overlay></View>",
           "", "literal coordinates are accepted");
    expect("", "<View><Overlay open={open} anchorPoint={{ x: 10 }}><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "a point without `y` is refused");
    expect("", "<View><Overlay open={open} anchorPoint={{ y: 20 }}><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "a point without `x` is refused");
    expect("",
           "<View><Overlay open={open} anchorPoint={{ x: 10, y: 20, z: 30 }}><View />"
           "</Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "a point with a third key is refused");
    expect("",
           "<View><Overlay open={open} anchorPoint={{ x: \"10\", y: 20 }}><View />"
           "</Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "a string coordinate is not a number");
    expect("", "<View><Overlay open={open} anchorPoint={10}><View /></Overlay></View>",
           "TESSERA_IR_UNSUPPORTED", "the point is an object literal, not a bare number");
}

// The validator is the second line: a hand-built or mutated IR with the same mistakes is refused.
void test_validator_rules() {
    const auto mutated = [](auto&& mutate) {
        auto module = lower_menu();
        if (!module) {
            return std::string("lowering failed");
        }
        ir::Node* overlay = find_overlay_mut(module->components.front().root);
        mutate(*overlay);
        return validation_codes(*module);
    };
    check_eq(mutated([](ir::Node& node) { node.props["bogus"] = ir::make_literal(true); }),
             "TESSERA_IR_OVERLAY;", "an unknown Overlay prop is refused");
    check_eq(mutated([](ir::Node& node) { node.props.erase("open"); }), "TESSERA_IR_OVERLAY;",
             "a missing open is refused");
    check_eq(mutated([](ir::Node& node) { node.props["anchor"] = ir::make_literal("ref::none"); }),
             "TESSERA_IR_OVERLAY;", "an anchor that names no ref is refused");
    check_eq(mutated([](ir::Node& node) { node.props["layer"] = ir::make_literal(true); }),
             "TESSERA_IR_OVERLAY;", "a non-string layer is refused");
    check_eq(
        mutated([](ir::Node& node) { node.props["dismissOnEscape"] = ir::make_literal("yes"); }),
        "TESSERA_IR_OVERLAY;", "a literal flag of the wrong kind is refused");
    check_eq(mutated([](ir::Node& node) {
                 node.props["side"] = ir::make_ref("state::open");
                 node.props["persistent"] = ir::make_ref("state::open");
             }),
             "", "an expression side and flag are accepted");
    check_eq(mutated([](ir::Node& node) { node.events["onClick"] = "handler::1"; }),
             "TESSERA_IR_OVERLAY;", "an event other than onDismiss is refused");
    check_eq(mutated([](ir::Node& node) { node.condition = ir::make_literal(true); }),
             "TESSERA_IR_OVERLAY;", "a conditional Overlay is refused");
    check_eq(mutated([](ir::Node& node) { node.children.clear(); }), "TESSERA_IR_OVERLAY;",
             "an Overlay without a child is refused");
    // Issue #1327: a point needs both halves; one alone is a half-written point, and a literal
    // of the wrong kind is refused like the other numeric props.
    check_eq(mutated([](ir::Node& node) {
                 node.props["anchorPointX"] = ir::make_literal(std::int64_t{10});
             }),
             "TESSERA_IR_OVERLAY;", "an anchorPoint with only the x half is refused");
    check_eq(mutated([](ir::Node& node) {
                 node.props["anchorPointY"] = ir::make_literal(std::int64_t{20});
             }),
             "TESSERA_IR_OVERLAY;", "an anchorPoint with only the y half is refused");
    check_eq(mutated([](ir::Node& node) {
                 node.props["anchorPointX"] = ir::make_literal(std::int64_t{10});
                 node.props["anchorPointY"] = ir::make_literal(std::int64_t{20});
             }),
             "", "an anchorPoint with both numeric halves is accepted");
    check_eq(mutated([](ir::Node& node) {
                 node.props["anchorPointX"] = ir::make_literal("10");
                 node.props["anchorPointY"] = ir::make_literal(std::int64_t{20});
             }),
             "TESSERA_IR_OVERLAY;", "a non-numeric anchorPoint half is refused");
}

// The golden is the lowered module as the IR JSON writer prints it. Delete the file to regenerate
// it (the test then fails once, so the new text is reviewed before it is committed).
void test_golden() {
    const auto module = lower_menu();
    if (!module) {
        return;
    }
    const std::string actual = ir::to_text(ir::to_json(*module));
    check(actual.find("\"kind\": \"Overlay\"") != std::string::npos,
          "the JSON writes the Overlay kind");
    const std::string path = std::string(TESSERA_IR_GOLDEN_DIR) + "/overlay.json";
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::ofstream(path, std::ios::binary) << actual;
        check(false, "the golden was missing and has been written: review " + path);
        return;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    check_eq(actual, buffer.str(), "the overlay module matches tests/golden/ir/overlay.json");
}

} // namespace

int main() {
    test_lowering();
    test_no_overlay_writes_no_service();
    test_rejections();
    test_reactive_options();
    test_anchor_point();
    test_reactive_rejections();
    test_validator_rules();
    test_golden();
    return finish("lowering overlay tests");
}
